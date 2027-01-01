#pragma once

// ==============================================================================
// Latter Core: Area Context, Home Hub, Remotes & Perimeter Policy PODs
// (include/state/state_areas.h)
// ==============================================================================

#include "state/state_common.h"

#include <vector>

namespace latter_core {

inline constexpr uint16_t kAlarmCapCodeDisarm  = 0x01U;
inline constexpr uint16_t kAlarmCapCodeArm     = 0x02U;
inline constexpr uint16_t kAlarmCapArmHome     = 0x04U;
inline constexpr uint16_t kAlarmCapArmAway     = 0x08U;
inline constexpr uint16_t kAlarmCapArmNight    = 0x10U;
inline constexpr uint16_t kAlarmCapArmVacation = 0x20U;
inline constexpr uint16_t kAlarmCapDefault     = kAlarmCapArmHome | kAlarmCapArmAway;

inline constexpr uint16_t kClimateCapOff        = 0x01U;
inline constexpr uint16_t kClimateCapHeat       = 0x02U;
inline constexpr uint16_t kClimateCapCool       = 0x04U;
inline constexpr uint16_t kClimateCapAuto       = 0x08U;
inline constexpr uint16_t kClimateCapFan        = 0x10U;
inline constexpr uint16_t kClimateCapDry        = 0x20U;
inline constexpr uint16_t kClimateCapTargetTemp = 0x40U;
inline constexpr uint16_t kClimateCapCelsius    = 0x80U;
inline constexpr uint16_t kClimateCapDefault    =
    kClimateCapOff | kClimateCapHeat | kClimateCapCool | kClimateCapAuto | kClimateCapTargetTemp;

inline constexpr uint16_t kVacuumCapStart      = 0x01U;
inline constexpr uint16_t kVacuumCapPause      = 0x02U;
inline constexpr uint16_t kVacuumCapStop       = 0x04U;
inline constexpr uint16_t kVacuumCapReturnHome = 0x08U;
inline constexpr uint16_t kVacuumCapCleanSpot  = 0x10U;
inline constexpr uint16_t kVacuumCapLocate     = 0x20U;
inline constexpr uint16_t kVacuumCapDefault    =
    kVacuumCapStart | kVacuumCapPause | kVacuumCapReturnHome;

inline constexpr uint16_t kRemVolSet      = 0x01U;
inline constexpr uint16_t kRemVolStep     = 0x02U;
inline constexpr uint16_t kRemVolMute     = 0x04U;
inline constexpr uint16_t kRemVolHasLevel = 0x08U;
inline constexpr uint16_t kRemVolHalfStep = 0x10U;

inline constexpr uint16_t kRemCapTextInput = 0x01U;


inline constexpr int kMaxAlarmPanels      = kLimitAlarmsPanelsMax;
inline constexpr int kMaxThermostatZones  = kLimitThermostatsMaxRecords;
inline constexpr int kMaxEntryLockItems   = kLimitLocksMaxRecords;
inline constexpr int kMaxEntryGarageItems = kLimitGaragesMaxRecords;
inline constexpr int kMaxEntryItems       = kMaxEntryLockItems + kMaxEntryGarageItems;
inline constexpr int kMaxVacuumUnits      = kLimitVacuumsMaxRecords;
inline constexpr int kMaxAreaClimates     = kLimitAreaClimatesMaxRecords;
inline constexpr int kMaxBroadcastPhrases = kLimitBroadcastPhrasesMaxRecords;

struct AlarmPanelItem {
  PsramString entity_id = "";
  PsramString name = "";
  PsramString area_id = "";
  PsramString state = "";
  uint16_t caps = 0;

  AlarmPanelItem() = default;
  AlarmPanelItem(std::string_view eid, std::string_view nm, std::string_view aid = "",
                 std::string_view st = "", uint16_t cp = 0U)
      : entity_id(eid), name(nm), area_id(aid), state(st), caps(cp) {}
};

struct ThermostatZoneItem {
  PsramString entity_id = "";
  PsramString name = "";
  PsramString area_id = "";
  PsramString mode = "";
  int target_temp = -1;
  float current_temp = NAN;
  uint16_t caps = 0;

  ThermostatZoneItem() = default;
  ThermostatZoneItem(std::string_view eid, std::string_view nm, std::string_view aid = "",
                     std::string_view md = "", int tgt = -1, float cur = NAN, uint16_t cp = 0U)
      : entity_id(eid), name(nm), area_id(aid), mode(md), target_temp(tgt), current_temp(cur), caps(cp) {}
};

struct EntryControlItem {
  PsramString entity_id = "";
  PsramString name = "";
  PsramString area_id = "";
  bool is_lock = true;
  LockState lock_state = LockState::UNKNOWN;
  GarageState garage_state = GarageState::UNKNOWN;

  EntryControlItem() = default;
  EntryControlItem(std::string_view eid, std::string_view nm, std::string_view aid = "",
                   bool lk = true, LockState ls = LockState::UNKNOWN,
                   GarageState gs = GarageState::UNKNOWN)
      : entity_id(eid), name(nm), area_id(aid), is_lock(lk), lock_state(ls), garage_state(gs) {}
};

struct VacuumUnitItem {
  PsramString entity_id = "";
  PsramString name = "";
  PsramString area_id = "";
  PsramString state = "";
  uint16_t caps = 0;

  VacuumUnitItem() = default;
  VacuumUnitItem(std::string_view eid, std::string_view nm, std::string_view aid = "",
                 std::string_view st = "", uint16_t cp = 0U)
      : entity_id(eid), name(nm), area_id(aid), state(st), caps(cp) {}
};

struct HomeHubState {
  uint32_t catalog_epoch = 0;
  uint32_t catalog_rev = 0;
  uint32_t live_epoch = 0;
  uint32_t live_rev = 0;
  uint64_t catalog_hash = 0ULL;
  // Multi-chunk staging for home_hub_catalog atomic commit
  uint32_t stage_epoch = 0;
  uint32_t stage_rev = 0;
  uint16_t stage_next_chunk = 0;
  uint16_t stage_chunk_count = 0;
  PsramVector<AlarmPanelItem> stage_alarms{};
  PsramVector<ThermostatZoneItem> stage_thermostats{};
  PsramVector<EntryControlItem> stage_entries{};
  PsramVector<VacuumUnitItem> stage_vacuums{};
  PsramVector<PsramString> stage_broadcast_phrases{};

