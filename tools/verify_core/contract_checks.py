"""Contract limit parity, domain field/payload budgets, and NVS/buffer static_assert guards."""

from __future__ import annotations

import json
import re
from typing import Final

from .common import ROOT, read_text_cached, strip_cpp_comments_cached

MAX_PREF_MASK_HEADROOM: Final[int] = 224
MAX_DOMAIN_PAYLOAD_BYTES_CEILING: Final[int] = 32768

# Contract-owned firmware constexpr declarations that must reference `kLimit*` (never bare ints).
CONTRACT_CPP_DECLS: Final[tuple[tuple[str, tuple[str, ...]], ...]] = (
    (
        "include/latter_rpc.h",
        (
            "kMaxRpcPayloadBytes",
            "kPinSessionKeyBytes",
            "kMinPinDigits",
            "kMaxPinDigits",
        ),
    ),
    (
        "include/state/state_areas.h",
        (
            "kMaxAlarmPanels",
            "kMaxThermostatZones",
            "kMaxEntryLockItems",
            "kMaxEntryGarageItems",
            "kMaxVacuumUnits",
            "kMaxAreaClimates",
            "kMaxBroadcastPhrases",
            "kMaxSlots",
        ),
    ),
    (
        "include/state/state_alerts_intercom.h",
        (
            "kMaxAlertQueue",
            "MAX_CAMERA_SLOTS",
            "kMaxDoorbellReplyPhrases",
        ),
    ),
    (
        "include/state/state_shortcuts.h",
        (
            "kMaxDockItems",
            "kMaxPinnedItems",
            "kMaxPinnedPageTitles",
        ),
    ),
    (
        "include/state/state_tile_grid.h",
        (
            "kTileGridMaxCols",
            "kTileGridMaxRows",
            "kTileGridMaxLogicalPages",
        ),
    ),
    (
        "include/state/state_media.h",
        (
            "kLyricsTrackTitleMaxBytes",
            "kLyricsTrackArtistMaxBytes",
            "kMaxMusicLyricLines",
        ),
    ),
    (
        "include/state/state_time_alarms.h",
        (
            "kMaxTimers",
            "kMaxWorldClocks",
        ),
    ),
    (
        "include/state/state_prefs.h",
        ("kMaxAlarms",),
    ),
    (
        "include/state/state_weather_cal.h",
        (
            "kMaxCalendarSources",
            "kMaxCalendarLocations",
            "kMaxCalendarWindowEvents",
            "kMaxCalendarSummaryPreviewEvents",
        ),
    ),
)

BARE_INT_DECL_RE: Final[re.Pattern[str]] = re.compile(
    r"\b(?:static\s+)?constexpr\s+[A-Za-z0-9_:]+\s+(?P<name>[A-Za-z0-9_]+)\s*=\s*(?P<rhs>[^;]+);"
)
BARE_NUM_LITERAL_RE: Final[re.Pattern[str]] = re.compile(r"^\s*\d+[uUlL]*\s*$")


def _pascal_from_snake(name: str) -> str:
    return "".join(part.capitalize() for part in name.split("_") if part)


def _check_domain_and_pref_budgets(proto: dict[str, object], failures: list[str]) -> None:
    specs = proto.get("device_pref_specs")
    if not isinstance(specs, list):
        failures.append("[DOMAIN FIELD BUDGET] protocol/latter_v1.json missing device_pref_specs")
    elif len(specs) > MAX_PREF_MASK_HEADROOM:
        failures.append(
            f"[DOMAIN FIELD BUDGET] device_pref_specs count {len(specs)} exceeds "
            f"256-bit PrefMask headroom cap {MAX_PREF_MASK_HEADROOM}"
        )

    domains = proto.get("domains")
    if not isinstance(domains, dict) or not domains:
        failures.append("[DOMAIN FIELD BUDGET] protocol/latter_v1.json missing domains map")
        return

    for dname, dspec in domains.items():
        if not isinstance(dspec, dict):
            failures.append(f"[DOMAIN FIELD BUDGET] Domain {dname!r} is not an object")
            continue
        fields = dspec.get("fields")
        max_fields = dspec.get("max_fields")
        max_payload = dspec.get("max_payload_bytes")
        if not isinstance(fields, list):
            failures.append(f"[DOMAIN FIELD BUDGET] Domain {dname!r} missing fields list")
            continue
        if not isinstance(max_fields, int) or isinstance(max_fields, bool) or max_fields < len(fields):
            failures.append(
                f"[DOMAIN FIELD BUDGET] Domain {dname!r} has max_fields={max_fields!r} "
                f"for {len(fields)} fields"
            )
        if (
            not isinstance(max_payload, int)
            or isinstance(max_payload, bool)
            or max_payload <= 0
            or max_payload > MAX_DOMAIN_PAYLOAD_BYTES_CEILING
        ):
            failures.append(
                f"[DOMAIN FIELD BUDGET] Domain {dname!r} has out-of-range "
                f"max_payload_bytes={max_payload!r} (must be 1..{MAX_DOMAIN_PAYLOAD_BYTES_CEILING})"
            )


