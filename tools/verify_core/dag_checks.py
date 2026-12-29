"""Tarjan SCC include-graph cycle detector and coarse component/header boundary enforcement."""

from __future__ import annotations

import ast
import os
import re
from functools import cache
from pathlib import Path
from typing import Final

from .common import ROOT, iter_repo_files, strip_cpp_comments_cached

LOCAL_INC_RE: Final[re.Pattern[str]] = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
QUOTED_INC_RE: Final[re.Pattern[str]] = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)


@cache
def _resolve_local_include_cached(parent_abs: str, inc_spec: str) -> Path | None:
    """Resolve a quoted `#include "..."` to an in-repo header/source path if one exists."""
    root_abs = os.path.abspath(ROOT)
    search_bases = (
        parent_abs,
        os.path.join(root_abs, "include"),
        os.path.join(root_abs, "components", "latter_core"),
        os.path.join(root_abs, "components", "latter_ui"),
        os.path.join(root_abs, "components", "latter_beacon"),
    )
    for base in search_bases:
        cand_abs = os.path.normpath(os.path.join(base, inc_spec))
        if cand_abs.startswith(root_abs + os.sep) and os.path.isfile(cand_abs):
            return Path(cand_abs)
    return None


def _resolve_local_include(src_path: Path, inc_spec: str) -> Path | None:
    """Resolve a quoted `#include "..."` to an in-repo header/source path if one exists."""
    return _resolve_local_include_cached(os.path.abspath(src_path.parent), inc_spec)


def _tarjan_sccs(graph: dict[str, set[str]]) -> list[list[str]]:
    """Compute Tarjan strongly connected components returning cycles (`len > 1` or self-loop)."""
    index = 0
    indices: dict[str, int] = {}
    lowlink: dict[str, int] = {}
    stack: list[str] = []
    on_stack: set[str] = set()
    cycles: list[list[str]] = []

    def strongconnect(node: str) -> None:
        nonlocal index
        indices[node] = index
        lowlink[node] = index
        index += 1
        stack.append(node)
        on_stack.add(node)

        for nxt in sorted(graph.get(node, ())):
            if nxt not in indices:
                strongconnect(nxt)
                lowlink[node] = min(lowlink[node], lowlink[nxt])
            elif nxt in on_stack:
                lowlink[node] = min(lowlink[node], indices[nxt])

        if lowlink[node] == indices[node]:
            scc: list[str] = []
            while True:
                w = stack.pop()
                on_stack.remove(w)
                scc.append(w)
                if w == node:
                    break
            if len(scc) > 1 or node in graph.get(node, ()):
                cycles.append(sorted(scc))

    for vertex in sorted(graph):
        if vertex not in indices:
            strongconnect(vertex)
    return cycles


def verify_include_dag_no_cycles(failures: list[str]) -> None:
    """Build `#include "..."` graph across `include/` and `components/` and assert zero SCC cycles."""
    cpp_files = [
        p
        for base in (ROOT / "include", ROOT / "components")
        for p in iter_repo_files(base)
        if p.suffix.lower() in {".h", ".hpp", ".cpp"}
    ]
    graph: dict[str, set[str]] = {}
    for path in cpp_files:
        rel = path.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments_cached(path)
        edges: set[str] = set()
        for match in QUOTED_INC_RE.finditer(clean):
            resolved = _resolve_local_include(path, match.group(1))
            if resolved is not None:
                edges.add(resolved.relative_to(ROOT).as_posix())
        graph[rel] = edges

    failures.extend(
        f"[DAG CYCLE] Circular #include dependency detected: {' <-> '.join(cyc)}"
        for cyc in _tarjan_sccs(graph)
    )


def verify_flat_component_sources(failures: list[str]) -> None:
    """Ban subdirectories containing `.cpp`/`.c` under `components/*` (`recursive_sources = False`)."""
    comp_root = ROOT / "components"
    if not comp_root.is_dir():
        return
    for comp_dir in sorted(p for p in comp_root.iterdir() if p.is_dir()):
        for src in iter_repo_files(comp_dir):
            if src.suffix.lower() in {".cpp", ".c"} and src.parent != comp_dir:
                rel = src.relative_to(ROOT).as_posix()
                failures.append(
                    f"[FLAT COMPONENT SOURCES] {rel} is in a component subdirectory; "
                    f"ESPHome ComponentManifest has recursive_sources=False — place directly in components/{comp_dir.name}/"
                )