  std::string home_categories = "";      // ordered available Home Hub category tokens ("alarm,intercom,thermostat,entry,vacuum")
  int alarm_idx = 0;
  PsramVector<AlarmPanelItem> alarms{};
  PsramVector<PsramString> broadcast_phrase_list{};
  int tab = 0;
  int mode_bar_page = 0;
  bool more_open = false;
  int thermostat_idx = 0;
  PsramVector<ThermostatZoneItem> thermostats{};
  int entry_page = 0;
  PsramVector<EntryControlItem> entries{};
  int broadcast_page = 0;
  int vacuum_idx = 0;
  PsramVector<VacuumUnitItem> vacuums{};
  PsramVector<ThermostatZoneItem> area_climates{};
  uint32_t local_mutation_seq = 0;
  std::string local_edit_entity = "";
  uint32_t local_edit_ms = 0;
  std::string last_synced_area_id = "";
  bool boot_synced = false;

  int alarm_count() const noexcept { return static_cast<int>(alarms.size()); }
  int thermostat_count() const noexcept { return static_cast<int>(thermostats.size()); }
  int entry_count() const noexcept { return static_cast<int>(entries.size()); }
  int vacuum_count() const noexcept { return static_cast<int>(vacuums.size()); }
  int area_climate_count() const noexcept { return static_cast<int>(area_climates.size()); }
  int broadcast_phrase_count() const noexcept { return static_cast<int>(broadcast_phrase_list.size()); }

  const AlarmPanelItem *active_alarm() const noexcept {
    if (alarms.empty()) return nullptr;
    const int idx = std::clamp(alarm_idx, 0, alarm_count() - 1);
    return &alarms[static_cast<size_t>(idx)];
  }
  std::string_view primary_alarm_entity() const noexcept {
    const AlarmPanelItem *ap = active_alarm();
    return (ap != nullptr) ? std::string_view(ap->entity_id) : std::string_view{};
  }
  AlarmPanelItem *active_alarm_mut() noexcept {
    if (alarms.empty()) return nullptr;
    const int idx = std::clamp(alarm_idx, 0, alarm_count() - 1);
    return &alarms[static_cast<size_t>(idx)];
  }
  const AlarmPanelItem *find_alarm_by_id(std::string_view entity_id) const noexcept {
    if (entity_id.empty()) return active_alarm();
    for (const auto &a : alarms) {
      if (a.entity_id == entity_id) return &a;
    }
    return nullptr;
  }
  AlarmPanelItem *find_alarm_by_id_mut(std::string_view entity_id) noexcept {
    if (entity_id.empty()) return active_alarm_mut();
    for (auto &a : alarms) {
      if (a.entity_id == entity_id) return &a;
    }
    return nullptr;
  }

  void clear_catalog_staging() {
    stage_epoch = 0U;
    stage_rev = 0U;
    stage_next_chunk = 0U;
    stage_chunk_count = 0U;
    stage_alarms.clear();
    stage_thermostats.clear();
    stage_entries.clear();
    stage_vacuums.clear();
    stage_broadcast_phrases.clear();
  }

