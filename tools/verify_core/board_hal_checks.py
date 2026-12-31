"""Strapping-pin, component dependency, header order, board/DMA/sleep/audio HAL, and security checks."""

from __future__ import annotations

import ast
import asyncio
import importlib.util
import json
import re
import sys
import tempfile
import threading
import types
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Final

from .common import (
    LOSSY_UI_RE,
    REQUIRED_BOARD_FLAGS,
    RETIRED_HALF_DUPLEX_RE,
    ROOT,
    SKIP_DIRS,
    STRAPPING_PINS,
    collect_yaml_include_chain,
    expand_local_yaml_includes,
    extract_substitutions,
    iter_repo_files,
    parse_latter_core_flags,
    read_text_cached,
    resolve_substitutions,
    strip_cpp_comments,
    strip_cpp_comments_cached,
    strip_yaml_comments,
    strip_yaml_comments_cached,
)

DEFAULT_WIFI_BA_WIN: Final[int] = 16
EXPECTED_OTA_HOOK_CALLS: Final[int] = 2
PROF_WINDOW_CHARS: Final[int] = 260
ALLOWED_PM_APPLY_CPP_OWNERS: Final[frozenset[str]] = frozenset(
    {"components/latter_core/pm_light_sleep.cpp"}
)
ALLOWED_HAL_POWER_APPLY_OWNERS: Final[frozenset[str]] = frozenset(
    {"components/latter_core/latter_runtime_power.cpp"}
)
_DEFINES_CACHE: dict[Path, bool] = {}
_DEFINES_CACHE_LOCK = threading.Lock()
_GENERATED_HEADER_ORDER_SKIP: Final[frozenset[str]] = frozenset(
    {"ui_mdi.cpp", "lunar_albedo_lut.cpp", "overlay_va_jazzy_data.h"}
)


def _find_sibling_pin_expr(lines: list[str], idx: int, code: str) -> str | None:
    """Locate sibling `number:` in the same YAML mapping item as `ignore_strapping_warning: true`."""
    m_inline = re.search(r"\bnumber\s*:\s*([^\s,}#]+)", code)
    if m_inline:
        return m_inline.group(1).strip("'\"")
    stripped = code.lstrip(" ")
    key_indent = (len(code) - len(stripped) + 2) if stripped.startswith("- ") else (len(code) - len(stripped))
    for up in range(idx - 1, -1, -1):
        ul = lines[up]
        if ul.lstrip().startswith("#") or not ul.strip():
            continue
        ucode = ul.split(" #", 1)[0] if " #" in ul and ul.count('"') % 2 == 0 else ul
        u_indent = len(ucode) - len(ucode.lstrip(" "))
        if ucode.lstrip(" ").startswith("- ") and u_indent + 2 == key_indent:
            m_num = re.match(r"^\s*-\s*number\s*:\s*(\S+)", ucode.rstrip())
            return m_num.group(1).strip("'\"") if m_num else None
        if u_indent < key_indent:
            break
        if u_indent == key_indent:
            m_num = re.match(r"^\s*number\s*:\s*(\S+)", ucode.rstrip())
            if m_num:
                return m_num.group(1).strip("'\"")
    for dn in range(idx + 1, len(lines)):
        dl = lines[dn]
        if dl.lstrip().startswith("#") or not dl.strip():
            continue
        dcode = dl.split(" #", 1)[0] if " #" in dl and dl.count('"') % 2 == 0 else dl
        d_indent = len(dcode) - len(dcode.lstrip(" "))
        if d_indent < key_indent or dcode.lstrip(" ").startswith("- "):
            break
        if d_indent == key_indent:
            m_num = re.match(r"^\s*number\s*:\s*(\S+)", dcode.rstrip())
            if m_num:
                return m_num.group(1).strip("'\"")
    return None


def _verify_strapping_facts(failures: list[str]) -> None:
    facts_dir = ROOT / "boards" / "facts"
    if not facts_dir.is_dir():
        return
    for fp in sorted(facts_dir.glob("*.json")):
        if fp.name == "schema.json":
            continue
        fdata = json.loads(fp.read_text(encoding="utf-8"))
        soc = fdata.get("silicon", {}).get("soc", "")
        allowed = STRAPPING_PINS.get(soc)
        if allowed is None:
            continue
        for pin in fdata.get("pins", []):
            g = pin.get("gpio")
            if pin.get("strapping") and isinstance(g, int) and g not in allowed:
                failures.append(
                    f"[STRAPPING PIN] boards/facts/{fp.name}: GPIO{g} has strapping=true, "
                    f"which is invalid on {soc} (valid: {sorted(allowed)})"
                )


@dataclass(frozen=True)
class _StrappingTargetCtx:
    target_rel: str
    soc: str
    allowed: set[int]
    subs: dict[str, str]


def verify_strapping_pins(failures: list[str]) -> None:
    """Ensure ignore_strapping_warning: true only appears on genuine strapping GPIOs for each SoC."""
    _verify_strapping_facts(failures)
    targets = (
        sorted((ROOT / "boards").glob("*.yaml"))
        + sorted((ROOT / "devices").glob("*.yaml"))
        + sorted((ROOT / "examples").glob("*.yaml"))
        + sorted((ROOT / "examples" / "bringup").glob("*.yaml"))
    )
    reported: set[tuple[str, str, int]] = set()
    for target in targets:
        chain = collect_yaml_include_chain(target)
        subs = extract_substitutions(chain)
        merged_uncommented = "\n".join(
            ln for yf in chain for ln in read_text_cached(yf).splitlines() if not ln.lstrip().startswith("#")
        )
        soc = "ESP32-P4" if re.search(r"(?m)^\s*variant\s*:\s*esp32p4\b", merged_uncommented) else "ESP32-S3"
        ctx = _StrappingTargetCtx(
            target_rel=target.relative_to(ROOT).as_posix(),
            soc=soc,
            allowed=STRAPPING_PINS[soc],
            subs=subs,
        )
        for yf in chain:
            _check_strapping_in_yaml(yf, ctx, reported, failures)


def _check_strapping_in_yaml(
    yf: Path,
    ctx: _StrappingTargetCtx,
    reported: set[tuple[str, str, int]],
    failures: list[str],
) -> None:
    yf_rel = yf.relative_to(ROOT).as_posix()
    lines = yf.read_text(encoding="utf-8").splitlines()
    for idx, raw_line in enumerate(lines):
        if raw_line.lstrip().startswith("#"):
            continue
        code = raw_line.split(" #", 1)[0] if " #" in raw_line and raw_line.count('"') % 2 == 0 else raw_line
        if not re.search(r"\bignore_strapping_warning\s*:\s*(?:true|True|yes|1)\b", code):
            continue
        pin_expr = _find_sibling_pin_expr(lines, idx, code)
        key = (ctx.soc, yf_rel, idx + 1)
        if pin_expr is None:
            if key not in reported:
                reported.add(key)
                failures.append(
                    f"[STRAPPING PIN] {ctx.target_rel} ({yf_rel}:{idx + 1}): "
                    "ignore_strapping_warning: true without resolvable sibling number:"
                )
            continue
        resolved_pin = resolve_substitutions(pin_expr, ctx.subs)
        m_gpio = re.match(r"^(?:GPIO)?(\d+)$", resolved_pin)
        if not m_gpio:
            if key not in reported:
                reported.add(key)
                failures.append(
                    f"[STRAPPING PIN] {ctx.target_rel} ({yf_rel}:{idx + 1}): "
                    f"could not resolve GPIO number from {pin_expr!r} (-> {resolved_pin!r})"
                )
            continue
        gpio_num = int(m_gpio.group(1))
        sig = (f"{ctx.soc}:{gpio_num}", yf_rel, idx + 1)
        if gpio_num not in ctx.allowed and sig not in reported:
            reported.add(sig)
            valid_str = ", ".join(f"GPIO{n}" for n in sorted(ctx.allowed))
            failures.append(
                f"[STRAPPING PIN] {ctx.target_rel} ({yf_rel}:{idx + 1}): "
                f"GPIO{gpio_num} has ignore_strapping_warning: true, which is invalid on {ctx.soc} "
                f"(strapping pins: {valid_str})"
            )


