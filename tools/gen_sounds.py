#!/usr/bin/env python3
"""Render Latter's physical-modeling chimes, alarms, and game SFX to sounds/<rate>/<id>.flac.

Latter plays its sounds as embedded lossless FLAC audio files through latter_sound_player at the
board's output rate (${audio_out_rate}), decoded in PSRAM by microFLAC (already linked for TTS and
Sendspin) so the device never resamples (a full-duplex I2S speaker only accepts its configured
format, and ESPHome's rtttl synthesizes at a fixed 16 kHz).

Every sound is synthesized deterministically with zero external dependencies using modal bell/chime
resonators, impact noise transients, pitch-swept percussion, subtle early reflections, and
micro-speaker acoustic mastering (220 Hz HPF, 11.5 kHz LPF, soft-knee peak control), then encoded
with a deterministic RFC 9639 microFLAC-safe encoder and roundtrip-verified.

Usage:
  python tools/gen_sounds.py                        # write sounds/48000/*.flac
  python tools/gen_sounds.py --check                # exit 1 if committed files differ or fail decode
  python tools/gen_sounds.py --export-wav <dir>     # also write 48 kHz 16-bit mono WAV previews
"""

from __future__ import annotations

import argparse
import hashlib
import math
import operator
import random
import struct
import sys
import wave
from collections import deque
from collections.abc import Callable
from pathlib import Path

RATES = (48000,)
FLAC_BLOCK_SIZE = 1152  # 24 ms at 48 kHz: standard table code (3), tiny decoder buffer, strong LPC
MAX_TOTAL_FLAC_BYTES = 550 * 1024  # S3 execute_from_psram (.rodata in 8 MB PSRAM) safety budget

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
_LPC_ORDERS = (2, 4, 6, 8, 10, 12)
_MAX_LPC_ORDER = _LPC_ORDERS[-1]
_HANN_CACHE: dict[int, list[float]] = {}

# Musical pitches (Hz, A4 = 440)
_C5 = 523.2511
_EB5 = 622.2540
_E5 = 659.2551
_F5 = 698.4565
_G5 = 783.9909
_A5 = 880.0000
_B5 = 987.7666
_C6 = 1046.5023
_CS6 = 1108.7305
_D6 = 1174.6591
_E6 = 1318.5102
_F6 = 1396.9129
_G6 = 1567.9817
_GS6 = 1661.2188
_A6 = 1760.0000
_B6 = 1975.5332
_E7 = 2637.0205

PartialSpec = tuple[float, float, float]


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


# ==============================================================================
# Physical-Modeling DSP Primitives & Micro-Speaker Mastering
# ==============================================================================


def _add_modal(
    buf: list[float],
    rate: int,
    start_s: float,
    freq: float,
    amp: float,
    tau_s: float,
    attack_ms: float = 2.5,
    phase_rad: float = 0.0,
) -> None:
    """Add a damped modal sinusoidal partial via fast complex phasor recurrence."""
    if freq <= 0.0 or freq >= rate * 0.48 or amp == 0.0 or tau_s <= 0.0:
        return
    n_buf = len(buf)
    i0 = max(0, int(start_s * rate))
    if i0 >= n_buf:
        return
    i_end = min(n_buf, i0 + max(1, int(tau_s * 6.8 * rate)))
    atk = max(1, int(attack_ms * rate / 1000.0))
    i_atk = min(i_end, i0 + atk)

    w = 2.0 * math.pi * freq / rate
    decay = math.exp(-1.0 / (tau_s * rate))
    cr = decay * math.cos(w)
    ci = decay * math.sin(w)
    re = amp * math.cos(phase_rad)
    im = amp * math.sin(phase_rad)

    inv_atk = math.pi / atk
    for k, i in enumerate(range(i0, i_atk)):
        env = 0.5 - 0.5 * math.cos(k * inv_atk)
        buf[i] += im * env
        nre = re * cr - im * ci
        im = re * ci + im * cr
        re = nre

    for i in range(i_atk, i_end):
        buf[i] += im
        nre = re * cr - im * ci
        im = re * ci + im * cr
        re = nre


def _add_partials(
    buf: list[float],
    rate: int,
    start_s: float,
    f0: float,
    amp: float,
    partials: tuple[PartialSpec, ...],
    attack_ms: float = 2.5,
    schroeder_phase: bool = False,
    base_phase: float = 0.0,
) -> None:
    n_p = max(1, len(partials))
    for k, (ratio, rel_amp, tau_s) in enumerate(partials):
        phase_rad = (base_phase - (math.pi * k * (k + 1) / n_p)) if schroeder_phase else 0.0
        _add_modal(buf, rate, start_s, f0 * ratio, amp * rel_amp, tau_s, attack_ms, phase_rad)


def _add_noise_burst(
    buf: list[float],
    rate: int,
    start_s: float,
    dur_s: float,
    amp: float,
    center_hz: float,
    q_val: float,
    tau_s: float,
    seed: int,
) -> None:
    """Add a deterministic bandpass-filtered percussive impact/whoosh noise burst."""
    n_buf = len(buf)
    i0 = max(0, int(start_s * rate))
    i_end = min(n_buf, i0 + max(1, int(dur_s * rate)))
    if i0 >= i_end:
        return

    w0 = 2.0 * math.pi * center_hz / rate
    alpha = math.sin(w0) / (2.0 * max(0.2, q_val))
    a0 = 1.0 + alpha
    b0 = alpha / a0
    b2 = -b0
    a1 = (-2.0 * math.cos(w0)) / a0
    a2 = (1.0 - alpha) / a0

    rng = random.Random(seed)
    decay = math.exp(-1.0 / (max(1e-4, tau_s) * rate))
    atk = max(1, int(0.0012 * rate))
    env = amp
    x1 = x2 = y1 = y2 = 0.0
    for k, i in enumerate(range(i0, i_end)):
        x0 = rng.uniform(-1.0, 1.0)
        y0 = b0 * x0 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, x0, y1, y0
        scale = (k / atk) if k < atk else 1.0
        buf[i] += y0 * env * scale
        env *= decay