  void note_local_edit(std::string_view entity_id, uint32_t now_ms) {
    local_edit_entity = std::string(entity_id);
    local_edit_ms = (now_ms != 0U) ? now_ms : 1U;
    ++local_mutation_seq;
  }
};

struct WorldClockCatalogItem {
  const char *iana;
  const char *city;
  int16_t std_offset_min;
};

inline constexpr WorldClockCatalogItem kWorldClockCatalog[24] = {
    {"America/Los_Angeles", "Los Angeles", -480},
    {"America/Denver", "Denver", -420},
    {"America/Chicago", "Chicago", -360},
    {"America/New_York", "New York", -300},
    {"America/Toronto", "Toronto", -300},
    {"America/Sao_Paulo", "Sao Paulo", -180},
    {"America/Argentina/Buenos_Aires", "Buenos Aires", -180},
    {"Pacific/Honolulu", "Honolulu", -600},
    {"America/Anchorage", "Anchorage", -540},
    {"Europe/London", "London", 0},
    {"Europe/Paris", "Paris", 60},
    {"Europe/Berlin", "Berlin", 60},
    {"Europe/Zurich", "Zurich", 60},
    {"Africa/Cairo", "Cairo", 120},
    {"Africa/Johannesburg", "Johannesburg", 120},
    {"Asia/Dubai", "Dubai", 240},
    {"Asia/Kolkata", "Kolkata", 330},
    {"Asia/Bangkok", "Bangkok", 420},
    {"Asia/Singapore", "Singapore", 480},
    {"Asia/Hong_Kong", "Hong Kong", 480},
    {"Asia/Shanghai", "Shanghai", 480},
    {"Asia/Tokyo", "Tokyo", 540},
    {"Asia/Seoul", "Seoul", 540},
    {"Australia/Sydney", "Sydney", 600},
};
inline constexpr size_t kWorldClockCatalogCount =
    sizeof(kWorldClockCatalog) / sizeof(kWorldClockCatalog[0]);

struct LocalTzInfo {
  std::string iana = "";
  std::string city = "";
  std::string abbr = "";
  int utc_offset_min = 0;
  bool is_dst = false;
  bool valid = false;
};

struct WorldClockSummaryRecord {
  std::string iana = "";
  std::string label = "";
  std::string abbr = "";
  int offset_min = 0;
  bool is_dst = false;
};

inline std::string format_utc_offset_str(int offset_min) {
  if (offset_min == 0) return "UTC+0";
  const char sign = (offset_min >= 0) ? '+' : '-';
  const int abs_m = std::abs(offset_min);
  const int h = abs_m / 60;
  const int m = abs_m % 60;
  char buf[16];
  if (m == 0) {
    std::snprintf(buf, sizeof(buf), "UTC%c%d", sign, h);
  } else {
    std::snprintf(buf, sizeof(buf), "UTC%c%d:%02d", sign, h, m);
  }
  return std::string(buf);
}

inline std::string city_from_iana_fallback(std::string_view iana) {
  for (const auto &item : kWorldClockCatalog) {
    if (iana == item.iana) return item.city;
  }
  const size_t slash = iana.rfind('/');
  std::string city(slash == std::string_view::npos ? iana : iana.substr(slash + 1));
  for (char &c : city) {
    if (c == '_') c = ' ';
  }
  return city;
}

LATTER_NOINLINE inline LocalTzInfo parse_local_tz_info(std::string_view raw) {
  LocalTzInfo info{};
  if (raw.empty()) return info;
  JsonCursor cur(raw);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return info;
  std::string_view key;
  std::string key_scratch;
  int off = 0;
  bool ok = true;
  while (cur.next_key(obj, key, key_scratch)) {
    if (key == "z") {
      ok = cur.read_string_or_null(info.iana);
    } else if (key == "c") {
      ok = cur.read_string_or_null(info.city);
    } else if (key == "a") {
      ok = cur.read_string_or_null(info.abbr);
    } else if (key == "o") {
      ok = cur.read_int_or(off, 0);
    } else if (key == "d") {
      ok = cur.read_bool_or(info.is_dst, false);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return LocalTzInfo{};
  }
  if (!cur.ok() || info.iana.empty()) return LocalTzInfo{};
  if (info.city.empty()) info.city = city_from_iana_fallback(info.iana);
  info.utc_offset_min = std::clamp(off, -840, 840);
  if (info.abbr.empty()) info.abbr = format_utc_offset_str(info.utc_offset_min);
  info.valid = true;
  return info;
}

LATTER_NOINLINE inline size_t parse_world_clocks_summary_json(
    std::string_view raw, WorldClockSummaryRecord *out, size_t max_records) {
  if (raw.empty() || out == nullptr || max_records == 0U) return 0U;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0U;
  size_t cnt = 0U;
  std::string key_scratch;
  while (cur.next_elem(arr) && cnt < max_records) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    WorldClockSummaryRecord rec{};
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "z") {
        ok = cur.read_string_or_null(rec.iana);
      } else if (key == "l" || key == "c") {
        ok = cur.read_string_or_null(rec.label);
      } else if (key == "a") {
        ok = cur.read_string_or_null(rec.abbr);
      } else if (key == "o") {
        ok = cur.read_int_or(rec.offset_min, 0);
      } else if (key == "d") {
        ok = cur.read_bool_or(rec.is_dst, false);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (!rec.iana.empty()) {
      out[cnt++] = std::move(rec);
    }
  }
  return cnt;
}

// Protocol v1 area_telemetry + device_media_urls + device_runtime_config state.
struct AreaContextState {
  static constexpr size_t kMaxWorldClockSummary = static_cast<size_t>(kLimitWorldClocksMax);
  uint32_t telemetry_epoch = 0;
  uint32_t telemetry_rev = 0;
  uint32_t media_epoch = 0;
  uint32_t media_rev = 0;
  uint32_t config_epoch = 0;
  uint32_t config_rev = 0;
  uint64_t area_climates_hash = 0ULL;
  std::string area_id = "";
  std::string area_name = "";
  std::string site_id = "";
  std::string ble_closest_proxy = "";
  PsramString wallpaper_url = "";
  std::string available_domains = "";
  float area_temp = NAN;
  float area_humidity = NAN;
  int lights_on = 0;
  int covers_open = 0;
  std::string activity_card = "";        // "1" / "0"; empty = not set -> kDefaultActivityCard
  std::string activity_sources = "";     // csv of source keys; empty = not set -> kDefaultActivitySources
  std::string security_pin_policy = "";  // "allow" | "require_pin" | "block"
  std::string area_icon = "";            // Home Assistant AreaEntry icon (e.g. "mdi:sofa") or inferred archetype icon
  LocalTzInfo local_tz{};
  uint64_t local_tz_hash = 0ULL;
  std::array<WorldClockSummaryRecord, kMaxWorldClockSummary> world_clocks{};
  uint8_t world_clocks_count = 0;
  PsramString screensaver_photo_url = "";
  PsramString va_asset_url = "";         // Signed URL for custom voice assistant character/sprite asset
  std::string area_ambient_light = "";   // Canonical "<pct>:<lux>" change token from {"pct":0..100,"lux":"..."}, empty when null
  int8_t area_ambient_pct = -1;          // 0..100 parsed calibrated ambient light; -1 when unavailable
  bool boot_synced = false;              // True once the first live area_telemetry with a non-empty area_id has hydrated

  void set_local_tz_json(std::string_view raw) {
    local_tz = parse_local_tz_info(raw);
    local_tz_hash = raw.empty() ? 0ULL : fnv1a_64(raw);
  }

  void set_world_clocks_json(std::string_view raw) {
    for (auto &w : world_clocks) w = WorldClockSummaryRecord{};
    world_clocks_count = static_cast<uint8_t>(
        parse_world_clocks_summary_json(raw, world_clocks.data(), world_clocks.size()));
  }

  void clear_world_clocks() noexcept {
    for (auto &w : world_clocks) w = WorldClockSummaryRecord{};
    world_clocks_count = 0U;
  }
};

struct RemoteSlotItem {
  PsramString entity_id = "";
  PsramString name = "";
  bool is_on = false;

  RemoteSlotItem() = default;
  RemoteSlotItem(std::string_view eid, std::string_view nm, bool on = false)
      : entity_id(eid), name(nm), is_on(on) {}
};

struct RemoteState {
  uint32_t catalog_epoch = 0;
  uint32_t catalog_rev = 0;
  uint32_t live_epoch = 0;
  uint32_t live_rev = 0;
  uint64_t catalog_hash = 0ULL;
  // Multi-chunk staging for remote_catalog atomic commit
  uint32_t stage_epoch = 0;
  uint32_t stage_rev = 0;
  uint16_t stage_next_chunk = 0;
  uint16_t stage_chunk_count = 0;
  int stage_total_count = 0;
  PsramVector<RemoteSlotItem> stage_slots{};

