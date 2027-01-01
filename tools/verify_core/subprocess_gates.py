"""Subprocess tool gates, 1-core + 9-UI-geometry ASan/UBSan/-Werror host test runner, and trait matrix checks."""

from __future__ import annotations

import ast
import contextlib
import functools
import os
import re
import shutil
import sys
import tempfile
from concurrent.futures import Future, ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path
from typing import Final

from .common import ROOT, run_trusted_cmd, strip_cpp_comments
from .host_cache import (
    HOST_CACHE_DIR,
    HeaderDigestIndex,
    atomic_store_file,
    cache_enabled,
    cached_bin_path,
    cached_obj_path,
    capture_msvc_env,
    compute_bin_key,
    compute_obj_key,
    find_msvc_vcvars,
    get_gpp_banner,
    make_unique_tmp_path,
    prune_host_cache,
)
from .yaml_cpp_checks import write_yaml_full_lambdas_syntax_harness

ESP32_ONLY_CORE_TUS: Final[frozenset[str]] = frozenset(
    {
        "audio_es8311.cpp",
        "esphome_bridge.cpp",
        "imu_qmi8658.cpp",
        "latter_runtime.cpp",
        "latter_runtime_audio.cpp",
        "latter_runtime_media.cpp",
        "latter_runtime_power.cpp",
        "touch_hal.cpp",
    }
)

STACK_USAGE_LIMIT_BYTES: Final[int] = 2048

STUB_ESPHOME_DIR: Final[Path] = ROOT / "tests" / "host" / "stubs" / "esphome"
STUB_IDF_DIR: Final[Path] = ROOT / "tests" / "host" / "stubs" / "idf"

CORE_HOST_SUITES: Final[tuple[tuple[str, str], ...]] = (
    ("json_fuzz", "tests/host/test_json_fuzz.cpp"),
    ("nvs_tlv_migration", "tests/host/test_nvs_tlv_migration.cpp"),
    ("protocol_rpc", "tests/host/test_protocol_rpc.cpp"),
    ("state_prefs_nvs", "tests/host/test_state_prefs_nvs.cpp"),
    ("intercom_audio", "tests/host/test_intercom_audio.cpp"),
    ("power_audio_hal", "tests/host/test_power_audio_hal.cpp"),
    ("beacon_vhci", "tests/host/test_beacon_vhci.cpp"),
)

UI_HOST_SUITES: Final[tuple[tuple[str, str], ...]] = (
    ("ui_layout_compositor", "tests/host/test_ui_layout_compositor.cpp"),
    ("ui_pages_9geom", "tests/host/test_ui_pages_9geom.cpp"),
    ("ui_weather_sky", "tests/host/test_ui_weather_sky.cpp"),
    ("ui_clocks_and_va", "tests/host/test_ui_clocks_and_va.cpp"),
    ("touch_engine", "tests/host/test_touch_engine.cpp"),
    ("pages_apps", "tests/host/test_pages_apps.cpp"),
    ("showcase_nav", "tests/host/test_showcase_nav.cpp"),
    ("mdi_plus", "tests/host/test_mdi_plus.cpp"),
    ("games", "tests/host/test_games.cpp"),
    ("tile_grid", "tests/host/test_tile_grid.cpp"),
    ("page_music_v3", "tests/host/test_page_music.cpp"),
)

CORE_HOST_DEFS: Final[tuple[str, ...]] = (
    "LATTER_HOST_TEST=1",
    "LATTER_HOST_CORE_ONLY=1",
)

HOST_GEOM_CONFIGS: Final[tuple[tuple[str, tuple[str, ...]], ...]] = (
    (
        "GEOM_320x480_P4",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=320",
            "LATTER_SCREEN_H=480",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=500",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=165",
            "LATTER_VIEW_SCALE_PCT=145",
        ),
    ),
    (
        "GEOM_410x502_WRIST",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=410",
            "LATTER_SCREEN_H=502",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=1",
            "LATTER_IS_STATIONARY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=1",
            "LATTER_CHIP_P4=0",
            "LATTER_CORNER_R=116",
            "LATTER_PANEL_PPI=315",
            "LATTER_VIEW_SCALE_PCT=100",
        ),
    ),
    (
        "GEOM_466x466_POCKET",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=466",
            "LATTER_SCREEN_H=466",
            "LATTER_ROUND_DISPLAY=1",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=500",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=0",
            "LATTER_CORNER_R=233",
            "LATTER_PANEL_PPI=266",
            "LATTER_VIEW_SCALE_PCT=100",
        ),
    ),
    (
        "GEOM_480x480_MOBILE",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=480",
            "LATTER_SCREEN_H=480",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=1000",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=1",
            "LATTER_CHIP_P4=0",
            "LATTER_CORNER_R=76",
            "LATTER_PANEL_PPI=313",
            "LATTER_VIEW_SCALE_PCT=100",
        ),
    ),
    (
        "GEOM_720x720_DESK",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=254",
            "LATTER_VIEW_SCALE_PCT=145",
        ),
    ),
    (
        "GEOM_360x360_MINI_ROUND",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=360",
            "LATTER_SCREEN_H=360",
            "LATTER_ROUND_DISPLAY=1",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=0",
            "LATTER_CORNER_R=180",
            "LATTER_PANEL_PPI=255",
            "LATTER_VIEW_SCALE_PCT=100",
        ),
    ),
    (
        "GEOM_800x480_LANDSCAPE",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=800",
            "LATTER_SCREEN_H=480",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=1",
            "LATTER_HAS_HW_JPEG=1",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=187",
            "LATTER_VIEW_SCALE_PCT=135",
        ),
    ),
    (
        "GEOM_1024x600_LANDSCAPE",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=1024",
            "LATTER_SCREEN_H=600",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=1",
            "LATTER_HAS_HW_JPEG=1",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=170",
            "LATTER_VIEW_SCALE_PCT=145",
        ),
    ),
    (
        "GEOM_1280x800_TABLET",
        (
            "LATTER_HOST_TEST=1",
            "LATTER_SCREEN_W=1280",
            "LATTER_SCREEN_H=800",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_IS_WEARABLE=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_CHIP_P4=1",
            "LATTER_HAS_HW_JPEG=1",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=149",
            "LATTER_VIEW_SCALE_PCT=150",
        ),
    ),
)

UI_TRAIT_MATRICES: Final[tuple[tuple[str, tuple[str, ...]], ...]] = (
    (
        "ROUND_BATT_HOST",
        (
            "LATTER_SCREEN_W=466",
            "LATTER_SCREEN_H=466",
            "LATTER_ROUND_DISPLAY=1",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_IS_STATIONARY=0",
        ),
    ),
    (
        "RECT_WALL_HOST",
        (
            "LATTER_SCREEN_W=480",
            "LATTER_SCREEN_H=480",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_IS_STATIONARY=1",
        ),
    ),
    (
        "RECT_WALL_NO_GAMES_HOST",
        (
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_PANEL_PPI=254",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_GAMES=0",
            "LATTER_IS_STATIONARY=1",
        ),
    ),
    (
        "S3_ESP32",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_FONT",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "LATTER_FIXED_FRAME_ENDIAN_MODE=2",
            "LATTER_SCREEN_W=410",
            "LATTER_SCREEN_H=502",
            "LATTER_PANEL_PPI=315",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=1",
            "LATTER_IS_STATIONARY=0",
        ),
    ),
    (
        "P4_320X480_ESP32",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_FONT",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_BEACON_HOSTED",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_FIXED_FRAME_ENDIAN_MODE=2",
            "LATTER_SCREEN_W=320",
            "LATTER_SCREEN_H=480",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_CORNER_R=0",
            "LATTER_PANEL_PPI=165",
            "LATTER_VIEW_SCALE_PCT=145",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=500",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=0",
        ),
    ),
    (
        "P4_ESP32",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_FONT",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_BEACON_HOSTED",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_DSI_IRAM_SAFE=1",
            "LATTER_FIXED_FRAME_ENDIAN_MODE=1",
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_PANEL_PPI=254",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=1",
        ),
    ),
)

