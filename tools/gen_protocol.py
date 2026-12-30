#!/usr/bin/env python3
"""Generate include/latter_protocol.h and sibling protocol_v1.json from protocol/latter_v1.json."""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path
from typing import Any, Final

_CPP_IDENT_RE: Final = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
_SETTINGS_ROOT_ROUTE_ID: Final = 250
_MAX_UINT8_OPTIONS: Final = 255
_MAX_DOMAIN_PAYLOAD_BYTES_CEILING: Final = 32768
_WAKE_WORD_PRESET_LEVELS: Final[tuple[str, ...]] = (
    "Slightly sensitive",
    "Moderately sensitive",
    "Very sensitive",
)

_FORBIDDEN_CORE_TOP_KEYS: Final[frozenset[str]] = frozenset(
    {"studio_contract", "ha_services", "world_clock_zones", "world_clock_aliases", "catalog_ui"}
)
_ALLOWED_SHORTCUT_ROUTE_KEYS: Final[frozenset[str]] = frozenset(
    {"token", "label", "dock_only", "capability"}
)
_ALLOWED_NON_FW_CATALOG_KEYS: Final[frozenset[str]] = frozenset({"token", "capability"})
_REQUIRED_PREF_SPEC_KEYS: Final[frozenset[str]] = frozenset(
    {"key", "domain", "default", "options", "min", "max", "step", "capability", "tlv_id"}
)
_VOLATILE_PREF_KEYS: Final[frozenset[str]] = frozenset({"weather_sim_condition"})

# Exact PrefKey enum order (matches include/state/state_prefs.h::PrefKey 0..89).
_PREF_KEY_ORDER: Final[tuple[tuple[str, str], ...]] = (
    ("WAKE_WORD_MODE", "wake_word_mode"),
    ("TAP_TO_WAKE", "tap_to_wake"),
    ("PICKUP_TO_WAKE", "pickup_to_wake"),
    ("BATTERY_SCREEN_TIMEOUT", "battery_screen_timeout"),
    ("DOCKED_IDLE_TIMEOUT", "docked_idle_timeout"),
    ("BATTERY_HIBERNATE_TIMEOUT", "battery_hibernate_timeout"),
    ("SCREENSAVER_MODE", "screensaver_mode"),
    ("SCREENSAVER_STYLE", "screensaver_style"),
    ("AUTO_BRIGHTNESS_MODE", "auto_brightness_mode"),
    ("MANUAL_BRIGHTNESS", "manual_brightness"),
    ("DAY_BRIGHTNESS", "day_brightness"),
    ("NIGHT_BRIGHTNESS", "night_brightness"),
    ("DAY_START_HOUR", "day_start_hour"),
    ("NIGHT_START_HOUR", "night_start_hour"),
    ("ACCENT_COLOR", "accent_color"),
    ("VA_VISUAL_PROFILE", "va_visual_profile"),
    ("START_SCREEN", "start_screen"),
    ("CLOCK_FACE", "clock_face"),
    ("TIME_FORMAT", "time_format"),
    ("WEATHER_BACKGROUND", "weather_background"),
    ("HOME_SUN", "home_sun"),
    ("HOME_MOON", "home_moon"),
    ("WAKE_GREETING", "wake_greeting"),
    ("ALBUM_ART_STYLE", "album_art_style"),
    ("MUSIC_OVERLAY_STYLE", "music_overlay_style"),
    ("ALBUM_SORT_ORDER", "album_sort_order"),
    ("ARTIST_ALBUM_SORT_ORDER", "artist_album_sort_order"),
    ("PODCAST_SORT_ORDER", "podcast_sort_order"),
    ("WW_SENS_OKAY_NABU", "ww_sens_okay_nabu"),
    ("WW_SENS_HEY_JARVIS", "ww_sens_hey_jarvis"),
    ("WW_SENS_HEY_MYCROFT", "ww_sens_hey_mycroft"),
    ("WAKE_SCREEN_ON_ASSIST", "wake_screen_on_assist"),
    ("ALERT_VOLUME", "alert_volume"),
    ("VOLUME_STEP_SIZE", "volume_step_size"),
    ("GAME_SOUND_EFFECTS", "game_sound_effects"),
    ("BLE_BEACON_ENABLED", "ble_beacon_enabled"),
    ("BLE_BEACON_MODE", "ble_beacon_mode"),
    ("HOME_SCREEN_ENABLED", "home_screen_enabled"),
    ("RETURN_TO_HOME_TIMEOUT", "return_to_home_timeout"),
    ("HOME_CLOCK_TAP_ACTION", "home_clock_tap_action"),
    ("SHOW_UTC_CLOCK", "show_utc_clock"),
    ("WORLD_CLOCKS", "world_clocks"),
    ("ALARMS_SUMMARY", "alarms_summary"),
    ("LOCAL_CLOCK_LABEL", "local_clock_label"),
    ("TOOLS_ITEMS", "tools_items"),
    ("GAMES_ITEMS", "games_items"),
    ("HOME_DATE_TAP_ACTION", "home_date_tap_action"),
    ("CALENDAR_LOOKAHEAD_DAYS", "calendar_lookahead_days"),
    ("CALENDAR_WEEK_START", "calendar_week_start"),
    ("BEDTIME_ACTIVE", "bedtime_active"),
    ("BEDTIME_DISPLAY", "bedtime_display"),
    ("BEDTIME_SCHEDULE", "bedtime_schedule"),
    ("BEDTIME_START_HOUR", "bedtime_start_hour"),
    ("BEDTIME_END_HOUR", "bedtime_end_hour"),
    ("BEDTIME_BRIGHTNESS", "bedtime_brightness"),
    ("CAMERA_DEFAULT_VIEW", "camera_default_view"),
    ("CAMERA_CAROUSEL_INTERVAL", "camera_carousel_interval"),
    ("CAMERA_FRAMING", "camera_framing"),
    ("CAMERA_STREAM_MODE", "camera_stream_mode"),
    ("CAMERA_DOORBELL_POPUP", "camera_doorbell_popup"),
    ("SCREENSAVER_PHOTO_CLOCK", "screensaver_photo_clock"),
    ("WEATHER_APP_BACKGROUND", "weather_app_background"),
    ("DO_NOT_DISTURB", "do_not_disturb"),
    ("MUSIC_AUTO_OPEN", "music_auto_open"),
    ("GLASS_STYLE", "glass_style"),
    ("HOME_SHOW_DATE", "home_show_date"),
    ("HOME_SHOW_TIME", "home_show_time"),
    ("HOME_SHOW_WEATHER", "home_show_weather"),
    ("HOME_WEATHER_TAP_ACTION", "home_weather_tap_action"),
    ("HOME_SHOW_BATTERY", "home_show_battery"),
    ("SETTINGS_ACCESS_POLICY", "settings_access_policy"),
    ("BEDTIME_MUTE_WAKE_WORD", "bedtime_mute_wake_word"),
    ("NOTIFY_WAKE_POLICY", "notify_wake_policy"),
    ("DND_ALLOW_CRITICAL", "dnd_allow_critical"),
    ("SCREENSAVER_BRIGHTNESS", "screensaver_brightness"),
    ("WALLPAPER_SCRIM", "wallpaper_scrim"),
    ("CALENDAR_DEFAULT_TAB", "calendar_default_tab"),
    ("MUSIC_DEFAULT_TAB", "music_default_tab"),
    ("CAMERA_HUD_TIMEOUT", "camera_hud_timeout"),
    ("SHOW_CLOCK_SECONDS", "show_clock_seconds"),
    ("THEME_COLOR_HEX", "theme_color_hex"),
    ("WW_CUTOFF_OKAY_NABU", "ww_cutoff_okay_nabu"),
    ("WW_CUTOFF_HEY_JARVIS", "ww_cutoff_hey_jarvis"),
    ("WW_CUTOFF_HEY_MYCROFT", "ww_cutoff_hey_mycroft"),
    ("SCREENSAVER_CLOCK_FACE", "screensaver_clock_face"),
    ("CLOCK_SHOW_WEATHER", "clock_show_weather"),
    ("CLOCK_SHOW_ALARM", "clock_show_alarm"),
    ("NAV_BAR_OVERFLOW", "nav_bar_overflow"),
    ("SCREENSAVER_CAMERA_LAYOUT", "screensaver_camera_layout"),
    ("SCREENSAVER_CAMERA_CLOCK", "screensaver_camera_clock"),
)

