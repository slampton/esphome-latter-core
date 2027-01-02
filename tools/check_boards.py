#!/usr/bin/env python3
"""Board Facts ledger, HAL trait/DMA/sleep, and strapping-pin checker for esphome-latter-core.

Every supported board has a hardware facts file, boards/facts/<board_id>.json
(schema: boards/facts/schema.json), that records each routed net with its role,
polarity, rail and the confidence of the source. This tool cross-checks the
facts against the board HAL YAML (boards/<board_id>.yaml), framework/DMA/sleep/audio
invariants, YAML strapping flags, and the flagship device YAML, and renders the
generated pin-map section of docs/hardware.md.

Standard library only (CI parity with tools/gen_protocol.py).

Usage:
  python tools/check_boards.py                                       # check every flagship board
  python tools/check_boards.py --check                               # check boards + docs/hardware.md
  python tools/check_boards.py --check-docs                          # fail if docs/hardware.md stale
  python tools/check_boards.py --release                             # fail on L-confidence facts
  python tools/check_boards.py --render-docs                         # rewrite docs/hardware.md pin map
  python tools/check_boards.py --dump <id>                           # print YAML scan for one board
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections.abc import Sequence
from pathlib import Path
from typing import Any

_TOOLS_DIR = str(Path(__file__).resolve().parent)
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

from board_facts import (  # noqa: E402
    BOARDS_DIR,
    collect_yaml_include_chain,
    detect_drivers,
    device_for_board,
    expected_driver_macros,
    extract_substitutions,
    extract_substitutions_from_text,
    load_all_board_facts,
    parse_latter_core_block,
    read_utf8_cached,
    resolve_substitutions,
    strip_yaml_comments,
    strip_yaml_comments_keep_lines,
)
from board_facts import REPO_ROOT as REPO  # noqa: E402
from board_facts import STRAPPING_PINS as STRAPPING  # noqa: E402
from board_facts import WAKE_CAPABLE_PINS as WAKE_CAPABLE  # noqa: E402

HARDWARE_MD = REPO / "docs" / "hardware.md"
DOC_BEGIN = (
    "<!-- BEGIN GENERATED: tools/check_boards.py --render-docs "
    "(do not edit by hand) -->"
)
DOC_END = "<!-- END GENERATED: tools/check_boards.py -->"

CONFIDENCE = {"H", "M", "L"}
ROLE_UNUSABLE = {"reserved", "unrouted"}
DEFAULT_WIFI_BA_WIN = 16
LIGHT_SLEEP_TRAIT_ROLES = {
    "LATTER_PWR_KEY_PIN": {"pwr_key"},
    "LATTER_ACTION_BTN_PIN": {"boot_button", "key3_button"},
    "LATTER_TOUCH_INT_PIN": {"touch_int"},
    "LATTER_IMU_INT1_PIN": {"imu_int1"},
    "LATTER_TOUCH_RST_PIN": {"touch_reset"},
}
LIGHT_SLEEP_WAKE_TRAITS = {
    "LATTER_PWR_KEY_PIN",
    "LATTER_ACTION_BTN_PIN",
    "LATTER_TOUCH_INT_PIN",
    "LATTER_IMU_INT1_PIN",
}
REQUIRED_TOP = (
    "board_id",
    "product",
    "latter_device",
    "silicon",
    "power",
    "latter_flags",
    "pins",
    "sources",
)
TOUCH_PROTOCOLS = {"ft6336", "ft3168", "gt911", "cst9217", "cst816s"}
BEACON_LIGHT_SLEEP_OPTS = (
    "CONFIG_BT_CTRL_MODEM_SLEEP",
    "CONFIG_BT_CTRL_MODEM_SLEEP_MODE_1",
    "CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL",
    "CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP",
)

PIN_RE = re.compile(r"\bGPIO(?:_NUM_)?(\d+)\b")
ADDR_RE = re.compile(r"^\s*address:\s*(0x[0-9A-Fa-f]+)", re.MULTILINE)


def _safe_int(val: Any) -> int | None:
    if isinstance(val, bool) or val is None:
        return None
    if isinstance(val, int):
        return val
    try:
        return int(str(val).strip(), 10)
    except (TypeError, ValueError):
        return None


def _axp2101_icc_floor(ma: int) -> int:
    if ma <= 200:
        return max(25, ma // 25 * 25)
    return min(1000, 200 + (ma - 200) // 100 * 100)


def battery_charge_ma(mah: int) -> int:
    """Constant-charge current include/hal_battery.h derives (kBattChargeMa)."""
    cap = _axp2101_icc_floor(min(mah * 8 // 10, 500))
    return min(_axp2101_icc_floor(mah // 2), cap)


def scan_board_yaml(board_id: str, board_path: Path | None = None) -> dict[str, Any]:
    path = (board_path if board_path is not None else (BOARDS_DIR / f"{board_id}.yaml")).resolve()
    text = read_utf8_cached(str(path))
    chain = collect_yaml_include_chain(path)
    hal_files = [p for p in chain if p.resolve() == path or p.parent.name == "hal"]
    hal_expanded = "\n".join(read_utf8_cached(str(p)) for p in hal_files) if hal_files else text
    full_expanded = "\n".join(read_utf8_cached(str(p)) for p in chain)
    code = strip_yaml_comments(hal_expanded, strip_cpp_slashes=True)
    full_code = strip_yaml_comments(full_expanded)
    core_flags, core_pins = parse_latter_core_block(code)
    pins = {int(m) for m in PIN_RE.findall(code)} | core_pins
    addrs = {a.lower() for a in ADDR_RE.findall(code)}
    return {
        "path": path,
        "text": text,
        "code": code,
        "full_code": full_code,
        "pins": pins,
        "flags": dict(core_flags),
        "addresses": addrs,
    }


def _resolve_api_path(chain: Sequence[Path], *keys: str) -> str | None:
    """Resolve an `api:` nested scalar key path across an include chain."""
    subs = extract_substitutions(chain)
    raw_val: str | None = None
    leaf_prefix = f"{keys[-1]}:"
    for yf in chain:
        depth_ok = -1
        for ln in strip_yaml_comments(read_utf8_cached(str(yf)), strip_cpp_slashes=True).splitlines():
            if not ln.strip():
                continue
            indent = len(ln) - len(ln.lstrip(" "))
            stripped = ln.strip()
            if indent == 0:
                depth_ok = 0 if stripped == "api:" else -1
            elif depth_ok >= 0 and indent == 2 and len(keys) == 2:
                depth_ok = 1 if stripped == f"{keys[0]}:" else 0
            elif (
                (len(keys) == 1 and depth_ok == 0 and indent == 2)
                or (len(keys) == 2 and depth_ok == 1 and indent == 4)
            ) and stripped.startswith(leaf_prefix):
                raw_val = stripped.split(":", 1)[1].strip().strip('"').strip("'")
    if raw_val is None:
        return None
    resolved = resolve_substitutions(raw_val, subs)
    return None if resolved.startswith("${") else resolved


def _find_sibling_pin_expr(lines: list[str], idx: int) -> str | None:
    code = lines[idx]
    if m_inline := re.search(r"\bnumber\s*:\s*([^\s,}#]+)", code):
        return m_inline.group(1).strip("'\"")
    stripped = code.lstrip(" ")
    key_indent = (len(code) - len(stripped) + 2) if stripped.startswith("- ") else (len(code) - len(stripped))
    for step, rng in ((-1, range(idx - 1, -1, -1)), (1, range(idx + 1, len(lines)))):
        for cur in rng:
            ccode = lines[cur]
            if not ccode.strip():
                continue
            c_indent = len(ccode) - len(ccode.lstrip(" "))
            is_item = ccode.lstrip(" ").startswith("- ")
            if step == -1 and is_item and c_indent + 2 == key_indent:
                m_num = re.match(r"^\s*-\s*number\s*:\s*(\S+)", ccode.rstrip())
                return m_num.group(1).strip("'\"") if m_num else None
            if c_indent < key_indent or (step == 1 and is_item):
                break
            if c_indent == key_indent and (m_num := re.match(r"^\s*number\s*:\s*(\S+)", ccode.rstrip())):
                return m_num.group(1).strip("'\"")
    return None


def verify_yaml_strapping_pins(errors: list[str]) -> None:
    """Ensure `ignore_strapping_warning: true` only appears on genuine SoC strapping GPIOs."""
    targets = (
        sorted(BOARDS_DIR.glob("*.yaml"))
        + sorted((REPO / "devices").glob("*.yaml"))
        + sorted((REPO / "examples").glob("*.yaml"))
        + sorted((REPO / "examples" / "bringup").glob("*.yaml"))
    )
    visited: set[tuple[str, Path, str]] = set()
    for target in targets:
        chain = collect_yaml_include_chain(target)
        subs = extract_substitutions(chain)
        merged = "\n".join(strip_yaml_comments(read_utf8_cached(str(yf))) for yf in chain)
        soc = "ESP32-P4" if re.search(r"(?m)^\s*variant\s*:\s*esp32p4\b", merged) else "ESP32-S3"
        allowed = STRAPPING[soc]
        t_rel = target.relative_to(REPO).as_posix()
        for yf in chain:
            raw_txt = read_utf8_cached(str(yf))
            if "ignore_strapping_warning" not in raw_txt:
                continue
            yf_rel = yf.relative_to(REPO).as_posix()
            lines = strip_yaml_comments_keep_lines(raw_txt).splitlines()
            for idx, code in enumerate(lines):
                if not re.search(r"\bignore_strapping_warning\s*:\s*(?:true|True|yes|1)\b", code):
                    continue
                pin_expr = _find_sibling_pin_expr(lines, idx)
                resolved = resolve_substitutions(pin_expr, subs) if pin_expr else ""
                sig = (soc, yf, f"{idx}:{resolved}")
                if sig in visited:
                    continue
                visited.add(sig)
                if pin_expr is None:
                    errors.append(
                        f"[STRAPPING PIN] {t_rel} ({yf_rel}:{idx + 1}): "
                        "ignore_strapping_warning: true without resolvable sibling number:"
                    )
                elif not (m_gpio := re.match(r"^(?:GPIO)?(\d+)$", resolved)):
                    errors.append(
                        f"[STRAPPING PIN] {t_rel} ({yf_rel}:{idx + 1}): "
                        f"could not resolve GPIO number from {pin_expr!r} (-> {resolved!r})"
                    )
                elif (gpio_num := int(m_gpio.group(1))) not in allowed:
                    valid_str = ", ".join(f"GPIO{n}" for n in sorted(allowed))
                    errors.append(
                        f"[STRAPPING PIN] {t_rel} ({yf_rel}:{idx + 1}): "
                        f"GPIO{gpio_num} has ignore_strapping_warning: true, invalid on {soc} "
                        f"(strapping pins: {valid_str})"
                    )


def _check_driver_and_audio_parity(facts: dict[str, Any], scan: dict[str, Any], err: Any) -> None:
    for macro, want in expected_driver_macros(facts).items():
        actual = scan["flags"].get(macro, "0")
        want_s = "1" if want else "0"
        if str(actual) != want_s:
            err(f"{macro}={actual} in the HAL disagrees with hardware facts (expected {want_s})")
    fact_drvs = facts.get("drivers")
    if isinstance(fact_drvs, dict):
        for k, want_val in detect_drivers(facts, ignore_explicit=True).items():
            if fact_drvs.get(k) != want_val:
                err(
                    f"facts.drivers.{k}={fact_drvs.get(k)!r} disagrees with "
                    f"i2c_devices/power.pmu (expected {want_val!r})"
                )

    board_subs = extract_substitutions_from_text(scan["text"])
    want_model = str(facts.get("latter_device") or "").strip()
    actual_model = board_subs.get("device_model")
    if not actual_model:
        err("substitutions.device_model is missing")
    elif want_model and actual_model != want_model:
        err(f"substitutions.device_model={actual_model!r} disagrees with facts.latter_device={want_model!r}")
    for req_sub in ("sendspin_buffer_size", "mww_internal_ram"):
        if not board_subs.get(req_sub):
            err(f"substitutions.{req_sub} is missing")
    for sub_key, core_flag in (
        ("audio_out_rate", "LATTER_AUDIO_OUT_RATE"),
        ("audio_out_channels", "LATTER_AUDIO_OUT_CH"),
        ("audio_out_bits", "LATTER_AUDIO_OUT_BITS"),
        ("audio_in_rate", "LATTER_AUDIO_IN_RATE"),
    ):
        audio_field = sub_key.removeprefix("audio_")
        sub_val = board_subs.get(sub_key)
        core_val = scan["flags"].get(core_flag)
        if sub_val is None:
            err(f"substitutions.{sub_key} is missing")
        elif core_val is None:
            err(f"latter_core.audio.{audio_field} is missing")
        elif str(sub_val) != str(core_val):
            err(f"substitutions.{sub_key}={sub_val} disagrees with latter_core.audio.{audio_field}={core_val}")


def _check_framework_dma_and_sleep(
    scan: dict[str, Any],
    sound_refs: Sequence[str],
    beacon_init_py: str,
    err: Any,
) -> None:
    if re.search(r"-DLATTER_", strip_yaml_comments(scan["text"])):
        err("must use typed latter_core: YAML instead of raw -DLATTER_* build_flags")
    full_code = scan["full_code"]
    flags = scan["flags"]
    is_p4 = flags.get("LATTER_CHIP_P4") == "1"

    expected_opt = "PERF" if is_p4 else "SIZE"
    if not re.search(rf"(?m)^\s*compiler_optimization:\s*{expected_opt}\b", full_code):
        err(f"missing compiler_optimization: {expected_opt}")
    if 'CONFIG_SPIRAM_USE_MALLOC: "y"' in full_code and 'CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"' not in full_code:
        err('sets CONFIG_SPIRAM_USE_MALLOC: "y" without CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"')
    expected_internal = "128" if is_p4 else "32"
    if f'CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL: "{expected_internal}"' not in full_code:
        err(f'missing CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL: "{expected_internal}"')
    if not is_p4 and not re.search(r"(?m)^\s*execute_from_psram:\s*true\b", full_code):
        err("ESP32-S3 board must set execute_from_psram: true under esp32.framework.advanced")

    if m_static_rx := re.search(r'CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM:\s*"(\d+)"', full_code):
        static_rx = int(m_static_rx.group(1))
        m_ba = re.search(r'CONFIG_ESP_WIFI_RX_BA_WIN:\s*"(\d+)"', full_code)
        ba_win = int(m_ba.group(1)) if m_ba else DEFAULT_WIFI_BA_WIN
        if ba_win > 2 * static_rx:
            err(f"WIFI_RX_BA_WIN ({ba_win}) > 2 * STATIC_RX ({static_rx})")
        if (m_dyn_rx := re.search(r'CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM:\s*"(\d+)"', full_code)) and ba_win > int(
            m_dyn_rx.group(1)
        ):
            err(f"WIFI_RX_BA_WIN ({ba_win}) > DYNAMIC_RX ({m_dyn_rx.group(1)})")

    if re.search(r"platform:\s*resampler[\s\S]{0,300}?output_speaker:", full_code):
        err("declares a forbidden resampler speaker")
    if "full_duplex: true" not in full_code:
        err("must configure full_duplex: true on its I2S bus")
    if out_rate := flags.get("LATTER_AUDIO_OUT_RATE"):
        for snd in sound_refs:
            if not (REPO / "sounds" / out_rate / snd).is_file():
                err(f"missing sounds/{out_rate}/{snd}")

    if re.search(r"\bCONFIG_RTC_CLK_SRC_INT_8MD256\s*:|\bCONFIG_PM_SLP_SPIRAM_HALFSLEEP", full_code):
        err("enables forbidden RTC_CLK_SRC_INT_8MD256 or SPIRAM_HALFSLEEP")
    if re.search(r"(?m)^\s*enable_light_sleep:\s*true\b", full_code):
        if 'CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"' not in full_code:
            err('missing CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"')
        if not re.search(r"(?m)^\s*min_frequency:\s*80MHz\b", full_code):
            err("enable_light_sleep: true requires min_frequency: 80MHz")
        for bt_opt in BEACON_LIGHT_SLEEP_OPTS:
            if bt_opt not in beacon_init_py:
                err(f"components/latter_beacon/__init__.py missing {bt_opt}")

    if re.search(r"\bCONFIG_CACHE_L2_CACHE_LINE_128B\s*:", full_code):
        err("sets forbidden CONFIG_CACHE_L2_CACHE_LINE_128B")
    if is_p4:
        if "esp32_hosted:" in full_code and not re.search(
            r"esp32_hosted:\s*\n(?:[ \t]+.*\n)*?\s+use_psram:\s*true\b", full_code
        ):
            err("must set use_psram: true under esp32_hosted:")
        if re.search(r"(?m)^power_management\s*:|\besp32_power_management\b|\bmin_frequency:\s*40MHz\b", full_code):
            err("P4 board must never enable esp32_power_management / 40MHz XTAL DFS")
    if "platform: mipi_dsi" in full_code:
        if 'CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"' not in full_code:
            err('MIPI-DSI board missing CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"')
        if flags.get("LATTER_DSI_IRAM_SAFE") != "1":
            err("MIPI-DSI board missing display.dsi_iram_safe: true (LATTER_DSI_IRAM_SAFE=1)")


def _check_touch_contract(
    facts: dict[str, Any],
    scan: dict[str, Any],
    known_addrs: set[str],
    roles_for_gpio: Any,
    err: Any,
) -> None:
    t_facts = facts.get("touch")
    if not isinstance(t_facts, dict):
        err("board requires a 'touch' object in boards/facts")
        return
    proto = str(t_facts.get("protocol", "")).lower()
    t_addr = str(t_facts.get("address", "")).lower()
    delivery = str(t_facts.get("delivery", ""))
    uses_latter_touch = bool(re.search(r"(?m)^\s*-\s*platform:\s*latter_core\b", scan["code"]))
    if not uses_latter_touch:
        err("touchscreen block must use first-party 'platform: latter_core'")
    if proto not in TOUCH_PROTOCOLS:
        err(f"touch.protocol '{proto}' is not a registered Latter Touch HAL protocol")
    if not re.search(rf"(?m)^\s*protocol:\s*{re.escape(proto)}\b", scan["code"]):
        err(f"touchscreen block must declare 'protocol: {proto}'")
    if t_addr and t_addr not in known_addrs:
        err(f"touch.address '{t_addr}' is not listed in facts.i2c_devices")

    int_gpio = t_facts.get("int_gpio")
    if delivery == "irq":
        if isinstance(int_gpio, bool) or not isinstance(int_gpio, int):
            err("touch.delivery=='irq' requires integer touch.int_gpio")
        else:
            if "touch_int" not in roles_for_gpio(int_gpio):
                err(f"touch.int_gpio={int_gpio} does not match a touch_int net in facts.pins")
            if scan["flags"].get("LATTER_TOUCH_INT_PIN") != str(int_gpio):
                err(f"LATTER_TOUCH_INT_PIN must equal touch.int_gpio ({int_gpio})")
        m_touch = re.search(r"(?m)^touchscreen:\s*\n((?:[ \t]+.*\n?)*)", scan["code"])
        if m_touch and "interrupt_pin:" in m_touch.group(1) and not re.search(
            r"(?m)^\s*update_interval:\s*never\b", m_touch.group(1)
        ):
            err("interrupt-driven touchscreen must set 'update_interval: never'")
    elif delivery == "polled":
        if int_gpio is not None:
            err("touch.delivery=='polled' must have touch.int_gpio = null")
    else:
        err(f"touch.delivery must be 'irq' or 'polled', got {delivery!r}")

    rst_raw = t_facts.get("rst_gpio")
    if rst_raw is not None:
        rst_gpio = _safe_int(rst_raw)
        if rst_gpio is None or "touch_reset" not in roles_for_gpio(rst_gpio):
            err(f"touch.rst_gpio={rst_raw} does not match a touch_reset net in facts.pins")
        elif uses_latter_touch and not re.search(rf"(?m)^\s*reset_pin:\s*GPIO{rst_gpio}\b", scan["code"]):
            err(
                f"touchscreen block must declare 'reset_pin: GPIO{rst_gpio}' "
                "(LatterTouchscreen owns non-blocking touch reset)"
            )


def _check_power_and_battery(
    board_id: str,
    facts: dict[str, Any],
    scan: dict[str, Any],
    pins_by_gpio: dict[int, list[dict[str, Any]]],
    blockers: list[str],
    err: Any,
) -> None:
    power = facts.get("power", {})
    for rail in power.get("rails", []):
        if rail.get("confidence") not in CONFIDENCE:
            err(f"rail {rail.get('rail')} confidence must be H/M/L")
        elif rail["confidence"] == "L":
            r_note = rail.get("note", "needs bring-up evidence")
            blockers.append(f"[{board_id}] rail {rail.get('rail')}: L confidence ({r_note})")

    if str(facts.get("latter_flags", {}).get("LATTER_HAS_BATTERY")) == "1":
        mah = _safe_int(power.get("battery_mah"))
        if mah is None or not (100 <= mah <= 20000) or not power.get("pmu"):
            err("LATTER_HAS_BATTERY=1 needs integer power.battery_mah (100..20000) and power.pmu")
        else:
            flag_mah = _safe_int(facts.get("latter_flags", {}).get("LATTER_BATTERY_MAH"))
            if flag_mah is None or flag_mah != mah:
                err(f"latter_flags.LATTER_BATTERY_MAH must equal power.battery_mah ({mah})")
            if power.get("pmu") == "AXP2101":
                want_ma = battery_charge_ma(mah)
                if power.get("charge_ma") != want_ma:
                    err(
                        f"power.charge_ma must be {want_ma} mA, the profile "
                        f"include/hal_battery.h derives from {mah} mAh"
                    )
        if power.get("pmu") == "AXP2101" and scan["flags"].get("LATTER_DRV_PMU_AXP2101") != "1":
            err("AXP2101 battery board must set latter_core.drivers.pmu: axp2101")
        if "battery_service.yaml" not in strip_yaml_comments(scan["text"], strip_cpp_slashes=True):
            err("battery board must include modules/battery_service.yaml")

    for hold in facts.get("hibernate_holds", []):
        if not isinstance(hold, dict):
            err(f"malformed hibernate_holds entry: {hold!r}")
            continue
        hg = _safe_int(hold.get("pin"))
        hl = _safe_int(hold.get("level"))
        if hg is None or hl not in (0, 1):
            err(f"hibernate_holds entry requires integer pin and level 0|1: {hold!r}")
        elif hg not in pins_by_gpio:
            err(f"hibernate_holds pin GPIO{hg} has no entry in facts.pins")


def _check_flagship_wiring(
    board_id: str, facts: dict[str, Any], scan: dict[str, Any], err: Any
) -> None:
    dev = device_for_board(board_id)
    if dev is None:
        err("no devices/*.yaml includes this board")
        return
    dev_chain = collect_yaml_include_chain(dev)
    merged_clean = "\n".join(
        strip_yaml_comments(read_utf8_cached(str(p)), strip_cpp_slashes=True) for p in dev_chain
    )
    dev_subs = extract_substitutions(dev_chain)
    m = re.search(
        r"(?ms)^latter_beacon:\s*\n(?:[ \t]+[^\n]*\n)*?[ \t]+minor:\s*(\S+)",
        merged_clean,
    )
    fact_minor = _safe_int(facts.get("ble_minor"))
    if facts.get("ble_minor") is not None:
        raw_minor = resolve_substitutions(m.group(1), dev_subs) if m else None
        if fact_minor is None or _safe_int(raw_minor) != fact_minor:
            err(f"{dev.name} beacon minor does not equal facts ble_minor {facts['ble_minor']}")
        if scan["flags"].get("LATTER_BLE_MINOR") not in (None, str(facts["ble_minor"])):
            err(f"LATTER_BLE_MINOR={scan['flags'].get('LATTER_BLE_MINOR')} != facts ble_minor")

    lflags = facts.get("latter_flags", {})
    stationary_flag = str(lflags.get("LATTER_IS_STATIONARY"))
    has_battery = str(lflags.get("LATTER_HAS_BATTERY")) == "1"
    eff_reboot = _resolve_api_path(dev_chain, "reboot_timeout")
    eff_outgoing = _resolve_api_path(dev_chain, "outgoing_connection", "delay")
    eff_keepalive = _resolve_api_path(dev_chain, "keepalive")
    if stationary_flag == "0" or has_battery:
        for label, actual, want in (
            ("api.reboot_timeout", eff_reboot, "0s"),
            ("api.outgoing_connection.delay", eff_outgoing, "1s"),
            ("api.keepalive", eff_keepalive, "180s"),
        ):
            if actual != want and (label == "api.reboot_timeout" or stationary_flag == "0"):
                err(f"mobile/battery board {label} must resolve to {want!r}, got {actual!r}")
    elif stationary_flag == "1":
        if not eff_reboot or eff_reboot == "0s":
            err(f"stationary board api.reboot_timeout must be enabled, got {eff_reboot!r}")
        for label, actual in (
            ("api.outgoing_connection.delay", eff_outgoing),
            ("api.keepalive", eff_keepalive),
        ):
            if not actual:
                err(f"stationary board {label} must be set, got {actual!r}")

    release_yml = read_utf8_cached(str(REPO / ".github" / "workflows" / "release.yml"))
    if dev.stem not in release_yml:
        err(f"{dev.stem} has no build job in .github/workflows/release.yml")


def check_board(
    board_id: str,
    facts: dict[str, Any],
    release: bool,
    errors: list[str],
    blockers: list[str],
    *,
    board_path: Path | None = None,
    sound_refs: Sequence[str] = (),
    beacon_init_py: str = "",
) -> None:
    def err(msg: str) -> None:
        errors.append(f"[{board_id}] {msg}")

    for key in REQUIRED_TOP:
        if key not in facts:
            err(f"facts missing required section '{key}'")
    if facts.get("board_id") != board_id:
        err(f"facts board_id '{facts.get('board_id')}' does not match file name")
    resolved_board_path = board_path if board_path is not None else (BOARDS_DIR / f"{board_id}.yaml")
    if not resolved_board_path.exists():
        err(f"board YAML not found: {resolved_board_path}")
        return

    soc = facts.get("silicon", {}).get("soc", "")
    if soc not in WAKE_CAPABLE:
        err(f"unknown silicon.soc '{soc}'")
        return

    scan = scan_board_yaml(board_id, resolved_board_path)
    pins_by_gpio: dict[int, list[dict[str, Any]]] = {}
    for pin in facts.get("pins", []):
        if not isinstance(pin, dict):
            err(f"malformed pin entry: {pin!r}")
            continue
        raw_g = pin.get("gpio")
        if isinstance(raw_g, bool) or not isinstance(raw_g, int):
            err(f"pin entry without integer gpio: {pin}")
            continue
        g = raw_g
        existing_list = pins_by_gpio.get(g, [])
        if (
            existing_list
            and not pin.get("shared_with")
            and not any(prev.get("shared_with") for prev in existing_list)
        ):
            prev_roles = "/".join(str(p.get("role")) for p in existing_list)
            err(f"GPIO{g} listed twice ({prev_roles} / {pin.get('role')}) without shared_with")
        pins_by_gpio.setdefault(g, []).append(pin)
        conf = pin.get("confidence")
        if conf not in CONFIDENCE:
            err(f"GPIO{g} confidence must be H/M/L, got {conf!r}")
        elif conf == "L":
            blockers.append(
                f"[{board_id}] GPIO{g} {pin.get('role')}: L confidence ({pin.get('note', 'needs bring-up evidence')})"
            )
        if not pin.get("role"):
            err(f"GPIO{g} has no role")
        if pin.get("strapping") and g not in STRAPPING[soc]:
            err(f"GPIO{g} is marked strapping in facts, which is invalid on {soc}")
        if pin.get("deep_sleep_wake") and g not in WAKE_CAPABLE[soc]:
            err(f"GPIO{g} ({pin.get('role')}) is marked deep_sleep_wake but is not wake-capable on {soc}")

    def roles_for_gpio(gpio_num: int) -> set[str]:
        return {str(e.get("role")) for e in pins_by_gpio.get(gpio_num, []) if e.get("role")}

    if (
        scan["flags"].get("LATTER_PANEL_IPS") == "1"
        and scan["flags"].get("LATTER_PANEL_DCS_SLEEP") == "1"
        and facts.get("display", {}).get("bus") == "spi"
    ):
        dc_val = scan["flags"].get("LATTER_DISPLAY_DC_PIN")
        dc_gpio = _safe_int(dc_val)
        if dc_val is None:
            err("1-lane SPI panel with LATTER_PANEL_DCS_SLEEP=1 must define LATTER_DISPLAY_DC_PIN")
        elif dc_gpio is None or "display_dc" not in roles_for_gpio(dc_gpio):
            err(f"LATTER_DISPLAY_DC_PIN={dc_val} does not point at display_dc in the facts")

    for g in sorted(scan["pins"]):
        entries = pins_by_gpio.get(g)
        if not entries:
            err(f"GPIO{g} is used in boards/{board_id}.yaml but has no fact")
        elif not any(e.get("role") not in ROLE_UNUSABLE or bool(e.get("shared_with")) for e in entries):
            err(f"GPIO{g} is used in the HAL but the facts mark it {'/'.join(sorted(roles_for_gpio(g)))}")

    for name, expected in facts.get("latter_flags", {}).items():
        actual = scan["flags"].get(name)
        if actual is None:
            err(f"{name} expected {expected} but the HAL does not define it")
        elif str(actual) != str(expected):
            err(f"{name}={actual} in the HAL but the facts say {expected}")

    if scan["flags"].get("LATTER_PWR_KEY_DEEP_SLEEP_WAKE") == "1":
        key = scan["flags"].get("LATTER_PWR_KEY_PIN")
        key_gpio = _safe_int(key)
        if key is not None and (key_gpio is None or key_gpio not in WAKE_CAPABLE[soc]):
            err(f"PWR key GPIO{key} is a deep-sleep wake source but is not wake-capable on {soc}")

    light_sleep = bool(re.search(r"(?m)^\s*enable_light_sleep:\s*true\b", scan["code"]))
    armed: set[int] = set()
    for flag, roles in LIGHT_SLEEP_TRAIT_ROLES.items():
        value = scan["flags"].get(flag)
        if value is None:
            continue
        pin_gpio = _safe_int(value)
        if pin_gpio is None or not (roles_for_gpio(pin_gpio) & roles):
            err(f"{flag}={value} does not point at a {'/'.join(sorted(roles))} net in the facts")
        elif flag in LIGHT_SLEEP_WAKE_TRAITS:
            armed.add(pin_gpio)
    marked = {g for g, entries in pins_by_gpio.items() if any(e.get("light_sleep_wake") for e in entries)}
    if light_sleep:
        for g in sorted(marked - armed):
            err(f"GPIO{g} is marked light_sleep_wake but no LATTER_*_PIN wake trait arms it")
        for g in sorted(armed - marked):
            err(f"GPIO{g} is a light-sleep wake trait but the facts do not mark it light_sleep_wake")
        imu_sub = re.search(r"(?m)^\s*imu_int1_pin:\s*GPIO(\d+)", scan["code"])
        if imu_sub and scan["flags"].get("LATTER_IMU_INT1_PIN") != imu_sub.group(1):
            err("LATTER_IMU_INT1_PIN must equal the imu_int1_pin substitution")
    elif marked:
        err("facts mark light_sleep_wake pins but the HAL does not enable light sleep")

    known_addrs = {str(d.get("address", "")).lower() for d in facts.get("i2c_devices", [])}
    for addr in sorted(scan["addresses"]):
        if addr not in known_addrs:
            err(f"I2C address {addr} appears in the HAL but not in facts.i2c_devices")
    want_rtc = 1 if "0x51" in known_addrs else 0
    rtc_flag = facts.get("latter_flags", {}).get("LATTER_HAS_RTC")
    if rtc_flag is None or str(rtc_flag) != str(want_rtc):
        err(f"latter_flags.LATTER_HAS_RTC must be {want_rtc} vs 0x51 presence in facts.i2c_devices")

    _check_touch_contract(facts, scan, known_addrs, roles_for_gpio, err)
    _check_driver_and_audio_parity(facts, scan, err)
    if beacon_init_py:
        _check_framework_dma_and_sleep(scan, sound_refs, beacon_init_py, err)

    bl = facts.get("backlight") or {}
    min_pwm = _safe_int(bl.get("min_pwm_hz"))
    if min_pwm is not None and min_pwm > 0 and scan["flags"].get("LATTER_BACKLIGHT_CUSTOM") != "1":
        hz_raw = scan["flags"].get("LATTER_BACKLIGHT_PWM_HZ")
        hz = _safe_int(hz_raw)
        if hz is None or hz < min_pwm:
            err(f"LATTER_BACKLIGHT_PWM_HZ={hz_raw} is below the backlight min_pwm_hz {min_pwm}")

    _check_power_and_battery(board_id, facts, scan, pins_by_gpio, blockers, err)
    _check_flagship_wiring(board_id, facts, scan, err)

    if release and any(b.startswith(f"[{board_id}]") for b in blockers):
        err("L-confidence facts block a release (see release blockers)")


def render_docs(all_facts: dict[str, dict[str, Any]]) -> str:
    lines = [
        DOC_BEGIN,
        "",
        "### Pin maps (from `boards/facts/*.json`)",
        "",
        (
            "Confidence: **H** validated on hardware, **M** schematic or vendor code, "
            "**L** unconfirmed (blocks release)."
        ),
        "",
    ]
    for board_id, facts in all_facts.items():
        lines.extend(
            (
                f"#### {facts['latter_device']}: {facts['product']} (`{board_id}`)",
                "",
                "| GPIO | Role | Notes | Conf. |",
                "|---:|---|---|:---:|",
            )
        )
        for pin in sorted(facts["pins"], key=lambda p: (p["gpio"], p.get("role", ""))):
            notes = pin.get("note", "")
            if pin.get("polarity"):
                notes = f"{pin['polarity']}; {notes}" if notes else pin["polarity"]
            if pin.get("light_sleep_wake"):
                notes = f"{notes}; light-sleep wake" if notes else "light-sleep wake"
            if pin.get("shared_with"):
                notes = f"{notes} (shared with {pin['shared_with']})".strip()
            lines.append(f"| {pin['gpio']} | {pin['role']} | {notes} | {pin['confidence']} |")
        lines.append("")
    lines.append(DOC_END)
    return "\n".join(lines) + "\n"


def splice_docs(existing: str, generated: str) -> str:
    if DOC_BEGIN in existing and DOC_END in existing:
        head = existing.split(DOC_BEGIN, 1)[0]
        tail = existing.split(DOC_END, 1)[1].removeprefix("\n")
        return head + generated + tail
    sep = "" if existing.endswith("\n\n") else ("\n" if existing.endswith("\n") else "\n\n")
    return existing + sep + generated


def verify_all_boards(
    errors: list[str],
    blockers: list[str] | None = None,
    *,
    release: bool = False,
    check_docs: bool = False,
) -> dict[str, dict[str, Any]]:
    """Run all flagship board facts, pin/strapping, DMA/sleep/audio HAL, and optional docs checks."""
    out_blockers = blockers if blockers is not None else []
    all_facts = load_all_board_facts()
    board_ids = sorted(p.stem for p in BOARDS_DIR.glob("*.yaml"))
    errors.extend(
        f"[{board_id}] boards/{board_id}.yaml has no boards/facts/{board_id}.json"
        for board_id in board_ids
        if board_id not in all_facts
    )

    audio_combined = "\n".join(
        read_utf8_cached(str(p)) for p in sorted((REPO / "modules").glob("*.yaml"))
    )
    sound_refs = sorted(set(re.findall(r"sounds/\$\{audio_out_rate\}/([a-z0-9_]+\.flac)", audio_combined)))
    if not sound_refs or re.search(r"sounds/\$\{audio_out_rate\}/[a-z0-9_]+\.wav", audio_combined):
        errors.append("[SOUND FILES] modules/*.yaml must reference sounds/${audio_out_rate}/*.flac (no .wav)")
    if "rtttl:" in audio_combined:
        errors.append("[NO RTTTL] modules/*.yaml must not declare rtttl")
    beacon_init_py = read_utf8_cached(str(REPO / "components" / "latter_beacon" / "__init__.py"))

    for board_id, facts in all_facts.items():
        check_board(
            board_id,
            facts,
            release,
            errors,
            out_blockers,
            sound_refs=sound_refs,
            beacon_init_py=beacon_init_py,
        )

    seen_minors: dict[int, str] = {}
    for board_id, facts in all_facts.items():
        minor_raw = facts.get("ble_minor")
        if minor_raw is None:
            continue
        minor = _safe_int(minor_raw)
        if minor is None:
            errors.append(f"[{board_id}] ble_minor {minor_raw!r} is not an integer")
        elif minor in seen_minors:
            errors.append(f"[{board_id}] ble_minor {minor} duplicates {seen_minors[minor]}")
        else:
            seen_minors[minor] = board_id

    verify_yaml_strapping_pins(errors)

    if check_docs:
        existing = read_utf8_cached(str(HARDWARE_MD))
        if splice_docs(existing, render_docs(all_facts)) != existing:
            errors.append(
                "docs/hardware.md generated pin maps are stale: "
                "run python tools/check_boards.py --render-docs"
            )
    return all_facts


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--release", action="store_true", help="fail on L-confidence facts")
    ap.add_argument("--render-docs", action="store_true", help="rewrite generated docs/hardware.md pin map")
    ap.add_argument(
        "--check",
        "--check-docs",
        dest="check_docs",
        action="store_true",
        help="fail if board facts or docs/hardware.md are stale",
    )
    ap.add_argument("--dump", metavar="BOARD_ID", help="print the YAML scan for one board")
    args = ap.parse_args()

    if args.dump:
        scan = scan_board_yaml(args.dump)
        payload = {"pins": sorted(scan["pins"]), "flags": scan["flags"], "addresses": sorted(scan["addresses"])}
        print(json.dumps(payload, indent=2))
        return 0

    errors: list[str] = []
    blockers: list[str] = []
    all_facts = verify_all_boards(
        errors,
        blockers,
        release=args.release,
        check_docs=args.check_docs and not args.render_docs,
    )

    if args.render_docs:
        existing = HARDWARE_MD.read_text(encoding="utf-8")
        wanted = splice_docs(existing, render_docs(all_facts))
        if wanted != existing:
            HARDWARE_MD.write_text(wanted, encoding="utf-8", newline="\n")
            print(f"Updated {HARDWARE_MD.relative_to(REPO)}")

    for b in blockers:
        print(f"RELEASE BLOCKER {b}")
    for e in errors:
        print(f"ERROR {e}")
    if errors:
        return 1
    print(
        f"check_boards: {len(all_facts)} boards OK "
        f"({len(blockers)} L-confidence facts pending bring-up evidence)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