CORE_TRAIT_MATRICES: Final[tuple[tuple[str, tuple[str, ...]], ...]] = (
    (
        "CORE_S3_NO_RTC",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_NOISE",
            "USE_API_NOISE",
            "USE_WIFI",
            "USE_WIFI_RUNTIME_ROAMING_SUPPRESSION",
            "USE_LATTER_BEACON",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_RUNTIME",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=1",
            "CONFIG_PM_ENABLE=1",
            "LATTER_SCREEN_W=466",
            "LATTER_SCREEN_H=466",
            "LATTER_PANEL_PPI=266",
            "LATTER_PANEL_DCS_SLEEP=1",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=500",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_DRV_PMU_AXP2101=1",
            "LATTER_DRV_IMU_QMI8658=1",
            "LATTER_DRV_CODEC_ES8311=1",
            "LATTER_DRV_CODEC_ES7210=1",
            "LATTER_PWR_KEY_PIN=16",
            "LATTER_PWR_KEY_ACTIVE_HIGH=1",
            "LATTER_PWR_KEY_DEEP_SLEEP_WAKE=1",
        ),
    ),
    (
        "CORE_S3_RTC",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_RUNTIME",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=1",
            "CONFIG_PM_ENABLE=1",
            "LATTER_SCREEN_W=410",
            "LATTER_SCREEN_H=502",
            "LATTER_PANEL_PPI=315",
            "LATTER_PANEL_DCS_SLEEP=1",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=1",
            "LATTER_IS_STATIONARY=0",
            "LATTER_DRV_PMU_AXP2101=1",
            "LATTER_DRV_RTC_PCF85063=1",
            "LATTER_DRV_IMU_QMI8658=1",
            "LATTER_DRV_CODEC_ES8311=1",
            "LATTER_DRV_CODEC_ES7210=1",
            "LATTER_PWR_KEY_PIN=10",
            "LATTER_PWR_KEY_ACTIVE_HIGH=1",
            "LATTER_PWR_KEY_DEEP_SLEEP_WAKE=1",
        ),
    ),
    (
        "CORE_P4_BATT_QUIET",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_LATTER_BEACON_HOSTED",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_RUNTIME",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_HAS_AEC=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_BACKLIGHT_PIN=26",
            "LATTER_SCREEN_W=320",
            "LATTER_SCREEN_H=480",
            "LATTER_PANEL_PPI=165",
            "LATTER_C6_RESET_PIN=54",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=1000",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=0",
            "LATTER_DRV_CODEC_ES8311=1",
            "LATTER_DRV_CODEC_ES7210=0",
        ),
    ),
    (
        "CORE_P4_WALL",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_NOISE",
            "USE_API_NOISE",
            "USE_WIFI",
            "USE_WIFI_RUNTIME_ROAMING_SUPPRESSION",
            "USE_LATTER_BEACON",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_RUNTIME",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_HAS_AEC=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_BACKLIGHT_PIN=26",
            "LATTER_DSI_IRAM_SAFE=1",
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_PANEL_PPI=254",
            "LATTER_C6_RESET_PIN=54",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_DRV_CODEC_ES8311=1",
            "LATTER_DRV_CODEC_ES7210=1",
        ),
    ),
    (
        "CORE_P4_WALL_NO_GAMES",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_TOUCHSCREEN",
            "USE_API",
            "USE_NOISE",
            "USE_API_NOISE",
            "USE_WIFI",
            "USE_WIFI_RUNTIME_ROAMING_SUPPRESSION",
            "USE_LATTER_BEACON",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_RUNTIME",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_BACKLIGHT_PIN=26",
            "LATTER_DSI_IRAM_SAFE=1",
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_PANEL_PPI=254",
            "LATTER_C6_RESET_PIN=54",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_HAS_GAMES=0",
            "LATTER_HAS_VIDEO_STREAM=0",
            "LATTER_HAS_AEC=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_DRV_CODEC_ES8311=1",
            "LATTER_DRV_CODEC_ES7210=1",
        ),
    ),
)

UI_SYNTAX_CHUNK_SIZE: Final[int] = 10

UI_HOST_INC_FLAGS: Final[tuple[str, ...]] = (
    "-Iinclude",
    "-Icomponents/latter_core",
    "-Icomponents/latter_ui",
    "-Itests/host",
)
CORE_HOST_INC_FLAGS: Final[tuple[str, ...]] = (
    "-Iinclude",
    "-Icomponents/latter_core",
    "-Icomponents/latter_beacon",
    "-Itests/host",
    "-Itests/host/stubs/esphome",
    "-Itests/host/stubs/idf",
)
QUICK_GEOM_LABELS: Final[frozenset[str]] = frozenset(
    {
        "GEOM_466x466_POCKET",
        "GEOM_320x480_P4",
        "GEOM_720x720_DESK",
        "GEOM_1280x800_TABLET",
    }
)
MSVC_COMPILE_FLAGS: Final[tuple[str, ...]] = (
    "/nologo",
    "/utf-8",
    "/std:c++20",
    "/O1",
    "/W4",
    "/WX",
    "/EHsc",
    "/D_CRT_SECURE_NO_WARNINGS",
)
MSVC_UI_INC_FLAGS: Final[tuple[str, ...]] = (
    "/Iinclude",
    "/Icomponents/latter_core",
    "/Icomponents/latter_ui",
    "/Itests/host",
)
MSVC_CORE_INC_FLAGS: Final[tuple[str, ...]] = (
    "/Iinclude",
    "/Icomponents/latter_core",
    "/Icomponents/latter_beacon",
    "/Itests/host",
    "/Itests/host/stubs/esphome",
    "/Itests/host/stubs/idf",
)


@dataclass(frozen=True)
class _HostTargetSpec:
    label: str
    defs: tuple[str, ...]
    sources: tuple[str, ...]
    gpp_inc_flags: tuple[str, ...]
    msvc_inc_flags: tuple[str, ...]
    link_mdi: bool
    apply_filter: bool


def parse_geom_shard(spec: str) -> tuple[int, int]:
    """Parse a 1-based geometry shard specification `K/N` (e.g. `1/3`)."""
    match = re.fullmatch(r"(\d+)/(\d+)", spec.strip())
    if not match:
        raise ValueError(f"invalid --geom-shard {spec!r}; expected K/N (e.g. 1/3)")
    shard_idx, shard_total = int(match.group(1)), int(match.group(2))
    if shard_total < 1 or not (1 <= shard_idx <= shard_total):
        raise ValueError(f"--geom-shard {spec!r} requires 1 <= K <= N")
    return shard_idx, shard_total


@functools.lru_cache(maxsize=1)
def _load_auto_font_solver():
    init_py = ROOT / "components" / "latter_core" / "__init__.py"
    tree = ast.parse(init_py.read_text(encoding="utf-8"), filename=str(init_py))
    fn_node = next(
        n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "compute_auto_font_sizes"
    )
    mod = ast.Module(body=[fn_node], type_ignores=[])
    ast.fix_missing_locations(mod)
    ns: dict[str, object] = {}
    exec(compile(mod, str(init_py), "exec"), ns)  # noqa: S102, RUF100
    return ns["compute_auto_font_sizes"]


def _with_auto_font_defs(defs: tuple[str, ...]) -> tuple[str, ...]:
    kv = dict(d.split("=", 1) for d in defs if "=" in d)
    if not all(k in kv for k in ("LATTER_SCREEN_W", "LATTER_SCREEN_H", "LATTER_PANEL_PPI")):
        return defs
    solver = _load_auto_font_solver()
    fonts = solver(
        int(kv["LATTER_SCREEN_W"]),
        int(kv["LATTER_SCREEN_H"]),
        int(kv["LATTER_PANEL_PPI"]),
        view_scale_pct=int(kv.get("LATTER_VIEW_SCALE_PCT", "0")),
        is_stationary=int(kv.get("LATTER_IS_STATIONARY", "0")) != 0,
        is_round=int(kv.get("LATTER_ROUND_DISPLAY", "0")) != 0,
    )
    extra = (
        f"LATTER_FONT_TIME={fonts['font_time']}",
        f"LATTER_FONT_CHRONO_TIME={fonts['font_chrono_time']}",
        f"LATTER_FONT_DATE={fonts['font_date']}",
        f"LATTER_FONT_BTN_BOLD={fonts['font_btn_bold']}",
        f"LATTER_FONT_SMALL={fonts['font_small']}",
        f"LATTER_FONT_MICRO={fonts['font_micro']}",
        f"LATTER_FONT_GAMES_TITLE={fonts['font_games_title']}",
        f"LATTER_FONT_AMBIENT_TIME={fonts['font_ambient_time']}",
        f"LATTER_FONT_AMBIENT_DATE={fonts['font_ambient_date']}",
        f"LATTER_FONT_HOME_WEATHER={fonts['font_home_weather']}",
    )
    return (*defs, *extra)


def _suites_match_filter(suites: tuple[tuple[str, str], ...], suite_filter: str | None) -> bool:
    if not suite_filter:
        return True
    tokens = [tok.strip().lower() for tok in suite_filter.split(",") if tok.strip()]
    if not tokens:
        return True
    names = [name.lower() for name, _ in suites]
    return any(tok in name for tok in tokens for name in names)


