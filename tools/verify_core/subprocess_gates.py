"""Subprocess tool gates, 9-geometry ASan/UBSan/-Werror host test runner, and trait matrix checks."""

from __future__ import annotations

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
from .host_stubs_idf import write_beacon_host_test, write_host_ui_stubs
from .yaml_cpp_checks import (
    write_yaml_full_lambdas_syntax_harness,
    write_yaml_lambdas_syntax_harness,
)

ESP32_ONLY_CORE_TUS: Final[frozenset[str]] = frozenset(
    {
        "audio_es8311.cpp",
        "esphome_bridge.cpp",
        "imu_qmi8658.cpp",
        "touch_hal.cpp",
    }
)

STACK_USAGE_LIMIT_BYTES: Final[int] = 2048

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
        "S3_ESP32",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_FONT",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "CONFIG_IDF_TARGET_ESP32S3=1",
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
    (
        "TOUCHLESS_AUDIOLESS_ESP32",
        (
            "USE_ESP32",
            "ESP_PLATFORM",
            "USE_I2C",
            "USE_API",
            "USE_WIFI",
            "USE_LATTER_BEACON",
            "USE_FONT",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "LATTER_SCREEN_W=800",
            "LATTER_SCREEN_H=480",
            "LATTER_PANEL_PPI=187",
            "LATTER_ROUND_DISPLAY=0",
            "LATTER_CORNER_R=0",
            "LATTER_VIEW_SCALE_PCT=135",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=1",
            "LATTER_HAS_TOUCH=0",
            "LATTER_HAS_AUDIO=0",
            "LATTER_HAS_SPEAKER=0",
            "LATTER_HAS_MIC=0",
            "LATTER_HAS_HW_JPEG=0",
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
            "USE_WIFI",
            "USE_WIFI_RUNTIME_ROAMING_SUPPRESSION",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_LOOP_PROBE",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=1",
            "LATTER_SCREEN_W=466",
            "LATTER_SCREEN_H=466",
            "LATTER_PANEL_PPI=266",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=500",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=0",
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
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_LOOP_PROBE",
            "CONFIG_IDF_TARGET_ESP32S3=1",
            "CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=1",
            "LATTER_SCREEN_W=410",
            "LATTER_SCREEN_H=502",
            "LATTER_PANEL_PPI=315",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=400",
            "LATTER_HAS_IMU=1",
            "LATTER_HAS_RTC=1",
            "LATTER_IS_STATIONARY=0",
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
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_LOOP_PROBE",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_SCREEN_W=320",
            "LATTER_SCREEN_H=480",
            "LATTER_PANEL_PPI=165",
            "LATTER_C6_RESET_PIN=54",
            "LATTER_HAS_BATTERY=1",
            "LATTER_BATTERY_MAH=1000",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=0",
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
            "USE_WIFI",
            "USE_WIFI_RUNTIME_ROAMING_SUPPRESSION",
            "USE_VOICE_ASSISTANT",
            "USE_MICRO_WAKE_WORD",
            "USE_MICROPHONE",
            "USE_LATTER_LOOP_PROBE",
            "CONFIG_IDF_TARGET_ESP32P4=1",
            "CONFIG_ESP_TIMER_IN_IRAM=1",
            "USE_ESP32_VARIANT_ESP32P4=1",
            "LATTER_CHIP_P4=1",
            "LATTER_PANEL_IPS=1",
            "LATTER_SCREEN_W=720",
            "LATTER_SCREEN_H=720",
            "LATTER_PANEL_PPI=254",
            "LATTER_C6_RESET_PIN=54",
            "LATTER_HAS_BATTERY=0",
            "LATTER_HAS_IMU=0",
            "LATTER_HAS_RTC=0",
            "LATTER_IS_STATIONARY=1",
        ),
    ),
)


UI_SYNTAX_CHUNK_SIZE: Final[int] = 10
HOST_INC_FLAGS: Final[tuple[str, ...]] = (
    "-Iinclude",
    "-Icomponents/latter_core",
    "-Icomponents/latter_ui",
    "-Itests/host",
)


def parse_geom_shard(spec: str) -> tuple[int, int]:
    """Parse a 1-based geometry shard specification `K/N` (e.g. `1/3`)."""
    match = re.fullmatch(r"(\d+)/(\d+)", spec.strip())
    if not match:
        raise ValueError(f"invalid --geom-shard {spec!r}; expected K/N (e.g. 1/3)")
    shard_idx, shard_total = int(match.group(1)), int(match.group(2))
    if shard_total < 1 or not (1 <= shard_idx <= shard_total):
        raise ValueError(f"--geom-shard {spec!r} requires 1 <= K <= N")
    return shard_idx, shard_total


def _select_host_geoms(
    geom_shard: tuple[int, int] | None,
) -> tuple[tuple[str, tuple[str, ...]], ...]:
    if geom_shard is None:
        return HOST_GEOM_CONFIGS
    shard_idx, shard_total = geom_shard
    return HOST_GEOM_CONFIGS[shard_idx - 1 :: shard_total]


