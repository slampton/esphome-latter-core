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
    "ui_app_registry.h",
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

# On 8 MB PSRAM ESP32-S3 builds (`compiler_optimization: SIZE`), reclaim ~600 KB of XIP PSRAM
# globally with -Os while keeping the 13 self-contained hot pixel/raster TUs at -O2.
_HOT_UI_OPT_CMAKE = r"""function(_latter_ui_optimize_hot_tus)
  if(CONFIG_COMPILER_OPTIMIZATION_SIZE)
    set(_latter_lib "${COMPONENT_LIB}")
    if(NOT _latter_lib AND COMMAND idf_component_get_property)
      idf_component_get_property(_latter_lib src COMPONENT_LIB)
    endif()
    if(_latter_lib AND TARGET ${_latter_lib})
      get_target_property(_latter_ui_srcs ${_latter_lib} SOURCES)
      set(_latter_ui_o2_count 0)
      foreach(_latter_s IN LISTS _latter_ui_srcs)
        if(_latter_s MATCHES "(^|/)latter_ui/(ui_gfx|ui_gfx_text_art|ui_widgets_icons_chrome|weather_sky_fx|ui_mdi|overlay_voice_assistant|overlay_va_waves|overlay_va_volumetric|overlay_va_character|screensaver_fx|clock_faces|clock_nixie|page_cameras)\\.cpp$")
          set_property(SOURCE "${_latter_s}" APPEND PROPERTY COMPILE_OPTIONS "-O2")
          set_property(SOURCE "${_latter_s}" PROPERTY SKIP_PRECOMPILE_HEADERS ON)
          math(EXPR _latter_ui_o2_count "${_latter_ui_o2_count} + 1")
        endif()
      endforeach()
      if(_latter_ui_o2_count GREATER 0)
        message(STATUS "Latter UI: compiling ${_latter_ui_o2_count} hot render TUs with -O2 under SIZE build")
      endif()
    endif()
  endif()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} CALL _latter_ui_optimize_hot_tus)"""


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
    if CORE.is_esp32:
        from esphome.components import esp32

        esp32.add_src_cmake(_HOT_UI_OPT_CMAKE)

    if "display" in (CORE.config or {}):
        cg.add_global(
            cg.RawStatement('#include "esphome/components/latter_ui/latter_ui_bridge.h"')
        )
        bridge = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(bridge, config)
        CORE.add_job(_wire_latter_ui_bridge, bridge)
