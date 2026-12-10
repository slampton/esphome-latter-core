#!/usr/bin/env python3
"""Compile or verify embedded Voice Assistant LPK2 modular cel-sprite character packs.

Reads lossless 288x288 RGBA source poses under `assets/va_characters/jazzy/` and compiles
the 64-color RGB565 modular puppet pack (`LPK2` with 6-bit RLE + single-stream 12/4 LZSS,
4-level anti-aliased comic ink edges, and 3 dynamic `theme_primary` collar palette slots)
into:
  - `assets/va_characters/jazzy/jazzy_240.lpack`
  - `components/latter_ui/overlay_va_jazzy_data.h`

Usage:
  python tools/gen_va_character.py --build   # Rebuild .lpack + C++ header (requires Pillow)
  python tools/gen_va_character.py --check   # Pure stdlib integrity & round-trip verify
"""

from __future__ import annotations

import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path
from typing import Final

ROOT: Final[Path] = Path(__file__).resolve().parent.parent
ASSET_DIR: Final[Path] = ROOT / "assets" / "va_characters" / "jazzy"
LPACK_PATH: Final[Path] = ASSET_DIR / "jazzy_240.lpack"
HEADER_PATH: Final[Path] = ROOT / "components" / "latter_ui" / "overlay_va_jazzy_data.h"

POSE_ORDER: Final[tuple[str, ...]] = (
    "listen",
    "blink",
    "vad",
    "think",
    "speak_open",
    "speak_mid",
)

CANVAS_SIZE: Final[int] = 240
IDX_INK_AA_25: Final[int] = 58
IDX_INK_AA_55: Final[int] = 59
IDX_INK_AA_82: Final[int] = 60
IDX_COLLAR_DARK: Final[int] = 61
IDX_COLLAR_BASE: Final[int] = 62
IDX_COLLAR_HI: Final[int] = 63

FLAG_VAD_TAIL: Final[int] = 1 << 0
FLAG_THINK_TAIL: Final[int] = 1 << 1
FLAG_LZSS: Final[int] = 1 << 2

_HEX_BYTE_RE: Final[re.Pattern[str]] = re.compile(r"0x([0-9A-Fa-f]{2})U?")
_SHA_RE: Final[re.Pattern[str]] = re.compile(r"VA_CHARACTER_LPK2_SHA256:\s*([0-9a-f]{64})")


def rgb_to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def rgb565_to_rgb888(val: int) -> tuple[int, int, int]:
    r5 = (val >> 11) & 0x1F
    g6 = (val >> 5) & 0x3F
    b5 = val & 0x1F
    return (
        (r5 << 3) | (r5 >> 2),
        (g6 << 2) | (g6 >> 4),
        (b5 << 3) | (b5 >> 2),
    )


def rle6_encode(pixels: bytes) -> bytes:
    """Encode 6-bit color indices (0..63) into a compact C-friendly RLE stream."""
    out = bytearray()
    n = len(pixels)
    i = 0
    while i < n:
        col = pixels[i] & 0x3F
        run = 1
        while i + run < n and pixels[i + run] == col and run < 259:
            run += 1
        if run <= 3:
            out.append(((run - 1) << 6) | col)
        else:
            out.append((3 << 6) | col)
            out.append(run - 4)
        i += run
    return bytes(out)


def rle6_decode(stream: bytes, expected_len: int) -> bytes:
    """Decode a 6-bit RLE stream with strict bounds verification."""
    out = bytearray()
    i = 0
    n = len(stream)
    while i < n:
        b = stream[i]
        i += 1
        col = b & 0x3F
        code = b >> 6
        if code < 3:
            run = code + 1
        else:
            if i >= n:
                raise ValueError("Truncated extended RLE6 run")
            run = 4 + stream[i]
            i += 1
        out.extend(bytes([col]) * run)
    if len(out) != expected_len:
        raise ValueError(f"RLE6 decode mismatch: got {len(out)}, expected {expected_len}")
    return bytes(out)


