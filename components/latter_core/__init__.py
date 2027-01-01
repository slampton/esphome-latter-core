"""Latter Core component: validated board schema, HAL drivers, native runtime & Protocol v1."""

from __future__ import annotations

import logging
import re
from pathlib import Path
from typing import Any

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_HEIGHT, CONF_ID, CONF_PIN, CONF_WIDTH, Framework
from esphome.core import CORE, CoroPriority, coroutine_with_priority

_LOGGER = logging.getLogger(__name__)

CODEOWNERS = ["@slampton"]
DEPENDENCIES = ["esp32"]

CONF_BOARD_ID = "board_id"
CONF_BLE_MINOR = "ble_minor"
CONF_CHIP = "chip"
CONF_PSRAM_MB = "psram_mb"
CONF_DISPLAY = "display"
CONF_BACKLIGHT = "backlight"
CONF_POWER = "power"
CONF_AUDIO = "audio"
CONF_CAPABILITIES = "capabilities"
CONF_DRIVERS = "drivers"
CONF_DIAGNOSTICS = "diagnostics"

# Display keys
CONF_PPI = "ppi"
CONF_ROUND = "round"
CONF_IPS = "ips"
CONF_DCS_SLEEP = "dcs_sleep"
CONF_DC_PIN = "dc_pin"
CONF_CORNER_R = "corner_r"
CONF_VIEW_SCALE = "view_scale"
CONF_DSI_IRAM_SAFE = "dsi_iram_safe"
CONF_BRI_GAMMA_X100 = "bri_gamma_x100"
CONF_BRI_DCS_MIN = "bri_dcs_min"
CONF_BRI_DCS_MAX = "bri_dcs_max"
CONF_TOUCH_INT_PIN = "touch_int_pin"
CONF_TOUCH_RST_PIN = "touch_rst_pin"

# Backlight keys
CONF_EN_PIN = "en_pin"
CONF_EN_INVERTED = "en_inverted"
CONF_INVERTED = "inverted"
CONF_CUSTOM = "custom"
CONF_PWM_HZ = "pwm_hz"
CONF_PWM_BITS = "pwm_bits"
CONF_DUTY_MIN_PM = "duty_min_pm"
CONF_DUTY_MAX_PM = "duty_max_pm"
CONF_SUBFLOOR_TOE_PCT = "subfloor_toe_pct"
CONF_SUBFLOOR_MIN_Q8 = "subfloor_min_q8"

# Power keys
CONF_BATTERY_MAH = "battery_mah"
CONF_PWR_KEY_PIN = "pwr_key_pin"
CONF_PWR_KEY_ACTIVE_HIGH = "pwr_key_active_high"
CONF_PWR_KEY_DEEP_SLEEP_WAKE = "pwr_key_deep_sleep_wake"
CONF_ACTION_BTN_PIN = "action_btn_pin"
CONF_IMU_INT1_PIN = "imu_int1_pin"
CONF_C6_RESET_PIN = "c6_reset_pin"
CONF_PMU_TS_DISABLE = "pmu_ts_disable"
CONF_PMU_DCDC_KEEP_MASK = "pmu_dcdc_keep_mask"
CONF_PMU_LDO_KEEP_MASK = "pmu_ldo_keep_mask"
CONF_HIBERNATE_HOLDS = "hibernate_holds"
CONF_LEVEL = "level"

# Audio keys
CONF_OUT_RATE = "out_rate"
CONF_OUT_CHANNELS = "out_channels"
CONF_OUT_BITS = "out_bits"
CONF_IN_RATE = "in_rate"
CONF_DAC_VOL_MIN = "dac_vol_min"
CONF_DAC_VOL_MAX = "dac_vol_max"
CONF_AEC = "aec"

# Capability keys
CONF_IMU = "imu"
CONF_BATTERY = "battery"
CONF_RTC = "rtc"
CONF_STATIONARY = "stationary"
CONF_WEARABLE = "wearable"
CONF_GAMES = "games"
CONF_VIDEO_STREAM = "video_stream"
CONF_VIDEO_MAX_DIM = "video_max_dim"
CONF_HW_JPEG = "hw_jpeg"

# Typed HAL driver-selection keys
CONF_PMU = "pmu"
CONF_AUDIO_CODEC = "audio_codec"

# Diagnostics keys
CONF_NVS_GUARD = "nvs_guard"
CONF_TWDT_BREADCRUMB = "twdt_breadcrumb"

_BOARD_ID_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,47}$")
_VALID_CHIPS = ("esp32p4", "esp32s3")

# Top-level ::latter_core namespace (never esphome::latter_core) to avoid ambiguity under `using namespace esphome;`.
latter_core_ns = cg.global_ns.namespace("latter_core")
LatterRuntime = latter_core_ns.class_("LatterRuntime", cg.Component)


def _validate_board_id(value: Any) -> str:
    s = cv.string_strict(value).strip()
    if not _BOARD_ID_RE.fullmatch(s):
        raise cv.Invalid(
            f"board_id must match ^[a-z0-9][a-z0-9_-]{{0,47}}$ (got {value!r})"
        )
    return s


_GPIO_NUM = cv.int_range(min=0, max=63)

_HIBERNATE_HOLD_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_PIN): _GPIO_NUM,
        cv.Required(CONF_LEVEL): cv.one_of(0, 1, int=True),
    }
)

_DISPLAY_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_WIDTH, default=0): cv.int_range(min=0, max=2048),
        cv.Optional(CONF_HEIGHT, default=0): cv.int_range(min=0, max=2048),
        cv.Optional(CONF_PPI, default=0): cv.int_range(min=0, max=1000),
        cv.Optional(CONF_ROUND, default=False): cv.boolean,
        cv.Optional(CONF_IPS, default=False): cv.boolean,
        cv.Optional(CONF_DCS_SLEEP, default=False): cv.boolean,
        cv.Optional(CONF_DC_PIN): _GPIO_NUM,
        cv.Optional(CONF_CORNER_R): cv.int_range(min=0, max=256),
        cv.Optional(CONF_VIEW_SCALE): cv.float_range(min=0.75, max=2.0),
        cv.Optional(CONF_DSI_IRAM_SAFE, default=False): cv.boolean,
        cv.Optional(CONF_BRI_GAMMA_X100): cv.int_range(min=50, max=400),
        cv.Optional(CONF_BRI_DCS_MIN): cv.int_range(min=0, max=255),
        cv.Optional(CONF_BRI_DCS_MAX): cv.int_range(min=1, max=255),
        cv.Optional(CONF_TOUCH_INT_PIN): _GPIO_NUM,
        cv.Optional(CONF_TOUCH_RST_PIN): _GPIO_NUM,
    }
)