def _add_pitch_sweep(
    buf: list[float],
    rate: int,
    start_s: float,
    dur_s: float,
    f0: float,
    f1: float,
    amp: float,
    harmonics: tuple[tuple[float, float], ...],
    attack_ms: float,
    tau_s: float,
) -> None:
    """Add a smooth exponential pitch-gliding tone with harmonic overtones."""
    n_buf = len(buf)
    i0 = max(0, int(start_s * rate))
    i_end = min(n_buf, i0 + max(1, int(dur_s * rate)))
    count = i_end - i0
    if count <= 1:
        return

    fr = (f1 / f0) ** (1.0 / (count - 1))
    decay = math.exp(-1.0 / (max(1e-4, tau_s) * rate))
    atk = max(1, int(attack_ms * rate / 1000.0))
    two_pi_sr = 2.0 * math.pi / rate
    freq = f0
    phase = 0.0
    env = amp
    for k, i in enumerate(range(i0, i_end)):
        s = 0.0
        for ratio, h_amp in harmonics:
            s += h_amp * math.sin(phase * ratio)
        a_scale = (0.5 - 0.5 * math.cos(math.pi * k / atk)) if k < atk else 1.0
        buf[i] += s * env * a_scale
        phase += two_pi_sr * freq
        freq *= fr
        env *= decay


def _add_early_reflections(
    buf: list[float], rate: int, taps: tuple[tuple[float, float], ...]
) -> None:
    """Mix short low-passed studio early reflections into buf in-place."""
    n = len(buf)
    dry = buf[:]
    lp_alpha = 0.32
    for delay_s, gain in taps:
        d = int(delay_s * rate)
        if d <= 0 or d >= n:
            continue
        state = 0.0
        for i in range(d, n):
            state += lp_alpha * (dry[i - d] - state)
            buf[i] += state * gain


def _biquad_apply(
    buf: list[float], b0: float, b1: float, b2: float, a1: float, a2: float
) -> None:
    z1 = 0.0
    z2 = 0.0
    for i, x in enumerate(buf):
        y = b0 * x + z1
        z1 = b1 * x - a1 * y + z2
        z2 = b2 * x - a2 * y
        buf[i] = y


def _butterworth_hpf(buf: list[float], rate: int, fc: float) -> None:
    w0 = 2.0 * math.pi * fc / rate
    cos_w = math.cos(w0)
    alpha = math.sin(w0) / math.sqrt(2.0)
    a0 = 1.0 + alpha
    b0 = ((1.0 + cos_w) * 0.5) / a0
    b1 = -(1.0 + cos_w) / a0
    b2 = b0
    a1 = (-2.0 * cos_w) / a0
    a2 = (1.0 - alpha) / a0
    _biquad_apply(buf, b0, b1, b2, a1, a2)


def _butterworth_lpf(buf: list[float], rate: int, fc: float) -> None:
    w0 = 2.0 * math.pi * fc / rate
    cos_w = math.cos(w0)
    alpha = math.sin(w0) / math.sqrt(2.0)
    a0 = 1.0 + alpha
    b0 = ((1.0 - cos_w) * 0.5) / a0
    b1 = (1.0 - cos_w) / a0
    b2 = b0
    a1 = (-2.0 * cos_w) / a0
    a2 = (1.0 - alpha) / a0
    _biquad_apply(buf, b0, b1, b2, a1, a2)


def _sliding_window_peak(x: list[float], window: int) -> list[float]:
    """Compute forward sliding-window peak magnitude over `window` samples."""
    n = len(x)
    dq: deque[tuple[int, float]] = deque()
    win_max = [0.0] * n
    for i in range(n + window):
        if i < n:
            v = abs(x[i])
            while dq and dq[-1][1] <= v:
                dq.pop()
            dq.append((i, v))
        if i >= window:
            idx = i - window
            while dq and dq[0][0] < idx:
                dq.popleft()
            win_max[idx] = dq[0][1] if dq else 0.0
    return win_max


def _apply_lookahead_limiter(
    buf: list[float], rate: int, pre_gain_db: float
) -> tuple[list[float], float]:
    """Apply a distortion-free 5 ms lookahead envelope peak limiter (2 ms atk / 45 ms rel)."""
    peak = max((abs(x) for x in buf), default=0.0)
    if peak <= 1e-12:
        return [0.0] * len(buf), 0.0
    scale_in = (10.0 ** (pre_gain_db / 20.0)) / peak
    x = [v * scale_in for v in buf]
    la = max(1, int(0.005 * rate))
    atk = math.exp(-1.0 / (0.002 * rate))
    rel = math.exp(-1.0 / (0.045 * rate))
    win_max = _sliding_window_peak(x, la)
    env = 1.0
    n = len(x)
    shaped = [0.0] * n
    max_shaped = 0.0
    for i in range(n):
        m = max(1.0, win_max[i])
        env = m + (atk if m > env else rel) * (env - m)
        val = x[i] / max(1.0, env)
        shaped[i] = val
        max_shaped = max(max_shaped, abs(val))
    return shaped, max_shaped


