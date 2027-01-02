#!/usr/bin/env python3
"""Generate include/latter_protocol.h, include/latter_prefs_codec.h, and sibling protocol_v1.json from protocol/latter_v1.json."""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path
from typing import Any, Final

_CPP_IDENT_RE: Final = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
_SNAKE_OPT_RE: Final = re.compile(r"^[a-z0-9_]+$")
_SETTINGS_ROOT_ROUTE_ID: Final = 250
_MAX_UINT8_OPTIONS: Final = 255
_MAX_DOMAIN_PAYLOAD_BYTES_CEILING: Final = 32768
_WAKE_WORD_PRESET_LEVELS: Final[tuple[str, ...]] = (
    "slightly_sensitive",
    "moderately_sensitive",
    "very_sensitive",
)

_FORBIDDEN_CORE_TOP_KEYS: Final[frozenset[str]] = frozenset(
    {"studio_contract", "ha_services", "world_clock_zones", "world_clock_aliases", "catalog_ui", "device_pref_ui"}
)
_ALLOWED_SHORTCUT_ROUTE_KEYS: Final[frozenset[str]] = frozenset(
    {"token", "label", "dock_only", "capability"}
)
_ALLOWED_NON_FW_CATALOG_KEYS: Final[frozenset[str]] = frozenset({"token", "capability"})
_REQUIRED_PREF_SPEC_KEYS: Final[frozenset[str]] = frozenset(
    {
        "key",
        "domain",
        "default",
        "options",
        "option_labels",
        "min",
        "max",
        "step",
        "capability",
        "tlv_id",
        "effects",
        "flags",
    }
)
_VOLATILE_PREF_KEYS: Final[frozenset[str]] = frozenset({"weather_sim_condition"})

_EFFECT_TOKEN_TO_CPP: Final[dict[str, str]] = {
    "wake_word_sync": "kPrefEffectWakeWordSync",
    "wake_word_sens": "kPrefEffectWakeWordSens",
    "brightness": "kPrefEffectBrightness",
    "sleep_timer": "kPrefEffectSleepTimer",
    "screensaver_change": "kPrefEffectScreensaverChange",
    "theme_preset": "kPrefEffectThemePreset",
    "power_policy": "kPrefEffectPowerPolicy",
    "redraw": "kPrefEffectRedraw",
    "nav_policy": "kPrefEffectNavPolicy",
    "bedtime": "kPrefEffectBedtime",
    "weather_sky": "kPrefEffectWeatherSky",
}

_FLAG_TOKEN_TO_CPP: Final[dict[str, str]] = {
    "clamp_imu_pickup": "kPrefFlagClampImuPickup",
    "clamp_batt_hibernate": "kPrefFlagClampBattHibernate",
    "coerce_start_screen": "kPrefFlagCoerceStartScreen",
    "clamp_hw_jpeg_doorbell": "kPrefFlagClampHwJpegDoorbell",
    "zero_or_1_to_100": "kPrefFlagZeroOr1To100",
    "allow_empty": "kPrefFlagAllowEmpty",
    "home_screen_coerce": "kPrefFlagHomeScreenCoerce",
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
_REQUIRED_ARCHETYPE_IDS: Final[tuple[str, ...]] = (
    "pocket_carry",
    "handhelds",
    "wearables",
    "wall_panels",
)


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


def _effects_cpp_expr(effects: list[str]) -> str:
    if not effects:
        return "kPrefEffectNone"
    return " | ".join(_EFFECT_TOKEN_TO_CPP[e] for e in effects)


def _flags_cpp_expr(flags: list[str]) -> str:
    if not flags:
        return "kPrefFlagNone"
    return " | ".join(_FLAG_TOKEN_TO_CPP[f] for f in flags)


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

    effects = spec["effects"]
    if not isinstance(effects, list) or any(e not in _EFFECT_TOKEN_TO_CPP for e in effects):
        raise ValueError(f"device_pref_specs[{key!r}].effects invalid: {effects!r}")
    flags = spec["flags"]
    if not isinstance(flags, list) or any(f not in _FLAG_TOKEN_TO_CPP for f in flags):
        raise ValueError(f"device_pref_specs[{key!r}].flags invalid: {flags!r}")

    options = spec["options"]
    opt_labels = spec["option_labels"]
    if not isinstance(options, list) or not isinstance(opt_labels, list):
        raise TypeError(f"device_pref_specs[{key!r}].options and option_labels must be lists")
    default = spec["default"]
    min_val, max_val, step = spec["min"], spec["max"], spec["step"]

    if domain == "select":
        if not options or len(options) > _MAX_UINT8_OPTIONS:
            raise ValueError(
                f"select pref {key!r} must have 1..{_MAX_UINT8_OPTIONS} options, got {len(options)}"
            )
        if not all(isinstance(o, str) and bool(_SNAKE_OPT_RE.fullmatch(o)) for o in options) or len(set(options)) != len(options):
            raise ValueError(f"select pref {key!r} options must be unique snake_case tokens ([a-z0-9_]+): {options!r}")
        if len(opt_labels) != len(options) or not all(isinstance(lbl, str) and bool(lbl.strip()) for lbl in opt_labels):
            raise ValueError(f"select pref {key!r} option_labels must match options 1:1 with non-empty display titles")
        if not isinstance(default, str) or default not in options:
            raise ValueError(f"select pref {key!r} default {default!r} must be in options")
        if any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"select pref {key!r} must have null min/max/step")
    elif domain == "switch":
        if not isinstance(default, bool):
            raise ValueError(f"switch pref {key!r} default must be bool, got {default!r}")
        if options or opt_labels or any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"switch pref {key!r} must have empty options/option_labels and null min/max/step")
    elif domain == "number":
        if not all(_is_strict_int(v) for v in (default, min_val, max_val, step)):
            raise ValueError(f"number pref {key!r} default/min/max/step must be integers")
        if not (min_val <= default <= max_val) or step <= 0:
            raise ValueError(
                f"number pref {key!r} invalid bounds min={min_val}, default={default}, max={max_val}, step={step}"
            )
        if options or opt_labels:
            raise ValueError(f"number pref {key!r} must have empty options/option_labels")
    else:  # text
        if not isinstance(default, str):
            raise ValueError(f"text pref {key!r} default must be str, got {default!r}")
        if options or opt_labels or any(v is not None for v in (min_val, max_val, step)):
            raise ValueError(f"text pref {key!r} must have empty options/option_labels and null min/max/step")


