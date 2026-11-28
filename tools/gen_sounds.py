#!/usr/bin/env python3
"""Render Latter's chimes and game sounds to sounds/<rate>/<id>.flac.

Latter plays its sounds as embedded lossless FLAC audio files through latter_sound_player at the
board's output rate (${audio_out_rate}), decoded in PSRAM by microFLAC (already linked for TTS and
Sendspin) so the device never resamples (a full-duplex I2S speaker only accepts its configured
format, and ESPHome's rtttl synthesizes at a fixed 16 kHz). The melodies are RTTTL strings rendered
with the same algorithm as esphome/components/rtttl (2026.11): full-scale sine, the same note table,
notes rounded up to whole cycles, a 10 ms gap between repeated notes, and a 2 ms fade at each note
edge. Encoded with a deterministic, zero-dependency RFC 9639 FLAC encoder and roundtrip-verified.

Usage:
  python tools/gen_sounds.py            # write sounds/48000/*.flac
  python tools/gen_sounds.py --check    # exit 1 if committed files differ or fail roundtrip decode
"""

from __future__ import annotations

import argparse
import hashlib
import math
import struct
import sys
from pathlib import Path

RATES = (48000,)
FLAC_BLOCK_SIZE = 576  # 12 ms at 48 kHz: standard table code (2), aligns with short notes, tiny decoder buffer

# id -> RTTTL. Game sounds are sfx_<n>; play_game_sfx maps its sfx_id parameter to these ids.
SOUNDS: dict[str, str] = {
    "alarm": "alarm:d=16,o=6,b=160:c,e,g,c7,p,c,e,g,c7,p,c,e,g,c7",
    "find_my": "findmy:d=16,o=6,b=180:e,a,e7,a7,p,e,a,e7,a7,p,e,a,e7,a7",
    "sfx_1": "c1:d=16,o=5,b=260:g,c6,p,a,d6",
    "sfx_2": "c2:d=16,o=5,b=260:d6,g,p,c6,f",
    "sfx_3": "c3:d=16,o=5,b=270:f,c6,p,d6,g",
    "sfx_4": "c4:d=16,o=5,b=285:g,b,d6,p,a,c6",
    "sfx_5": "win:d=16,o=6,b=220:c,e,g,c7,p,g,8c7",
    "sfx_6": "sink:d=32,o=6,b=280:c,e,g,16c7",
    "sfx_7": "peg:d=32,o=6,b=320:a,e7",
    "sfx_8": "bow:d=32,o=5,b=320:g,d6",
    "sfx_9": "bull:d=16,o=6,b=260:e,g,c7,8e7",
    "sfx_10": "hit:d=32,o=5,b=280:a,e6",
    "sfx_11": "pad:d=32,o=5,b=320:f,a",
    "sfx_12": "brk:d=32,o=6,b=300:c,g",
    "sfx_13": "arm:d=32,o=5,b=320:a,e",
    "sfx_14": "lose:d=16,o=5,b=180:g,e,8c",
}

# esphome/components/rtttl NOTES (Tone.h): index 0 is a rest, then C4..B7.
NOTES = (
    0, 262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494, 523, 554, 587, 622,
    659, 698, 740, 784, 831, 880, 932, 988, 1047, 1109, 1175, 1245, 1319, 1397, 1480, 1568, 1661,
    1760, 1865, 1976, 2093, 2217, 2349, 2489, 2637, 2794, 2960, 3136, 3322, 3520, 3729, 3951,
)
MIN_OCTAVE = 4
MAX_OCTAVE = 7
SEMITONES_IN_OCTAVE = 12
REPEATING_NOTE_GAP_MS = 10
NOTE_FADE_MS = 2
NOTE_INDEX = {"c": 1, "d": 3, "e": 5, "f": 6, "g": 8, "a": 10, "b": 12, "h": 12, "p": 0}