def _extra_ui_matrix_specs(
    ui_base_sources: tuple[str, ...],
    selected_geoms: tuple[tuple[str, tuple[str, ...]], ...],
    *,
    suite_filter: str | None,
) -> list[_HostTargetSpec]:
    """Return standalone PPA host mock and LATTER_HAS_GAMES=0 link smoke targets."""
    if suite_filter:
        return []
    specs: list[_HostTargetSpec] = []
    p4_entry = next(((lbl, defs) for lbl, defs in selected_geoms if lbl == "GEOM_720x720_DESK"), None)
    if p4_entry is None:
        return specs
    non_test_srcs = tuple(s for s in ui_base_sources if not s.startswith("tests/host/"))
    if (ROOT / "tests" / "host" / "test_lpk2_fuzz.cpp").is_file():
        ppa_sources = (*non_test_srcs, "tests/host/host_ppa_backend.cpp", "tests/host/test_lpk2_fuzz.cpp")
        specs.append(
            _HostTargetSpec(
                label="P4_PPA_MOCK",
                defs=(*p4_entry[1], "LATTER_FB_PPA=1", "LATTER_PPA_STANDALONE_MAIN=1"),
                sources=ppa_sources,
                gpp_inc_flags=UI_HOST_INC_FLAGS,
                msvc_inc_flags=MSVC_UI_INC_FLAGS,
                link_mdi=True,
                apply_filter=False,
            )
        )
    no_games_sources = (*non_test_srcs, "tests/host/host_ppa_backend.cpp", "tests/host/test_main.cpp")
    specs.append(
        _HostTargetSpec(
            label="P4_NO_GAMES_LINK",
            defs=(*p4_entry[1], "LATTER_HAS_GAMES=0", "LATTER_NO_GAMES_SMOKE_MAIN=1"),
            sources=no_games_sources,
            gpp_inc_flags=UI_HOST_INC_FLAGS,
            msvc_inc_flags=MSVC_UI_INC_FLAGS,
            link_mdi=True,
            apply_filter=False,
        )
    )
    return specs


def _select_host_targets(
    host_core_rels: tuple[str, ...],
    geom_ui_rels: tuple[str, ...],
    geom_shard: tuple[int, int] | None,
    *,
    quick_geoms: bool = False,
    suite_filter: str | None = None,
    failures: list[str],
) -> tuple[_HostTargetSpec, ...]:
    """Select 1 geometry-agnostic core binary (shard 1/N) + 9 UI geometry binaries."""
    core_matches = _suites_match_filter(CORE_HOST_SUITES, suite_filter)
    ui_matches = _suites_match_filter(UI_HOST_SUITES, suite_filter)
    if suite_filter and not core_matches and not ui_matches:
        valid = ", ".join(name for name, _ in (*CORE_HOST_SUITES, *UI_HOST_SUITES))
        failures.append(f"[HOST TESTS] --filter={suite_filter!r} matched 0 suites (valid: {valid})")
        return ()

    targets: list[_HostTargetSpec] = []
    if core_matches:
        core_sources = (
            *host_core_rels,
            "components/latter_beacon/latter_beacon.cpp",
            "tests/host/test_main.cpp",
            *(rel for _, rel in CORE_HOST_SUITES),
        )
        targets.append(
            _HostTargetSpec(
                label="CORE_HOST",
                defs=CORE_HOST_DEFS,
                sources=core_sources,
                gpp_inc_flags=CORE_HOST_INC_FLAGS,
                msvc_inc_flags=MSVC_CORE_INC_FLAGS,
                link_mdi=False,
                apply_filter=True,
            )
        )

    if ui_matches:
        base_geoms = tuple(
            (geom_lbl, _with_auto_font_defs(defs))
            for geom_lbl, defs in HOST_GEOM_CONFIGS
            if not quick_geoms or geom_lbl in QUICK_GEOM_LABELS
        )
        ui_sources = (
            *host_core_rels,
            *geom_ui_rels,
            "tests/host/host_ppa_backend.cpp",
            "tests/host/test_lpk2_fuzz.cpp",
            "tests/host/test_main.cpp",
            *(rel for _, rel in UI_HOST_SUITES),
        )
        for geom_lbl, defs in base_geoms:
            targets.append(
                _HostTargetSpec(
                    label=geom_lbl,
                    defs=defs,
                    sources=ui_sources,
                    gpp_inc_flags=UI_HOST_INC_FLAGS,
                    msvc_inc_flags=MSVC_UI_INC_FLAGS,
                    link_mdi=True,
                    apply_filter=True,
                )
            )
        targets.extend(_extra_ui_matrix_specs(ui_sources, base_geoms, suite_filter=suite_filter))

    if geom_shard is None:
        return tuple(targets)
    shard_idx, shard_total = geom_shard
    return tuple(targets[shard_idx - 1 :: shard_total])


def _run_py_tool_gates(failures: list[str]) -> None:
    py_tools = (
        ("PROTOCOL CODEGEN", ["tools/gen_protocol.py", "--check"]),
        ("PROTOCOL USAGE", ["tools/check_protocol_usage.py"]),
        ("BOARD SYNC", ["tools/new_board.py", "--check-boards"]),
        ("BOARD FACTS", ["tools/check_boards.py", "--check-docs"]),
        ("BRINGUP PROBES", ["tools/new_board.py", "--bringup", "--check"]),
        ("SOUND FILES", ["tools/gen_sounds.py", "--check"]),
        ("MDI ICON PACK", ["tools/gen_mdi_pack.py", "--check"]),
        ("VA CHARACTER PACK", ["tools/gen_va_character.py", "--check"]),
    )
    env = os.environ.copy()
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with ThreadPoolExecutor(max_workers=len(py_tools)) as pool:
        futs = [
            (tag, cmd, pool.submit(run_trusted_cmd, [sys.executable, *cmd], cwd=ROOT, env=env))
            for tag, cmd in py_tools
        ]
        for tag, cmd, fut in futs:
            proc = fut.result()
            if proc.returncode != 0:
                detail = (proc.stderr or proc.stdout or f"{cmd[0]} exited {proc.returncode}").strip()
                failures.append(f"[{tag}] {detail}")


def _collect_and_validate_host_sources(
    failures: list[str],
) -> tuple[tuple[str, ...], tuple[str, ...], Path | None]:
    """Return `(host_core_rels, geom_ui_rels, ui_mdi_cpp)` after checking `tests/host/` structure."""
    host_dir = ROOT / "tests" / "host"
    if not (host_dir / "test_harness.h").is_file():
        failures.append("[HOST TESTS] tests/host/test_harness.h missing")
    if not STUB_ESPHOME_DIR.is_dir() or not STUB_IDF_DIR.is_dir():
        failures.append("[HOST STUBS] tests/host/stubs/{esphome,idf} directories missing")

    test_cpps = sorted(host_dir.glob("*.cpp"))
    found_rels = {p.relative_to(ROOT).as_posix() for p in test_cpps}
    if "tests/host/test_main.cpp" not in found_rels:
        failures.append("[HOST TESTS] tests/host/test_main.cpp missing")

    registered_rels = {rel for _, rel in (*CORE_HOST_SUITES, *UI_HOST_SUITES)}
    special_rels = {
        "tests/host/test_main.cpp",
        "tests/host/host_ppa_backend.cpp",
        "tests/host/test_lpk2_fuzz.cpp",
    }
    missing_registered = sorted(registered_rels - found_rels)
    if missing_registered:
        failures.append(f"[HOST TESTS] Missing registered host test suite file(s): {missing_registered}")
    unregistered = sorted(found_rels - registered_rels - special_rels)
    if unregistered:
        failures.append(
            f"[HOST TESTS] Unregistered tests/host/*.cpp suite(s) (add to CORE_HOST_SUITES or UI_HOST_SUITES): "
            f"{unregistered}"
        )

    for tf in [*test_cpps, *sorted(host_dir.glob("*.h"))]:
        clean = strip_cpp_comments(tf.read_text(encoding="utf-8"))
        if re.search(r'#\s*include\s*"[^"]+\.cpp"', clean):
            failures.append(f"[HOST TESTS] {tf.relative_to(ROOT).as_posix()} uses forbidden unity-build #include *.cpp")

    host_core_rels = tuple(
        p.relative_to(ROOT).as_posix()
        for p in sorted((ROOT / "components" / "latter_core").glob("*.cpp"))
        if p.name not in ESP32_ONLY_CORE_TUS
    )
    all_ui_cpps = sorted((ROOT / "components" / "latter_ui").glob("*.cpp"))
    ui_mdi_cpp = next((p for p in all_ui_cpps if p.name == "ui_mdi.cpp"), None)
    geom_ui_rels = tuple(p.relative_to(ROOT).as_posix() for p in all_ui_cpps if p.name != "ui_mdi.cpp")
    return host_core_rels, geom_ui_rels, ui_mdi_cpp