_BACKLIGHT_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_PIN): _GPIO_NUM,
        cv.Optional(CONF_EN_PIN): _GPIO_NUM,
        cv.Optional(CONF_EN_INVERTED, default=False): cv.boolean,
        cv.Optional(CONF_INVERTED, default=False): cv.boolean,
        cv.Optional(CONF_CUSTOM, default=False): cv.boolean,
        cv.Optional(CONF_PWM_HZ): cv.int_range(min=100, max=40000),
        cv.Optional(CONF_PWM_BITS): cv.int_range(min=8, max=13),
        cv.Optional(CONF_DUTY_MIN_PM): cv.int_range(min=0, max=1000),
        cv.Optional(CONF_DUTY_MAX_PM): cv.int_range(min=1, max=1000),
        cv.Optional(CONF_SUBFLOOR_TOE_PCT): cv.int_range(min=0, max=50),
        cv.Optional(CONF_SUBFLOOR_MIN_Q8): cv.int_range(min=1, max=255),
    }
)

_POWER_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_BATTERY_MAH): cv.int_range(min=0, max=20000),
        cv.Optional(CONF_PWR_KEY_PIN): _GPIO_NUM,
        cv.Optional(CONF_PWR_KEY_ACTIVE_HIGH, default=True): cv.boolean,
        cv.Optional(CONF_PWR_KEY_DEEP_SLEEP_WAKE, default=False): cv.boolean,
        cv.Optional(CONF_ACTION_BTN_PIN): _GPIO_NUM,
        cv.Optional(CONF_IMU_INT1_PIN): _GPIO_NUM,
        cv.Optional(CONF_C6_RESET_PIN): _GPIO_NUM,
        cv.Optional(CONF_PMU_TS_DISABLE, default=False): cv.boolean,
        cv.Optional(CONF_PMU_DCDC_KEEP_MASK): cv.int_range(min=0, max=0xFF),
        cv.Optional(CONF_PMU_LDO_KEEP_MASK): cv.int_range(min=0, max=0xFFF),
        cv.Optional(CONF_HIBERNATE_HOLDS, default=[]): cv.All(
            cv.ensure_list(_HIBERNATE_HOLD_SCHEMA), cv.Length(max=12)
        ),
    }
)

_AUDIO_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_OUT_RATE, default=48000): cv.int_range(min=8000, max=96000),
        cv.Optional(CONF_OUT_CHANNELS, default=1): cv.int_range(min=1, max=2),
        cv.Optional(CONF_OUT_BITS, default=16): cv.one_of(16, 24, 32, int=True),
        cv.Optional(CONF_IN_RATE, default=16000): cv.int_range(min=8000, max=48000),
        cv.Optional(CONF_DAC_VOL_MIN, default=0.48): cv.float_range(min=0.05, max=0.70),
        cv.Optional(CONF_DAC_VOL_MAX, default=0.80): cv.float_range(min=0.40, max=0.85),
        cv.Optional(CONF_AEC): cv.boolean,
    }
)


def _validate_video_max_dim(value: Any) -> int:
    dim = int(cv.int_range(min=256, max=1280)(value))
    if dim % 16 != 0:
        raise cv.Invalid(
            f"capabilities.video_max_dim must be a multiple of 16 (got {dim})"
        )
    return dim


_CAPABILITIES_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_IMU, default=False): cv.boolean,
        cv.Optional(CONF_BATTERY, default=False): cv.boolean,
        cv.Optional(CONF_RTC, default=False): cv.boolean,
        cv.Optional(CONF_STATIONARY, default=False): cv.boolean,
        cv.Optional(CONF_WEARABLE, default=False): cv.boolean,
        cv.Optional(CONF_GAMES, default=True): cv.boolean,
        cv.Optional(CONF_VIDEO_STREAM, default=True): cv.boolean,
        cv.Optional(CONF_VIDEO_MAX_DIM): _validate_video_max_dim,
        cv.Optional(CONF_HW_JPEG): cv.boolean,
    }
)

_DRIVERS_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_PMU, default="none"): cv.one_of("none", "axp2101", lower=True),
        cv.Optional(CONF_RTC, default="none"): cv.one_of("none", "pcf85063", lower=True),
        cv.Optional(CONF_IMU, default="none"): cv.one_of("none", "qmi8658", lower=True),
        cv.Optional(CONF_AUDIO_CODEC, default="none"): cv.one_of(
            "none", "es8311", "es8311_es7210", lower=True
        ),
    }
)

_DIAGNOSTICS_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_NVS_GUARD, default=True): cv.boolean,
        cv.Optional(CONF_TWDT_BREADCRUMB, default=True): cv.boolean,
    }
)