def _find_lzss_match(data: bytes, i: int, buckets: dict[bytes, list[int]]) -> tuple[int, int]:
    n = len(data)
    if i + 3 > n:
        return 0, 0
    cands = buckets.get(data[i : i + 3])
    if not cands:
        return 0, 0
    best_len = 0
    best_dist = 0
    max_len = min(18, n - i)
    for pos in reversed(cands):
        dist = i - pos
        if dist > 4096:
            break
        mlen = 3
        while mlen < max_len and data[pos + mlen] == data[i + mlen]:
            mlen += 1
        if mlen > best_len:
            best_len = mlen
            best_dist = dist
            if best_len == max_len:
                break
    return best_dist, best_len


def _record_lzss_prefix(data: bytes, pos: int, buckets: dict[bytes, list[int]]) -> None:
    if pos + 3 <= len(data):
        lst = buckets.setdefault(data[pos : pos + 3], [])
        lst.append(pos)
        if len(lst) > 32:
            del lst[:-32]


def lzss_encode_12_4(data: bytes) -> bytes:
    """Encode bytes using 12-bit offset / 4-bit length LZSS matching ui_mdi.cpp."""
    out = bytearray()
    n = len(data)
    i = 0
    buckets: dict[bytes, list[int]] = {}
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            dist, mlen = _find_lzss_match(data, i, buckets)
            if mlen >= 3:
                flags |= 1 << bit
                code = ((dist - 1) << 4) | (mlen - 3)
                out.append(code & 0xFF)
                out.append((code >> 8) & 0xFF)
                for k in range(mlen):
                    _record_lzss_prefix(data, i + k, buckets)
                i += mlen
            else:
                out.append(data[i])
                _record_lzss_prefix(data, i, buckets)
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def lzss_decode_12_4(comp: bytes, expected_len: int) -> bytes:
    """Decode 12-bit offset / 4-bit length LZSS stream with strict bounds checking."""
    out = bytearray()
    pos = 0
    n = len(comp)
    while pos < n and len(out) < expected_len:
        flags = comp[pos]
        pos += 1
        for bit in range(8):
            if len(out) >= expected_len or pos >= n:
                break
            if flags & (1 << bit):
                if pos + 1 >= n:
                    raise ValueError("Truncated LZSS backreference")
                code = comp[pos] | (comp[pos + 1] << 8)
                pos += 2
                dist = (code >> 4) + 1
                length = (code & 0x0F) + 3
                if dist <= 0 or dist > len(out):
                    raise ValueError(f"Invalid LZSS backreference dist={dist} at out={len(out)}")
                start = len(out) - dist
                for _ in range(length):
                    if len(out) >= expected_len:
                        break
                    out.append(out[start])
                    start += 1
            else:
                out.append(comp[pos])
                pos += 1
    if len(out) != expected_len:
        raise ValueError(f"LZSS decode mismatch: got {len(out)}, expected {expected_len}")
    return bytes(out)


def verify_lpk2_blob(blob: bytes) -> tuple[int, int, int, int]:
    """Validate LPK2 header, LZSS stream, and all 9 modular RLE6 layers (pure stdlib)."""
    min_hdr = 10 + 64 * 2 + 4
    if len(blob) < min_hdr:
        raise ValueError(f"LPK2 blob too short ({len(blob)} B)")
    if blob[:4] != b"LPK2":
        raise ValueError(f"Invalid LPK2 magic: {blob[:4]!r}")

    cw, ch, layer_count, flags = struct.unpack("<HHBB", blob[4:10])
    if cw != CANVAS_SIZE or ch != CANVAS_SIZE or layer_count != 9:
        raise ValueError(f"Unexpected LPK2 dimensions/layers: {cw}x{ch}, layers={layer_count}")

    off = 10 + 64 * 2
    (rle_uncomp_len,) = struct.unpack("<I", blob[off : off + 4])
    off += 4

    table_end = off + layer_count * 14
    if table_end > len(blob):
        raise ValueError("Truncated LPK2 layer table")

    headers: list[tuple[int, int, int, int, int, int]] = []
    sum_rle = 0
    for _ in range(layer_count):
        x0, y0, w, h, lflags, _pad, rle_len = struct.unpack("<HHHHBBI", blob[off : off + 14])
        off += 14
        if x0 + w > cw or y0 + h > ch or w == 0 or h == 0:
            raise ValueError(f"Out-of-bounds LPK2 layer rect: ({x0},{y0},{w},{h})")
        headers.append((x0, y0, w, h, lflags, rle_len))
        sum_rle += rle_len

    if sum_rle != rle_uncomp_len:
        raise ValueError(f"LPK2 rle_uncomp_len mismatch: {rle_uncomp_len} != {sum_rle}")

    payload = blob[off:]
    rle_stream = lzss_decode_12_4(payload, rle_uncomp_len) if (flags & FLAG_LZSS) else payload
    if len(rle_stream) != rle_uncomp_len:
        raise ValueError("LPK2 RLE stream length mismatch")

    r_off = 0
    for _x0, _y0, w, h, _lflags, rle_len in headers:
        chunk = rle_stream[r_off : r_off + rle_len]
        rle6_decode(chunk, w * h)
        r_off += rle_len
    return cw, ch, layer_count, flags