def _check_ui_header_boundaries(failures: list[str]) -> None:
    """Keep `include/ui_*.h` host-compilable: only `ui_esphome_display.h` may include `esphome/*` or `hal_*.h`
    (with guarded `esphome/core/defines.h` permitted in `ui_panel_traits.h` for `latter_core:` trait macros)."""
    for hdr in sorted((ROOT / "include").glob("ui_*.h")):
        if hdr.name == "ui_esphome_display.h":
            continue
        rel = hdr.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments_cached(hdr)
        incs = [m.group(1) for m in LOCAL_INC_RE.finditer(clean)]

        for spec in incs:
            if spec.startswith("esphome/"):
                if hdr.name == "ui_panel_traits.h" and spec == "esphome/core/defines.h":
                    continue
                failures.append(
                    f"[DAG LAYER] {rel} includes esphome/* header '{spec}' (only ui_esphome_display.h may include esphome/*)"
                )
        if any(Path(spec).name.startswith("hal_") for spec in incs):
            failures.append(
                f"[DAG LAYER] {rel} includes hal_*.h (only ui_esphome_display.h bridge may include hal_*.h)"
            )


def _check_core_to_ui_inversion(failures: list[str]) -> None:
    """Ensure `latter_core`, `latter_beacon`, `include/state/*`, `include/hal_*`, and non-UI headers never depend on `latter_ui`."""
    core_files: list[Path] = [
        p
        for p in iter_repo_files(ROOT / "include")
        if p.suffix.lower() in {".h", ".hpp"} and not p.name.startswith("ui_")
    ] + [
        p
        for p in iter_repo_files(ROOT / "components" / "latter_core")
        if p.suffix.lower() in {".h", ".hpp", ".cpp"}
    ]
    ui_beacon_files = [
        p
        for p in iter_repo_files(ROOT / "components" / "latter_beacon")
        if p.suffix.lower() in {".h", ".hpp", ".cpp"}
    ]
    for path in core_files + ui_beacon_files:
        rel = path.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments_cached(path)
        for match in LOCAL_INC_RE.finditer(clean):
            target_name = Path(match.group(1)).name
            if target_name.startswith("ui_"):
                failures.append(
                    f"[DAG INVERSION] {rel} includes UI header '{match.group(1)}' (latter_core/latter_beacon must not depend on latter_ui)"
                )
        if rel == "include/latter_runtime_iface.h":
            if re.search(r"\blatter_ui::", clean):
                failures.append(
                    f"[DAG INVERSION] {rel} references latter_ui:: directly (must remain a pure core interface)"
                )
        elif re.search(r"\bvoid\s+mark_dirty_(?:full|band)\s*\(|\blatter_ui::mark_dirty_(?:full|band)\s*\(", clean):
            failures.append(
                f"[DAG INVERSION] {rel} forward-declares or calls latter_ui::mark_dirty_* "
                "(use ui_bridge().mark_dirty_full())"
            )
        if re.search(r"\bnamespace\s+latter_ui\b", clean):
            failures.append(
                f"[NAMESPACE BOUNDARY] {rel} defines namespace latter_ui inside latter_core/latter_beacon (use namespace latter_core)"
            )


def _check_ui_cpp_boundaries(failures: list[str]) -> None:
    """Enforce coarse hardware/action isolation and cross-page independence inside `components/latter_ui/`."""
    ui_dir = ROOT / "components" / "latter_ui"
    if not ui_dir.is_dir():
        return

    for path in sorted(ui_dir.glob("*.cpp")):
        name = path.name
        rel = path.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments_cached(path)
        incs = [m.group(1) for m in LOCAL_INC_RE.finditer(clean)]
        inc_names = {Path(spec).name for spec in incs}

        if name not in {"ui_gfx.cpp", "ui_mdi.cpp"} and any(
            spec in {"esp_heap_caps.h", "driver/ppa.h", "esp_async_memcpy.h", "esp_cache.h"} for spec in incs
        ):
            failures.append(
                f"[DAG LAYER] {rel} includes ESP-IDF heap/DMA header directly (use ui_psram_* in ui_gfx.h)"
            )

        if name == "ui_gfx.cpp" and re.search(r"\bsky_base_cache_drop\s*\(", clean):
            failures.append(
                "[DAG LAYER] components/latter_ui/ui_gfx.cpp must not reference sky_base_cache_drop() directly "
                "(use register_psram_cache_evictor / evict_registered_psram_caches)"
            )
        if name == "page_system.cpp" and "esphome_bridge.h" in inc_names:
            failures.append("[DAG LAYER] components/latter_ui/page_system.cpp must not include esphome_bridge.h")
        if name.startswith("page_music") and "latter_actions.h" in inc_names:
            failures.append(f"[DAG LAYER] {rel} must not include latter_actions.h")
        if name.startswith("page_") and name != "page_router.cpp":
            other_pages = sorted(n for n in inc_names if n.startswith("page_") and n.endswith(".cpp"))
            if other_pages:
                failures.append(f"[DAG LAYER] {rel} includes sibling page .cpp: {other_pages}")