def _validate_archetype_defaults(
    schema: dict[str, Any],
    pref_specs_by_key: dict[str, dict[str, Any]],
) -> None:
    archetypes = schema.get("archetype_defaults")
    if not isinstance(archetypes, list) or not archetypes:
        raise ValueError("protocol/latter_v1.json must declare a non-empty 'archetype_defaults' list")
    ids = tuple(str(a.get("id") or "") for a in archetypes if isinstance(a, dict))
    if ids != _REQUIRED_ARCHETYPE_IDS:
        raise ValueError(f"archetype_defaults ids {ids!r} must equal {_REQUIRED_ARCHETYPE_IDS!r}")
    for entry in archetypes:
        aid = str(entry["id"])
        if not str(entry.get("name") or "").strip() or not str(entry.get("description") or "").strip():
            raise ValueError(f"archetype_defaults[{aid!r}] missing name or description")
        for map_key in ("prefs", "firmware_seed_prefs"):
            pmap = entry.get(map_key)
            if not isinstance(pmap, dict):
                raise ValueError(f"archetype_defaults[{aid!r}].{map_key} must be an object")
            for pkey, pval in pmap.items():
                if pkey not in pref_specs_by_key:
                    raise ValueError(f"archetype_defaults[{aid!r}].{map_key} references unknown pref {pkey!r}")
                spec = pref_specs_by_key[pkey]
                dom = spec["domain"]
                if dom == "select":
                    if not isinstance(pval, str) or pval not in spec["options"]:
                        raise ValueError(
                            f"archetype_defaults[{aid!r}].{map_key}[{pkey!r}]={pval!r} not in {spec['options']}"
                        )
                elif dom == "number":
                    if not _is_strict_int(pval) or not (int(spec["min"]) <= int(pval) <= int(spec["max"])):
                        raise ValueError(
                            f"archetype_defaults[{aid!r}].{map_key}[{pkey!r}]={pval!r} outside [{spec['min']}..{spec['max']}]"
                        )
                elif dom == "switch" and not isinstance(pval, bool):
                    raise ValueError(f"archetype_defaults[{aid!r}].{map_key}[{pkey!r}] must be bool")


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
    for required in ("icon_cache", "two_way_audio", "games"):
        if required not in out:
            raise ValueError(f"capabilities missing required bit {required!r}")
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

    def _tag_map(s: dict[str, Any]) -> dict[int, tuple[str, str]]:
        tags = {int(tid): (f"internal:{k}", "internal") for k, tid in ((s.get("nvs_tlv") or {}).get("internal_tags") or {}).items()}
        for spec in s.get("device_pref_specs") or []:
            if spec.get("tlv_id") is not None:
                tags[int(spec["tlv_id"])] = (str(spec["key"]), str(spec["domain"]))
        return tags

    base_nvs = baseline.get("nvs_tlv") or {}
    cur_nvs = current.get("nvs_tlv") or {}
    if int(cur_nvs.get("format_version", 1)) <= int(base_nvs.get("format_version", 1)):
        base_tags, cur_tags = _tag_map(baseline), _tag_map(current)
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
    persisted_count = 0
    saw_volatile = False
    for spec in pref_specs:
        _validate_pref_spec(spec, device_prefs_fields, seen_keys, seen_pascals)
        key = str(spec["key"])
        tid = spec["tlv_id"]
        if key in _VOLATILE_PREF_KEYS:
            if tid is not None:
                raise ValueError(f"Volatile pref {key!r} must have tlv_id=null, got {tid!r}")
            saw_volatile = True
        else:
            if saw_volatile:
                raise ValueError(
                    f"Persisted pref {key!r} must appear before volatile prefs in device_pref_specs"
                )
            if not _is_strict_int(tid) or not (256 <= tid <= 0xFFFF):
                raise ValueError(f"Persisted pref {key!r} tlv_id must be in 256..65535, got {tid!r}")
            if tid in seen_tlv_ids:
                raise ValueError(f"Duplicate NVS tlv_id {tid} on pref {key!r}")
            seen_tlv_ids.add(int(tid))
            persisted_count += 1
        pref_specs_by_key[key] = spec

    if persisted_count > 224:
        raise ValueError(f"Persisted PrefKey count {persisted_count} exceeds 224 PrefMask headroom")
    expected_wire_pref_keys = set(device_prefs_fields.keys()) - {"prefs_seq", "acked_boot_id", "acked_client_seq"}
    if set(pref_specs_by_key.keys()) != expected_wire_pref_keys:
        missing = sorted(expected_wire_pref_keys - set(pref_specs_by_key.keys()))
        extra = sorted(set(pref_specs_by_key.keys()) - expected_wire_pref_keys)
        raise ValueError(
            f"domains.device_prefs.fields vs device_pref_specs mismatch (missing={missing}, extra={extra})"
        )
    _validate_wake_word_presets(schema, pref_specs_by_key)
    _validate_archetype_defaults(schema, pref_specs_by_key)