def _is_collar_pixel(x: int, y: int, r: int, g: int, b: int, size: int) -> bool:
    if not (int(size * 0.49) <= y <= int(size * 0.62)):
        return False
    if not (int(size * 0.25) <= x <= int(size * 0.72)):
        return False
    sat = max(r, g, b) - min(r, g, b)
    return sat >= 18 and (g - r) >= 14 and (b - r) >= 14 and r < 145


def _crop_indexed(buf: bytes, w: int, h: int) -> tuple[int, int, int, int, bytes]:
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        row = y * w
        for x in range(w):
            if buf[row + x] != 0:
                x0 = min(x0, x)
                x1 = max(x1, x)
                y0 = min(y0, y)
                y1 = max(y1, y)
    if x1 < x0:
        return 0, 0, 1, 1, b"\x00"
    cw, ch = x1 - x0 + 1, y1 - y0 + 1
    out = bytearray(cw * ch)
    for y in range(ch):
        src = (y0 + y) * w + x0
        out[y * cw : (y + 1) * cw] = buf[src : src + cw]
    return x0, y0, cw, ch, bytes(out)


def _extract_rect(buf: bytes, w: int, x0: int, y0: int, rw: int, rh: int) -> bytes:
    out = bytearray(rw * rh)
    for y in range(rh):
        src = (y0 + y) * w + x0
        out[y * rw : (y + 1) * rw] = buf[src : src + rw]
    return bytes(out)


def _clear_rect(buf: bytes, w: int, x0: int, y0: int, rw: int, rh: int) -> bytes:
    out = bytearray(buf)
    zeros = b"\x00" * rw
    for y in range(rh):
        dst = (y0 + y) * w + x0
        out[dst : dst + rw] = zeros
    return bytes(out)


def _bucket_opaque_pixels(
    frames: list[object], size: int
) -> tuple[dict[str, list[tuple[int, int, int]]], list[int]]:
    buckets: dict[str, list[tuple[int, int, int]]] = {
        "neutral": [],
        "green": [],
        "gold": [],
        "pink": [],
        "white": [],
    }
    collar_lumas: list[int] = []
    for im in frames:
        data = im.get_flattened_data()  # type: ignore[attr-defined]
        for i, (r, g, b, a) in enumerate(data):
            if a < 235:
                continue
            x, y = i % size, i // size
            luma = (77 * r + 150 * g + 29 * b) >> 8
            if _is_collar_pixel(x, y, r, g, b, size):
                collar_lumas.append(luma)
                continue
            sat = max(r, g, b) - min(r, g, b)
            if luma >= 205 and sat <= 34:
                buckets["white"].append((r, g, b))
            elif sat >= 18 and g >= r + 6 and g >= b + 6 and luma >= 90:
                buckets["green"].append((r, g, b))
            elif sat >= 24 and r >= g + 14 and r >= b + 10 and (b >= g - 16 or r - b < 95):
                buckets["pink"].append((r, g, b))
            elif sat >= 28 and r >= b + 32 and g >= b + 16:
                buckets["gold"].append((r, g, b))
            else:
                buckets["neutral"].append((r, g, b))
    collar_lumas.sort()
    return buckets, collar_lumas


