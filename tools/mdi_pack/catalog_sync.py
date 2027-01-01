"""MDI Core Pack & full binary catalog builder and verifier."""

from __future__ import annotations

import hashlib
import re
import struct
import sys
import tarfile
from pathlib import Path

from .core_icons import CORE_MDI_BASE_SLUGS, expand_core_slugs
from .glyph_raster import (
    BUCKET_ICONS,
    encode_svg_path,
    fnv1a_32,
    verify_bytecode_stream,
)
from .pack_writer import (
    lzss_compress,
    lzss_decompress,
    render_mdi_pack_cpp,
)

ROOT = Path(__file__).resolve().parent.parent.parent
OUT_CPP = ROOT / "components" / "latter_ui" / "ui_mdi.cpp"
RUNTIME_INC = ROOT / "components" / "latter_ui" / "ui_mdi_runtime.inc"
SIBLING_HA_CATALOG = (
    ROOT.parent / "ha-latter" / "custom_components" / "latter" / "data" / "mdi_catalog.bin"
)
SIBLING_STUDIO_CHUNKS = (
    ROOT.parent / "ha-latter" / "frontend_src" / "src" / "mdi-chunks.ts"
)

CATALOG_MAGIC = b"LMDI"
CATALOG_VERSION = 1
CATALOG_HEADER_FMT = "<4sHHIIII32s8s"
CATALOG_HEADER_SIZE = struct.calcsize(CATALOG_HEADER_FMT)
MIN_CORE_ICONS = 250
MAX_CORE_ICONS = 600


def _compute_pack_sha256(
    hashes: list[int],
    ids: list[int],
    lengths: list[int],
    offsets: list[int],
    blob: bytes,
) -> str:
    digest = hashlib.sha256()
    for h in hashes:
        digest.update(h.to_bytes(4, "little"))
    for i_id in ids:
        digest.update(i_id.to_bytes(2, "little"))
    for bl in lengths:
        digest.update(bl.to_bytes(2, "little"))
    for bo in offsets:
        digest.update(bo.to_bytes(4, "little"))
    digest.update(blob)
    return digest.hexdigest()


def _pack_items_to_buckets(
    items: list[tuple[str, int, bytes]],
) -> tuple[list[int], list[int], list[int], list[int], bytes, int]:
    """Compress `(key, hash, bytecode)` items into 16-icon LZSS buckets + sorted hash index."""
    items_sorted = sorted(items, key=lambda it: it[0])
    icon_count = len(items_sorted)
    byte_lengths = [len(it[2]) for it in items_sorted]

    comp_blob = bytearray()
    bucket_offsets = [0]
    max_bucket_uncomp = 0
    for b_start in range(0, icon_count, BUCKET_ICONS):
        raw_bucket = b"".join(it[2] for it in items_sorted[b_start : b_start + BUCKET_ICONS])
        max_bucket_uncomp = max(max_bucket_uncomp, len(raw_bucket))
        comp_bucket = lzss_compress(raw_bucket)
        if lzss_decompress(comp_bucket, len(raw_bucket)) != raw_bucket:
            b_id = b_start // BUCKET_ICONS
            raise RuntimeError(f"LZSS round-trip mismatch in bucket {b_id}")
        comp_blob.extend(comp_bucket)
        bucket_offsets.append(len(comp_blob))

    sorted_hash_pairs = sorted((items_sorted[idx][1], idx) for idx in range(icon_count))
    sorted_hashes = [p[0] for p in sorted_hash_pairs]
    sorted_ids = [p[1] for p in sorted_hash_pairs]
    return (
        sorted_hashes,
        sorted_ids,
        byte_lengths,
        bucket_offsets,
        bytes(comp_blob),
        max_bucket_uncomp,
    )