def _master(
    buf: list[float],
    rate: int,
    target_peak: float = 0.84,
    hpf_hz: float = 220.0,
    lpf_hz: float = 11500.0,
    fade_in_ms: float = 2.0,
    fade_out_ms: float = 18.0,
    lookahead_gain_db: float = 0.0,
) -> list[int]:
    """Apply micro-speaker EQ, peak control, smooth edge fades, and int16 quantize."""
    _butterworth_hpf(buf, rate, hpf_hz)
    _butterworth_lpf(buf, rate, lpf_hz)

    peak = max((abs(x) for x in buf), default=0.0)
    if peak <= 1e-12:
        return [0] * len(buf)

    if lookahead_gain_db > 0.0:
        shaped, max_shaped = _apply_lookahead_limiter(buf, rate, lookahead_gain_db)
    else:
        inv_peak = 1.0 / peak
        # Gentle soft-knee limiting above 0.85 for crisp presence on tiny speakers without clipping.
        knee = 0.85
        headroom = 1.0 - knee
        shaped = []
        max_shaped = 0.0
        for x in buf:
            xn = x * inv_peak
            ax = abs(xn)
            if ax > knee:
                y = math.copysign(knee + headroom * math.tanh((ax - knee) / headroom), xn)
            else:
                y = xn
            shaped.append(y)
            max_shaped = max(max_shaped, abs(y))

    scale = (target_peak * 32767.0) / max(1e-9, max_shaped)
    n = len(shaped)
    fi = min(n, max(1, int(fade_in_ms * rate / 1000.0)))
    fo = min(n, max(1, int(fade_out_ms * rate / 1000.0)))
    for k in range(fi):
        shaped[k] *= 0.5 - 0.5 * math.cos(math.pi * k / fi)
    for k in range(fo):
        shaped[n - 1 - k] *= 0.5 - 0.5 * math.cos(math.pi * k / fo)

    return [max(-32767, min(32767, round(v * scale))) for v in shaped]


# ==============================================================================
# System Chime & Alarm Recipes (7 dedicated flagship sounds)
# ==============================================================================

_TUBULAR_CHIME_PARTIALS_DING: tuple[PartialSpec, ...] = (
    (1.0000, 0.68, 0.54),
    (1.0018, 0.16, 0.52),
    (2.0000, 0.92, 0.46),
    (2.0022, 0.20, 0.44),
    (2.7560, 0.30, 0.22),
    (3.0020, 0.36, 0.26),
    (4.0700, 0.16, 0.12),
    (5.4040, 0.08, 0.06),
)

_TUBULAR_CHIME_PARTIALS_DONG: tuple[PartialSpec, ...] = (
    (1.0000, 0.66, 0.76),
    (1.0018, 0.16, 0.72),
    (2.0000, 0.95, 0.56),
    (2.0022, 0.20, 0.52),
    (2.7560, 0.32, 0.25),
    (3.0020, 0.38, 0.28),
    (4.0700, 0.18, 0.13),
    (5.4040, 0.09, 0.065),
)

_MARIMBA_CELESTA_PARTIALS: tuple[PartialSpec, ...] = (
    (1.0000, 0.85, 0.42),
    (1.0020, 0.18, 0.40),
    (2.0000, 0.58, 0.26),
    (3.0000, 0.20, 0.13),
    (3.9950, 0.10, 0.065),
)

_SONAR_PING_PARTIALS: tuple[PartialSpec, ...] = (
    (1.0000, 1.00, 0.34),
    (1.0030, 0.22, 0.32),
    (1.5000, 0.24, 0.22),
    (2.0000, 0.30, 0.18),
    (3.0000, 0.12, 0.09),
)

_HALLWAY_TAPS: tuple[tuple[float, float], ...] = ((0.017, 0.13), (0.029, 0.085), (0.043, 0.05))
_STUDIO_TAPS: tuple[tuple[float, float], ...] = ((0.014, 0.10), (0.025, 0.065), (0.038, 0.035))


def _render_doorbell(rate: int) -> list[int]:
    """Classic mechanical two-tone E5 -> C5 tubular ding-dong doorbell."""
    buf = [0.0] * int(1.85 * rate)
    # DING (E5) at t = 0.00 s
    _add_noise_burst(buf, rate, 0.00, 0.014, 0.42, 2600.0, 1.4, 0.004, seed=101)
    _add_partials(
        buf, rate, 0.00, _E5, 0.95, _TUBULAR_CHIME_PARTIALS_DING,
        attack_ms=2.0, schroeder_phase=True,
    )
    # DONG (C5) at t = 0.44 s while DING keeps resonating underneath
    _add_noise_burst(buf, rate, 0.44, 0.014, 0.44, 2200.0, 1.4, 0.004, seed=102)
    _add_partials(
        buf, rate, 0.44, _C5, 1.00, _TUBULAR_CHIME_PARTIALS_DONG,
        attack_ms=2.0, schroeder_phase=True,
    )
    _add_early_reflections(buf, rate, _HALLWAY_TAPS)
    return _master(
        buf, rate, target_peak=0.89, hpf_hz=260.0, fade_out_ms=25.0, lookahead_gain_db=4.0
    )


def _render_intercom(rate: int) -> list[int]:
    """Classic warm ascending two-pulse intercom attention chime (E5 -> A5, E5 -> A5).

    Distinct from the descending tubular doorbell (E5 -> C5) in melodic direction, timbre
    (warm mellow vibraphone/tone-bar harmonics instead of bright bronze tubular overtones),
    and double-cadence calling rhythm so internal intercom calls are unmistakable across a room.
    """
    buf = [0.0] * int(1.42 * rate)
    bar_parts: tuple[PartialSpec, ...] = (
        (1.0000, 1.00, 0.24),
        (1.0018, 0.16, 0.22),
        (2.0000, 0.34, 0.14),
        (3.0000, 0.10, 0.075),
        (4.0000, 0.04, 0.045),
    )
    tail_parts: tuple[PartialSpec, ...] = (
        (1.0000, 1.00, 0.42),
        (1.0018, 0.18, 0.39),
        (2.0000, 0.36, 0.21),
        (3.0000, 0.11, 0.11),
        (4.0000, 0.045, 0.06),
    )
    # Cadence 1: soft ascending fourth E5 -> A5
    _add_noise_burst(buf, rate, 0.00, 0.009, 0.15, 2200.0, 1.7, 0.0025, seed=151)
    _add_partials(buf, rate, 0.00, _E5, 0.80, bar_parts, attack_ms=2.8, schroeder_phase=True)
    _add_noise_burst(buf, rate, 0.14, 0.009, 0.17, 2600.0, 1.7, 0.0025, seed=152)
    _add_partials(buf, rate, 0.14, _A5, 0.92, bar_parts, attack_ms=2.6, schroeder_phase=True)
    # Cadence 2: matching ascending fourth E5 -> A5 with warm sustaining bloom + octave sheen
    _add_noise_burst(buf, rate, 0.54, 0.009, 0.16, 2200.0, 1.7, 0.0025, seed=153)
    _add_partials(buf, rate, 0.54, _E5, 0.84, bar_parts, attack_ms=2.8, schroeder_phase=True)
    _add_noise_burst(buf, rate, 0.68, 0.010, 0.19, 2600.0, 1.7, 0.0025, seed=154)
    _add_partials(buf, rate, 0.68, _A5, 1.00, tail_parts, attack_ms=2.5, schroeder_phase=True)
    _add_partials(
        buf, rate, 0.68, _E6, 0.24, tail_parts,
        attack_ms=3.2, schroeder_phase=True, base_phase=0.9,
    )
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(
        buf, rate, target_peak=0.88, hpf_hz=260.0, fade_out_ms=28.0, lookahead_gain_db=3.5
    )