def _quantize_bucket(pixels: list[tuple[int, int, int]], k: int) -> list[tuple[int, int, int]]:
    from PIL import Image

    if not pixels or k <= 0:
        return []
    side = min(256, max(16, int(len(pixels) ** 0.5) + 1))
    sample = Image.new("RGB", (side, side), pixels[0])
    spx = sample.load()
    n = len(pixels)
    step = max(1, n // (side * side))
    for i in range(side * side):
        spx[i % side, i // side] = pixels[(i * step) % n]
    q_img = sample.quantize(colors=k, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    raw = q_img.getpalette()[: k * 3]
    return [(raw[i * 3], raw[i * 3 + 1], raw[i * 3 + 2]) for i in range(k)]


def _build_lpk2_palette_and_indices(
    frames: list[object], size: int
) -> tuple[list[int], list[tuple[int, int, int]], list[bytes]]:
    buckets, collar_lumas = _bucket_opaque_pixels(frames, size)
    candidates: list[tuple[int, int, int]] = [(248, 252, 248), (8, 12, 16)]
    for name, count in (("neutral", 22), ("green", 12), ("gold", 10), ("pink", 6), ("white", 5)):
        candidates.extend(_quantize_bucket(buckets[name], count))

    pal_rgb565: list[int] = [0] * 64
    pal_rgb888: list[tuple[int, int, int]] = [(0, 0, 0)] * 64
    seen: set[int] = set()
    slot = 1
    for r, g, b in candidates:
        if slot > 57:
            break
        c565 = rgb_to_rgb565(r, g, b)
        if c565 not in seen:
            seen.add(c565)
            pal_rgb565[slot] = c565
            pal_rgb888[slot] = rgb565_to_rgb888(c565)
            slot += 1
    active_end = slot

    ink_c565 = rgb_to_rgb565(12, 14, 20)
    ink_rgb = rgb565_to_rgb888(ink_c565)
    for idx in (IDX_INK_AA_25, IDX_INK_AA_55, IDX_INK_AA_82):
        pal_rgb565[idx] = ink_c565
        pal_rgb888[idx] = ink_rgb

    # Default Steel Blue collar tones stored in header (overridden live by theme_primary)
    for idx, rgb in (
        (IDX_COLLAR_DARK, (56, 74, 82)),
        (IDX_COLLAR_BASE, (107, 142, 158)),
        (IDX_COLLAR_HI, (142, 170, 182)),
    ):
        c565 = rgb_to_rgb565(*rgb)
        pal_rgb565[idx] = c565
        pal_rgb888[idx] = rgb565_to_rgb888(c565)

    c_p33 = collar_lumas[len(collar_lumas) // 3] if collar_lumas else 85
    c_p75 = collar_lumas[(len(collar_lumas) * 3) // 4] if collar_lumas else 115
    nearest_cache: dict[int, int] = {}

    def map_rgb(r: int, g: int, b: int) -> int:
        c565 = rgb_to_rgb565(r, g, b)
        hit = nearest_cache.get(c565)
        if hit is not None:
            return hit
        rr, gg, bb = rgb565_to_rgb888(c565)
        best_i, best_d = 1, 1 << 30
        for idx in range(1, active_end):
            pr, pg, pb = pal_rgb888[idx]
            dr, dg, db = rr - pr, gg - pg, bb - pb
            d = 2 * dr * dr + 4 * dg * dg + 3 * db * db
            if d < best_d:
                best_d, best_i = d, idx
        nearest_cache[c565] = best_i
        return best_i

    indexed: list[bytes] = []
    for im in frames:
        out = bytearray(size * size)
        for i, (r, g, b, a) in enumerate(im.get_flattened_data()):  # type: ignore[attr-defined]
            if a < 45:
                continue
            if a < 115:
                out[i] = IDX_INK_AA_25
            elif a < 185:
                out[i] = IDX_INK_AA_55
            elif a < 235:
                out[i] = IDX_INK_AA_82
            elif _is_collar_pixel(i % size, i // size, r, g, b, size):
                luma = (77 * r + 150 * g + 29 * b) >> 8
                out[i] = IDX_COLLAR_DARK if luma < c_p33 else (IDX_COLLAR_BASE if luma < c_p75 else IDX_COLLAR_HI)
            else:
                out[i] = map_rgb(r, g, b)
        indexed.append(bytes(out))
    return pal_rgb565, pal_rgb888, indexed


def _pixels_far(i1: int, i2: int, pal: list[tuple[int, int, int]], thresh: int) -> bool:
    if (i1 == 0) != (i2 == 0):
        return True
    if i1 == i2:
        return False
    r1, g1, b1 = pal[i1]
    r2, g2, b2 = pal[i2]
    return abs(r1 - r2) + abs(g1 - g2) + abs(b1 - b2) > thresh


def _find_tail_box(
    f_listen: bytes,
    f_spk_ah: bytes,
    f_spk_oh: bytes,
    pal: list[tuple[int, int, int]],
    size: int,
) -> tuple[int, int, int, int]:
    tx0, ty0, tx1, ty1 = size, size, -1, -1
    for y in range(int(size * 0.48), size):
        row = y * size
        for x in range(int(size * 0.58), size):
            p = row + x
            a, b, c = f_listen[p], f_spk_ah[p], f_spk_oh[p]
            if _pixels_far(a, b, pal, 26) or _pixels_far(a, c, pal, 26) or _pixels_far(b, c, pal, 26):
                tx0, tx1 = min(tx0, x), max(tx1, x)
                ty0, ty1 = min(ty0, y), max(ty1, y)
    tx0 = max(int(size * 0.59), tx0 - 2)
    ty0 = max(int(size * 0.48), ty0 - 2)
    tx1 = min(size - 1, tx1 + 2)
    ty1 = min(size - 1, ty1 + 2)
    return tx0, ty0, tx1 - tx0 + 1, ty1 - ty0 + 1


def _seam_compatible(
    body_buf: bytes,
    ref_buf: bytes,
    pal: list[tuple[int, int, int]],
    size: int,
    box: tuple[int, int, int, int],
) -> bool:
    tx0, ty0, tw, th = box
    mismatches = 0
    total = th + tw
    for y in range(ty0, ty0 + th):
        p = y * size + tx0
        if _pixels_far(body_buf[p], ref_buf[p], pal, 40):
            mismatches += 1
    for x in range(tx0, tx0 + tw):
        p = ty0 * size + x
        if (body_buf[p] == 0) != (ref_buf[p] == 0):
            mismatches += 1
    return mismatches <= max(4, int(total * 0.04))


def _extract_face_patch(
    target: bytes,
    base: bytes,
    pal: list[tuple[int, int, int]],
    size: int,
    y_lo_f: float,
    y_hi_f: float,
) -> tuple[int, int, int, int, bytes]:
    x_lo, x_hi = int(size * 0.28), int(size * 0.70)
    y_lo, y_hi = int(size * y_lo_f), int(size * y_hi_f)
    px0, py0, px1, py1 = size, size, -1, -1
    for y in range(y_lo, y_hi):
        row = y * size
        for x in range(x_lo, x_hi):
            p = row + x
            if _pixels_far(target[p], base[p], pal, 28):
                px0, px1 = min(px0, x), max(px1, x)
                py0, py1 = min(py0, y), max(py1, y)
    px0, py0 = max(x_lo, px0 - 2), max(y_lo, py0 - 2)
    px1, py1 = min(x_hi - 1, px1 + 2), min(y_hi - 1, py1 + 2)
    pw, ph = px1 - px0 + 1, py1 - py0 + 1
    return px0, py0, pw, ph, _extract_rect(target, size, px0, py0, pw, ph)


def _format_header(blob: bytes, sha_hex: str) -> str:
    lines: list[str] = [
        "#pragma once",
        "",
        "// ==============================================================================",
        "// GENERATED FILE — DO NOT EDIT BY HAND",
        "// Generated by tools/gen_va_character.py from assets/va_characters/jazzy/*.png.",
        f"// VA_CHARACTER_LPK2_SHA256: {sha_hex}",
        f"// VA_CHARACTER_LPK2_BYTES: {len(blob)}",
        "// ==============================================================================",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace latter_ui::va_detail {",
        "",
        f"alignas(4) inline constexpr uint8_t kVaJazzyLpk2Blob[{len(blob)}] = {{",
    ]
    for i in range(0, len(blob), 16):
        chunk = blob[i : i + 16]
        row = ", ".join(f"0x{b:02X}U" for b in chunk)
        lines.append(f"    {row},")
    lines.extend(
        [
            "};",
            "",
            "}  // namespace latter_ui::va_detail",
            "",
        ]
    )
    return "\n".join(lines)


def build_pack() -> int:
    from PIL import Image

    frames: list[Image.Image] = []
    for name in POSE_ORDER:
        png = ASSET_DIR / f"{name}.png"
        if not png.is_file():
            raise FileNotFoundError(f"Missing source pose PNG: {png}")
        im = Image.open(png).convert("RGBA")
        if im.size != (CANVAS_SIZE, CANVAS_SIZE):
            im = im.resize((CANVAS_SIZE, CANVAS_SIZE), Image.Resampling.LANCZOS)
        frames.append(im)

    pal_rgb565, pal_rgb888, idx_frames = _build_lpk2_palette_and_indices(frames, CANVAS_SIZE)
    f_listen, f_blink, f_vad, f_think, f_spk_ah, f_spk_oh = idx_frames

    tx0, ty0, tw, th = _find_tail_box(f_listen, f_spk_ah, f_spk_oh, pal_rgb888, CANVAS_SIZE)
    vad_tail = _seam_compatible(f_vad, f_listen, pal_rgb888, CANVAS_SIZE, (tx0, ty0, tw, th))
    think_tail = _seam_compatible(f_think, f_listen, pal_rgb888, CANVAS_SIZE, (tx0, ty0, tw, th))

    listen_body = _clear_rect(f_listen, CANVAS_SIZE, tx0, ty0, tw, th)
    vad_body = _clear_rect(f_vad, CANVAS_SIZE, tx0, ty0, tw, th) if vad_tail else f_vad
    think_body = _clear_rect(f_think, CANVAS_SIZE, tx0, ty0, tw, th) if think_tail else f_think

    layers_spec = [
        (0, _crop_indexed(listen_body, CANVAS_SIZE, CANVAS_SIZE)),
        (0, _crop_indexed(vad_body, CANVAS_SIZE, CANVAS_SIZE)),
        (0, _crop_indexed(think_body, CANVAS_SIZE, CANVAS_SIZE)),
        (0, _extract_face_patch(f_blink, f_listen, pal_rgb888, CANVAS_SIZE, 0.27, 0.44)),
        (0, _extract_face_patch(f_spk_oh, f_listen, pal_rgb888, CANVAS_SIZE, 0.41, 0.53)),
        (0, _extract_face_patch(f_spk_ah, f_listen, pal_rgb888, CANVAS_SIZE, 0.41, 0.53)),
        (1, (tx0, ty0, tw, th, _extract_rect(f_spk_oh, CANVAS_SIZE, tx0, ty0, tw, th))),
        (1, (tx0, ty0, tw, th, _extract_rect(f_listen, CANVAS_SIZE, tx0, ty0, tw, th))),
        (1, (tx0, ty0, tw, th, _extract_rect(f_spk_ah, CANVAS_SIZE, tx0, ty0, tw, th))),
    ]

    rle_payload = bytearray()
    layer_table = bytearray()
    for lflags, (lx0, ly0, lw, lh, raw_px) in layers_spec:
        rle = rle6_encode(raw_px)
        layer_table.extend(struct.pack("<HHHHBBI", lx0, ly0, lw, lh, lflags, 0, len(rle)))
        rle_payload.extend(rle)

    lzss_payload = lzss_encode_12_4(bytes(rle_payload))
    pack_flags = FLAG_LZSS | (FLAG_VAD_TAIL if vad_tail else 0) | (FLAG_THINK_TAIL if think_tail else 0)

    blob = bytearray(b"LPK2")
    blob.extend(struct.pack("<HHBB", CANVAS_SIZE, CANVAS_SIZE, len(layers_spec), pack_flags))
    for c565 in pal_rgb565:
        blob.extend(struct.pack("<H", c565))
    blob.extend(struct.pack("<I", len(rle_payload)))
    blob.extend(layer_table)
    blob.extend(lzss_payload)

    final_blob = bytes(blob)
    verify_lpk2_blob(final_blob)

    sha_hex = hashlib.sha256(final_blob).hexdigest()
    LPACK_PATH.parent.mkdir(parents=True, exist_ok=True)
    LPACK_PATH.write_bytes(final_blob)
    HEADER_PATH.write_bytes(_format_header(final_blob, sha_hex).encode("utf-8"))
    print(
        f"Built Jazzy LPK2 pack: {len(final_blob):,} B ({len(final_blob) / 1024:.1f} KB), "
        f"rle_uncomp={len(rle_payload):,} B, vad_tail={vad_tail}, think_tail={think_tail}, "
        f"sha256={sha_hex[:16]}..."
    )
    return 0


def check_committed() -> int:
    for name in POSE_ORDER:
        png = ASSET_DIR / f"{name}.png"
        if not png.is_file():
            print(f"[VA CHARACTER] Missing source pose PNG: {png}", file=sys.stderr)
            return 1
    if not LPACK_PATH.is_file():
        print(f"[VA CHARACTER] Missing binary pack: {LPACK_PATH}", file=sys.stderr)
        return 1
    if not HEADER_PATH.is_file():
        print(f"[VA CHARACTER] Missing generated header: {HEADER_PATH}", file=sys.stderr)
        return 1

    lpack_bytes = LPACK_PATH.read_bytes()
    header_txt = HEADER_PATH.read_text(encoding="utf-8")
    m_sha = _SHA_RE.search(header_txt)
    if m_sha is None:
        print("[VA CHARACTER] Missing VA_CHARACTER_LPK2_SHA256 stamp in header", file=sys.stderr)
        return 1

    array_start = header_txt.find("kVaJazzyLpk2Blob[")
    if array_start < 0:
        print("[VA CHARACTER] Missing kVaJazzyLpk2Blob array in header", file=sys.stderr)
        return 1
    header_bytes = bytes(int(h, 16) for h in _HEX_BYTE_RE.findall(header_txt[array_start:]))

    if header_bytes != lpack_bytes:
        print(
            f"[VA CHARACTER] Header blob ({len(header_bytes)} B) != {LPACK_PATH.name} ({len(lpack_bytes)} B)",
            file=sys.stderr,
        )
        return 1

    actual_sha = hashlib.sha256(lpack_bytes).hexdigest()
    if m_sha.group(1) != actual_sha:
        print(
            f"[VA CHARACTER] SHA-256 mismatch: header={m_sha.group(1)} actual={actual_sha}",
            file=sys.stderr,
        )
        return 1

    cw, ch, lc, flags = verify_lpk2_blob(lpack_bytes)
    print(
        f"VA character pack OK: jazzy_240.lpack ({len(lpack_bytes):,} B, "
        f"{cw}x{ch}, {lc} layers, flags=0x{flags:02X}, sha256={actual_sha[:16]}...)"
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", action="store_true", help="Rebuild jazzy_240.lpack and overlay_va_jazzy_data.h")
    ap.add_argument("--check", action="store_true", help="Verify committed LPK2 pack and generated header (stdlib only)")
    args = ap.parse_args()
    if args.build:
        rc = build_pack()
        return check_committed() if rc == 0 else rc
    if args.check:
        return check_committed()
    ap.error("Pass --build or --check")
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
