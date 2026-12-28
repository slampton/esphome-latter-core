#!/usr/bin/env python3
"""Cross-platform static architecture, DAG, HAL, UI, protocol, and C++20 host verifier for esphome-latter-core.

Usage:
    python tools/verify_core.py                                      # Full static + DAG + tools + 9-geom C++20 tests
    python tools/verify_core.py --fast                               # Fast static/AST/DAG pass (skips subprocesses)
    python tools/verify_core.py --py-tools-only                      # Run Python protocol/board/sound/MDI checks only
    python tools/verify_core.py --host-tests-only                    # Compile & run 9-geometry C++20 host binaries
    python tools/verify_core.py --host-tests-only --quick-geoms      # Fast 4-geometry inner loop (incremental cache)
    python tools/verify_core.py --host-tests-only --filter touch     # Filter C++20 host test suites by substring
    python tools/verify_core.py --syntax-only                        # YAML lambda, beacon & C++20 trait-matrix gates
"""

from __future__ import annotations

import argparse
import os
import sys

from verify_core.board_hal_checks import verify_board_hal_and_security
from verify_core.contract_checks import verify_contract_limits_and_budgets
from verify_core.dag_checks import verify_dag_and_layers
from verify_core.static_repo_checks import verify_static_repo_invariants
from verify_core.subprocess_gates import parse_geom_shard, run_subprocess_gates
from verify_core.ui_checks import verify_device_ui_and_accessibility
from verify_core.yaml_cpp_checks import verify_yaml_cpp_and_ids


def _select_mode_label(args: argparse.Namespace, *, fast_mode: bool) -> str:
    if args.py_tools_only:
        return "Python protocol/boards/sounds/MDI checks"
    if args.host_tests_only:
        geom_lbl = "4-geometry quick" if args.quick_geoms else "9-geometry"
        shard_lbl = f" [shard {args.geom_shard}]" if args.geom_shard else ""
        filt_lbl = f" [filter={args.filter}]" if args.filter else ""
        return f"{geom_lbl} C++20 host unit tests{shard_lbl}{filt_lbl}"
    if args.syntax_only:
        return "YAML lambda, beacon & C++20 trait-matrix syntax gates"
    if fast_mode:
        return "fast static + Tarjan DAG"
    geom_lbl = "4-geometry quick" if args.quick_geoms else "9-geometry"
    return f"full static + Tarjan DAG + protocol/boards/sounds + {geom_lbl} C++20 host tests"


def main(argv: list[str] | None = None) -> int:
    """Entry point for `tools/verify_core.py`."""
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("--fast", action="store_true", help="Run fast static/AST/DAG checks only.")
    ap.add_argument(
        "--py-tools-only",
        action="store_true",
        help="Run Python protocol/board/bringup/sound/MDI tool checks only.",
    )
    ap.add_argument(
        "--host-tests-only",
        action="store_true",
        help="Compile and run the C++20 host test binaries only.",
    )
    ap.add_argument(
        "--syntax-only",
        action="store_true",
        help="Run YAML lambda, beacon, and Core/UI C++20 trait-matrix syntax gates only.",
    )
    ap.add_argument(
        "--geom-shard",
        metavar="K/N",
        help="Partition host geometry tests to 1-based shard K of N (e.g. 1/3).",
    )
    ap.add_argument(
        "--quick-geoms",
        action="store_true",
        help="Run 4 maximally-distinct geometries (466R, 320x480, 720x720, 1280x800) for fast iteration.",
    )
    ap.add_argument(
        "--filter",
        metavar="SUITES",
        help="Comma-separated case-insensitive suite substring filter forwarded to host test binaries.",
    )
    ap.add_argument(
        "--no-cache",
        action="store_true",
        help="Disable persistent local host_test_cache object and binary caching.",
    )
    args = ap.parse_args(argv)
    fast_mode = args.fast or os.environ.get("LATTER_VERIFY_FAST") == "1"

    try:
        geom_shard = parse_geom_shard(args.geom_shard) if args.geom_shard else None
    except ValueError as exc:
        ap.error(str(exc))

    failures: list[str] = []

    if args.py_tools_only:
        run_subprocess_gates(failures, run_py_tools=True, run_host_tests=False, run_syntax=False)
    elif args.host_tests_only:
        run_subprocess_gates(
            failures,
            run_py_tools=False,
            run_host_tests=True,
            run_syntax=False,
            geom_shard=geom_shard,
            quick_geoms=args.quick_geoms,
            suite_filter=args.filter,
            no_cache=args.no_cache,
        )
    elif args.syntax_only:
        run_subprocess_gates(
            failures,
            run_py_tools=False,
            run_host_tests=False,
            run_syntax=True,
            no_cache=args.no_cache,
        )
    else:
        verify_dag_and_layers(failures)
        verify_static_repo_invariants(failures)
        verify_contract_limits_and_budgets(failures)
        verify_board_hal_and_security(failures)
        verify_device_ui_and_accessibility(failures)
        verify_yaml_cpp_and_ids(failures)
        if not fast_mode:
            run_subprocess_gates(
                failures,
                run_py_tools=True,
                run_host_tests=True,
                run_syntax=True,
                geom_shard=geom_shard,
                quick_geoms=args.quick_geoms,
                suite_filter=args.filter,
                no_cache=args.no_cache,
            )

    if failures:
        print(f"verify_core.py FAILED ({len(failures)} issue(s)):")
        for item in failures:
            print(f"  - {item}")
        return 1

    mode_lbl = _select_mode_label(args, fast_mode=fast_mode)
    print(f"verify_core.py PASSED ({mode_lbl}, 0 issues)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