_PREF_EFFECTS_CPP: Final[dict[str, str]] = {
    "wake_word_mode": "kPrefEffectWakeWordSync",
    "tap_to_wake": "kPrefEffectPowerPolicy",
    "pickup_to_wake": "kPrefEffectPowerPolicy",
    "battery_screen_timeout": "kPrefEffectSleepTimer",
    "docked_idle_timeout": "kPrefEffectSleepTimer",
    "battery_hibernate_timeout": "kPrefEffectPowerPolicy",
    "screensaver_mode": "kPrefEffectSleepTimer | kPrefEffectScreensaverChange",
    "screensaver_style": "kPrefEffectScreensaverChange",
    "auto_brightness_mode": "kPrefEffectBrightness",
    "manual_brightness": "kPrefEffectBrightness",
    "day_brightness": "kPrefEffectBrightness",
    "night_brightness": "kPrefEffectBrightness",
    "day_start_hour": "kPrefEffectBrightness",
    "night_start_hour": "kPrefEffectBrightness",
    "accent_color": "kPrefEffectThemePreset",
    "start_screen": "kPrefEffectNavPolicy",
    "clock_face": "kPrefEffectPowerPolicy",
    "weather_background": "kPrefEffectWeatherSky",
    "ww_sens_okay_nabu": "kPrefEffectWakeWordSens",
    "ww_sens_hey_jarvis": "kPrefEffectWakeWordSens",
    "ww_sens_hey_mycroft": "kPrefEffectWakeWordSens",
    "ww_cutoff_okay_nabu": "kPrefEffectWakeWordSens",
    "ww_cutoff_hey_jarvis": "kPrefEffectWakeWordSens",
    "ww_cutoff_hey_mycroft": "kPrefEffectWakeWordSens",
    "ble_beacon_enabled": "kPrefEffectPowerPolicy",
    "ble_beacon_mode": "kPrefEffectPowerPolicy",
    "home_screen_enabled": "kPrefEffectNavPolicy",
    "tools_items": "kPrefEffectNavPolicy",
    "games_items": "kPrefEffectNavPolicy",
    "bedtime_active": "kPrefEffectBedtime | kPrefEffectBrightness | kPrefEffectSleepTimer",
    "bedtime_display": "kPrefEffectBedtime | kPrefEffectBrightness | kPrefEffectSleepTimer",
    "bedtime_schedule": "kPrefEffectBedtime",
    "bedtime_start_hour": "kPrefEffectBedtime",
    "bedtime_end_hour": "kPrefEffectBedtime",
    "bedtime_brightness": "kPrefEffectBrightness",
    "screensaver_photo_clock": "kPrefEffectScreensaverChange",
    "weather_app_background": "kPrefEffectWeatherSky",
    "settings_access_policy": "kPrefEffectNavPolicy",
    "bedtime_mute_wake_word": "kPrefEffectWakeWordSync",
    "screensaver_brightness": "kPrefEffectBrightness",
    "show_clock_seconds": "kPrefEffectPowerPolicy",
    "screensaver_clock_face": "kPrefEffectScreensaverChange",
    "screensaver_camera_layout": "kPrefEffectScreensaverChange",
    "screensaver_camera_clock": "kPrefEffectScreensaverChange",
    "camera_framing": "kPrefEffectRedraw",
    "camera_stream_mode": "kPrefEffectRedraw",
    "theme_color_hex": "kPrefEffectThemePreset",
}

_PREF_FLAGS_CPP: Final[dict[str, str]] = {
    "pickup_to_wake": "kPrefFlagClampImuPickup",
    "battery_hibernate_timeout": "kPrefFlagClampBattHibernate",
    "start_screen": "kPrefFlagCoerceStartScreen",
    "camera_doorbell_popup": "kPrefFlagClampHwJpegDoorbell",
    "home_screen_enabled": "kPrefFlagHomeScreenCoerce",
    "calendar_lookahead_days": "kPrefFlagSnapLookahead",
    "screensaver_brightness": "kPrefFlagZeroOr1To100",
    "world_clocks": "kPrefFlagAllowEmpty",
    "local_clock_label": "kPrefFlagAllowEmpty",
    "alarms_summary": "kPrefFlagAllowEmpty",
    "tools_items": "kPrefFlagAllowEmpty",
    "games_items": "kPrefFlagAllowEmpty",
}
_PREF_DOMAIN_ENUM: Final[dict[str, str]] = {
    "select": "SELECT",
    "switch": "SWITCH",
    "number": "NUMBER",
    "text": "TEXT",
}
_PREF_CAP_ENUM: Final[dict[str, str]] = {
    "always": "ALWAYS",
    "imu": "IMU",
    "battery": "BATTERY",
    "beacon_battery": "BEACON_BATTERY",
    "hw_jpeg": "HW_JPEG",
}


def _assert_cpp_ident(ident: str, context: str) -> str:
    if not _CPP_IDENT_RE.fullmatch(ident):
        raise ValueError(f"Invalid C++ identifier {ident!r} in {context}")
    return ident


def _pascal_case(key: str) -> str:
    return "".join(part.capitalize() for part in key.split("_") if part)


def _cpp_str(val: Any) -> str:
    """Escape an arbitrary Python value as a valid C++ UTF-8 string literal."""
    s = str(val)
    out: list[str] = ['"']
    for ch in s:
        code = ord(ch)
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif code < 0x20 or code == 0x7F:
            out.append(f"\\{code:03o}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def _is_strict_int(val: Any) -> bool:
    return isinstance(val, int) and not isinstance(val, bool)


def _validate_pref_spec(
    spec: dict[str, Any],
    device_prefs_fields: dict[str, str],
    seen_keys: set[str],
    seen_pascals: set[str],
) -> None:
    if not isinstance(spec, dict):
        raise TypeError("Each device_pref_specs entry must be a JSON object")
    key = str(spec.get("key") or "")
    if not key:
        raise ValueError("device_pref_specs entry is missing a non-empty 'key'")
    if key in seen_keys:
        raise ValueError(f"Duplicate device_pref_specs key {key!r}")
    seen_keys.add(key)

    spec_keys = set(spec.keys())
    if spec_keys != _REQUIRED_PREF_SPEC_KEYS:
        missing = sorted(_REQUIRED_PREF_SPEC_KEYS - spec_keys)
        extra = sorted(spec_keys - _REQUIRED_PREF_SPEC_KEYS)
        raise ValueError(
            f"device_pref_specs[{key!r}] key mismatch (missing={missing}, extra={extra}); "
            "UI-only metadata belongs in ha-latter/custom_components/latter/studio_contract.json"
        )

    if key not in device_prefs_fields:
        raise ValueError(
            f"device_pref_specs[{key!r}] has no matching field in domains.device_prefs.fields"
        )

    pascal = _assert_cpp_ident(_pascal_case(key), f"device_pref_specs[{key!r}].pascal")
    if pascal in seen_pascals:
        raise ValueError(f"Duplicate PascalCase identifier {pascal!r} for device_pref_specs[{key!r}]")
    seen_pascals.add(pascal)

    domain = spec["domain"]
    if domain not in _PREF_DOMAIN_ENUM:
        raise ValueError(f"device_pref_specs[{key!r}] has invalid domain {domain!r}")
    cap = spec["capability"]
    if cap not in _PREF_CAP_ENUM:
        raise ValueError(f"device_pref_specs[{key!r}] has invalid capability {cap!r}")

    options = spec["options"]
    if not isinstance(options, list):
        raise TypeError(f"device_pref_specs[{key!r}].options must be a list")
    default = spec["default"]
    min_val, max_val, step = spec["min"], spec["max"], spec["step"]

    if domain == "select":
        if not options or len(options) > _MAX_UINT8_OPTIONS:
            raise ValueError(
                f"select pref {key!r} must have 1..{_MAX_UINT8_OPTIONS} options, got {len(options)}"
            )
        if not all(isinstance(o, str) and o for o in options) or len(set(options)) != len(options):
            raise ValueError(f"select pref {key!r} options must be unique non-empty strings")
        if not isinstance(default, str) or default not in options:
            raise ValueError(f"select pref {key!r} default {default!r} must be in options")
        if any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"select pref {key!r} must have null min/max/step")
    elif domain == "switch":
        if not isinstance(default, bool):
            raise ValueError(f"switch pref {key!r} default must be bool, got {default!r}")
        if options or any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"switch pref {key!r} must have empty options and null min/max/step")
    elif domain == "number":
        if not all(_is_strict_int(v) for v in (default, min_val, max_val, step)):
            raise ValueError(f"number pref {key!r} default/min/max/step must be integers")
        if not (min_val <= default <= max_val) or step <= 0:
            raise ValueError(
                f"number pref {key!r} invalid bounds min={min_val}, default={default}, max={max_val}, step={step}"
            )
        if options:
            raise ValueError(f"number pref {key!r} must have empty options")
    else:  # text
        if not isinstance(default, str):
            raise ValueError(f"text pref {key!r} default must be str, got {default!r}")
        if options or any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"text pref {key!r} must have empty options and null min/max/step")