def _append_pref_contracts_cpp(
    lines: list[str],
    pref_specs: list[dict[str, Any]],
    device_prefs_fields: dict[str, str],
) -> None:
    """Emit zero-allocation C++20 constexpr PrefKey, pref option/label arrays, defaults, bounds, and lookup helpers."""
    persisted_specs = [s for s in pref_specs if s["tlv_id"] is not None]
    lines.append("enum class PrefKey : uint8_t {")
    for idx, spec in enumerate(persisted_specs):
        ident = _assert_cpp_ident(str(spec["key"]).upper(), f"PrefKey.{spec['key']}")
        lines.append(f"  {ident} = {idx},")
    lines.extend(
        [
            f"  COUNT = {len(persisted_specs)},",
            "};",
            "",
            f"inline constexpr std::array<const char *, {len(persisted_specs)}> kPrefKeyNames = {{{{",
            *(f"    {_cpp_str(s['key'])}," for s in persisted_specs),
            "}};",
            "",
            "inline constexpr const char *pref_key_name(PrefKey key) noexcept {",
            "  const size_t idx = static_cast<size_t>(key);",
            "  return (idx < kPrefKeyNames.size()) ? kPrefKeyNames[idx] : \"\";",
            "}",
            "",
            "inline constexpr bool find_pref_key_by_name(std::string_view name, PrefKey &out_key) noexcept {",
            "  if (name.empty()) return false;",
            "  for (size_t idx = 0U; idx < kPrefKeyNames.size(); ++idx) {",
            "    if (std::string_view(kPrefKeyNames[idx]) == name) {",
            "      out_key = static_cast<PrefKey>(idx);",
            "      return true;",
            "    }",
            "  }",
            "  return false;",
            "}",
            "",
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
        pref_key_cpp = f"PrefKey::{key.upper()}" if spec["tlv_id"] is not None else "PrefKey::COUNT"

        if domain == "select":
            options: list[str] = [str(o) for o in spec["options"]]
            opt_labels: list[str] = [str(lbl) for lbl in spec["option_labels"]]
            default_str = str(spec["default"])
            default_idx = options.index(default_str)
            opts_ident = _assert_cpp_ident(f"kPrefOpts{pascal}", f"pref_opts.{key}")
            lbls_ident = _assert_cpp_ident(f"kPrefOptLabels{pascal}", f"pref_opt_labels.{key}")
            def_idx_ident = _assert_cpp_ident(f"kPrefDefault{pascal}Idx", f"pref_default_idx.{key}")
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            opts_csv = ", ".join(_cpp_str(o) for o in options)
            lbls_csv = ", ".join(_cpp_str(lbl) for lbl in opt_labels)
            lines.append(
                f"inline constexpr std::array<std::string_view, {len(options)}> {opts_ident} = {{{{{opts_csv}}}}};"
            )
            lines.append(
                f"inline constexpr std::array<std::string_view, {len(opt_labels)}> {lbls_ident} = {{{{{lbls_csv}}}}};"
            )
            lines.append(f"inline constexpr uint8_t {def_idx_ident} = {default_idx}U;")
            lines.append(f"inline constexpr std::string_view {def_ident} = {_cpp_str(default_str)};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {pref_key_cpp}, {_cpp_str(key)}, PrefContractDomain::SELECT, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{{opts_ident}}}, "
                f"std::span<const std::string_view>{{{lbls_ident}}}, "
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
                f"    {{DevicePrefsField::{field_enum}, {pref_key_cpp}, {_cpp_str(key)}, PrefContractDomain::SWITCH, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"std::span<const std::string_view>{{}}, "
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
                f"    {{DevicePrefsField::{field_enum}, {pref_key_cpp}, {_cpp_str(key)}, PrefContractDomain::NUMBER, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"std::span<const std::string_view>{{}}, "
                f"{_cpp_str(def_i)}, false, {def_ident}, 0U, true, {min_ident}, {max_ident}, {step_ident}}},"
            )
        else:  # text
            default_str = str(spec["default"])
            def_ident = _assert_cpp_ident(f"kPrefDefault{pascal}", f"pref_default.{key}")
            lines.append(f"inline constexpr std::string_view {def_ident} = {_cpp_str(default_str)};")
            table_rows.append(
                f"    {{DevicePrefsField::{field_enum}, {pref_key_cpp}, {_cpp_str(key)}, PrefContractDomain::TEXT, "
                f"PrefContractCap::{cap_enum}, std::span<const std::string_view>{{}}, "
                f"std::span<const std::string_view>{{}}, "
                f"{def_ident}, false, 0, 0U, false, 0, 0, 0}},"
            )

    lines.extend(
        [
            "",
            "struct PrefContractSpec {",
            "  DevicePrefsField field;",
            "  PrefKey pref_key;",
            "  std::string_view key;",
            "  PrefContractDomain domain;",
            "  PrefContractCap capability;",
            "  std::span<const std::string_view> options;",
            "  std::span<const std::string_view> option_labels;",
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
            "inline constexpr const PrefContractSpec *find_pref_contract(PrefKey key) noexcept {",
            "  const size_t idx = static_cast<size_t>(key);",
            f"  return (idx < {len(persisted_specs)}U) ? &kPrefContractSpecs[idx] : nullptr;",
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
            "inline constexpr std::string_view pref_option_label(std::span<const std::string_view> labels,",
            "                                                    size_t idx,",
            "                                                    size_t fallback = 0U) noexcept {",
            "  return pref_option_at_clamped(labels, idx, fallback);",
            "}",
            "",
            "inline constexpr const char *pref_option_label_cstr(std::span<const std::string_view> labels,",
            "                                                    size_t idx,",
            "                                                    size_t fallback = 0U) noexcept {",
            "  const std::string_view sv = pref_option_at_clamped(labels, idx, fallback);",
            "  return sv.empty() ? \"\" : sv.data();",
            "}",
            "",
            "inline constexpr std::string_view pref_option_label(const PrefContractSpec &spec,",
            "                                                    size_t idx) noexcept {",
            "  return pref_option_at_clamped(spec.option_labels, idx, spec.default_option_idx);",
            "}",
            "",
            "inline constexpr std::string_view pref_option_label_for_value(const PrefContractSpec &spec,",
            "                                                              std::string_view wire_value) noexcept {",
            "  const int idx = find_pref_option_index(spec.options, wire_value);",
            "  return (idx >= 0) ? pref_option_label(spec, static_cast<size_t>(idx)) : wire_value;",
            "}",
            "",
            "inline constexpr const char *pref_option_label_cstr(PrefKey key, std::string_view wire_value) noexcept {",
            "  const auto *spec = find_pref_contract(key);",
            "  if (spec == nullptr) return wire_value.empty() ? \"\" : wire_value.data();",
            "  const std::string_view sv = pref_option_label_for_value(*spec, wire_value);",
            "  return sv.empty() ? \"\" : sv.data();",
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
                f"{{{int(tmap['slightly_sensitive'])}U, {int(tmap['moderately_sensitive'])}U, {int(tmap['very_sensitive'])}U}};"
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
        "kProtoCapIconCache | kProtoCapTwoWayAudio;"
    )
    lines.append("")

    _append_limits_and_presets_cpp(lines, schema)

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

    # Emit ONLY DevicePrefsField (the 16 unused positional domain *Field enums are retired).
    dp_dom = domains["device_prefs"]
    dp_enum_name = dp_dom["cpp_enum_name"]
    dp_fields = dp_dom["fields"]
    lines.append("// Domain: device_prefs")
    lines.append(f"enum class {dp_enum_name} : size_t {{")
    for idx, f in enumerate(dp_fields):
        lines.append(f"  {f['cpp_enum']} = {idx},  // {f['name']} ({f['type']})")
    lines.extend([f"  COUNT = {len(dp_fields)}", "};", ""])

    device_prefs_fields = {str(f["name"]): str(f["cpp_enum"]) for f in dp_fields}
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


def _opt_duration_ms(opt: str) -> int:
    if opt in ("never", "disabled", "off", "always_on"):
        return 0
    m = re.fullmatch(r"(\d+)_?(s|sec|m|min)", opt)
    if m:
        val = int(m.group(1))
        return val * 1000 if m.group(2) in ("s", "sec") else val * 60000
    raise ValueError(f"Unsupported duration option token {opt!r}")


_GENERATED_PREF_ENUM_TYPES: dict[str, str] = {
    "music_auto_open": "MusicAutoOpenMode",
    "settings_access_policy": "SettingsAccessPolicy",
    "notify_wake_policy": "NotifyWakePolicy",
    "wallpaper_scrim": "WallpaperScrim",
    "calendar_default_tab": "CalendarDefaultTab",
    "music_default_tab": "MusicDefaultTab",
    "nav_bar_overflow": "NavBarOverflowMode",
}

_EXTERNAL_PREF_ENUM_ACCESSORS: tuple[tuple[str, str, str], ...] = (
    ("screensaver_camera_layout", "ScreensaverCameraLayout", "screensaver_camera_layout_enum"),
    ("glass_style", "GlassStyle", "glass_style_enum"),
    ("wake_word_mode", "WakeWordMode", "wake_word_mode_enum"),
    ("screensaver_style", "ScreensaverStyle", "screensaver_style_enum"),
    ("auto_brightness_mode", "AutoBrightnessMode", "auto_brightness_enum"),
    ("va_visual_profile", "VaVisualStyle", "va_style"),
)

_DURATION_MS_ACCESSORS: tuple[tuple[str, str], ...] = (
    ("camera_hud_timeout", "camera_hud_timeout_ms"),
    ("battery_screen_timeout", "battery_screen_timeout_ms"),
    ("docked_screen_timeout", "docked_screen_timeout_ms"),
    ("screensaver_timeout", "screensaver_timeout_ms"),
    ("battery_hibernate_timeout", "battery_hibernate_timeout_ms"),
    ("return_to_home_timeout", "return_to_home_ms"),
    ("camera_carousel_interval", "camera_carousel_interval_ms"),
)

_BRIGHTNESS_PCT_KEYS: tuple[str, ...] = (
    "manual_brightness",
    "day_brightness",
    "night_brightness",
    "bedtime_brightness",
)

_CSTR_HELPER_NAME_OVERRIDES: dict[str, str] = {
    "home_clock_tap_action": "pref_home_clock_tap_cstr",
    "home_date_tap_action": "pref_home_date_tap_cstr",
    "home_weather_tap_action": "pref_home_weather_tap_cstr",
}


def _emit_archetype_seed_branch(
    lines: list[str],
    indent: str,
    arch: dict[str, Any],
    spec_by_key: dict[str, dict[str, Any]],
) -> None:
    combined = {**arch["prefs"], **arch.get("firmware_seed_prefs", {})}
    for pkey, pval in combined.items():
        spec = spec_by_key[pkey]
        dom = spec["domain"]
        if dom == "select":
            opt_idx = list(spec["options"]).index(str(pval))
            lines.append(f"{indent}p.{pkey} = {opt_idx}U;  // {pval!r}")
        elif dom == "number":
            lines.append(f"{indent}p.{pkey} = {int(pval)}U;")
        elif dom == "switch":
            lines.append(f"{indent}p.{pkey} = {'true' if pval else 'false'};")


def build_prefs_codec_header(schema: dict[str, Any]) -> str:
    """Render include/latter_prefs_codec.h with PersistedDevicePrefs, pref_*_cstr(), NVS TLV tags, PrefCodecTable, capability clamping, and archetype seeding."""
    validate_schema(schema)
    nvs_tlv = schema["nvs_tlv"]
    fmt_ver = int(nvs_tlv["format_version"])
    internal_tags: dict[str, int] = {str(k): int(v) for k, v in nvs_tlv["internal_tags"].items()}
    persisted_specs = [s for s in schema["device_pref_specs"] if s["tlv_id"] is not None]
    spec_by_key: dict[str, dict[str, Any]] = {str(s["key"]): s for s in schema["device_pref_specs"]}
    arch_by_id: dict[str, dict[str, Any]] = {str(a["id"]): a for a in schema["archetype_defaults"]}

    lines: list[str] = [
        "#pragma once",
        "// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.",
        "",
        "#include <algorithm>",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <span>",
        "#include <string>",
        "#include <string_view>",
        "#include <type_traits>",
        "",
        '#include "state/state_common.h"',
        "",
        "namespace latter_core {",
        "",
        "static constexpr uint32_t kNvsPrefsTlvMagic = 0x4C505456U;  // \"LPTV\"",
        f"static constexpr uint16_t kNvsPrefsTlvFormatVersion = {fmt_ver}U;",
        "static constexpr size_t kNvsPrefsMaxBlobBytes = 2048U;",
        "",
        'static_assert(static_cast<uint8_t>(PrefKey::COUNT) < 256U,',
        '              "PrefKey::COUNT must remain < 256 to fit in 256-bit PrefMask.");',
        "",
        "struct PrefMask {",
        "  uint64_t words[4]{0ULL, 0ULL, 0ULL, 0ULL};",
        "",
        "  constexpr PrefMask() noexcept = default;",
        "  constexpr PrefMask(uint64_t w0, uint64_t w1 = 0ULL, uint64_t w2 = 0ULL, uint64_t w3 = 0ULL) noexcept",
        "      : words{w0, w1, w2, w3} {}",
        "",
        "  constexpr bool empty() const noexcept { return (words[0] | words[1] | words[2] | words[3]) == 0ULL; }",
        "  constexpr bool any() const noexcept { return !empty(); }",
        "  constexpr void clear() noexcept { words[0] = words[1] = words[2] = words[3] = 0ULL; }",
        "",
        "  constexpr PrefMask operator|(const PrefMask &o) const noexcept {",
        "    return {words[0] | o.words[0], words[1] | o.words[1], words[2] | o.words[2], words[3] | o.words[3]};",
        "  }",
        "  constexpr PrefMask operator&(const PrefMask &o) const noexcept {",
        "    return {words[0] & o.words[0], words[1] & o.words[1], words[2] & o.words[2], words[3] & o.words[3]};",
        "  }",
        "  constexpr PrefMask operator~() const noexcept { return {~words[0], ~words[1], ~words[2], ~words[3]}; }",
        "  constexpr PrefMask &operator|=(const PrefMask &o) noexcept {",
        "    words[0] |= o.words[0]; words[1] |= o.words[1]; words[2] |= o.words[2]; words[3] |= o.words[3];",
        "    return *this;",
        "  }",
        "  constexpr PrefMask &operator&=(const PrefMask &o) noexcept {",
        "    words[0] &= o.words[0]; words[1] &= o.words[1]; words[2] &= o.words[2]; words[3] &= o.words[3];",
        "    return *this;",
        "  }",
        "  constexpr bool operator==(const PrefMask &o) const noexcept = default;",
        "  constexpr bool operator!=(const PrefMask &o) const noexcept = default;",
        "  constexpr bool operator==(uint64_t v) const noexcept {",
        "    return words[0] == v && words[1] == 0ULL && words[2] == 0ULL && words[3] == 0ULL;",
        "  }",
        "  constexpr bool operator!=(uint64_t v) const noexcept { return !(*this == v); }",
        "  constexpr PrefMask &operator=(uint64_t v) noexcept {",
        "    words[0] = v; words[1] = 0ULL; words[2] = 0ULL; words[3] = 0ULL;",
        "    return *this;",
        "  }",
        "  constexpr explicit operator bool() const noexcept { return any(); }",
        "};",
        "static_assert(sizeof(PrefMask) == 32U && std::is_trivially_copyable_v<PrefMask>,",
        '              "PrefMask must remain 256-bit trivially copyable for PersistedDevicePrefs POD.");',
        "",
        "inline constexpr PrefMask pref_key_bit(PrefKey k) noexcept {",
        "  const uint8_t idx = static_cast<uint8_t>(k);",
        "  PrefMask m{};",
        "  m.words[idx >> 6U] = 1ULL << (idx & 63U);",
        "  return m;",
        "}",
        "",
        "static constexpr uint32_t kPrefEffectNone              = 0U;",
    ]
    for bit_idx, (_, cpp_const) in enumerate(_EFFECT_TOKEN_TO_CPP.items()):
        lines.append(f"static constexpr uint32_t {cpp_const:<28} = 1U << {bit_idx};")
    lines.append("")

    for key, enum_name in _GENERATED_PREF_ENUM_TYPES.items():
        opts = [str(o) for o in spec_by_key[key]["options"]]
        lines.append(f"enum class {enum_name} : uint8_t {{")
        for idx, opt in enumerate(opts):
            lines.append(f"  {_assert_cpp_ident(_pascal_case(opt), f'{enum_name}.{opt}')} = {idx},")
        lines.extend(["};", ""])

    lines.extend(
        [
            "struct PersistedAlarmPref {",
            "  uint8_t hour = 7;",
            "  uint8_t minute = 0;",
            "  bool enabled = false;",
            "  uint8_t recurrence = 1;  // 0 = Daily, 1 = Weekdays, 2 = Weekends, 3 = Once",
            "};",
            "",
            "struct PersistedDevicePrefs {",
            "  bool defaults_seeded = false;",
            "  uint32_t prefs_seq = 0;",
            "  PrefMask dirty_mask{};",
            "  uint32_t custom_theme_rgb = 0x3898FFU;",
            "  PersistedAlarmPref alarms[static_cast<uint8_t>(kLimitAlarmsMax)] = {",
            "      {7, 0, false, 1},",
            "      {8, 30, false, 2},",
            "      {8, 0, false, 0},",
            "      {8, 0, false, 0},",
            "      {8, 0, false, 0},",
            "      {8, 0, false, 0},",
            "  };",
            "  uint8_t alarm_count = 2U;",
            "  uint8_t speaker_volume_pct = 60;",
        ]
    )

    for spec in persisted_specs:
        key = str(spec["key"])
        pascal = _pascal_case(key)
        dom = str(spec["domain"])
        if dom == "select":
            lines.append(f"  uint8_t {key} = kPrefDefault{pascal}Idx;")
        elif dom == "switch":
            init_expr = "false" if key == "ble_beacon_enabled" else f"kPrefDefault{pascal}"
            lines.append(f"  bool {key} = {init_expr};")
        elif dom == "number":
            lines.append(f"  uint8_t {key} = static_cast<uint8_t>(kPrefDefault{pascal});")

    lines.extend(
        [
            "  char local_clock_label[static_cast<size_t>(kLimitClockLabelMaxBytes) + 1U]{};",
            "  char world_clocks_spec[kLimitWorldClocksSpecBufBytes]{};",
            "  char tools_items[80]{};",
            "  char games_items[64]{};",
            "",
        ]
    )

    all_enum_accessors = [
        *((k, et, f"{k}_enum") for k, et in _GENERATED_PREF_ENUM_TYPES.items()),
        *_EXTERNAL_PREF_ENUM_ACCESSORS,
    ]
    for key, enum_type, fn_name in all_enum_accessors:
        pascal = _pascal_case(key)
        lines.extend(
            [
                f"  constexpr {enum_type} {fn_name}() const noexcept {{",
                f"    return static_cast<{enum_type}>(({key} < kPrefOpts{pascal}.size()) ? {key} : kPrefDefault{pascal}Idx);",
                "  }",
            ]
        )

    for key, fn_name in _DURATION_MS_ACCESSORS:
        pascal = _pascal_case(key)
        opts = [str(o) for o in spec_by_key[key]["options"]]
        ms_vals = ", ".join(f"{_opt_duration_ms(o)}U" for o in opts)
        lines.extend(
            [
                f"  constexpr uint32_t {fn_name}() const noexcept {{",
                f"    constexpr uint32_t kMs[{len(opts)}] = {{{ms_vals}}};",
                f"    return kMs[({key} < kPrefOpts{pascal}.size()) ? {key} : kPrefDefault{pascal}Idx];",
                "  }",
            ]
        )

    for key in _BRIGHTNESS_PCT_KEYS:
        pascal = _pascal_case(key)
        lines.extend(
            [
                f"  constexpr uint8_t {key}_pct() const noexcept {{",
                f"    return ({key} >= static_cast<uint8_t>(kPrefMin{pascal}) && {key} <= static_cast<uint8_t>(kPrefMax{pascal}))",
                f"               ? {key}",
                f"               : static_cast<uint8_t>(kPrefDefault{pascal});",
                "  }",
            ]
        )

    lookahead_opts = [int(str(o)) for o in spec_by_key["calendar_lookahead_days"]["options"]]
    lookahead_csv = ", ".join(f"{v}U" for v in lookahead_opts)
    time_24h_idx = [str(o) for o in spec_by_key["time_format"]["options"]].index("24h")
    lines.extend(
        [
            "  constexpr uint8_t screensaver_brightness_pct() const noexcept {",
            "    return (screensaver_brightness == 0U) ? 0U : ((screensaver_brightness <= 100U) ? screensaver_brightness : 100U);",
            "  }",
            f"  constexpr bool is_24h() const noexcept {{ return time_format == {time_24h_idx}U; }}",
            "  constexpr uint8_t calendar_lookahead_days_val() const noexcept {",
            f"    constexpr uint8_t kDays[{len(lookahead_opts)}] = {{{lookahead_csv}}};",
            "    return kDays[(calendar_lookahead_days < kPrefOptsCalendarLookaheadDays.size())",
            "                     ? calendar_lookahead_days",
            "                     : kPrefDefaultCalendarLookaheadDaysIdx];",
            "  }",
            "};",
            "",
            "struct DevicePrefsState {",
            "  uint32_t epoch = 0;",
            "  uint32_t rev = 0;",
            "  uint32_t last_effects = 0;",
            "  uint8_t weather_sim_condition = kPrefDefaultWeatherSimConditionIdx;",
            "  bool loaded = false;",
            "  bool nvs_save_pending = false;",
            "  uint32_t nvs_dirty_since_ms = 0;",
            "  uint32_t local_edit_seq = 0;",
            "  std::array<uint32_t, static_cast<size_t>(PrefKey::COUNT)> key_edit_seq{};",
            "};",
            "",
            "extern constinit DevicePrefsState g_device_prefs_state;",
            "extern constinit PersistedDevicePrefs g_persisted_prefs;",
            "",
            "inline DevicePrefsState &device_prefs_state() noexcept { return g_device_prefs_state; }",
            "inline PersistedDevicePrefs &persisted_prefs() noexcept { return g_persisted_prefs; }",
            "",
            "inline constexpr uint8_t kStartScreenTimeAppIdx =",
            '    static_cast<uint8_t>(find_pref_option_index(std::span<const std::string_view>{kPrefOptsStartScreen}, "time_app"));',
            'static_assert(kStartScreenTimeAppIdx == 2U, "Start screen time_app option index mismatch");',
            "",
            "template <size_t N>",
            "inline constexpr const char *pref_opt_cstr(const std::array<std::string_view, N> &opts,",
            "                                           size_t idx, size_t fallback = 0U) noexcept {",
            "  const std::string_view sv = pref_option_at_clamped(std::span<const std::string_view>{opts}, idx, fallback);",
            '  return sv.empty() ? "" : sv.data();',
            "}",
            "",
        ]
    )

    for spec in persisted_specs:
        if str(spec["domain"]) != "select":
            continue
        key = str(spec["key"])
        pascal = _pascal_case(key)
        fn_name = _CSTR_HELPER_NAME_OVERRIDES.get(key, f"pref_{key}_cstr")
        lines.append(
            f"inline const char *{fn_name}(const PersistedDevicePrefs &p = persisted_prefs()) "
            f"{{ return pref_opt_cstr(kPrefOpts{pascal}, p.{key}, kPrefDefault{pascal}Idx); }}"
        )
    lines.extend(
        [
            "inline const char *pref_ww_sens_cstr(uint8_t idx) { return pref_opt_cstr(kPrefOptsWwSensOkayNabu, idx, kPrefDefaultWwSensOkayNabuIdx); }",
            "inline const char *pref_weather_sim_cstr(const DevicePrefsState &st = device_prefs_state()) { return pref_opt_cstr(kPrefOptsWeatherSimCondition, st.weather_sim_condition, kPrefDefaultWeatherSimConditionIdx); }",
            "",
            "std::string normalize_tools_items_csv(std::string_view sv);",
            "std::string normalize_games_items_csv(std::string_view sv);",
            "",
            "enum class NvsPrefTag : uint16_t {",
            "  NONE = 0U,",
        ]
    )
    for name, tid in sorted(internal_tags.items(), key=lambda kv: kv[1]):
        enum_id = _assert_cpp_ident(name.upper(), f"nvs_tlv.internal_tags.{name}")
        lines.append(f"  {enum_id} = {tid}U,")
    for spec in sorted(persisted_specs, key=lambda s: int(s["tlv_id"])):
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
            "static constexpr uint8_t kPrefFlagNone                 = 0U;",
            "static constexpr uint8_t kPrefFlagClampImuPickup       = 1U << 0;",
            "static constexpr uint8_t kPrefFlagClampBattHibernate   = 1U << 1;",
            "static constexpr uint8_t kPrefFlagCoerceStartScreen    = 1U << 2;",
            "static constexpr uint8_t kPrefFlagClampHwJpegDoorbell  = 1U << 3;",
            "static constexpr uint8_t kPrefFlagZeroOr1To100         = 1U << 5;",
            "static constexpr uint8_t kPrefFlagAllowEmpty           = 1U << 6;",
            "static constexpr uint8_t kPrefFlagHomeScreenCoerce     = 1U << 7;",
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

    def _codec_row(
        pref_enum: str,
        kind: str,
        member: str,
        *,
        norm: str = "NONE",
        cap_expr: str = "0U",
        opts_expr: str = "std::span<const std::string_view>{}",
        def_idx: str = "0U",
        def_i: str = "0",
        lo: str = "0",
        hi: str = "0",
        eff: str = "kPrefEffectNone",
        flg: str = "kPrefFlagNone",
    ) -> str:
        return (
            f"    {{PrefKey::{pref_enum}, NvsPrefTag::{pref_enum}, PrefCodecKind::{kind}, "
            f"PrefTextNorm::{norm}, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, {member})), "
            f"{cap_expr}, {opts_expr}, {def_idx}, {def_i}, {lo}, {hi}, {eff}, {flg}}},"
        )

    hour_wrap_keys = {"day_start_hour", "night_start_hour", "bedtime_start_hour", "bedtime_end_hour"}
    text_specs: dict[str, tuple[str, str, str]] = {
        "theme_color_hex": ("THEME_RGB", "NONE", "custom_theme_rgb"),
        "alarms_summary": ("ALARMS", "NONE", "alarms"),
        "world_clocks": ("CSTR", "WORLD_CLOCKS", "world_clocks_spec"),
        "local_clock_label": ("CSTR", "CLOCK_LABEL", "local_clock_label"),
        "tools_items": ("CSTR", "TOOLS_CSV", "tools_items"),
        "games_items": ("CSTR", "GAMES_CSV", "games_items"),
    }
    for spec in persisted_specs:
        key = str(spec["key"])
        pref_enum = key.upper()
        pascal = _pascal_case(key)
        dom = str(spec["domain"])
        eff_cpp = _effects_cpp_expr(list(spec["effects"]))
        flags_cpp = _flags_cpp_expr(list(spec["flags"]))

        if dom == "select":
            row = _codec_row(
                pref_enum, "ENUM_U8", key,
                opts_expr=f"std::span<const std::string_view>{{kPrefOpts{pascal}}}",
                def_idx=f"kPrefDefault{pascal}Idx", eff=eff_cpp, flg=flags_cpp,
            )
        elif dom == "switch":
            row = _codec_row(
                pref_enum, "BOOL", key,
                def_i="1" if bool(spec["default"]) else "0", hi="1", eff=eff_cpp, flg=flags_cpp,
            )
        elif dom == "number":
            row = _codec_row(
                pref_enum, "NUM_U8", key,
                def_i=f"kPrefDefault{pascal}", lo=f"kPrefMin{pascal}", hi=f"kPrefMax{pascal}",
                eff=eff_cpp, flg=flags_cpp,
            )
        elif key in text_specs:
            kind, norm, member = text_specs[key]
            cap = f"static_cast<uint16_t>(sizeof(PersistedDevicePrefs::{member}))" if kind == "CSTR" else "0U"
            row = _codec_row(pref_enum, kind, member, norm=norm, cap_expr=cap, eff=eff_cpp, flg=flags_cpp)
        else:
            raise ValueError(f"Unhandled text pref {key!r} in build_prefs_codec_header()")
        lines.append(row)

    doorbell_snap_idx = list(spec_by_key["camera_doorbell_popup"]["options"]).index("snapshot")
    pickup_dis_idx = list(spec_by_key["pickup_to_wake"]["options"]).index("disabled")
    hib_dis_idx = list(spec_by_key["battery_hibernate_timeout"]["options"]).index("disabled")
    games_start_idx = list(spec_by_key["start_screen"]["options"]).index("games")
    hour_keys_cond = " || ".join(f"row.key == PrefKey::{hk.upper()}" for hk in sorted(hour_wrap_keys))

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
            "inline void clamp_prefs_to_capabilities_from_codec(",
            "    PersistedDevicePrefs &p,",
            "    bool has_hw_jpeg,",
            "    bool has_imu,",
            "    bool is_stationary,",
            "    bool has_battery,",
            "    bool has_games) {",
            "  auto *base = reinterpret_cast<uint8_t *>(&p);",
            "  for (const auto &row : kPrefCodecTable) {",
            "    if (row.kind == PrefCodecKind::ENUM_U8) {",
            "      uint8_t &slot = *reinterpret_cast<uint8_t *>(base + row.offset);",
            "      if (slot >= row.options.size()) slot = row.default_idx;",
            "    } else if (row.kind == PrefCodecKind::NUM_U8) {",
            "      uint8_t &slot = *reinterpret_cast<uint8_t *>(base + row.offset);",
            "      if ((row.flags & kPrefFlagZeroOr1To100) != 0U) {",
            "        if (slot > 100U) slot = 100U;",
            f"      }} else if ({hour_keys_cond}) {{",
            "        if (static_cast<int32_t>(slot) > row.max_val) slot = static_cast<uint8_t>(row.default_int);",
            "      } else {",
            "        slot = static_cast<uint8_t>(std::clamp<int32_t>(static_cast<int32_t>(slot), row.min_val, row.max_val));",
            "      }",
            "    } else if (row.kind == PrefCodecKind::CSTR && row.capacity > 0U) {",
            "      char *buf = reinterpret_cast<char *>(base + row.offset);",
            "      buf[row.capacity - 1U] = '\\0';",
            "    }",
            "  }",
            "  copy_bounded_cstr(p.tools_items, normalize_tools_items_csv(p.tools_items));",
            "  copy_bounded_cstr(p.games_items, normalize_games_items_csv(p.games_items));",
            "  p.speaker_volume_pct = static_cast<uint8_t>(std::clamp<int>(p.speaker_volume_pct, 0, 100));",
            "  if (!p.home_screen_enabled && p.start_screen == kPrefDefaultStartScreenIdx) {",
            "    p.start_screen = kStartScreenTimeAppIdx;",
            "  }",
            f"  if (!has_hw_jpeg) p.camera_doorbell_popup = {doorbell_snap_idx}U;",
            f"  if (!has_imu || is_stationary) p.pickup_to_wake = {pickup_dis_idx}U;",
            f"  if (!has_battery || is_stationary) p.battery_hibernate_timeout = {hib_dis_idx}U;",
            f"  if (!has_games && p.start_screen == {games_start_idx}U) p.start_screen = kPrefDefaultStartScreenIdx;",
            "}",
            "",
            "inline void seed_hardware_sleep_defaults_from_codec(",
            "    PersistedDevicePrefs &p,",
            "    bool is_stationary,",
            "    bool is_wearable,",
            "    bool is_round_display,",
            "    bool has_battery) noexcept {",
            "  p.clock_face = kPrefDefaultClockFaceIdx;",
            "  if (is_stationary) {",
        ]
    )
    _emit_archetype_seed_branch(lines, "    ", arch_by_id["wall_panels"], spec_by_key)
    lines.append("  } else if (is_wearable) {")
    _emit_archetype_seed_branch(lines, "    ", arch_by_id["wearables"], spec_by_key)
    lines.append("  } else if (is_round_display && has_battery) {")
    _emit_archetype_seed_branch(lines, "    ", arch_by_id["pocket_carry"], spec_by_key)
    lines.append("  } else {")
    _emit_archetype_seed_branch(lines, "    ", arch_by_id["handhelds"], spec_by_key)
    lines.extend(
        [
            "  }",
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