def _probe_gpp_sanitizers(gpp: str, td_path: Path) -> list[str]:
    """Return ASan/UBSan flags if the host compiler + runtime libraries support them."""
    if os.name == "nt" or os.environ.get("LATTER_DISABLE_SANITIZERS") == "1":
        return []
    probe_cpp = td_path / "san_probe.cpp"
    probe_bin = td_path / "san_probe"
    probe_cpp.write_text("int main() { int x = 0; return x; }\n", encoding="utf-8")
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    comp = run_trusted_cmd([gpp, "-std=c++20", *flags, str(probe_cpp), "-o", str(probe_bin)])
    if comp.returncode != 0:
        return []
    run = run_trusted_cmd([str(probe_bin)])
    return flags if run.returncode == 0 else []


def _gpp_compile_env(ccache: str | None) -> dict[str, str] | None:
    if not ccache:
        return None
    env = os.environ.copy()
    env.setdefault("CCACHE_NOHASHDIR", "true")
    return env


@dataclass(frozen=True)
class _GppGeomBuildCtx:
    gpp: str
    compiler_id: str
    ccache: str | None
    compile_env: dict[str, str] | None
    san_flags: tuple[str, ...]
    td_path: Path
    cache_root: Path | None
    digests: HeaderDigestIndex
    mdi_obj: Path | None
    mdi_key: str | None
    suite_filter: str | None


def _fmt_cmd_err(stdout: str, stderr: str) -> str:
    return "\n".join(part.strip() for part in (stderr, stdout) if part and part.strip())


def _compile_gpp_tu(
    ctx: _GppGeomBuildCtx,
    geom_lbl: str,
    inc_flags: tuple[str, ...],
    def_flags: tuple[str, ...],
    src_rel: str,
    obj_path: Path,
    *,
    use_atomic: bool,
) -> str | None:
    if use_atomic and obj_path.is_file():
        return None
    out_target = make_unique_tmp_path(obj_path) if use_atomic else obj_path
    out_target.parent.mkdir(parents=True, exist_ok=True)
    prefix = [ctx.ccache, ctx.gpp] if ctx.ccache else [ctx.gpp]
    cmd = [
        *prefix,
        "-std=c++20",
        "-O1",
        "-Wall",
        "-Wextra",
        "-Werror",
        *ctx.san_flags,
        *inc_flags,
        *def_flags,
        "-c",
        src_rel,
        "-o",
        str(out_target),
    ]
    comp = run_trusted_cmd(cmd, cwd=ROOT, env=ctx.compile_env)
    if comp.returncode != 0:
        if use_atomic:
            with contextlib.suppress(OSError):
                out_target.unlink()
        return f"[HOST TESTS COMPILE ({geom_lbl} {src_rel})] {_fmt_cmd_err(comp.stdout, comp.stderr)}"
    if use_atomic:
        atomic_store_file(out_target, obj_path)
    return None


def _link_gpp_geom(
    ctx: _GppGeomBuildCtx,
    geom_lbl: str,
    obj_paths: list[Path],
    obj_keys: list[str],
    *,
    link_mdi: bool,
    out_dir: Path | None = None,
) -> tuple[Path | None, str | None]:
    exe_ext = ".exe" if os.name == "nt" else ""
    link_flags = ("-std=c++20", "-O1", *ctx.san_flags)
    extra_keys = [ctx.mdi_key] if (link_mdi and ctx.mdi_key is not None) else []
    extra_objs = [str(ctx.mdi_obj)] if (link_mdi and ctx.mdi_obj is not None) else []
    all_keys = [*obj_keys, *extra_keys]
    use_atomic = ctx.cache_root is not None
    if ctx.cache_root is not None:
        bin_key = compute_bin_key(ctx.compiler_id, link_flags, all_keys)
        bin_path = cached_bin_path(ctx.cache_root, geom_lbl, bin_key, exe_ext)
        if bin_path.is_file():
            return bin_path, None
        out_target = make_unique_tmp_path(bin_path)
    else:
        target_dir = out_dir or ctx.td_path
        target_dir.mkdir(parents=True, exist_ok=True)
        bin_path = target_dir / f"{geom_lbl}{exe_ext}"
        out_target = bin_path

    link_cmd = [
        ctx.gpp,
        *link_flags,
        *[str(o) for o in obj_paths],
        *extra_objs,
        "-o",
        str(out_target),
    ]
    link = run_trusted_cmd(link_cmd, cwd=ROOT)
    if link.returncode != 0:
        if use_atomic:
            with contextlib.suppress(OSError):
                out_target.unlink()
        return None, f"[HOST TESTS LINK ({geom_lbl})] {_fmt_cmd_err(link.stdout, link.stderr)}"
    if use_atomic:
        atomic_store_file(out_target, bin_path)
    return bin_path, None


def _run_host_binary(
    bin_path: Path,
    geom_lbl: str,
    *,
    suite_filter: str | None = None,
) -> str | None:
    env = os.environ.copy()
    env.setdefault("ASAN_OPTIONS", "detect_leaks=1:halt_on_error=1")
    env.setdefault("UBSAN_OPTIONS", "print_stacktrace=1:halt_on_error=1")
    cmd = [str(bin_path)]
    if suite_filter:
        cmd.extend(["--filter", suite_filter])
    run = run_trusted_cmd(cmd, env=env)
    if run.returncode != 0:
        return f"[HOST TESTS RUN ({geom_lbl})] {_fmt_cmd_err(run.stdout, run.stderr)}"
    return None


def _link_and_run_gpp_geom(
    ctx: _GppGeomBuildCtx,
    spec: _HostTargetSpec,
    obj_paths: list[Path],
    obj_keys: list[str],
) -> str | None:
    bin_path, lerr = _link_gpp_geom(ctx, spec.label, obj_paths, obj_keys, link_mdi=spec.link_mdi)
    if lerr is not None or bin_path is None:
        return lerr
    return _run_host_binary(bin_path, spec.label, suite_filter=ctx.suite_filter if spec.apply_filter else None)


def _compile_gpp_mdi_obj(
    gpp: str,
    ccache: str | None,
    compile_env: dict[str, str] | None,
    san_flags: tuple[str, ...],
    ui_mdi_rel: str,
    mdi_obj: Path,
    *,
    use_atomic: bool,
) -> str | None:
    if use_atomic and mdi_obj.is_file():
        return None
    out_target = make_unique_tmp_path(mdi_obj) if use_atomic else mdi_obj
    out_target.parent.mkdir(parents=True, exist_ok=True)
    prefix = [ccache, gpp] if ccache else [gpp]
    mcomp = run_trusted_cmd(
        [
            *prefix,
            "-std=c++20",
            "-O1",
            "-Wall",
            "-Wextra",
            "-Werror",
            *san_flags,
            "-Iinclude",
            "-c",
            ui_mdi_rel,
            "-o",
            str(out_target),
        ],
        cwd=ROOT,
        env=compile_env,
    )
    if mcomp.returncode != 0:
        if use_atomic:
            with contextlib.suppress(OSError):
                out_target.unlink()
        return f"[UI MDI COMPILE] {_fmt_cmd_err(mcomp.stdout, mcomp.stderr)}"
    if use_atomic:
        atomic_store_file(out_target, mdi_obj)
    return None


def _run_cmd_gate(
    tag: str,
    cmd: list[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
) -> str | None:
    res = run_trusted_cmd(cmd, cwd=cwd, env=env)
    if res.returncode != 0:
        return f"[{tag}] {_fmt_cmd_err(res.stdout, res.stderr)}"
    return None


def _gpp_stub_inc_flags() -> tuple[str, str]:
    return (f"-I{STUB_ESPHOME_DIR}", f"-I{STUB_IDF_DIR}")


def _msvc_stub_inc_flags() -> tuple[str, str]:
    return (f"/I{STUB_ESPHOME_DIR}", f"/I{STUB_IDF_DIR}")


def _submit_gpp_ui_matrix_tasks(
    pool: ThreadPoolExecutor,
    gpp: str,
    td_path: Path,
    futs: list[Future[str | None]],
    *,
    skip_stack_covered: bool,
) -> None:
    core_inc = ROOT / "components" / "latter_core"
    ui_inc = ROOT / "components" / "latter_ui"
    beacon_inc = ROOT / "components" / "latter_beacon"
    all_ui_cpps = sorted(ui_inc.glob("*.cpp"))
    ui_mdi_cpp = next((p for p in all_ui_cpps if p.name == "ui_mdi.cpp"), None)
    geom_ui_cpps = [p for p in all_ui_cpps if p.name != "ui_mdi.cpp"]
    full_lam_host = td_path / "yaml_full_lambdas_host.cpp"
    full_lam_esp = td_path / "yaml_full_lambdas_esp32.cpp"
    has_host_lam = write_yaml_full_lambdas_syntax_harness(full_lam_host, include_hal_boards=False) > 0
    has_esp_lam = write_yaml_full_lambdas_syntax_harness(full_lam_esp, include_hal_boards=True) > 0

    base_flags = [
        gpp,
        "-std=c++20",
        "-fsyntax-only",
        "-Wall",
        "-Wextra",
        "-Wno-unused-parameter",
        "-Werror",
        f"-I{ROOT / 'include'}",
        f"-I{core_inc}",
        f"-I{ui_inc}",
        f"-I{beacon_inc}",
        *_gpp_stub_inc_flags(),
    ]
    for cfg_lbl, defs in UI_TRAIT_MATRICES:
        def_flags = [f"-D{d}" for d in defs]
        extra_tus: list[Path] = (
            ([full_lam_esp] if has_esp_lam else [])
            if "USE_ESP32" in defs
            else ([full_lam_host] if has_host_lam else [])
        )
        if cfg_lbl == "S3_ESP32" and ui_mdi_cpp is not None:
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"UI/YAML CPP SYNTAX ({cfg_lbl} ui_mdi)",
                    [*base_flags, *def_flags, str(ui_mdi_cpp)],
                )
            )
        tus = extra_tus if (skip_stack_covered and cfg_lbl in ("S3_ESP32", "P4_ESP32")) else [*geom_ui_cpps, *extra_tus]
        for start in range(0, len(tus), UI_SYNTAX_CHUNK_SIZE):
            chunk = tus[start : start + UI_SYNTAX_CHUNK_SIZE]
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"UI/YAML CPP SYNTAX ({cfg_lbl})",
                    [*base_flags, *def_flags, *[str(p) for p in chunk]],
                )
            )