def _run_py_tool_gates(failures: list[str]) -> None:
    py_tools = (
        ("PROTOCOL CODEGEN", ["tools/gen_protocol.py", "--check"]),
        ("PROTOCOL USAGE", ["tools/check_protocol_usage.py"]),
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


def _collect_and_validate_host_sources(failures: list[str]) -> tuple[list[Path], list[Path], list[Path], Path | None]:
    """Return `(test_cpps, host_core_cpps, geom_ui_cpps, ui_mdi_cpp)` after checking `tests/host/` structure."""
    host_dir = ROOT / "tests" / "host"
    if not (host_dir / "test_harness.h").is_file():
        failures.append("[HOST TESTS] tests/host/test_harness.h missing")
    test_cpps = sorted(host_dir.glob("*.cpp"))
    found_names = {p.name for p in test_cpps}
    if "test_main.cpp" not in found_names:
        failures.append("[HOST TESTS] tests/host/test_main.cpp missing")
    suite_tus = [name for name in found_names if name.startswith("test_") and name != "test_main.cpp"]
    if not suite_tus:
        failures.append("[HOST TESTS] tests/host/ must contain at least one test_*.cpp suite alongside test_main.cpp")
    for tf in [*test_cpps, *sorted(host_dir.glob("*.h"))]:
        clean = strip_cpp_comments(tf.read_text(encoding="utf-8"))
        if re.search(r'#\s*include\s*"[^"]+\.cpp"', clean):
            failures.append(f"[HOST TESTS] {tf.relative_to(ROOT).as_posix()} uses forbidden unity-build #include *.cpp")

    host_core_cpps = [
        p for p in sorted((ROOT / "components" / "latter_core").glob("*.cpp")) if p.name not in ESP32_ONLY_CORE_TUS
    ]
    all_ui_cpps = sorted((ROOT / "components" / "latter_ui").glob("*.cpp"))
    ui_mdi_cpp = next((p for p in all_ui_cpps if p.name == "ui_mdi.cpp"), None)
    geom_ui_cpps = [p for p in all_ui_cpps if p.name != "ui_mdi.cpp"]
    return test_cpps, host_core_cpps, geom_ui_cpps, ui_mdi_cpp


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
    # Relative -I and source paths + NOHASHDIR keep ccache hits portable across checkouts.
    env.setdefault("CCACHE_NOHASHDIR", "true")
    return env


@dataclass(frozen=True)
class _GppGeomBuildCtx:
    gpp: str
    ccache: str | None
    compile_env: dict[str, str] | None
    san_flags: list[str]
    td_path: Path
    mdi_obj: Path | None
    rel_sources: tuple[str, ...]


def _compile_gpp_tu(
    ctx: _GppGeomBuildCtx,
    geom_lbl: str,
    def_flags: tuple[str, ...],
    src_rel: str,
    obj_path: Path,
) -> str | None:
    prefix = [ctx.ccache, ctx.gpp] if ctx.ccache else [ctx.gpp]
    cmd = [
        *prefix,
        "-std=c++20",
        "-O1",
        "-Wall",
        "-Wextra",
        "-Werror",
        *ctx.san_flags,
        *HOST_INC_FLAGS,
        *def_flags,
        "-c",
        src_rel,
        "-o",
        str(obj_path),
    ]
    comp = run_trusted_cmd(cmd, cwd=ROOT, env=ctx.compile_env)
    if comp.returncode != 0:
        return f"[HOST TESTS COMPILE ({geom_lbl} {src_rel})] {(comp.stderr or comp.stdout).strip()}"
    return None


def _link_and_run_gpp_geom(
    ctx: _GppGeomBuildCtx,
    geom_lbl: str,
    obj_paths: list[Path],
) -> str | None:
    bin_path = ctx.td_path / (f"{geom_lbl}.exe" if os.name == "nt" else geom_lbl)
    link_cmd = [
        ctx.gpp,
        "-std=c++20",
        "-O1",
        *ctx.san_flags,
        *[str(o) for o in obj_paths],
        *([str(ctx.mdi_obj)] if ctx.mdi_obj is not None else []),
        "-o",
        str(bin_path),
    ]
    link = run_trusted_cmd(link_cmd, cwd=ROOT)
    if link.returncode != 0:
        return f"[HOST TESTS LINK ({geom_lbl})] {(link.stderr or link.stdout).strip()}"
    env = os.environ.copy()
    env.setdefault("ASAN_OPTIONS", "detect_leaks=1:halt_on_error=1")
    env.setdefault("UBSAN_OPTIONS", "print_stacktrace=1:halt_on_error=1")
    run = run_trusted_cmd([str(bin_path)], env=env)
    if run.returncode != 0:
        return f"[HOST TESTS RUN ({geom_lbl})] {(run.stderr or run.stdout).strip()}"
    return None


def _compile_gpp_mdi_obj(
    gpp: str,
    ccache: str | None,
    compile_env: dict[str, str] | None,
    san_flags: list[str],
    ui_mdi_rel: str,
    mdi_obj: Path,
) -> str | None:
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
            str(mdi_obj),
        ],
        cwd=ROOT,
        env=compile_env,
    )
    if mcomp.returncode != 0:
        return f"[UI MDI COMPILE] {(mcomp.stderr or mcomp.stdout).strip()}"
    return None


