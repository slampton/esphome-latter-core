"""Single-source hardware facts, YAML comment/include/substitution helpers, and latter_core: parsers."""

from __future__ import annotations

import json
import os
import re
from collections.abc import Mapping, Sequence
from functools import cache
from pathlib import Path
from typing import Any, Final

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
BOARDS_DIR: Final[Path] = REPO_ROOT / "boards"
FACTS_DIR: Final[Path] = BOARDS_DIR / "facts"
DEVICES_DIR: Final[Path] = REPO_ROOT / "devices"
MODULES_DIR: Final[Path] = REPO_ROOT / "modules"

# Deep-sleep wake capability per SoC: S3 RTC GPIO0-21, P4 LP GPIO0-15.
WAKE_CAPABLE_PINS: Final[dict[str, set[int]]] = {
    "ESP32-S3": set(range(22)),
    "ESP32-P4": set(range(16)),
}
STRAPPING_PINS: Final[dict[str, set[int]]] = {
    "ESP32-S3": {0, 3, 45, 46},
    "ESP32-P4": {34, 35, 36, 37, 38},
}

INCLUDE_RE: Final[re.Pattern[str]] = re.compile(r"!include\s+([^\s#]+)")
BOARD_INCLUDE_RE: Final[re.Pattern[str]] = re.compile(r"!include\s+\.\./boards/([a-z0-9_]+)\.yaml")
MAX_SUB_PASSES: Final[int] = 4

CORE_BOOL_TRUE: Final[frozenset[str]] = frozenset({"true", "yes", "on", "1"})
CORE_BOOL_FALSE: Final[frozenset[str]] = frozenset({"false", "no", "off", "0"})