def _render_timer(rate: int) -> list[int]:
    """Classic mechanical brass dome kitchen-timer ringing bell burst + shimmer."""
    buf = [0.0] * int(1.25 * rate)
    rng = random.Random(2026)
    bell_f0 = 1850.0
    bell_partials: tuple[PartialSpec, ...] = (
        (0.500, 0.20, 0.24),
        (1.000, 1.00, 0.36),
        (1.006, 0.35, 0.34),
        (1.480, 0.45, 0.28),
        (2.020, 0.35, 0.22),
        (2.650, 0.22, 0.16),
        (3.340, 0.13, 0.10),
    )
    # ~14 rapid mechanical clapper strikes (~41 ms apart, organic jitter + velocity arc)
    for idx in range(14):
        jitter = rng.uniform(-0.002, 0.002) if idx > 0 else 0.0
        t_hit = max(0.0, idx * 0.041 + jitter)
        vel = 0.78 + 0.22 * math.sin(math.pi * (idx + 1) / 14.0)
        _add_noise_burst(buf, rate, t_hit, 0.010, 0.38 * vel, 4600.0, 1.6, 0.003, seed=200 + idx)
        _add_partials(buf, rate, t_hit, bell_f0, 0.24 * vel, bell_partials, attack_ms=1.2)
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.89, fade_out_ms=30.0)


def _render_alarm(rate: int) -> list[int]:
    """Modern flagship polyphonic F-major-9 marimba/celesta rising wake alarm."""
    buf = [0.0] * int(2.05 * rate)
    steps: tuple[tuple[float, tuple[tuple[float, float], ...]], ...] = (
        (0.00, ((_C5, 0.60), (_F5, 0.78))),
        (0.24, ((_F5, 0.65), (_A5, 0.82))),
        (0.48, ((_G5, 0.65), (_C6, 0.85))),
        (0.84, ((_F5, 0.65), (_A5, 0.75), (_C6, 0.85), (_G6, 0.58))),
    )
    bloom_partials: tuple[PartialSpec, ...] = (
        (1.0000, 0.85, 0.68),
        (1.0022, 0.20, 0.65),
        (2.0000, 0.55, 0.38),
        (3.0000, 0.18, 0.16),
        (4.0000, 0.09, 0.09),
    )
    for step_idx, (t_hit, notes) in enumerate(steps):
        parts = bloom_partials if step_idx == 3 else _MARIMBA_CELESTA_PARTIALS
        _add_noise_burst(buf, rate, t_hit, 0.012, 0.20, 2100.0, 1.5, 0.0035, seed=300 + step_idx)
        for n_idx, (freq, amp) in enumerate(notes):
            _add_partials(
                buf, rate, t_hit, freq, amp, parts,
                attack_ms=3.0, schroeder_phase=True, base_phase=n_idx * 1.1,
            )
    _add_early_reflections(buf, rate, _HALLWAY_TAPS)
    return _master(buf, rate, target_peak=0.89, fade_out_ms=35.0, lookahead_gain_db=4.0)


def _render_find_my(rate: int) -> list[int]:
    """Modern Apple-style crystalline sonar/radar locator triple ping."""
    buf = [0.0] * int(1.45 * rate)
    pings: tuple[tuple[float, float, float], ...] = (
        (0.00, _A5, 0.78),
        (0.26, _E6, 0.90),
        (0.52, _A6, 1.00),
    )
    for idx, (t_hit, freq, amp) in enumerate(pings):
        _add_noise_burst(buf, rate, t_hit, 0.010, 0.30 * amp, freq * 2.2, 2.2, 0.003, seed=400 + idx)
        _add_partials(buf, rate, t_hit, freq, amp, _SONAR_PING_PARTIALS, attack_ms=1.6)
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.89, fade_out_ms=25.0)


def _render_notify(rate: int) -> list[int]:
    """Subtle warm two-note glass-marimba normal notification chime."""
    buf = [0.0] * int(0.58 * rate)
    chime_parts: tuple[PartialSpec, ...] = (
        (1.0000, 0.92, 0.22),
        (1.0020, 0.18, 0.20),
        (2.0000, 0.42, 0.13),
        (3.0000, 0.14, 0.07),
    )
    _add_noise_burst(buf, rate, 0.00, 0.008, 0.16, 2400.0, 1.8, 0.0025, seed=501)
    _add_partials(buf, rate, 0.00, _G5, 0.78, chime_parts, attack_ms=2.2, schroeder_phase=True)
    _add_noise_burst(buf, rate, 0.11, 0.008, 0.19, 3000.0, 1.8, 0.0025, seed=502)
    _add_partials(buf, rate, 0.11, _D6, 0.95, chime_parts, attack_ms=2.0, schroeder_phase=True)
    _add_partials(
        buf, rate, 0.11, _B5, 0.38, chime_parts,
        attack_ms=2.5, schroeder_phase=True, base_phase=1.2,
    )
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.86, fade_out_ms=20.0, lookahead_gain_db=3.5)