def _write_core_cpp(
    *,
    mdi_ver: str,
    core_items: list[tuple[str, int, bytes]],
) -> set[int]:
    (
        sorted_hashes,
        sorted_ids,
        byte_lengths,
        bucket_offsets,
        comp_bytes,
        max_bucket_uncomp,
    ) = _pack_items_to_buckets(core_items)
    icon_count = len(core_items)
    bucket_count = len(bucket_offsets) - 1
    sha_hex = _compute_pack_sha256(
        sorted_hashes, sorted_ids, byte_lengths, bucket_offsets, comp_bytes
    )
    cpp_text = render_mdi_pack_cpp(
        mdi_ver=mdi_ver,
        sha_hex=sha_hex,
        icon_count=icon_count,
        bucket_count=bucket_count,
        max_bucket_uncomp=max_bucket_uncomp,
        sorted_hashes=sorted_hashes,
        sorted_ids=sorted_ids,
        byte_lengths=byte_lengths,
        bucket_offsets=bucket_offsets,
        comp_blob=comp_bytes,
    )
    OUT_CPP.write_text(cpp_text, encoding="utf-8", newline="\n")
    total_rodata = (
        icon_count * 4
        + icon_count * 2
        + icon_count * 2
        + len(bucket_offsets) * 4
        + len(comp_bytes)
    )
    print(
        f"Wrote {OUT_CPP.relative_to(ROOT)}: {icon_count} Core MDI v{mdi_ver} icons, "
        f"{total_rodata / 1024:.1f} KB total .rodata "
        f"(blob {len(comp_bytes) / 1024:.1f} KB, max bucket {max_bucket_uncomp} B)"
    )
    return set(sorted_hashes)