# Authoritative schema-to-macro mapping mirroring components/latter_core/__init__.py
# section -> yaml_key -> (LATTER_* macro, is_bool, is_gpio_pin)
CORE_SECTION_FLAG_MAP: Final[dict[str, dict[str, tuple[str, bool, bool]]]] = {
    "display": {
        "width": ("LATTER_SCREEN_W", False, False),
        "height": ("LATTER_SCREEN_H", False, False),
        "ppi": ("LATTER_PANEL_PPI", False, False),
        "round": ("LATTER_ROUND_DISPLAY", True, False),
        "ips": ("LATTER_PANEL_IPS", True, False),
        "dcs_sleep": ("LATTER_PANEL_DCS_SLEEP", True, False),
        "dc_pin": ("LATTER_DISPLAY_DC_PIN", False, True),
        "corner_r": ("LATTER_CORNER_R", False, False),
        "view_scale": ("LATTER_VIEW_SCALE_PCT", False, False),
        "dsi_iram_safe": ("LATTER_DSI_IRAM_SAFE", True, False),
        "bri_gamma_x100": ("LATTER_BRI_GAMMA_X100", False, False),
        "bri_dcs_min": ("LATTER_BRI_DCS_MIN", False, False),
        "bri_dcs_max": ("LATTER_BRI_DCS_MAX", False, False),
        "touch_int_pin": ("LATTER_TOUCH_INT_PIN", False, True),
        "touch_rst_pin": ("LATTER_TOUCH_RST_PIN", False, True),
    },
    "backlight": {
        "pin": ("LATTER_BACKLIGHT_PIN", False, True),
        "en_pin": ("LATTER_BACKLIGHT_EN_PIN", False, True),
        "en_inverted": ("LATTER_BACKLIGHT_EN_INVERTED", True, False),
        "inverted": ("LATTER_BACKLIGHT_INVERTED", True, False),
        "custom": ("LATTER_BACKLIGHT_CUSTOM", True, False),
        "pwm_hz": ("LATTER_BACKLIGHT_PWM_HZ", False, False),
        "pwm_bits": ("LATTER_BACKLIGHT_PWM_BITS", False, False),
        "duty_min_pm": ("LATTER_BACKLIGHT_DUTY_MIN_PM", False, False),
        "duty_max_pm": ("LATTER_BACKLIGHT_DUTY_MAX_PM", False, False),
        "subfloor_toe_pct": ("LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT", False, False),
        "subfloor_min_q8": ("LATTER_BACKLIGHT_SUBFLOOR_MIN_Q8", False, False),
    },
    "power": {
        "battery_mah": ("LATTER_BATTERY_MAH", False, False),
        "pwr_key_pin": ("LATTER_PWR_KEY_PIN", False, True),
        "pwr_key_active_high": ("LATTER_PWR_KEY_ACTIVE_HIGH", True, False),
        "pwr_key_deep_sleep_wake": ("LATTER_PWR_KEY_DEEP_SLEEP_WAKE", True, False),
        "action_btn_pin": ("LATTER_ACTION_BTN_PIN", False, True),
        "imu_int1_pin": ("LATTER_IMU_INT1_PIN", False, True),
        "c6_reset_pin": ("LATTER_C6_RESET_PIN", False, True),
        "pmu_ts_disable": ("LATTER_PMU_TS_DISABLE", True, False),
        "pmu_dcdc_keep_mask": ("LATTER_PMU_DCDC_KEEP_MASK", False, False),
        "pmu_ldo_keep_mask": ("LATTER_PMU_LDO_KEEP_MASK", False, False),
    },
    "audio": {
        "out_rate": ("LATTER_AUDIO_OUT_RATE", False, False),
        "out_channels": ("LATTER_AUDIO_OUT_CH", False, False),
        "out_bits": ("LATTER_AUDIO_OUT_BITS", False, False),
        "in_rate": ("LATTER_AUDIO_IN_RATE", False, False),
        "dac_vol_min": ("LATTER_AUDIO_DAC_VOL_MIN_PM", False, False),
        "dac_vol_max": ("LATTER_AUDIO_DAC_VOL_MAX_PM", False, False),
        "aec": ("LATTER_HAS_AEC", True, False),
    },
    "capabilities": {
        "imu": ("LATTER_HAS_IMU", True, False),
        "battery": ("LATTER_HAS_BATTERY", True, False),
        "rtc": ("LATTER_HAS_RTC", True, False),
        "stationary": ("LATTER_IS_STATIONARY", True, False),
        "wearable": ("LATTER_IS_WEARABLE", True, False),
        "games": ("LATTER_HAS_GAMES", True, False),
        "video_stream": ("LATTER_HAS_VIDEO_STREAM", True, False),
        "video_max_dim": ("LATTER_VIDEO_MAX_VIEWPORT_DIM", False, False),
        "hw_jpeg": ("LATTER_HAS_HW_JPEG", True, False),
    },
    "drivers": {
        "pmu": ("LATTER_DRV_PMU_AXP2101", False, False),
        "rtc": ("LATTER_DRV_RTC_PCF85063", False, False),
        "imu": ("LATTER_DRV_IMU_QMI8658", False, False),
        "audio_codec": ("LATTER_DRV_CODEC_ES8311", False, False),
    },
    "diagnostics": {
        "nvs_guard": ("LATTER_DIAG_NVS_GUARD", True, False),
        "twdt_breadcrumb": ("LATTER_DIAG_TWDT_BREADCRUMB", True, False),
    },
}


@cache
def read_utf8_cached(abs_path: str) -> str:
    return Path(abs_path).read_text(encoding="utf-8")


def _strip_line_comment(line: str, *, strip_cpp_slashes: bool = False) -> str:
    """Strip unquoted YAML (#) and optional C++ (//) comments while preserving URLs."""
    in_single = False
    in_double = False
    escaped = False
    n = len(line)
    for idx, ch in enumerate(line):
        if in_single:
            if ch == "'":
                in_single = False
            continue
        if in_double:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_double = False
            continue
        if ch == "'":
            in_single = True
            continue
        if ch == '"':
            in_double = True
            continue
        if ch == "#" and (idx == 0 or line[idx - 1] in (" ", "\t")):
            return line[:idx].rstrip()
        if (
            strip_cpp_slashes
            and ch == "/"
            and idx + 1 < n
            and line[idx + 1] == "/"
            and (idx == 0 or line[idx - 1] != ":")
        ):
            return line[:idx].rstrip()
    return line


