#if __has_include("state/device_runtime_state.h")
#include "state/device_runtime_state.h"
#else
#include "../../include/state/device_runtime_state.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

int parse_thermostats_summary_records(std::string_view raw,
                                      std::vector<ThermostatZoneItem> &out_items,
                                      int max_items,
                                      bool has_area_col) {
  out_items.clear();
  if (raw.empty() || max_items <= 0) return 0;
  const int cap = std::min(max_items, kMaxThermostatZones);
  const size_t expected_cols = has_area_col ? 7U : 6U;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (static_cast<int>(out_items.size()) >= cap) {
        ++dropped;
      } else {
        std::string_view cols[8]{};
        const size_t got = proto_split_fields(rec, cols, 8U, '|');
        if (got >= expected_cols && !cols[0].empty()) {
          ThermostatZoneItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          const size_t off = has_area_col ? 1U : 0U;
          dst.area_id = has_area_col ? proto_unescape_subfield(cols[2]) : std::string{};
          dst.mode = proto_unescape_subfield(cols[2U + off]);
          const uint32_t raw_caps = proto_parse_u32(cols[5U + off], 0U);
          dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kClimateCapDefault;
          const bool is_celsius = (dst.caps & kClimateCapCelsius) != 0U;
          const float min_valid_t = is_celsius ? 4.0f : 35.0f;
          const float max_valid_t = is_celsius ? 45.0f : 110.0f;
          const float th_temp = proto_parse_float(cols[3U + off], NAN);
          dst.target_temp = (!std::isnan(th_temp) && th_temp >= min_valid_t && th_temp <= max_valid_t)
                                ? static_cast<int>(std::round(th_temp))
                                : -1;
          dst.current_temp = proto_parse_float(cols[4U + off], NAN);
          out_items.push_back(std::move(dst));
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) {
    note_proto_truncated_records(has_area_col ? "thermostats" : "area_climates", dropped);
  }
  return static_cast<int>(out_items.size());
}

int parse_entry_controls_records(std::string_view locks_raw,
                                 std::string_view garages_raw,
                                 std::vector<EntryControlItem> &out_items) {
  out_items.clear();
  uint32_t dropped = 0U;
  if (!locks_raw.empty()) {
    size_t pos = 0U;
    int lock_cnt = 0;
    while (pos <= locks_raw.size()) {
      const size_t sep = locks_raw.find(kProtocolRecordSep, pos);
      const std::string_view rec =
          (sep == std::string_view::npos) ? locks_raw.substr(pos) : locks_raw.substr(pos, sep - pos);
      if (!rec.empty()) {
        if (lock_cnt >= kMaxEntryLockItems || static_cast<int>(out_items.size()) >= kMaxEntryItems) {
          ++dropped;
        } else {
          std::string_view cols[5]{};
          if (proto_split_fields(rec, cols, 5U, '|') >= 4U && !cols[0].empty()) {
            EntryControlItem dst{};
            dst.entity_id = proto_unescape_subfield(cols[0]);
            dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
            dst.area_id = proto_unescape_subfield(cols[2]);
            dst.is_lock = true;
            dst.lock_state = parse_lock_state_str(cols[3]);
            out_items.push_back(std::move(dst));
            ++lock_cnt;
          }
        }
      }
      if (sep == std::string_view::npos) break;
      pos = sep + 1U;
    }
  }
  if (!garages_raw.empty()) {
    size_t pos = 0U;
    int garage_cnt = 0;
    while (pos <= garages_raw.size()) {
      const size_t sep = garages_raw.find(kProtocolRecordSep, pos);
      const std::string_view rec =
          (sep == std::string_view::npos) ? garages_raw.substr(pos) : garages_raw.substr(pos, sep - pos);
      if (!rec.empty()) {
        if (garage_cnt >= kMaxEntryGarageItems || static_cast<int>(out_items.size()) >= kMaxEntryItems) {
          ++dropped;
        } else {
          std::string_view cols[5]{};
          if (proto_split_fields(rec, cols, 5U, '|') >= 4U && !cols[0].empty()) {
            EntryControlItem dst{};
            dst.entity_id = proto_unescape_subfield(cols[0]);
            dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
            dst.area_id = proto_unescape_subfield(cols[2]);
            dst.is_lock = false;
            dst.garage_state = parse_garage_state_str(cols[3]);
            out_items.push_back(std::move(dst));
            ++garage_cnt;
          }
        }
      }
      if (sep == std::string_view::npos) break;
      pos = sep + 1U;
    }
  }
  if (dropped > 0U) {
    note_proto_truncated_records("entries", dropped);
  }
  return static_cast<int>(out_items.size());
}

int parse_vacuums_summary_records(std::string_view raw,
                                  std::vector<VacuumUnitItem> &out_items) {
  out_items.clear();
  if (raw.empty()) return 0;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (static_cast<int>(out_items.size()) >= kMaxVacuumUnits) {
        ++dropped;
      } else {
        std::string_view cols[6]{};
        if (proto_split_fields(rec, cols, 6U, '|') >= 5U && !cols[0].empty()) {
          VacuumUnitItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          dst.area_id = proto_unescape_subfield(cols[2]);
          dst.state = normalize_vacuum_state_str(cols[3]);
          const uint32_t raw_caps = proto_parse_u32(cols[4], 0U);
          dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kVacuumCapDefault;
          out_items.push_back(std::move(dst));
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) {
    note_proto_truncated_records("vacuums", dropped);
  }
  return static_cast<int>(out_items.size());
}

namespace {

void append_alarms_meta_records(std::string_view raw, std::vector<AlarmPanelItem> &out) {
  if (raw.empty()) return;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (static_cast<int>(out.size()) >= kMaxAlarmPanels) {
        ++dropped;
      } else {
        std::string_view cols[4]{};
        if (proto_split_fields(rec, cols, 4U, '|') >= 4U && !cols[0].empty()) {
          AlarmPanelItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          dst.area_id = proto_unescape_subfield(cols[2]);
          const uint32_t raw_caps = proto_parse_u32(cols[3], 0U);
          dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kAlarmCapDefault;
          out.push_back(std::move(dst));
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) note_proto_truncated_records("home_hub_alarms", dropped);
}

void append_thermostats_meta_records(std::string_view raw, std::vector<ThermostatZoneItem> &out) {
  if (raw.empty()) return;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (static_cast<int>(out.size()) >= kMaxThermostatZones) {
        ++dropped;
      } else {
        std::string_view cols[4]{};
        if (proto_split_fields(rec, cols, 4U, '|') >= 4U && !cols[0].empty()) {
          ThermostatZoneItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          dst.area_id = proto_unescape_subfield(cols[2]);
          const uint32_t raw_caps = proto_parse_u32(cols[3], 0U);
          dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kClimateCapDefault;
          out.push_back(std::move(dst));
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) note_proto_truncated_records("home_hub_thermostats", dropped);
}

void append_entry_meta_records(std::string_view raw, bool is_lock,
                               std::vector<EntryControlItem> &out, int max_of_kind) {
  if (raw.empty()) return;
  int existing_of_kind = 0;
  for (const auto &it : out) {
    if (it.is_lock == is_lock) ++existing_of_kind;
  }
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (existing_of_kind >= max_of_kind || static_cast<int>(out.size()) >= kMaxEntryItems) {
        ++dropped;
      } else {
        std::string_view cols[3]{};
        if (proto_split_fields(rec, cols, 3U, '|') >= 3U && !cols[0].empty()) {
          EntryControlItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          dst.area_id = proto_unescape_subfield(cols[2]);
          dst.is_lock = is_lock;
          out.push_back(std::move(dst));
          ++existing_of_kind;
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) note_proto_truncated_records(is_lock ? "home_hub_locks" : "home_hub_garages", dropped);
}

void append_vacuums_meta_records(std::string_view raw, std::vector<VacuumUnitItem> &out) {
  if (raw.empty()) return;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      if (static_cast<int>(out.size()) >= kMaxVacuumUnits) {
        ++dropped;
      } else {
        std::string_view cols[4]{};
        if (proto_split_fields(rec, cols, 4U, '|') >= 4U && !cols[0].empty()) {
          VacuumUnitItem dst{};
          dst.entity_id = proto_unescape_subfield(cols[0]);
          dst.name = cols[1].empty() ? fallback_entity_label_sv(cols[0]) : proto_unescape_subfield(cols[1]);
          dst.area_id = proto_unescape_subfield(cols[2]);
          const uint32_t raw_caps = proto_parse_u32(cols[3], 0U);
          dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kVacuumCapDefault;
          out.push_back(std::move(dst));
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) note_proto_truncated_records("home_hub_vacuums", dropped);
}

void append_remote_meta_records(std::string_view raw, std::vector<RemoteSlotItem> &out) {
  if (raw.empty()) return;
  uint32_t dropped = 0U;
  size_t pos = 0U;
  while (pos <= raw.size()) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
      std::string_view f[5]{};
      if (proto_split_fields(rec, f, 5U, '|') >= 5U && !f[2].empty()) {
        const int slot_num = proto_parse_int(f[0], 0);
        if (slot_num >= 1 && slot_num <= MAX_REMOTE_SLOTS) {
          const size_t idx = static_cast<size_t>(slot_num - 1);
          if (out.size() <= idx) out.resize(idx + 1U);
          auto &dst = out[idx];
          dst.entity_id = proto_unescape_subfield(f[2]);
          dst.name = f[1].empty() ? format_remote_entity_fallback(dst.entity_id) : proto_unescape_subfield(f[1]);
        } else {
          ++dropped;
        }
      }
    }
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  if (dropped > 0U) note_proto_truncated_records("remote_catalog", dropped);
}

uint64_t hash_home_hub_catalog(const HomeHubState &hub) noexcept {
  uint64_t h = kFnv1a64Offset;
  for (const auto &a : hub.alarms) {
    h = fnv1a_64_mix(h, a.entity_id);
    h = fnv1a_64_mix(h, a.name);
    h = fnv1a_64_mix(h, a.area_id);
    h ^= static_cast<uint64_t>(a.caps) * kFnv1a64Prime;
  }
  for (const auto &t : hub.thermostats) {
    h = fnv1a_64_mix(h, t.entity_id);
    h = fnv1a_64_mix(h, t.name);
    h = fnv1a_64_mix(h, t.area_id);
    h ^= static_cast<uint64_t>(t.caps) * kFnv1a64Prime;
  }
  for (const auto &e : hub.entries) {
    h = fnv1a_64_mix(h, e.entity_id);
    h = fnv1a_64_mix(h, e.name);
    h = fnv1a_64_mix(h, e.area_id);
    h ^= static_cast<uint64_t>(e.is_lock ? 1U : 2U) * kFnv1a64Prime;
  }
  for (const auto &v : hub.vacuums) {
    h = fnv1a_64_mix(h, v.entity_id);
    h = fnv1a_64_mix(h, v.name);
    h = fnv1a_64_mix(h, v.area_id);
    h ^= static_cast<uint64_t>(v.caps) * kFnv1a64Prime;
  }
  for (const auto &p : hub.broadcast_phrase_list) {
    h = fnv1a_64_mix(h, p);
  }
  return h;
}

uint64_t hash_cameras_catalog(const CamerasState &st) noexcept {
  uint64_t h = kFnv1a64Offset;
  h = fnv1a_64_mix(h, st.camera_snapshot_url);
  h = fnv1a_64_mix(h, st.camera_stream_url);
  h = fnv1a_64_mix(h, st.screensaver_cameras);
  for (const auto &c : st.records) {
    h = fnv1a_64_mix(h, c.entity_id);
    h = fnv1a_64_mix(h, c.name);
    h = fnv1a_64_mix(h, c.area_id);
    h = fnv1a_64_mix(h, c.unlock_entity);
    h ^= static_cast<uint64_t>(c.caps) * kFnv1a64Prime;
  }
  for (const auto &p : st.reply_phrases) {
    h = fnv1a_64_mix(h, p);
  }
  return h;
}

uint64_t hash_remote_catalog(const RemoteState &st) noexcept {
  uint64_t h = kFnv1a64Offset;
  for (const auto &s : st.catalog_slots) {
    h = fnv1a_64_mix(h, s.entity_id);
    h = fnv1a_64_mix(h, s.name);
  }
  return h;
}

}  // namespace

// Parse Protocol v1 area_telemetry payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_area_telemetry_payload(std::string_view payload,
                                        AreaContextState &st,
                                        HomeHubState &hub,
                                        uint32_t now_ms) {
  constexpr size_t kCount = static_cast<size_t>(AreaTelemetryField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(AreaTelemetryField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(AreaTelemetryField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(AreaTelemetryField::HEADER_REV)], 0);
  const uint32_t prev_epoch = st.telemetry_epoch;
  if (!apply_if_newer(st.telemetry_epoch, st.telemetry_rev, epoch, rev)) return false;
  if (prev_epoch != 0U && epoch != 0U && epoch != prev_epoch) {
    reset_ephemeral_action_seq_guards();
  }
  proto_check_field_count("area_telemetry", payload, kCount);

  const bool hub_edit_guard =
      !hub.local_edit_entity.empty() && hub.local_edit_ms != 0U && now_ms != 0U &&
      static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
      static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
  bool saved_therm_opt = false;
  std::string saved_therm_mode;
  int saved_therm_target = -1;
  if (hub_edit_guard && !is_alarm_entity_target(hub.local_edit_entity)) {
    for (const auto &ac_item : hub.area_climates) {
      if (ac_item.entity_id == hub.local_edit_entity) {
        saved_therm_opt = true;
        saved_therm_mode = ac_item.mode;
        saved_therm_target = ac_item.target_temp;
        break;
      }
    }
  }

  const std::string prev_area_id = st.area_id;

  st.area_id            = std::string(f[static_cast<size_t>(AreaTelemetryField::AREA_ID)]);
  st.area_name          = std::string(f[static_cast<size_t>(AreaTelemetryField::AREA_NAME)]);
  st.ble_closest_proxy  = std::string(f[static_cast<size_t>(AreaTelemetryField::BLE_CLOSEST_PROXY)]);
  st.available_domains  = std::string(f[static_cast<size_t>(AreaTelemetryField::AVAILABLE_DOMAINS)]);
  st.area_temp          = proto_parse_float(f[static_cast<size_t>(AreaTelemetryField::AREA_TEMP)], NAN);
  st.area_humidity      = proto_parse_float(f[static_cast<size_t>(AreaTelemetryField::AREA_HUMIDITY)], NAN);
  st.lights_on          = proto_parse_int(f[static_cast<size_t>(AreaTelemetryField::LIGHTS_ON)], 0);
  st.covers_open        = proto_parse_int(f[static_cast<size_t>(AreaTelemetryField::COVERS_OPEN)], 0);
  const std::string_view climates_raw = f[static_cast<size_t>(AreaTelemetryField::AREA_CLIMATES_SUMMARY)];
  st.area_climates_hash = fnv1a_64(climates_raw);
  (void)parse_thermostats_summary_records(
      climates_raw, hub.area_climates, kMaxAreaClimates, /*has_area_col=*/false);

  if (!st.area_id.empty() && (!st.boot_synced || st.area_id != prev_area_id)) {
    sync_home_hub_for_active_area(st.area_id, hub);
    if (!hub.alarms.empty() || !hub.thermostats.empty() || !hub.vacuums.empty()) {
      hub.boot_synced = true;
    }
  }
  if (!st.area_id.empty()) {
    st.boot_synced = true;
  }

  if (hub_edit_guard && saved_therm_opt) {
    bool matched_all = true;
    for (auto &ac_item : hub.area_climates) {
      if (ac_item.entity_id == hub.local_edit_entity) {
        if (ac_item.mode != saved_therm_mode || ac_item.target_temp != saved_therm_target) {
          matched_all = false;
          ac_item.mode = saved_therm_mode;
          ac_item.target_temp = saved_therm_target;
        }
      }
    }
    if (matched_all) {
      bool in_hub_therms = false;
      for (const auto &th_item : hub.thermostats) {
        if (th_item.entity_id == hub.local_edit_entity &&
            (th_item.mode != saved_therm_mode || th_item.target_temp != saved_therm_target)) {
          in_hub_therms = true;
          break;
        }
      }
      if (!in_hub_therms) {
        hub.local_edit_entity.clear();
        hub.local_edit_ms = 0U;
      }
    }
  }

  st.area_icon          = std::string(f[static_cast<size_t>(AreaTelemetryField::AREA_ICON)]);
  st.area_ambient_light = std::string(f[static_cast<size_t>(AreaTelemetryField::AREA_AMBIENT_LIGHT)]);
  parse_area_ambient_light(st.area_ambient_light, st.area_ambient_pct);
  return true;
}

// Parse Protocol v1 device_media_urls payload ("v1\x1f<epoch>\x1f<rev>\x1f<wallpaper_url>\x1f<screensaver_photo_url>")
bool parse_proto_device_media_urls_payload(std::string_view payload, AreaContextState &st) {
  constexpr size_t kCount = static_cast<size_t>(DeviceMediaUrlsField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(DeviceMediaUrlsField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(DeviceMediaUrlsField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(DeviceMediaUrlsField::HEADER_REV)], 0);
  if (!apply_if_newer(st.media_epoch, st.media_rev, epoch, rev)) return false;
  proto_check_field_count("device_media_urls", payload, kCount);

  st.wallpaper_url         = std::string(f[static_cast<size_t>(DeviceMediaUrlsField::WALLPAPER_URL)]);
  st.screensaver_photo_url = std::string(f[static_cast<size_t>(DeviceMediaUrlsField::SCREENSAVER_PHOTO_URL)]);
  return true;
}

// Parse Protocol v1 device_runtime_config payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_device_runtime_config_payload(std::string_view payload,
                                               AreaContextState &st,
                                               HomeHubState &hub) {
  constexpr size_t kCount = static_cast<size_t>(DeviceRuntimeConfigField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(DeviceRuntimeConfigField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(DeviceRuntimeConfigField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(DeviceRuntimeConfigField::HEADER_REV)], 0);
  if (!apply_if_newer(st.config_epoch, st.config_rev, epoch, rev)) return false;
  proto_check_field_count("device_runtime_config", payload, kCount);

  st.site_id              = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::SITE_ID)]);
  st.activity_card        = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::ACTIVITY_CARD)]);
  st.activity_sources     = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::ACTIVITY_SOURCES)]);
  st.security_pin_policy  = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::SECURITY_PIN_POLICY)]);
  hub.home_categories     = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::HOME_CATEGORIES)]);
  st.local_tz_info        = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::LOCAL_TZ_INFO)]);
  st.world_clocks_summary = std::string(f[static_cast<size_t>(DeviceRuntimeConfigField::WORLD_CLOCKS_SUMMARY)]);
  return true;
}