def _render_notify_urgent(rate: int) -> list[int]:
    """Authoritative three-note crystal/bell triad for warning/critical alerts."""
    buf = [0.0] * int(0.78 * rate)
    bell_parts: tuple[PartialSpec, ...] = (
        (1.0000, 1.00, 0.26),
        (1.0025, 0.20, 0.24),
        (2.0000, 0.34, 0.14),
        (2.9900, 0.14, 0.08),
    )
    triad: tuple[tuple[float, float, float], ...] = (
        (0.00, _A5, 0.80),
        (0.13, _CS6, 0.88),
        (0.26, _E6, 0.96),
    )
    for idx, (t_hit, freq, amp) in enumerate(triad):
        _add_noise_burst(buf, rate, t_hit, 0.009, 0.24, 3400.0, 1.8, 0.0025, seed=600 + idx)
        _add_partials(buf, rate, t_hit, freq, amp, bell_parts, attack_ms=1.6)
    _add_partials(buf, rate, 0.26, _A6, 0.45, bell_parts, attack_ms=1.8)
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.89, fade_out_ms=22.0)


# ==============================================================================
# Game SFX Recipes (10 cohesive modern-arcade/organic micro-SFX)
# ==============================================================================


def _render_sfx_1_win(rate: int) -> list[int]:
    """Lush ascending major-9th celesta/marimba win fanfare."""
    buf = [0.0] * int(0.70 * rate)
    parts: tuple[PartialSpec, ...] = (
        (1.000, 1.00, 0.22),
        (1.002, 0.18, 0.20),
        (2.000, 0.28, 0.12),
        (3.000, 0.10, 0.06),
    )
    arp: tuple[tuple[float, float, float], ...] = (
        (0.00, _C5, 0.65),
        (0.07, _E5, 0.72),
        (0.14, _G5, 0.78),
        (0.21, _B5, 0.82),
        (0.28, _D6, 0.88),
        (0.35, _C6, 0.95),
    )
    for idx, (t_hit, freq, amp) in enumerate(arp):
        _add_noise_burst(buf, rate, t_hit, 0.007, 0.14, 2800.0, 1.8, 0.002, seed=710 + idx)
        _add_partials(buf, rate, t_hit, freq, amp, parts, attack_ms=1.8)
    _add_partials(buf, rate, 0.35, _G6, 0.50, parts, attack_ms=2.0)
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.78, fade_out_ms=20.0)


def _render_sfx_2_sink(rate: int) -> list[int]:
    """Marbles pocket clack + warm rising two-note chime (G5 -> C6)."""
    buf = [0.0] * int(0.26 * rate)
    parts: tuple[PartialSpec, ...] = ((1.0, 1.0, 0.10), (2.0, 0.30, 0.05), (3.0, 0.10, 0.03))
    _add_noise_burst(buf, rate, 0.00, 0.012, 0.38, 1600.0, 2.0, 0.003, seed=720)
    _add_partials(buf, rate, 0.00, _G5, 0.78, parts, attack_ms=1.5)
    _add_partials(buf, rate, 0.075, _C6, 0.92, parts, attack_ms=1.8)
    return _master(buf, rate, target_peak=0.76, fade_out_ms=14.0)


def _render_sfx_3_peg(rate: int) -> list[int]:
    """Tight dry wooden-pin / glass marble 'tock'."""
    buf = [0.0] * int(0.10 * rate)
    parts: tuple[PartialSpec, ...] = ((1.0, 1.0, 0.026), (2.76, 0.35, 0.012), (4.4, 0.14, 0.007))
    _add_noise_burst(buf, rate, 0.00, 0.007, 0.45, 2900.0, 2.2, 0.002, seed=730)
    _add_partials(buf, rate, 0.00, 1180.0, 0.90, parts, attack_ms=0.8)
    return _master(buf, rate, target_peak=0.72, fade_out_ms=10.0)


def _render_sfx_4_bow(rate: int) -> list[int]:
    """Archery plucked bowstring twang + short air whoosh."""
    buf = [0.0] * int(0.18 * rate)
    _add_pitch_sweep(
        buf, rate, 0.00, 0.11, 520.0, 310.0, 0.85,
        ((1.0, 1.0), (2.0, 0.45), (3.0, 0.22)), attack_ms=1.2, tau_s=0.042,
    )
    _add_noise_burst(buf, rate, 0.015, 0.13, 0.55, 1900.0, 0.9, 0.045, seed=740)
    return _master(buf, rate, target_peak=0.76, fade_out_ms=14.0)


def _render_sfx_5_bullseye(rate: int) -> list[int]:
    """Archery bullseye shimmering bell-chord flourish."""
    buf = [0.0] * int(0.44 * rate)
    parts: tuple[PartialSpec, ...] = (
        (1.000, 1.00, 0.18),
        (1.003, 0.22, 0.16),
        (2.000, 0.32, 0.09),
        (3.000, 0.12, 0.05),
    )
    notes: tuple[tuple[float, float, float], ...] = (
        (0.00, _E6, 0.85),
        (0.055, _GS6, 0.85),
        (0.11, _B6, 0.90),
        (0.165, _E7, 0.72),
    )
    for idx, (t_hit, freq, amp) in enumerate(notes):
        _add_noise_burst(buf, rate, t_hit, 0.007, 0.16, 3800.0, 2.0, 0.002, seed=750 + idx)
        _add_partials(buf, rate, t_hit, freq, amp, parts, attack_ms=1.4)
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.78, fade_out_ms=18.0)


def _render_sfx_6_hit(rate: int) -> list[int]:
    """Target hit / Blocks line clear: impact thud + rising harmonic chime."""
    buf = [0.0] * int(0.23 * rate)
    parts: tuple[PartialSpec, ...] = ((1.0, 1.0, 0.09), (2.0, 0.28, 0.045))
    _add_noise_burst(buf, rate, 0.00, 0.015, 0.42, 1300.0, 1.4, 0.005, seed=760)
    _add_partials(buf, rate, 0.00, _A5, 0.82, parts, attack_ms=1.4)
    _add_partials(buf, rate, 0.065, _E6, 0.90, parts, attack_ms=1.6)
    return _master(buf, rate, target_peak=0.76, fade_out_ms=12.0)


