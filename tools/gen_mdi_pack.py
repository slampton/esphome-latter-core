#!/usr/bin/env python3
"""Compile or verify the Core MDI Pack (`ui_mdi.cpp`) and full binary catalog (`mdi_catalog.bin`).

Compiles Pictogrammers Material Design Icons (@mdi/js, Apache-2.0) into:
  1. `components/latter_ui/ui_mdi.cpp` — curated Core MDI Pack (~400 icons, ~45 KB .rodata)
     plus bounded 64-icon PSRAM LRU dynamic cache & 4x AA scanline rasterizer.
  2. `../ha-latter/custom_components/latter/data/mdi_catalog.bin` — full 7,447-icon
     SHA-256-verified binary Bezier bytecode catalog for on-demand `icon_pack` pushes.

Usage:
  python tools/gen_mdi_pack.py --from-mdi-js <mdi.js | mdi_js.tgz>
  python tools/gen_mdi_pack.py --from-catalog
  python tools/gen_mdi_pack.py --extract-catalog
  python tools/gen_mdi_pack.py --sync-runtime
  python tools/gen_mdi_pack.py --check
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


def main() -> int:
    tools_dir = Path(__file__).resolve().parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    from mdi_pack.catalog_sync import (  # noqa: PLC0415, RUF100
        build_from_catalog,
        build_from_mdi_js,
        check_committed,
        extract_catalog_from_legacy_cpp,
        sync_runtime,
    )

    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--from-mdi-js",
        type=Path,
        help="Path to @mdi/js mdi.js or npm tarball",
    )
    ap.add_argument(
        "--from-catalog",
        action="store_true",
        help="Rebuild curated Core MDI Pack ui_mdi.cpp from committed ha-latter mdi_catalog.bin",
    )
    ap.add_argument(
        "--extract-catalog",
        action="store_true",
        help="Bootstrap mdi_catalog.bin from a full 7,447-icon ui_mdi.cpp and emit Core ui_mdi.cpp",
    )
    ap.add_argument(
        "--sync-runtime",
        action="store_true",
        help="Sync C++ runtime template into committed ui_mdi.cpp",
    )
    ap.add_argument(
        "--check",
        action="store_true",
        help="Verify committed Core ui_mdi.cpp and sibling mdi_catalog.bin integrity",
    )
    args = ap.parse_args()
    if args.from_mdi_js:
        build_from_mdi_js(args.from_mdi_js)
        return check_committed()
    if args.from_catalog:
        build_from_catalog()
        return check_committed()
    if args.extract_catalog:
        extract_catalog_from_legacy_cpp()
        return check_committed()
    if args.sync_runtime:
        sync_runtime()
        return check_committed()
    if args.check:
        return check_committed()
    ap.error("Pass --from-mdi-js <path>, --from-catalog, --extract-catalog, --sync-runtime, or --check")
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