def strip_yaml_comments(text: str, *, strip_cpp_slashes: bool = False) -> str:
    """Strip full-line and unquoted trailing YAML (#) comments (and optional C++ // comments)."""
    out: list[str] = []
    prefixes = ("#", "//") if strip_cpp_slashes else ("#",)
    for raw_line in text.splitlines():
        if raw_line.lstrip().startswith(prefixes):
            continue
        out.append(_strip_line_comment(raw_line, strip_cpp_slashes=strip_cpp_slashes))
    return "\n".join(out)


def strip_yaml_comments_keep_lines(text: str) -> str:
    """Strip YAML comments while preserving exact 1-based line numbers (leaving C preprocessor lines)."""
    out: list[str] = []
    for raw_line in text.splitlines():
        lstripped = raw_line.lstrip()
        if lstripped.startswith("#") and not re.match(
            r"^#\s*(?:if|ifdef|ifndef|elif|else|endif|define|include)\b", lstripped
        ):
            out.append("")
            continue
        out.append(_strip_line_comment(raw_line))
    return "\n".join(out)


@cache
def _collect_yaml_include_chain_cached(abs_path: str) -> tuple[Path, ...]:
    root_abs = os.path.abspath(REPO_ROOT)
    seen: set[str] = set()

    def _walk(cur_abs: str) -> list[Path]:
        if cur_abs in seen or not os.path.isfile(cur_abs):
            return []
        seen.add(cur_abs)
        text = read_utf8_cached(cur_abs)
        cur_dir = os.path.dirname(cur_abs)
        chain: list[Path] = []
        for raw_line in text.splitlines():
            uncommented = _strip_line_comment(raw_line)
            if "!include" not in uncommented:
                continue
            for match in INCLUDE_RE.finditer(uncommented):
                rel = match.group(1).strip("'\"")
                inc_abs = os.path.normpath(os.path.join(cur_dir, rel))
                if inc_abs.startswith(root_abs + os.sep) and os.path.isfile(inc_abs):
                    chain.extend(_walk(inc_abs))
        chain.append(Path(cur_abs))
        return chain

    return tuple(_walk(abs_path))


def collect_yaml_include_chain(yaml_path: Path, seen: set[Path] | None = None) -> list[Path]:
    """Return included YAML files in ESPHome package merge order (dependencies first, root file last)."""
    if seen is None:
        return list(_collect_yaml_include_chain_cached(os.path.abspath(yaml_path)))
    resolved = Path(os.path.abspath(yaml_path))
    if resolved in seen or not resolved.is_file():
        return []
    seen.add(resolved)
    text = read_utf8_cached(os.path.abspath(resolved))
    chain: list[Path] = []
    for raw_line in text.splitlines():
        uncommented = _strip_line_comment(raw_line)
        if "!include" not in uncommented:
            continue
        for match in INCLUDE_RE.finditer(uncommented):
            rel = match.group(1).strip("'\"")
            inc_path = Path(os.path.normpath(os.path.join(str(resolved.parent), rel)))
            if inc_path.is_file() and REPO_ROOT in inc_path.parents:
                chain.extend(collect_yaml_include_chain(inc_path, seen))
    chain.append(resolved)
    return chain