def _validate_catalogs(schema: dict[str, Any]) -> None:
    catalogs = schema.get("catalogs") or {}
    if not isinstance(catalogs, dict):
        raise TypeError("Schema catalogs must be a JSON object")

    shortcut_routes = catalogs.get("shortcut_routes") or []
    if len(shortcut_routes) >= _SETTINGS_ROOT_ROUTE_ID:
        raise ValueError(
            f"RouteId overflow: shortcut_routes has {len(shortcut_routes)} entries "
            f"(must be < {_SETTINGS_ROOT_ROUTE_ID}, reserved for SETTINGS_ROOT)"
        )
    seen_route_idents: set[str] = {"NONE", "SETTINGS_ROOT"}
    for idx, r in enumerate(shortcut_routes, start=1):
        extra = sorted(set(r.keys()) - _ALLOWED_SHORTCUT_ROUTE_KEYS)
        if extra:
            raise ValueError(
                f"catalogs.shortcut_routes[{idx}] contains Studio-only/unknown keys {extra} "
                "(Studio display groups belong in studio_contract.json['catalog_ui'])"
            )
        if not str(r.get("label") or "").strip():
            raise ValueError(f"catalogs.shortcut_routes[{idx}] missing firmware label")
        ident = _assert_cpp_ident(
            str(r["token"]).upper().replace(":", "_").replace("-", "_"),
            f"shortcut_routes[{idx}].token",
        )
        if ident in seen_route_idents:
            raise ValueError(f"Duplicate RouteId enum identifier {ident!r}")
        seen_route_idents.add(ident)

    for cat_name, items in catalogs.items():
        if cat_name == "shortcut_routes":
            continue
        if not isinstance(items, list) or not items:
            raise ValueError(f"catalogs.{cat_name} must be a non-empty list")
        seen_tokens: set[str] = set()
        for idx, item in enumerate(items):
            extra = sorted(set(item.keys()) - _ALLOWED_NON_FW_CATALOG_KEYS)
            if extra:
                raise ValueError(
                    f"catalogs.{cat_name}[{idx}] contains Studio-only/unknown keys {extra} "
                    "(display labels belong in studio_contract.json['catalog_ui'])"
                )
            tok = str(item.get("token") or "").strip()
            if not tok or tok in seen_tokens:
                raise ValueError(f"catalogs.{cat_name}[{idx}] has missing or duplicate token {tok!r}")
            seen_tokens.add(tok)


def _validate_limits(schema: dict[str, Any]) -> dict[str, int]:
    limits = schema.get("limits")
    if not isinstance(limits, dict) or not limits:
        raise ValueError("protocol/latter_v1.json must declare a non-empty 'limits' object")
    out: dict[str, int] = {}
    for key, raw_val in limits.items():
        if not isinstance(key, str) or not _CPP_IDENT_RE.fullmatch(key):
            raise ValueError(f"Invalid limit identifier {key!r} in limits")
        if not _is_strict_int(raw_val) or raw_val <= 0:
            raise ValueError(f"limits.{key} must be a positive integer, got {raw_val!r}")
        out[key] = raw_val
    if out.get("pin_min_digits", 0) >= out.get("pin_max_digits", 0):
        raise ValueError("limits.pin_min_digits must be < limits.pin_max_digits")
    if not (
        out.get("notify_duration_min_s", 0)
        <= out.get("notify_duration_default_s", 0)
        <= out.get("notify_duration_max_s", 0)
    ):
        raise ValueError("limits.notify_duration_{min,default,max}_s ordering invalid")
    for total_k, chunk_k, max_chunks_k in (
        ("pinned_items_max", "shortcuts_chunk_size", "shortcuts_max_chunks"),
        ("calendar_window_max_events", "calendar_window_chunk_size", "calendar_window_max_chunks"),
        ("lyrics_max_lines", "lyrics_chunk_size", "lyrics_max_chunks"),
        ("cameras_max_records", "cameras_chunk_size", "cameras_max_chunks"),
        ("remotes_max_records", "remote_chunk_size", "remote_max_chunks"),
    ):
        if math.ceil(out[total_k] / out[chunk_k]) > out[max_chunks_k]:
            raise ValueError(
                f"limits.{max_chunks_k} ({out[max_chunks_k]}) cannot fit "
                f"ceil({total_k}/{chunk_k}) = {math.ceil(out[total_k] / out[chunk_k])}"
            )
    hh_total = (
        out["alarms_panels_max"]
        + out["thermostats_max_records"]
        + out["locks_max_records"]
        + out["garages_max_records"]
        + out["vacuums_max_records"]
    )
    if math.ceil(hh_total / out["home_hub_chunk_size"]) > out["home_hub_max_chunks"]:
        raise ValueError(
            f"limits.home_hub_max_chunks ({out['home_hub_max_chunks']}) cannot fit "
            f"ceil({hh_total}/{out['home_hub_chunk_size']})"
        )
    return out


def _validate_wake_word_presets(
    schema: dict[str, Any],
    pref_specs_by_key: dict[str, dict[str, Any]],
) -> None:
    presets = schema.get("wake_word_presets")
    if not isinstance(presets, list) or not presets:
        raise ValueError("protocol/latter_v1.json must declare a non-empty 'wake_word_presets' list")
    seen_ids: set[str] = set()
    for entry in presets:
        if not isinstance(entry, dict):
            raise TypeError("Each wake_word_presets entry must be a JSON object")
        pid = str(entry.get("id") or "")
        _assert_cpp_ident(pid, "wake_word_presets.id")
        if pid in seen_ids:
            raise ValueError(f"Duplicate wake_word_presets id {pid!r}")
        seen_ids.add(pid)
        if not str(entry.get("name") or "").strip():
            raise ValueError(f"wake_word_presets[{pid!r}] missing name")
        sens_key = str(entry.get("sens_key") or "")
        cutoff_key = str(entry.get("cutoff_key") or "")
        if sens_key not in pref_specs_by_key or cutoff_key not in pref_specs_by_key:
            raise ValueError(
                f"wake_word_presets[{pid!r}] references unknown pref key ({sens_key!r}, {cutoff_key!r})"
            )
        cutoff_spec = pref_specs_by_key[cutoff_key]
        c_min = int(cutoff_spec["min"])
        c_max = int(cutoff_spec["max"])
        for mode_key in ("standalone", "verified"):
            tier_map = entry.get(mode_key)
            if not isinstance(tier_map, dict) or set(tier_map.keys()) != set(_WAKE_WORD_PRESET_LEVELS):
                raise ValueError(
                    f"wake_word_presets[{pid!r}].{mode_key} must define {_WAKE_WORD_PRESET_LEVELS}"
                )
            vals = [tier_map[lvl] for lvl in _WAKE_WORD_PRESET_LEVELS]
            if not all(_is_strict_int(v) and c_min <= v <= c_max for v in vals):
                raise ValueError(
                    f"wake_word_presets[{pid!r}].{mode_key} cutoffs {vals} outside [{c_min}..{c_max}]"
                )
            if not (vals[0] >= vals[1] >= vals[2]):
                raise ValueError(
                    f"wake_word_presets[{pid!r}].{mode_key} must decrease as sensitivity rises: {vals}"
                )