def _is_real_gcc_gpp(gpp: str, td_path: Path) -> bool:
    ver = run_trusted_cmd([gpp, "--version"])
    banner = (ver.stdout + ver.stderr).lower()
    if ver.returncode != 0 or "clang" in banner or "apple" in banner:
        return False
    probe_cpp = td_path / "stack_usage_probe.cpp"
    probe_cpp.write_text("int latter_stack_probe(int x) { return x + 1; }\n", encoding="utf-8")
    chk = run_trusted_cmd(
        [
            gpp,
            "-std=c++20",
            "-O2",
            f"-Wstack-usage={STACK_USAGE_LIMIT_BYTES}",
            "-Werror",
            "-S",
            "-x",
            "c++",
            str(probe_cpp),
            "-o",
            os.devnull,
        ]
    )
    return chk.returncode == 0


def _submit_gpp_stack_usage_tasks(
    pool: ThreadPoolExecutor,
    gpp: str,
    td_path: Path,
    futs: list[Future[str | None]],
) -> None:
    ccache = shutil.which("ccache")
    compile_env = _gpp_compile_env(ccache)
    prefix = [ccache, gpp] if ccache else [gpp]
    obj_dir = td_path / "stack_usage_objs"
    obj_dir.mkdir(parents=True, exist_ok=True)

    core_cpps = sorted((ROOT / "components" / "latter_core").glob("*.cpp"))
    ui_cpps = [p for p in sorted((ROOT / "components" / "latter_ui").glob("*.cpp")) if p.name != "ui_mdi.cpp"]
    full_lam_esp = td_path / "yaml_full_lambdas_esp32.cpp"
    stack_flag = f"-Wstack-usage={STACK_USAGE_LIMIT_BYTES}"
    stub_inc = ("-Itests/host/stubs/esphome", "-Itests/host/stubs/idf")

    for cfg_lbl, defs in CORE_TRAIT_MATRICES:
        base = [
            *prefix,
            "-std=c++20",
            "-O2",
            "-c",
            stack_flag,
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Iinclude",
            "-Icomponents/latter_core",
            *stub_inc,
            *[f"-D{d}" for d in defs],
        ]
        for cpp in core_cpps:
            src_rel = cpp.relative_to(ROOT).as_posix()
            out_obj = obj_dir / f"{cfg_lbl}_{cpp.stem}.o"
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"STACK USAGE >{STACK_USAGE_LIMIT_BYTES}B ({cfg_lbl} {cpp.name})",
                    [*base, src_rel, "-o", str(out_obj)],
                    cwd=ROOT,
                    env=compile_env,
                )
            )

    ui_stack_cfgs = [c for c in UI_TRAIT_MATRICES if c[0] in ("S3_ESP32", "P4_ESP32")]
    ui_and_yaml_cpps: list[tuple[str, str]] = [
        (p.name, p.relative_to(ROOT).as_posix()) for p in ui_cpps
    ]
    if full_lam_esp.is_file():
        ui_and_yaml_cpps.append((full_lam_esp.name, str(full_lam_esp)))
    for cfg_lbl, defs in ui_stack_cfgs:
        base = [
            *prefix,
            "-std=c++20",
            "-O2",
            "-c",
            stack_flag,
            "-Wall",
            "-Wextra",
            "-Wno-unused-parameter",
            "-Werror",
            "-Iinclude",
            "-Icomponents/latter_core",
            "-Icomponents/latter_ui",
            "-Icomponents/latter_beacon",
            *stub_inc,
            *[f"-D{d}" for d in defs],
        ]
        for disp_name, src_arg in ui_and_yaml_cpps:
            out_obj = obj_dir / f"{cfg_lbl}_{Path(disp_name).stem}.o"
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"STACK USAGE >{STACK_USAGE_LIMIT_BYTES}B ({cfg_lbl} {disp_name})",
                    [*base, src_arg, "-o", str(out_obj)],
                    cwd=ROOT,
                    env=compile_env,
                )
            )


def _submit_gpp_syntax_and_beacon_tasks(
    pool: ThreadPoolExecutor,
    gpp: str,
    td_path: Path,
) -> list[Future[str | None]]:
    futs: list[Future[str | None]] = []
    beacon_inc = ROOT / "components" / "latter_beacon"
    beacon_cpp = beacon_inc / "latter_beacon.cpp"
    core_inc = ROOT / "components" / "latter_core"

    if beacon_cpp.is_file():
        futs.append(
            pool.submit(
                _run_cmd_gate,
                "BEACON HOSTED COMPILE",
                [
                    gpp,
                    "-std=c++20",
                    "-fsyntax-only",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-DUSE_ESP32",
                    "-DUSE_LATTER_BEACON_HOSTED",
                    f"-I{beacon_inc}",
                    *_gpp_stub_inc_flags(),
                    str(beacon_cpp),
                ],
            )
        )

    is_real_gcc = _is_real_gcc_gpp(gpp, td_path)
    if not is_real_gcc:
        core_cpps = sorted(core_inc.glob("*.cpp"))
        for cfg_lbl, defs in CORE_TRAIT_MATRICES:
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"CORE CPP SYNTAX ({cfg_lbl})",
                    [
                        gpp,
                        "-std=c++20",
                        "-fsyntax-only",
                        "-Wall",
                        "-Wextra",
                        "-Werror",
                        f"-I{ROOT / 'include'}",
                        f"-I{core_inc}",
                        *_gpp_stub_inc_flags(),
                        *[f"-D{d}" for d in defs],
                        *[str(p) for p in core_cpps],
                    ],
                )
            )

    _submit_gpp_ui_matrix_tasks(pool, gpp, td_path, futs, skip_stack_covered=is_real_gcc)
    if is_real_gcc:
        _submit_gpp_stack_usage_tasks(pool, gpp, td_path, futs)
    return futs


def _submit_gpp_source_batch(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    spec: _HostTargetSpec,
) -> tuple[list[Path], list[str], list[Future[str | None]]]:
    def_flags = tuple(f"-D{d}" for d in spec.defs)
    tu_flags = ("-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", *ctx.san_flags, *spec.gpp_inc_flags)
    obj_dir = ctx.td_path / f"obj_{spec.label}"
    if ctx.cache_root is None:
        obj_dir.mkdir(parents=True, exist_ok=True)
    obj_paths: list[Path] = []
    obj_keys: list[str] = []
    tu_futs: list[Future[str | None]] = []
    use_atomic = ctx.cache_root is not None
    for idx, src_rel in enumerate(spec.sources):
        digest = ctx.digests.transitive_digest(ROOT / src_rel)
        obj_key = compute_obj_key(ctx.compiler_id, tu_flags, spec.defs, src_rel, digest)
        obj_path = (
            cached_obj_path(ctx.cache_root, obj_key, ".o")
            if ctx.cache_root is not None
            else (obj_dir / f"{idx:03d}_{Path(src_rel).stem}.o")
        )
        obj_paths.append(obj_path)
        obj_keys.append(obj_key)
        tu_futs.append(
            pool.submit(
                _compile_gpp_tu,
                ctx,
                spec.label,
                spec.gpp_inc_flags,
                def_flags,
                src_rel,
                obj_path,
                use_atomic=use_atomic,
            )
        )
    return obj_paths, obj_keys, tu_futs


