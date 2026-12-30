"""Shared constants, comment/string strippers, and YAML include expansion helpers."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from functools import cache
from pathlib import Path
from typing import Final

ROOT: Final[Path] = Path(__file__).resolve().parent.parent.parent

SKIP_DIRS: Final[frozenset[str]] = frozenset(
    {
        ".git",
        "__pycache__",
        ".pytest_cache",
        ".mypy_cache",
        ".ruff_cache",
        ".esphome",
        "node_modules",
        ".venv",
        "venv",
    }
)
TEXT_EXTS: Final[frozenset[str]] = frozenset(
    {".yaml", ".yml", ".h", ".hpp", ".cpp", ".c", ".py", ".json", ".md", ".sh", ".html"}
)

REQUIRED_BOARD_FLAGS: Final[tuple[str, ...]] = (
    "LATTER_SCREEN_W",
    "LATTER_SCREEN_H",
    "LATTER_ROUND_DISPLAY",
    "LATTER_HAS_IMU",
    "LATTER_HAS_BATTERY",
    "LATTER_IS_STATIONARY",
    "LATTER_IS_WEARABLE",
    "LATTER_PANEL_IPS",
    "LATTER_PANEL_PPI",
)

RETIRED_HALF_DUPLEX_RE: Final[re.Pattern[str]] = re.compile(
    r"\b("
    + "kAudio"
    + "FullDuplex|"
    + "USE_I2S_AUDIO_"
    + "FULL_DUPLEX|"
    + "(?:hal_)?route_i2s_"
    + r"to_(?:spk|mic))\b"
)
LOSSY_UI_RE: Final[re.Pattern[str]] = re.compile(
    r"\bit\.(?:image|draw_pixels_at)\s*\(|0x[cC]718\b|0x[eE]79[cC]\b"
)
RAW_IT_DRAW_RE: Final[re.Pattern[str]] = re.compile(
    r"(?<![\w.>])it\.(?:line|rectangle|filled_rectangle|circle|filled_circle|triangle|filled_triangle|print|printf)\s*\("
)
BANNED_TERMS_RE: Final[re.Pattern[str]] = re.compile(r"\b(households?|fleets?)\b", re.IGNORECASE)
DEVICE_SLUG_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:pocket-assistant|wrist-assist|mobile-assistant|remote-assistant|desk-assistant)\b",
    re.IGNORECASE,
)
INCLUDE_RE: Final[re.Pattern[str]] = re.compile(r"!include\s+([^\s#]+)")
CPP_TOKEN_RE: Final[re.Pattern[str]] = re.compile(
    r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*[\s\S]*?\*/|//[^\n]*'
)
STRAPPING_PINS: Final[dict[str, set[int]]] = {
    "ESP32-S3": {0, 3, 45, 46},
    "ESP32-P4": {34, 35, 36, 37, 38},
}
MAX_SUB_PASSES: Final[int] = 4
DEFAULT_CMD_TIMEOUT_S: Final[float] = 180.0


def run_trusted_cmd(
    cmd: list[str],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
    timeout: float | None = DEFAULT_CMD_TIMEOUT_S,
) -> subprocess.CompletedProcess[str]:
    """Execute a trusted verification tool or host compiler command with bounded timeout."""
    resolved_cmd = cmd
    if os.name == "nt" and env and cmd and not os.path.isabs(cmd[0]):
        env_path = next((v for k, v in env.items() if k.lower() == "path"), None)
        if env_path and (exe := shutil.which(cmd[0], path=env_path)):
            resolved_cmd = [exe, *cmd[1:]]
    try:
        return subprocess.run(  # noqa: S603, RUF100
            resolved_cmd,
            cwd=cwd,
            env=env,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        out = (
            exc.stdout.decode("utf-8", errors="replace")
            if isinstance(exc.stdout, bytes)
            else (exc.stdout or "")
        )
        err = (
            exc.stderr.decode("utf-8", errors="replace")
            if isinstance(exc.stderr, bytes)
            else (exc.stderr or "")
        )
        msg = f"Command timed out after {timeout}s: {' '.join(cmd)}"
        err = f"{err}\n{msg}".strip() if err else msg
        return subprocess.CompletedProcess(args=cmd, returncode=124, stdout=out, stderr=err)


def iter_repo_files(base: Path) -> list[Path]:
    """Return sorted regular files under `base`, skipping build/cache directories."""
    if not base.is_dir():
        return []
    files: list[Path] = []
    for cur_root, dirnames, filenames in os.walk(base):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        root_path = Path(cur_root)
        files.extend(root_path / fname for fname in sorted(filenames))
    return files


@cache
def _read_text_resolved(abs_path: str) -> str:
    return Path(abs_path).read_text(encoding="utf-8")


def read_text_cached(path: Path) -> str:
    """Read a UTF-8 file with process-lifetime in-memory caching."""
    return _read_text_resolved(os.path.abspath(path))


@cache
def _strip_cpp_comments_resolved(abs_path: str) -> str:
    return strip_cpp_comments(_read_text_resolved(abs_path))


def strip_cpp_comments_cached(path: Path) -> str:
    """Return comment-stripped C/C++ source for `path` with in-memory caching."""
    return _strip_cpp_comments_resolved(os.path.abspath(path))


@cache
def _strip_cpp_strings_and_comments_resolved(abs_path: str) -> str:
    return strip_cpp_strings_and_comments(_read_text_resolved(abs_path))


def strip_cpp_strings_and_comments_cached(path: Path) -> str:
    """Return string- and comment-masked C/C++ source for `path` with caching."""
    return _strip_cpp_strings_and_comments_resolved(os.path.abspath(path))


@cache
def _strip_yaml_comments_resolved(abs_path: str) -> str:
    return strip_yaml_comments(_read_text_resolved(abs_path))


def strip_yaml_comments_cached(path: Path) -> str:
    """Return comment-stripped YAML for `path` with in-memory caching."""
    return _strip_yaml_comments_resolved(os.path.abspath(path))


def strip_cpp_comments(text: str) -> str:
    """Strip C and C++ comments while preserving newline counts inside block comments."""
    no_block = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", no_block)


def strip_cpp_strings_and_comments(text: str) -> str:
    """Mask C++ comments and single-line string/char literals while preserving exact line count."""

    def _repl(m: re.Match[str]) -> str:
        tok = m.group(0)
        if tok.startswith('"'):
            return '"' + (" " * max(0, len(tok) - 2)) + '"'
        if tok.startswith("'"):
            return "' '"
        if tok.startswith("/*"):
            return "\n" * tok.count("\n")
        return ""

    return CPP_TOKEN_RE.sub(_repl, text)


def strip_yaml_comments(text: str) -> str:
    """Strip full-line and unquoted trailing YAML comments."""
    out: list[str] = []
    for line in text.splitlines():
        if line.lstrip().startswith("#"):
            continue
        if " #" in line and line.count('"') % 2 == 0:
            line = line.split(" #", 1)[0]
        out.append(line)
    return "\n".join(out)


def strip_yaml_comments_keep_lines(text: str) -> str:
    """Strip YAML comments while preserving exact 1-based line numbers."""
    out: list[str] = []
    for line in text.splitlines():
        lstripped = line.lstrip()
        if lstripped.startswith("#") and not re.match(
            r"^#\s*(?:if|ifdef|ifndef|elif|else|endif|define|include)\b", lstripped
        ):
            out.append("")
            continue
        if " #" in line and line.count('"') % 2 == 0 and line.count("'") % 2 == 0:
            line = line.split(" #", 1)[0]
        out.append(line)
    return "\n".join(out)


@cache
def _collect_yaml_include_chain_cached(abs_path: str) -> tuple[Path, ...]:
    root_abs = os.path.abspath(ROOT)
    seen: set[str] = set()

    def _walk(cur_abs: str) -> list[Path]:
        if cur_abs in seen or not os.path.isfile(cur_abs):
            return []
        seen.add(cur_abs)
        text = _read_text_resolved(cur_abs)
        cur_dir = os.path.dirname(cur_abs)
        chain: list[Path] = []
        for raw_line in text.splitlines():
            uncommented = raw_line.split("#", 1)[0]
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
    """Return included YAML files in package merge order (dependencies first, root file last)."""
    if seen is None:
        return list(_collect_yaml_include_chain_cached(os.path.abspath(yaml_path)))
    resolved = Path(os.path.abspath(yaml_path))
    if resolved in seen or not resolved.is_file():
        return []
    seen.add(resolved)
    text = read_text_cached(resolved)
    chain: list[Path] = []
    for raw_line in text.splitlines():
        uncommented = raw_line.split("#", 1)[0]
        if "!include" not in uncommented:
            continue
        for match in INCLUDE_RE.finditer(uncommented):
            rel = match.group(1).strip("'\"")
            inc_path = Path(os.path.normpath(os.path.join(str(resolved.parent), rel)))
            if inc_path.is_file() and ROOT in inc_path.parents:
                chain.extend(collect_yaml_include_chain(inc_path, seen))
    chain.append(resolved)
    return chain


def expand_local_yaml_includes(yaml_path: Path, seen: set[Path] | None = None) -> str:
    """Read a YAML file and recursively append local !include targets for trait verification."""
    if seen is None:
        return "\n".join(read_text_cached(p) for p in reversed(collect_yaml_include_chain(yaml_path)))
    resolved = Path(os.path.abspath(yaml_path))
    if resolved in seen or not resolved.is_file():
        return ""
    seen.add(resolved)
    text = read_text_cached(resolved)
    chunks = [text]
    if "!include" in text:
        for match in INCLUDE_RE.finditer(text):
            rel = match.group(1).strip("'\"")
            inc_path = Path(os.path.normpath(os.path.join(str(resolved.parent), rel)))
            if inc_path.is_file() and ROOT in inc_path.parents:
                chunks.append(expand_local_yaml_includes(inc_path, seen))
    return "\n".join(chunks)


@cache
def _extract_file_subs(abs_path: str) -> tuple[tuple[str, str], ...]:
    items: list[tuple[str, str]] = []
    in_subs = False
    subs_indent = -1
    for raw_line in _read_text_resolved(abs_path).splitlines():
        code = (
            raw_line.split(" #", 1)[0]
            if " #" in raw_line and raw_line.count('"') % 2 == 0
            else raw_line
        )
        if code.lstrip().startswith("#") or not code.strip():
            continue
        indent = len(code) - len(code.lstrip(" "))
        if not in_subs:
            if "substitutions" in code:
                m_hdr = re.match(r"^(\s*)substitutions\s*:\s*$", code.rstrip())
                if m_hdr:
                    in_subs = True
                    subs_indent = len(m_hdr.group(1))
            continue
        if indent <= subs_indent:
            in_subs = False
        else:
            m_kv = re.match(r"^\s*([A-Za-z0-9_]+)\s*:\s*(.+?)\s*$", code.rstrip())
            if m_kv:
                items.append((m_kv.group(1), m_kv.group(2).strip().strip('"').strip("'")))
    return tuple(items)


def extract_substitutions(chain: list[Path]) -> dict[str, str]:
    """Extract merged ESPHome substitutions across an include chain (later files override defaults)."""
    subs: dict[str, str] = {}
    for yf in chain:
        for k, v in _extract_file_subs(os.path.abspath(yf)):
            subs[k] = v
    return subs


def resolve_substitutions(value: str, subs: dict[str, str]) -> str:
    """Resolve nested `${var}` ESPHome substitutions up to 4 levels."""

    def _repl(m: re.Match[str]) -> str:
        return subs.get(m.group(1), m.group(0))

    out = value
    for _ in range(MAX_SUB_PASSES):
        nxt = re.sub(r"\$\{([A-Za-z0-9_]+)\}", _repl, out)
        if nxt == out:
            break
        out = nxt
    return out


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
    """Parse comment-stripped `latter_core:` YAML into LATTER_* flags and referenced GPIO numbers."""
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
    """Extract effective LATTER_* defines from typed `latter_core:` YAML."""
    flags, _ = parse_latter_core_block(strip_yaml_comments(yaml_text))
    return flags