def _render_sfx_7_tap(rate: int) -> list[int]:
    """Ultra-tight 55 ms tactile wood/rubber micro-click (DAS-friendly)."""
    buf = [0.0] * int(0.055 * rate)
    _add_noise_burst(buf, rate, 0.00, 0.006, 0.35, 2100.0, 2.0, 0.0018, seed=770)
    _add_pitch_sweep(
        buf, rate, 0.00, 0.042, 740.0, 520.0, 0.85,
        ((1.0, 1.0), (2.1, 0.24)), attack_ms=0.8, tau_s=0.014,
    )
    return _master(buf, rate, target_peak=0.70, fade_in_ms=0.8, fade_out_ms=8.0)


def _render_sfx_8_brick(rate: int) -> list[int]:
    """Snappy crystalline pop + ceramic sparkle burst for brick destroy."""
    buf = [0.0] * int(0.14 * rate)
    _add_pitch_sweep(
        buf, rate, 0.00, 0.075, 920.0, 1480.0, 0.80,
        ((1.0, 1.0), (2.0, 0.32)), attack_ms=1.0, tau_s=0.028,
    )
    _add_noise_burst(buf, rate, 0.004, 0.08, 0.48, 4200.0, 1.4, 0.022, seed=780)
    _add_modal(buf, rate, 0.012, 2350.0, 0.30, 0.038, attack_ms=1.0)
    return _master(buf, rate, target_peak=0.76, fade_out_ms=12.0)


def _render_sfx_9_armor(rate: int) -> list[int]:
    """Firm damped metallic/wood 'thock' for armor hit, piece lock, disc land."""
    buf = [0.0] * int(0.12 * rate)
    _add_pitch_sweep(
        buf, rate, 0.00, 0.085, 520.0, 320.0, 0.85,
        ((1.0, 1.0), (1.58, 0.35), (2.6, 0.18)), attack_ms=1.0, tau_s=0.030,
    )
    _add_noise_burst(buf, rate, 0.00, 0.014, 0.42, 3200.0, 2.0, 0.004, seed=790)
    return _master(buf, rate, target_peak=0.74, fade_out_ms=10.0)


def _render_sfx_10_lose(rate: int) -> list[int]:
    """Smooth descending muted-marimba minor resolution (G5 -> Eb5 -> C5)."""
    buf = [0.0] * int(0.52 * rate)
    parts: tuple[PartialSpec, ...] = ((1.0, 1.0, 0.16), (2.0, 0.22, 0.08))
    _add_partials(buf, rate, 0.00, _G5, 0.78, parts, attack_ms=2.5)
    _add_partials(buf, rate, 0.13, _EB5, 0.74, parts, attack_ms=2.5)
    _add_pitch_sweep(
        buf, rate, 0.26, 0.24, _C5, _C5 * 0.96, 0.80,
        ((1.0, 1.0), (2.0, 0.20)), attack_ms=3.0, tau_s=0.14,
    )
    _add_early_reflections(buf, rate, _STUDIO_TAPS)
    return _master(buf, rate, target_peak=0.74, fade_out_ms=22.0)


SOUNDS: dict[str, Callable[[int], list[int]]] = {
    "doorbell": _render_doorbell,
    "intercom": _render_intercom,
    "timer": _render_timer,
    "alarm": _render_alarm,
    "find_my": _render_find_my,
    "notify": _render_notify,
    "notify_urgent": _render_notify_urgent,
    "sfx_1": _render_sfx_1_win,
    "sfx_2": _render_sfx_2_sink,
    "sfx_3": _render_sfx_3_peg,
    "sfx_4": _render_sfx_4_bow,
    "sfx_5": _render_sfx_5_bullseye,
    "sfx_6": _render_sfx_6_hit,
    "sfx_7": _render_sfx_7_tap,
    "sfx_8": _render_sfx_8_brick,
    "sfx_9": _render_sfx_9_armor,
    "sfx_10": _render_sfx_10_lose,
}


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

    mean_u = total_u // n
    k_est = max(0, min(max_rice, mean_u.bit_length() - 1 if mean_u else 0))
    max_u = max(unsigned)
    for k in range(max(0, k_est - 2), min(max_rice, k_est + 2) + 1):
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


def _hann_window(n: int) -> list[float]:
    win = _HANN_CACHE.get(n)
    if win is None:
        denom = max(1, n - 1)
        win = [0.5 - 0.5 * math.cos(2.0 * math.pi * i / denom) for i in range(n)]
        _HANN_CACHE[n] = win
    return win


def _levinson_durbin_lpc(samples: list[int], max_order: int) -> dict[int, list[float]]:
    """Compute stable autocorrelation LPC coefficients for all orders in _LPC_ORDERS in one pass."""
    n = len(samples)
    if n <= 3:
        return {}
    limit = min(max_order, n - 2)
    win = _hann_window(n)
    w = list(map(operator.mul, samples, win))
    r0 = sum(map(operator.mul, w, w))
    if r0 <= 1e-9:
        return {}
    ac = [r0 * (1.0 + 1e-10)] + [sum(map(operator.mul, w[lag:], w)) for lag in range(1, limit + 1)]

    a: list[float] = []
    err = ac[0]
    out: dict[int, list[float]] = {}
    for m in range(1, limit + 1):
        acc = ac[m]
        for j in range(m - 1):
            acc -= a[j] * ac[m - 1 - j]
        k = acc / err
        if abs(k) >= 0.999999:
            break
        a = [a[j] - k * a[m - 2 - j] for j in range(m - 1)] + [k]
        err *= 1.0 - k * k
        if m in _LPC_ORDERS:
            out[m] = a[:]
        if err <= 1e-12 * ac[0]:
            break
    return out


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
        # Keep sum(|q|) <= 65535 so microFLAC stays on its fast 32-bit Xtensa/RISC-V LPC path.
        if all(lo <= v <= hi for v in q) and sum(abs(v) for v in q) <= 65535:
            return q, shift
        shift -= 1
    return None