// Parse Protocol v1 chunked home_hub_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_home_hub_catalog_payload(std::string_view payload,
                                          HomeHubState &hub,
                                          const AreaContextState &ac) {
  constexpr size_t kCount = static_cast<size_t>(HomeHubCatalogField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(HomeHubCatalogField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(HomeHubCatalogField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(HomeHubCatalogField::HEADER_REV)], 0);
  if (epoch == 0U || rev == 0U) return false;
  if (epoch == hub.catalog_epoch && rev <= hub.catalog_rev) return false;
  proto_check_field_count("home_hub_catalog", payload, kCount);

  const int raw_cidx = proto_parse_int(f[static_cast<size_t>(HomeHubCatalogField::CHUNK_INDEX)], -1);
  const int raw_ccnt = proto_parse_int(f[static_cast<size_t>(HomeHubCatalogField::CHUNK_COUNT)], 0);
  if (raw_cidx < 0 || raw_ccnt <= 0 || raw_cidx >= raw_ccnt || raw_ccnt > kLimitHomeHubMaxChunks) {
    return false;
  }
  const uint16_t chunk_idx = static_cast<uint16_t>(raw_cidx);
  const uint16_t chunk_cnt = static_cast<uint16_t>(raw_ccnt);

  if (chunk_idx == 0U) {
    if (hub.stage_chunk_count > 0U && hub.stage_epoch == epoch && rev < hub.stage_rev) {
      return false;
    }
    hub.clear_catalog_staging();
    hub.stage_epoch = epoch;
    hub.stage_rev = rev;
    hub.stage_chunk_count = chunk_cnt;
    hub.stage_next_chunk = 1U;
    (void)parse_broadcast_phrases(
        f[static_cast<size_t>(HomeHubCatalogField::BROADCAST_PHRASES)],
        hub.stage_broadcast_phrases);
  } else {
    if (hub.stage_epoch != epoch || hub.stage_rev != rev) return false;
    if (hub.stage_chunk_count != chunk_cnt || chunk_idx != hub.stage_next_chunk) {
      hub.clear_catalog_staging();
      return false;
    }
    hub.stage_next_chunk = static_cast<uint16_t>(chunk_idx + 1U);
  }

  append_alarms_meta_records(f[static_cast<size_t>(HomeHubCatalogField::ALARMS_META)], hub.stage_alarms);
  append_thermostats_meta_records(f[static_cast<size_t>(HomeHubCatalogField::THERMOSTATS_META)], hub.stage_thermostats);
  append_entry_meta_records(f[static_cast<size_t>(HomeHubCatalogField::LOCKS_META)], true, hub.stage_entries, kMaxEntryLockItems);
  append_entry_meta_records(f[static_cast<size_t>(HomeHubCatalogField::GARAGES_META)], false, hub.stage_entries, kMaxEntryGarageItems);
  append_vacuums_meta_records(f[static_cast<size_t>(HomeHubCatalogField::VACUUMS_META)], hub.stage_vacuums);

  if (hub.stage_next_chunk < chunk_cnt) {
    return false;
  }

  // Reorder staged entries so all locks precede all garages (matching home_hub_live index order).
  std::vector<EntryControlItem> ordered_entries;
  ordered_entries.reserve(hub.stage_entries.size());
  for (auto &e : hub.stage_entries) {
    if (e.is_lock) ordered_entries.push_back(std::move(e));
  }
  for (auto &e : hub.stage_entries) {
    if (!e.is_lock) ordered_entries.push_back(std::move(e));
  }
  hub.stage_entries = std::move(ordered_entries);

  // Preserve live states by entity_id across catalog re-commits to prevent blank flicker.
  for (auto &dst : hub.stage_alarms) {
    for (const auto &old : hub.alarms) {
      if (old.entity_id == dst.entity_id) {
        dst.state = old.state;
        break;
      }
    }
  }
  for (auto &dst : hub.stage_thermostats) {
    for (const auto &old : hub.thermostats) {
      if (old.entity_id == dst.entity_id) {
        dst.mode = old.mode;
        dst.target_temp = old.target_temp;
        dst.current_temp = old.current_temp;
        break;
      }
    }
  }
  for (auto &dst : hub.stage_entries) {
    for (const auto &old : hub.entries) {
      if (old.entity_id == dst.entity_id && old.is_lock == dst.is_lock) {
        dst.lock_state = old.lock_state;
        dst.garage_state = old.garage_state;
        break;
      }
    }
  }
  for (auto &dst : hub.stage_vacuums) {
    for (const auto &old : hub.vacuums) {
      if (old.entity_id == dst.entity_id) {
        dst.state = old.state;
        break;
      }
    }
  }

  const std::string prev_alarm_ent =
      (hub.alarm_idx >= 0 && hub.alarm_idx < hub.alarm_count())
          ? hub.alarms[static_cast<size_t>(hub.alarm_idx)].entity_id
          : std::string{};
  const std::string prev_therm_ent =
      (hub.thermostat_idx >= 0 && hub.thermostat_idx < hub.thermostat_count())
          ? hub.thermostats[static_cast<size_t>(hub.thermostat_idx)].entity_id
          : std::string{};
  const std::string prev_vac_ent =
      (hub.vacuum_idx >= 0 && hub.vacuum_idx < hub.vacuum_count())
          ? hub.vacuums[static_cast<size_t>(hub.vacuum_idx)].entity_id
          : std::string{};

  hub.catalog_epoch = epoch;
  hub.catalog_rev = rev;
  hub.alarms = std::move(hub.stage_alarms);
  hub.thermostats = std::move(hub.stage_thermostats);
  hub.entries = std::move(hub.stage_entries);
  hub.vacuums = std::move(hub.stage_vacuums);
  hub.broadcast_phrase_list = std::move(hub.stage_broadcast_phrases);
  hub.clear_catalog_staging();
  hub.catalog_hash = hash_home_hub_catalog(hub);

  auto preserve_idx = [](const auto &vec, const std::string &prev_ent, int cur_idx) -> int {
    if (vec.empty()) return 0;
    if (!prev_ent.empty()) {
      for (size_t i = 0; i < vec.size(); ++i) {
        if (vec[i].entity_id == prev_ent) return static_cast<int>(i);
      }
    }
    return std::clamp(cur_idx, 0, static_cast<int>(vec.size()) - 1);
  };
  hub.alarm_idx = preserve_idx(hub.alarms, prev_alarm_ent, hub.alarm_idx);
  hub.thermostat_idx = preserve_idx(hub.thermostats, prev_therm_ent, hub.thermostat_idx);
  hub.vacuum_idx = preserve_idx(hub.vacuums, prev_vac_ent, hub.vacuum_idx);
  const int max_entry_pg = std::max(0, (hub.entry_count() - 1) / 2);
  hub.entry_page = std::clamp(hub.entry_page, 0, max_entry_pg);

  if (!ac.area_id.empty() && (!hub.boot_synced || ac.area_id != hub.last_synced_area_id)) {
    sync_home_hub_for_active_area(ac.area_id, hub);
    hub.boot_synced = true;
  }
  return true;
}

// Parse Protocol v1 home_hub_live payload ("v1\x1f<epoch>\x1f<rev>\x1f<catalog_rev>\x1f...")
bool parse_proto_home_hub_live_payload(std::string_view payload,
                                       HomeHubState &hub,
                                       uint32_t now_ms) {
  constexpr size_t kCount = static_cast<size_t>(HomeHubLiveField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(HomeHubLiveField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(HomeHubLiveField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(HomeHubLiveField::HEADER_REV)], 0);
  if (epoch == 0U || rev == 0U) return false;
  if (epoch == hub.live_epoch && rev <= hub.live_rev) return false;

  const uint32_t cat_rev = proto_parse_u32(f[static_cast<size_t>(HomeHubLiveField::CATALOG_REV)], 0);
  if (cat_rev != 0U && (hub.catalog_epoch != epoch || hub.catalog_rev != cat_rev)) {
    return false;
  }
  hub.live_epoch = epoch;
  hub.live_rev = rev;
  proto_check_field_count("home_hub_live", payload, kCount);

  const bool hub_edit_guard =
      !hub.local_edit_entity.empty() && hub.local_edit_ms != 0U && now_ms != 0U &&
      static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
      static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
  bool saved_alarm_opt = false;
  std::string saved_alarm_ent;
  std::string saved_alarm_state;
  bool saved_therm_opt = false;
  std::string saved_therm_mode;
  int saved_therm_target = -1;
  bool saved_entry_opt = false;
  LockState saved_lock_state = LockState::UNKNOWN;
  GarageState saved_garage_state = GarageState::UNKNOWN;
  bool saved_vac_opt = false;
  std::string saved_vac_state;

  if (hub_edit_guard) {
    if (is_alarm_entity_target(hub.local_edit_entity)) {
      const AlarmPanelItem *ap = (hub.local_edit_entity == "home_hub.alarm")
                                     ? hub.active_alarm()
                                     : hub.find_alarm_by_id(hub.local_edit_entity);
      if (ap != nullptr && !ap->state.empty()) {
        saved_alarm_opt = true;
        saved_alarm_ent = ap->entity_id;
        saved_alarm_state = ap->state;
      }
    } else {
      if (const auto *th = find_climate_item_by_id_const(hub.local_edit_entity, hub)) {
        saved_therm_opt = true;
        saved_therm_mode = th->mode;
        saved_therm_target = th->target_temp;
      }
      for (const auto &entry : hub.entries) {
        if (entry.entity_id == hub.local_edit_entity) {
          saved_entry_opt = true;
          saved_lock_state = entry.lock_state;
          saved_garage_state = entry.garage_state;
          break;
        }
      }
      for (const auto &vac : hub.vacuums) {
        if (vac.entity_id == hub.local_edit_entity) {
          saved_vac_opt = true;
          saved_vac_state = vac.state;
          break;
        }
      }
    }
  }

  // Apply alarms_state (0x1E-joined state strings aligned with hub.alarms)
  {
    const std::string_view raw = f[static_cast<size_t>(HomeHubLiveField::ALARMS_STATE)];
    if (!raw.empty() && !hub.alarms.empty()) {
      size_t pos = 0U;
      size_t idx = 0U;
      while (pos <= raw.size() && idx < hub.alarms.size()) {
        const size_t sep = raw.find(kProtocolRecordSep, pos);
        const std::string_view rec =
            (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
        hub.alarms[idx].state = proto_unescape_subfield(rec);
        ++idx;
        if (sep == std::string_view::npos) break;
        pos = sep + 1U;
      }
    }
  }

  // Apply thermostats_state (0x1E-joined state|target_temp|current_temp aligned with hub.thermostats)
  {
    const std::string_view raw = f[static_cast<size_t>(HomeHubLiveField::THERMOSTATS_STATE)];
    if (!raw.empty() && !hub.thermostats.empty()) {
      size_t pos = 0U;
      size_t idx = 0U;
      while (pos <= raw.size() && idx < hub.thermostats.size()) {
        const size_t sep = raw.find(kProtocolRecordSep, pos);
        const std::string_view rec =
            (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
        std::string_view cols[3]{};
        if (proto_split_fields(rec, cols, 3U, '|') >= 3U) {
          auto &dst = hub.thermostats[idx];
          dst.mode = proto_unescape_subfield(cols[0]);
          const bool is_celsius = (dst.caps & kClimateCapCelsius) != 0U;
          const float min_valid_t = is_celsius ? 4.0f : 35.0f;
          const float max_valid_t = is_celsius ? 45.0f : 110.0f;
          const float th_temp = proto_parse_float(cols[1], NAN);
          dst.target_temp = (!std::isnan(th_temp) && th_temp >= min_valid_t && th_temp <= max_valid_t)
                                ? static_cast<int>(std::round(th_temp))
                                : -1;
          dst.current_temp = proto_parse_float(cols[2], NAN);
        }
        ++idx;
        if (sep == std::string_view::npos) break;
        pos = sep + 1U;
      }
    }
  }

  // Apply locks_state & garages_state (aligned with lock items then garage items in hub.entries)
  {
    const std::string_view lraw = f[static_cast<size_t>(HomeHubLiveField::LOCKS_STATE)];
    if (!lraw.empty()) {
      size_t pos = 0U;
      size_t eidx = 0U;
      while (pos <= lraw.size()) {
        while (eidx < hub.entries.size() && !hub.entries[eidx].is_lock) ++eidx;
        if (eidx >= hub.entries.size()) break;
        const size_t sep = lraw.find(kProtocolRecordSep, pos);
        const std::string_view rec =
            (sep == std::string_view::npos) ? lraw.substr(pos) : lraw.substr(pos, sep - pos);
        hub.entries[eidx].lock_state = parse_lock_state_str(rec);
        ++eidx;
        if (sep == std::string_view::npos) break;
        pos = sep + 1U;
      }
    }
    const std::string_view graw = f[static_cast<size_t>(HomeHubLiveField::GARAGES_STATE)];
    if (!graw.empty()) {
      size_t pos = 0U;
      size_t eidx = 0U;
      while (pos <= graw.size()) {
        while (eidx < hub.entries.size() && hub.entries[eidx].is_lock) ++eidx;
        if (eidx >= hub.entries.size()) break;
        const size_t sep = graw.find(kProtocolRecordSep, pos);
        const std::string_view rec =
            (sep == std::string_view::npos) ? graw.substr(pos) : graw.substr(pos, sep - pos);
        hub.entries[eidx].garage_state = parse_garage_state_str(rec);
        ++eidx;
        if (sep == std::string_view::npos) break;
        pos = sep + 1U;
      }
    }
  }

  // Apply vacuums_state (0x1E-joined state strings aligned with hub.vacuums)
  {
    const std::string_view vraw = f[static_cast<size_t>(HomeHubLiveField::VACUUMS_STATE)];
    if (!vraw.empty() && !hub.vacuums.empty()) {
      size_t pos = 0U;
      size_t idx = 0U;
      while (pos <= vraw.size() && idx < hub.vacuums.size()) {
        const size_t sep = vraw.find(kProtocolRecordSep, pos);
        const std::string_view rec =
            (sep == std::string_view::npos) ? vraw.substr(pos) : vraw.substr(pos, sep - pos);
        hub.vacuums[idx].state = normalize_vacuum_state_str(rec);
        ++idx;
        if (sep == std::string_view::npos) break;
        pos = sep + 1U;
      }
    }
  }

  if (hub_edit_guard) {
    if (saved_alarm_opt) {
      if (auto *ap = hub.find_alarm_by_id_mut(saved_alarm_ent)) {
        if (ap->state == saved_alarm_state) {
          hub.local_edit_entity.clear();
          hub.local_edit_ms = 0U;
        } else {
          ap->state = saved_alarm_state;
        }
      }
    } else if (saved_therm_opt) {
      bool matched_all = true;
      for (auto &th : hub.thermostats) {
        if (th.entity_id == hub.local_edit_entity) {
          if (th.mode != saved_therm_mode || th.target_temp != saved_therm_target) {
            matched_all = false;
            th.mode = saved_therm_mode;
            th.target_temp = saved_therm_target;
          }
        }
      }
      for (auto &ac_item : hub.area_climates) {
        if (ac_item.entity_id == hub.local_edit_entity) {
          if (ac_item.mode != saved_therm_mode || ac_item.target_temp != saved_therm_target) {
            matched_all = false;
            ac_item.mode = saved_therm_mode;
            ac_item.target_temp = saved_therm_target;
          }
        }
      }
      if (matched_all) {
        hub.local_edit_entity.clear();
        hub.local_edit_ms = 0U;
      }
    } else if (saved_entry_opt) {
      for (auto &entry : hub.entries) {
        if (entry.entity_id == hub.local_edit_entity) {
          if (entry.is_lock) {
            if (entry.lock_state == saved_lock_state) {
              hub.local_edit_entity.clear();
              hub.local_edit_ms = 0U;
            } else {
              entry.lock_state = saved_lock_state;
            }
          } else {
            if (entry.garage_state == saved_garage_state) {
              hub.local_edit_entity.clear();
              hub.local_edit_ms = 0U;
            } else {
              entry.garage_state = saved_garage_state;
            }
          }
          break;
        }
      }
    } else if (saved_vac_opt) {
      for (auto &vac : hub.vacuums) {
        if (vac.entity_id == hub.local_edit_entity) {
          if (vac.state == saved_vac_state) {
            hub.local_edit_entity.clear();
            hub.local_edit_ms = 0U;
          } else {
            vac.state = saved_vac_state;
          }
          break;
        }
      }
    }
  }
  return true;
}

// Parse Protocol v1 chunked cameras_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_cameras_catalog_payload(std::string_view payload, CamerasState &st) {
  constexpr size_t kCount = static_cast<size_t>(CamerasCatalogField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(CamerasCatalogField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(CamerasCatalogField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(CamerasCatalogField::HEADER_REV)], 0);
  if (epoch == 0U || rev == 0U) return false;
  if (epoch == st.catalog_epoch && rev <= st.catalog_rev) return false;
  proto_check_field_count("cameras_catalog", payload, kCount);

  const int raw_cidx = proto_parse_int(f[static_cast<size_t>(CamerasCatalogField::CHUNK_INDEX)], -1);
  const int raw_ccnt = proto_parse_int(f[static_cast<size_t>(CamerasCatalogField::CHUNK_COUNT)], 0);
  if (raw_cidx < 0 || raw_ccnt <= 0 || raw_cidx >= raw_ccnt || raw_ccnt > kLimitCamerasMaxChunks) {
    return false;
  }
  const uint16_t chunk_idx = static_cast<uint16_t>(raw_cidx);
  const uint16_t chunk_cnt = static_cast<uint16_t>(raw_ccnt);

  if (chunk_idx == 0U) {
    if (st.stage_chunk_count > 0U && st.stage_epoch == epoch && rev < st.stage_rev) {
      return false;
    }
    st.clear_catalog_staging();
    st.stage_epoch = epoch;
    st.stage_rev = rev;
    st.stage_chunk_count = chunk_cnt;
    st.stage_next_chunk = 1U;
    st.stage_snapshot_url = std::string(f[static_cast<size_t>(CamerasCatalogField::CAMERA_SNAPSHOT_URL)]);
    st.stage_stream_url   = std::string(f[static_cast<size_t>(CamerasCatalogField::CAMERA_STREAM_URL)]);
    st.stage_screensaver_cameras = std::string(f[static_cast<size_t>(CamerasCatalogField::SCREENSAVER_CAMERAS)]);
    (void)parse_doorbell_reply_phrases(
        f[static_cast<size_t>(CamerasCatalogField::DOORBELL_REPLY_PHRASES)],
        st.stage_reply_phrases, /*include_defaults=*/false);
  } else {
    if (st.stage_epoch != epoch || st.stage_rev != rev) return false;
    if (st.stage_chunk_count != chunk_cnt || chunk_idx != st.stage_next_chunk) {
      st.clear_catalog_staging();
      return false;
    }
    st.stage_next_chunk = static_cast<uint16_t>(chunk_idx + 1U);
  }

  (void)append_cameras_records(f[static_cast<size_t>(CamerasCatalogField::CAMERAS_SUMMARY)],
                               st.stage_records, MAX_CAMERA_SLOTS);
  if (st.stage_next_chunk < chunk_cnt) {
    return false;
  }

  st.catalog_epoch = epoch;
  st.catalog_rev = rev;
  st.cold_has_cameras = false;
  st.camera_snapshot_url = std::move(st.stage_snapshot_url);
  st.camera_stream_url   = std::move(st.stage_stream_url);
  st.screensaver_cameras = std::move(st.stage_screensaver_cameras);
  st.records             = std::move(st.stage_records);
  st.reply_phrases       = std::move(st.stage_reply_phrases);
  st.clear_catalog_staging();
  st.catalog_hash = hash_cameras_catalog(st);
  return true;
}

// Parse Protocol v1 cameras_live payload ("v1\x1f<epoch>\x1f<rev>\x1f<doorbell_talk_state>")
bool parse_proto_cameras_live_payload(std::string_view payload, CamerasState &st) {
  constexpr size_t kCount = static_cast<size_t>(CamerasLiveField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(CamerasLiveField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(CamerasLiveField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(CamerasLiveField::HEADER_REV)], 0);
  if (!apply_if_newer(st.live_epoch, st.live_rev, epoch, rev)) return false;
  proto_check_field_count("cameras_live", payload, kCount);

  st.doorbell_talk_state = std::string(f[static_cast<size_t>(CamerasLiveField::DOORBELL_TALK_STATE)]);
  return true;
}

// Parse Protocol v1 active_media payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_media_payload(std::string_view payload,
                            MediaState &st,
                            uint32_t now_ms) {
  constexpr size_t kCount = static_cast<size_t>(MediaField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(MediaField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(MediaField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(MediaField::HEADER_REV)], 0);
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  proto_check_field_count("active_media", payload, kCount);

  const std::string prev_spk = st.active_speaker;
  const std::string prev_title = st.title;
  const std::string prev_artist = st.artist;

  st.state          = std::string(f[static_cast<size_t>(MediaField::STATE)]);
  st.playback_state = parse_media_playback_state(st.state);
  st.playing        = (st.playback_state == MediaPlaybackState::Playing);
  st.title          = std::string(f[static_cast<size_t>(MediaField::TITLE)]);
  st.artist         = std::string(f[static_cast<size_t>(MediaField::ARTIST)]);
  st.album          = std::string(f[static_cast<size_t>(MediaField::ALBUM)]);
  st.duration       = proto_parse_float(f[static_cast<size_t>(MediaField::DURATION)], 0.0f);
  const float in_pos = proto_parse_float(f[static_cast<size_t>(MediaField::POSITION)], 0.0f);
  float raw_vol     = proto_parse_float(f[static_cast<size_t>(MediaField::VOLUME)], NAN);
  if (!std::isnan(raw_vol)) {
    st.volume     = std::max(0.0f, std::min(1.0f, raw_vol * 0.01f));
    st.has_volume = true;
  } else {
    st.has_volume = false;
  }
  st.media_type     = std::string(f[static_cast<size_t>(MediaField::MEDIA_TYPE)]);
  st.art_url        = std::string(f[static_cast<size_t>(MediaField::ART_URL)]);
  st.active_speaker = std::string(f[static_cast<size_t>(MediaField::ACTIVE_SPEAKER)]);
  st.speaker_name   = std::string(f[static_cast<size_t>(MediaField::SPEAKER_NAME)]);
  st.last_speaker   = std::string(f[static_cast<size_t>(MediaField::LAST_SPEAKER)]);
  st.local_speaker  = std::string(f[static_cast<size_t>(MediaField::LOCAL_SPEAKER)]);
  st.is_local       = proto_parse_bool(f[static_cast<size_t>(MediaField::IS_LOCAL)]);
  const bool in_shuffle = proto_parse_bool(f[static_cast<size_t>(MediaField::SHUFFLE)]);
  const std::string_view rep_sv = f[static_cast<size_t>(MediaField::REPEAT)];
  const uint8_t in_repeat = parse_music_repeat_mode(rep_sv);
  const bool in_muted = proto_parse_bool(f[static_cast<size_t>(MediaField::MUTED)]);
  const bool in_favorite = proto_parse_bool(f[static_cast<size_t>(MediaField::FAVORITE)]);

  if (&st == &media_state()) {
    auto &m = runtime_state().music;
    if (!prev_spk.empty() && prev_spk != st.active_speaker) {
      m.clear_optimistic_holdoffs();
      m.has_local_vol_tap = false;
      m.last_local_vol_tap_ms = 0U;
    } else if (prev_title != st.title || prev_artist != st.artist) {
      m.opt_pos_ms = 0U;
      m.opt_favorite_ms = 0U;
    }
    auto holdoff_active = [now_ms](uint32_t ts) noexcept -> bool {
      if (ts == 0U || now_ms == 0U) return false;
      const uint32_t dt = static_cast<uint32_t>(now_ms - ts);
      return dt < MusicRuntimeState::kOptimisticHoldoffMs;
    };
    if (holdoff_active(m.opt_pos_ms)) {
      m.opt_pos_canonical = in_pos;
      m.opt_pos_canonical_updated_ms = now_ms;
      if (std::fabs(in_pos - st.position) <= 3.0f) {
        st.position = in_pos;
        st.position_updated_ms = now_ms;
        m.opt_pos_ms = 0U;
      }
    } else {
      st.position = in_pos;
      if (now_ms != 0U) st.position_updated_ms = now_ms;
      m.opt_pos_ms = 0U;
    }
    if (holdoff_active(m.opt_shuffle_ms)) {
      m.opt_shuffle_canonical = in_shuffle;
      if (in_shuffle == st.shuffle) m.opt_shuffle_ms = 0U;
    } else {
      st.shuffle = in_shuffle;
      m.opt_shuffle_ms = 0U;
    }
    if (holdoff_active(m.opt_repeat_ms)) {
      m.opt_repeat_canonical = in_repeat;
      if (in_repeat == st.repeat_mode) m.opt_repeat_ms = 0U;
    } else {
      st.repeat_mode = in_repeat;
      m.opt_repeat_ms = 0U;
    }
    if (holdoff_active(m.opt_muted_ms)) {
      m.opt_muted_canonical = in_muted;
      if (in_muted == st.muted) m.opt_muted_ms = 0U;
    } else {
      st.muted = in_muted;
      m.opt_muted_ms = 0U;
    }
    if (holdoff_active(m.opt_favorite_ms)) {
      m.opt_favorite_canonical = in_favorite;
      if (in_favorite == st.favorite) m.opt_favorite_ms = 0U;
    } else {
      st.favorite = in_favorite;
      m.opt_favorite_ms = 0U;
    }
  } else {
    st.position = in_pos;
    if (now_ms != 0U) st.position_updated_ms = now_ms;
    st.shuffle = in_shuffle;
    st.repeat_mode = in_repeat;
    st.muted = in_muted;
    st.favorite = in_favorite;
  }

  st.queue_count    = std::max(0, proto_parse_int(f[static_cast<size_t>(MediaField::QUEUE_COUNT)], 0));
  const uint32_t raw_mcaps = proto_parse_u32(f[static_cast<size_t>(MediaField::MEDIA_CAPS)], 0U);
  st.media_caps     = (raw_mcaps != 0U)
                          ? static_cast<uint16_t>(raw_mcaps & 0xFFFFU)
                          : (st.active_speaker.empty() ? 0U : kMediaCapDefault);
  st.is_default_speaker = proto_parse_bool(f[static_cast<size_t>(MediaField::IS_DEFAULT_SPEAKER)]);
  return true;
}

// Parse Protocol v1 chunked remote_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_remote_catalog_payload(std::string_view payload, RemoteState &st) {
  constexpr size_t kCount = static_cast<size_t>(RemoteCatalogField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(RemoteCatalogField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(RemoteCatalogField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(RemoteCatalogField::HEADER_REV)], 0);
  if (epoch == 0U || rev == 0U) return false;
  if (epoch == st.catalog_epoch && rev <= st.catalog_rev) return false;
  proto_check_field_count("remote_catalog", payload, kCount);

  const int raw_cidx = proto_parse_int(f[static_cast<size_t>(RemoteCatalogField::CHUNK_INDEX)], -1);
  const int raw_ccnt = proto_parse_int(f[static_cast<size_t>(RemoteCatalogField::CHUNK_COUNT)], 0);
  if (raw_cidx < 0 || raw_ccnt <= 0 || raw_cidx >= raw_ccnt || raw_ccnt > kLimitRemoteMaxChunks) {
    return false;
  }
  const uint16_t chunk_idx = static_cast<uint16_t>(raw_cidx);
  const uint16_t chunk_cnt = static_cast<uint16_t>(raw_ccnt);
  const int total_count = std::clamp(
      proto_parse_int(f[static_cast<size_t>(RemoteCatalogField::TOTAL_COUNT)], 0), 0, MAX_REMOTE_SLOTS);

  if (chunk_idx == 0U) {
    if (st.stage_chunk_count > 0U && st.stage_epoch == epoch && rev < st.stage_rev) {
      return false;
    }
    st.clear_catalog_staging();
    st.stage_epoch = epoch;
    st.stage_rev = rev;
    st.stage_chunk_count = chunk_cnt;
    st.stage_next_chunk = 1U;
    st.stage_total_count = total_count;
  } else {
    if (st.stage_epoch != epoch || st.stage_rev != rev) return false;
    if (st.stage_chunk_count != chunk_cnt || chunk_idx != st.stage_next_chunk) {
      st.clear_catalog_staging();
      return false;
    }
    st.stage_next_chunk = static_cast<uint16_t>(chunk_idx + 1U);
  }

  append_remote_meta_records(f[static_cast<size_t>(RemoteCatalogField::SLOTS_META)], st.stage_slots);
  if (st.stage_next_chunk < chunk_cnt) {
    return false;
  }

  // Preserve per-slot is_on by entity_id across catalog re-commits to avoid power icon flicker.
  for (auto &dst : st.stage_slots) {
    if (dst.entity_id.empty()) continue;
    for (const auto &old : st.catalog_slots) {
      if (old.entity_id == dst.entity_id) {
        dst.is_on = old.is_on;
        break;
      }
    }
  }

  st.catalog_epoch = epoch;
  st.catalog_rev = rev;
  st.cold_has_remote = false;
  st.configured_count = st.stage_total_count;
  st.catalog_slots = std::move(st.stage_slots);
  st.clear_catalog_staging();
  st.catalog_hash = hash_remote_catalog(st);
  return true;
}

// Parse Protocol v1 remote_live payload ("v1\x1f<epoch>\x1f<rev>\x1f<catalog_rev>\x1f...")
bool parse_proto_remote_live_payload(std::string_view payload, RemoteState &st) {
  constexpr size_t kCount = static_cast<size_t>(RemoteLiveField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(RemoteLiveField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(RemoteLiveField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(RemoteLiveField::HEADER_REV)], 0);
  if (epoch == 0U || rev == 0U) return false;
  if (epoch == st.live_epoch && rev <= st.live_rev) return false;

  const uint32_t cat_rev = proto_parse_u32(f[static_cast<size_t>(RemoteLiveField::CATALOG_REV)], 0);
  if (cat_rev != 0U && (st.catalog_epoch != epoch || st.catalog_rev != cat_rev)) {
    return false;
  }
  st.live_epoch = epoch;
  st.live_rev = rev;
  proto_check_field_count("remote_live", payload, kCount);
  st.cold_has_remote = false;

  const int slot_1based = proto_parse_int(f[static_cast<size_t>(RemoteLiveField::ACTIVE_SLOT)], 1);
  st.active_slot        = (slot_1based > 0) ? (slot_1based - 1) : 0;
  st.configured_count   = proto_parse_int(f[static_cast<size_t>(RemoteLiveField::CONFIGURED_COUNT)], 0);
  const std::string_view bits = f[static_cast<size_t>(RemoteLiveField::SLOT_STATES)];
  for (size_t i = 0U; i < st.catalog_slots.size(); ++i) {
    if (i < bits.size()) {
      st.catalog_slots[i].is_on = (bits[i] == '1');
    }
  }
  st.vol_target_name = std::string(f[static_cast<size_t>(RemoteLiveField::VOL_TARGET_NAME)]);
  const float raw_vol = proto_parse_float(f[static_cast<size_t>(RemoteLiveField::VOL_PCT)], NAN);
  if (!std::isnan(raw_vol) && raw_vol >= 0.0f) {
    const float clamped_vol = std::clamp(raw_vol, 0.0f, 100.0f);
    st.vol_half_pct = std::clamp(static_cast<int>(std::lround(clamped_vol * 2.0f)), 0, 200);
    st.vol_pct      = std::clamp(static_cast<int>(std::lround(clamped_vol)), 0, 100);
  } else {
    st.vol_half_pct = -1;
    st.vol_pct      = -1;
  }
  st.vol_muted      = proto_parse_bool(f[static_cast<size_t>(RemoteLiveField::VOL_MUTED)]);
  const uint32_t raw_vcaps = proto_parse_u32(f[static_cast<size_t>(RemoteLiveField::VOL_CAPS)], 0U);
  st.vol_caps       = static_cast<uint16_t>(raw_vcaps & 0xFFFFU);
  const uint32_t raw_rcaps = proto_parse_u32(f[static_cast<size_t>(RemoteLiveField::REMOTE_CAPS)], 0U);
  st.remote_caps    = static_cast<uint16_t>(raw_rcaps & 0xFFFFU);
  st.session_active = proto_parse_bool(f[static_cast<size_t>(RemoteLiveField::SESSION_ACTIVE)]);
  return true;
}

// Parse Protocol v1 weather payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_weather_payload(std::string_view payload, WeatherState &st) {
  constexpr size_t kCount = static_cast<size_t>(WeatherField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(WeatherField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(WeatherField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(WeatherField::HEADER_REV)], 0);
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  proto_check_field_count("weather_forecast", payload, kCount);

  st.condition        = std::string(f[static_cast<size_t>(WeatherField::CONDITION)]);
  st.temperature      = proto_parse_float(f[static_cast<size_t>(WeatherField::TEMPERATURE)], NAN);
  st.humidity         = proto_parse_float(f[static_cast<size_t>(WeatherField::HUMIDITY)], NAN);
  st.wind_speed       = proto_parse_float(f[static_cast<size_t>(WeatherField::WIND_SPEED)], NAN);
  st.wind_bearing     = proto_parse_float(f[static_cast<size_t>(WeatherField::WIND_BEARING)], NAN);
  st.high             = proto_parse_float(f[static_cast<size_t>(WeatherField::HIGH)], NAN);
  st.low              = proto_parse_float(f[static_cast<size_t>(WeatherField::LOW)], NAN);
  st.forecast_5d      = std::string(f[static_cast<size_t>(WeatherField::FORECAST_5D)]);
  st.sun_state        = std::string(f[static_cast<size_t>(WeatherField::SUN_STATE)]);
  st.sun_elevation    = proto_parse_float(f[static_cast<size_t>(WeatherField::SUN_ELEVATION)], NAN);
  st.sun_azimuth      = proto_parse_float(f[static_cast<size_t>(WeatherField::SUN_AZIMUTH)], NAN);
  st.sun_next_rising  = std::string(f[static_cast<size_t>(WeatherField::SUN_NEXT_RISING)]);
  st.sun_next_setting = std::string(f[static_cast<size_t>(WeatherField::SUN_NEXT_SETTING)]);
  st.moon_phase       = std::string(f[static_cast<size_t>(WeatherField::MOON_PHASE)]);
  st.temp_unit        = normalize_weather_temp_unit(f[static_cast<size_t>(WeatherField::TEMP_UNIT)]);
  return true;
}

// Parse Protocol v1 calendar payload
// ("v1\x1f<epoch>\x1f<rev>\x1f<summary>\x1f<count>\x1f<calendars_meta>\x1f<locations_catalog>")
bool parse_proto_calendar_payload(std::string_view payload, CalendarState &st) {
  constexpr size_t kCount = static_cast<size_t>(CalendarField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(CalendarField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(CalendarField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(CalendarField::HEADER_REV)], 0);
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  proto_check_field_count("calendar_agenda", payload, kCount);

  st.summary           = std::string(f[static_cast<size_t>(CalendarField::SUMMARY)]);
  st.count             = proto_parse_int(f[static_cast<size_t>(CalendarField::EVENT_COUNT)], 0);
  st.calendars_meta    = std::string(f[static_cast<size_t>(CalendarField::CALENDARS_META)]);
  st.locations_catalog = std::string(f[static_cast<size_t>(CalendarField::LOCATIONS_CATALOG)]);
  return true;
}

namespace {

bool parse_strict_nonneg_int(std::string_view raw, int &out) noexcept {
  const std::string_view sv = trim_ascii_ws(raw);
  if (sv.empty()) return false;
  int val = 0;
  for (char ch : sv) {
    if (ch < '0' || ch > '9') return false;
    if (val > 100000) return false;
    val = val * 10 + (ch - '0');
  }
  out = val;
  return true;
}

void parse_pinned_page_titles_blob(std::string_view blob, std::vector<PinnedPageTitle> &dst) {
  dst.clear();
  if (blob.empty()) return;
  size_t start = 0;
  while (start <= blob.size() && dst.size() < ShortcutsState::kMaxPinnedPageTitles) {
    const size_t pos = blob.find(kProtocolRecordSep, start);
    const std::string_view rec =
        (pos == std::string_view::npos) ? blob.substr(start) : blob.substr(start, pos - start);
    const size_t bar = rec.find('|');
    if (bar != std::string_view::npos) {
      int pg_idx = -1;
      if (parse_strict_nonneg_int(rec.substr(0U, bar), pg_idx) &&
          pg_idx >= 0 && pg_idx < kTileGridMaxLogicalPages) {
        const std::string unescaped = proto_unescape_subfield(rec.substr(bar + 1U));
        const std::string_view trimmed = trim_ascii_ws(unescaped);
        if (!trimmed.empty()) {
          std::string clamped(utf8_safe_prefix(trimmed, static_cast<size_t>(kLimitPinnedPageTitleMaxChars)));
          bool updated = false;
          for (auto &existing : dst) {
            if (static_cast<int>(existing.page) == pg_idx) {
              existing.title = std::move(clamped);
              updated = true;
              break;
            }
          }
          if (!updated) {
            dst.push_back(PinnedPageTitle{static_cast<uint8_t>(pg_idx), std::move(clamped)});
          }
        }
      }
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1U;
  }
}

}  // namespace

bool parse_shortcut_record(std::string_view rec, ShortcutItem &out_item) {
  if (rec.empty()) return false;
  std::string_view cols[15]{};
  const size_t n = proto_split_fields(rec, cols, 15, '|');
  if (n < 15U) return false;
  out_item = ShortcutItem{};
  const std::string_view kind_sv = cols[0];
  const std::string_view target_sv = cols[1];
  const std::string_view action_sv = cols[2];
  const std::string_view label_sv = cols[3];
  const std::string_view icon_sv = cols[4];
  const std::string_view confirm_sv = cols[5];
  const std::string_view state_sv = cols[6];
  const std::string_view badge_sv = trim_ascii_ws(cols[7]);
  const std::string_view accent_sv = trim_ascii_ws(cols[8]);

  int p_val = -1;
  int c_val = -1;
  int r_val = -1;
  const bool explicit_pos =
      parse_strict_nonneg_int(cols[9], p_val) && p_val >= 0 && p_val < kTileGridMaxLogicalPages &&
      parse_strict_nonneg_int(cols[10], c_val) && c_val >= 0 && c_val < kTileGridMaxCols &&
      parse_strict_nonneg_int(cols[11], r_val) && r_val >= 0 && r_val < kTileGridMaxRows;
  const int8_t parsed_page = explicit_pos ? static_cast<int8_t>(p_val) : static_cast<int8_t>(-1);
  const int8_t parsed_col  = explicit_pos ? static_cast<int8_t>(c_val) : static_cast<int8_t>(-1);
  const int8_t parsed_row  = explicit_pos ? static_cast<int8_t>(r_val) : static_cast<int8_t>(-1);
  int cs_val = 1;
  int rs_val = 1;
  const uint8_t parsed_col_span =
      parse_strict_nonneg_int(cols[12], cs_val)
          ? static_cast<uint8_t>(std::clamp(cs_val, 1, kTileGridMaxCols))
          : 1U;
  const uint8_t parsed_row_span =
      parse_strict_nonneg_int(cols[13], rs_val)
          ? static_cast<uint8_t>(std::clamp(rs_val, 1, kTileGridMaxRows))
          : 1U;

  std::string parsed_value_text;
  if (!cols[14].empty()) {
    const std::string unescaped_val = proto_unescape_subfield(cols[14]);
    const std::string_view trimmed_val = trim_ascii_ws(unescaped_val);
    if (!trimmed_val.empty()) {
      parsed_value_text.assign(utf8_safe_prefix(trimmed_val, static_cast<size_t>(kLimitShortcutValueTextMaxBytes)));
    }
  }

  auto parse_badge_style = [](std::string_view sv) noexcept -> ShortcutBadgeStyle {
    if (eq_ascii_ci_sv(sv, "inverted")) return ShortcutBadgeStyle::INVERTED;
    return ShortcutBadgeStyle::GLASS;
  };
  uint32_t parsed_custom_rgb = 0U;
  auto parse_accent = [&](std::string_view sv) noexcept -> ShortcutAccent {
    if (eq_ascii_ci_sv(sv, "primary")) return ShortcutAccent::PRIMARY;
    if (eq_ascii_ci_sv(sv, "gold")) return ShortcutAccent::GOLD;
    if (eq_ascii_ci_sv(sv, "green")) return ShortcutAccent::GREEN;
    if (eq_ascii_ci_sv(sv, "red")) return ShortcutAccent::RED;
    if (eq_ascii_ci_sv(sv, "orange")) return ShortcutAccent::ORANGE;
    const uint32_t rgb = parse_hex_rgb_u24(sv, 0xFFFFFFFFU);
    if (rgb != 0xFFFFFFFFU) {
      parsed_custom_rgb = rgb;
      return ShortcutAccent::CUSTOM;
    }
    parsed_custom_rgb = 0U;
    return ShortcutAccent::DEFAULT;
  };
  const ShortcutBadgeStyle parsed_badge = parse_badge_style(badge_sv);
  const ShortcutAccent parsed_accent = parse_accent(accent_sv);

  if (kind_sv == "route") {
    out_item.kind = ShortcutKind::ROUTE;
    if (target_sv == "app:settings") {
      out_item.route_id = RouteId::SETTINGS_ROOT;
      out_item.target = "app:settings";
      out_item.label = label_sv.empty() ? "Settings" : proto_unescape_subfield(label_sv);
    } else {
      const auto *spec = find_shortcut_route(target_sv);
      if (spec == nullptr) return false;
      out_item.route_id = spec->id;
      out_item.target = spec->token;
      out_item.label = label_sv.empty() ? std::string(spec->label) : proto_unescape_subfield(label_sv);
    }
    out_item.icon = proto_unescape_subfield(icon_sv);
    out_item.confirm = false;
    out_item.state = -1;
    out_item.badge_style = parsed_badge;
    out_item.accent = parsed_accent;
    out_item.custom_accent_rgb = parsed_custom_rgb;
    out_item.page = parsed_page;
    out_item.col = parsed_col;
    out_item.row = parsed_row;
    out_item.col_span = parsed_col_span;
    out_item.row_span = parsed_row_span;
    out_item.page_target = -1;
    out_item.value_text = std::move(parsed_value_text);
    return true;
  }

  if (kind_sv == "entity") {
    if (target_sv.empty() || target_sv.find('.') == std::string_view::npos || action_sv.empty()) {
      return false;
    }
    out_item.kind = ShortcutKind::ENTITY;
    out_item.route_id = RouteId::NONE;
    out_item.target = proto_unescape_subfield(target_sv);
    out_item.action = proto_unescape_subfield(action_sv);
    out_item.label = label_sv.empty() ? out_item.target : proto_unescape_subfield(label_sv);
    out_item.icon = proto_unescape_subfield(icon_sv);
    out_item.confirm = proto_parse_bool(confirm_sv);
    const int parsed_state = proto_parse_int(state_sv, -1);
    out_item.state = static_cast<int8_t>(std::clamp(parsed_state, -1, 2));
    out_item.badge_style = parsed_badge;
    out_item.accent = parsed_accent;
    out_item.custom_accent_rgb = parsed_custom_rgb;
    out_item.page = parsed_page;
    out_item.col = parsed_col;
    out_item.row = parsed_row;
    out_item.col_span = parsed_col_span;
    out_item.row_span = parsed_row_span;
    out_item.page_target = -1;
    out_item.value_text = std::move(parsed_value_text);
    return true;
  }

  if (kind_sv == "page") {
    int pg_target = -1;
    if (!parse_strict_nonneg_int(target_sv, pg_target) ||
        pg_target < 0 || pg_target >= kTileGridMaxLogicalPages) {
      return false;
    }
    out_item.kind = ShortcutKind::PAGE;
    out_item.route_id = RouteId::NONE;
    out_item.page_target = static_cast<int8_t>(pg_target);
    out_item.target = std::to_string(pg_target);
    out_item.action.clear();
    out_item.label = label_sv.empty() ? ("Page " + std::to_string(pg_target + 1)) : proto_unescape_subfield(label_sv);
    out_item.icon = proto_unescape_subfield(icon_sv);
    out_item.confirm = false;
    out_item.state = -1;
    out_item.badge_style = parsed_badge;
    out_item.accent = parsed_accent;
    out_item.custom_accent_rgb = parsed_custom_rgb;
    out_item.page = parsed_page;
    out_item.col = parsed_col;
    out_item.row = parsed_row;
    out_item.col_span = parsed_col_span;
    out_item.row_span = parsed_row_span;
    out_item.value_text = std::move(parsed_value_text);
    return true;
  }

  return false;
}

void append_shortcut_records_blob(std::string_view blob,
                                  std::vector<ShortcutItem> &dst,
                                  size_t max_total,
                                  bool is_pinned_list) {
  if (blob.empty()) return;
  uint32_t dropped = 0U;
  size_t start = 0;
  while (start <= blob.size()) {
    size_t pos = blob.find(kProtocolRecordSep, start);
    std::string_view rec = (pos == std::string_view::npos) ? blob.substr(start) : blob.substr(start, pos - start);
    if (!rec.empty()) {
      if (dst.size() >= max_total) {
        ++dropped;
      } else {
        ShortcutItem item{};
        if (parse_shortcut_record(rec, item)) {
          const bool skip_page_on_dock = (!is_pinned_list && item.kind == ShortcutKind::PAGE);
          const bool skip_dock_only_on_pinned =
              (is_pinned_list && item.kind == ShortcutKind::ROUTE &&
               (item.route_id == RouteId::APP_PINNED ||
                (shortcut_route_spec(item.route_id) != nullptr && shortcut_route_spec(item.route_id)->dock_only)));
          if (!skip_page_on_dock && !skip_dock_only_on_pinned) {
            dst.push_back(std::move(item));
          }
        }
      }
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  if (dropped > 0U) {
    note_proto_truncated_records(is_pinned_list ? "shortcuts_pinned" : "shortcuts_dock", dropped);
  }
}

// Parse Protocol v1 shortcuts payload ("v1\x1f<epoch>\x1f<rev>\x1f<chunk_index>\x1f<chunk_count>\x1f<dock_items>\x1f<pinned_total>\x1f<pinned_items>")
// Returns true ONLY when the final chunk of a newer snapshot commits atomically.
bool parse_proto_shortcuts_payload(std::string_view payload, ShortcutsState &st) {
  constexpr size_t kCount = static_cast<size_t>(ShortcutsField::COUNT);
  std::string_view f[kCount]{};
  const size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(ShortcutsField::HEADER_VERSION)] != "v1") {
    return false;
  }
  const uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(ShortcutsField::HEADER_EPOCH)], 0);
  const uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(ShortcutsField::HEADER_REV)], 0);
  if (epoch == 0 || rev == 0) return false;
  if (epoch == st.epoch && rev <= st.rev) return false;
  proto_check_field_count("shortcuts", payload, kCount);

  const int raw_chunk_idx = proto_parse_int(f[static_cast<size_t>(ShortcutsField::CHUNK_INDEX)], -1);
  const int raw_chunk_cnt = proto_parse_int(f[static_cast<size_t>(ShortcutsField::CHUNK_COUNT)], 0);
  if (raw_chunk_idx < 0 || raw_chunk_cnt <= 0 || raw_chunk_idx >= raw_chunk_cnt ||
      raw_chunk_cnt > kLimitShortcutsMaxChunks) {
    return false;
  }
  const uint16_t chunk_idx = static_cast<uint16_t>(raw_chunk_idx);
  const uint16_t chunk_cnt = static_cast<uint16_t>(raw_chunk_cnt);
  const int raw_pinned_total = std::max(0, proto_parse_int(f[static_cast<size_t>(ShortcutsField::PINNED_TOTAL)], 0));
  const uint16_t pinned_total = static_cast<uint16_t>(
      std::min<size_t>(static_cast<size_t>(raw_pinned_total), ShortcutsState::kMaxPinnedItems));

  if (chunk_idx == 0U) {
    if (st.staging_chunk_count > 0U && st.staging_epoch == epoch && rev < st.staging_rev) {
      return false;
    }
    st.staging_epoch = epoch;
    st.staging_rev = rev;
    st.staging_chunk_count = chunk_cnt;
    st.staging_next_chunk = 1U;
    st.staging_pinned_total = pinned_total;
    st.staging_dock_items.clear();
    st.staging_pinned_items.clear();
    st.staged_pinned_page_titles.clear();
    if (pinned_total > 0U) {
      st.staging_pinned_items.reserve(pinned_total);
    }
    append_shortcut_records_blob(f[static_cast<size_t>(ShortcutsField::DOCK_ITEMS)],
                                 st.staging_dock_items, ShortcutsState::kMaxDockItems, false);
    append_shortcut_records_blob(f[static_cast<size_t>(ShortcutsField::PINNED_ITEMS)],
                                 st.staging_pinned_items, ShortcutsState::kMaxPinnedItems, true);
    parse_pinned_page_titles_blob(f[static_cast<size_t>(ShortcutsField::PINNED_PAGE_TITLES)],
                                  st.staged_pinned_page_titles);
  } else {
    if (st.staging_epoch != epoch || st.staging_rev != rev) {
      return false;
    }
    if (st.staging_chunk_count != chunk_cnt || chunk_idx != st.staging_next_chunk) {
      st.staging_epoch = 0;
      st.staging_rev = 0;
      st.staging_chunk_count = 0;
      st.staging_next_chunk = 0;
      st.staging_pinned_total = 0;
      st.staging_dock_items.clear();
      st.staging_pinned_items.clear();
      st.staged_pinned_page_titles.clear();
      return false;
    }
    st.staging_next_chunk = static_cast<uint16_t>(chunk_idx + 1U);
    append_shortcut_records_blob(f[static_cast<size_t>(ShortcutsField::PINNED_ITEMS)],
                                 st.staging_pinned_items, ShortcutsState::kMaxPinnedItems, true);
  }

  if (st.staging_next_chunk < chunk_cnt) {
    return false;
  }

  st.epoch = epoch;
  st.rev = rev;
  st.dock_configured = true;
  st.live_received = true;
  st.cold_pinned_total = static_cast<uint16_t>(st.staging_pinned_items.size());
  st.dock_items = std::move(st.staging_dock_items);
  st.pinned_items = std::move(st.staging_pinned_items);
  st.pinned_page_titles = std::move(st.staged_pinned_page_titles);
  st.staging_epoch = 0;
  st.staging_rev = 0;
  st.staging_chunk_count = 0;
  st.staging_next_chunk = 0;
  st.staging_pinned_total = 0;
  st.staging_dock_items.clear();
  st.staging_pinned_items.clear();
  st.staged_pinned_page_titles.clear();
  return true;
}

void build_shortcut_confirm_copy(const ShortcutItem &item,
                                 std::string &out_title,
                                 std::string &out_line1,
                                 std::string &out_line2,
                                 std::string &out_verb_btn,
                                 bool &out_is_danger) {
  out_title = "CONFIRM ACTION";
  out_line1 = item.label.empty() ? item.target : item.label;
  out_is_danger = false;

  const size_t dot = item.target.find('.');
  const std::string_view dom =
      (dot != std::string::npos) ? std::string_view(item.target).substr(0, dot) : std::string_view{};
  const std::string_view act(item.action);

  if (act == "toggle") {
    if (dom == "cover" || dom == "valve") {
      out_verb_btn = (item.state == 1) ? "Close" : ((item.state == 0) ? "Open" : "Toggle");
    } else if (dom == "lock") {
      out_verb_btn = (item.state == 1) ? "Lock" : ((item.state == 0) ? "Unlock" : "Toggle");
      out_is_danger = (item.state != 1);
    } else {
      out_verb_btn = (item.state == 1) ? "Turn Off" : ((item.state == 0) ? "Turn On" : "Toggle");
    }
  } else if (act == "turn_on") {
    if (dom == "scene") out_verb_btn = "Activate";
    else if (dom == "script") out_verb_btn = "Run";
    else out_verb_btn = "Turn On";
    if (dom == "siren") out_is_danger = true;
  } else if (act == "turn_off") {
    out_verb_btn = (dom == "script") ? "Stop" : "Turn Off";
  } else if (act == "open_cover" || act == "open_valve" || act == "open") {
    out_verb_btn = "Open";
    if (dom == "lock") out_is_danger = true;
  } else if (act == "close_cover" || act == "close_valve") {
    out_verb_btn = "Close";
  } else if (act == "stop_cover" || act == "stop_valve" || act == "stop") {
    out_verb_btn = "Stop";
  } else if (act == "trigger") {
    out_verb_btn = "Trigger";
  } else if (act == "press") {
    out_verb_btn = "Press";
  } else if (act == "lock") {
    out_verb_btn = "Lock";
  } else if (act == "unlock") {
    out_verb_btn = "Unlock";
    out_is_danger = true;
  } else if (act == "disarm") {
    out_verb_btn = "Disarm";
    out_is_danger = true;
  } else if (act == "arm_home") {
    out_verb_btn = "Arm Home";
  } else if (act == "arm_away") {
    out_verb_btn = "Arm Away";
  } else if (act == "arm_night") {
    out_verb_btn = "Arm Night";
  } else if (act == "arm_vacation") {
    out_verb_btn = "Arm Vacation";
  } else if (act == "start" || act == "start_mowing") {
    out_verb_btn = "Start";
  } else if (act == "pause") {
    out_verb_btn = "Pause";
  } else if (act == "return_to_base" || act == "dock") {
    out_verb_btn = "Dock";
  } else if (act == "clean_spot") {
    out_verb_btn = "Spot Clean";
  } else if (act == "locate") {
    out_verb_btn = "Locate";
  } else if (act == "media_play_pause") {
    out_verb_btn = (item.state == 1) ? "Pause" : "Play";
  } else if (act == "media_next_track") {
    out_verb_btn = "Next Track";
  } else if (act == "select_next") {
    out_verb_btn = "Next Option";
  } else if (act == "select_previous") {
    out_verb_btn = "Prev Option";
  } else {
    out_verb_btn = "Confirm";
  }

  out_line2 = out_verb_btn + " now?";
}

int collect_effective_dock_items(ShortcutItem *out_items,
                                 int max_items,
                                 const ShortcutsState &st) {
  if (out_items == nullptr || max_items <= 0) return 0;
  const bool has_pinned = !st.pinned_items.empty() || (!st.live_received && st.cold_pinned_total > 0U);
  const bool has_remote = has_effective_remote_available();
  const bool has_cameras = has_effective_cameras_available();
  int count = 0;

  auto push_item = [&](const ShortcutItem &src) {
    if (count >= max_items - 1) return;  // Reserve final slot for Settings
    if (src.kind == ShortcutKind::PAGE) return;
    if (src.kind == ShortcutKind::ROUTE) {
      if (src.route_id == RouteId::SETTINGS_ROOT) return;
      if (!is_route_supported_on_board(src.route_id)) return;
      if (src.route_id == RouteId::APP_PINNED && !has_pinned) return;
      if ((src.route_id == RouteId::APP_REMOTE || src.route_id == RouteId::REMOTE_DEVICES) && !has_remote) {
        return;
      }
      if ((src.route_id == RouteId::APP_CAMERAS || src.route_id == RouteId::CAMERAS_GRID ||
           src.route_id == RouteId::CAMERAS_SINGLE || src.route_id == RouteId::CAMERAS_CAROUSEL ||
           src.route_id == RouteId::CAMERAS_PINNED) &&
          !has_cameras) {
        return;
      }
      for (int i = 0; i < count; ++i) {
        if (out_items[i].kind == ShortcutKind::ROUTE && out_items[i].route_id == src.route_id) {
          return;
        }
      }
    } else {
      if (src.target.empty() || src.action.empty()) return;
    }
    out_items[count++] = src;
  };

  if (st.dock_configured) {
    for (const auto &it : st.dock_items) {
      push_item(it);
    }
  } else {
    std::string_view csv(kDefaultDockRoutes);
    size_t start = 0;
    while (start <= csv.size()) {
      size_t pos = csv.find(',', start);
      std::string_view tok =
          (pos == std::string_view::npos) ? csv.substr(start) : csv.substr(start, pos - start);
      tok = trim_ascii_ws(tok);
      if (const auto *spec = find_shortcut_route(tok)) {
        ShortcutItem item{};
        item.kind = ShortcutKind::ROUTE;
        item.route_id = spec->id;
        item.target = spec->token;
        item.label = spec->label;
        push_item(item);
      }
      if (pos == std::string_view::npos) break;
      start = pos + 1;
    }
  }

  if (count < max_items) {
    ShortcutItem settings_item{};
    settings_item.kind = ShortcutKind::ROUTE;
    settings_item.route_id = RouteId::SETTINGS_ROOT;
    settings_item.target = "app:settings";
    settings_item.label = "Settings";
    out_items[count++] = std::move(settings_item);
  }
  return count;
}

}  // namespace latter_core
