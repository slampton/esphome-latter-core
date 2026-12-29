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
    {"key", "domain", "default", "options", "min", "max", "step", "capability"}
)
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


def validate_schema_compat(baseline: dict[str, Any], current: dict[str, Any]) -> list[str]:
    """Check forward-compatibility against a prior released schema when min_protocol_rev is unchanged."""
    errors: list[str] = []
    cur_min = int(current.get("min_protocol_rev", 1))
    base_rev = int(baseline.get("protocol_rev", 1))
    if cur_min > base_rev:
        return errors  # Explicit breaking bump declared via min_protocol_rev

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
    pref_specs_by_key: dict[str, dict[str, Any]] = {}
    for spec in pref_specs:
        _validate_pref_spec(spec, device_prefs_fields, seen_keys, seen_pascals)
        pref_specs_by_key[str(spec["key"])] = spec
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
        "inline constexpr uint32_t kFirmwareProtoCapsMask = kProtoCapJsonV1 | kProtoCapHkdfPin;"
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

    if args.check:
        ok = True
        if not header_path.is_file() or header_path.read_text(encoding="utf-8") != expected_header:
            print(f"[PROTOCOL DRIFT] {header_path} is out of date with {schema_path}", file=sys.stderr)
            ok = False
        if sibling_ha.is_dir() and (
            not ha_json_path.is_file() or ha_json_path.read_bytes() != raw_json_bytes
        ):
            print(f"[PROTOCOL DRIFT] {ha_json_path} is out of sync with {schema_path}", file=sys.stderr)
            ok = False
        return 0 if ok else 1

    header_path.write_text(expected_header, encoding="utf-8", newline="\n")
    print(f"Generated {header_path.name} from {schema_path.name}")

    if sibling_ha.is_dir():
        ha_json_path.parent.mkdir(parents=True, exist_ok=True)
        ha_json_path.write_bytes(raw_json_bytes)
        print(f"Synced {ha_json_path.name} to {sibling_ha.name}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