def _lpc_residuals(samples: list[int], qcoefs: list[int], shift: int) -> list[int]:
    order = len(qcoefs)
    n = len(samples)
    if order == 2:
        c0, c1 = qcoefs
        return [samples[i] - ((c0 * samples[i - 1] + c1 * samples[i - 2]) >> shift) for i in range(2, n)]
    if order == 4:
        c0, c1, c2, c3 = qcoefs
        return [
            samples[i]
            - ((c0 * samples[i - 1] + c1 * samples[i - 2] + c2 * samples[i - 3] + c3 * samples[i - 4]) >> shift)
            for i in range(4, n)
        ]
    # General order: accumulate via C-speed map(mul, ...) on shifted slices
    acc = [0] * (n - order)
    for k, c in enumerate(qcoefs):
        if c == 0:
            continue
        sl = samples[order - 1 - k : n - 1 - k]
        acc = [a + c * s for a, s in zip(acc, sl, strict=True)]
    return [samples[order + idx] - (pred >> shift) for idx, pred in enumerate(acc)]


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

    for order, coeffs in _levinson_durbin_lpc(samples, _MAX_LPC_ORDER).items():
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
        m = lead
        while m & 0x80:
            pos += 1
            m = (m << 1) & 0xFF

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


def _write_wav(path: Path, samples: list[int], rate: int) -> None:
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(struct.pack(f"<{len(samples)}h", *samples))


_MANIFEST_BEGIN = "# BEGIN GENERATED " + "SOUND MANIFEST (auto-updated by tools/gen_sounds.py)"
_MANIFEST_END = "# END GENERATED " + "SOUND MANIFEST"

# BEGIN GENERATED SOUND MANIFEST (auto-updated by tools/gen_sounds.py)
_SOUND_GEN_LOGIC_SHA256 = "09cc66b98b8f4949f803f9f466fe8f85f0b6c11504cdf145eb2be0f54579085e"
_EXPECTED_FLAC_SHA256: dict[str, tuple[int, str]] = {
    "48000/alarm.flac": (52551, "c8cd664f3b429a20974d529a929aed9b56752d4a3b1fc6d1c18425628616b331"),
    "48000/doorbell.flac": (39682, "1e133d471d07ab578b711ad2b495833f22dcf84086096c43bb13e6248152c477"),
    "48000/find_my.flac": (37259, "014d0097730dcd4e487ddde8c886643b3c4f202deed3168b8a1790f4eebf6a98"),
    "48000/intercom.flac": (33137, "0e05d149e4c2cefcea8e985ac6b13c070df84570ac76ce9fec2b99caf08fb5aa"),
    "48000/notify.flac": (13600, "eb62b79ac4bd5b860df2d957749a3ada5c446c40145cc791656e6431e95d53e5"),
    "48000/notify_urgent.flac": (21355, "36f63ec9bbd220580cfe71d93f9e5f7fd9ea4fc811e3a66824c311a6baf86c98"),
    "48000/sfx_1.flac": (16974, "85cee4116d3c74985588d1f5da9288296d01c77255c8b22e6b88fe5622ede7d8"),
    "48000/sfx_10.flac": (9696, "ed795786c98540b407f58bd3e3e6e1d7cf4bdbd72821d788366fe3c04e08e373"),
    "48000/sfx_2.flac": (6241, "31d19e4b69fffc1f9245d6412cbedce8109f4ebfd22d2ac9b9202afc591557a7"),
    "48000/sfx_3.flac": (2200, "4e73a12d2f73df77ad6369c43036752d038f06e4fbeab181432aa7f4ce3a129d"),
    "48000/sfx_4.flac": (7468, "4c13a25a7ef65847be4cff19a0c917f2ec57552b71ca05183b60b57cbd3f9084"),
    "48000/sfx_5.flac": (15084, "9eb7a04026142ed21872ceb54fed3a00cff32995897922053841c5d259ede092"),
    "48000/sfx_6.flac": (5830, "1f651ed7b8364dff9fe58ff7eb2ef5c94ce09cfddc4739029cd7ca65ee951556"),
    "48000/sfx_7.flac": (1306, "41141af99ed8ad03f9ca5c9ce67b020cae565e0133415530cf3ff1257efe88dc"),
    "48000/sfx_8.flac": (5639, "2f7c2d02f65c80d86c897124cdaa3231cf7eade64c28bdb2f335fe1ded3f1606"),
    "48000/sfx_9.flac": (2246, "a8a31f354814ee66681a018ed7664a254ff471595351db0cacc9b98786eb9543"),
    "48000/timer.flac": (45859, "6a7bf49e65b2cb2bbc9b6ff55344963411c0f2ba302def7d657503cd16832bd8"),
}
# END GENERATED SOUND MANIFEST


def _strip_manifest_block(src_text: str) -> str:
    norm = src_text.replace("\r\n", "\n")
    if _MANIFEST_BEGIN not in norm or _MANIFEST_END not in norm:
        return norm
    head, rest = norm.split(_MANIFEST_BEGIN, 1)
    _, tail = rest.split(_MANIFEST_END, 1)
    return head + tail.removeprefix("\n")


def _compute_generator_logic_sha256(src_text: str | None = None) -> str:
    raw = Path(__file__).read_text(encoding="utf-8") if src_text is None else src_text
    return hashlib.sha256(_strip_manifest_block(raw).encode("utf-8")).hexdigest()


def _format_manifest_block(logic_sha: str, digests: dict[str, tuple[int, str]]) -> str:
    lines = [
        _MANIFEST_BEGIN,
        f'_SOUND_GEN_LOGIC_SHA256 = "{logic_sha}"',
        "_EXPECTED_FLAC_SHA256: dict[str, tuple[int, str]] = {",
    ]
    for rel_key in sorted(digests):
        sz, sha = digests[rel_key]
        lines.append(f'    "{rel_key}": ({sz}, "{sha}"),')
    lines.append("}")
    lines.append(_MANIFEST_END)
    return "\n".join(lines)