def _extract_string_tuple_var(tree: ast.Module, var_name: str, suffix: str) -> list[str]:
    out: list[str] = []
    for node in tree.body:
        if isinstance(node, (ast.Assign, ast.AnnAssign)):
            targets = node.targets if isinstance(node, ast.Assign) else [node.target]
            if any(isinstance(t, ast.Name) and t.id == var_name for t in targets) and node.value is not None:
                out.extend(
                    elt.value
                    for elt in ast.walk(node.value)
                    if isinstance(elt, ast.Constant) and isinstance(elt.value, str) and elt.value.endswith(suffix)
                )
    return out


def _check_ui_headers_manifest(failures: list[str]) -> None:
    """Verify `components/latter_ui/__init__.py` STAGED_HEADERS & GLOBAL_YAML_INCLUDES match disk 1:1."""
    init_py = ROOT / "components" / "latter_ui" / "__init__.py"
    if not init_py.is_file():
        failures.append("[UI MANIFEST] components/latter_ui/__init__.py missing")
        return
    tree = ast.parse(init_py.read_text(encoding="utf-8"), filename="components/latter_ui/__init__.py")
    staged_hdrs = _extract_string_tuple_var(tree, "STAGED_HEADERS", ".h")
    if len(staged_hdrs) != len(set(staged_hdrs)):
        failures.append("[UI MANIFEST] components/latter_ui/__init__.py STAGED_HEADERS contains duplicates")
    on_disk_hdrs = sorted(p.name for p in (ROOT / "include").glob("ui_*.h"))
    if sorted(staged_hdrs) != on_disk_hdrs:
        missing = sorted(set(on_disk_hdrs) - set(staged_hdrs))
        extra = sorted(set(staged_hdrs) - set(on_disk_hdrs))
        failures.append(
            f"[UI MANIFEST] components/latter_ui/__init__.py STAGED_HEADERS mismatch: missing={missing}, extra={extra}"
        )

    global_incs = _extract_string_tuple_var(tree, "GLOBAL_YAML_INCLUDES", ".h")
    if not global_incs or len(global_incs) != len(set(global_incs)):
        failures.append("[UI MANIFEST] components/latter_ui/__init__.py GLOBAL_YAML_INCLUDES must be non-empty/unique")
    elif not set(global_incs) <= set(staged_hdrs) or global_incs != ["ui_esphome_display.h"]:
        failures.append(
            f"[UI MANIFEST] components/latter_ui/__init__.py GLOBAL_YAML_INCLUDES expected ['ui_esphome_display.h'], "
            f"got {global_incs}"
        )

    init_txt = init_py.read_text(encoding="utf-8")
    m_hot = re.search(r"latter_ui/\(([^)]+)\)\\\\\.cpp\$", init_txt)
    if not m_hot:
        failures.append("[UI MANIFEST] components/latter_ui/__init__.py missing _HOT_UI_OPT_CMAKE TU allowlist regex")
    else:
        ui_dir = ROOT / "components" / "latter_ui"
        hot_tus = [tu.strip() for tu in m_hot.group(1).split("|") if tu.strip()]
        if not hot_tus or len(hot_tus) != len(set(hot_tus)):
            failures.append("[UI MANIFEST] _HOT_UI_OPT_CMAKE TU allowlist must be non-empty and unique")
        for tu in hot_tus:
            if not (ui_dir / f"{tu}.cpp").is_file():
                failures.append(
                    f"[UI MANIFEST] _HOT_UI_OPT_CMAKE lists non-existent TU 'components/latter_ui/{tu}.cpp'"
                )


