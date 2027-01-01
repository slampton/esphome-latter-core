"""Latter UI component: stages C++20 UI headers, compiles UI, and wires LatterUiBridge."""

from __future__ import annotations

from pathlib import Path
from typing import Any

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.core import CORE, CoroPriority, coroutine_with_priority

CODEOWNERS = ["@slampton"]
DEPENDENCIES = ["latter_core"]

latter_ui_ns = cg.global_ns.namespace("latter_ui")
LatterUiBridge = latter_ui_ns.class_("LatterUiBridge", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(LatterUiBridge),
    }
).extend(cv.COMPONENT_SCHEMA)

# All Latter UI C++20 headers staged into ESPHome's build src/ tree.
STAGED_HEADERS: tuple[str, ...] = (
    # Pure C++20 UI Leaves (color, surface, geometry & hit-table contracts)
    "ui_panel_traits.h",
    "ui_scale.h",
    "ui_color.h",
    "ui_surface.h",
    "ui_widget_ids.h",
    "ui_panel_metrics.h",
    "ui_hit_table.h",
    "ui_page_geoms.h",
    "ui_types.h",
    # Pure C++20 UI Infrastructure (GFX, icons, layout, widgets, compositor & pages)
    "ui_mdi.h",
    "ui_touch_recognizer.h",
    "ui_dirty_band.h",
    "ui_app_module.h",
    "ui_frame_context.h",
    "ui_cadence.h",
    "ui_gfx.h",
    "ui_layout.h",
    "ui_widgets.h",
    "ui_tile_grid.h",
    "ui_control_grid.h",
    "ui_compositor.h",
    "ui_pages.h",
    # Touch Engine & ESPHome Display Bridge
    "ui_touch_engine.h",
    "ui_esphome_display.h",
)

# Minimal global `#include` set emitted into main.cpp for YAML lambdas
# (`ui_esphome_display.h` transitively includes the full UI API required by `modules/gui.yaml`).
GLOBAL_YAML_INCLUDES: tuple[str, ...] = (
    "ui_esphome_display.h",
)

# Hot pixel/raster TUs carry inline `LATTER_HOT_PIXEL` (`[[gnu::optimize("O2")]]`) attributes directly
# on their pixel kernels so global `-Os` (`compiler_optimization: SIZE`) stays compact on 8 MB S3 XIP
# PSRAM without per-file CMake `-O2` or `SKIP_PRECOMPILE_HEADERS` overrides.
_HOT_UI_PIXEL_TUS_RE = (
    r"(^|/)latter_ui/(ui_gfx|ui_gfx_text_art|weather_sky_fx|ui_mdi|"
    r"overlay_va_waves|overlay_va_volumetric|overlay_va_character|"
    r"screensaver_fx|clock_nixie)\\.cpp$"
)


def _resolve_fixed_frame_endian_mode(full_cfg: dict[str, Any]) -> int:
    """Resolve compile-time RGB565 framebuffer endian mode (1=LE mipi_dsi, 2=BE mipi_spi, 0=runtime probe)."""
    entries = full_cfg.get("display")
    if entries is None:
        return 0
    items = [entries] if isinstance(entries, dict) else (list(entries) if isinstance(entries, list) else [])
    for entry in items:
        if not isinstance(entry, dict):
            continue
        cid = entry.get(CONF_ID)
        if cid is not None and str(cid) != "disp1":
            continue
        plat = str(entry.get("platform", "")).strip().lower()
        if plat == "mipi_dsi":
            return 1
        if plat == "mipi_spi":
            byte_order = str(entry.get("byte_order", "big_endian")).strip().lower()
            return 1 if byte_order in ("little_endian", "little") else 2
    return 0


def _copy_if_changed(src_file: Path, dst_file: Path) -> None:
    """Copy header bytes only when changed to preserve Ninja incremental build caches."""
    src_bytes = src_file.read_bytes()
    if dst_file.is_file() and dst_file.read_bytes() == src_bytes:
        return
    dst_file.parent.mkdir(parents=True, exist_ok=True)
    dst_file.write_bytes(src_bytes)


def _stage_ui_headers() -> None:
    """Copy Latter UI C++20 headers into the build src/ directory and emit minimal global includes."""
    comp_dir = Path(__file__).resolve().parent
    repo_root = comp_dir.parent.parent
    inc_dir = repo_root / "include"
    if not inc_dir.is_dir():
        inc_dir = repo_root

    dst_src_dir = Path(CORE.relative_src_path(""))
    dst_src_dir.mkdir(parents=True, exist_ok=True)

    for hdr in STAGED_HEADERS:
        src_file = comp_dir / hdr
        if not src_file.is_file():
            src_file = inc_dir / hdr
        if not src_file.is_file():
            src_file = repo_root / hdr
        if not src_file.is_file():
            raise cv.Invalid(f"Missing required Latter UI header: {hdr}")
        dst_file = Path(CORE.relative_src_path(hdr))
        _copy_if_changed(src_file, dst_file)

    for inc_file in sorted(comp_dir.glob("*.inc")):
        _copy_if_changed(
            inc_file,
            Path(CORE.relative_src_path(f"esphome/components/latter_ui/{inc_file.name}")),
        )

    for hdr in GLOBAL_YAML_INCLUDES:
        cg.add_global(cg.RawStatement(f'#include "{hdr}"'))


def _find_ui_id(full_cfg: dict[str, Any], section: str, target_id: str) -> Any:
    entries = full_cfg.get(section)
    if entries is None:
        return None
    items = [entries] if isinstance(entries, dict) else (list(entries) if isinstance(entries, list) else [])
    for entry in items:
        if isinstance(entry, dict):
            cid = entry.get(CONF_ID)
            if cid is not None and str(cid) == target_id:
                return cid
    return None


@coroutine_with_priority(getattr(CoroPriority, "LATE", -100.0))
async def _wire_latter_ui_bridge(bridge: Any) -> None:
    """Bind disp1, theme_primary, online images & optional fallback touchscreen into LatterUiBridge."""
    full_cfg = CORE.config or {}
    if (disp_id := _find_ui_id(full_cfg, "display", "disp1")) is not None:
        disp = await cg.get_variable(disp_id)
        cg.add(bridge.bind_display(disp))
    if (theme_id := _find_ui_id(full_cfg, "color", "theme_primary")) is not None:
        theme = await cg.get_variable(theme_id)
        cg.add(bridge.bind_theme_primary(cg.RawExpression(f"&{theme}")))
    for slot_idx, img_name in enumerate(
        ("remote_album_art", "home_wallpaper_art", "screensaver_photo_art", "camera_snapshot_art")
    ):
        if (img_id := _find_ui_id(full_cfg, "image", img_name)) is not None:
            img_var = await cg.get_variable(img_id)
            cg.add(bridge.bind_online_image_release(slot_idx, img_var))
    if (ts_id := _find_ui_id(full_cfg, "touchscreen", "touch_screen")) is not None:
        ts_var = await cg.get_variable(ts_id)
        cg.add(bridge.bind_fallback_touchscreen(ts_var))


async def to_code(config: dict[str, Any]) -> None:
    """ESPHome component code generation hook."""
    _stage_ui_headers()
    full_cfg = CORE.config or {}
    if CORE.is_esp32:
        cg.add_define("LATTER_FIXED_FRAME_ENDIAN_MODE", _resolve_fixed_frame_endian_mode(full_cfg))

    if "display" in full_cfg:
        cg.add_global(
            cg.RawStatement('#include "esphome/components/latter_ui/latter_ui_bridge.h"')
        )
        bridge = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(bridge, config)
        CORE.add_job(_wire_latter_ui_bridge, bridge)