def _run_gpp_cmd_gate(tag: str, cmd: list[str], *, cwd: Path | None = None) -> str | None:
    res = run_trusted_cmd(cmd, cwd=cwd)
    if res.returncode != 0:
        return f"[{tag}] {(res.stderr or res.stdout).strip()}"
    return None


def _run_gpp_beacon_vhci(gpp: str, beacon_inc: Path, stub_dir: Path, td_path: Path) -> str | None:
    beacon_cpp = beacon_inc / "latter_beacon.cpp"
    beacon_test_cpp = td_path / "beacon_host_test.cpp"
    write_beacon_host_test(beacon_test_cpp)
    beacon_bin = td_path / ("beacon_host_test.exe" if os.name == "nt" else "beacon_host_test")
    bcomp = run_trusted_cmd(
        [
            gpp, "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", "-DUSE_ESP32",
            f"-I{beacon_inc}", f"-I{stub_dir}", str(beacon_cpp), str(beacon_test_cpp), "-o", str(beacon_bin),
        ]
    )
    if bcomp.returncode != 0:
        return f"[BEACON VHCI COMPILE] {(bcomp.stderr or bcomp.stdout).strip()}"
    brun = run_trusted_cmd([str(beacon_bin)])
    if brun.returncode != 0:
        return f"[BEACON VHCI RUN] {(brun.stderr or brun.stdout).strip()}"
    return None