def expand_local_yaml_includes(yaml_path: Path, seen: set[Path] | None = None) -> str:
    """Read a YAML file and recursively append local `!include` targets for trait verification."""
    if seen is None:
        return "\n".join(
            read_utf8_cached(os.path.abspath(p)) for p in reversed(collect_yaml_include_chain(yaml_path))
        )
    resolved = Path(os.path.abspath(yaml_path))
    if resolved in seen or not resolved.is_file():
        return ""
    seen.add(resolved)
    text = read_utf8_cached(os.path.abspath(resolved))
    chunks = [text]
    if "!include" in text:
        for match in INCLUDE_RE.finditer(strip_yaml_comments(text)):
            rel = match.group(1).strip("'\"")
            inc_path = Path(os.path.normpath(os.path.join(str(resolved.parent), rel)))
            if inc_path.is_file() and REPO_ROOT in inc_path.parents:
                chunks.append(expand_local_yaml_includes(inc_path, seen))
    return "\n".join(chunks)


def extract_substitutions_from_text(text: str) -> dict[str, str]:
    """Extract `substitutions:` key-value pairs from a single YAML document string."""
    subs: dict[str, str] = {}
    in_subs = False
    subs_indent = -1
    for raw_line in strip_yaml_comments(text).splitlines():
        if not raw_line.strip():
            continue
        indent = len(raw_line) - len(raw_line.lstrip(" "))
        if not in_subs:
            if "substitutions" in raw_line:
                m_hdr = re.match(r"^(\s*)substitutions\s*:\s*$", raw_line.rstrip())
                if m_hdr:
                    in_subs = True
                    subs_indent = len(m_hdr.group(1))
            continue
        if indent <= subs_indent:
            in_subs = False
            m_hdr = re.match(r"^(\s*)substitutions\s*:\s*$", raw_line.rstrip())
            if m_hdr:
                in_subs = True
                subs_indent = len(m_hdr.group(1))
        else:
            m_kv = re.match(r"^\s*([A-Za-z0-9_]+)\s*:\s*(.+?)\s*$", raw_line.rstrip())
            if m_kv:
                subs[m_kv.group(1)] = m_kv.group(2).strip().strip('"').strip("'")
    return subs


@cache
def _extract_file_subs_cached(abs_path: str) -> tuple[tuple[str, str], ...]:
    return tuple(extract_substitutions_from_text(read_utf8_cached(abs_path)).items())


def extract_substitutions(chain: Sequence[Path]) -> dict[str, str]:
    """Extract merged ESPHome substitutions across an include chain (later files override earlier ones)."""
    subs: dict[str, str] = {}
    for yf in chain:
        subs.update(_extract_file_subs_cached(os.path.abspath(yf)))
    return subs


def resolve_substitutions(value: str, subs: Mapping[str, str]) -> str:
    """Resolve nested `${var}` ESPHome substitutions up to `MAX_SUB_PASSES` levels."""

    def _repl(m: re.Match[str]) -> str:
        return subs.get(m.group(1), m.group(0))

    out = value
    for _ in range(MAX_SUB_PASSES):
        nxt = re.sub(r"\$\{([A-Za-z0-9_]+)\}", _repl, out)
        if nxt == out:
            break
        out = nxt
    return out


def norm_core_val(raw: str, is_bool: bool) -> str:
    val = raw.strip().strip('"').strip("'")
    if is_bool:
        low = val.lower()
        if low in CORE_BOOL_TRUE:
            return "1"
        if low in CORE_BOOL_FALSE:
            return "0"
    return val