def _update_self_manifest(digests: dict[str, tuple[int, str]]) -> None:
    self_path = Path(__file__).resolve()
    raw = self_path.read_text(encoding="utf-8").replace("\r\n", "\n")
    if _MANIFEST_BEGIN not in raw or _MANIFEST_END not in raw:
        return
    logic_sha = _compute_generator_logic_sha256(raw)
    block = _format_manifest_block(logic_sha, digests)
    head, rest = raw.split(_MANIFEST_BEGIN, 1)
    _, tail = rest.split(_MANIFEST_END, 1)
    updated = head + block + tail
    if updated != raw:
        self_path.write_text(updated, encoding="utf-8", newline="\n")


def _fast_check_manifest(root: Path) -> tuple[int, list[str]]:
    stale: list[str] = []
    if not _SOUND_GEN_LOGIC_SHA256 or _compute_generator_logic_sha256() != _SOUND_GEN_LOGIC_SHA256:
        stale.append("tools/gen_sounds.py (generator logic/specs changed vs embedded SHA-256 manifest)")
    expected_keys = {f"{rate}/{sid}.flac" for rate in RATES for sid in SOUNDS}
    if set(_EXPECTED_FLAC_SHA256) != expected_keys:
        stale.append("tools/gen_sounds.py (manifest sound set differs from RATES x SOUNDS)")

    if not root.is_dir():
        stale.append("sounds/ (missing directory)")
        return 0, stale

    expected_dirs = {str(r) for r in RATES}
    for child in sorted(root.iterdir()):
        if child.is_dir() and child.name not in expected_dirs:
            stale.append(f"unexpected rate directory: {child.relative_to(root.parent)}")

    total_bytes = 0
    for rate in RATES:
        out_dir = root / str(rate)
        if not out_dir.is_dir():
            stale.append(f"sounds/{rate} (missing directory)")
            continue
        expected_names = {f"{s}.flac" for s in SOUNDS}
        _check_unexpected_files(root, out_dir, expected_names, stale)
        rate_bytes = 0
        for sound_id in SOUNDS:
            rel_key = f"{rate}/{sound_id}.flac"
            path = out_dir / f"{sound_id}.flac"
            spec = _EXPECTED_FLAC_SHA256.get(rel_key)
            if not path.is_file() or spec is None:
                stale.append(str(path.relative_to(root.parent)))
                continue
            data = path.read_bytes()
            rate_bytes += len(data)
            exp_size, exp_sha = spec
            if len(data) != exp_size or hashlib.sha256(data).hexdigest() != exp_sha:
                stale.append(str(path.relative_to(root.parent)))
        if rate_bytes > MAX_TOTAL_FLAC_BYTES:
            stale.append(
                f"sounds/{rate} total {rate_bytes / 1024:.1f} KB exceeds S3 PSRAM cap "
                f"({MAX_TOTAL_FLAC_BYTES / 1024:.0f} KB)"
            )
        total_bytes += rate_bytes
    return total_bytes, stale


def _check_unexpected_files(root: Path, out_dir: Path, expected_names: set[str], stale: list[str]) -> None:
    for child in sorted(out_dir.iterdir()):
        if child.is_file() and child.name not in expected_names:
            stale.append(f"unexpected sound file: {child.relative_to(root.parent)}")


def _render_rate(
    rate: int,
    root: Path,
    check: bool,
    wav_dir: Path | None,
    digests: dict[str, tuple[int, str]],
) -> tuple[int, list[str], list[str]]:
    out_dir = root / str(rate)
    out_dir.mkdir(parents=True, exist_ok=True)
    if wav_dir is not None:
        wav_dir.mkdir(parents=True, exist_ok=True)
    stale: list[str] = []
    report_lines: list[str] = []
    total_bytes = 0
    for sound_id, renderer in SOUNDS.items():
        pcm = renderer(rate)
        data = to_flac(pcm, rate)
        dec_rate, dec_pcm = decode_flac(data)
        if dec_rate != rate or dec_pcm != pcm:
            raise RuntimeError(f"FLAC roundtrip mismatch for {sound_id}@{rate}")
        total_bytes += len(data)
        digests[f"{rate}/{sound_id}.flac"] = (len(data), hashlib.sha256(data).hexdigest())
        report_lines.append(f"  {sound_id:14s}  {len(pcm) / rate:5.2f}s  {len(data) / 1024:6.1f} KB")
        path = out_dir / f"{sound_id}.flac"
        if check:
            if not path.exists() or path.read_bytes() != data:
                stale.append(str(path.relative_to(root.parent)))
        else:
            path.write_bytes(data)
        if wav_dir is not None and not check:
            _write_wav(wav_dir / f"{sound_id}.wav", pcm, rate)
    expected_names = {f"{s}.flac" for s in SOUNDS}
    if check:
        _check_unexpected_files(root, out_dir, expected_names, stale)
    else:
        for child in sorted(out_dir.iterdir()):
            if child.is_file() and child.name not in expected_names:
                child.unlink()
    if total_bytes > MAX_TOTAL_FLAC_BYTES:
        raise RuntimeError(
            f"sounds/{rate} total {total_bytes / 1024:.1f} KB exceeds S3 PSRAM cap "
            f"({MAX_TOTAL_FLAC_BYTES / 1024:.0f} KB)"
        )
    return total_bytes, stale, report_lines


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="verify committed files via SHA-256 manifest")
    parser.add_argument("--export-wav", type=Path, default=None, help="optional output directory for WAV previews")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent / "sounds"
    if args.check:
        total_bytes, stale = _fast_check_manifest(root)
        if stale:
            print("Stale sounds (run python tools/gen_sounds.py):\n  " + "\n  ".join(stale))
            return 1
        print(f"sounds up to date ({len(SOUNDS)} FLAC per rate, {total_bytes / 1024:.1f} KB total)")
        return 0

    digests: dict[str, tuple[int, str]] = {}
    for rate in RATES:
        size, _, lines = _render_rate(rate, root, False, args.export_wav, digests)
        print(f"sounds/{rate}: {len(SOUNDS)} FLAC files, {size / 1024:.1f} KB total")
        print("\n".join(lines))
    _update_self_manifest(digests)
    return 0


if __name__ == "__main__":
    sys.exit(main())