def _validate_domain_budgets(dom_key: str, enum_name: str, dom: dict[str, Any], field_count: int) -> None:
    max_fields = dom.get("max_fields")
    max_bytes = dom.get("max_payload_bytes")
    if not _is_strict_int(max_fields) or max_fields < 1:
        raise ValueError(f"Domain {dom_key!r} ({enum_name}) must declare positive integer 'max_fields'")
    if field_count > max_fields:
        raise ValueError(
            f"Domain {dom_key!r} ({enum_name}) has {field_count} body fields > max_fields={max_fields}"
        )
    if not _is_strict_int(max_bytes) or not (256 <= max_bytes <= _MAX_DOMAIN_PAYLOAD_BYTES_CEILING):
        raise ValueError(
            f"Domain {dom_key!r} ({enum_name}) max_payload_bytes={max_bytes!r} "
            f"must be in 256..{_MAX_DOMAIN_PAYLOAD_BYTES_CEILING}"
        )


def _validate_capabilities(schema: dict[str, Any]) -> dict[str, int]:
    caps = schema.get("capabilities")
    if not isinstance(caps, dict) or not caps:
        raise ValueError("protocol/latter_v1.json must declare a non-empty 'capabilities' map")
    seen_bits: set[int] = set()
    out: dict[str, int] = {}
    for key, raw_bit in caps.items():
        if not isinstance(key, str) or not _CPP_IDENT_RE.fullmatch(key):
            raise ValueError(f"Invalid capability identifier {key!r}")
        if not _is_strict_int(raw_bit) or not (0 <= raw_bit <= 31):
            raise ValueError(f"capabilities.{key} bit must be integer in 0..31, got {raw_bit!r}")
        if raw_bit in seen_bits:
            raise ValueError(f"Duplicate capability bit {raw_bit} for {key!r}")
        seen_bits.add(raw_bit)
        out[key] = raw_bit
    for required in ("json_v1", "hkdf_pin"):
        if required not in out:
            raise ValueError(f"capabilities missing required core bit {required!r}")
    return out


def _validate_nvs_tlv(schema: dict[str, Any]) -> tuple[int, dict[str, int]]:
    nvs_tlv = schema.get("nvs_tlv")
    if not isinstance(nvs_tlv, dict):
        raise ValueError("protocol/latter_v1.json must declare a 'nvs_tlv' object")
    fmt_ver = nvs_tlv.get("format_version")
    if not _is_strict_int(fmt_ver) or not (1 <= fmt_ver <= 0xFFFF):
        raise ValueError(f"nvs_tlv.format_version must be in 1..65535, got {fmt_ver!r}")
    raw_tags = nvs_tlv.get("internal_tags")
    if not isinstance(raw_tags, dict) or not raw_tags:
        raise ValueError("nvs_tlv.internal_tags must be a non-empty object")
    out: dict[str, int] = {}
    seen_ids: set[int] = set()
    for name, tid in raw_tags.items():
        _assert_cpp_ident(str(name), f"nvs_tlv.internal_tags.{name}")
        if not _is_strict_int(tid) or not (1 <= tid <= 0x00FF):
            raise ValueError(f"nvs_tlv.internal_tags.{name} must be in 1..255, got {tid!r}")
        if tid in seen_ids:
            raise ValueError(f"Duplicate NVS internal tag ID {tid} for {name!r}")
        seen_ids.add(tid)
        out[str(name)] = int(tid)
    required_internal = (
        "defaults_seeded",
        "prefs_seq",
        "dirty_mask",
        "speaker_volume_pct",
        "custom_theme_rgb",
        "ble_beacon_enabled",
        "tools_items",
        "games_items",
    )
    for req in required_internal:
        if req not in out:
            raise ValueError(f"nvs_tlv.internal_tags missing required key {req!r}")
    return int(fmt_ver), out


def validate_schema_compat(baseline: dict[str, Any], current: dict[str, Any]) -> list[str]:
    """Check forward-compatibility against a prior released schema when min_protocol_rev is unchanged."""
    errors: list[str] = []
    cur_min = int(current.get("min_protocol_rev", 1))
    base_rev = int(baseline.get("protocol_rev", 1))
    if cur_min <= base_rev:
        base_domains = baseline.get("domains") or {}
        cur_domains = current.get("domains") or {}
        for dom_name, base_dom in base_domains.items():
            if dom_name not in cur_domains:
                errors.append(f"[COMPAT] Removed domain {dom_name!r} without bumping min_protocol_rev")
                continue
            cur_fields = {f["name"]: f for f in cur_domains[dom_name].get("fields", [])}
            for bf in base_dom.get("fields", []):
                fname = bf["name"]
                if fname not in cur_fields:
                    errors.append(
                        f"[COMPAT] Removed field {dom_name}.{fname} without bumping min_protocol_rev"
                    )
                elif cur_fields[fname].get("type") != bf.get("type"):
                    errors.append(
                        f"[COMPAT] Changed type of {dom_name}.{fname} "
                        f"({bf.get('type')} -> {cur_fields[fname].get('type')}) without bumping min_protocol_rev"
                    )

    # NVS TLV ID immutability check (unless nvs_tlv.format_version was explicitly bumped)
    base_nvs = baseline.get("nvs_tlv") or {}
    cur_nvs = current.get("nvs_tlv") or {}
    if int(cur_nvs.get("format_version", 1)) <= int(base_nvs.get("format_version", 1)):
        base_tags: dict[int, tuple[str, str]] = {
            int(tid): (f"internal:{k}", "internal")
            for k, tid in (base_nvs.get("internal_tags") or {}).items()
        }
        for spec in baseline.get("device_pref_specs") or []:
            if spec.get("tlv_id") is not None:
                base_tags[int(spec["tlv_id"])] = (str(spec["key"]), str(spec["domain"]))
        cur_tags: dict[int, tuple[str, str]] = {
            int(tid): (f"internal:{k}", "internal")
            for k, tid in (cur_nvs.get("internal_tags") or {}).items()
        }
        for spec in current.get("device_pref_specs") or []:
            if spec.get("tlv_id") is not None:
                cur_tags[int(spec["tlv_id"])] = (str(spec["key"]), str(spec["domain"]))
        for tid, (b_key, b_dom) in sorted(base_tags.items()):
            if tid in cur_tags and cur_tags[tid] != (b_key, b_dom):
                c_key, c_dom = cur_tags[tid]
                errors.append(
                    f"[COMPAT] NVS TLV tag {tid} reassigned or changed type "
                    f"({b_key}/{b_dom} -> {c_key}/{c_dom}) without bumping nvs_tlv.format_version"
                )
    return errors