def _write_full_catalog_bin(
    *,
    out_path: Path,
    mdi_ver: str,
    sorted_hashes: list[int],
    sorted_ids: list[int],
    byte_lengths: list[int],
    bucket_offsets: list[int],
    comp_bytes: bytes,
    max_bucket_uncomp: int,
    core_hash_set: set[int],
) -> None:
    icon_count = len(sorted_hashes)
    bucket_count = len(bucket_offsets) - 1
    bitset = bytearray((icon_count + 7) // 8)
    core_count = 0
    for idx, h in enumerate(sorted_hashes):
        if h in core_hash_set:
            bitset[idx >> 3] |= 1 << (idx & 7)
            core_count += 1
    if core_count != len(core_hash_set):
        raise RuntimeError(
            f"Core hash mismatch when writing catalog: {core_count} != {len(core_hash_set)}"
        )

    payload = bytearray()
    payload.extend(struct.pack(f"<{icon_count}I", *sorted_hashes))
    payload.extend(struct.pack(f"<{icon_count}H", *sorted_ids))
    payload.extend(struct.pack(f"<{icon_count}H", *byte_lengths))
    payload.extend(bitset)
    payload.extend(struct.pack(f"<{bucket_count + 1}I", *bucket_offsets))
    payload.extend(comp_bytes)
    sha_digest = hashlib.sha256(payload).digest()

    ver_bytes = mdi_ver.encode("ascii")[:8].ljust(8, b"\x00")
    header = struct.pack(
        CATALOG_HEADER_FMT,
        CATALOG_MAGIC,
        CATALOG_VERSION,
        BUCKET_ICONS,
        icon_count,
        core_count,
        bucket_count,
        max_bucket_uncomp,
        sha_digest,
        ver_bytes,
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + bytes(payload))
    print(
        f"Wrote {out_path}: {icon_count} total MDI v{mdi_ver} icons "
        f"({core_count} core), {(len(header) + len(payload)) / 1024:.1f} KB binary"
    )


def _read_full_catalog_bin(
    cat_path: Path,
) -> tuple[str, list[int], list[int], list[int], bytes, list[int], bytes, int]:
    raw = cat_path.read_bytes()
    if len(raw) < CATALOG_HEADER_SIZE:
        raise ValueError(f"{cat_path} too small")
    (
        magic,
        ver,
        b_icons,
        icon_count,
        _core_count,
        bucket_count,
        max_bucket_uncomp,
        exp_sha,
        ver_raw,
    ) = struct.unpack_from(CATALOG_HEADER_FMT, raw, 0)
    if magic != CATALOG_MAGIC or ver != CATALOG_VERSION or b_icons != BUCKET_ICONS:
        raise ValueError(f"Invalid header in {cat_path}")
    payload = raw[CATALOG_HEADER_SIZE:]
    if hashlib.sha256(payload).digest() != exp_sha:
        raise ValueError(f"SHA-256 mismatch in {cat_path}")
    off = 0
    hashes = list(struct.unpack_from(f"<{icon_count}I", payload, off))
    off += icon_count * 4
    ids = list(struct.unpack_from(f"<{icon_count}H", payload, off))
    off += icon_count * 2
    lengths = list(struct.unpack_from(f"<{icon_count}H", payload, off))
    off += icon_count * 2
    bs_len = (icon_count + 7) // 8
    bitset = payload[off : off + bs_len]
    off += bs_len
    offsets = list(struct.unpack_from(f"<{bucket_count + 1}I", payload, off))
    off += (bucket_count + 1) * 4
    comp_blob = payload[off:]
    if offsets[-1] != len(comp_blob):
        raise ValueError(f"Blob size mismatch in {cat_path}")
    mdi_ver = ver_raw.split(b"\x00", 1)[0].decode("ascii", errors="ignore").rstrip(".") or "7.4.47"
    return mdi_ver, hashes, ids, lengths, bitset, offsets, comp_blob, max_bucket_uncomp


def _reconstruct_studio_slugs() -> dict[int, str]:
    """Reconstruct `{hash: hyphenated-slug}` from sibling Studio `mdi-chunks.ts`."""
    if not SIBLING_STUDIO_CHUNKS.is_file():
        return {}
    ts_txt = SIBLING_STUDIO_CHUNKS.read_text(encoding="utf-8")
    m_pk = re.search(r"PACKED_MDI_CHUNKS[^=]*=\s*\[([\s\S]*?)\]", ts_txt)
    if not m_pk:
        return {}
    pairs = re.findall(r'"([^"]+)"|\'([^\']+)\'', m_pk.group(1))
    out: dict[int, str] = {}
    prev = ""
    for a, b in pairs:
        chunk = a or b
        for tok in chunk.split("|"):
            if not tok:
                continue
            prev = prev[: int(tok[0], 36)] + tok[1:]
            out[fnv1a_32(prev.replace("-", ""))] = prev
    return out


def _extract_cpp_arrays(
    txt: str,
) -> tuple[str, str, int, list[int], list[int], list[int], list[int], bytes]:
    m_sha = re.search(r"MDI_PACK_SHA256:\s*([0-9a-f]{64})", txt)
    m_cnt = re.search(r"MDI_ICON_COUNT:\s*(\d+)", txt)
    m_ver = re.search(r"@mdi/js v([0-9]+(?:\.[0-9]+)*)", txt)
    if not (m_sha and m_cnt):
        raise ValueError("Missing MDI_PACK_SHA256 / MDI_ICON_COUNT header in ui_mdi.cpp")

    def extract_array(name: str) -> list[int]:
        m = re.search(rf"{name}\[[^\]]+\]\s*=\s*\{{([^}}]+)\}};", txt)
        if not m:
            raise ValueError(f"Missing array {name}")
        return [
            int(clean, 0)
            for tok in m.group(1).replace("\n", " ").split(",")
            if (clean := tok.strip().rstrip("Uu"))
        ]

    return (
        m_ver.group(1) if m_ver else "7.4.47",
        m_sha.group(1),
        int(m_cnt.group(1)),
        extract_array("kMdiSortedHashes"),
        extract_array("kMdiSortedIconIds"),
        extract_array("kMdiIconByteLengths"),
        extract_array("kMdiBucketCompOffsets"),
        bytes(extract_array("kMdiCompBlob")),
    )


def _decode_all_bytecodes(
    hashes: list[int],
    ids: list[int],
    lengths: list[int],
    offsets: list[int],
    blob: bytes,
) -> dict[int, bytes]:
    icon_count = len(hashes)
    hash_by_id = {icon_id: h for h, icon_id in zip(hashes, ids, strict=True)}
    by_hash: dict[int, bytes] = {}
    bucket_count = len(offsets) - 1
    for b_idx in range(bucket_count):
        first_id = b_idx * BUCKET_ICONS
        last_id = min(icon_count, first_id + BUCKET_ICONS)
        exp_len = sum(lengths[first_id:last_id])
        raw = lzss_decompress(blob[offsets[b_idx] : offsets[b_idx + 1]], exp_len)
        off = 0
        for icon_id in range(first_id, last_id):
            bl = lengths[icon_id]
            bc = raw[off : off + bl]
            verify_bytecode_stream(bc)
            by_hash[hash_by_id[icon_id]] = bc
            off += bl
    return by_hash


def _select_core_items(
    by_hash: dict[int, bytes],
    slug_by_hash: dict[int, str],
) -> list[tuple[str, int, bytes]]:
    if slug_by_hash:
        valid_slugs = set(slug_by_hash.values())
        core_slugs = expand_core_slugs(valid_slugs)
        return [
            (slug, h, by_hash[h])
            for slug in core_slugs
            if (h := fnv1a_32(slug.replace("-", ""))) in by_hash
        ]
    out: list[tuple[str, int, bytes]] = []
    seen: set[int] = set()
    for base in CORE_MDI_BASE_SLUGS:
        for cand in (base, base[:-8] if base.endswith("-outline") else f"{base}-outline"):
            h = fnv1a_32(cand.replace("-", ""))
            if h in by_hash and h not in seen:
                seen.add(h)
                out.append((cand, h, by_hash[h]))
    return out


def build_from_mdi_js(src_path: Path, catalog_out: Path = SIBLING_HA_CATALOG) -> None:
    if src_path.suffix in (".tgz", ".gz"):
        with tarfile.open(src_path) as tf:
            mdi_f = tf.extractfile("package/mdi.js")
            pkg_f = tf.extractfile("package/package.json")
            if mdi_f is None or pkg_f is None:
                raise RuntimeError(
                    "Tarball missing package/mdi.js or package/package.json"
                )
            mdi_txt = mdi_f.read().decode("utf-8")
            pkg_txt = pkg_f.read().decode("utf-8")
            m_ver = re.search(r'"version"\s*:\s*"([^"]+)"', pkg_txt)
            mdi_ver = m_ver.group(1) if m_ver else "7.4.47"
    else:
        mdi_txt = src_path.read_text(encoding="utf-8")
        mdi_ver = "7.4.47"

    pairs = re.findall(r'export var (mdi\w+)\s*=\s*"([^"]+)"', mdi_txt)
    if len(pairs) < 7000:
        raise RuntimeError(f"Expected >= 7000 MDI icons, found {len(pairs)}")

    all_items: list[tuple[str, int, bytes]] = []
    by_hash: dict[int, bytes] = {}
    seen_hashes: dict[int, str] = {}
    for var_name, svg_d in pairs:
        slug_compact = var_name[3:].lower()
        h = fnv1a_32(slug_compact)
        if h == 0:
            raise RuntimeError(f"Zero hash for {slug_compact}")
        if h in seen_hashes:
            raise RuntimeError(f"FNV-1a collision: {slug_compact} vs {seen_hashes[h]}")
        seen_hashes[h] = slug_compact
        bc = encode_svg_path(svg_d)
        verify_bytecode_stream(bc)
        all_items.append((slug_compact, h, bc))
        by_hash[h] = bc

    core_items = _select_core_items(by_hash, _reconstruct_studio_slugs())
    core_hashes = _write_core_cpp(mdi_ver=mdi_ver, core_items=core_items)
    (
        sorted_hashes,
        sorted_ids,
        byte_lengths,
        bucket_offsets,
        comp_bytes,
        max_bucket_uncomp,
    ) = _pack_items_to_buckets(all_items)
    _write_full_catalog_bin(
        out_path=catalog_out,
        mdi_ver=mdi_ver,
        sorted_hashes=sorted_hashes,
        sorted_ids=sorted_ids,
        byte_lengths=byte_lengths,
        bucket_offsets=bucket_offsets,
        comp_bytes=comp_bytes,
        max_bucket_uncomp=max_bucket_uncomp,
        core_hash_set=core_hashes,
    )


def build_from_catalog(catalog_path: Path = SIBLING_HA_CATALOG) -> None:
    """Rebuild curated Core MDI Pack `ui_mdi.cpp` & refresh catalog `core_bitset` from `mdi_catalog.bin`."""
    (
        mdi_ver,
        hashes,
        ids,
        lengths,
        _old_bitset,
        offsets,
        comp_blob,
        max_bucket_uncomp,
    ) = _read_full_catalog_bin(catalog_path)
    by_hash = _decode_all_bytecodes(hashes, ids, lengths, offsets, comp_blob)
    core_items = _select_core_items(by_hash, _reconstruct_studio_slugs())
    core_hashes = _write_core_cpp(mdi_ver=mdi_ver, core_items=core_items)
    _write_full_catalog_bin(
        out_path=catalog_path,
        mdi_ver=mdi_ver,
        sorted_hashes=hashes,
        sorted_ids=ids,
        byte_lengths=lengths,
        bucket_offsets=offsets,
        comp_bytes=comp_blob,
        max_bucket_uncomp=max_bucket_uncomp,
        core_hash_set=core_hashes,
    )


def extract_catalog_from_legacy_cpp(catalog_out: Path = SIBLING_HA_CATALOG) -> None:
    """Bootstrap `mdi_catalog.bin` from a full 7,447-icon `ui_mdi.cpp` and emit Core `ui_mdi.cpp`."""
    txt = OUT_CPP.read_text(encoding="utf-8")
    mdi_ver, _sha, icon_count, hashes, ids, lengths, offsets, blob = _extract_cpp_arrays(txt)
    if icon_count < 7000:
        raise RuntimeError(f"ui_mdi.cpp has only {icon_count} icons; expected full >= 7000 catalog")
    by_hash = _decode_all_bytecodes(hashes, ids, lengths, offsets, blob)
    max_bucket_uncomp = max(
        sum(lengths[b : min(icon_count, b + BUCKET_ICONS)])
        for b in range(0, icon_count, BUCKET_ICONS)
    )
    core_items = _select_core_items(by_hash, _reconstruct_studio_slugs())
    core_hashes = _write_core_cpp(mdi_ver=mdi_ver, core_items=core_items)
    _write_full_catalog_bin(
        out_path=catalog_out,
        mdi_ver=mdi_ver,
        sorted_hashes=hashes,
        sorted_ids=ids,
        byte_lengths=lengths,
        bucket_offsets=offsets,
        comp_bytes=blob,
        max_bucket_uncomp=max_bucket_uncomp,
        core_hash_set=core_hashes,
    )


def check_committed() -> int:
    if not OUT_CPP.is_file():
        print(f"ERROR: {OUT_CPP} missing", file=sys.stderr)
        return 1
    if not RUNTIME_INC.is_file():
        print(f"ERROR: {RUNTIME_INC} missing", file=sys.stderr)
        return 1

    txt = OUT_CPP.read_text(encoding="utf-8")
    try:
        mdi_ver, expected_sha, icon_count, hashes, ids, lengths, offsets, blob = _extract_cpp_arrays(txt)
    except ValueError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    if not (MIN_CORE_ICONS <= icon_count <= MAX_CORE_ICONS):
        print(
            f"ERROR: Expected curated Core MDI pack ({MIN_CORE_ICONS}..{MAX_CORE_ICONS} icons), "
            f"got {icon_count}",
            file=sys.stderr,
        )
        return 1
    if len(hashes) != icon_count or len(ids) != icon_count or len(lengths) != icon_count:
        print("ERROR: Array length mismatch in ui_mdi.cpp", file=sys.stderr)
        return 1
    if any(hashes[i] >= hashes[i + 1] for i in range(icon_count - 1)):
        print("ERROR: kMdiSortedHashes is not strictly ascending", file=sys.stderr)
        return 1

    actual_sha = _compute_pack_sha256(hashes, ids, lengths, offsets, blob)
    if actual_sha != expected_sha:
        print("ERROR: SHA-256 mismatch in ui_mdi.cpp (hand-edited?)", file=sys.stderr)
        return 1

    hash_set = set(hashes)
    for base in CORE_MDI_BASE_SLUGS:
        h = fnv1a_32(base.replace("-", ""))
        if h not in hash_set:
            print(f"ERROR: Curated core slug mdi:{base} missing from ui_mdi.cpp", file=sys.stderr)
            return 1

    _decode_all_bytecodes(hashes, ids, lengths, offsets, blob)
    max_bucket_uncomp = max(
        sum(lengths[b : min(icon_count, b + BUCKET_ICONS)])
        for b in range(0, icon_count, BUCKET_ICONS)
    )
    expected_cpp = render_mdi_pack_cpp(
        mdi_ver=mdi_ver,
        sha_hex=expected_sha,
        icon_count=icon_count,
        bucket_count=len(offsets) - 1,
        max_bucket_uncomp=max_bucket_uncomp,
        sorted_hashes=hashes,
        sorted_ids=ids,
        byte_lengths=lengths,
        bucket_offsets=offsets,
        comp_blob=blob,
    )
    if txt != expected_cpp:
        print(
            "ERROR: ui_mdi.cpp is not byte-identical to render_mdi_pack_cpp() "
            "(run python tools/gen_mdi_pack.py)",
            file=sys.stderr,
        )
        return 1

    if SIBLING_HA_CATALOG.is_file():
        try:
            (
                _cver,
                cat_hashes,
                cat_ids,
                cat_lengths,
                cat_bitset,
                cat_offsets,
                cat_blob,
                _max_b,
            ) = _read_full_catalog_bin(SIBLING_HA_CATALOG)
        except ValueError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            return 1
        if len(cat_hashes) < 7000:
            print(
                f"ERROR: Full catalog {SIBLING_HA_CATALOG} has only {len(cat_hashes)} icons",
                file=sys.stderr,
            )
            return 1
        slug_map = _reconstruct_studio_slugs()
        if slug_map:
            want_slugs = expand_core_slugs(set(slug_map.values()))
            want_hashes = sorted(fnv1a_32(s.replace("-", "")) for s in want_slugs)
            if hashes != want_hashes:
                print(
                    "ERROR: ui_mdi.cpp hashes out of sync with CORE_MDI_BASE_SLUGS "
                    "(run python tools/gen_mdi_pack.py)",
                    file=sys.stderr,
                )
                return 1
        cat_core_hashes = sorted(
            h
            for idx, h in enumerate(cat_hashes)
            if (cat_bitset[idx >> 3] >> (idx & 7)) & 1
        )
        if cat_core_hashes != hashes:
            print(
                "ERROR: ui_mdi.cpp core hashes do not match mdi_catalog.bin core_bitset "
                "(run python tools/gen_mdi_pack.py)",
                file=sys.stderr,
            )
            return 1
        if any(cat_hashes[i] >= cat_hashes[i + 1] for i in range(len(cat_hashes) - 1)):
            print("ERROR: mdi_catalog.bin hashes are not strictly ascending", file=sys.stderr)
            return 1
        del cat_ids, cat_lengths, cat_offsets, cat_blob
    return 0