def compute_auto_font_sizes(
    width: int,
    height: int,
    ppi: int,
    *,
    view_scale_pct: int = 0,
    is_stationary: bool = False,
    is_round: bool = False,
) -> dict[str, int]:
    """Single-source deterministic integer 10-font ramp (emitted into latter_board_config.h & YAML)."""
    eff_w = width if width > 120 else 466
    eff_h = height if height > 120 else 466
    eff_ppi = ppi if ppi > 50 else 266
    if view_scale_pct > 0:
        eff_vs = max(75, min(200, int(view_scale_pct)))
    else:
        eff_vs = 145 if is_stationary else 100
    s_min = 900 if (is_stationary or eff_vs >= 120) else 760
    min_dim = min(eff_w, eff_h)
    vp_floor = (min_dim * 1000 + 260) // 520 if is_stationary else 0
    s = max(s_min, vp_floor, (eff_ppi * eff_vs * 10 + 133) // 266)

    def _dp(v: int) -> int:
        return (v * s + 500) // 1000

    def _mm_ceil(mm_x10: int) -> int:
        return (mm_x10 * eff_ppi + 253) // 254

    micro = max(12, (165 * eff_ppi + 2539) // 2540, _dp(14))
    small = max(15, _mm_ceil(20), _dp(21))
    btn_bold = max(small + 1, min(_dp(25), (eff_w * 71) // 1000))
    glanceable = eff_vs >= 120
    date_dp = 31 if glanceable else 28
    raw_date_dp = _dp(date_dp)
    raw_date_h = (eff_h * 56) // 1000 if glanceable else 0
    raw_date = max(raw_date_dp, raw_date_h)
    date_w_pm = 85 if glanceable else 78
    date = max(btn_bold + 1, min(raw_date, (eff_w * date_w_pm + 20) // 1000))
    chrono = max(date + 4, min(_dp(38), (eff_w * 108) // 1000))

    time_dp = 96 if glanceable else 76
    raw_time_dp = _dp(time_dp)
    raw_time_h = (eff_h * 188) // 1000 if glanceable else 0
    raw_time = max(raw_time_dp, raw_time_h)
    clock_w_pm = 250 if glanceable else (172 if is_round else 190)
    clock_h_pm = 195 if glanceable else 190
    cap_time = min((eff_w * clock_w_pm + 200) // 1000, (eff_h * clock_h_pm) // 1000)
    time_px = max(chrono + 10, min(raw_time, cap_time))

    amb_t_w_pm = 240 if is_round else 290
    ambient_time = max(time_px + 10, min((eff_w * amb_t_w_pm) // 1000, (eff_h * 275) // 1000))
    amb_d_t_pm = 310 if glanceable else 370
    ambient_date = max(
        date + 4,
        min((ambient_time * amb_d_t_pm) // 1000, (eff_w * 105) // 1000, (eff_h * 100) // 1000),
    )
    raw_home_w = (date * 118 + 50) // 100
    cap_home_w = (eff_w * 96) // 1000
    home_weather = max(date + 2, min(raw_home_w, cap_home_w, ambient_date))
    return {
        "font_time": time_px,
        "font_chrono_time": chrono,
        "font_date": date,
        "font_btn_bold": btn_bold,
        "font_small": small,
        "font_micro": micro,
        "font_games_title": chrono,
        "font_ambient_time": ambient_time,
        "font_ambient_date": ambient_date,
        "font_home_weather": home_weather,
    }


def _auto_fonts_for_config(config: dict[str, Any]) -> dict[str, int]:
    caps = config.get(CONF_CAPABILITIES) or {}
    disp = config.get(CONF_DISPLAY) or {}
    vs_pct = (
        round(float(disp[CONF_VIEW_SCALE]) * 100.0)
        if CONF_VIEW_SCALE in disp
        else (145 if bool(caps.get(CONF_STATIONARY, False)) else 100)
    )
    return compute_auto_font_sizes(
        int(disp.get(CONF_WIDTH, 466)),
        int(disp.get(CONF_HEIGHT, 466)),
        int(disp.get(CONF_PPI, 266)),
        view_scale_pct=vs_pct,
        is_stationary=bool(caps.get(CONF_STATIONARY, False)),
        is_round=bool(disp.get(CONF_ROUND, False)),
    )


def _sync_audio_dac_volume_bounds(
    config: dict[str, Any], full_cfg: dict[str, Any]
) -> None:
    audio = config.get(CONF_AUDIO) or {}
    dac_min = float(audio.get(CONF_DAC_VOL_MIN, 0.48))
    dac_max = float(audio.get(CONF_DAC_VOL_MAX, 0.80))
    for mp_entry in full_cfg.get("media_player") or ():
        if not isinstance(mp_entry, dict):
            continue
        if str(mp_entry.get(CONF_ID, "")) in (
            "latter_media_player",
            "latter_sound_player",
        ):
            mp_entry["volume_min"] = dac_min
            mp_entry["volume_max"] = dac_max


def _validate_esp32_variant_and_wake(config: dict[str, Any]) -> None:
    from esphome.components import esp32
    from esphome.components.esp32.const import VARIANT_ESP32P4, VARIANT_ESP32S3

    variant = esp32.get_esp32_variant()
    expected_chip = {
        VARIANT_ESP32P4: "esp32p4",
        VARIANT_ESP32S3: "esp32s3",
    }.get(variant)
    cfg_chip = str(config.get(CONF_CHIP, "")).lower()
    if cfg_chip and cfg_chip != expected_chip:
        if expected_chip is not None:
            raise cv.Invalid(
                f"latter_core.chip={cfg_chip!r} does not match esp32 variant "
                f"{variant!r} (expected {expected_chip!r})",
                path=[CONF_CHIP],
            )
        raise cv.Invalid(
            f"latter_core.chip={cfg_chip!r} does not match esp32 variant {variant!r}",
            path=[CONF_CHIP],
        )

    power = config.get(CONF_POWER) or {}
    if power.get(CONF_PWR_KEY_DEEP_SLEEP_WAKE, False) and CONF_PWR_KEY_PIN in power:
        wake_pin = int(power[CONF_PWR_KEY_PIN])
        eff_chip = cfg_chip or expected_chip or "esp32s3"
        max_wake_pin = 15 if eff_chip == "esp32p4" else 21
        if not (0 <= wake_pin <= max_wake_pin):
            raise cv.Invalid(
                f"power.pwr_key_pin={wake_pin} is not deep-sleep wake-capable on "
                f"{eff_chip} (valid LP/RTC GPIO range: 0..{max_wake_pin})",
                path=[CONF_POWER, CONF_PWR_KEY_PIN],
            )


def _final_validate_latter_core(config: dict[str, Any]) -> dict[str, Any]:
    _validate_esp32_variant_and_wake(config)
    full_cfg = fv.full_config.get(None) or CORE.config or {}
    caps = config.get(CONF_CAPABILITIES) or {}
    if not bool(caps.get(CONF_GAMES, True)):
        for cfg_target in (full_cfg, CORE.config):
            if not isinstance(cfg_target, dict):
                continue
            audio_files = cfg_target.get("audio_file")
            if isinstance(audio_files, list):
                audio_files[:] = [
                    af
                    for af in audio_files
                    if not (
                        isinstance(af, dict)
                        and str(af.get(CONF_ID, "")).startswith("sound_sfx_")
                    )
                ]
    _sync_audio_dac_volume_bounds(config, full_cfg)
    auto_fonts = _auto_fonts_for_config(config)
    for font_entry in full_cfg.get("font") or ():
        if not isinstance(font_entry, dict):
            continue
        fid = str(font_entry.get(CONF_ID, ""))
        if fid in auto_fonts and int(font_entry.get("size", 0)) == 1:
            font_entry["size"] = auto_fonts[fid]
    for disp_entry in full_cfg.get("display") or ():
        if isinstance(disp_entry, dict) and int(disp_entry.get("rotation", 0) or 0) != 0:
            _LOGGER.warning(
                "latter_core: display '%s' uses software rotation=%s; "
                "ui_esphome_display.h disables the direct RGB565 framebuffer fast path when rotation != 0. "
                "Prefer hardware panel MADCTL/swap_xy/mirror_x/mirror_y for full frame rate.",
                disp_entry.get(CONF_ID, "?"),
                disp_entry.get("rotation"),
            )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate_latter_core


def _validate_latter_core(config: dict[str, Any]) -> dict[str, Any]:
    caps = dict(config.get(CONF_CAPABILITIES) or {})
    disp = dict(config.get(CONF_DISPLAY) or {})
    power = dict(config.get(CONF_POWER) or {})
    bl = dict(config.get(CONF_BACKLIGHT) or {})

    for key in (CONF_WIDTH, CONF_HEIGHT, CONF_PPI):
        if int(disp.get(key, 0)) <= 0:
            raise cv.Invalid(
                f"display.{key} must be > 0",
                path=[CONF_DISPLAY, key],
            )

    if caps.get(CONF_BATTERY, False):
        mah = power.get(CONF_BATTERY_MAH)
        if mah is None or not (100 <= int(mah) <= 20000):
            raise cv.Invalid(
                "power.battery_mah (100..20000) is required when capabilities.battery is true",
                path=[CONF_POWER, CONF_BATTERY_MAH],
            )

    if power.get(CONF_PWR_KEY_DEEP_SLEEP_WAKE, False):
        if CONF_PWR_KEY_PIN not in power:
            raise cv.Invalid(
                "power.pwr_key_pin is required when power.pwr_key_deep_sleep_wake is true",
                path=[CONF_POWER, CONF_PWR_KEY_PIN],
            )
        wake_pin = int(power[CONF_PWR_KEY_PIN])
        chip = str(config.get(CONF_CHIP, "")).lower()
        max_wake_pin = 15 if chip == "esp32p4" else 21
        if not (0 <= wake_pin <= max_wake_pin):
            raise cv.Invalid(
                f"power.pwr_key_pin={wake_pin} is not deep-sleep wake-capable on "
                f"{chip or 'esp32s3'} (valid LP/RTC GPIO range: 0..{max_wake_pin})",
                path=[CONF_POWER, CONF_PWR_KEY_PIN],
            )

    if int(disp.get(CONF_BRI_DCS_MIN, 2)) >= int(disp.get(CONF_BRI_DCS_MAX, 255)):
        raise cv.Invalid(
            "display.bri_dcs_min must be strictly less than display.bri_dcs_max",
            path=[CONF_DISPLAY, CONF_BRI_DCS_MIN],
        )

    if (
        CONF_DUTY_MIN_PM in bl
        and CONF_DUTY_MAX_PM in bl
        and bl[CONF_DUTY_MIN_PM] >= bl[CONF_DUTY_MAX_PM]
    ):
        raise cv.Invalid(
            "backlight.duty_min_pm must be strictly less than backlight.duty_max_pm",
            path=[CONF_BACKLIGHT, CONF_DUTY_MIN_PM],
        )

    audio = dict(config.get(CONF_AUDIO) or {})
    if float(audio.get(CONF_DAC_VOL_MIN, 0.48)) >= float(audio.get(CONF_DAC_VOL_MAX, 0.80)):
        raise cv.Invalid(
            "audio.dac_vol_min must be strictly less than audio.dac_vol_max",
            path=[CONF_AUDIO, CONF_DAC_VOL_MIN],
        )

    config[CONF_CAPABILITIES] = caps
    return config


def _consume_latter_sockets(config: dict[str, Any]) -> dict[str, Any]:
    """Reserve TCP sockets for live MJPEG camera streaming and full-duplex intercom WebSocket."""
    from esphome.components import socket

    caps = config[CONF_CAPABILITIES]
    if bool(caps.get(CONF_VIDEO_STREAM, True)):
        socket.consume_sockets(1, "latter_video")(config)
    socket.consume_sockets(1, "latter_intercom")(config)
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(LatterRuntime),
            cv.Required(CONF_BOARD_ID): _validate_board_id,
            cv.Optional(CONF_BLE_MINOR, default=1): cv.int_range(min=0, max=65535),
            cv.Optional(CONF_CHIP): cv.one_of(*_VALID_CHIPS, lower=True),
            cv.Optional(CONF_PSRAM_MB): cv.int_range(min=0, max=64),
            cv.Optional(CONF_DISPLAY, default={}): _DISPLAY_SCHEMA,
            cv.Optional(CONF_BACKLIGHT, default={}): _BACKLIGHT_SCHEMA,
            cv.Optional(CONF_POWER, default={}): _POWER_SCHEMA,
            cv.Optional(CONF_AUDIO, default={}): _AUDIO_SCHEMA,
            cv.Optional(CONF_CAPABILITIES, default={}): _CAPABILITIES_SCHEMA,
            cv.Optional(CONF_DRIVERS, default={}): _DRIVERS_SCHEMA,
            cv.Optional(CONF_DIAGNOSTICS, default={}): _DIAGNOSTICS_SCHEMA,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
    cv.only_with_framework(Framework.ESP_IDF),
    _validate_latter_core,
    _consume_latter_sockets,
)

STAGED_HEADERS: tuple[str, ...] = (
    "latter_prof.h",
    "latter_traits.h",
    "hal_manifest.h",
    "latter_touch_types.h",
    "latter_runtime_iface.h",
    "hal/touch_driver.h",
    "hal/audio_codec.h",
    "hal/battery_pmu.h",
    "hal/rtc_driver.h",
    "hal/imu_driver.h",
    "hal/power_sleep.h",
    "hal/hal_registry.h",
    "latter_protocol.h",
    "latter_tlv.h",
    "latter_prefs_codec.h",
    "latter_json.h",
    "latter_rpc.h",
    "audio_router.h",
    "state/state_common.h",
    "state/state_tile_grid.h",
    "state/state_prefs.h",
    "state/state_shortcuts.h",
    "state/state_nav.h",
    "state/state_media.h",
    "state/state_areas.h",
    "state/state_weather_cal.h",
    "state/state_time_alarms.h",
    "state/state_alerts_intercom.h",
    "state/device_runtime_state.h",
    "state/state_nvs_snapshot.h",
    "hal_imu_qmi8658.h",
    "hal_battery.h",
    "hal_panel_power.h",
    "hal_display_lifecycle.h",
    "hal_radio_policy.h",
    "hal_sleep_pm.h",
    "hal_touch.h",
    "hal_link_report.h",
    "hal_video_stream.h",
    "hal_intercom_audio.h",
    "esphome_bridge.h",
    "latter_actions.h",
)

# Minimal DAG roots emitted into generated main.cpp for slimmed YAML hooks.
GLOBAL_YAML_INCLUDES: tuple[str, ...] = (
    "esphome_bridge.h",
    "latter_runtime_iface.h",
    "latter_actions.h",
    "state/state_nvs_snapshot.h",
    "audio_router.h",
    "hal_battery.h",
    "hal_imu_qmi8658.h",
    "hal_link_report.h",
    "hal_touch.h",
    "hal_video_stream.h",
    "hal_intercom_audio.h",
)

_SENDSPIN_QUIET_CMAKE = """\
function(_latter_quiet_sendspin_logs)
  if(COMMAND idf_build_get_property)
    idf_build_get_property(_latter_build_comps BUILD_COMPONENTS)
    if("sendspin__sendspin-cpp" IN_LIST _latter_build_comps)
      idf_component_get_property(_latter_ss_lib sendspin__sendspin-cpp COMPONENT_LIB)
      if(_latter_ss_lib AND TARGET ${_latter_ss_lib})
        get_target_property(_latter_ss_defs ${_latter_ss_lib} COMPILE_DEFINITIONS)
        if(_latter_ss_defs)
          list(FILTER _latter_ss_defs EXCLUDE REGEX "^LOG_LOCAL_LEVEL=")
          list(APPEND _latter_ss_defs "LOG_LOCAL_LEVEL=ESP_LOG_WARN")
          set_target_properties(${_latter_ss_lib} PROPERTIES COMPILE_DEFINITIONS "${_latter_ss_defs}")
        else()
          target_compile_definitions(${_latter_ss_lib} PRIVATE LOG_LOCAL_LEVEL=ESP_LOG_WARN)
        endif()
      endif()
    endif()
  endif()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _latter_quiet_sendspin_logs)"""


AUTO_LOAD = ["latter_ui"]


def _copy_if_changed(src_file: Path, dst_file: Path) -> None:
    """Copy header bytes only when changed to avoid busting Ninja/CCache mtimes."""
    src_bytes = src_file.read_bytes()
    if dst_file.is_file() and dst_file.read_bytes() == src_bytes:
        return
    dst_file.parent.mkdir(parents=True, exist_ok=True)
    dst_file.write_bytes(src_bytes)


def _write_if_changed(dst_file: Path, content: str) -> None:
    raw = content.encode("utf-8")
    if dst_file.is_file() and dst_file.read_bytes() == raw:
        return
    dst_file.parent.mkdir(parents=True, exist_ok=True)
    dst_file.write_bytes(raw)


def _add_bool_define(name: str, value: bool) -> None:
    cg.add_define(name, 1 if value else 0)


def _emit_board_defines(config: dict[str, Any]) -> None:
    """Emit validated LATTER_* board capability/pin macros into esphome/core/defines.h."""
    disp = config[CONF_DISPLAY]
    bl = config[CONF_BACKLIGHT]
    power = config[CONF_POWER]
    audio = config[CONF_AUDIO]
    caps = config[CONF_CAPABILITIES]
    drivers = config[CONF_DRIVERS]
    diag = config[CONF_DIAGNOSTICS]

    cg.add_define("LATTER_BOARD_ID", config[CONF_BOARD_ID])
    cg.add_define("LATTER_BLE_MINOR", int(config[CONF_BLE_MINOR]))

    if CONF_CHIP in config:
        chip = config[CONF_CHIP]
        _add_bool_define("LATTER_CHIP_P4", chip == "esp32p4")
        _add_bool_define("LATTER_SOC_S3", chip == "esp32s3")
    if CONF_PSRAM_MB in config:
        cg.add_define("LATTER_PSRAM_MB", int(config[CONF_PSRAM_MB]))

    # Display traits
    cg.add_define("LATTER_SCREEN_W", int(disp[CONF_WIDTH]))
    cg.add_define("LATTER_SCREEN_H", int(disp[CONF_HEIGHT]))
    cg.add_define("LATTER_PANEL_PPI", int(disp[CONF_PPI]))
    _add_bool_define("LATTER_ROUND_DISPLAY", bool(disp[CONF_ROUND]))
    _add_bool_define("LATTER_PANEL_IPS", bool(disp[CONF_IPS]))
    if disp[CONF_DCS_SLEEP]:
        cg.add_define("LATTER_PANEL_DCS_SLEEP", 1)
    if CONF_DC_PIN in disp:
        cg.add_define("LATTER_DISPLAY_DC_PIN", int(disp[CONF_DC_PIN]))
    if CONF_CORNER_R in disp:
        cg.add_define("LATTER_CORNER_R", int(disp[CONF_CORNER_R]))
    if CONF_VIEW_SCALE in disp:
        cg.add_define("LATTER_VIEW_SCALE_PCT", round(float(disp[CONF_VIEW_SCALE]) * 100.0))
    else:
        cg.add_define("LATTER_VIEW_SCALE_PCT", 145 if bool(caps[CONF_STATIONARY]) else 100)
    if disp[CONF_DSI_IRAM_SAFE]:
        cg.add_define("LATTER_DSI_IRAM_SAFE", 1)
    if CONF_BRI_GAMMA_X100 in disp:
        cg.add_define("LATTER_BRI_GAMMA_X100", int(disp[CONF_BRI_GAMMA_X100]))
    if CONF_BRI_DCS_MIN in disp:
        cg.add_define("LATTER_BRI_DCS_MIN", int(disp[CONF_BRI_DCS_MIN]))
    if CONF_BRI_DCS_MAX in disp:
        cg.add_define("LATTER_BRI_DCS_MAX", int(disp[CONF_BRI_DCS_MAX]))
    if CONF_TOUCH_INT_PIN in disp:
        cg.add_define("LATTER_TOUCH_INT_PIN", int(disp[CONF_TOUCH_INT_PIN]))
    if CONF_TOUCH_RST_PIN in disp:
        cg.add_define("LATTER_TOUCH_RST_PIN", int(disp[CONF_TOUCH_RST_PIN]))

    # Backlight traits
    if CONF_PIN in bl:
        cg.add_define("LATTER_BACKLIGHT_PIN", int(bl[CONF_PIN]))
    if CONF_EN_PIN in bl:
        cg.add_define("LATTER_BACKLIGHT_EN_PIN", int(bl[CONF_EN_PIN]))
    if bl[CONF_EN_INVERTED]:
        cg.add_define("LATTER_BACKLIGHT_EN_INVERTED", 1)
    if bl[CONF_INVERTED]:
        cg.add_define("LATTER_BACKLIGHT_INVERTED", 1)
    if bl[CONF_CUSTOM]:
        cg.add_define("LATTER_BACKLIGHT_CUSTOM", 1)
    if CONF_PWM_HZ in bl:
        cg.add_define("LATTER_BACKLIGHT_PWM_HZ", int(bl[CONF_PWM_HZ]))
    if CONF_PWM_BITS in bl:
        cg.add_define("LATTER_BACKLIGHT_PWM_BITS", int(bl[CONF_PWM_BITS]))
    if CONF_DUTY_MIN_PM in bl:
        cg.add_define("LATTER_BACKLIGHT_DUTY_MIN_PM", int(bl[CONF_DUTY_MIN_PM]))
    if CONF_DUTY_MAX_PM in bl:
        cg.add_define("LATTER_BACKLIGHT_DUTY_MAX_PM", int(bl[CONF_DUTY_MAX_PM]))
    if CONF_SUBFLOOR_TOE_PCT in bl:
        cg.add_define(
            "LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT", int(bl[CONF_SUBFLOOR_TOE_PCT])
        )
    if CONF_SUBFLOOR_MIN_Q8 in bl:
        cg.add_define("LATTER_BACKLIGHT_SUBFLOOR_MIN_Q8", int(bl[CONF_SUBFLOOR_MIN_Q8]))

    # Power & wake-pin traits
    if CONF_BATTERY_MAH in power:
        cg.add_define("LATTER_BATTERY_MAH", int(power[CONF_BATTERY_MAH]))
    if CONF_PWR_KEY_PIN in power:
        cg.add_define("LATTER_PWR_KEY_PIN", int(power[CONF_PWR_KEY_PIN]))
    _add_bool_define("LATTER_PWR_KEY_ACTIVE_HIGH", bool(power[CONF_PWR_KEY_ACTIVE_HIGH]))
    _add_bool_define(
        "LATTER_PWR_KEY_DEEP_SLEEP_WAKE", bool(power[CONF_PWR_KEY_DEEP_SLEEP_WAKE])
    )
    if CONF_ACTION_BTN_PIN in power:
        cg.add_define("LATTER_ACTION_BTN_PIN", int(power[CONF_ACTION_BTN_PIN]))
    if CONF_IMU_INT1_PIN in power:
        cg.add_define("LATTER_IMU_INT1_PIN", int(power[CONF_IMU_INT1_PIN]))
    if CONF_C6_RESET_PIN in power:
        cg.add_define("LATTER_C6_RESET_PIN", int(power[CONF_C6_RESET_PIN]))
    _add_bool_define("LATTER_PMU_TS_DISABLE", bool(power[CONF_PMU_TS_DISABLE]))
    if CONF_PMU_DCDC_KEEP_MASK in power:
        cg.add_define("LATTER_PMU_DCDC_KEEP_MASK", int(power[CONF_PMU_DCDC_KEEP_MASK]))
    if CONF_PMU_LDO_KEEP_MASK in power:
        cg.add_define("LATTER_PMU_LDO_KEEP_MASK", int(power[CONF_PMU_LDO_KEEP_MASK]))

    # Audio traits
    cg.add_define("LATTER_AUDIO_OUT_RATE", int(audio[CONF_OUT_RATE]))
    cg.add_define("LATTER_AUDIO_OUT_CH", int(audio[CONF_OUT_CHANNELS]))
    cg.add_define("LATTER_AUDIO_OUT_BITS", int(audio[CONF_OUT_BITS]))
    cg.add_define("LATTER_AUDIO_IN_RATE", int(audio[CONF_IN_RATE]))
    cg.add_define(
        "LATTER_AUDIO_DAC_VOL_MIN_PM",
        round(float(audio[CONF_DAC_VOL_MIN]) * 1000.0),
    )
    cg.add_define(
        "LATTER_AUDIO_DAC_VOL_MAX_PM",
        round(float(audio[CONF_DAC_VOL_MAX]) * 1000.0),
    )
    if CONF_AEC in audio:
        _add_bool_define("LATTER_HAS_AEC", bool(audio[CONF_AEC]))
    elif CONF_CHIP in config:
        _add_bool_define("LATTER_HAS_AEC", config[CONF_CHIP] == "esp32p4")

    # Capability flags
    _add_bool_define("LATTER_HAS_IMU", bool(caps[CONF_IMU]))
    _add_bool_define("LATTER_HAS_BATTERY", bool(caps[CONF_BATTERY]))
    _add_bool_define("LATTER_HAS_RTC", bool(caps[CONF_RTC]))
    _add_bool_define("LATTER_IS_STATIONARY", bool(caps[CONF_STATIONARY]))
    _add_bool_define("LATTER_IS_WEARABLE", bool(caps[CONF_WEARABLE]))
    _add_bool_define("LATTER_HAS_GAMES", bool(caps[CONF_GAMES]))
    if CONF_VIDEO_STREAM in caps:
        _add_bool_define("LATTER_HAS_VIDEO_STREAM", bool(caps[CONF_VIDEO_STREAM]))
    if CONF_VIDEO_MAX_DIM in caps:
        cg.add_define("LATTER_VIDEO_MAX_VIEWPORT_DIM", int(caps[CONF_VIDEO_MAX_DIM]))
    if CONF_HW_JPEG in caps:
        _add_bool_define("LATTER_HAS_HW_JPEG", bool(caps[CONF_HW_JPEG]))

    # Typed HAL driver flags
    codec_drv = str(drivers[CONF_AUDIO_CODEC])
    _add_bool_define("LATTER_DRV_PMU_AXP2101", drivers[CONF_PMU] == "axp2101")
    _add_bool_define("LATTER_DRV_RTC_PCF85063", drivers[CONF_RTC] == "pcf85063")
    _add_bool_define("LATTER_DRV_IMU_QMI8658", drivers[CONF_IMU] == "qmi8658")
    _add_bool_define("LATTER_DRV_CODEC_ES8311", codec_drv in ("es8311", "es8311_es7210"))
    _add_bool_define("LATTER_DRV_CODEC_ES7210", codec_drv == "es8311_es7210")

    # Diagnostics toggles
    _add_bool_define("LATTER_DIAG_NVS_GUARD", bool(diag[CONF_NVS_GUARD]))
    _add_bool_define("LATTER_DIAG_TWDT_BREADCRUMB", bool(diag[CONF_TWDT_BREADCRUMB]))


def _emit_board_config_header(config: dict[str, Any]) -> None:
    """Generate single-source auto-font header consumed directly by include/ui_scale.h."""
    fonts = _auto_fonts_for_config(config)
    lines = [
        "#pragma once",
        "// Auto-generated by components/latter_core/__init__.py — DO NOT EDIT.",
        f"#define LATTER_FONT_TIME {fonts['font_time']}",
        f"#define LATTER_FONT_CHRONO_TIME {fonts['font_chrono_time']}",
        f"#define LATTER_FONT_DATE {fonts['font_date']}",
        f"#define LATTER_FONT_BTN_BOLD {fonts['font_btn_bold']}",
        f"#define LATTER_FONT_SMALL {fonts['font_small']}",
        f"#define LATTER_FONT_MICRO {fonts['font_micro']}",
        f"#define LATTER_FONT_GAMES_TITLE {fonts['font_games_title']}",
        f"#define LATTER_FONT_AMBIENT_TIME {fonts['font_ambient_time']}",
        f"#define LATTER_FONT_AMBIENT_DATE {fonts['font_ambient_date']}",
        f"#define LATTER_FONT_HOME_WEATHER {fonts['font_home_weather']}",
        "",
    ]
    _write_if_changed(Path(CORE.relative_src_path("latter_board_config.h")), "\n".join(lines))


def _stage_core_headers(config: dict[str, Any]) -> None:
    """Copy Latter Core headers into ESPHome's generated src tree when content differs."""
    comp_dir = Path(__file__).resolve().parent
    repo_root = comp_dir.parent.parent
    inc_dir = repo_root / "include"
    if not inc_dir.is_dir():
        inc_dir = repo_root

    dst_src_dir = Path(CORE.relative_src_path(""))
    dst_src_dir.mkdir(parents=True, exist_ok=True)

    _emit_board_defines(config)
    _emit_board_config_header(config)

    for hdr in STAGED_HEADERS:
        src_file = comp_dir / hdr
        if not src_file.is_file():
            src_file = inc_dir / hdr
        if not src_file.is_file():
            src_file = repo_root / hdr
        if not src_file.is_file():
            raise cv.Invalid(f"Missing required Latter Core header: {hdr}")
        dst_file = Path(CORE.relative_src_path(hdr))
        _copy_if_changed(src_file, dst_file)

    for hdr in GLOBAL_YAML_INCLUDES:
        cg.add_global(cg.RawStatement(f'#include "{hdr}"'))


@coroutine_with_priority(CoroPriority.WORKAROUNDS)
async def _reapply_user_sdkconfig_options() -> None:
    """Re-apply YAML esp32.framework.sdkconfig_options after priority-0 components."""
    from esphome.components import esp32

    sdk_opts = (
        (CORE.config or {})
        .get("esp32", {})
        .get("framework", {})
        .get("sdkconfig_options", {})
    )
    if not isinstance(sdk_opts, dict):
        return
    for name, value in sdk_opts.items():
        esp32.add_idf_sdkconfig_option(name, esp32.RawSdkconfigValue(str(value)))


def _find_component_id(full_cfg: dict[str, Any], section: str, target_id: str | None = None) -> Any:
    """Locate an ESPHome component ID object in CORE.config (including nested speaker/image entries)."""
    entries = full_cfg.get(section)
    if entries is None:
        return None
    items = [entries] if isinstance(entries, dict) else (list(entries) if isinstance(entries, list) else [])
    for entry in items:
        if not isinstance(entry, dict):
            continue
        cid = entry.get(CONF_ID)
        if cid is not None and (target_id is None or str(cid) == target_id):
            return cid
        if target_id is not None:
            for nested_key in ("source_speakers", "current_image"):
                nested = entry.get(nested_key)
                if isinstance(nested, dict):
                    nid = nested.get(CONF_ID)
                    if nid is not None and str(nid) == target_id:
                        return nid
                elif isinstance(nested, list):
                    for sub in nested:
                        if isinstance(sub, dict):
                            nid = sub.get(CONF_ID)
                            if nid is not None and str(nid) == target_id:
                                return nid
    return None


async def _maybe_get_var(full_cfg: dict[str, Any], section: str, target_id: str | None = None) -> Any:
    cid = _find_component_id(full_cfg, section, target_id)
    if cid is None:
        return None
    return await cg.get_variable(cid)


@coroutine_with_priority(getattr(CoroPriority, "LATE", -100.0))
async def _wire_latter_runtime(rt: Any, config: dict[str, Any]) -> None:
    """Bind all configured ESPHome components & HAL drivers into LatterRuntime after component creation."""
    full_cfg = CORE.config or {}

    if (disp := await _maybe_get_var(full_cfg, "display", "disp1")) is not None:
        cg.add(rt.bind_display(disp))
    if (ble := await _maybe_get_var(full_cfg, "latter_beacon", "ble_ctrl")) is not None:
        cg.add(rt.bind_ble_beacon(ble))
    if (bl_light := await _maybe_get_var(full_cfg, "light", "display_brightness")) is not None:
        cg.add(rt.bind_backlight_light(bl_light))
    if (ha_t := await _maybe_get_var(full_cfg, "time", "ha_time")) is not None:
        cg.add(rt.bind_time_source(True, ha_t))
    if (sntp_t := await _maybe_get_var(full_cfg, "time", "sntp_time")) is not None:
        cg.add(rt.bind_time_source(False, sntp_t))
    if (fw_u := await _maybe_get_var(full_cfg, "update", "latter_firmware_update")) is not None:
        cg.add(rt.bind_firmware_update(fw_u))
    if (ota_e := await _maybe_get_var(full_cfg, "ota", "ota_esphome")) is not None:
        cg.add(rt.bind_ota_esphome(ota_e))
    if (sm := await _maybe_get_var(full_cfg, "safe_mode", None)) is not None:
        cg.add(rt.bind_safe_mode(sm))
    if (btn_r := await _maybe_get_var(full_cfg, "button", "internal_restart")) is not None:
        cg.add(rt.bind_internal_button(False, btn_r))
    if (btn_f := await _maybe_get_var(full_cfg, "button", "internal_factory_reset")) is not None:
        cg.add(rt.bind_internal_button(True, btn_f))

    online_img_slots = (
        ("remote_album_art", "::latter_core::OnlineImgSlot::RemoteAlbum"),
        ("home_wallpaper_art", "::latter_core::OnlineImgSlot::HomeWallpaper"),
        ("screensaver_photo_art", "::latter_core::OnlineImgSlot::ScreensaverPhoto"),
        ("camera_snapshot_art", "::latter_core::OnlineImgSlot::CameraSnapshot"),
    )
    for img_id, slot_expr in online_img_slots:
        if (img_var := await _maybe_get_var(full_cfg, "image", img_id)) is not None:
            cg.add(rt.bind_online_image(cg.RawExpression(slot_expr), img_var))
    if (alb_art := await _maybe_get_var(full_cfg, "image", "album_art")) is not None:
        cg.add(rt.bind_local_album_art(alb_art))

    mp_slots = (
        ("latter_media_player", "::latter_core::MediaPlayerSlot::Local"),
        ("latter_sound_player", "::latter_core::MediaPlayerSlot::Sound"),
        ("sendspin_group_media_player", "::latter_core::MediaPlayerSlot::SendspinGroup"),
    )
    for mp_id, slot_expr in mp_slots:
        if (mp_var := await _maybe_get_var(full_cfg, "media_player", mp_id)) is not None:
            cg.add(rt.bind_media_player(cg.RawExpression(slot_expr), mp_var))

    if (phys_spk := await _maybe_get_var(full_cfg, "speaker", "physical_speaker")) is not None:
        cg.add(rt.bind_physical_speaker(phys_spk))
    mixer_slots = (
        ("media_mixing_input", "::latter_core::MixerSlot::Media"),
        ("announcement_mixing_input", "::latter_core::MixerSlot::Announcement"),
        ("sound_mixing_input", "::latter_core::MixerSlot::Sound"),
        ("intercom_mixing_input", "::latter_core::MixerSlot::Intercom"),
    )
    for mix_id, slot_expr in mixer_slots:
        if (mix_var := await _maybe_get_var(full_cfg, "speaker", mix_id)) is not None:
            cg.add(rt.bind_mixer_source(cg.RawExpression(slot_expr), mix_var))

    if (mic_raw := await _maybe_get_var(full_cfg, "microphone", "latter_mic_i2s")) is not None:
        cg.add(rt.bind_microphone(True, mic_raw))
    if (mic_res := await _maybe_get_var(full_cfg, "microphone", "latter_mic")) is not None:
        cg.add(rt.bind_microphone(False, mic_res))
    if (spk_sw := await _maybe_get_var(full_cfg, "switch", "speaker_enable")) is not None:
        cg.add(rt.bind_speaker_enable(spk_sw))
    if (mww_var := await _maybe_get_var(full_cfg, "micro_wake_word", "mww")) is not None:
        cg.add(rt.bind_mww(mww_var))
    if (va_var := await _maybe_get_var(full_cfg, "voice_assistant", "va")) is not None:
        cg.add(rt.bind_va(va_var))

    meta_slots = (
        ("track_title", "::latter_core::TrackMetaSlot::Title"),
        ("track_artist", "::latter_core::TrackMetaSlot::Artist"),
        ("track_album", "::latter_core::TrackMetaSlot::Album"),
    )
    for ts_id, slot_expr in meta_slots:
        if (ts_var := await _maybe_get_var(full_cfg, "text_sensor", ts_id)) is not None:
            cg.add(rt.bind_track_meta(cg.RawExpression(slot_expr), ts_var))

    if (rssi := await _maybe_get_var(full_cfg, "sensor", "latter_wifi_signal")) is not None:
        cg.add(rt.bind_wifi_signal(rssi))
    if (ip_s := await _maybe_get_var(full_cfg, "text_sensor", "latter_ip_address")) is not None:
        cg.add(rt.bind_wifi_ip(ip_s))

    for slot_idx, bs_id in enumerate(("usb_connected", "batt_charging", "batt_low", "pwr_key")):
        if (bs_var := await _maybe_get_var(full_cfg, "binary_sensor", bs_id)) is not None:
            cg.add(rt.bind_battery_binary_sensor(slot_idx, bs_var))
    for slot_idx, fs_id in enumerate(("batt_level", "batt_voltage")):
        if (fs_var := await _maybe_get_var(full_cfg, "sensor", fs_id)) is not None:
            cg.add(rt.bind_battery_float_sensor(slot_idx, fs_var))
    if (chg_ts := await _maybe_get_var(full_cfg, "text_sensor", "batt_charge_state")) is not None:
        cg.add(rt.bind_battery_charge_state(chg_ts))

    # Pluggable I2C HAL drivers (registered directly via typed drivers: declarations)
    bus = await _maybe_get_var(full_cfg, "i2c", "bus_internal")
    drivers = config[CONF_DRIVERS]
    if bus is not None:
        if drivers[CONF_AUDIO_CODEC] in ("es8311", "es8311_es7210"):
            dac = await _maybe_get_var(full_cfg, "audio_dac", "es8311_dac")
            i2s = await _maybe_get_var(full_cfg, "i2s_audio", "i2s_shared_bus")
            if dac is not None and i2s is not None:
                has_es7210 = drivers[CONF_AUDIO_CODEC] == "es8311_es7210"
                cg.add(rt.bind_audio_codec_hw(bus, dac, i2s, has_es7210))
        if drivers[CONF_PMU] == "axp2101":
            cg.add(rt.bind_pmu_axp2101(bus))
        if drivers[CONF_RTC] == "pcf85063":
            cg.add(rt.bind_rtc_pcf85063(bus))
        if drivers[CONF_IMU] == "qmi8658":
            imu_var = await _maybe_get_var(full_cfg, "motion", "imu")
            if imu_var is not None:
                cg.add(rt.bind_imu_qmi8658(bus, imu_var))


_UNUSED_IDF_DRIVERS: tuple[str, ...] = (
    "esp_driver_isp",
    "esp_driver_parlio",
    "esp_driver_i3c",
    "esp_driver_bitscrambler",
    "esp_driver_ana_cmpr",
)


def _uses_internal_temperature_sensor(core_cfg: dict[str, Any]) -> bool:
    sensors = core_cfg.get("sensor") or ()
    return any(
        isinstance(entry, dict) and entry.get("platform") == "internal_temperature"
        for entry in sensors
    )


def _configure_idf_components(config: dict[str, Any], esp32: Any) -> None:
    """Explicitly include required IDF drivers and exclude unused IDF 6.x drivers."""
    if CONF_PIN in config[CONF_BACKLIGHT]:
        esp32.include_builtin_idf_component("esp_driver_ledc")

    caps = config[CONF_CAPABILITIES]
    has_video = bool(caps.get(CONF_VIDEO_STREAM, True))
    if has_video:
        esp32.request_http_client()
    # Full-duplex intercom WebSocket runs over ESP-IDF tcp_transport (+ esp-tls for wss://)
    esp32.include_builtin_idf_component("tcp_transport")
    esp32.request_tls()
    esp32.require_certificate_bundle()

    is_p4 = config.get(CONF_CHIP) == "esp32p4" or (
        CONF_CHIP not in config
        and getattr(esp32, "get_esp32_variant", lambda: "")() == "ESP32P4"
    )
    has_hw_jpeg = bool(caps.get(CONF_HW_JPEG, is_p4))
    if has_video and has_hw_jpeg:
        esp32.include_builtin_idf_component("esp_driver_jpeg")
    if is_p4:
        esp32.include_builtin_idf_component("esp_driver_ppa")

    audio = config[CONF_AUDIO]
    has_aec = bool(audio.get(CONF_AEC, is_p4))
    if has_aec:
        esp32.add_idf_component(name="espressif/esp-sr", ref="^3.0.0")
        esp32.include_builtin_idf_component("spiffs")
        if is_p4:
            esp32.include_builtin_idf_component("esp_driver_jpeg")
            esp32.include_builtin_idf_component("esp_driver_ppa")
        # Keep esp-sr strictly on lightweight WebRTC NS + standalone AEC (zero neural model partitions)
        esp32.add_idf_sdkconfig_option("CONFIG_SR_NSN_WEBRTC", True)
        esp32.add_idf_sdkconfig_option("CONFIG_SR_VADN_WEBRTC", True)
        esp32.add_idf_sdkconfig_option("CONFIG_SR_AECN_NONE", True)
        esp32.add_idf_sdkconfig_option("CONFIG_SR_MN_CN_NONE", True)
        esp32.add_idf_sdkconfig_option("CONFIG_SR_MN_EN_NONE", True)

    for driver_comp in _UNUSED_IDF_DRIVERS:
        esp32.exclude_builtin_idf_component(driver_comp)
    if not _uses_internal_temperature_sensor(CORE.config or {}):
        esp32.exclude_builtin_idf_component("esp_driver_tsens")


async def to_code(config: dict[str, Any]) -> None:
    """Stage Latter Core headers, register ESP32 hooks, and instantiate LatterRuntime."""
    _stage_core_headers(config)

    if CORE.is_esp32:
        from esphome.components import esp32

        esp32.add_idf_sdkconfig_option("CONFIG_FREERTOS_USE_TRACE_FACILITY", True)
        CORE.add_job(_reapply_user_sdkconfig_options)
        _configure_idf_components(config, esp32)

        if config[CONF_DIAGNOSTICS][CONF_NVS_GUARD]:
            cg.add_build_flag("-Wl,--wrap=nvs_set_blob")
            cg.add_build_flag("-Wl,--wrap=esp_flash_erase_region")

        logger_cfg = CORE.config.get("logger", {})
        logger_level = str(logger_cfg.get("level", "DEBUG")).upper()
        sendspin_tag_level = str(
            logger_cfg.get("logs", {}).get("esp-idf", logger_level)
        ).upper()
        if (
            "sendspin" in CORE.config
            and logger_level not in ("DEBUG", "VERBOSE", "VERY_VERBOSE")
            and sendspin_tag_level not in ("DEBUG", "VERBOSE", "VERY_VERBOSE")
        ):
            esp32.add_src_cmake(_SENDSPIN_QUIET_CMAKE)

    if "wifi" in CORE.config:
        from esphome.components import wifi

        wifi.enable_runtime_power_save_control()
        wifi.request_wifi_power_save_listener()
        wifi.enable_runtime_roaming_suppression()

    if "api" in CORE.config:
        cg.add_define("USE_API_HOMEASSISTANT_SERVICES")

    cg.add_global(
        cg.RawStatement('#include "esphome/components/latter_core/latter_runtime.h"')
    )
    rt = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(rt, config)
    cg.add_define("USE_LATTER_RUNTIME")

    full_cfg = CORE.config or {}
    esphome_cfg = full_cfg.get("esphome") or {}
    subs = full_cfg.get("substitutions") or {}
    dev_name = str(esphome_cfg.get("name") or subs.get("name") or "latter-device")
    friendly = str(esphome_cfg.get("friendly_name") or subs.get("friendly_name") or dev_name)
    fw_ver = str(subs.get("version") or "0.9.0")
    if hasattr(cg, "add") and hasattr(rt, "set_device_identity"):
        cg.add(rt.set_device_identity(dev_name, friendly, fw_ver))
        ann_buf_s = int(str(subs.get("announcement_buffer_s") or "1").strip() or "1")
        cg.add(rt.set_announcement_buffer_s(max(1, ann_buf_s)))

        holds = config[CONF_POWER].get(CONF_HIBERNATE_HOLDS) or []
        if holds:
            elems = ", ".join(
                f"{{{int(h[CONF_PIN])}, {int(h[CONF_LEVEL])}U}}" for h in holds
            )
            cg.add(
                cg.RawStatement(
                    f"static constexpr ::latter_core::hal::HibernateHoldPin "
                    f"kLatterHibHolds[] = {{{elems}}};"
                )
            )
            cg.add(
                rt.configure_hibernate_holds(
                    cg.RawExpression("kLatterHibHolds"), len(holds)
                )
            )

    CORE.add_job(_wire_latter_runtime, rt, config)