def _check_core_headers_manifest(failures: list[str]) -> None:
    """Verify `components/latter_core/__init__.py` STAGED_HEADERS & GLOBAL_YAML_INCLUDES match disk 1:1."""
    init_py = ROOT / "components" / "latter_core" / "__init__.py"
    if not init_py.is_file():
        failures.append("[CORE MANIFEST] components/latter_core/__init__.py missing")
        return
    tree = ast.parse(init_py.read_text(encoding="utf-8"), filename="components/latter_core/__init__.py")
    staged_hdrs = _extract_string_tuple_var(tree, "STAGED_HEADERS", ".h")
    if len(staged_hdrs) != len(set(staged_hdrs)):
        failures.append("[CORE MANIFEST] components/latter_core/__init__.py STAGED_HEADERS contains duplicates")
    inc_root = ROOT / "include"
    on_disk_hdrs = sorted(
        p.relative_to(inc_root).as_posix()
        for p in iter_repo_files(inc_root)
        if p.suffix.lower() == ".h" and not p.name.startswith("ui_")
    )
    if sorted(staged_hdrs) != on_disk_hdrs:
        missing = sorted(set(on_disk_hdrs) - set(staged_hdrs))
        extra = sorted(set(staged_hdrs) - set(on_disk_hdrs))
        failures.append(
            f"[CORE MANIFEST] components/latter_core/__init__.py STAGED_HEADERS mismatch: "
            f"missing={missing}, extra={extra}"
        )
    if "latter_traits.h" not in staged_hdrs:
        failures.append("[CORE MANIFEST] components/latter_core/__init__.py STAGED_HEADERS missing latter_traits.h")
    elif "hal_manifest.h" in staged_hdrs and staged_hdrs.index("latter_traits.h") > staged_hdrs.index("hal_manifest.h"):
        failures.append("[CORE MANIFEST] STAGED_HEADERS must list latter_traits.h before hal_manifest.h")

    global_incs = _extract_string_tuple_var(tree, "GLOBAL_YAML_INCLUDES", ".h")
    if not global_incs or len(global_incs) != len(set(global_incs)):
        failures.append(
            "[CORE MANIFEST] components/latter_core/__init__.py GLOBAL_YAML_INCLUDES must be non-empty/unique"
        )
    elif not set(global_incs) <= set(staged_hdrs):
        extra_g = sorted(set(global_incs) - set(staged_hdrs))
        failures.append(
            f"[CORE MANIFEST] components/latter_core/__init__.py GLOBAL_YAML_INCLUDES not in STAGED_HEADERS: {extra_g}"
        )


def _check_bridge_containment(failures: list[str]) -> None:
    """Contain upstream private-member accessors (`BridgeRob`, `DispBufferAccessor`) to their bridge TUs."""
    allowed_paths = {
        "BridgeRob": "components/latter_core/esphome_bridge.cpp",
        "DispBufferAccessor": "include/ui_esphome_display.h",
    }
    patterns = {tok: re.compile(rf"\b{tok}\b") for tok in allowed_paths}
    for base in (ROOT / "include", ROOT / "components"):
        for path in iter_repo_files(base):
            if path.suffix.lower() not in {".h", ".hpp", ".cpp"}:
                continue
            rel = path.relative_to(ROOT).as_posix()
            clean = strip_cpp_comments_cached(path)
            for tok, pat in patterns.items():
                if rel != allowed_paths[tok] and pat.search(clean):
                    failures.append(
                        f"[BRIDGE CONTAINMENT] {rel} references '{tok}' (contained strictly to {allowed_paths[tok]})"
                    )


def verify_dag_and_layers(failures: list[str]) -> None:
    """Run all DAG cycle, flat-source, and coarse component/header boundary gates."""
    verify_flat_component_sources(failures)
    verify_include_dag_no_cycles(failures)
    _check_ui_header_boundaries(failures)
    _check_core_to_ui_inversion(failures)
    _check_ui_cpp_boundaries(failures)
    _check_bridge_containment(failures)
    _check_core_headers_manifest(failures)
    _check_ui_headers_manifest(failures)