def _submit_gpp_ui_matrix_tasks(
    pool: ThreadPoolExecutor,
    gpp: str,
    td_path: Path,
    stub_dir: Path,
    futs: list[Future[str | None]],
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
        gpp, "-std=c++20", "-fsyntax-only", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror",
        f"-I{ROOT / 'include'}", f"-I{core_inc}", f"-I{ui_inc}", f"-I{beacon_inc}", f"-I{stub_dir}",
    ]
    for cfg_lbl, defs in UI_TRAIT_MATRICES:
        def_flags = [f"-D{d}" for d in defs]
        extra_tus: list[Path] = []
        if cfg_lbl != "TOUCHLESS_AUDIOLESS_ESP32":
            extra_tus = (
                ([full_lam_esp] if has_esp_lam else [])
                if "USE_ESP32" in defs
                else ([full_lam_host] if has_host_lam else [])
            )
        # ui_mdi.cpp only branches on USE_ESP32 (zero geometry #ifdefs); syntax-check it once as its own task.
        if cfg_lbl == "S3_ESP32" and ui_mdi_cpp is not None:
            futs.append(
                pool.submit(
                    _run_gpp_cmd_gate,
                    f"UI/YAML CPP SYNTAX ({cfg_lbl} ui_mdi)",
                    [*base_flags, *def_flags, str(ui_mdi_cpp)],
                )
            )
        tus = [*geom_ui_cpps, *extra_tus]
        for start in range(0, len(tus), UI_SYNTAX_CHUNK_SIZE):
            chunk = tus[start : start + UI_SYNTAX_CHUNK_SIZE]
            futs.append(
                pool.submit(
                    _run_gpp_cmd_gate,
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
    stub_dir: Path,
    futs: list[Future[str | None]],
) -> None:
    if not _is_real_gcc_gpp(gpp, td_path):
        return
    core_inc = ROOT / "components" / "latter_core"
    ui_inc = ROOT / "components" / "latter_ui"
    beacon_inc = ROOT / "components" / "latter_beacon"
    core_cpps = sorted(core_inc.glob("*.cpp"))
    ui_cpps = [p for p in sorted(ui_inc.glob("*.cpp")) if p.name != "ui_mdi.cpp"]
    stack_flag = f"-Wstack-usage={STACK_USAGE_LIMIT_BYTES}"

    for cfg_lbl, defs in CORE_TRAIT_MATRICES:
        base = [
            gpp, "-std=c++20", "-O2", "-S", stack_flag, "-Wall", "-Wextra", "-Werror",
            f"-I{ROOT / 'include'}", f"-I{core_inc}", f"-I{stub_dir}", *[f"-D{d}" for d in defs],
        ]
        for cpp in core_cpps:
            futs.append(
                pool.submit(
                    _run_gpp_cmd_gate,
                    f"STACK USAGE >{STACK_USAGE_LIMIT_BYTES}B ({cfg_lbl} {cpp.name})",
                    [*base, str(cpp), "-o", os.devnull],
                )
            )

    ui_stack_cfgs = [c for c in UI_TRAIT_MATRICES if c[0] in ("S3_ESP32", "P4_ESP32")]
    for cfg_lbl, defs in ui_stack_cfgs:
        base = [
            gpp, "-std=c++20", "-O2", "-S", stack_flag, "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror",
            f"-I{ROOT / 'include'}", f"-I{core_inc}", f"-I{ui_inc}", f"-I{beacon_inc}", f"-I{stub_dir}",
            *[f"-D{d}" for d in defs],
        ]
        for cpp in ui_cpps:
            futs.append(
                pool.submit(
                    _run_gpp_cmd_gate,
                    f"STACK USAGE >{STACK_USAGE_LIMIT_BYTES}B ({cfg_lbl} {cpp.name})",
                    [*base, str(cpp), "-o", os.devnull],
                )
            )


def _submit_gpp_syntax_and_beacon_tasks(
    pool: ThreadPoolExecutor,
    gpp: str,
    td_path: Path,
) -> list[Future[str | None]]:
    futs: list[Future[str | None]] = []
    lam_cpp = td_path / "yaml_lambdas_check.cpp"
    if write_yaml_lambdas_syntax_harness(lam_cpp) > 0:
        futs.append(
            pool.submit(
                _run_gpp_cmd_gate,
                "YAML LAMBDA COMPILE",
                [gpp, "-std=c++20", "-fsyntax-only", "-Wall", "-Wextra", "-Werror", f"-I{ROOT / 'include'}", str(lam_cpp)],
            )
        )

    stub_dir = td_path / "ui_stubs"
    write_host_ui_stubs(stub_dir)
    beacon_inc = ROOT / "components" / "latter_beacon"
    beacon_cpp = beacon_inc / "latter_beacon.cpp"
    core_inc = ROOT / "components" / "latter_core"

    if beacon_cpp.is_file():
        futs.append(pool.submit(_run_gpp_beacon_vhci, gpp, beacon_inc, stub_dir, td_path))
        futs.append(
            pool.submit(
                _run_gpp_cmd_gate,
                "BEACON HOSTED COMPILE",
                [
                    gpp, "-std=c++20", "-fsyntax-only", "-Wall", "-Wextra", "-Werror",
                    "-DUSE_ESP32", "-DUSE_LATTER_BEACON_HOSTED", f"-I{beacon_inc}", f"-I{stub_dir}", str(beacon_cpp),
                ],
            )
        )

    core_cpps = sorted(core_inc.glob("*.cpp"))
    for cfg_lbl, defs in CORE_TRAIT_MATRICES:
        futs.append(
            pool.submit(
                _run_gpp_cmd_gate,
                f"CORE CPP SYNTAX ({cfg_lbl})",
                [
                    gpp, "-std=c++20", "-fsyntax-only", "-Wall", "-Wextra", "-Werror",
                    f"-I{ROOT / 'include'}", f"-I{core_inc}", f"-I{stub_dir}",
                    *[f"-D{d}" for d in defs], *[str(p) for p in core_cpps],
                ],
            )
        )

    _submit_gpp_ui_matrix_tasks(pool, gpp, td_path, stub_dir, futs)
    _submit_gpp_stack_usage_tasks(pool, gpp, td_path, stub_dir, futs)
    return futs


def _submit_gpp_host_geoms(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    selected_geoms: tuple[tuple[str, tuple[str, ...]], ...],
) -> list[tuple[str, list[Path], list[Future[str | None]]]]:
    geom_jobs: list[tuple[str, list[Path], list[Future[str | None]]]] = []
    for geom_lbl, defs in selected_geoms:
        obj_dir = ctx.td_path / f"obj_{geom_lbl}"
        obj_dir.mkdir(parents=True, exist_ok=True)
        def_flags = tuple(f"-D{d}" for d in defs)
        obj_paths: list[Path] = []
        tu_futs: list[Future[str | None]] = []
        for idx, src_rel in enumerate(ctx.rel_sources):
            obj_path = obj_dir / f"{idx:03d}_{Path(src_rel).stem}.o"
            obj_paths.append(obj_path)
            tu_futs.append(pool.submit(_compile_gpp_tu, ctx, geom_lbl, def_flags, src_rel, obj_path))
        geom_jobs.append((geom_lbl, obj_paths, tu_futs))
    return geom_jobs


def _collect_gpp_host_geoms(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    mdi_fut: Future[str | None] | None,
    geom_jobs: list[tuple[str, list[Path], list[Future[str | None]]]],
    failures: list[str],
) -> None:
    mdi_err = mdi_fut.result() if mdi_fut is not None else None
    if mdi_err:
        failures.append(mdi_err)

    link_futs: list[Future[str | None]] = []
    for geom_lbl, obj_paths, tu_futs in geom_jobs:
        geom_ok = mdi_err is None
        for fut in tu_futs:
            err = fut.result()
            if err:
                failures.append(err)
                geom_ok = False
        if geom_ok:
            link_futs.append(pool.submit(_link_and_run_gpp_geom, ctx, geom_lbl, obj_paths))

    for lfut in link_futs:
        lerr = lfut.result()
        if lerr:
            failures.append(lerr)


def _submit_gpp_p4_ppa_mock(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    selected_geoms: tuple[tuple[str, tuple[str, ...]], ...],
) -> tuple[list[Path], list[Future[str | None]], tuple[str, ...]] | None:
    p4_entry = next(((lbl, defs) for lbl, defs in selected_geoms if lbl == "GEOM_720x720_DESK"), None)
    if p4_entry is None:
        return None
    ppa_sources = [
        s for s in ctx.rel_sources
        if not s.startswith("tests/host/") or s == "tests/host/test_lpk2_fuzz.cpp"
    ]
    if "tests/host/test_lpk2_fuzz.cpp" not in ppa_sources:
        return None
    obj_dir = ctx.td_path / "obj_P4_PPA_MOCK"
    obj_dir.mkdir(parents=True, exist_ok=True)
    def_flags = tuple(f"-D{d}" for d in (*p4_entry[1], "LATTER_FB_PPA=1", "LATTER_PPA_STANDALONE_MAIN=1"))
    obj_paths: list[Path] = []
    tu_futs: list[Future[str | None]] = []
    for idx, src_rel in enumerate(ppa_sources):
        obj_path = obj_dir / f"{idx:03d}_{Path(src_rel).stem}.o"
        obj_paths.append(obj_path)
        tu_futs.append(pool.submit(_compile_gpp_tu, ctx, "P4_PPA_MOCK", def_flags, src_rel, obj_path))
    return obj_paths, tu_futs, def_flags


def _submit_gpp_cap_absent_matrix(
    pool: ThreadPoolExecutor,
    ctx: _GppGeomBuildCtx,
    selected_geoms: tuple[tuple[str, tuple[str, ...]], ...],
) -> tuple[list[Path], list[Future[str | None]], tuple[str, ...]] | None:
    cap_entry = next(((lbl, defs) for lbl, defs in selected_geoms if lbl == "GEOM_480x480_MOBILE"), None)
    if cap_entry is None:
        return None
    cap_sources = [
        s for s in ctx.rel_sources
        if not s.startswith("tests/host/") or s == "tests/host/test_cap_absent_matrix.cpp"
    ]
    if "tests/host/test_cap_absent_matrix.cpp" not in cap_sources:
        return None
    obj_dir = ctx.td_path / "obj_CAP_ABSENT_MATRIX"
    obj_dir.mkdir(parents=True, exist_ok=True)
    def_flags = tuple(
        f"-D{d}"
        for d in (
            *cap_entry[1],
            "LATTER_HAS_TOUCH=0",
            "LATTER_HAS_AUDIO=0",
            "LATTER_HAS_MIC=0",
            "LATTER_HAS_SPEAKER=0",
            "LATTER_CAP_ABSENT_STANDALONE_MAIN=1",
        )
    )
    obj_paths: list[Path] = []
    tu_futs: list[Future[str | None]] = []
    for idx, src_rel in enumerate(cap_sources):
        obj_path = obj_dir / f"{idx:03d}_{Path(src_rel).stem}.o"
        obj_paths.append(obj_path)
        tu_futs.append(pool.submit(_compile_gpp_tu, ctx, "CAP_ABSENT_MATRIX", def_flags, src_rel, obj_path))
    return obj_paths, tu_futs, def_flags


def _run_gpp_gates(
    gpp: str,
    *,
    run_host_tests: bool,
    run_syntax: bool,
    geom_shard: tuple[int, int] | None,
    failures: list[str],
) -> None:
    test_cpps, host_core_cpps, geom_ui_cpps, ui_mdi_cpp = _collect_and_validate_host_sources(failures)
    if run_host_tests and not test_cpps:
        return
    workers = min(max(os.cpu_count() or 4, 2), 8)
    ccache = None if os.environ.get("LATTER_DISABLE_CCACHE") == "1" else shutil.which("ccache")
    compile_env = _gpp_compile_env(ccache)

    with tempfile.TemporaryDirectory() as td, ThreadPoolExecutor(max_workers=workers) as pool:
        td_path = Path(td)
        mdi_fut: Future[str | None] | None = None
        geom_jobs: list[tuple[str, list[Path], list[Future[str | None]]]] = []
        ppa_job: tuple[list[Path], list[Future[str | None]], tuple[str, ...]] | None = None
        cap_job: tuple[list[Path], list[Future[str | None]], tuple[str, ...]] | None = None
        build_ctx: _GppGeomBuildCtx | None = None

        if run_host_tests:
            san_flags = _probe_gpp_sanitizers(gpp, td_path)
            mdi_obj: Path | None = (td_path / "ui_mdi.o") if ui_mdi_cpp is not None else None
            if ui_mdi_cpp is not None and mdi_obj is not None:
                ui_mdi_rel = ui_mdi_cpp.relative_to(ROOT).as_posix()
                mdi_fut = pool.submit(_compile_gpp_mdi_obj, gpp, ccache, compile_env, san_flags, ui_mdi_rel, mdi_obj)
            rel_sources = tuple(p.relative_to(ROOT).as_posix() for p in (*host_core_cpps, *geom_ui_cpps, *test_cpps))
            build_ctx = _GppGeomBuildCtx(
                gpp=gpp,
                ccache=ccache,
                compile_env=compile_env,
                san_flags=san_flags,
                td_path=td_path,
                mdi_obj=mdi_obj,
                rel_sources=rel_sources,
            )
            selected = _select_host_geoms(geom_shard)
            geom_jobs = _submit_gpp_host_geoms(pool, build_ctx, selected)
            ppa_job = _submit_gpp_p4_ppa_mock(pool, build_ctx, selected)
            cap_job = _submit_gpp_cap_absent_matrix(pool, build_ctx, selected)

        extra_futs = _submit_gpp_syntax_and_beacon_tasks(pool, gpp, td_path) if run_syntax else []

        if build_ctx is not None:
            _collect_gpp_host_geoms(pool, build_ctx, mdi_fut, geom_jobs, failures)
            if ppa_job is not None:
                ppa_objs, ppa_futs, _ = ppa_job
                ppa_ok = (mdi_fut.result() is None) if mdi_fut is not None else True
                for fut in ppa_futs:
                    err = fut.result()
                    if err:
                        failures.append(err)
                        ppa_ok = False
                if ppa_ok:
                    lerr = _link_and_run_gpp_geom(build_ctx, "P4_PPA_MOCK", ppa_objs)
                    if lerr:
                        failures.append(lerr)
            if cap_job is not None:
                cap_objs, cap_futs, _ = cap_job
                cap_ok = (mdi_fut.result() is None) if mdi_fut is not None else True
                for fut in cap_futs:
                    err = fut.result()
                    if err:
                        failures.append(err)
                        cap_ok = False
                if cap_ok:
                    lerr = _link_and_run_gpp_geom(build_ctx, "CAP_ABSENT_MATRIX", cap_objs)
                    if lerr:
                        failures.append(lerr)

        for fut in extra_futs:
            err = fut.result()
            if err:
                failures.append(err)


def _find_msvc_vcvars() -> Path | None:
    candidates = (
        Path(r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"),
        Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"),
        Path(r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"),
    )
    return next((p for p in candidates if p.is_file()), None)


def _run_msvc_gates(
    vcvars: Path,
    *,
    run_host_tests: bool,
    run_syntax: bool,
    geom_shard: tuple[int, int] | None,
    failures: list[str],
) -> None:
    test_cpps, host_core_cpps, geom_ui_cpps, ui_mdi_cpp = _collect_and_validate_host_sources(failures)
    if run_host_tests and not test_cpps:
        return
    with tempfile.TemporaryDirectory() as td:
        td_path = Path(td)
        bat_lines = [
            "@echo off",
            f'call "{vcvars}" >nul',
            "if errorlevel 1 exit /b 1",
        ]
        if run_host_tests:
            mdi_obj_arg = ""
            if ui_mdi_cpp is not None:
                mdi_obj = td_path / "ui_mdi.obj"
                bat_lines.extend(
                    [
                        (
                            f"cl /nologo /utf-8 /std:c++20 /O1 /W4 /WX /EHsc /D_CRT_SECURE_NO_WARNINGS "
                            f'/I"{ROOT / "include"}" /c "{ui_mdi_cpp}" "/Fo:{mdi_obj}"'
                        ),
                        "if errorlevel 1 exit /b 1",
                    ]
                )
                mdi_obj_arg = f'"{mdi_obj}"'

            src_args = " ".join(f'"{p}"' for p in (*host_core_cpps, *geom_ui_cpps, *test_cpps))
            inc_args = (
                f'/I"{ROOT / "include"}" /I"{ROOT / "components" / "latter_core"}" '
                f'/I"{ROOT / "components" / "latter_ui"}" /I"{ROOT / "tests" / "host"}"'
            )
            selected = _select_host_geoms(geom_shard)
            for geom_lbl, defs in selected:
                obj_dir = td_path / f"objs_{geom_lbl}"
                obj_dir.mkdir(parents=True, exist_ok=True)
                exe_path = td_path / f"{geom_lbl}.exe"
                def_args = " ".join(f"/D{d}" for d in defs)
                bat_lines.extend(
                    [
                        (
                            f"cl /nologo /utf-8 /std:c++20 /O1 /W4 /WX /MP /EHsc /D_CRT_SECURE_NO_WARNINGS "
                            f'{inc_args} {def_args} {src_args} {mdi_obj_arg} "/Fe:{exe_path}" "/Fo:{obj_dir}\\\\"'
                        ),
                        "if errorlevel 1 exit /b 1",
                        f'"{exe_path}"',
                        "if errorlevel 1 exit /b 1",
                    ]
                )

            p4_entry = next(((lbl, defs) for lbl, defs in selected if lbl == "GEOM_720x720_DESK"), None)
            fuzz_cpp = next((p for p in test_cpps if p.name == "test_lpk2_fuzz.cpp"), None)
            if p4_entry is not None and fuzz_cpp is not None:
                ppa_obj_dir = td_path / "objs_P4_PPA_MOCK"
                ppa_obj_dir.mkdir(parents=True, exist_ok=True)
                ppa_exe = td_path / "P4_PPA_MOCK.exe"
                ppa_srcs = " ".join(f'"{p}"' for p in (*host_core_cpps, *geom_ui_cpps, fuzz_cpp))
                ppa_defs = " ".join(
                    f"/D{d}" for d in (*p4_entry[1], "LATTER_FB_PPA=1", "LATTER_PPA_STANDALONE_MAIN=1")
                )
                bat_lines.extend(
                    [
                        (
                            f"cl /nologo /utf-8 /std:c++20 /O1 /W4 /WX /MP /EHsc /D_CRT_SECURE_NO_WARNINGS "
                            f'{inc_args} {ppa_defs} {ppa_srcs} {mdi_obj_arg} "/Fe:{ppa_exe}" "/Fo:{ppa_obj_dir}\\\\"'
                        ),
                        "if errorlevel 1 exit /b 1",
                        f'"{ppa_exe}"',
                        "if errorlevel 1 exit /b 1",
                    ]
                )

            cap_entry = next(((lbl, defs) for lbl, defs in selected if lbl == "GEOM_480x480_MOBILE"), None)
            cap_cpp = next((p for p in test_cpps if p.name == "test_cap_absent_matrix.cpp"), None)
            if cap_entry is not None and cap_cpp is not None:
                cap_obj_dir = td_path / "objs_CAP_ABSENT_MATRIX"
                cap_obj_dir.mkdir(parents=True, exist_ok=True)
                cap_exe = td_path / "CAP_ABSENT_MATRIX.exe"
                cap_srcs = " ".join(f'"{p}"' for p in (*host_core_cpps, *geom_ui_cpps, cap_cpp))
                cap_defs = " ".join(
                    f"/D{d}"
                    for d in (
                        *cap_entry[1],
                        "LATTER_HAS_TOUCH=0",
                        "LATTER_HAS_AUDIO=0",
                        "LATTER_HAS_MIC=0",
                        "LATTER_HAS_SPEAKER=0",
                        "LATTER_CAP_ABSENT_STANDALONE_MAIN=1",
                    )
                )
                bat_lines.extend(
                    [
                        (
                            f"cl /nologo /utf-8 /std:c++20 /O1 /W4 /WX /MP /EHsc /D_CRT_SECURE_NO_WARNINGS "
                            f'{inc_args} {cap_defs} {cap_srcs} {mdi_obj_arg} "/Fe:{cap_exe}" "/Fo:{cap_obj_dir}\\\\"'
                        ),
                        "if errorlevel 1 exit /b 1",
                        f'"{cap_exe}"',
                        "if errorlevel 1 exit /b 1",
                    ]
                )

        if run_syntax:
            _append_msvc_syntax_and_beacon_lines(td_path, bat_lines)

        bat_path = td_path / "run_host_tests.cmd"
        bat_path.write_text("\r\n".join(bat_lines) + "\r\n", encoding="utf-8")
        res = run_trusted_cmd(["cmd.exe", "/c", str(bat_path)])
        if res.returncode != 0:
            failures.append(f"[HOST TESTS MSVC] {(res.stderr or res.stdout).strip()}")


def _append_msvc_syntax_and_beacon_lines(td_path: Path, bat_lines: list[str]) -> None:
    lam_cpp = td_path / "yaml_lambdas_check.cpp"
    if write_yaml_lambdas_syntax_harness(lam_cpp) > 0:
        bat_lines.extend(
            [
                (
                    f'cl /nologo /utf-8 /std:c++20 /Zs /W4 /WX /EHsc /D_CRT_SECURE_NO_WARNINGS '
                    f'/I"{ROOT / "include"}" "{lam_cpp}"'
                ),
                "if errorlevel 1 exit /b 1",
            ]
        )
    stub_dir = td_path / "ui_stubs"
    write_host_ui_stubs(stub_dir)
    beacon_inc = ROOT / "components" / "latter_beacon"
    beacon_cpp = beacon_inc / "latter_beacon.cpp"
    core_inc = ROOT / "components" / "latter_core"
    ui_inc = ROOT / "components" / "latter_ui"
    b_objs = td_path / "objs_beacon"
    b_objs.mkdir(parents=True, exist_ok=True)
    if beacon_cpp.is_file():
        beacon_test_cpp = td_path / "beacon_host_test.cpp"
        write_beacon_host_test(beacon_test_cpp)
        beacon_exe = td_path / "beacon_host_test.exe"
        bat_lines.extend(
            [
                (
                    f"cl /nologo /utf-8 /std:c++20 /O2 /W4 /WX /EHsc /DUSE_ESP32 /D_CRT_SECURE_NO_WARNINGS "
                    f'/I"{beacon_inc}" /I"{stub_dir}" "{beacon_cpp}" "{beacon_test_cpp}" '
                    f'"/Fe:{beacon_exe}" "/Fo:{b_objs}\\\\"'
                ),
                "if errorlevel 1 exit /b 1",
                f'"{beacon_exe}"',
                "if errorlevel 1 exit /b 1",
                (
                    f"cl /nologo /utf-8 /std:c++20 /Zs /W4 /WX /EHsc /DUSE_ESP32 /DUSE_LATTER_BEACON_HOSTED "
                    f'/D_CRT_SECURE_NO_WARNINGS /I"{beacon_inc}" /I"{stub_dir}" "{beacon_cpp}"'
                ),
                "if errorlevel 1 exit /b 1",
            ]
        )
    core_cpps = sorted(core_inc.glob("*.cpp"))
    if core_cpps:
        core_cpp_args = " ".join(f'"{p}"' for p in core_cpps)
        for _, defs in CORE_TRAIT_MATRICES:
            def_args = " ".join(f"/D{d}" for d in defs)
            bat_lines.extend(
                [
                    (
                        f"cl /nologo /utf-8 /std:c++20 /Zs /W4 /WX /MP /EHsc /D_CRT_SECURE_NO_WARNINGS "
                        f'/I"{ROOT / "include"}" /I"{core_inc}" /I"{stub_dir}" {def_args} {core_cpp_args}'
                    ),
                    "if errorlevel 1 exit /b 1",
                ]
            )
    all_ui_cpps = sorted(ui_inc.glob("*.cpp"))
    geom_ui_cpps = [p for p in all_ui_cpps if p.name != "ui_mdi.cpp"]
    if all_ui_cpps:
        full_lam_host = td_path / "yaml_full_lambdas_host.cpp"
        full_lam_esp = td_path / "yaml_full_lambdas_esp32.cpp"
        has_host_lam = write_yaml_full_lambdas_syntax_harness(full_lam_host, include_hal_boards=False) > 0
        has_esp_lam = write_yaml_full_lambdas_syntax_harness(full_lam_esp, include_hal_boards=True) > 0
        for cfg_lbl, defs in UI_TRAIT_MATRICES:
            # ui_mdi.cpp only branches on USE_ESP32 (zero geometry #ifdefs); syntax-check it once on S3_ESP32.
            if cfg_lbl == "TOUCHLESS_AUDIOLESS_ESP32":
                matrix_ui_cpps = geom_ui_cpps
                extra_tus = []
            else:
                matrix_ui_cpps = all_ui_cpps if cfg_lbl == "S3_ESP32" else geom_ui_cpps
                extra_tus = (
                    ([full_lam_esp] if has_esp_lam else [])
                    if "USE_ESP32" in defs
                    else ([full_lam_host] if has_host_lam else [])
                )
            ui_cpp_args = " ".join(f'"{p}"' for p in (*matrix_ui_cpps, *extra_tus))
            def_args = " ".join(f"/D{d}" for d in defs)
            # Enforce full /W4 /WX narrowing checks (no /wd4244 or /wd4267 suppressions).
            bat_lines.extend(
                [
                    (
                        f"cl /nologo /utf-8 /std:c++20 /Zs /W4 /WX /MP /EHsc /D_CRT_SECURE_NO_WARNINGS "
                        f'/I"{ROOT / "include"}" /I"{core_inc}" /I"{ui_inc}" /I"{beacon_inc}" /I"{stub_dir}" '
                        f"{def_args} {ui_cpp_args}"
                    ),
                    "if errorlevel 1 exit /b 1",
                ]
            )


def run_subprocess_gates(
    failures: list[str],
    *,
    run_py_tools: bool = True,
    run_host_tests: bool = True,
    run_syntax: bool = True,
    geom_shard: tuple[int, int] | None = None,
) -> None:
    """Run Python codegen/protocol/board/sound tools and 9-geometry C++20 host unit & syntax gates."""
    if run_py_tools:
        _run_py_tool_gates(failures)
    if not run_host_tests and not run_syntax:
        return

    gpp = shutil.which("g++") or shutil.which("clang++")
    if gpp:
        _run_gpp_gates(
            gpp,
            run_host_tests=run_host_tests,
            run_syntax=run_syntax,
            geom_shard=geom_shard,
            failures=failures,
        )
        return
    if os.name == "nt":
        vcvars = _find_msvc_vcvars()
        if vcvars is not None:
            _run_msvc_gates(
                vcvars,
                run_host_tests=run_host_tests,
                run_syntax=run_syntax,
                geom_shard=geom_shard,
                failures=failures,
            )
            return
    failures.append("[HOST COMPILER] No C++20 compiler (g++, clang++, or MSVC cl.exe) found on PATH")