def _collect_gpp_host_geoms(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    mdi_fut: Future[str | None] | None,
    geom_jobs: list[tuple[_HostTargetSpec, list[Path], list[str], list[Future[str | None]]]],
    failures: list[str],
) -> None:
    mdi_err = mdi_fut.result() if mdi_fut is not None else None
    if mdi_err:
        failures.append(mdi_err)

    link_futs: list[Future[str | None]] = []
    for spec, obj_paths, obj_keys, tu_futs in geom_jobs:
        geom_ok = (mdi_err is None) or (not spec.link_mdi)
        for fut in tu_futs:
            err = fut.result()
            if err:
                failures.append(err)
                geom_ok = False
        if geom_ok:
            link_futs.append(pool.submit(_link_and_run_gpp_geom, ctx, spec, obj_paths, obj_keys))

    for lfut in link_futs:
        lerr = lfut.result()
        if lerr:
            failures.append(lerr)


def _prepare_gpp_mdi(
    pool: ThreadPoolExecutor,
    gpp: str,
    compiler_id: str,
    ccache: str | None,
    compile_env: dict[str, str] | None,
    san_flags: tuple[str, ...],
    td_path: Path,
    cache_root: Path | None,
    digests: HeaderDigestIndex,
    ui_mdi_cpp: Path | None,
) -> tuple[Path | None, str | None, Future[str | None] | None]:
    if ui_mdi_cpp is None:
        return None, None, None
    ui_mdi_rel = ui_mdi_cpp.relative_to(ROOT).as_posix()
    mdi_flags = ("-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", *san_flags, "-Iinclude")
    mdi_key = compute_obj_key(compiler_id, mdi_flags, (), ui_mdi_rel, digests.transitive_digest(ui_mdi_cpp))
    mdi_obj = cached_obj_path(cache_root, mdi_key, ".o") if cache_root is not None else (td_path / "ui_mdi.o")
    fut = pool.submit(
        _compile_gpp_mdi_obj,
        gpp,
        ccache,
        compile_env,
        san_flags,
        ui_mdi_rel,
        mdi_obj,
        use_atomic=cache_root is not None,
    )
    return mdi_obj, mdi_key, fut


def _run_gpp_gates(
    gpp: str,
    *,
    run_host_tests: bool,
    run_syntax: bool,
    geom_shard: tuple[int, int] | None,
    quick_geoms: bool,
    suite_filter: str | None,
    no_cache: bool,
    failures: list[str],
) -> None:
    host_core_rels, geom_ui_rels, ui_mdi_cpp = _collect_and_validate_host_sources(failures)
    if failures and run_host_tests:
        return
    workers = min(max(os.cpu_count() or 4, 2), 8)
    ccache = None if os.environ.get("LATTER_DISABLE_CCACHE") == "1" else shutil.which("ccache")
    compile_env = _gpp_compile_env(ccache)
    use_disk_cache = cache_enabled(no_cache=no_cache)
    cache_root = HOST_CACHE_DIR if use_disk_cache else None

    with tempfile.TemporaryDirectory() as td, ThreadPoolExecutor(max_workers=workers) as pool:
        td_path = Path(td)
        mdi_fut: Future[str | None] | None = None
        geom_jobs: list[tuple[_HostTargetSpec, list[Path], list[str], list[Future[str | None]]]] = []
        build_ctx: _GppGeomBuildCtx | None = None

        if run_host_tests:
            targets = _select_host_targets(
                host_core_rels,
                geom_ui_rels,
                geom_shard,
                quick_geoms=quick_geoms,
                suite_filter=suite_filter,
                failures=failures,
            )
            if targets:
                san_flags = tuple(_probe_gpp_sanitizers(gpp, td_path))
                compiler_id = get_gpp_banner(gpp)
                digests = HeaderDigestIndex(ROOT)
                need_mdi = any(t.link_mdi for t in targets)
                mdi_obj, mdi_key, mdi_fut = (
                    _prepare_gpp_mdi(
                        pool, gpp, compiler_id, ccache, compile_env, san_flags, td_path, cache_root, digests, ui_mdi_cpp
                    )
                    if need_mdi
                    else (None, None, None)
                )
                build_ctx = _GppGeomBuildCtx(
                    gpp=gpp,
                    compiler_id=compiler_id,
                    ccache=ccache,
                    compile_env=compile_env,
                    san_flags=san_flags,
                    td_path=td_path,
                    cache_root=cache_root,
                    digests=digests,
                    mdi_obj=mdi_obj,
                    mdi_key=mdi_key,
                    suite_filter=suite_filter,
                )
                for spec in targets:
                    objs, keys, tfuts = _submit_gpp_source_batch(pool, build_ctx, spec)
                    geom_jobs.append((spec, objs, keys, tfuts))

        extra_futs = _submit_gpp_syntax_and_beacon_tasks(pool, gpp, td_path) if run_syntax else []

        if build_ctx is not None:
            _collect_gpp_host_geoms(pool, build_ctx, mdi_fut, geom_jobs, failures)
        for fut in extra_futs:
            err = fut.result()
            if err:
                failures.append(err)

    if cache_root is not None:
        prune_host_cache(cache_root)


@dataclass(frozen=True)
class _MsvcBuildCtx:
    msvc_env: dict[str, str]
    compiler_id: str
    td_path: Path
    cache_root: Path | None
    digests: HeaderDigestIndex
    mdi_obj: Path | None
    mdi_key: str | None
    suite_filter: str | None


def _compile_msvc_tu(
    ctx: _MsvcBuildCtx,
    geom_lbl: str,
    def_flags: tuple[str, ...],
    src_rel: str,
    obj_path: Path,
    *,
    use_atomic: bool,
    inc_flags: tuple[str, ...] = MSVC_UI_INC_FLAGS,
) -> str | None:
    if use_atomic and obj_path.is_file():
        return None
    out_target = make_unique_tmp_path(obj_path) if use_atomic else obj_path
    out_target.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        "cl.exe",
        *MSVC_COMPILE_FLAGS,
        *inc_flags,
        *def_flags,
        "/c",
        src_rel,
        f"/Fo:{out_target}",
    ]
    comp = run_trusted_cmd(cmd, cwd=ROOT, env=ctx.msvc_env)
    if comp.returncode != 0:
        if use_atomic:
            with contextlib.suppress(OSError):
                out_target.unlink()
        return f"[HOST TESTS MSVC COMPILE ({geom_lbl} {src_rel})] {_fmt_cmd_err(comp.stdout, comp.stderr)}"
    if use_atomic:
        atomic_store_file(out_target, obj_path)
    return None


def _link_msvc_geom(
    ctx: _MsvcBuildCtx,
    geom_lbl: str,
    obj_paths: list[Path],
    obj_keys: list[str],
    *,
    link_mdi: bool,
    out_dir: Path | None = None,
) -> tuple[Path | None, str | None]:
    link_flags = ("/nologo", "/utf-8", "/std:c++20", "/O1", "/EHsc")
    extra_keys = [ctx.mdi_key] if (link_mdi and ctx.mdi_key is not None) else []
    extra_objs = [ctx.mdi_obj] if (link_mdi and ctx.mdi_obj is not None) else []
    all_keys = [*obj_keys, *extra_keys]
    use_atomic = ctx.cache_root is not None
    if ctx.cache_root is not None:
        bin_key = compute_bin_key(ctx.compiler_id, link_flags, all_keys)
        bin_path = cached_bin_path(ctx.cache_root, geom_lbl, bin_key, ".exe")
        if bin_path.is_file():
            return bin_path, None
        out_target = make_unique_tmp_path(bin_path)
    else:
        target_dir = out_dir or ctx.td_path
        target_dir.mkdir(parents=True, exist_ok=True)
        bin_path = target_dir / f"{geom_lbl}.exe"
        out_target = bin_path

    rsp_path = ctx.td_path / f"link_{geom_lbl}_{os.getpid()}.rsp"
    all_objs = [*obj_paths, *extra_objs]
    rsp_path.write_text("\n".join(f'"{o}"' for o in all_objs) + "\n", encoding="utf-8")
    link = run_trusted_cmd(
        ["cl.exe", *link_flags, f"@{rsp_path}", f"/Fe:{out_target}"],
        cwd=ctx.td_path,
        env=ctx.msvc_env,
    )
    if link.returncode != 0:
        if use_atomic:
            with contextlib.suppress(OSError):
                out_target.unlink()
        return None, f"[HOST TESTS MSVC LINK ({geom_lbl})] {_fmt_cmd_err(link.stdout, link.stderr)}"
    if use_atomic:
        atomic_store_file(out_target, bin_path)
    return bin_path, None