  int active_slot = 0;
  int configured_count = 0;
  PsramVector<RemoteSlotItem> catalog_slots{};
  std::string vol_target_name = "";
  int vol_pct = -1;
  int vol_half_pct = -1;
  bool vol_muted = false;
  uint16_t vol_caps = 0;
  uint16_t remote_caps = 0;
  bool session_active = false;           // Causal echo: true when HA packed this frame while Remote app session is active
  bool cold_has_remote = false;          // Cold-boot structural hint from HibernateSnapshot until live remote_catalog arrives
  bool deferred_empty_catalog = false;   // Defers un-acked empty catalog eviction while PageId::REMOTE is open

  void clear_catalog_staging() {
    stage_epoch = 0U;
    stage_rev = 0U;
    stage_next_chunk = 0U;
    stage_chunk_count = 0U;
    stage_total_count = 0;
    stage_slots.clear();
  }
};


struct AreaRuntimeState {
  std::string browse_mode = "entities";
  std::string domain_filter = "scene";
  int cat_dock_page = 0;
  int more_cat_page = 0;
  std::string alarm_service = "alarm_control_panel.alarm_disarm";
  std::string target_entity_id = "";
  std::string target_action = "toggle";
  int target_level = -1;
  std::string target_code = "";
  std::string action_feedback = "";
  uint32_t feedback_timer = 0;
  std::string light_insp_entity_id = "";
  std::string light_insp_name = "Light";
  std::string light_insp_domain = "light";
  int light_insp_mode = 0;
  int light_insp_slot = -1;
  bool light_insp_active = true;
  float light_insp_hue_deg = 35.0f;
  float light_insp_sat = 0.85f;
  int light_insp_kelvin = 3500;
  int light_insp_bri_pct = 80;
  uint16_t light_insp_caps = 0U;
  uint16_t light_insp_min_kelvin = 2000U;
  uint16_t light_insp_max_kelvin = 6500U;
  std::string color_hex_param = "#FFAA55";
  uint32_t light_insp_local_edit_ms = 0U;
};

inline bool sync_light_inspector_from_slot(const BrowseSlotItem &slot,
                                           AreaRuntimeState &area,
                                           bool is_initial_open) {
  bool changed = false;
  if (area.light_insp_active != slot.active) {
    area.light_insp_active = slot.active;
    changed = true;
  }
  const uint16_t eff_caps = slot.caps;
  if (area.light_insp_caps != eff_caps) {
    area.light_insp_caps = eff_caps;
    changed = true;
  }
  const uint16_t eff_min_k =
      (slot.min_kelvin >= 1500U && slot.min_kelvin <= 10000U) ? slot.min_kelvin : 2000U;
  const uint16_t eff_max_k =
      (slot.max_kelvin >= 1500U && slot.max_kelvin <= 10000U && slot.max_kelvin > eff_min_k)
          ? slot.max_kelvin
          : 6500U;
  const uint16_t final_min_k = (eff_min_k < eff_max_k) ? eff_min_k : 2000U;
  const uint16_t final_max_k = (eff_min_k < eff_max_k) ? eff_max_k : 6500U;
  if (area.light_insp_min_kelvin != final_min_k) {
    area.light_insp_min_kelvin = final_min_k;
    changed = true;
  }
  if (area.light_insp_max_kelvin != final_max_k) {
    area.light_insp_max_kelvin = final_max_k;
    changed = true;
  }
  const bool is_binary_slot =
      (slot.type == "switch" || slot.type == "input_boolean") ||
      (slot.type == "light" && slot.caps == 0U && slot.level < 0);
  if (is_binary_slot) {
    if (area.light_insp_bri_pct != -1) {
      area.light_insp_bri_pct = -1;
      changed = true;
    }
  } else if (slot.level >= 0) {
    const int clamped_lvl = std::clamp(slot.level, 0, 100);
    if (area.light_insp_bri_pct != clamped_lvl) {
      area.light_insp_bri_pct = clamped_lvl;
      changed = true;
    }
  } else if (is_initial_open) {
    const int def_lvl = slot.active ? 100 : 50;
    if (area.light_insp_bri_pct != def_lvl) {
      area.light_insp_bri_pct = def_lvl;
      changed = true;
    }
  }
  if (slot.has_color) {
    float hue = 0.0f;
    float sat = 0.0f;
    rgb24_to_hsv(slot.color_rgb, hue, sat);
    const std::string hex = format_hex_rgb_u24(slot.color_rgb);
    if (std::fabs(area.light_insp_hue_deg - hue) > 0.1f) {
      area.light_insp_hue_deg = hue;
      changed = true;
    }
    if (std::fabs(area.light_insp_sat - sat) > 0.002f) {
      area.light_insp_sat = sat;
      changed = true;
    }
    if (area.color_hex_param != hex) {
      area.color_hex_param = hex;
      changed = true;
    }
  } else if (is_initial_open) {
    if (std::fabs(area.light_insp_hue_deg - 35.0f) > 0.1f) {
      area.light_insp_hue_deg = 35.0f;
      changed = true;
    }
    if (std::fabs(area.light_insp_sat - 0.85f) > 0.002f) {
      area.light_insp_sat = 0.85f;
      changed = true;
    }
    if (area.color_hex_param != "#FFAA55") {
      area.color_hex_param = "#FFAA55";
      changed = true;
    }
  }
  if (slot.kelvin > 0) {
    const int clamped_k = std::clamp(slot.kelvin, static_cast<int>(final_min_k), static_cast<int>(final_max_k));
    if (area.light_insp_kelvin != clamped_k) {
      area.light_insp_kelvin = clamped_k;
      changed = true;
    }
  } else if (is_initial_open) {
    const int def_k = std::clamp(3500, static_cast<int>(final_min_k), static_cast<int>(final_max_k));
    if (area.light_insp_kelvin != def_k) {
      area.light_insp_kelvin = def_k;
      changed = true;
    }
  }
  if (is_initial_open && slot.type == "light") {
    const bool has_color_cap = (eff_caps & kLightCapColor) != 0U;
    const bool has_ct_cap = (eff_caps & kLightCapColorTemp) != 0U;
    const bool in_color_mode = (eff_caps & kLightCapModeColor) != 0U || slot.has_color;
    const int next_mode =
        (has_color_cap && (in_color_mode || !has_ct_cap)) ? 0 : 1;
    if (area.light_insp_mode != next_mode) {
      area.light_insp_mode = next_mode;
      changed = true;
    }
  }
  return changed;
}

struct RemoteRuntimeState {
  static constexpr int kMaxSlots = kLimitRemotesMaxRecords;
  int control_page = 0;
  int mode_bar_win_start = 0;
  std::string action_feedback = "";
  uint32_t feedback_timer = 0;
  int vol_pct = -1;
  int vol_half_pct = -1;
  bool vol_muted = false;
  bool dictation_active = false;
  std::string dictation_text = "";
  static constexpr uint32_t kVolHoldoffMs = 3000U;
  uint32_t last_local_vol_tap_ms = 0U;
  bool has_local_vol_tap = false;
  uint32_t vol_subpage_enter_ms = 0U;