def parse_latter_core_block(code: str) -> tuple[dict[str, str], set[int]]:
    """Parse comment-stripped `latter_core:` YAML into `LATTER_*` flags and referenced GPIO numbers."""
    flags: dict[str, str] = {}
    pins: set[int] = set()
    in_core = False
    section: str | None = None
    in_hib_holds = False
    saw_core = False

    for raw_line in code.splitlines():
        if not raw_line.strip():
            continue
        indent = len(raw_line) - len(raw_line.lstrip(" "))
        stripped = raw_line.strip()
        if indent == 0:
            in_core = stripped == "latter_core:"
            section = None
            in_hib_holds = False
            if in_core:
                saw_core = True
            continue
        if not in_core:
            continue
        if indent == 2:
            in_hib_holds = False
            if stripped.endswith(":") and ":" not in stripped[:-1]:
                section = stripped[:-1].strip()
                continue
            section = None
            if ":" not in stripped:
                continue
            key, val = stripped.split(":", 1)
            key = key.strip()
            val_clean = norm_core_val(val, False)
            if key == "board_id":
                flags["LATTER_BOARD_ID"] = val_clean
            elif key == "ble_minor":
                flags["LATTER_BLE_MINOR"] = val_clean
            elif key == "chip":
                flags["LATTER_CHIP_P4"] = "1" if val_clean.lower() == "esp32p4" else "0"
            elif key == "psram_mb":
                flags["LATTER_PSRAM_MB"] = val_clean
        elif indent >= 4 and section == "power" and (in_hib_holds or stripped.startswith("hibernate_holds:")):
            if stripped.startswith("hibernate_holds:"):
                in_hib_holds = not stripped.endswith("[]")
                continue
            if indent == 4 and not stripped.startswith("-"):
                in_hib_holds = False
            else:
                m_pin = re.search(r"\bpin\s*:\s*(\d+)\b", stripped)
                if m_pin:
                    pins.add(int(m_pin.group(1), 10))
                continue
        if indent >= 4 and section in CORE_SECTION_FLAG_MAP and ":" in stripped:
            key, val = stripped.split(":", 1)
            k_clean = key.strip()
            spec = CORE_SECTION_FLAG_MAP[section].get(k_clean)
            if spec is None:
                continue
            macro, is_bool, is_pin = spec
            norm_v = norm_core_val(val, is_bool)
            if section == "drivers":
                low = norm_v.lower()
                if k_clean == "pmu":
                    flags["LATTER_DRV_PMU_AXP2101"] = "1" if low == "axp2101" else "0"
                elif k_clean == "rtc":
                    flags["LATTER_DRV_RTC_PCF85063"] = "1" if low == "pcf85063" else "0"
                elif k_clean == "imu":
                    flags["LATTER_DRV_IMU_QMI8658"] = "1" if low == "qmi8658" else "0"
                elif k_clean == "audio_codec":
                    flags["LATTER_DRV_CODEC_ES8311"] = "1" if low in ("es8311", "es8311_es7210") else "0"
                    flags["LATTER_DRV_CODEC_ES7210"] = "1" if low == "es8311_es7210" else "0"
                continue
            if section == "display" and k_clean == "view_scale":
                norm_v = str(round(float(norm_v) * 100.0))
            elif section == "audio" and k_clean in {"dac_vol_min", "dac_vol_max"}:
                norm_v = str(round(float(norm_v) * 1000.0))
            flags[macro] = norm_v
            if is_pin:
                try:
                    pins.add(int(norm_v, 0))
                except ValueError:
                    pass

    if saw_core:
        flags.setdefault("LATTER_ROUND_DISPLAY", "0")
        flags.setdefault("LATTER_PANEL_IPS", "0")
        flags.setdefault("LATTER_HAS_IMU", "0")
        flags.setdefault("LATTER_HAS_BATTERY", "0")
        flags.setdefault("LATTER_HAS_RTC", "0")
        flags.setdefault("LATTER_IS_STATIONARY", "0")
        flags.setdefault("LATTER_IS_WEARABLE", "0")
        flags.setdefault("LATTER_DRV_PMU_AXP2101", "0")
        flags.setdefault("LATTER_DRV_RTC_PCF85063", "0")
        flags.setdefault("LATTER_DRV_IMU_QMI8658", "0")
        flags.setdefault("LATTER_DRV_CODEC_ES8311", "0")
        flags.setdefault("LATTER_DRV_CODEC_ES7210", "0")

    return flags, pins


def parse_latter_core_flags(yaml_text: str) -> dict[str, str]:
    """Extract effective `LATTER_*` defines from typed `latter_core:` YAML."""
    flags, _ = parse_latter_core_block(strip_yaml_comments(yaml_text))
    return flags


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