def _extract_init_deps_and_autoloads(tree: ast.Module) -> tuple[set[str], set[str]]:
    deps: set[str] = set()
    autoloads: set[str] = set()
    for node in tree.body:
        if isinstance(node, (ast.Assign, ast.AnnAssign)):
            targets = node.targets if isinstance(node, ast.Assign) else [node.target]
            names = {t.id for t in targets if isinstance(t, ast.Name)}
            if "DEPENDENCIES" in names and node.value is not None:
                deps.update(s.value for s in ast.walk(node.value) if isinstance(s, ast.Constant) and isinstance(s.value, str))
            if "AUTO_LOAD" in names and node.value is not None:
                autoloads.update(
                    s.value for s in ast.walk(node.value) if isinstance(s, ast.Constant) and isinstance(s.value, str)
                )
        elif isinstance(node, ast.FunctionDef) and node.name == "AUTO_LOAD":
            for sub in ast.walk(node):
                if isinstance(sub, ast.Return) and sub.value is not None:
                    autoloads.update(
                        lit.value
                        for lit in ast.walk(sub.value)
                        if isinstance(lit, ast.Constant) and isinstance(lit.value, str)
                    )
    return deps, autoloads


def verify_component_deps(failures: list[str]) -> None:
    """Validate ESPHome component manifests (`DEPENDENCIES` vs `AUTO_LOAD`)."""
    comp_root = ROOT / "components"
    if not comp_root.is_dir():
        failures.append("[COMPONENTS] components/ directory missing")
        return
    comp_dirs = sorted(p.name for p in comp_root.iterdir() if p.is_dir() and p.name not in SKIP_DIRS)
    failures.extend(
        f"[COMPONENTS] Required component '{req_comp}' missing (found {comp_dirs})"
        for req_comp in ("latter_beacon", "latter_core", "latter_ui")
        if req_comp not in comp_dirs
    )

    for init_py in sorted(comp_root.glob("*/__init__.py")):
        rel = init_py.relative_to(ROOT).as_posix()
        comp_name = init_py.parent.name
        try:
            tree = ast.parse(init_py.read_text(encoding="utf-8"), filename=rel)
        except SyntaxError as exc:
            failures.append(f"[COMPONENT DEPS] {rel} failed Python AST parse: {exc}")
            continue
        deps, autoloads = _extract_init_deps_and_autoloads(tree)
        overlap = sorted(deps & autoloads)
        if overlap:
            failures.append(
                f"[COMPONENT DEPS] {rel}: DEPENDENCIES {sorted(deps)} overlaps AUTO_LOAD {sorted(autoloads)} on {overlap}"
            )
        if comp_name == "latter_core" and "latter_ui" not in autoloads:
            failures.append(f"[COMPONENT DEPS] {rel}: AUTO_LOAD must wire latter_ui (found {sorted(autoloads)})")
        if "latter_hal" in (deps | autoloads):
            failures.append(f"[COMPONENT DEPS] {rel}: references retired latter_hal")