  bool expire_vol_holdoff(const RemoteState &rem, uint32_t now_ms) noexcept {
    if (!has_local_vol_tap) return false;
    const uint32_t dt = static_cast<uint32_t>(now_ms - last_local_vol_tap_ms);
    if (dt <= kVolHoldoffMs || dt >= 0x80000000U) return false;
    has_local_vol_tap = false;
    if (rem.live_epoch == 0U) return false;
    bool changed = false;
    if (vol_pct != rem.vol_pct) {
      vol_pct = rem.vol_pct;
      changed = true;
    }
    if (vol_half_pct != rem.vol_half_pct) {
      vol_half_pct = rem.vol_half_pct;
      changed = true;
    }
    if (vol_muted != rem.vol_muted) {
      vol_muted = rem.vol_muted;
      changed = true;
    }
    return changed;
  }
};


inline constexpr int MAX_REMOTE_SLOTS = RemoteRuntimeState::kMaxSlots;

extern HomeHubState g_home_hub_state;
extern AreaContextState g_area_ctx_state;
extern RemoteState g_remote_state;

inline HomeHubState &home_hub_state() noexcept {
  return g_home_hub_state;
}

inline AreaContextState &area_ctx_state() noexcept {
  return g_area_ctx_state;
}

inline RemoteState &remote_state() noexcept {
  return g_remote_state;
}

inline const char *resolve_area_dock_icon(const AreaContextState &ac) noexcept {
  const bool assigned =
      !ac.area_id.empty() ||
      (!ac.area_name.empty() && ac.area_name != "Unassigned" && ac.area_name != kUnknownGlyph);
  if (assigned && !ac.area_icon.empty()) {
    return ac.area_icon.c_str();
  }
  return "mdi:sofa";
}


inline constexpr const char *const kCanonicalAreaCategoryTokens[8] = {
    "pinned", "scene", "light", "cover", "fan", "switch", "climate", "media"};

inline bool is_canonical_area_category_token(std::string_view sv) {
  for (const char *tok : kCanonicalAreaCategoryTokens) {
    if (sv == tok) return true;
  }
  return false;
}

inline int parse_area_categories_csv(std::string_view csv, std::string *out_cats, int max_cats = 8) {
  if (csv.empty() || out_cats == nullptr || max_cats <= 0) return 0;
  int n = 0;
  size_t start = 0;
  while (start <= csv.size() && n < max_cats) {
    size_t pos = csv.find(',', start);
    std::string_view part =
        (pos == std::string_view::npos) ? csv.substr(start) : csv.substr(start, pos - start);
    while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
    while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.remove_suffix(1);
    if (!part.empty() && is_canonical_area_category_token(part)) {
      bool dup = false;
      for (int i = 0; i < n; ++i) {
        if (out_cats[i] == part) {
          dup = true;
          break;
        }
      }
      if (!dup) out_cats[n++] = std::string(part);
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  return n;
}

inline int home_category_tab_for_token(std::string_view sv) noexcept {
  if (sv == "alarm") return HomeHubTab::ALARM;
  if (sv == "intercom") return HomeHubTab::INTERCOM;
  if (sv == "thermostat") return HomeHubTab::THERMOSTAT;
  if (sv == "entry") return HomeHubTab::ENTRY;
  if (sv == "vacuum") return HomeHubTab::VACUUM;
  return -1;
}

inline int parse_home_categories_csv(std::string_view csv, int *out_tabs, int max_tabs = kMaxHomeHubTabs) {
  if (csv.empty() || out_tabs == nullptr || max_tabs <= 0) return 0;
  int n = 0;
  size_t start = 0;
  while (start <= csv.size() && n < max_tabs) {
    size_t pos = csv.find(',', start);
    std::string_view part =
        (pos == std::string_view::npos) ? csv.substr(start) : csv.substr(start, pos - start);
    while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
    while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.remove_suffix(1);
    const int tab_id = home_category_tab_for_token(part);
    if (tab_id >= 0) {
      bool dup = false;
      for (int i = 0; i < n; ++i) {
        if (out_tabs[i] == tab_id) {
          dup = true;
          break;
        }
      }
      if (!dup) out_tabs[n++] = tab_id;
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  return n;
}


inline LockState parse_lock_state_str(std::string_view sv) {
  if (sv == "locked") return LockState::LOCKED;
  if (sv == "unlocked" || sv == "unlocking" || sv == "open") return LockState::UNLOCKED;
  return LockState::UNKNOWN;
}

inline GarageState parse_garage_state_str(std::string_view sv) {
  if (sv == "open" || sv == "opening") return GarageState::OPEN;
  if (sv == "closed" || sv == "closing") return GarageState::CLOSED;
  return GarageState::UNKNOWN;
}

inline std::string normalize_vacuum_state_str(std::string_view sv) {
  if (sv.empty()) return "";
  if (sv == "cleaning" || sv == "Cleaning") return "Cleaning";
  if (sv == "paused" || sv == "Paused") return "Paused";
  if (sv == "idle" || sv == "Idle") return "Idle";
  if (sv == "returning" || sv == "Returning") return "Returning";
  if (sv == "docked" || sv == "Docked") return "Docked";
  if (sv == "error" || sv == "Error") return "Error";
  return std::string(sv);
}

inline std::string fallback_entity_label_sv(std::string_view ent_id) {
  const size_t dot = ent_id.find('.');
  std::string s(dot == std::string_view::npos ? ent_id : ent_id.substr(dot + 1U));
  bool cap = true;
  for (char &ch : s) {
    if (ch == '_' || ch == '-') {
      ch = ' ';
      cap = true;
    } else if (cap) {
      ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      cap = false;
    }
  }
  return s;
}


int parse_thermostats_summary_records(std::string_view raw,
                                      PsramVector<ThermostatZoneItem> &out_items,
                                      int max_items = kMaxThermostatZones,
                                      bool has_area_col = true);
inline int parse_thermostats_summary_records(std::string_view raw,
                                             std::vector<ThermostatZoneItem> &out_items,
                                             int max_items = kMaxThermostatZones,
                                             bool has_area_col = true) {
  PsramVector<ThermostatZoneItem> tmp;
  const int n = parse_thermostats_summary_records(raw, tmp, max_items, has_area_col);
  out_items.assign(tmp.begin(), tmp.end());
  return n;
}

inline void sync_home_hub_for_active_area(std::string_view active_area_id,
                                          HomeHubState &hub = home_hub_state()) {
  if (active_area_id.empty()) return;
  for (size_t i = 0; i < hub.alarms.size(); ++i) {
    if (hub.alarms[i].area_id == active_area_id) {
      hub.alarm_idx = static_cast<int>(i);
      break;
    }
  }
  for (size_t i = 0; i < hub.thermostats.size(); ++i) {
    if (hub.thermostats[i].area_id == active_area_id) {
      hub.thermostat_idx = static_cast<int>(i);
      break;
    }
  }
  for (size_t i = 0; i < hub.vacuums.size(); ++i) {
    if (hub.vacuums[i].area_id == active_area_id) {
      hub.vacuum_idx = static_cast<int>(i);
      break;
    }
  }
  hub.last_synced_area_id = std::string(active_area_id);
}

inline ThermostatZoneItem *find_climate_item_by_id(std::string_view entity_id,
                                                   HomeHubState &hub = home_hub_state()) noexcept {
  if (entity_id.empty()) return nullptr;
  for (auto &item : hub.area_climates) {
    if (item.entity_id == entity_id) return &item;
  }
  for (auto &item : hub.thermostats) {
    if (item.entity_id == entity_id) return &item;
  }
  return nullptr;
}

inline const ThermostatZoneItem *find_climate_item_by_id_const(
    std::string_view entity_id,
    const HomeHubState &hub = home_hub_state()) noexcept {
  if (entity_id.empty()) return nullptr;
  for (const auto &item : hub.area_climates) {
    if (item.entity_id == entity_id) return &item;
  }
  for (const auto &item : hub.thermostats) {
    if (item.entity_id == entity_id) return &item;
  }
  return nullptr;
}


bool parse_proto_area_telemetry_payload(std::string_view payload,
                                        AreaContextState &st = area_ctx_state(),
                                        HomeHubState &hub = home_hub_state(),
                                        uint32_t now_ms = 0);
bool parse_proto_device_media_urls_payload(std::string_view payload,
                                           AreaContextState &st = area_ctx_state());
bool parse_proto_device_runtime_config_payload(std::string_view payload,
                                               AreaContextState &st = area_ctx_state(),
                                               HomeHubState &hub = home_hub_state());
bool parse_proto_home_hub_catalog_payload(std::string_view payload,
                                          HomeHubState &hub = home_hub_state(),
                                          const AreaContextState &ac = area_ctx_state());
bool parse_proto_home_hub_live_payload(std::string_view payload,
                                       HomeHubState &hub = home_hub_state(),
                                       uint32_t now_ms = 0);
bool parse_proto_remote_catalog_payload(std::string_view payload, RemoteState &st = remote_state());
bool parse_proto_remote_live_payload(std::string_view payload, RemoteState &st = remote_state());

inline uint16_t effective_alarm_caps(const HomeHubState &hub = home_hub_state(),
                                     std::string_view entity_id = {}) noexcept {
  const AlarmPanelItem *panel =
      entity_id.empty() ? hub.active_alarm() : hub.find_alarm_by_id(entity_id);
  if (panel == nullptr && !entity_id.empty()) {
    panel = hub.active_alarm();
  }
  if (panel == nullptr || panel->entity_id.empty()) return 0U;
  return (panel->caps != 0U) ? panel->caps : kAlarmCapDefault;
}

inline uint16_t effective_climate_caps(const HomeHubState &hub = home_hub_state()) noexcept {
  if (hub.thermostats.empty()) return 0U;
  const int idx = std::clamp(hub.thermostat_idx, 0, hub.thermostat_count() - 1);
  const uint16_t caps = hub.thermostats[static_cast<size_t>(idx)].caps;
  return (caps != 0U) ? caps : kClimateCapDefault;
}

inline uint16_t effective_vacuum_caps(const HomeHubState &hub = home_hub_state()) noexcept {
  if (hub.vacuums.empty()) return 0U;
  const int idx = std::clamp(hub.vacuum_idx, 0, hub.vacuum_count() - 1);
  const uint16_t caps = hub.vacuums[static_cast<size_t>(idx)].caps;
  return (caps != 0U) ? caps : kVacuumCapDefault;
}


struct HomeHubActionSpec {
  int code{0};
  const char *label{""};
  const char *short_label{""};
};

struct ThermostatModeSpec {
  int code{0};
  const char *mode_id{""};
  const char *label{""};
  bool active{false};
};

inline constexpr int resolve_alarm_actions(std::string_view alarm_state, uint16_t eff_alarm_caps,
                                           HomeHubActionSpec out_specs[4]) noexcept {
  if (out_specs == nullptr || eff_alarm_caps == 0U) return 0;
  if (!alarm_state.empty() && !eq_ascii_ci_sv(alarm_state, "disarmed")) {
    out_specs[0] = HomeHubActionSpec{0, "Disarm", "Disarm"};
    return 1;
  }
  uint16_t caps = eff_alarm_caps;
  if ((caps & 0x3CU) == 0U) caps |= kAlarmCapDefault;
  int cnt = 0;
  if ((caps & kAlarmCapArmHome) != 0U) {
    out_specs[cnt++] = HomeHubActionSpec{1, "Arm Home", "Home"};
  }
  if ((caps & kAlarmCapArmAway) != 0U) {
    out_specs[cnt++] = HomeHubActionSpec{2, "Arm Away", "Away"};
  }
  if ((caps & kAlarmCapArmNight) != 0U) {
    out_specs[cnt++] = HomeHubActionSpec{3, "Night", "Night"};
  }
  if ((caps & kAlarmCapArmVacation) != 0U) {
    out_specs[cnt++] = HomeHubActionSpec{4, "Vacation", "Vacay"};
  }
  return cnt;
}

inline constexpr int resolve_vacuum_actions(std::string_view vacuum_state, uint16_t eff_vacuum_caps,
                                            HomeHubActionSpec out_specs[4]) noexcept {
  if (out_specs == nullptr || eff_vacuum_caps == 0U) return 0;
  const uint16_t caps = eff_vacuum_caps;
  int cnt = 0;

  if (vacuum_state.empty() || eq_ascii_ci_sv(vacuum_state, "docked")) {
    if ((caps & kVacuumCapStart) != 0U) out_specs[cnt++] = HomeHubActionSpec{0, "Clean", "Clean"};
    if ((caps & kVacuumCapCleanSpot) != 0U) out_specs[cnt++] = HomeHubActionSpec{4, "Spot", "Spot"};
    if ((caps & kVacuumCapLocate) != 0U) out_specs[cnt++] = HomeHubActionSpec{5, "Locate", "Locate"};
  } else if (eq_ascii_ci_sv(vacuum_state, "cleaning")) {
    if ((caps & kVacuumCapPause) != 0U) out_specs[cnt++] = HomeHubActionSpec{1, "Pause", "Pause"};
    else if ((caps & kVacuumCapStop) != 0U) out_specs[cnt++] = HomeHubActionSpec{3, "Stop", "Stop"};
    if ((caps & kVacuumCapReturnHome) != 0U) out_specs[cnt++] = HomeHubActionSpec{2, "Dock", "Dock"};
    if ((caps & kVacuumCapLocate) != 0U) out_specs[cnt++] = HomeHubActionSpec{5, "Locate", "Locate"};
  } else if (eq_ascii_ci_sv(vacuum_state, "paused") || eq_ascii_ci_sv(vacuum_state, "idle")) {
    if ((caps & kVacuumCapStart) != 0U) out_specs[cnt++] = HomeHubActionSpec{0, "Resume", "Resume"};
    if ((caps & kVacuumCapReturnHome) != 0U) out_specs[cnt++] = HomeHubActionSpec{2, "Dock", "Dock"};
    else if ((caps & kVacuumCapStop) != 0U) out_specs[cnt++] = HomeHubActionSpec{3, "Stop", "Stop"};
    if ((caps & kVacuumCapLocate) != 0U) out_specs[cnt++] = HomeHubActionSpec{5, "Locate", "Locate"};
  } else if (eq_ascii_ci_sv(vacuum_state, "returning")) {
    if ((caps & kVacuumCapPause) != 0U) out_specs[cnt++] = HomeHubActionSpec{1, "Pause", "Pause"};
    else if ((caps & kVacuumCapStop) != 0U) out_specs[cnt++] = HomeHubActionSpec{3, "Stop", "Stop"};
    if ((caps & kVacuumCapStart) != 0U) out_specs[cnt++] = HomeHubActionSpec{0, "Clean", "Clean"};
  } else if (eq_ascii_ci_sv(vacuum_state, "error")) {
    if ((caps & kVacuumCapLocate) != 0U) out_specs[cnt++] = HomeHubActionSpec{5, "Locate", "Locate"};
    if ((caps & kVacuumCapStart) != 0U) out_specs[cnt++] = HomeHubActionSpec{0, "Resume", "Resume"};
    if ((caps & kVacuumCapReturnHome) != 0U) out_specs[cnt++] = HomeHubActionSpec{2, "Dock", "Dock"};
  } else {
    if ((caps & kVacuumCapStart) != 0U) out_specs[cnt++] = HomeHubActionSpec{0, "Clean", "Clean"};
    if ((caps & kVacuumCapReturnHome) != 0U) out_specs[cnt++] = HomeHubActionSpec{2, "Dock", "Dock"};
  }
  return cnt;
}

inline constexpr bool thermostat_shows_setpoint_buttons(std::string_view cur_mode,
                                                        uint16_t eff_climate_caps) noexcept {
  if (eff_climate_caps == 0U) return false;
  return ((eff_climate_caps & kClimateCapTargetTemp) != 0U) && !eq_ascii_ci_sv(cur_mode, "off");
}

inline constexpr int resolve_thermostat_modes(std::string_view cur_mode, uint16_t eff_climate_caps,
                                              ThermostatModeSpec out_specs[6]) noexcept {
  if (out_specs == nullptr || eff_climate_caps == 0U) return 0;
  uint16_t caps = eff_climate_caps;
  if ((caps & 0x3FU) == 0U) caps |= (kClimateCapDefault & 0x3FU);
  int cnt = 0;
  if ((caps & kClimateCapHeat) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{0, "heat", "Heat", eq_ascii_ci_sv(cur_mode, "heat")};
  }
  if ((caps & kClimateCapCool) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{1, "cool", "Cool", eq_ascii_ci_sv(cur_mode, "cool")};
  }
  if ((caps & kClimateCapAuto) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{
        2, "heat_cool", "Auto", eq_ascii_ci_sv(cur_mode, "heat_cool") || eq_ascii_ci_sv(cur_mode, "auto")};
  }
  if ((caps & kClimateCapFan) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{4, "fan_only", "Fan", eq_ascii_ci_sv(cur_mode, "fan_only")};
  }
  if ((caps & kClimateCapDry) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{5, "dry", "Dry", eq_ascii_ci_sv(cur_mode, "dry")};
  }
  if ((caps & kClimateCapOff) != 0U) {
    out_specs[cnt++] = ThermostatModeSpec{3, "off", "Off", eq_ascii_ci_sv(cur_mode, "off")};
  }
  return cnt;
}

inline constexpr int step_thermostat_setpoint(int cur_target, int delta,
                                              uint16_t eff_climate_caps) noexcept {
  const bool is_celsius = (eff_climate_caps & kClimateCapCelsius) != 0U;
  const int lo = is_celsius ? 10 : 50;
  const int hi = is_celsius ? 35 : 90;
  const int fallback = is_celsius ? 21 : 70;
  const int min_valid = is_celsius ? 4 : 35;
  const int max_valid = is_celsius ? 45 : 110;
  const int base = (cur_target < min_valid || cur_target > max_valid) ? fallback : cur_target;
  return std::clamp(base + delta, lo, hi);
}

static constexpr uint8_t kActivitySourceAll = 0x3E;

inline uint8_t activity_source_mask(const AreaContextState &st = area_ctx_state()) {
  const std::string_view card = st.activity_card.empty() ? std::string_view(kDefaultActivityCard)
                                                         : std::string_view(st.activity_card);
  if (!proto_parse_bool(card)) return 0;
  const std::string_view csv = st.activity_sources.empty() ? std::string_view(kDefaultActivitySources)
                                                           : std::string_view(st.activity_sources);
  uint8_t mask = 0;
  size_t start = 0;
  while (start <= csv.size()) {
    size_t end = csv.find(',', start);
    if (end == std::string_view::npos) end = csv.size();
    const std::string_view key = csv.substr(start, end - start);
    if (key == "timers") mask |= 1U << 1;
    else if (key == "stopwatch") mask |= 1U << 2;
    else if (key == "music_queue") mask |= 1U << 3;
    else if (key == "alarms") mask |= 1U << 4;
    else if (key == "calendar") mask |= 1U << 5;
    start = end + 1;
  }
  return mask;
}


inline int collect_home_hub_tabs(int *out_tabs, const HomeHubState &hub = home_hub_state(),
                                 int max_tabs = kMaxHomeHubTabs) {
  if (out_tabs == nullptr || max_tabs <= 0 ||
      hub.catalog_epoch == 0U || hub.home_categories.empty()) {
    return 0;
  }
  return parse_home_categories_csv(hub.home_categories, out_tabs, max_tabs);
}


inline constexpr bool is_alarm_entity_target(std::string_view domain_or_entity) noexcept {
  return domain_or_entity == "alarm_control_panel" ||
         domain_or_entity.rfind("alarm_control_panel.", 0) == 0;
}

inline constexpr bool is_alarm_disarm_action(std::string_view action) noexcept {
  return action == "disarm" ||
         action == "alarm_disarm" ||
         action == "alarm_control_panel.alarm_disarm";
}

inline constexpr bool is_alarm_arm_action(std::string_view action) noexcept {
  return action == "arm_home" ||
         action == "arm_away" ||
         action == "arm_night" ||
         action == "arm_vacation" ||
         action.rfind("alarm_arm_", 0) == 0 ||
         action.rfind("alarm_control_panel.alarm_arm_", 0) == 0;
}

inline bool is_sensitive_perimeter_action_impl(const std::string &domain_or_entity,
                                               const std::string &action, int level = 100) {
  if (is_alarm_disarm_action(action)) {
    return true;
  }
  if (is_alarm_entity_target(domain_or_entity) && is_alarm_arm_action(action)) {
    const std::string_view target_ent =
        (domain_or_entity.rfind("alarm_control_panel.", 0) == 0)
            ? std::string_view(domain_or_entity)
            : std::string_view{};
    return (effective_alarm_caps(home_hub_state(), target_ent) & kAlarmCapCodeArm) != 0U;
  }
  if (action == "unlock" || action == "open_cover") {
    return true;
  }
  if (domain_or_entity == "lock" && action == "open") {
    return true;
  }
  if (domain_or_entity == "home_hub.garage" && action == "turn_on") {
    return true;
  }
  if (domain_or_entity.rfind("cover.", 0) == 0 &&
      (domain_or_entity.find("garage") != std::string::npos ||
       domain_or_entity.find("gate") != std::string::npos) &&
      (action == "turn_on" || action == "open" || action == "toggle" ||
       (action == "set_level" && level > 0))) {
    return true;
  }
  return false;
}

inline bool evaluate_perimeter_action_blocked(std::string_view policy,
                                              const std::string &domain_or_entity,
                                              const std::string &action,
                                              int level = 100) {
  if (policy != "block") return false;
  if (is_alarm_arm_action(action)) return false;
  return is_sensitive_perimeter_action_impl(domain_or_entity, action, level);
}

inline bool evaluate_perimeter_pin_prompt(std::string_view policy,
                                          const std::string &domain_or_entity,
                                          const std::string &action,
                                          int level,
                                          uint16_t alarm_caps,
                                          bool is_stationary) {
  if (is_alarm_entity_target(domain_or_entity) ||
      is_alarm_disarm_action(action) ||
      is_alarm_arm_action(action)) {
    if (is_alarm_disarm_action(action)) {
      if (policy == "block") return false;
      return ((alarm_caps & kAlarmCapCodeDisarm) != 0U) || (policy == "require_pin");
    }
    if (is_alarm_arm_action(action)) {
      return (alarm_caps & kAlarmCapCodeArm) != 0U;
    }
    return false;
  }
  if (!is_sensitive_perimeter_action_impl(domain_or_entity, action, level)) return false;
  if (policy == "allow" || policy == "block") return false;
  if (policy == "require_pin") return true;
  return is_stationary;
}

}  // namespace latter_core