_BLOCK_SIZE_CODES: dict[int, int] = {
    192: 1, 576: 2, 1152: 3, 2304: 4, 4608: 5,
    256: 8, 512: 9, 1024: 10, 2048: 11, 4096: 12, 8192: 13, 16384: 14, 32768: 15,
}
_CODE_TO_BLOCK_SIZE: dict[int, int] = {v: k for k, v in _BLOCK_SIZE_CODES.items()}
_SAMPLE_RATE_CODES: dict[int, int] = {
    88200: 1, 176400: 2, 192000: 3, 8000: 4, 16000: 5,
    22050: 6, 24000: 7, 32000: 8, 44100: 9, 48000: 10, 96000: 11,
}
_CODE_TO_SAMPLE_RATE: dict[int, int] = {v: k for k, v in _SAMPLE_RATE_CODES.items()}
_FIXED_COEFS: tuple[tuple[int, ...], ...] = ((), (1,), (2, -1), (3, -3, 1), (4, -6, 4, -1))
_LPC_PRECISION = 15
_LPC_ORDERS = (2, 4)


def _build_crc8_table() -> tuple[int, ...]:
    table: list[int] = []
    for byte in range(256):
        crc = byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if (crc & 0x80) else (crc << 1) & 0xFF
        table.append(crc)
    return tuple(table)


def _build_crc16_table() -> tuple[int, ...]:
    table: list[int] = []
    for byte in range(256):
        crc = byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x8005) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
        table.append(crc)
    return tuple(table)


_CRC8_TABLE = _build_crc8_table()
_CRC16_TABLE = _build_crc16_table()


def _int_at(s: str, pos: int) -> tuple[int, int]:
    start = pos
    while pos < len(s) and s[pos].isdigit():
        pos += 1
    return (int(s[start:pos]) if pos > start else 0), pos