def _check_contract_limit_wiring(proto: dict[str, object], failures: list[str]) -> None:
    limits = proto.get("limits")
    if not isinstance(limits, dict) or not limits:
        failures.append("[CONTRACT LIMITS] protocol/latter_v1.json missing top-level 'limits'")
        return

    proto_h = ROOT / "include" / "latter_protocol.h"
    if not proto_h.is_file():
        failures.append("[CONTRACT LIMITS] Missing generated include/latter_protocol.h")
        return
    proto_h_txt = read_text_cached(proto_h)
    for key in limits:
        cpp_sym = f"kLimit{_pascal_from_snake(str(key))}"
        if cpp_sym not in proto_h_txt:
            failures.append(
                f"[CONTRACT LIMITS] include/latter_protocol.h missing generated symbol {cpp_sym}"
            )

    for rel, required_names in CONTRACT_CPP_DECLS:
        path = ROOT / rel
        if not path.is_file():
            failures.append(f"[CONTRACT LIMITS] Missing firmware header {rel}")
            continue
        code = strip_cpp_comments_cached(path)
        found: dict[str, str] = {}
        for m in BARE_INT_DECL_RE.finditer(code):
            found[m.group("name")] = m.group("rhs").strip()
        for sym in required_names:
            if sym not in found:
                failures.append(f"[CONTRACT LIMITS] {rel} missing expected constexpr {sym}")
                continue
            rhs = found[sym]
            if BARE_NUM_LITERAL_RE.match(rhs) or "kLimit" not in rhs:
                failures.append(
                    f"[CONTRACT LIMITS] {rel}: {sym} = {rhs!r} must derive from a "
                    "protocol::kLimit* constant in include/latter_protocol.h"
                )

    audio_cpp = ROOT / "components" / "latter_core" / "audio_session.cpp"
    if audio_cpp.is_file():
        acode = strip_cpp_comments_cached(audio_cpp)
        if "kWakeWordVerified" not in acode or "kWakeWordStandalone" not in acode:
            failures.append(
                "[CONTRACT LIMITS] components/latter_core/audio_session.cpp must derive "
                "wake-word cutoffs from generated kWakeWordVerified*/kWakeWordStandalone* constants"
            )


def _check_nvs_and_buffer_proofs(failures: list[str]) -> None:
    checks: tuple[tuple[str, tuple[str, ...]], ...] = (
        (
            "include/state/state_prefs.h",
            (
                "kLimitWorldClocksSpecBufBytes",
                "kLimitWorldClocksSpecMinBytes",
                "kLimitClockLabelMaxBytes",
                "static_assert",
            ),
        ),
        (
            "include/state/state_nvs_snapshot.h",
            (
                "kLimitShortcutLabelMaxChars",
                "kHibernateSnapshotMaxBlobBytes",
                "static_assert",
            ),
        ),
        (
            "include/state/state_weather_cal.h",
            (
                "kLimitCalendarEntityIdMaxBytes",
                "kLimitCalendarSourceLabelMaxBytes",
                "kLimitCalendarWindowUidMaxBytes",
                "kLimitCalendarWindowTitleMaxBytes",
                "kLimitCalendarWindowDescMaxBytes",
                "static_assert",
            ),
        ),
        (
            "components/latter_ui/page_music.cpp",
            (
                "kLimitLyricsLineMaxBytes",
                "kLimitLyricsTrackTitleMaxBytes",
                "static_assert",
            ),
        ),
    )
    for rel, tokens in checks:
        path = ROOT / rel
        if not path.is_file():
            failures.append(f"[NVS BUFFER BUDGET] Missing {rel}")
            continue
        code = strip_cpp_comments_cached(path)
        for tok in tokens:
            if tok not in code:
                failures.append(
                    f"[NVS BUFFER BUDGET] {rel} missing required contract/static_assert token {tok!r}"
                )


def verify_contract_limits_and_budgets(failures: list[str]) -> None:
    """Enforce single-source contract limits, domain budgets, and NVS/buffer static_asserts."""
    proto_path = ROOT / "protocol" / "latter_v1.json"
    if not proto_path.is_file():
        failures.append("[CONTRACT LIMITS] Missing protocol/latter_v1.json")
        return
    try:
        proto = json.loads(read_text_cached(proto_path))
    except json.JSONDecodeError as exc:
        failures.append(f"[CONTRACT LIMITS] protocol/latter_v1.json invalid JSON: {exc}")
        return
    if not isinstance(proto, dict):
        failures.append("[CONTRACT LIMITS] protocol/latter_v1.json root must be an object")
        return

    _check_domain_and_pref_budgets(proto, failures)
    _check_contract_limit_wiring(proto, failures)
    _check_nvs_and_buffer_proofs(failures)