def validate_schema(schema: dict[str, Any]) -> None:
    """Validate structural, ownership-split, JSON envelope, limits, budgets, RouteId, and pref-spec invariants."""
    forbidden = sorted(_FORBIDDEN_CORE_TOP_KEYS.intersection(schema.keys()))
    if forbidden:
        raise ValueError(
            f"protocol/latter_v1.json must not contain HA/Studio-owned top-level keys {forbidden} "
            "(owned by ha-latter/custom_components/latter/studio_contract.json)"
        )

    if schema.get("wire_encoding") != "json":
        raise ValueError(f"protocol/latter_v1.json must set wire_encoding='json', got {schema.get('wire_encoding')!r}")
    for retired in ("separator", "record_separator"):
        if retired in schema:
            raise ValueError(f"protocol/latter_v1.json must not declare retired delimiter key {retired!r}")

    proto_rev = schema.get("protocol_rev")
    min_proto_rev = schema.get("min_protocol_rev")
    if not _is_strict_int(proto_rev) or proto_rev < 1:
        raise ValueError(f"protocol_rev must be a positive integer, got {proto_rev!r}")
    if not _is_strict_int(min_proto_rev) or not (1 <= min_proto_rev <= proto_rev):
        raise ValueError(f"min_protocol_rev ({min_proto_rev!r}) must be in 1..protocol_rev ({proto_rev})")

    _validate_capabilities(schema)
    _, internal_tlv_tags = _validate_nvs_tlv(schema)
    _validate_limits(schema)

    header_fields = schema.get("header") or []
    header_names = [str(hf.get("name") or "") for hf in header_fields]
    if header_names != ["v", "e", "r", "d"]:
        raise ValueError(f"Expected JSON envelope header fields ['v', 'e', 'r', 'd'], got {header_names}")
    for hf in header_fields:
        if "index" in hf:
            raise ValueError(f"Header field {hf['name']!r} must not declare retired positional 'index'")
        _assert_cpp_ident(str(hf["cpp_enum"]), "header.cpp_enum")

    _validate_catalogs(schema)

    domains = schema.get("domains") or {}
    if not domains:
        raise ValueError("Schema domains map must not be empty")
    for dom_key, dom in domains.items():
        if "entity_suffix" in dom:
            raise ValueError(
                f"Domain {dom_key!r} must not declare retired v2.x 'entity_suffix'"
            )
        enum_name = _assert_cpp_ident(str(dom["cpp_enum_name"]), f"domains.{dom_key}.cpp_enum_name")
        fields = dom.get("fields") or []
        if not fields:
            raise ValueError(f"Domain {dom_key!r} ({enum_name}) must declare at least one body field")
        _validate_domain_budgets(dom_key, enum_name, dom, len(fields))
        seen_names: set[str] = set()
        seen_enums: set[str] = set()
        for f in fields:
            if "index" in f:
                raise ValueError(
                    f"Domain {dom_key!r} field {f.get('name')!r} must not declare retired positional 'index'"
                )
            fname = str(f.get("name") or "")
            if not fname or fname in seen_names:
                raise ValueError(f"Domain {dom_key!r} has missing or duplicate field name {fname!r}")
            seen_names.add(fname)
            enum_ident = _assert_cpp_ident(str(f["cpp_enum"]), f"domains.{dom_key}.{fname}.cpp_enum")
            if enum_ident in seen_enums:
                raise ValueError(f"Domain {dom_key!r} has duplicate cpp_enum {enum_ident!r}")
            seen_enums.add(enum_ident)

    pref_specs = schema.get("device_pref_specs") or []
    if not isinstance(pref_specs, list) or not pref_specs:
        raise ValueError("Schema device_pref_specs must be a non-empty list")
    device_prefs_fields = {
        str(f["name"]): str(f["cpp_enum"])
        for f in (domains.get("device_prefs") or {}).get("fields", [])
    }
    seen_keys: set[str] = set()
    seen_pascals: set[str] = set()
    seen_tlv_ids: set[int] = set(internal_tlv_tags.values())
    pref_specs_by_key: dict[str, dict[str, Any]] = {}
    for spec in pref_specs:
        _validate_pref_spec(spec, device_prefs_fields, seen_keys, seen_pascals)
        key = str(spec["key"])
        tid = spec["tlv_id"]
        if key in _VOLATILE_PREF_KEYS:
            if tid is not None:
                raise ValueError(f"Volatile pref {key!r} must have tlv_id=null, got {tid!r}")
        else:
            if not _is_strict_int(tid) or not (256 <= tid <= 0xFFFF):
                raise ValueError(f"Persisted pref {key!r} tlv_id must be in 256..65535, got {tid!r}")
            if tid in seen_tlv_ids:
                raise ValueError(f"Duplicate NVS tlv_id {tid} on pref {key!r}")
            seen_tlv_ids.add(int(tid))
        pref_specs_by_key[key] = spec
    _validate_wake_word_presets(schema, pref_specs_by_key)


def _append_pref_contracts_cpp(
    lines: list[str],
    pref_specs: list[dict[str, Any]],
    device_prefs_fields: dict[str, str],
) -> None:
    """Emit zero-allocation C++20 constexpr pref option arrays, defaults, bounds, and lookup helpers."""
    lines.extend(
        [
            "enum class PrefContractDomain : uint8_t {",
            "  SELECT = 0,",
            "  SWITCH = 1,",
            "  NUMBER = 2,",
            "  TEXT = 3,",
            "};",
            "",
            "enum class PrefContractCap : uint8_t {",
            "  ALWAYS = 0,",
            "  IMU = 1,",
            "  BATTERY = 2,",
            "  BEACON_BATTERY = 3,",
            "  HW_JPEG = 4,",
            "};",
            "",
        ]
    )

    table_rows: list[str] = []
    for spec in pref_specs:
        key = str(spec["key"])
        pascal = _pascal_case(key)
        domain = str(spec["domain"])
        cap_enum = _PREF_CAP_ENUM[str(spec["capability"])]
        field_enum = device_prefs_fields[key]

        if domain == "select":
            options: list[str] = [str(o) for o in spec["options"]]
            default_str = str(spec["default"])
            default_idx = options.index(default_str)
            opts_ident = _assert_cpp_ident(f"kPrefOpts{pascal}", f"pref_opts.{key}")
            def_idx_ident = _assert_cpp_ident(f"kPrefDefault{pascal}Idx", f"pref_default_idx.{key}")
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            opts_csv = ", ".join(_cpp_str(o) for o in options)
            lines.append(
                f"inline constexpr std::array<std::string_view, {len(options)}> {opts_ident} = {{{{{opts_csv}}}}};"
            )
            lines.append(f"inline constexpr uint8_t {def_idx_ident} = {default_idx}U;")
            lines.append(f"inline constexpr std::string_view {def_ident} = {_cpp_str(default_str)};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {_cpp_str(key)}, PrefContractDomain::SELECT, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{{opts_ident}}}, "
                f"{def_ident}, false, {default_idx}, {def_idx_ident}, false, 0, 0, 0}},"
            )
        elif domain == "switch":
            default_bool = bool(spec["default"])
            bool_lit = "true" if default_bool else "false"
            wire_str = '"1"' if default_bool else '"0"'
            int_val = 1 if default_bool else 0
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            lines.append(f"inline constexpr bool {def_ident} = {bool_lit};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {_cpp_str(key)}, PrefContractDomain::SWITCH, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"{wire_str}, {def_ident}, {int_val}, 0U, false, 0, 0, 0}},"
            )
        elif domain == "number":
            def_i = int(spec["default"])
            min_i = int(spec["min"])
            max_i = int(spec["max"])
            step_i = int(spec["step"])
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            min_ident = _assert_cpp_ident(f"kPrefMin{pascal}", f"pref_min.{key}")
            max_ident = _assert_cpp_ident(f"kPrefMax{pascal}", f"pref_max.{key}")
            step_ident = _assert_cpp_ident(f"kPrefStep{pascal}", f"pref_step.{key}")
            lines.append(
                f"inline constexpr int32_t {def_ident} = {def_i};  "
                f"// [{min_i}..{max_i}, step {step_i}]"
            )
            lines.append(f"inline constexpr int32_t {min_ident} = {min_i};")
            lines.append(f"inline constexpr int32_t {max_ident} = {max_i};")
            lines.append(f"inline constexpr int32_t {step_ident} = {step_i};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {_cpp_str(key)}, PrefContractDomain::NUMBER, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"{_cpp_str(def_i)}, false, {def_ident}, 0U, true, {min_ident}, {max_ident}, {step_ident}}},"
            )
        else:  # text
            default_str = str(spec["default"])
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            lines.append(f"inline constexpr std::string_view {def_ident} = {_cpp_str(default_str)};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {_cpp_str(key)}, PrefContractDomain::TEXT, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"{def_ident}, false, 0, 0U, false, 0, 0, 0}},"
            )

    lines.extend(
        [
            "",
            "struct PrefContractSpec {",
            "  DevicePrefsField field;",
            "  std::string_view key;",
            "  PrefContractDomain domain;",
            "  PrefContractCap capability;",
            "  std::span<const std::string_view> options;",
            "  std::string_view default_str;",
            "  bool default_bool;",
            "  int32_t default_int;",
            "  uint8_t default_option_idx;",
            "  bool has_bounds;",
            "  int32_t min_val;",
            "  int32_t max_val;",
            "  int32_t step;",
            "};",
            "",
            f"inline constexpr std::array<PrefContractSpec, {len(table_rows)}> kPrefContractSpecs = {{{{",
            *table_rows,
            "}};",
            "",
            "inline constexpr const PrefContractSpec *find_pref_contract(std::string_view key) noexcept {",
            "  for (const auto &spec : kPrefContractSpecs) {",
            "    if (spec.key == key) return &spec;",
            "  }",
            "  return nullptr;",
            "}",
            "",
            "inline constexpr const PrefContractSpec *find_pref_contract(DevicePrefsField field) noexcept {",
            "  for (const auto &spec : kPrefContractSpecs) {",
            "    if (spec.field == field) return &spec;",
            "  }",
            "  return nullptr;",
            "}",
            "",
            "inline constexpr int find_pref_option_index(std::span<const std::string_view> options,",
            "                                            std::string_view value) noexcept {",
            "  for (size_t i = 0; i < options.size(); ++i) {",
            "    if (options[i] == value) return static_cast<int>(i);",
            "  }",
            "  return -1;",
            "}",
            "",
            "inline constexpr int find_pref_option_index(const PrefContractSpec &spec,",
            "                                            std::string_view value) noexcept {",
            "  return find_pref_option_index(spec.options, value);",
            "}",
            "",
            "inline constexpr std::string_view pref_option_at_clamped(std::span<const std::string_view> options,",
            "                                                         size_t idx,",
            "                                                         size_t fallback = 0U) noexcept {",
            "  if (options.empty()) return {};",
            "  if (idx < options.size()) return options[idx];",
            "  return options[(fallback < options.size()) ? fallback : 0U];",
            "}",
            "",
            "inline constexpr std::string_view pref_option_at_clamped(const PrefContractSpec &spec,",
            "                                                         size_t idx) noexcept {",
            "  return pref_option_at_clamped(spec.options, idx, spec.default_option_idx);",
            "}",
            "",
            "inline constexpr int32_t clamp_pref_number(const PrefContractSpec &spec, int32_t value) noexcept {",
            "  if (!spec.has_bounds) return value;",
            "  if (value < spec.min_val) return spec.min_val;",
            "  if (value > spec.max_val) return spec.max_val;",
            "  return value;",
            "}",
            "",
        ]
    )