def _link_and_run_msvc_geom(
    ctx: _MsvcBuildCtx,
    spec: _HostTargetSpec,
    obj_paths: list[Path],
    obj_keys: list[str],
) -> str | None:
    bin_path, lerr = _link_msvc_geom(ctx, spec.label, obj_paths, obj_keys, link_mdi=spec.link_mdi)
    if lerr is not None or bin_path is None:
        return lerr
    return _run_host_binary(bin_path, spec.label, suite_filter=ctx.suite_filter if spec.apply_filter else None)


def _submit_msvc_source_batch(
    pool: ThreadPoolExecutor,
    ctx: _MsvcBuildCtx,
    spec: _HostTargetSpec,
) -> tuple[list[Path], list[str], list[Future[str | None]]]:
    def_flags = tuple(f"/D{d}" for d in spec.defs)
    tu_flags = (*MSVC_COMPILE_FLAGS, *spec.msvc_inc_flags)
    obj_dir = ctx.td_path / f"obj_{spec.label}"
    if ctx.cache_root is None:
        obj_dir.mkdir(parents=True, exist_ok=True)
    obj_paths: list[Path] = []
    obj_keys: list[str] = []
    tu_futs: list[Future[str | None]] = []
    use_atomic = ctx.cache_root is not None
    for idx, src_rel in enumerate(spec.sources):
        digest = ctx.digests.transitive_digest(ROOT / src_rel)
        obj_key = compute_obj_key(ctx.compiler_id, tu_flags, spec.defs, src_rel, digest)
        obj_path = (
            cached_obj_path(ctx.cache_root, obj_key, ".obj")
            if ctx.cache_root is not None
            else (obj_dir / f"{idx:03d}_{Path(src_rel).stem}.obj")
        )
        obj_paths.append(obj_path)
        obj_keys.append(obj_key)
        tu_futs.append(
            pool.submit(
                _compile_msvc_tu,
                ctx,
                spec.label,
                def_flags,
                src_rel,
                obj_path,
                use_atomic=use_atomic,
                inc_flags=spec.msvc_inc_flags,
            )
        )
    return obj_paths, obj_keys, tu_futs


def _submit_msvc_syntax_and_beacon_tasks(
    pool: ThreadPoolExecutor,
    msvc_env: dict[str, str],
    td_path: Path,
) -> list[Future[str | None]]:
    futs: list[Future[str | None]] = []
    beacon_inc = ROOT / "components" / "latter_beacon"
    beacon_cpp = beacon_inc / "latter_beacon.cpp"
    core_inc = ROOT / "components" / "latter_core"
    ui_inc = ROOT / "components" / "latter_ui"

    if beacon_cpp.is_file():
        futs.append(
            pool.submit(
                _run_cmd_gate,
                "BEACON HOSTED MSVC SYNTAX",
                [
                    "cl.exe",
                    "/nologo",
                    "/utf-8",
                    "/std:c++20",
                    "/Zs",
                    "/W4",
                    "/WX",
                    "/EHsc",
                    "/DUSE_ESP32",
                    "/DUSE_LATTER_BEACON_HOSTED",
                    "/D_CRT_SECURE_NO_WARNINGS",
                    f"/I{beacon_inc}",
                    *_msvc_stub_inc_flags(),
                    str(beacon_cpp),
                ],
                cwd=td_path,
                env=msvc_env,
            )
        )

    core_cpps = sorted(core_inc.glob("*.cpp"))
    for cfg_lbl, defs in CORE_TRAIT_MATRICES:
        futs.append(
            pool.submit(
                _run_cmd_gate,
                f"CORE CPP MSVC SYNTAX ({cfg_lbl})",
                [
                    "cl.exe",
                    "/nologo",
                    "/utf-8",
                    "/std:c++20",
                    "/Zs",
                    "/W4",
                    "/WX",
                    "/EHsc",
                    "/D_CRT_SECURE_NO_WARNINGS",
                    f"/I{ROOT / 'include'}",
                    f"/I{core_inc}",
                    *_msvc_stub_inc_flags(),
                    *[f"/D{d}" for d in defs],
                    *[str(p) for p in core_cpps],
                ],
                cwd=td_path,
                env=msvc_env,
            )
        )

    all_ui_cpps = sorted(ui_inc.glob("*.cpp"))
    ui_mdi_cpp = next((p for p in all_ui_cpps if p.name == "ui_mdi.cpp"), None)
    geom_ui_cpps = [p for p in all_ui_cpps if p.name != "ui_mdi.cpp"]
    full_lam_host = td_path / "yaml_full_lambdas_host.cpp"
    full_lam_esp = td_path / "yaml_full_lambdas_esp32.cpp"
    has_host_lam = write_yaml_full_lambdas_syntax_harness(full_lam_host, include_hal_boards=False) > 0
    has_esp_lam = write_yaml_full_lambdas_syntax_harness(full_lam_esp, include_hal_boards=True) > 0
    base_ui = [
        "cl.exe",
        "/nologo",
        "/utf-8",
        "/std:c++20",
        "/Zs",
        "/W4",
        "/WX",
        "/EHsc",
        "/D_CRT_SECURE_NO_WARNINGS",
        f"/I{ROOT / 'include'}",
        f"/I{core_inc}",
        f"/I{ui_inc}",
        f"/I{beacon_inc}",
        *_msvc_stub_inc_flags(),
    ]
    for cfg_lbl, defs in UI_TRAIT_MATRICES:
        def_flags = [f"/D{d}" for d in defs]
        extra_tus: list[Path] = (
            ([full_lam_esp] if has_esp_lam else [])
            if "USE_ESP32" in defs
            else ([full_lam_host] if has_host_lam else [])
        )
        if cfg_lbl == "S3_ESP32" and ui_mdi_cpp is not None:
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"UI/YAML MSVC SYNTAX ({cfg_lbl} ui_mdi)",
                    [*base_ui, *def_flags, str(ui_mdi_cpp)],
                    cwd=td_path,
                    env=msvc_env,
                )
            )
        tus = [*geom_ui_cpps, *extra_tus]
        for start in range(0, len(tus), UI_SYNTAX_CHUNK_SIZE):
            chunk = tus[start : start + UI_SYNTAX_CHUNK_SIZE]
            futs.append(
                pool.submit(
                    _run_cmd_gate,
                    f"UI/YAML MSVC SYNTAX ({cfg_lbl})",
                    [*base_ui, *def_flags, *[str(p) for p in chunk]],
                    cwd=td_path,
                    env=msvc_env,
                )
            )
    return futs


def _run_msvc_gates(
    vcvars: Path,
    *,
    run_host_tests: bool,
    run_syntax: bool,
    geom_shard: tuple[int, int] | None,
    quick_geoms: bool,
    suite_filter: str | None,
    no_cache: bool,
    failures: list[str],
) -> None:
    host_core_rels, geom_ui_rels, ui_mdi_cpp = _collect_and_validate_host_sources(failures)
    if failures and run_host_tests:
        return
    try:
        msvc_env, compiler_id = capture_msvc_env(vcvars)
    except RuntimeError as exc:
        failures.append(f"[HOST COMPILER MSVC] {exc}")
        return

    workers = min(max(os.cpu_count() or 4, 2), 8)
    cache_root = HOST_CACHE_DIR if cache_enabled(no_cache=no_cache) else None

    with tempfile.TemporaryDirectory() as td, ThreadPoolExecutor(max_workers=workers) as pool:
        td_path = Path(td)
        mdi_fut: Future[str | None] | None = None
        geom_jobs: list[tuple[_HostTargetSpec, list[Path], list[str], list[Future[str | None]]]] = []
        build_ctx: _MsvcBuildCtx | None = None

        if run_host_tests:
            targets = _select_host_targets(
                host_core_rels,
                geom_ui_rels,
                geom_shard,
                quick_geoms=quick_geoms,
                suite_filter=suite_filter,
                failures=failures,
            )
            if targets:
                digests = HeaderDigestIndex(ROOT)
                mdi_obj: Path | None = None
                mdi_key: str | None = None
                need_mdi = any(t.link_mdi for t in targets)
                if need_mdi and ui_mdi_cpp is not None:
                    mdi_rel = ui_mdi_cpp.relative_to(ROOT).as_posix()
                    mdi_flags = (*MSVC_COMPILE_FLAGS, "/Iinclude")
                    mdi_key = compute_obj_key(compiler_id, mdi_flags, (), mdi_rel, digests.transitive_digest(ui_mdi_cpp))
                    mdi_obj = (
                        cached_obj_path(cache_root, mdi_key, ".obj")
                        if cache_root is not None
                        else (td_path / "ui_mdi.obj")
                    )
                build_ctx = _MsvcBuildCtx(
                    msvc_env=msvc_env,
                    compiler_id=compiler_id,
                    td_path=td_path,
                    cache_root=cache_root,
                    digests=digests,
                    mdi_obj=mdi_obj,
                    mdi_key=mdi_key,
                    suite_filter=suite_filter,
                )
                if need_mdi and ui_mdi_cpp is not None and mdi_obj is not None:
                    mdi_fut = pool.submit(
                        _compile_msvc_tu,
                        build_ctx,
                        "UI_MDI",
                        (),
                        ui_mdi_cpp.relative_to(ROOT).as_posix(),
                        mdi_obj,
                        use_atomic=cache_root is not None,
                        inc_flags=("/Iinclude",),
                    )
                for spec in targets:
                    objs, keys, tfuts = _submit_msvc_source_batch(pool, build_ctx, spec)
                    geom_jobs.append((spec, objs, keys, tfuts))

        extra_futs = _submit_msvc_syntax_and_beacon_tasks(pool, msvc_env, td_path) if run_syntax else []

        if build_ctx is not None:
            mdi_err = mdi_fut.result() if mdi_fut is not None else None
            if mdi_err:
                failures.append(mdi_err)
            link_futs: list[Future[str | None]] = []
            for spec, obj_paths, obj_keys, tu_futs in geom_jobs:
                geom_ok = (mdi_err is None) or (not spec.link_mdi)
                for fut in tu_futs:
                    err = fut.result()
                    if err:
                        failures.append(err)
                        geom_ok = False
                if geom_ok:
                    link_futs.append(pool.submit(_link_and_run_msvc_geom, build_ctx, spec, obj_paths, obj_keys))
            for lfut in link_futs:
                lerr = lfut.result()
                if lerr:
                    failures.append(lerr)

        for fut in extra_futs:
            err = fut.result()
            if err:
                failures.append(err)

    if cache_root is not None:
        prune_host_cache(cache_root)