def render(rtttl: str, rate: int) -> list[int]:
    """Render one RTTTL string to 16-bit mono samples at `rate`."""
    _name, header, body = rtttl.split(":", 2)
    defaults = {"d": 4, "o": 6, "b": 63}
    for part in header.split(","):
        key, _, value = part.strip().partition("=")
        if key in defaults and value:
            defaults[key] = int(value)
    wholenote_ms = 60 * 1000 * 4 // defaults["b"]
    fade = max(1, rate * NOTE_FADE_MS // 1000)

    samples: list[int] = []
    output_freq = 0
    pos = 0
    while pos < len(body):
        while pos < len(body) and body[pos] in ", ":
            pos += 1
        if pos >= len(body):
            break
        denom, pos = _int_at(body, pos)
        note_ms = wholenote_ms // (denom or defaults["d"])
        index_in_octave = NOTE_INDEX[body[pos].lower()]
        pos += 1
        if pos < len(body) and body[pos] == "#":
            index_in_octave += 1
            pos += 1
        scale, pos = _int_at(body, pos)
        scale = scale or defaults["o"]
        if not MIN_OCTAVE <= scale <= MAX_OCTAVE:
            raise ValueError(f"octave {scale} out of range in {rtttl!r}")
        if pos < len(body) and body[pos] == ".":
            note_ms += note_ms // 2
            pos += 1

        need_gap = False
        if index_in_octave == 0:
            output_freq = 0
        else:
            freq = NOTES[(scale - MIN_OCTAVE) * SEMITONES_IN_OCTAVE + index_in_octave]
            need_gap = freq == output_freq
            output_freq = freq

        count = rate * note_ms // 1000
        gap = rate * REPEATING_NOTE_GAP_MS // 1000 if need_gap else 0
        if output_freq == 0:
            samples.extend([0] * count)
            continue
        # Round the note up to whole cycles so it ends at a zero crossing (rtttl does the same in 22.10 fixed point)
        per_wave = (rate << 10) // output_freq
        count = ((((count << 10) // per_wave) + 1) * per_wave) >> 10
        for n in range(count):
            if n < gap:
                samples.append(0)
                continue
            value = 32767.0 * math.sin(2.0 * math.pi * output_freq * n / rate)
            edge = min(n - gap, count - 1 - n)
            if edge < fade:
                value *= edge / fade
            samples.append(round(value))
    return samples


# ==============================================================================
# Deterministic pure-Python RFC 9639 FLAC encoder (16-bit mono, microFLAC-safe)
# ==============================================================================


class _BitWriter:
    __slots__ = ("_acc", "_bits", "_buf")

    def __init__(self) -> None:
        self._buf = bytearray()
        self._acc = 0
        self._bits = 0

    def write_uint(self, value: int, num_bits: int) -> None:
        if num_bits == 0:
            return
        self._acc = (self._acc << num_bits) | (value & ((1 << num_bits) - 1))
        self._bits += num_bits
        while self._bits >= 8:
            self._bits -= 8
            self._buf.append((self._acc >> self._bits) & 0xFF)
            self._acc &= (1 << self._bits) - 1

    def write_sint(self, value: int, num_bits: int) -> None:
        self.write_uint(value & ((1 << num_bits) - 1), num_bits)

    def write_unary(self, zeros: int) -> None:
        while zeros >= 24:
            self.write_uint(0, 24)
            zeros -= 24
        self.write_uint(1, zeros + 1)

    def to_bytes(self) -> bytes:
        out = bytearray(self._buf)
        if self._bits:
            out.append((self._acc << (8 - self._bits)) & 0xFF)
        return bytes(out)


def _crc8(data: bytes | bytearray) -> int:
    crc = 0
    for b in data:
        crc = _CRC8_TABLE[crc ^ b]
    return crc


def _crc16(data: bytes | bytearray) -> int:
    crc = 0
    for b in data:
        crc = ((crc << 8) & 0xFFFF) ^ _CRC16_TABLE[((crc >> 8) & 0xFF) ^ b]
    return crc


def _encode_utf8_uint(value: int) -> bytes:
    if value < 0x80:
        return bytes((value,))
    num_bytes = 2
    while num_bytes < 6 and value >= (1 << (5 * num_bytes + 1)):
        num_bytes += 1
    out = bytearray(num_bytes)
    rem = value
    for i in range(num_bytes - 1, 0, -1):
        out[i] = 0x80 | (rem & 0x3F)
        rem >>= 6
    out[0] = ((0xFF << (8 - num_bytes)) & 0xFF) | rem
    return bytes(out)


def _encode_frame_header(frame_idx: int, block_size: int, rate: int) -> bytes:
    if block_size in _BLOCK_SIZE_CODES:
        bs_code, bs_extra = _BLOCK_SIZE_CODES[block_size], b""
    elif block_size <= 256:
        bs_code, bs_extra = 6, bytes((block_size - 1,))
    else:
        bs_code, bs_extra = 7, struct.pack(">H", block_size - 1)

    if rate in _SAMPLE_RATE_CODES:
        sr_code, sr_extra = _SAMPLE_RATE_CODES[rate], b""
    elif rate % 1000 == 0 and rate <= 255000:
        sr_code, sr_extra = 12, bytes((rate // 1000,))
    elif rate <= 65535:
        sr_code, sr_extra = 13, struct.pack(">H", rate)
    else:
        sr_code, sr_extra = 14, struct.pack(">H", rate // 10)

    # Fixed blocksize (0xFFF8), mono (ch=0), 16-bit (bps_code=4 -> 0x08).
    hdr = bytearray((0xFF, 0xF8, (bs_code << 4) | sr_code, 0x08))
    hdr.extend(_encode_utf8_uint(frame_idx))
    hdr.extend(bs_extra)
    hdr.extend(sr_extra)
    hdr.append(_crc8(hdr))
    return bytes(hdr)


def _signed_bit_width(val: int) -> int:
    return val.bit_length() + 1 if val >= 0 else (-val - 1).bit_length() + 1


def _best_partition_plan(part: list[int], max_rice: int, param_bits: int) -> tuple[int, bool, int]:
    """Return (bit_cost, is_escape, param_or_escape_bits) for one residual partition."""
    n = len(part)
    if n == 0:
        return param_bits, False, 0

    unsigned = [(r << 1) if r >= 0 else ((-r << 1) - 1) for r in part]
    total_u = sum(unsigned)
    if total_u == 0:
        esc_cost = param_bits + 5
        rice0_cost = param_bits + n
        return (esc_cost, True, 0) if esc_cost < rice0_cost else (rice0_cost, False, 0)

    max_bits = max(_signed_bit_width(r) for r in part)
    best_cost = param_bits + 5 + max_bits * n
    best_esc = True
    best_param = max_bits

    # Rice bit cost is unimodal in k; check a small window around the geometric-mean estimate.
    mean_u = total_u // n
    k_est = max(0, min(max_rice, mean_u.bit_length() - 1 if mean_u else 0))
    max_u = max(unsigned)
    lo_k = max(0, k_est - 2)
    hi_k = min(max_rice, k_est + 2)
    for k in range(lo_k, hi_k + 1):
        if (max_u >> k) > 2048:
            continue
        cost = param_bits + (k + 1) * n + sum(u >> k for u in unsigned)
        if cost < best_cost:
            best_cost, best_esc, best_param = cost, False, k
    return best_cost, best_esc, best_param


def _plan_residuals(
    residuals: list[int], block_size: int, order: int
) -> tuple[int, int, int, list[tuple[bool, int]]]:
    """Pick optimal (bit_cost, coding_method, partition_order, per-partition plans)."""
    best_cost = 1 << 60
    best_cfg: tuple[int, int, list[tuple[bool, int]]] = (0, 0, [])

    p_order = 0
    while p_order <= 4:
        parts = 1 << p_order
        part_len = block_size >> p_order
        if (block_size & (parts - 1)) != 0 or part_len < order:
            break
        slices = [residuals[0 : part_len - order]]
        off = part_len - order
        for _ in range(1, parts):
            slices.append(residuals[off : off + part_len])
            off += part_len

        methods = ((0, 4, 14), (1, 5, 30)) if any(abs(r) >= 8192 for r in residuals) else ((0, 4, 14),)
        for method, param_bits, max_rice in methods:
            total = 6  # method (2b) + partition_order (4b)
            plans: list[tuple[bool, int]] = []
            for sl in slices:
                c, is_esc, param = _best_partition_plan(sl, max_rice, param_bits)
                total += c
                plans.append((is_esc, param))
            if total < best_cost:
                best_cost = total
                best_cfg = (method, p_order, plans)
        p_order += 1

    return best_cost, best_cfg[0], best_cfg[1], best_cfg[2]


def _write_residuals(
    bw: _BitWriter,
    residuals: list[int],
    block_size: int,
    order: int,
    method: int,
    p_order: int,
    plans: list[tuple[bool, int]],
) -> None:
    param_bits = 5 if method == 1 else 4
    esc_code = 0x1F if method == 1 else 0x0F
    bw.write_uint(method, 2)
    bw.write_uint(p_order, 4)

    part_len = block_size >> p_order
    off = 0
    for idx, (is_esc, param) in enumerate(plans):
        count = (part_len - order) if idx == 0 else part_len
        sl = residuals[off : off + count]
        off += count
        if is_esc:
            bw.write_uint(esc_code, param_bits)
            bw.write_uint(param, 5)
            for r in sl:
                bw.write_sint(r, param)
        else:
            bw.write_uint(param, param_bits)
            for r in sl:
                u = (r << 1) if r >= 0 else ((-r << 1) - 1)
                bw.write_unary(u >> param)
                bw.write_uint(u, param)


def _solve_linear(mat: list[list[float]], rhs: list[float]) -> list[float] | None:
    """Solve a small dense linear system with partial pivoting (returns None if singular)."""
    n = len(rhs)
    aug = [row[:] + [rhs[i]] for i, row in enumerate(mat)]
    for col in range(n):
        pivot = max(range(col, n), key=lambda r: abs(aug[r][col]))
        if abs(aug[pivot][col]) <= 1e-9:
            return None
        aug[col], aug[pivot] = aug[pivot], aug[col]
        diag = aug[col][col]
        for r in range(col + 1, n):
            factor = aug[r][col] / diag
            for c in range(col + 1, n + 1):
                aug[r][c] -= factor * aug[col][c]
    sol = [0.0] * n
    for i in range(n - 1, -1, -1):
        sol[i] = (aug[i][n] - sum(aug[i][j] * sol[j] for j in range(i + 1, n))) / aug[i][i]
    return sol


def _covariance_lpc(samples: list[int], order: int) -> list[float] | None:
    """Exact least-squares covariance LPC (recovers [2*cos(w), -1] on pure sine waves)."""
    n = len(samples)
    if n <= order + 1:
        return None
    mat = [[0.0] * order for _ in range(order)]
    rhs = [0.0] * order
    for r in range(order):
        rhs[r] = float(sum(samples[i - 1 - r] * samples[i] for i in range(order, n)))
        for c in range(r, order):
            val = float(sum(samples[i - 1 - r] * samples[i - 1 - c] for i in range(order, n)))
            mat[r][c] = val
            mat[c][r] = val
    diag_scale = max((mat[i][i] for i in range(order)), default=0.0)
    if diag_scale <= 0.0:
        return None
    # Tiny ridge prevents singularity on rank-deficient blocks (e.g., pure sine at order 4).
    ridge = diag_scale * 1e-11
    for i in range(order):
        mat[i][i] += ridge
    return _solve_linear(mat, rhs)


def _quantize_lpc(coeffs: list[float], precision: int = _LPC_PRECISION) -> tuple[list[int], int] | None:
    max_abs = max((abs(c) for c in coeffs), default=0.0)
    if max_abs <= 1e-12:
        return None
    int_bits = math.floor(math.log2(max_abs)) + 1 if max_abs >= 1.0 else 0
    shift = max(0, min(15, (precision - 1) - int_bits))
    lo, hi = -(1 << (precision - 1)), (1 << (precision - 1)) - 1
    while shift >= 0:
        scale = 1 << shift
        q = [round(c * scale) for c in coeffs]
        # Keep sum(|q|) <= 65535 so microFLAC stays on its fast 32-bit Xtensa LPC path.
        if all(lo <= v <= hi for v in q) and sum(abs(v) for v in q) <= 65535:
            return q, shift
        shift -= 1
    return None


def _lpc_residuals(samples: list[int], qcoefs: list[int], shift: int) -> list[int]:
    order = len(qcoefs)
    if order == 2:
        c0, c1 = qcoefs
        return [samples[i] - ((c0 * samples[i - 1] + c1 * samples[i - 2]) >> shift) for i in range(2, len(samples))]
    return [
        samples[i] - (sum(qcoefs[k] * samples[i - 1 - k] for k in range(order)) >> shift)
        for i in range(order, len(samples))
    ]


def _encode_subframe(samples: list[int]) -> bytes:
    """Encode one 16-bit mono subframe using the smallest valid RFC 9639 predictor."""
    n = len(samples)
    if min(samples) == max(samples):
        bw = _BitWriter()
        bw.write_uint(0, 8)  # CONSTANT, no wasted bits
        bw.write_sint(samples[0], 16)
        return bw.to_bytes()

    best_bits = 8 + 16 * n  # VERBATIM baseline
    best: tuple[object, ...] = ("verbatim",)

    for order in range(min(5, n)):
        coefs = _FIXED_COEFS[order]
        res = (
            list(samples)
            if order == 0
            else [
                samples[i] - sum(coefs[k] * samples[i - 1 - k] for k in range(order))
                for i in range(order, n)
            ]
        )
        rcost, method, p_order, plans = _plan_residuals(res, n, order)
        total = 8 + 16 * order + rcost
        if total < best_bits:
            best_bits = total
            best = ("fixed", order, res, method, p_order, plans)

    for order in _LPC_ORDERS:
        coeffs = _covariance_lpc(samples, order)
        if coeffs is None:
            continue
        quant = _quantize_lpc(coeffs)
        if quant is None:
            continue
        qcoefs, shift = quant
        res = _lpc_residuals(samples, qcoefs, shift)
        rcost, method, p_order, plans = _plan_residuals(res, n, order)
        total = 8 + 16 * order + 9 + _LPC_PRECISION * order + rcost
        if total < best_bits:
            best_bits = total
            best = ("lpc", order, res, shift, method, p_order, plans, qcoefs)

    return _serialize_subframe(samples, best)


def _serialize_subframe(samples: list[int], choice: tuple[object, ...]) -> bytes:
    bw = _BitWriter()
    n = len(samples)
    mode = choice[0]
    if mode == "verbatim":
        bw.write_uint(1 << 1, 8)
        for s in samples:
            bw.write_sint(s, 16)
    elif mode == "fixed":
        _, order, res, method, p_order, plans = choice
        assert isinstance(order, int) and isinstance(res, list) and isinstance(method, int)
        assert isinstance(p_order, int) and isinstance(plans, list)
        bw.write_uint((8 + order) << 1, 8)
        for s in samples[:order]:
            bw.write_sint(s, 16)
        _write_residuals(bw, res, n, order, method, p_order, plans)
    else:
        _, order, res, shift, method, p_order, plans, qcoefs = choice
        assert isinstance(order, int) and isinstance(res, list) and isinstance(shift, int)
        assert isinstance(method, int) and isinstance(p_order, int)
        assert isinstance(plans, list) and isinstance(qcoefs, list)
        bw.write_uint((32 + order - 1) << 1, 8)
        for s in samples[:order]:
            bw.write_sint(s, 16)
        bw.write_uint(_LPC_PRECISION - 1, 4)
        bw.write_sint(shift, 5)
        for c in qcoefs:
            bw.write_sint(c, _LPC_PRECISION)
        _write_residuals(bw, res, n, order, method, p_order, plans)
    return bw.to_bytes()


def to_flac(samples: list[int], rate: int, block_size: int = FLAC_BLOCK_SIZE) -> bytes:
    """Encode 16-bit mono PCM samples into a complete RFC 9639 native FLAC stream."""
    if not samples:
        raise ValueError("cannot encode empty sample stream")
    effective_bs = max(16, min(block_size, len(samples)))
    frames: list[bytes] = []
    for frame_idx, start in enumerate(range(0, len(samples), effective_bs)):
        chunk = samples[start : start + effective_bs]
        body = _encode_frame_header(frame_idx, len(chunk), rate) + _encode_subframe(chunk)
        frames.append(body + struct.pack(">H", _crc16(body)))

    min_frame = min(len(f) for f in frames)
    max_frame = max(len(f) for f in frames)
    pcm_md5 = hashlib.md5(struct.pack(f"<{len(samples)}h", *samples)).digest()
    # STREAMINFO (34B): min/max bs (16b x2), min/max fs (24b x2), sr(20b)|ch-1(3b)|bps-1(5b)|total(36b), md5(16B)
    packed = ((rate & 0xFFFFF) << 44) | (0 << 41) | (15 << 36) | (len(samples) & 0xFFFFFFFFF)
    streaminfo = (
        struct.pack(">HH", effective_bs, effective_bs)
        + min_frame.to_bytes(3, "big")
        + max_frame.to_bytes(3, "big")
        + packed.to_bytes(8, "big")
        + pcm_md5
    )
    return b"fLaC" + bytes((0x80, 0x00, 0x00, 34)) + streaminfo + b"".join(frames)


# ==============================================================================
# Built-in RFC 9639 roundtrip decoder (verifies CRCs, STREAMINFO, MD5 & samples)
# ==============================================================================


class _BitReader:
    __slots__ = ("_acc", "_bits", "_data", "_pos")

    def __init__(self, data: bytes, byte_offset: int) -> None:
        self._data = data
        self._pos = byte_offset
        self._acc = 0
        self._bits = 0

    def read_uint(self, n: int) -> int:
        if n == 0:
            return 0
        while self._bits < n:
            self._acc = (self._acc << 8) | self._data[self._pos]
            self._pos += 1
            self._bits += 8
        self._bits -= n
        val = (self._acc >> self._bits) & ((1 << n) - 1)
        self._acc &= (1 << self._bits) - 1
        return val

    def read_sint(self, n: int) -> int:
        val = self.read_uint(n)
        return val - (1 << n) if (val & (1 << (n - 1))) else val

    def read_unary(self) -> int:
        zeros = 0
        while True:
            if self._bits == 0:
                self._acc = self._data[self._pos]
                self._pos += 1
                self._bits = 8
            if self._acc == 0:
                zeros += self._bits
                self._bits = 0
                continue
            lead = self._bits - self._acc.bit_length()
            zeros += lead
            self._bits -= lead + 1
            self._acc &= (1 << self._bits) - 1
            return zeros

    def align_byte_offset(self) -> int:
        rem = self._bits & 7
        if rem:
            if (self._acc >> (self._bits - rem)) != 0:
                raise ValueError("non-zero frame alignment padding")
            self._bits -= rem
            self._acc &= (1 << self._bits) - 1
        return self._pos - (self._bits >> 3)


def _decode_frame_header(data: bytes, pos: int) -> tuple[int, int, int, int]:
    """Parse and CRC-8-validate one frame header; return (next_pos, block_size, rate, bps)."""
    start = pos
    if data[pos] != 0xFF or (data[pos + 1] & 0xFE) != 0xF8:
        raise ValueError(f"bad frame sync at {pos}")
    bs_code = data[pos + 2] >> 4
    sr_code = data[pos + 2] & 0x0F
    if (data[pos + 3] >> 4) != 0 or ((data[pos + 3] >> 1) & 0x07) != 4:
        raise ValueError("expected mono 16-bit frame header")
    pos += 4
    lead = data[pos]
    if lead < 0x80:
        pos += 1
    else:
        n_bytes = 0
        m = lead
        while m & 0x80:
            n_bytes += 1
            m = (m << 1) & 0xFF
        pos += n_bytes

    if bs_code == 6:
        block_size, pos = data[pos] + 1, pos + 1
    elif bs_code == 7:
        block_size, pos = struct.unpack_from(">H", data, pos)[0] + 1, pos + 2
    else:
        block_size = _CODE_TO_BLOCK_SIZE[bs_code]

    if sr_code in _CODE_TO_SAMPLE_RATE:
        rate = _CODE_TO_SAMPLE_RATE[sr_code]
    elif sr_code == 12:
        rate, pos = data[pos] * 1000, pos + 1
    elif sr_code == 13:
        rate, pos = struct.unpack_from(">H", data, pos)[0], pos + 2
    elif sr_code == 14:
        rate, pos = struct.unpack_from(">H", data, pos)[0] * 10, pos + 2
    else:
        raise ValueError(f"unsupported sample rate code {sr_code}")

    if _crc8(data[start:pos]) != data[pos]:
        raise ValueError("frame header CRC-8 mismatch")
    return pos + 1, block_size, rate, 16


def _decode_residuals(br: _BitReader, block_size: int, order: int) -> list[int]:
    method = br.read_uint(2)
    p_order = br.read_uint(4)
    param_bits = 5 if method == 1 else 4
    esc_code = 0x1F if method == 1 else 0x0F
    parts = 1 << p_order
    part_len = block_size >> p_order
    res: list[int] = []
    for idx in range(parts):
        count = (part_len - order) if idx == 0 else part_len
        param = br.read_uint(param_bits)
        if param == esc_code:
            ebits = br.read_uint(5)
            res.extend([0] * count if ebits == 0 else [br.read_sint(ebits) for _ in range(count)])
        else:
            for _ in range(count):
                u = (br.read_unary() << param) | br.read_uint(param)
                res.append((u >> 1) ^ -(u & 1))
    return res


def _decode_subframe(br: _BitReader, block_size: int, bps: int) -> list[int]:
    hdr = br.read_uint(8)
    if (hdr & 0x81) != 0:
        raise ValueError("unexpected subframe pad or wasted-bits flag")
    stype = (hdr >> 1) & 0x3F
    if stype == 0:
        return [br.read_sint(bps)] * block_size
    if stype == 1:
        return [br.read_sint(bps) for _ in range(block_size)]
    if 8 <= stype <= 12:
        order = stype - 8
        out = [br.read_sint(bps) for _ in range(order)]
        coefs = _FIXED_COEFS[order]
        for r in _decode_residuals(br, block_size, order):
            out.append(r + sum(coefs[k] * out[-1 - k] for k in range(order)))
        return out
    if 32 <= stype <= 63:
        order = stype - 31
        out = [br.read_sint(bps) for _ in range(order)]
        prec = br.read_uint(4) + 1
        shift = br.read_sint(5)
        if prec == 16 or shift < 0:
            raise ValueError(f"invalid LPC params prec={prec} shift={shift}")
        coefs = [br.read_sint(prec) for _ in range(order)]
        for r in _decode_residuals(br, block_size, order):
            out.append(r + (sum(coefs[k] * out[-1 - k] for k in range(order)) >> shift))
        return out
    raise ValueError(f"reserved subframe type {stype}")


def decode_flac(data: bytes) -> tuple[int, list[int]]:
    """Decode and fully verify a native 16-bit mono FLAC stream (magic, CRCs, STREAMINFO, MD5)."""
    if data[:4] != b"fLaC" or data[4:8] != bytes((0x80, 0x00, 0x00, 34)):
        raise ValueError("invalid FLAC header / STREAMINFO block")
    si = data[8:42]
    min_bs, max_bs = struct.unpack_from(">HH", si, 0)
    if min_bs < 16 or min_bs > max_bs:
        raise ValueError(f"invalid STREAMINFO block sizes {min_bs}..{max_bs}")
    packed = int.from_bytes(si[10:18], "big")
    sr = (packed >> 44) & 0xFFFFF
    total_samples = packed & 0xFFFFFFFFF
    expected_md5 = si[18:34]

    samples: list[int] = []
    pos = 42
    while pos < len(data):
        frame_start = pos
        pos, block_size, frame_sr, bps = _decode_frame_header(data, pos)
        if frame_sr != sr or block_size > max_bs:
            raise ValueError("frame parameters mismatch STREAMINFO")
        br = _BitReader(data, pos)
        samples.extend(_decode_subframe(br, block_size, bps))
        pos = br.align_byte_offset()
        crc_got = struct.unpack_from(">H", data, pos)[0]
        if _crc16(data[frame_start:pos]) != crc_got:
            raise ValueError("frame CRC-16 mismatch")
        pos += 2

    if len(samples) != total_samples:
        raise ValueError(f"sample count mismatch: decoded {len(samples)}, expected {total_samples}")
    if hashlib.md5(struct.pack(f"<{len(samples)}h", *samples)).digest() != expected_md5:
        raise ValueError("STREAMINFO MD5 mismatch")
    return sr, samples


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="verify committed files match a fresh render")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent / "sounds"
    stale: list[str] = []
    total = {rate: 0 for rate in RATES}
    expected_names = {f"{sound_id}.flac" for sound_id in SOUNDS}
    for rate in RATES:
        out_dir = root / str(rate)
        out_dir.mkdir(parents=True, exist_ok=True)
        for sound_id, rtttl in SOUNDS.items():
            pcm = render(rtttl, rate)
            data = to_flac(pcm, rate)
            dec_rate, dec_pcm = decode_flac(data)
            if dec_rate != rate or dec_pcm != pcm:
                raise RuntimeError(f"FLAC roundtrip mismatch for {sound_id}@{rate}")
            total[rate] += len(data)
            path = out_dir / f"{sound_id}.flac"
            if args.check:
                if not path.exists() or path.read_bytes() != data:
                    stale.append(str(path.relative_to(root.parent)))
            else:
                path.write_bytes(data)
        if args.check:
            for child in sorted(out_dir.iterdir()):
                if child.is_file() and child.name not in expected_names:
                    stale.append(f"unexpected sound file: {child.relative_to(root.parent)}")
    if args.check:
        expected_dirs = {str(r) for r in RATES}
        for child in sorted(root.iterdir()):
            if child.is_dir() and child.name not in expected_dirs:
                stale.append(f"unexpected rate directory: {child.relative_to(root.parent)}")
        if stale:
            print("Stale sounds (run python tools/gen_sounds.py):\n  " + "\n  ".join(stale))
            return 1
        print(f"sounds up to date ({len(SOUNDS)} FLAC per rate, {sum(total.values()) / 1024:.1f} KB total)")
        return 0
    for rate, size in total.items():
        print(f"sounds/{rate}: {len(SOUNDS)} FLAC files, {size / 1024:.1f} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