def _append_limits_and_presets_cpp(lines: list[str], schema: dict[str, Any]) -> None:
    """Emit single-source C++20 constexpr protocol limits, domain byte budgets, and wake-word presets."""
    limits: dict[str, int] = schema["limits"]
    lines.append("// Single-source wire & firmware contract limits (protocol/latter_v1.json['limits'])")
    for key, val in limits.items():
        ident = _assert_cpp_ident(f"kLimit{_pascal_case(key)}", f"limits.{key}")
        lines.append(f"inline constexpr int {ident} = {int(val)};")
    # Exact worst-case NUL-terminated buffer size for world_clocks_spec:
    # N * (label_max + '|' + iana_max) + (N - 1) * ';' + '\0'
    wc_n = int(limits["world_clocks_max"])
    wc_lbl = int(limits["clock_label_max_bytes"])
    wc_iana = int(limits["iana_zone_max_bytes"])
    wc_buf = wc_n * (wc_lbl + 1 + wc_iana) + max(0, wc_n - 1) + 1
    wc_buf_aligned = ((wc_buf + 3) // 4) * 4
    lines.append(
        f"inline constexpr size_t kLimitWorldClocksSpecMinBytes = {wc_buf}U;  "
        "// exact worst-case 4-clock wire length + NUL"
    )
    lines.append(
        f"inline constexpr size_t kLimitWorldClocksSpecBufBytes = {wc_buf_aligned}U;  "
        "// 4-byte aligned NVS POD buffer"
    )
    lines.append("")

    lines.append("// Per-domain single-frame UTF-8 byte budgets (protocol/latter_v1.json['domains'])")
    for dom_key, dom in schema["domains"].items():
        ident = _assert_cpp_ident(f"kDomainMaxPayloadBytes{_pascal_case(dom_key)}", f"domains.{dom_key}")
        lines.append(f"inline constexpr size_t {ident} = {int(dom['max_payload_bytes'])}U;")
    lines.append("")

    lines.append("// Canonical per-model micro_wake_word sensitivity presets (protocol/latter_v1.json['wake_word_presets'])")
    lines.extend(
        [
            "struct WakeWordPresetCutoffs {",
            "  uint8_t slightly;",
            "  uint8_t moderately;",
            "  uint8_t very;",
            "};",
        ]
    )
    for preset in schema["wake_word_presets"]:
        pid_pascal = _pascal_case(str(preset["id"]))
        for mode_key, mode_pascal in (("standalone", "Standalone"), ("verified", "Verified")):
            tmap = preset[mode_key]
            ident = _assert_cpp_ident(
                f"kWakeWord{mode_pascal}{pid_pascal}",
                f"wake_word_presets.{preset['id']}.{mode_key}",
            )
            lines.append(
                f"inline constexpr WakeWordPresetCutoffs {ident} = "
                f"{{{int(tmap['Slightly sensitive'])}U, {int(tmap['Moderately sensitive'])}U, {int(tmap['Very sensitive'])}U}};"
            )
    lines.append("")


def build_cpp_header(schema: dict[str, Any]) -> str:
    """Render include/latter_protocol.h from protocol/latter_v1.json."""
    validate_schema(schema)
    ver = int(schema["contract_version"])
    proto_rev = int(schema["protocol_rev"])
    min_proto_rev = int(schema["min_protocol_rev"])
    caps: dict[str, int] = schema["capabilities"]
    domains = schema["domains"]
    defaults = schema.get("defaults") or {}

    lines: list[str] = [
        "#pragma once",
        "// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <span>",
        "#include <string_view>",
        "",
        "namespace latter_core {",
        "",
        f"static constexpr int kProtocolContractVersion = {ver};",
        f"static constexpr int kProtocolRev = {proto_rev};",
        f"static constexpr int kMinProtocolRev = {min_proto_rev};",
        "",
        "// Protocol capability bitmasks (advertised in device_hello manifest['proto_caps'])",
    ]
    for cap_key, bit in caps.items():
        ident = _assert_cpp_ident(f"kProtoCap{_pascal_case(cap_key)}", f"capabilities.{cap_key}")
        lines.append(f"inline constexpr uint32_t {ident} = (1U << {int(bit)}U);")
    lines.append(
        "inline constexpr uint32_t kFirmwareProtoCapsMask = "
        "kProtoCapJsonV1 | kProtoCapHkdfPin | kProtoCapIconCache | kProtoCapMultiTouch | kProtoCapTwoWayAudio;"
    )
    lines.append("")

    _append_limits_and_presets_cpp(lines, schema)

    # Shared defaults (one definition for both repos): kDefault<Name> string constants.
    for key, value in defaults.items():
        const_ident = _assert_cpp_ident(f"kDefault{_pascal_case(key)}", f"defaults.{key}")
        lines.append(f"static constexpr const char *{const_ident} = {_cpp_str(value)};  // defaults.{key}")
    if defaults:
        lines.append("")

    shortcut_routes = (schema.get("catalogs") or {}).get("shortcut_routes") or []
    if shortcut_routes:
        lines.extend(
            [
                "enum class ShortcutRouteCap : uint8_t {",
                "  NONE = 0,",
                "  ROUND = 1,",
                "  IMU = 2,",
                "  NO_IMU = 3,",
                "};",
                "",
                "enum class RouteId : uint8_t {",
                "  NONE = 0,",
            ]
        )
        route_idents: list[str] = []
        for idx, r in enumerate(shortcut_routes, start=1):
            ident = _assert_cpp_ident(
                str(r["token"]).upper().replace(":", "_").replace("-", "_"),
                f"shortcut_routes[{idx}]",
            )
            route_idents.append(ident)
            lines.append(f"  {ident} = {idx},")
        lines.extend(
            [
                f"  SETTINGS_ROOT = {_SETTINGS_ROOT_ROUTE_ID},",
                "};",
                "",
                "struct ShortcutRouteSpec {",
                "  RouteId id;",
                "  const char *token;",
                "  const char *label;",
                "  bool dock_only;",
                "  ShortcutRouteCap cap;",
                "};",
                "",
                "inline constexpr ShortcutRouteSpec kShortcutRoutes[] = {",
            ]
        )
        cap_map = {"round": "ROUND", "imu": "IMU", "no_imu": "NO_IMU"}
        for ident, r in zip(route_idents, shortcut_routes, strict=True):
            dock_only = "true" if r.get("dock_only") else "false"
            cap_enum = cap_map.get(str(r.get("capability") or "").lower(), "NONE")
            lines.append(
                f"    {{RouteId::{ident}, {_cpp_str(r['token'])}, {_cpp_str(r['label'])}, "
                f"{dock_only}, ShortcutRouteCap::{cap_enum}}},"
            )
        lines.extend(["};", ""])

    for dom_key, dom in domains.items():
        enum_name = dom["cpp_enum_name"]
        fields = dom["fields"]
        seen_enums: set[str] = {"COUNT"}
        lines.append(f"// Domain: {dom_key}")
        lines.append(f"enum class {enum_name} : size_t {{")
        for idx, f in enumerate(fields):
            ident = str(f["cpp_enum"])
            if ident in seen_enums:
                raise ValueError(f"Duplicate enum identifier '{ident}' in {enum_name}")
            seen_enums.add(ident)
            lines.append(f"  {ident} = {idx},  // {f['name']} ({f['type']})")
        lines.extend([f"  COUNT = {len(fields)}", "};", ""])

    device_prefs_fields = {
        str(f["name"]): str(f["cpp_enum"])
        for f in domains["device_prefs"]["fields"]
    }
    _append_pref_contracts_cpp(lines, schema["device_pref_specs"], device_prefs_fields)

    lines.extend(
        [
            "}  // namespace latter_core",
            "",
            "namespace latter_rpc {",
            "",
            "enum class SlotChannel : uint8_t {",
            "  MUSIC = 0,",
            "  AREA_LIST = 1,",
            "  AREA_ENTITIES = 2,",
            "  CALENDAR = 3,",
            "  COUNT = 4,",
            "};",
            "",
            "}  // namespace latter_rpc",
            "",
        ]
    )
    return "\n".join(lines)


def build_prefs_codec_header(schema: dict[str, Any]) -> str:
    """Render include/latter_prefs_codec.h with immutable NVS TLV tags and table-driven PrefKey codec rows."""
    validate_schema(schema)
    nvs_tlv = schema["nvs_tlv"]
    fmt_ver = int(nvs_tlv["format_version"])
    internal_tags: dict[str, int] = {str(k): int(v) for k, v in nvs_tlv["internal_tags"].items()}
    spec_by_key: dict[str, dict[str, Any]] = {str(s["key"]): s for s in schema["device_pref_specs"]}

    # Verify _PREF_KEY_ORDER covers every persisted device_pref_spec plus the 4 non-spec persisted PrefKeys.
    expected_persisted = {k for k, s in spec_by_key.items() if s["tlv_id"] is not None} | {
        "ble_beacon_enabled",
        "tools_items",
        "games_items",
        "theme_color_hex",
    }
    ordered_keys = {k for _e, k in _PREF_KEY_ORDER}
    if ordered_keys != expected_persisted:
        missing = sorted(expected_persisted - ordered_keys)
        extra = sorted(ordered_keys - expected_persisted)
        raise ValueError(
            f"_PREF_KEY_ORDER drift against protocol/latter_v1.json (missing={missing}, extra={extra})"
        )

    lines: list[str] = [
        "#pragma once",
        "// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <span>",
        "#include <string_view>",
        "",
        '#include "state/state_prefs.h"',
        "",
        "namespace latter_core {",
        "",
        "static constexpr uint32_t kNvsPrefsTlvMagic = 0x4C505456U;  // \"LPTV\"",
        f"static constexpr uint16_t kNvsPrefsTlvFormatVersion = {fmt_ver}U;",
        "static constexpr size_t kNvsPrefsMaxBlobBytes = 2048U;",
        "",
        "enum class NvsPrefTag : uint16_t {",
        "  NONE = 0U,",
    ]
    for name, tid in sorted(internal_tags.items(), key=lambda kv: kv[1]):
        enum_id = _assert_cpp_ident(name.upper(), f"nvs_tlv.internal_tags.{name}")
        lines.append(f"  {enum_id} = {tid}U,")
    for spec in sorted(
        (s for s in schema["device_pref_specs"] if s["tlv_id"] is not None),
        key=lambda s: int(s["tlv_id"]),
    ):
        enum_id = _assert_cpp_ident(str(spec["key"]).upper(), f"device_pref_specs.{spec['key']}.tlv_id")
        lines.append(f"  {enum_id} = {int(spec['tlv_id'])}U,")
    lines.extend(
        [
            "};",
            "",
            "enum class PrefCodecKind : uint8_t {",
            "  ENUM_U8 = 0,",
            "  BOOL = 1,",
            "  NUM_U8 = 2,",
            "  CSTR = 3,",
            "  ALARMS = 4,",
            "  THEME_RGB = 5,",
            "};",
            "",
            "enum class PrefTextNorm : uint8_t {",
            "  NONE = 0,",
            "  WORLD_CLOCKS = 1,",
            "  CLOCK_LABEL = 2,",
            "  TOOLS_CSV = 3,",
            "  GAMES_CSV = 4,",
            "};",
            "",
            "static constexpr uint8_t kPrefFlagNone              = 0U;",
            "static constexpr uint8_t kPrefFlagClampImuPickup    = 1U << 0;",
            "static constexpr uint8_t kPrefFlagClampBattHibernate = 1U << 1;",
            "static constexpr uint8_t kPrefFlagCoerceStartScreen = 1U << 2;",
            "static constexpr uint8_t kPrefFlagClampHwJpegDoorbell = 1U << 3;",
            "static constexpr uint8_t kPrefFlagSnapLookahead     = 1U << 4;",
            "static constexpr uint8_t kPrefFlagZeroOr1To100      = 1U << 5;",
            "static constexpr uint8_t kPrefFlagAllowEmpty        = 1U << 6;",
            "static constexpr uint8_t kPrefFlagHomeScreenCoerce  = 1U << 7;",
            "",
            "struct PrefCodecRow {",
            "  PrefKey key;",
            "  NvsPrefTag tag;",
            "  PrefCodecKind kind;",
            "  PrefTextNorm text_norm;",
            "  uint16_t offset;",
            "  uint16_t capacity;",
            "  std::span<const std::string_view> options;",
            "  uint8_t default_idx;",
            "  int32_t default_int;",
            "  int32_t min_val;",
            "  int32_t max_val;",
            "  uint32_t effects_mask;",
            "  uint8_t flags;",
            "};",
            "",
            "inline constexpr std::array<PrefCodecRow, static_cast<size_t>(PrefKey::COUNT)> kPrefCodecTable = {{",
        ]
    )

    for pref_enum, key in _PREF_KEY_ORDER:
        eff_cpp = _PREF_EFFECTS_CPP.get(key, "kPrefEffectNone")
        flags_cpp = _PREF_FLAGS_CPP.get(key, "kPrefFlagNone")
        if key == "ble_beacon_enabled":
            row = (
                f"    {{PrefKey::{pref_enum}, NvsPrefTag::BLE_BEACON_ENABLED, PrefCodecKind::BOOL, "
                f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ble_beacon_enabled)), 0U, "
                f"std::span<const std::string_view>{{}}, 0U, 0, 0, 1, {eff_cpp}, {flags_cpp}}},"
            )
        elif key == "tools_items":
            row = (
                f"    {{PrefKey::{pref_enum}, NvsPrefTag::TOOLS_ITEMS, PrefCodecKind::CSTR, "
                f"PrefTextNorm::TOOLS_CSV, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, tools_items)), "
                f"static_cast<uint16_t>(sizeof(PersistedDevicePrefs::tools_items)), "
                f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
            )
        elif key == "games_items":
            row = (
                f"    {{PrefKey::{pref_enum}, NvsPrefTag::GAMES_ITEMS, PrefCodecKind::CSTR, "
                f"PrefTextNorm::GAMES_CSV, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, games_items)), "
                f"static_cast<uint16_t>(sizeof(PersistedDevicePrefs::games_items)), "
                f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
            )
        elif key == "theme_color_hex":
            row = (
                f"    {{PrefKey::{pref_enum}, NvsPrefTag::CUSTOM_THEME_RGB, PrefCodecKind::THEME_RGB, "
                f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, custom_theme_rgb)), 0U, "
                f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
            )
        else:
            spec = spec_by_key[key]
            dom = str(spec["domain"])
            pascal = _pascal_case(key)
            tag_id = key.upper()
            if dom == "select":
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::ENUM_U8, "
                    f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, {key})), 0U, "
                    f"std::span<const std::string_view>{{kPrefOpts{pascal}}}, kPrefDefault{pascal}Idx, "
                    f"0, 0, 0, {eff_cpp}, {flags_cpp}}},"
                )
            elif dom == "switch":
                def_i = 1 if bool(spec["default"]) else 0
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::BOOL, "
                    f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, {key})), 0U, "
                    f"std::span<const std::string_view>{{}}, 0U, {def_i}, 0, 1, {eff_cpp}, {flags_cpp}}},"
                )
            elif dom == "number":
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::NUM_U8, "
                    f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, {key})), 0U, "
                    f"std::span<const std::string_view>{{}}, 0U, kPrefDefault{pascal}, "
                    f"kPrefMin{pascal}, kPrefMax{pascal}, {eff_cpp}, {flags_cpp}}},"
                )
            elif key == "alarms_summary":
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::ALARMS, "
                    f"PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, alarms)), 0U, "
                    f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
                )
            elif key == "world_clocks":
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::CSTR, "
                    f"PrefTextNorm::WORLD_CLOCKS, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, world_clocks_spec)), "
                    f"static_cast<uint16_t>(sizeof(PersistedDevicePrefs::world_clocks_spec)), "
                    f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
                )
            elif key == "local_clock_label":
                row = (
                    f"    {{PrefKey::{pref_enum}, NvsPrefTag::{tag_id}, PrefCodecKind::CSTR, "
                    f"PrefTextNorm::CLOCK_LABEL, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, local_clock_label)), "
                    f"static_cast<uint16_t>(sizeof(PersistedDevicePrefs::local_clock_label)), "
                    f"std::span<const std::string_view>{{}}, 0U, 0, 0, 0, {eff_cpp}, {flags_cpp}}},"
                )
            else:
                raise ValueError(f"Unhandled text pref {key!r} in build_prefs_codec_header()")
        lines.append(row)

    lines.extend(
        [
            "}};",
            "",
            "inline constexpr bool validate_pref_codec_table_order_() noexcept {",
            "  for (size_t i = 0; i < kPrefCodecTable.size(); ++i) {",
            "    if (static_cast<size_t>(kPrefCodecTable[i].key) != i) return false;",
            "  }",
            "  return true;",
            "}",
            "static_assert(validate_pref_codec_table_order_(),",
            '              "kPrefCodecTable must be indexed 1:1 by PrefKey.");',
            "",
            "inline constexpr const PrefCodecRow *find_pref_codec_by_key(PrefKey key) noexcept {",
            "  const size_t idx = static_cast<size_t>(key);",
            "  return (idx < kPrefCodecTable.size()) ? &kPrefCodecTable[idx] : nullptr;",
            "}",
            "",
            "inline constexpr const PrefCodecRow *find_pref_codec_by_tag(uint16_t tag) noexcept {",
            "  for (const auto &row : kPrefCodecTable) {",
            "    if (static_cast<uint16_t>(row.tag) == tag) return &row;",
            "  }",
            "  return nullptr;",
            "}",
            "",
            "}  // namespace latter_core",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify generated files match protocol/latter_v1.json without modifying disk.",
    )
    parser.add_argument(
        "--require-sibling",
        action="store_true",
        help="Fail when the sibling ha-latter repository directory is missing.",
    )
    parser.add_argument(
        "--check-compat",
        type=Path,
        default=None,
        help="Verify forward-compatibility against a prior released protocol_v1.json file.",
    )
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    schema_path = repo_root / "protocol" / "latter_v1.json"
    header_path = repo_root / "include" / "latter_protocol.h"
    prefs_codec_path = repo_root / "include" / "latter_prefs_codec.h"

    sibling_ha = repo_root.parent / "ha-latter"
    ha_json_path = sibling_ha / "custom_components" / "latter" / "protocol_v1.json"

    if args.require_sibling and not sibling_ha.is_dir():
        print(f"[PROTOCOL DRIFT] Required sibling repository not found: {sibling_ha}", file=sys.stderr)
        return 1

    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    validate_schema(schema)
    if args.check_compat is not None:
        baseline = json.loads(args.check_compat.read_text(encoding="utf-8"))
        compat_errs = validate_schema_compat(baseline, schema)
        if compat_errs:
            for err in compat_errs:
                print(err, file=sys.stderr)
            return 1
    raw_json_bytes = schema_path.read_bytes()
    expected_header = build_cpp_header(schema)
    expected_prefs_codec = build_prefs_codec_header(schema)

    if args.check:
        ok = True
        if not header_path.is_file() or header_path.read_text(encoding="utf-8") != expected_header:
            print(f"[PROTOCOL DRIFT] {header_path} is out of date with {schema_path}", file=sys.stderr)
            ok = False
        if not prefs_codec_path.is_file() or prefs_codec_path.read_text(encoding="utf-8") != expected_prefs_codec:
            print(f"[PROTOCOL DRIFT] {prefs_codec_path} is out of date with {schema_path}", file=sys.stderr)
            ok = False
        if sibling_ha.is_dir() and (
            not ha_json_path.is_file() or ha_json_path.read_bytes() != raw_json_bytes
        ):
            print(f"[PROTOCOL DRIFT] {ha_json_path} is out of sync with {schema_path}", file=sys.stderr)
            ok = False
        return 0 if ok else 1

    header_path.write_text(expected_header, encoding="utf-8", newline="\n")
    print(f"Generated {header_path.name} from {schema_path.name}")
    prefs_codec_path.write_text(expected_prefs_codec, encoding="utf-8", newline="\n")
    print(f"Generated {prefs_codec_path.name} from {schema_path.name}")

    if sibling_ha.is_dir():
        ha_json_path.parent.mkdir(parents=True, exist_ok=True)
        ha_json_path.write_bytes(raw_json_bytes)
        print(f"Synced {ha_json_path.name} to {sibling_ha.name}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