def _resolve_host_gpp() -> str | None:
    env_cxx = os.environ.get("CXX", "").strip()
    if env_cxx:
        found = shutil.which(env_cxx)
        if found:
            return found
    return shutil.which("g++-15") or shutil.which("g++") or shutil.which("clang++")


def build_cached_host_binary(
    geom_lbl: str,
    defs: tuple[str, ...],
    *,
    use_cache: bool = True,
    out_dir: Path | None = None,
) -> Path:
    """Build or reuse a cached C++20 UI+Core host binary (shared by `tests/e2e/test_real_cross_stack.py`)."""
    failures: list[str] = []
    host_core_rels, geom_ui_rels, ui_mdi_cpp = _collect_and_validate_host_sources(failures)
    if failures:
        raise RuntimeError("; ".join(failures))

    full_defs = _with_auto_font_defs(defs)
    rel_sources = (
        *host_core_rels,
        *geom_ui_rels,
        "tests/host/host_ppa_backend.cpp",
        "tests/host/test_lpk2_fuzz.cpp",
        "tests/host/test_main.cpp",
        *(rel for _, rel in UI_HOST_SUITES),
    )
    spec = _HostTargetSpec(
        label=geom_lbl,
        defs=full_defs,
        sources=rel_sources,
        gpp_inc_flags=UI_HOST_INC_FLAGS,
        msvc_inc_flags=MSVC_UI_INC_FLAGS,
        link_mdi=True,
        apply_filter=False,
    )
    cache_root = HOST_CACHE_DIR if (use_cache and cache_enabled()) else None
    workers = min(max(os.cpu_count() or 4, 2), 8)
    digests = HeaderDigestIndex(ROOT)

    gpp = _resolve_host_gpp()
    if gpp:
        ccache = None if os.environ.get("LATTER_DISABLE_CCACHE") == "1" else shutil.which("ccache")
        compile_env = _gpp_compile_env(ccache)
        with tempfile.TemporaryDirectory() as td, ThreadPoolExecutor(max_workers=workers) as pool:
            td_path = Path(td)
            san_flags = tuple(_probe_gpp_sanitizers(gpp, td_path))
            compiler_id = get_gpp_banner(gpp)
            mdi_obj, mdi_key, mdi_fut = _prepare_gpp_mdi(
                pool, gpp, compiler_id, ccache, compile_env, san_flags, td_path, cache_root, digests, ui_mdi_cpp
            )
            ctx = _GppGeomBuildCtx(
                gpp=gpp,
                compiler_id=compiler_id,
                ccache=ccache,
                compile_env=compile_env,
                san_flags=san_flags,
                td_path=td_path,
                cache_root=cache_root,
                digests=digests,
                mdi_obj=mdi_obj,
                mdi_key=mdi_key,
                suite_filter=None,
            )
            objs, keys, tfuts = _submit_gpp_source_batch(pool, ctx, spec)
            errs = [e for e in ([mdi_fut.result() if mdi_fut else None, *(f.result() for f in tfuts)]) if e]
            if errs:
                raise RuntimeError("\n".join(errs))
            bin_path, lerr = _link_gpp_geom(ctx, geom_lbl, objs, keys, link_mdi=True, out_dir=out_dir)
            if lerr or bin_path is None:
                raise RuntimeError(lerr or f"Failed to link {geom_lbl}")
            return bin_path

    if os.name == "nt" and (vcvars := find_msvc_vcvars()) is not None:
        msvc_env, compiler_id = capture_msvc_env(vcvars)
        with tempfile.TemporaryDirectory() as td, ThreadPoolExecutor(max_workers=workers) as pool:
            td_path = Path(td)
            mdi_obj = None
            mdi_key = None
            mdi_fut = None
            if ui_mdi_cpp is not None:
                mdi_rel = ui_mdi_cpp.relative_to(ROOT).as_posix()
                mdi_key = compute_obj_key(
                    compiler_id, (*MSVC_COMPILE_FLAGS, "/Iinclude"), (), mdi_rel, digests.transitive_digest(ui_mdi_cpp)
                )
                mdi_obj = (
                    cached_obj_path(cache_root, mdi_key, ".obj")
                    if cache_root is not None
                    else (td_path / "ui_mdi.obj")
                )
            ctx = _MsvcBuildCtx(
                msvc_env=msvc_env,
                compiler_id=compiler_id,
                td_path=td_path,
                cache_root=cache_root,
                digests=digests,
                mdi_obj=mdi_obj,
                mdi_key=mdi_key,
                suite_filter=None,
            )
            if ui_mdi_cpp is not None and mdi_obj is not None:
                mdi_fut = pool.submit(
                    _compile_msvc_tu,
                    ctx,
                    "UI_MDI",
                    (),
                    ui_mdi_cpp.relative_to(ROOT).as_posix(),
                    mdi_obj,
                    use_atomic=cache_root is not None,
                    inc_flags=("/Iinclude",),
                )
            objs, keys, tfuts = _submit_msvc_source_batch(pool, ctx, spec)
            errs = [e for e in ([mdi_fut.result() if mdi_fut else None, *(f.result() for f in tfuts)]) if e]
            if errs:
                raise RuntimeError("\n".join(errs))
            bin_path, lerr = _link_msvc_geom(ctx, geom_lbl, objs, keys, link_mdi=True, out_dir=out_dir)
            if lerr or bin_path is None:
                raise RuntimeError(lerr or f"Failed to link {geom_lbl}")
            return bin_path

    raise RuntimeError("No C++20 host compiler (g++, clang++, or MSVC cl.exe) found")


def run_subprocess_gates(
    failures: list[str],
    *,
    run_py_tools: bool = True,
    run_host_tests: bool = True,
    run_syntax: bool = True,
    geom_shard: tuple[int, int] | None = None,
    quick_geoms: bool = False,
    suite_filter: str | None = None,
    no_cache: bool = False,
) -> None:
    """Run Python codegen/protocol/board/sound tools and C++20 host unit & syntax gates."""
    if run_py_tools:
        _run_py_tool_gates(failures)
    if not run_host_tests and not run_syntax:
        return

    gpp = _resolve_host_gpp()
    if gpp:
        _run_gpp_gates(
            gpp,
            run_host_tests=run_host_tests,
            run_syntax=run_syntax,
            geom_shard=geom_shard,
            quick_geoms=quick_geoms,
            suite_filter=suite_filter,
            no_cache=no_cache,
            failures=failures,
        )
        return
    if os.name == "nt":
        vcvars = find_msvc_vcvars()
        if vcvars is not None:
            _run_msvc_gates(
                vcvars,
                run_host_tests=run_host_tests,
                run_syntax=run_syntax,
                geom_shard=geom_shard,
                quick_geoms=quick_geoms,
                suite_filter=suite_filter,
                no_cache=no_cache,
                failures=failures,
            )
            return
    failures.append("[HOST COMPILER] No C++20 compiler (g++, clang++, or MSVC cl.exe) found on PATH")