def _header_provides_esphome_defines(hdr_path: Path, visiting: set[Path] | None = None) -> bool:
    resolved = hdr_path.resolve()
    with _DEFINES_CACHE_LOCK:
        cached = _DEFINES_CACHE.get(resolved)
    if cached is not None:
        return cached
    if visiting is None:
        visiting = set()
    if resolved in visiting or not resolved.is_file():
        return False
    visiting.add(resolved)
    result = False
    clean = strip_cpp_comments_cached(resolved)
    for line in clean.splitlines():
        if re.match(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b.*\bUSE_[A-Z0-9_]+\b", line):
            result = False
            break
        m_inc = re.match(r'^\s*#\s*include\s*"([^"]+)"', line)
        if not m_inc:
            continue
        inc_target = m_inc.group(1)
        if inc_target == "esphome/core/defines.h":
            result = True
            break
        for cand in (resolved.parent / inc_target, ROOT / "include" / inc_target):
            if cand.is_file() and _header_provides_esphome_defines(cand, visiting):
                result = True
                break
        if result:
            break
    visiting.discard(resolved)
    with _DEFINES_CACHE_LOCK:
        _DEFINES_CACHE[resolved] = result
    return result


def verify_header_order(failures: list[str]) -> None:
    """Ban circular `#include "esphome.h"` in headers and ensure `esphome/core/defines.h` precedes `USE_*`."""
    for folder in ("include", "components"):
        for path in iter_repo_files(ROOT / folder):
            ext = path.suffix.lower()
            if ext not in {".h", ".hpp", ".cpp"} or path.name in _GENERATED_HEADER_ORDER_SKIP:
                continue
            rel = path.relative_to(ROOT).as_posix()
            clean = strip_cpp_comments_cached(path)
            if ext in {".h", ".hpp"}:
                if re.search(r'#\s*include\s*[<"]esphome\.h[>"]', clean) or re.search(
                    r'__has_include\s*\(\s*[<"]esphome\.h[>"]\s*\)', clean
                ):
                    failures.append(f"[HEADER ORDER] {rel} must not reference esphome.h")
                if re.search(r"(?m)^\s*using\s+namespace\s+(?:latter_ui|latter_core|latter_actions)\s*;", clean):
                    failures.append(f"[CORE DOCS] {rel} must not declare global `using namespace latter_*;`")
            _check_defines_before_use_macro(path, rel, clean, failures)


def _check_defines_before_use_macro(path: Path, rel: str, clean: str, failures: list[str]) -> None:
    defines_seen = False
    for idx, line in enumerate(clean.splitlines()):
        if re.match(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b.*\bUSE_[A-Z0-9_]+\b", line):
            if not defines_seen:
                failures.append(f"[HEADER ORDER] {rel}:{idx + 1} checks USE_* before including esphome/core/defines.h")
            break
        m_inc = re.match(r'^\s*#\s*include\s*"([^"]+)"', line)
        if not m_inc:
            continue
        inc_target = m_inc.group(1)
        if inc_target == "esphome/core/defines.h":
            break
        for cand in (path.parent / inc_target, ROOT / "include" / inc_target):
            if cand.is_file() and _header_provides_esphome_defines(cand):
                defines_seen = True
                break
        if defines_seen:
            break


def _check_single_board_target(bf: Path, sound_refs: list[str], beacon_init_py: str, failures: list[str]) -> None:
    uncommented = strip_yaml_comments(expand_local_yaml_includes(bf))
    flags = parse_latter_core_flags(uncommented)
    failures.extend(
        f"[BOARD TRAITS] {bf.name} missing {flag} (via latter_core: schema)"
        for flag in REQUIRED_BOARD_FLAGS
        if flag not in flags
    )
    expected_opt = "PERF" if flags.get("LATTER_CHIP_P4") == "1" else "SIZE"
    if not re.search(rf"(?m)^\s*compiler_optimization:\s*{expected_opt}\b", uncommented):
        failures.append(f"[BOARD TRAITS] {bf.name} missing compiler_optimization: {expected_opt}")
    if "CONFIG_COMPILER_OPTIMIZATION_PERF" in uncommented or "CONFIG_COMPILER_OPTIMIZATION_SIZE" in uncommented:
        failures.append(
            f"[BOARD TRAITS] {bf.name} sets raw CONFIG_COMPILER_OPTIMIZATION_* (use advanced.compiler_optimization: {expected_opt})"
        )
    if 'CONFIG_SPIRAM_USE_MALLOC: "y"' in uncommented and 'CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"' not in uncommented:
        failures.append(
            f'[BOARD TRAITS] {bf.name} sets CONFIG_SPIRAM_USE_MALLOC: "y" without CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"'
        )
    expected_always_internal = "128" if flags.get("LATTER_CHIP_P4") == "1" else "32"
    if f'CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL: "{expected_always_internal}"' not in uncommented:
        failures.append(
            f'[BOARD TRAITS] {bf.name} missing CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL: "{expected_always_internal}"'
        )
    _check_board_wifi_and_audio(bf.name, uncommented, sound_refs, failures)
    _check_board_light_sleep(bf.name, uncommented, beacon_init_py, failures)
    _check_board_p4_and_dsi(bf.name, uncommented, flags, failures)
    if flags.get("LATTER_HAS_BATTERY") == "1":
        subs = extract_substitutions(collect_yaml_include_chain(bf))
        if subs.get("api_reboot_timeout") != "0s":
            failures.append(
                f'[BATTERY API] {bf.name} with capabilities.battery: true must set '
                f'substitutions.api_reboot_timeout: "0s" (got {subs.get("api_reboot_timeout")!r})'
            )


def _check_board_wifi_and_audio(
    bname: str, uncommented: str, sound_refs: list[str], failures: list[str]
) -> None:
    m_static_rx = re.search(r'CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM:\s*"(\d+)"', uncommented)
    if m_static_rx:
        static_rx = int(m_static_rx.group(1))
        m_ba = re.search(r'CONFIG_ESP_WIFI_RX_BA_WIN:\s*"(\d+)"', uncommented)
        ba_win = int(m_ba.group(1)) if m_ba else DEFAULT_WIFI_BA_WIN
        if ba_win > 2 * static_rx:
            failures.append(f"[WIFI RX BA WIN] {bname} WIFI_RX_BA_WIN ({ba_win}) > 2 * STATIC_RX ({static_rx})")
        m_dyn_rx = re.search(r'CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM:\s*"(\d+)"', uncommented)
        if m_dyn_rx and ba_win > int(m_dyn_rx.group(1)):
            failures.append(f"[WIFI RX BA WIN] {bname} WIFI_RX_BA_WIN ({ba_win}) > DYNAMIC_RX ({m_dyn_rx.group(1)})")
    failures.extend(
        f"[BOARD AUDIO TRAITS] {bname} missing substitution '{sub}'"
        for sub in ("device_model", "sendspin_buffer_size", "mww_internal_ram", "audio_out_rate", "audio_out_channels")
        if not re.search(rf"(?m)^\s+{sub}:\s*\S", uncommented)
    )
    if re.search(r"platform:\s*resampler[\s\S]{0,300}?output_speaker:", uncommented):
        failures.append(f"[NO RESAMPLING] {bname} declares a forbidden resampler speaker")
    if "full_duplex: true" not in uncommented:
        failures.append(f"[FULL DUPLEX] {bname} must configure full_duplex: true on its I2S bus")
    m_out = re.search(r'(?m)^\s+audio_out_rate:\s*"?(\d+)', uncommented)
    m_in = re.search(r'(?m)^\s+audio_in_rate:\s*"?(\d+)', uncommented)
    if (
        m_out
        and m_in
        and m_out.group(1) != m_in.group(1)
        and not re.search(r"platform:\s*resampler\s*\n\s*id:\s*latter_mic\b", uncommented)
    ):
        failures.append(f"[FULL DUPLEX] {bname} needs resampler microphone 'latter_mic'")
    if m_out:
        out_rate = m_out.group(1)
        failures.extend(
            f"[SOUND FILES] Missing sounds/{out_rate}/{snd} for {bname}"
            for snd in sound_refs
            if not (ROOT / "sounds" / out_rate / snd).is_file()
        )


def _check_board_light_sleep(bname: str, uncommented: str, beacon_init_py: str, failures: list[str]) -> None:
    if re.search(r"\bCONFIG_RTC_CLK_SRC_INT_8MD256\s*:|\bCONFIG_PM_SLP_SPIRAM_HALFSLEEP", uncommented):
        failures.append(f"[LIGHT SLEEP] {bname} enables forbidden RTC_CLK_SRC_INT_8MD256 or SPIRAM_HALFSLEEP")
    if not re.search(r"(?m)^\s*enable_light_sleep:\s*true\b", uncommented):
        return
    if 'CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"' not in uncommented:
        failures.append(f'[LIGHT SLEEP] {bname} missing CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"')
    if not re.search(r"(?m)^\s*min_frequency:\s*80MHz\b", uncommented):
        failures.append(f"[LIGHT SLEEP] {bname} with enable_light_sleep: true must set min_frequency: 80MHz")
    failures.extend(
        f"[LIGHT SLEEP] components/latter_beacon/__init__.py missing {bt_opt}"
        for bt_opt in (
            "CONFIG_BT_CTRL_MODEM_SLEEP",
            "CONFIG_BT_CTRL_MODEM_SLEEP_MODE_1",
            "CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL",
            "CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP",
        )
        if bt_opt not in beacon_init_py
    )


def _check_board_p4_and_dsi(
    bname: str, uncommented: str, flags: dict[str, str], failures: list[str]
) -> None:
    if re.search(r"\bCONFIG_CACHE_L2_CACHE_LINE_128B\s*:|\bCONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM\b", uncommented):
        failures.append(f"[P4 DMA] {bname} sets forbidden L2 128B cache line or nonexistent MEMPOOL_PREFER_SPIRAM")
    if flags.get("LATTER_CHIP_P4") == "1":
        if "esp32_hosted:" in uncommented and not re.search(
            r"esp32_hosted:\s*\n(?:[ \t]+.*\n)*?\s+use_psram:\s*true\b", uncommented
        ):
            failures.append(f"[P4 DMA] {bname} must set use_psram: true under esp32_hosted:")
        if re.search(r"(?m)^power_management\s*:|\besp32_power_management\b|\bmin_frequency:\s*40MHz\b", uncommented):
            failures.append(f"[P4 PM] {bname} must never enable esp32_power_management / 40MHz XTAL DFS")
    if "platform: mipi_dsi" in uncommented:
        if 'CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"' not in uncommented:
            failures.append(
                f'[DSI IRAM] {bname} missing required MIPI-DSI IRAM option: CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"'
            )
        if re.search(r"\bCONFIG_GDMA_ISR_IRAM_SAFE\b", uncommented):
            failures.append(
                f"[DSI IRAM] {bname} sets retired CONFIG_GDMA_ISR_IRAM_SAFE (removed in ESP-IDF 6.0)"
            )
        if flags.get("LATTER_DSI_IRAM_SAFE") != "1":
            failures.append(f"[DSI IRAM] {bname} missing display.dsi_iram_safe: true (LATTER_DSI_IRAM_SAFE=1)")
        if "esp_lcd_dpi_panel_register_event_callbacks" in uncommented:
            failures.append(f"[DSI IRAM] {bname} still wraps retired esp_lcd_dpi_panel_register_event_callbacks")
    if flags.get("LATTER_CHIP_P4") == "0" and not re.search(r"(?m)^\s*execute_from_psram:\s*true\b", uncommented):
        failures.append(f"[S3 PSRAM XIP] {bname} must set execute_from_psram: true under esp32.framework.advanced")
    m_touch = re.search(r"(?m)^touchscreen:\s*\n((?:[ \t]+.*\n?)*)", uncommented)
    if m_touch and "interrupt_pin:" in m_touch.group(1) and not re.search(r"(?m)^\s*update_interval:\s*never\b", m_touch.group(1)):
        failures.append(f"[TOUCH POLLING] {bname} interrupt-driven touchscreen must set update_interval: never")


def _verify_ota_and_api_security(failures: list[str]) -> None:
    retired_ota_pwd = "ota_" + "password"
    retired_ota_pwd_re = re.compile(r"\b" + retired_ota_pwd + r"\b")
    for ypath in iter_repo_files(ROOT):
        if ypath.suffix.lower() not in {".yaml", ".yml"}:
            continue
        yrel = ypath.relative_to(ROOT).as_posix()
        ytxt = ypath.read_text(encoding="utf-8")
        if retired_ota_pwd_re.search(ytxt):
            failures.append(f"[OTA SECURITY] {yrel} references retired {retired_ota_pwd}")
        _check_ota_block_no_password(yrel, ytxt, failures)

    sys_yamls = sorted((ROOT / "modules").glob("system_*.yaml"))
    sys_uncommented = "\n".join(strip_yaml_comments(p.read_text(encoding="utf-8")) for p in sys_yamls)
    if not re.search(r"(?m)^\s*-\s*platform:\s*http_request\b", sys_uncommented) or not re.search(
        r"(?m)^\s*-\s*platform:\s*esphome\s*\n\s*id:\s*ota_esphome\b", sys_uncommented
    ):
        failures.append(
            "[OTA SECURITY] modules/system_*.yaml must define both ota http_request and esphome (id: ota_esphome)"
        )
    rt_h = read_text_cached(ROOT / "components" / "latter_core" / "latter_runtime.h")
    rt_cpp = read_text_cached(ROOT / "components" / "latter_core" / "latter_runtime.cpp")
    if (
        len(re.findall(r"\bon_ota_begin\s*\(\s*\)", sys_uncommented)) != EXPECTED_OTA_HOOK_CALLS
        or len(re.findall(r"\bon_ota_progress\s*\(\s*x\s*\)", sys_uncommented)) != EXPECTED_OTA_HOOK_CALLS
        or "handle_ota_begin" not in rt_h
        or "handle_ota_progress" not in rt_h
        or "ota_begin_fn" not in rt_cpp
        or "ota_progress_fn" not in rt_cpp
    ):
        failures.append(
            "[OTA SECURITY] modules/system_*.yaml must wire on_ota_begin()/on_ota_progress(x) "
            "on both OTA platforms and LatterRuntime must delegate to handle_ota_begin/handle_ota_progress"
        )
    val_txt = (ROOT / ".github" / "workflows" / "validate.yml").read_text(encoding="utf-8")
    if not re.search(r"(?m)^\s*ota:\s*\n\s*-\s*id:\s*!extend\s+ota_esphome\s*\n\s*encryption:\s*$", val_txt):
        failures.append(
            "[OTA SECURITY] .github/workflows/validate.yml wrapper must extend ota_esphome with Noise encryption:"
        )
    sys_core_uncommented = strip_yaml_comments((ROOT / "modules" / "system_core.yaml").read_text(encoding="utf-8"))
    if not re.search(r"(?m)^\s*batch_delay:\s*0ms\b", sys_core_uncommented):
        failures.append("[API STANDARDS] modules/system_core.yaml must set batch_delay: 0ms under api:")
    if not re.search(r"(?m)^\s*encryption:\s*$", sys_core_uncommented):
        failures.append("[API STANDARDS] modules/system_core.yaml must declare encryption: under api:")
    if not re.search(r"(?m)^\s*outgoing_connection:\s*\n\s*delay:\s*\$\{api_outgoing_delay\}", sys_core_uncommented):
        failures.append(
            "[API STANDARDS] modules/system_core.yaml must declare outgoing_connection: delay: ${api_outgoing_delay}"
        )
    if "id: latter_ping_action" not in sys_core_uncommented:
        failures.append("[API STANDARDS] modules/system_core.yaml must set id: latter_ping_action on latter_ping")


def _check_ota_block_no_password(yrel: str, ytxt: str, failures: list[str]) -> None:
    in_ota = False
    ota_indent = -1
    for line_no, raw_line in enumerate(ytxt.splitlines(), 1):
        stripped = raw_line.split("#", 1)[0].rstrip()
        if not stripped.strip():
            continue
        indent = len(stripped) - len(stripped.lstrip(" "))
        m_ota = re.match(r"^(\s*)ota\s*:\s*$", stripped)
        if m_ota:
            in_ota = True
            ota_indent = len(m_ota.group(1))
            continue
        if in_ota:
            if indent <= ota_indent:
                in_ota = False
            elif re.match(r"^\s*(?:-\s*)?password\s*:", stripped):
                failures.append(f"[OTA SECURITY] {yrel}:{line_no} sets legacy password: under ota:")


def _verify_core_cpp_and_prof_gates(failures: list[str]) -> None:
    panel_hdr_path = ROOT / "include" / "hal_panel_power.h"
    panel_combined = panel_hdr_path.read_text(encoding="utf-8") if panel_hdr_path.is_file() else ""
    if "ledc_channel_inited" not in panel_combined:
        failures.append("[OTA SAFETY] hal_panel_power.h must provide ledc_channel_inited guard")
    if "esp_lcd_dpi_panel_register_event_callbacks" in panel_combined:
        failures.append("[DSI IRAM] hal_panel_power.h contains retired esp_lcd_dpi_panel_register_event_callbacks")
    legacy_checks = (
        (
            re.compile(r"\bLATTER_DRV_TOUCH_FT5X06\b|\btouch_ft5x06\b"),
            "retired touch_ft5x06 / LATTER_DRV_TOUCH_FT5X06",
        ),
        (
            re.compile(
                r"\bhal_set_touch_sleep_mode(?:_bus)?\b|\bhal_recover_touchscreen_if_failed\b|\bhal_pulse_touch_reset_pin\b"
            ),
            "retired external touch sleep/reset helper",
        ),
    )
    for scan_root in (ROOT / "boards", ROOT / "modules", ROOT / "include", ROOT / "components"):
        for p in iter_repo_files(scan_root):
            sfx = p.suffix.lower()
            if sfx not in {".h", ".hpp", ".cpp", ".yaml", ".yml", ".py"} or p.name in _GENERATED_HEADER_ORDER_SKIP:
                continue
            raw_txt = read_text_cached(p)
            if "touch_ft5x06" not in raw_txt and "TOUCH_FT5X06" not in raw_txt and "hal_" not in raw_txt:
                continue
            txt = strip_cpp_comments_cached(p) if sfx in {".h", ".hpp", ".cpp"} else strip_yaml_comments_cached(p)
            for rx, label in legacy_checks:
                if rx.search(txt):
                    failures.append(f"[TOUCH LEGACY] {p.relative_to(ROOT).as_posix()} still references {label}")

    bridge_cpp = read_text_cached(ROOT / "components" / "latter_core" / "esphome_bridge.cpp")
    bridge_hdr = read_text_cached(ROOT / "include" / "esphome_bridge.h")
    bridge_combined = bridge_hdr + "\n" + bridge_cpp
    if (
        "stop_poller()" not in bridge_combined
        or "ota_progress_min_step_ms()" not in bridge_combined
        or "500U" not in bridge_combined
        or "250U" not in bridge_combined
    ):
        failures.append("[OTA SAFETY] esphome_bridge must call stop_poller() and throttle OTA redraws (250U/500U)")
    if "continue_conversation_" in strip_cpp_comments(bridge_combined):
        failures.append("[VOICE LIFECYCLE] esphome_bridge must never mutate continue_conversation_")

    yaml_pm_callers = [
        yp.relative_to(ROOT).as_posix()
        for yp in iter_repo_files(ROOT / "modules") + iter_repo_files(ROOT / "boards")
        if yp.suffix.lower() == ".yaml"
        and "pm_apply" in read_text_cached(yp)
        and re.search(r"\bpm_apply\s*\(", strip_cpp_comments(strip_yaml_comments_cached(yp)))
    ]
    if yaml_pm_callers:
        failures.append(
            f"[AWAKE LOCK OWNER] YAML modules must never call pm_apply() directly (found: {yaml_pm_callers})"
        )
    cpp_pm_callers = [
        cp.relative_to(ROOT).as_posix()
        for cp in iter_repo_files(ROOT / "components")
        if cp.suffix.lower() == ".cpp"
        and "pm_apply" in read_text_cached(cp)
        and re.search(r"(?<![A-Za-z0-9_])pm_apply\s*\(", strip_cpp_comments_cached(cp))
    ]
    if set(cpp_pm_callers) != ALLOWED_PM_APPLY_CPP_OWNERS:
        failures.append(
            f"[AWAKE LOCK OWNER] pm_apply() must live strictly in {sorted(ALLOWED_PM_APPLY_CPP_OWNERS)} "
            f"(found: {cpp_pm_callers})"
        )
    hal_apply_callers = [
        cp.relative_to(ROOT).as_posix()
        for cp in iter_repo_files(ROOT / "components")
        if cp.suffix.lower() == ".cpp"
        and "hal_power_sleep" in read_text_cached(cp)
        and re.search(r"\bhal_power_sleep\s*\(\s*\)\s*\.\s*apply\s*\(", strip_cpp_comments_cached(cp))
    ]
    if set(hal_apply_callers) != ALLOWED_HAL_POWER_APPLY_OWNERS:
        failures.append(
            f"[AWAKE LOCK OWNER] hal_power_sleep().apply() must have one owner {sorted(ALLOWED_HAL_POWER_APPLY_OWNERS)} "
            f"(found: {hal_apply_callers})"
        )

    for path in iter_repo_files(ROOT / "include") + iter_repo_files(ROOT / "components"):
        if path.suffix.lower() not in {".h", ".hpp", ".cpp"} or path.name in _GENERATED_HEADER_ORDER_SKIP:
            continue
        if "[PROF:" not in read_text_cached(path):
            continue
        rel = path.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments_cached(path)
        for m_prof in re.finditer(r'ESP_LOGI\s*\([^;]*?"\[PROF:([A-Z0-9_]+)\]', clean):
            tag = m_prof.group(1)
            window = clean[max(0, m_prof.start() - PROF_WINDOW_CHARS) : m_prof.start()]
            if "prof_enabled" not in window and "profiler" not in window and "profile_logging_" not in window:
                failures.append(f"[PROF GATE] {rel} logs [PROF:{tag}] at INFO without profiler_enabled() gate")


def verify_board_hal_and_security(failures: list[str]) -> None:
    """Run strapping, component, header-order, board/audio/sleep HAL, RPC, and OTA security checks."""
    audio_yamls = [
        p
        for p in sorted((ROOT / "modules").glob("*.yaml"))
        if p.name.startswith(("audio_", "voice_assistant"))
    ]
    audio_combined = "\n".join(p.read_text(encoding="utf-8") for p in audio_yamls)
    sound_refs = sorted(set(re.findall(r"sounds/\$\{audio_out_rate\}/([a-z0-9_]+\.flac)", audio_combined)))
    if not sound_refs or re.search(r"sounds/\$\{audio_out_rate\}/[a-z0-9_]+\.wav", audio_combined):
        failures.append("[SOUND FILES] modules/audio_*.yaml must reference sounds/${audio_out_rate}/*.flac (no .wav)")
    if "rtttl:" in audio_combined:
        failures.append("[NO RTTTL] modules/audio_*.yaml + voice_assistant.yaml must not declare rtttl")
    rt_cpp_txt = "\n".join(
        read_text_cached(p)
        for p in sorted((ROOT / "components" / "latter_core").glob("latter_runtime*.cpp"))
    )
    if "play_alarm_sound" not in rt_cpp_txt or "resume_music_after_va" not in rt_cpp_txt:
        failures.append(
            "[VOICE LIFECYCLE] components/latter_core/latter_runtime*.cpp missing play_alarm_sound or resume_music_after_va"
        )

    board_files = sorted((ROOT / "boards").glob("*.yaml"))
    for bf in board_files:
        bf_uncommented = strip_yaml_comments(bf.read_text(encoding="utf-8"))
        bf_flags = parse_latter_core_flags(bf_uncommented)
        if "LATTER_HAS_RTC" not in bf_flags:
            failures.append(f"[BOARD TRAITS] {bf.name} missing capabilities.rtc in latter_core:")
        if re.search(r"-DLATTER_", bf_uncommented):
            failures.append(f"[BOARD TRAITS] {bf.name} must use typed latter_core: YAML instead of raw -DLATTER_* build_flags")
        m_holds = re.search(
            r"(?m)^\s*-\s*id:\s*hal_release_deep_sleep_holds\b([\s\S]*?)(?=^\s*-\s*id:|\Z)", bf_uncommented
        )
        if m_holds and ("es8311_dac" in m_holds.group(1) or "hal_set_display_brightness" in m_holds.group(1)):
            failures.append(f"[BOOT SAFETY] {bf.name} hal_release_deep_sleep_holds touches codec/backlight before setup()")

    beacon_init_py = (ROOT / "components" / "latter_beacon" / "__init__.py").read_text(encoding="utf-8")
    for bf in board_files:
        _check_single_board_target(bf, sound_refs, beacon_init_py, failures)

    _verify_core_cpp_and_prof_gates(failures)
    _verify_latter_core_to_code(board_files, failures)
    _verify_hal_module_isolation(failures)
    verify_strapping_pins(failures)
    verify_component_deps(failures)
    verify_header_order(failures)
    _verify_duplex_rpc_and_lossy_ui(failures)
    _verify_ota_and_api_security(failures)


_HAL_FORBIDDEN_RE: Final[re.Pattern[str]] = re.compile(
    r"\blatter_ui::|\bgui_page\b|\bcoin_state\b|\bdice_state\b|"
    r"\bid\(\s*(?:disp1|speaker_enable|latter_media_player|va|mww)\s*\)"
)


def _verify_hal_module_isolation(failures: list[str]) -> None:
    """Enforce zero GUI/audio coupling in modules/hal/*.yaml."""
    for hal_yaml in sorted((ROOT / "modules" / "hal").glob("*.yaml")):
        rel = hal_yaml.relative_to(ROOT).as_posix()
        clean = strip_cpp_comments(strip_yaml_comments(hal_yaml.read_text(encoding="utf-8")))
        m_bad = _HAL_FORBIDDEN_RE.search(clean)
        if m_bad:
            failures.append(
                f"[HAL ISOLATION] {rel} must not reference GUI/audio symbol '{m_bad.group(0)}'"
            )


def _verify_duplex_rpc_and_lossy_ui(failures: list[str]) -> None:
    for folder in ("include", "components", "modules", "boards", "devices", "examples"):
        for path in iter_repo_files(ROOT / folder):
            suffix = path.suffix.lower()
            if suffix not in {".h", ".hpp", ".cpp", ".yaml"} or path.name in _GENERATED_HEADER_ORDER_SKIP:
                continue
            txt = read_text_cached(path)
            rel = path.relative_to(ROOT).as_posix()
            if "FullDuplex" in txt or "FULL_DUPLEX" in txt or "route_i2s_" in txt:
                m_hd = RETIRED_HALF_DUPLEX_RE.search(txt)
                if m_hd:
                    failures.append(f"[FULL DUPLEX] {rel} references retired symbol {m_hd.group(0)}")
            if suffix == ".yaml" and ("homeassistant.action" in txt or "device_slug" in txt):
                uncommented_y = strip_yaml_comments_cached(path)
                if re.search(r"(?m)^\s*-?\s*homeassistant\.action\s*:", uncommented_y):
                    failures.append(f"[ZERO PRIVILEGE RPC] {rel} uses forbidden homeassistant.action")
                if re.search(r"\bdevice_slug\b", uncommented_y):
                    failures.append(f"[DIRECT PUSH] {rel} references retired device_slug substitution")
            if (folder in ("include", "components") or rel == "modules/gui.yaml") and LOSSY_UI_RE.search(txt):
                uncommented = strip_cpp_comments_cached(path) if suffix != ".yaml" else strip_yaml_comments_cached(path)
                if LOSSY_UI_RE.search(uncommented):
                    failures.append(f"[UI INVARIANT] {rel} uses forbidden it.image/draw_pixels_at or lossy mask")


_UNSET = object()


def _parse_yaml_scalar(raw: str) -> Any:
    val = raw.strip()
    if (val.startswith('"') and val.endswith('"')) or (val.startswith("'") and val.endswith("'")):
        return val[1:-1]
    low = val.lower()
    if low == "true":
        return True
    if low == "false":
        return False
    if re.fullmatch(r"0[xX][0-9a-fA-F]+", val):
        return int(val, 16)
    if re.fullmatch(r"-?\d+", val):
        return int(val, 10)
    if re.fullmatch(r"-?\d+\.\d+", val):
        return float(val)
    return val


def _parse_latter_core_dict(yaml_text: str) -> dict[str, Any]:
    """Parse the typed `latter_core:` block (including `power.hibernate_holds` lists) from a board YAML."""
    cfg: dict[str, Any] = {}
    in_core = False
    section: str | None = None
    in_list_key: str | None = None
    for raw_line in strip_yaml_comments(yaml_text).splitlines():
        if not raw_line.strip():
            continue
        indent = len(raw_line) - len(raw_line.lstrip(" "))
        stripped = raw_line.strip()
        if indent == 0:
            in_core = stripped == "latter_core:"
            section = None
            in_list_key = None
            continue
        if not in_core:
            continue
        if indent == 2:
            in_list_key = None
            if stripped.endswith(":") and ":" not in stripped[:-1]:
                section = stripped[:-1].strip()
                cfg.setdefault(section, {})
            elif ":" in stripped:
                section = None
                k, v = stripped.split(":", 1)
                cfg[k.strip()] = _parse_yaml_scalar(v)
        elif indent == 4 and section is not None:
            in_list_key = None
            if stripped.endswith(":") and ":" not in stripped[:-1]:
                in_list_key = stripped[:-1].strip()
                cfg[section][in_list_key] = []
            elif ":" in stripped:
                k, v = stripped.split(":", 1)
                val_s = v.strip()
                cfg[section][k.strip()] = [] if val_s == "[]" else _parse_yaml_scalar(val_s)
        elif indent >= 6 and section is not None and in_list_key is not None:
            items = cfg[section][in_list_key]
            m_inline = re.match(r"^-\s*\{([^}]+)\}\s*$", stripped)
            if m_inline:
                entry: dict[str, Any] = {}
                for part in m_inline.group(1).split(","):
                    if ":" in part:
                        ek, ev = part.split(":", 1)
                        entry[ek.strip()] = _parse_yaml_scalar(ev)
                items.append(entry)
            elif stripped.startswith("- "):
                rest = stripped[2:].strip()
                entry = {}
                if ":" in rest:
                    ek, ev = rest.split(":", 1)
                    entry[ek.strip()] = _parse_yaml_scalar(ev)
                items.append(entry)
            elif ":" in stripped and items and isinstance(items[-1], dict):
                ek, ev = stripped.split(":", 1)
                items[-1][ek.strip()] = _parse_yaml_scalar(ev)
    return cfg


def _build_mock_esphome_modules(src_root: Path) -> tuple[dict[str, types.ModuleType], dict[str, Any]]:
    """Build lightweight in-process mock `esphome.*` modules for `latter_core` schema + `to_code`."""
    state: dict[str, Any] = {
        "defines": {},
        "http_client_calls": 0,
        "socket_calls": [],
        "ledc_calls": 0,
        "included_idf": set(),
        "excluded_idf": set(),
        "idf_components": [],
    }

    class _Invalid(Exception):
        def __init__(self, message: str, path: Any = None) -> None:
            super().__init__(message)
            self.path = path

    class _Key:
        def __init__(self, key: str, default: Any = _UNSET, required: bool = False) -> None:
            self.key = key
            self.default = default
            self.required = required

    class _Schema:
        def __init__(self, schema: dict[Any, Any]) -> None:
            self._schema = dict(schema)

        def extend(self, other: Any) -> _Schema:
            merged = dict(self._schema)
            merged.update(other._schema if isinstance(other, _Schema) else dict(other))
            return _Schema(merged)

        def __call__(self, value: Any) -> dict[str, Any]:
            if not isinstance(value, dict):
                raise _Invalid(f"expected dict, got {type(value).__name__}")
            out: dict[str, Any] = {}
            by_name = {k.key if isinstance(k, _Key) else str(k): (k, v) for k, v in self._schema.items()}
            for raw_k in value:
                if raw_k not in by_name:
                    raise _Invalid(f"unknown key: {raw_k}")
            for name, (k_spec, validator) in by_name.items():
                if name in value:
                    out[name] = validator(value[name])
                elif isinstance(k_spec, _Key) and k_spec.required:
                    raise _Invalid(f"missing required key: {name}")
                elif isinstance(k_spec, _Key) and k_spec.default is not _UNSET:
                    default_val = k_spec.default() if callable(k_spec.default) else (
                        dict(k_spec.default) if isinstance(k_spec.default, dict) else k_spec.default
                    )
                    out[name] = validator(default_val)
            return out

    def _boolean(v: Any) -> bool:
        if isinstance(v, bool):
            return v
        raise _Invalid(f"expected bool, got {v!r}")

    def _int_range(min: int | None = None, max: int | None = None) -> Any:
        def _v(val: Any) -> int:
            if isinstance(val, bool) or not isinstance(val, int):
                raise _Invalid(f"expected int, got {val!r}")
            if (min is not None and val < min) or (max is not None and val > max):
                raise _Invalid(f"int {val} out of range [{min}, {max}]")
            return val

        return _v

    def _float_range(min: float | None = None, max: float | None = None) -> Any:
        def _v(val: Any) -> float:
            if isinstance(val, bool) or not isinstance(val, (int, float)):
                raise _Invalid(f"expected float, got {val!r}")
            fval = float(val)
            if (min is not None and fval < min) or (max is not None and fval > max):
                raise _Invalid(f"float {fval} out of range [{min}, {max}]")
            return fval

        return _v

    def _one_of(*choices: Any, lower: bool = False, int: bool = False) -> Any:
        def _v(val: Any) -> Any:
            if int:
                val = int_type(val)
            elif lower and isinstance(val, str):
                val = val.lower()
            if val not in choices:
                raise _Invalid(f"expected one of {choices}, got {val!r}")
            return val

        int_type = builtins_int = __builtins__["int"] if isinstance(__builtins__, dict) else __builtins__.int
        _ = builtins_int
        return _v

    def _all(*validators: Any) -> Any:
        def _v(val: Any) -> Any:
            cur = val
            for fn in validators:
                cur = fn(cur)
            return cur

        return _v

    def _ensure_list(*validators: Any) -> Any:
        def _v(val: Any) -> list[Any]:
            if val is None:
                return []
            seq = val if isinstance(val, list) else [val]
            out: list[Any] = []
            for item in seq:
                cur = item
                for fn in validators:
                    cur = fn(cur)
                out.append(cur)
            return out

        return _v

    def _length(min: int | None = None, max: int | None = None) -> Any:
        def _v(val: Any) -> Any:
            n = len(val)
            if (min is not None and n < min) or (max is not None and n > max):
                raise _Invalid(f"length {n} out of range [{min}, {max}]")
            return val

        return _v

    cv_mod = types.ModuleType("esphome.config_validation")
    cv_mod.Invalid = _Invalid  # type: ignore[attr-defined]
    cv_mod.Schema = _Schema  # type: ignore[attr-defined]
    cv_mod.Required = lambda k: _Key(k, required=True)  # type: ignore[attr-defined]
    cv_mod.Optional = lambda k, default=_UNSET: _Key(k, default=default)  # type: ignore[attr-defined]
    cv_mod.GenerateID = lambda: _Key("id", default="latter_core_runtime")  # type: ignore[attr-defined]
    cv_mod.declare_id = lambda _cls: lambda v: str(v)  # type: ignore[attr-defined]
    cv_mod.string_strict = lambda v: v if isinstance(v, str) else (_ for _ in ()).throw(_Invalid("expected str"))  # type: ignore[attr-defined]
    cv_mod.boolean = _boolean  # type: ignore[attr-defined]
    cv_mod.int_range = _int_range  # type: ignore[attr-defined]
    cv_mod.float_range = _float_range  # type: ignore[attr-defined]
    cv_mod.one_of = _one_of  # type: ignore[attr-defined]
    cv_mod.All = _all  # type: ignore[attr-defined]
    cv_mod.ensure_list = _ensure_list  # type: ignore[attr-defined]
    cv_mod.Length = _length  # type: ignore[attr-defined]
    cv_mod.COMPONENT_SCHEMA = _Schema({})  # type: ignore[attr-defined]
    cv_mod.only_on_esp32 = lambda v: v  # type: ignore[attr-defined]
    cv_mod.only_with_framework = lambda _fw: lambda v: v  # type: ignore[attr-defined]

    class _MockVar:
        def __init__(self, name: str) -> None:
            self._name = name

        def __getattr__(self, _attr: str) -> Any:
            return lambda *_a, **_kw: None

    class _Ns:
        def namespace(self, _name: str) -> _Ns:
            return self

        def class_(self, name: str, *_bases: Any) -> str:
            return name

    async def _register_component(_var: Any, _cfg: Any) -> None:
        return None

    async def _get_variable(cid: Any) -> _MockVar:
        return _MockVar(str(cid))

    cg_mod = types.ModuleType("esphome.codegen")
    cg_mod.global_ns = _Ns()  # type: ignore[attr-defined]
    cg_mod.Component = object  # type: ignore[attr-defined]
    cg_mod.RawStatement = lambda s: s  # type: ignore[attr-defined]
    cg_mod.RawExpression = lambda s: s  # type: ignore[attr-defined]
    cg_mod.add = lambda _stmt: None  # type: ignore[attr-defined]
    cg_mod.add_define = lambda name, value=True: state["defines"].__setitem__(name, value)  # type: ignore[attr-defined]
    cg_mod.add_global = lambda _stmt: None  # type: ignore[attr-defined]
    cg_mod.add_build_flag = lambda _flag: None  # type: ignore[attr-defined]
    cg_mod.new_Pvariable = lambda id_: _MockVar(str(id_))  # type: ignore[attr-defined]
    cg_mod.register_component = _register_component  # type: ignore[attr-defined]
    cg_mod.get_variable = _get_variable  # type: ignore[attr-defined]

    const_mod = types.ModuleType("esphome.const")
    const_mod.CONF_HEIGHT = "height"  # type: ignore[attr-defined]
    const_mod.CONF_ID = "id"  # type: ignore[attr-defined]
    const_mod.CONF_PIN = "pin"  # type: ignore[attr-defined]
    const_mod.CONF_WIDTH = "width"  # type: ignore[attr-defined]
    const_mod.Framework = types.SimpleNamespace(ESP_IDF="esp-idf")  # type: ignore[attr-defined]

    core_obj = types.SimpleNamespace(
        is_esp32=True,
        config={"wifi": {}, "sendspin": {}, "logger": {"level": "INFO"}},
        relative_src_path=lambda rel: str(src_root / rel) if rel else str(src_root),
        add_job=lambda *_a, **_kw: None,
    )
    core_mod = types.ModuleType("esphome.core")
    core_mod.CORE = core_obj  # type: ignore[attr-defined]
    core_mod.CoroPriority = types.SimpleNamespace(WORKAROUNDS=-999, LATE=-100.0)  # type: ignore[attr-defined]
    core_mod.coroutine_with_priority = lambda _prio: lambda fn: fn  # type: ignore[attr-defined]

    fv_mod = types.ModuleType("esphome.final_validate")
    fv_mod.full_config = types.SimpleNamespace(get=lambda default=None: core_obj.config)  # type: ignore[attr-defined]

    esp32_mod = types.ModuleType("esphome.components.esp32")
    esp32_mod.add_idf_sdkconfig_option = lambda _k, _v: None  # type: ignore[attr-defined]
    esp32_mod.RawSdkconfigValue = lambda s: s  # type: ignore[attr-defined]
    esp32_mod.include_builtin_idf_component = lambda name: (  # type: ignore[attr-defined]
        state["included_idf"].add(name),
        state.__setitem__("ledc_calls", state["ledc_calls"] + (1 if name == "esp_driver_ledc" else 0)),
    )
    esp32_mod.exclude_builtin_idf_component = lambda name: state["excluded_idf"].add(name)  # type: ignore[attr-defined]
    esp32_mod.request_http_client = lambda: state.__setitem__("http_client_calls", state["http_client_calls"] + 1)  # type: ignore[attr-defined]
    esp32_mod.request_tls = lambda: state["included_idf"].add("esp-tls")  # type: ignore[attr-defined]
    esp32_mod.require_certificate_bundle = lambda: state["included_idf"].add("crt_bundle")  # type: ignore[attr-defined]
    esp32_mod.add_idf_component = lambda *, name="", ref="", **_kw: state["idf_components"].append((name, ref))  # type: ignore[attr-defined]
    esp32_mod.add_src_cmake = lambda _s: None  # type: ignore[attr-defined]

    socket_mod = types.ModuleType("esphome.components.socket")
    socket_mod.consume_sockets = lambda n, name: lambda cfg: (state["socket_calls"].append((n, name)), cfg)[1]  # type: ignore[attr-defined]

    wifi_mod = types.ModuleType("esphome.components.wifi")
    wifi_mod.enable_runtime_power_save_control = lambda: None  # type: ignore[attr-defined]
    wifi_mod.request_wifi_power_save_listener = lambda: None  # type: ignore[attr-defined]
    wifi_mod.enable_runtime_roaming_suppression = lambda: None  # type: ignore[attr-defined]

    comps_pkg = types.ModuleType("esphome.components")
    comps_pkg.esp32 = esp32_mod  # type: ignore[attr-defined]
    comps_pkg.socket = socket_mod  # type: ignore[attr-defined]
    comps_pkg.wifi = wifi_mod  # type: ignore[attr-defined]

    root_pkg = types.ModuleType("esphome")
    root_pkg.codegen = cg_mod  # type: ignore[attr-defined]
    root_pkg.config_validation = cv_mod  # type: ignore[attr-defined]
    root_pkg.const = const_mod  # type: ignore[attr-defined]
    root_pkg.core = core_mod  # type: ignore[attr-defined]
    root_pkg.final_validate = fv_mod  # type: ignore[attr-defined]
    root_pkg.components = comps_pkg  # type: ignore[attr-defined]

    mods = {
        "esphome": root_pkg,
        "esphome.codegen": cg_mod,
        "esphome.config_validation": cv_mod,
        "esphome.const": const_mod,
        "esphome.core": core_mod,
        "esphome.final_validate": fv_mod,
        "esphome.components": comps_pkg,
        "esphome.components.esp32": esp32_mod,
        "esphome.components.socket": socket_mod,
        "esphome.components.wifi": wifi_mod,
    }
    return mods, state


def _run_to_code_edge_cases(
    mod: types.ModuleType,
    state: dict[str, Any],
    invalid_exc: type[Exception],
    base_cfg: dict[str, Any],
    failures: list[str],
) -> None:
    def _reset() -> None:
        state["defines"].clear()
        state["http_client_calls"] = 0
        state["socket_calls"].clear()
        state["included_idf"].clear()
        state["excluded_idf"].clear()
        state["idf_components"].clear()

    # 1. video_stream: False (+ audio.aec: False) skips request_http_client, video socket, and esp_driver_jpeg
    cfg_no_vid = {
        **base_cfg,
        "chip": "esp32p4",
        "audio": {**base_cfg.get("audio", {}), "aec": False},
        "capabilities": {**base_cfg.get("capabilities", {}), "video_stream": False},
    }
    _reset()
    validated = mod.CONFIG_SCHEMA(cfg_no_vid)
    asyncio.run(mod.to_code(validated))
    if (
        state["http_client_calls"] != 0
        or state["socket_calls"] != [(1, "latter_intercom")]
        or state["defines"].get("LATTER_HAS_VIDEO_STREAM") != 0
        or state["defines"].get("LATTER_HAS_AEC") != 0
        or "esp_driver_jpeg" in state["included_idf"]
        or "esp_driver_ppa" not in state["included_idf"]
        or "tcp_transport" not in state["included_idf"]
        or "esp-tls" not in state["included_idf"]
        or "crt_bundle" not in state["included_idf"]
    ):
        failures.append(
            "[CODEGEN] video_stream: False (aec: False) must skip request_http_client/video-socket/esp_driver_jpeg "
            "while pinning esp_driver_ppa, tcp_transport, esp-tls, and 1 intercom socket on P4"
        )

    # 1a. P4 defaults audio.aec=True (espressif/esp-sr ^3.0.0 + spiffs), S3 defaults audio.aec=False
    cfg_p4_aec = {**base_cfg, "chip": "esp32p4", "audio": {k: v for k, v in base_cfg.get("audio", {}).items() if k != "aec"}}
    _reset()
    asyncio.run(mod.to_code(mod.CONFIG_SCHEMA(cfg_p4_aec)))
    if (
        state["defines"].get("LATTER_HAS_AEC") != 1
        or ("espressif/esp-sr", "^3.0.0") not in state["idf_components"]
        or "spiffs" not in state["included_idf"]
    ):
        failures.append("[CODEGEN] esp32p4 must default audio.aec=True with espressif/esp-sr ^3.0.0 + spiffs")

    cfg_s3_no_aec = {**base_cfg, "chip": "esp32s3", "audio": {k: v for k, v in base_cfg.get("audio", {}).items() if k != "aec"}}
    _reset()
    asyncio.run(mod.to_code(mod.CONFIG_SCHEMA(cfg_s3_no_aec)))
    if state["defines"].get("LATTER_HAS_AEC") != 0 or state["idf_components"]:
        failures.append("[CODEGEN] esp32s3 must default audio.aec=False without espressif/esp-sr")

    # 1a-ii. M-4: esp32s3 opting into audio.aec=True must NOT pull P4-only esp_driver_jpeg/esp_driver_ppa
    cfg_s3_aec = {**base_cfg, "chip": "esp32s3", "audio": {**base_cfg.get("audio", {}), "aec": True}}
    _reset()
    asyncio.run(mod.to_code(mod.CONFIG_SCHEMA(cfg_s3_aec)))
    if (
        state["defines"].get("LATTER_HAS_AEC") != 1
        or state["included_idf"] & {"esp_driver_jpeg", "esp_driver_ppa"}
    ):
        failures.append(
            "[CODEGEN] esp32s3 with audio.aec=True must set LATTER_HAS_AEC=1 without P4-only esp_driver_jpeg/ppa"
        )

    # 1b. internal_temperature sensor keeps esp_driver_tsens unexcluded
    core_cfg = mod.CORE.config
    orig_sensors = core_cfg.get("sensor")
    try:
        core_cfg["sensor"] = [{"platform": "internal_temperature"}]
        _reset()
        asyncio.run(mod.to_code(mod.CONFIG_SCHEMA(base_cfg)))
        if "esp_driver_tsens" in state["excluded_idf"]:
            failures.append("[CODEGEN] internal_temperature sensor must prevent esp_driver_tsens exclusion")
    finally:
        if orig_sensors is None:
            core_cfg.pop("sensor", None)
        else:
            core_cfg["sensor"] = orig_sensors

    # 2. video_max_dim: 1280 emits LATTER_VIDEO_MAX_VIEWPORT_DIM=1280
    cfg_1280 = {**base_cfg, "capabilities": {**base_cfg.get("capabilities", {}), "video_max_dim": 1280}}
    _reset()
    validated = mod.CONFIG_SCHEMA(cfg_1280)
    asyncio.run(mod.to_code(validated))
    if state["defines"].get("LATTER_VIDEO_MAX_VIEWPORT_DIM") != 1280:
        failures.append("[CODEGEN] capabilities.video_max_dim: 1280 failed to emit LATTER_VIDEO_MAX_VIEWPORT_DIM=1280")

    # 3. Invalid schema cases must raise cv.Invalid
    bad_cases = (
        ("non-multiple-of-16 video_max_dim", {**base_cfg, "capabilities": {**base_cfg.get("capabilities", {}), "video_max_dim": 770}}),
        ("P4 non-LP pwr_key_deep_sleep_wake", {**base_cfg, "chip": "esp32p4", "power": {"pwr_key_pin": 49, "pwr_key_deep_sleep_wake": True}}),
        ("S3 non-RTC pwr_key_deep_sleep_wake", {**base_cfg, "chip": "esp32s3", "power": {"pwr_key_pin": 22, "pwr_key_deep_sleep_wake": True}}),
        ("missing pwr_key_pin with deep_sleep_wake", {**base_cfg, "chip": "esp32s3", "power": {"pwr_key_deep_sleep_wake": True}}),
    )
    for label, bad_cfg in bad_cases:
        try:
            mod.CONFIG_SCHEMA(bad_cfg)
        except invalid_exc:
            continue
        failures.append(f"[CODEGEN] CONFIG_SCHEMA failed to reject invalid case: {label}")


def _verify_latter_core_to_code(board_files: list[Path], failures: list[str]) -> None:
    """Execute components/latter_core/__init__.py CONFIG_SCHEMA + to_code() against every board YAML."""
    init_path = ROOT / "components" / "latter_core" / "__init__.py"
    with tempfile.TemporaryDirectory(prefix="latter_codegen_") as tmpdir:
        mock_mods, state = _build_mock_esphome_modules(Path(tmpdir))
        saved_mods = {name: sys.modules.get(name) for name in mock_mods}
        try:
            sys.modules.update(mock_mods)
            spec = importlib.util.spec_from_file_location("_latter_core_codegen_check", init_path)
            if spec is None or spec.loader is None:
                failures.append("[CODEGEN] Failed to load components/latter_core/__init__.py")
                return
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            invalid_exc = mock_mods["esphome.config_validation"].Invalid

            sample_cfg: dict[str, Any] | None = None
            for bf in board_files:
                raw_cfg = _parse_latter_core_dict(bf.read_text(encoding="utf-8"))
                if sample_cfg is None:
                    sample_cfg = raw_cfg
                state["defines"].clear()
                state["http_client_calls"] = 0
                state["socket_calls"].clear()
                state["included_idf"].clear()
                state["excluded_idf"].clear()
                try:
                    validated = mod.CONFIG_SCHEMA(raw_cfg)
                    asyncio.run(mod.to_code(validated))
                except (invalid_exc, KeyError, TypeError, ValueError, AttributeError, RuntimeError) as exc:
                    failures.append(f"[CODEGEN] {bf.name} failed CONFIG_SCHEMA/to_code: {type(exc).__name__}: {exc}")
                    continue
                if state["http_client_calls"] != 1:
                    failures.append(
                        f"[CODEGEN] {bf.name} to_code() expected 1 esp32.request_http_client() call "
                        f"(got {state['http_client_calls']})"
                    )
                if state["defines"].get("LATTER_HAS_VIDEO_STREAM") != 1:
                    failures.append(f"[CODEGEN] {bf.name} did not emit LATTER_HAS_VIDEO_STREAM=1")
                if raw_cfg.get("chip") == "esp32p4":
                    for req_comp in ("esp_driver_jpeg", "esp_driver_ppa"):
                        if req_comp not in state["included_idf"]:
                            failures.append(f"[CODEGEN] {bf.name} (P4) must include built-in IDF component {req_comp}")
                elif state["included_idf"] & {"esp_driver_jpeg", "esp_driver_ppa"}:
                    failures.append(f"[CODEGEN] {bf.name} (non-P4) must not include P4-only jpeg/ppa IDF components")
                if "esp_driver_isp" not in state["excluded_idf"] or "esp_driver_tsens" not in state["excluded_idf"]:
                    failures.append(f"[CODEGEN] {bf.name} must exclude unused IDF drivers (esp_driver_isp/tsens)")
                bcfg_hdr = Path(tmpdir) / "latter_board_config.h"
                if not bcfg_hdr.is_file() or "LATTER_FONT_HOME_WEATHER" not in bcfg_hdr.read_text(encoding="utf-8"):
                    failures.append(f"[CODEGEN] {bf.name} to_code() must emit latter_board_config.h with auto-font macros")
            if sample_cfg is not None:
                _run_to_code_edge_cases(mod, state, invalid_exc, sample_cfg, failures)
        finally:
            for name, prev in saved_mods.items():
                if prev is None:
                    sys.modules.pop(name, None)
                else:
                    sys.modules[name] = prev