def parse_latter_core_dict(yaml_text: str) -> dict[str, Any]:
    """Parse typed `latter_core:` YAML (including `power.hibernate_holds` lists) into a Python dict."""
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


def detect_drivers(facts: Mapping[str, Any], *, ignore_explicit: bool = False) -> dict[str, str]:
    """Derive typed HAL driver identifiers (`pmu`, `rtc`, `imu`, `audio_codec`) from hardware facts."""
    explicit = None if ignore_explicit else facts.get("drivers")
    if isinstance(explicit, Mapping):
        return {
            "pmu": str(explicit.get("pmu", "none")),
            "rtc": str(explicit.get("rtc", "none")),
            "imu": str(explicit.get("imu", "none")),
            "audio_codec": str(explicit.get("audio_codec", "none")),
        }
    i2c_devs = facts.get("i2c_devices", [])
    parts = [str(d.get("part", "")).lower() for d in i2c_devs]
    has_pcf85063 = any(
        str(d.get("address", "")).lower() == "0x51"
        and "pcf85063" in str(d.get("part", "")).lower()
        for d in i2c_devs
    )
    has_es8311 = any("es8311" in p for p in parts)
    has_es7210 = any("es7210" in p for p in parts)
    codec = (
        "es8311_es7210"
        if (has_es8311 and has_es7210)
        else ("es8311" if has_es8311 else "none")
    )
    power = facts.get("power")
    pmu_name = power.get("pmu") if isinstance(power, Mapping) else None
    return {
        "pmu": "axp2101" if pmu_name == "AXP2101" else "none",
        "rtc": "pcf85063" if has_pcf85063 else "none",
        "imu": "qmi8658" if any("qmi8658" in p for p in parts) else "none",
        "audio_codec": codec,
    }


def expected_driver_macros(facts: Mapping[str, Any]) -> dict[str, bool]:
    """Return expected `LATTER_DRV_*` boolean presence flags derived from hardware facts (`i2c_devices`/`power`)."""
    hw_drvs = detect_drivers(facts, ignore_explicit=True)
    return {
        "LATTER_DRV_PMU_AXP2101": hw_drvs["pmu"] == "axp2101",
        "LATTER_DRV_RTC_PCF85063": hw_drvs["rtc"] == "pcf85063",
        "LATTER_DRV_IMU_QMI8658": hw_drvs["imu"] == "qmi8658",
        "LATTER_DRV_CODEC_ES8311": hw_drvs["audio_codec"] in {"es8311", "es8311_es7210"},
        "LATTER_DRV_CODEC_ES7210": hw_drvs["audio_codec"] == "es8311_es7210",
    }


def load_board_facts(board_id: str, facts_path: Path | None = None) -> dict[str, Any]:
    """Load one `boards/facts/<board_id>.json` ledger file."""
    path = facts_path if facts_path is not None else (FACTS_DIR / f"{board_id}.json")
    if not path.is_file():
        raise FileNotFoundError(f"{path} not found (write the facts file first: onboarding gate G1)")
    return json.loads(path.read_text(encoding="utf-8"))


def load_all_board_facts() -> dict[str, dict[str, Any]]:
    """Load all `boards/facts/*.json` files (excluding `schema.json`)."""
    facts: dict[str, dict[str, Any]] = {}
    if not FACTS_DIR.is_dir():
        return facts
    for fp in sorted(FACTS_DIR.glob("*.json")):
        if fp.name == "schema.json":
            continue
        facts[fp.stem] = json.loads(fp.read_text(encoding="utf-8"))
    return facts


def device_for_board(board_id: str) -> Path | None:
    """Return the `devices/*.yaml` file including `../boards/<board_id>.yaml`, if any."""
    if not DEVICES_DIR.is_dir():
        return None
    for dev in sorted(DEVICES_DIR.glob("*.yaml")):
        m = BOARD_INCLUDE_RE.search(strip_yaml_comments(read_utf8_cached(os.path.abspath(dev))))
        if m and m.group(1) == board_id:
            return dev
    return None
