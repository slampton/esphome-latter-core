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
  size_t pos = 0U;
  while (pos <= raw.size() && static_cast<int>(out_items.size()) < cap) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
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
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  return static_cast<int>(out_items.size());
}

int parse_entry_controls_records(std::string_view locks_raw,
                                 std::string_view garages_raw,
                                 std::vector<EntryControlItem> &out_items) {
  out_items.clear();
  if (!locks_raw.empty()) {
    size_t pos = 0U;
    int lock_cnt = 0;
    while (pos <= locks_raw.size() && lock_cnt < kMaxEntryLockItems &&
           static_cast<int>(out_items.size()) < kMaxEntryItems) {
      const size_t sep = locks_raw.find(kProtocolRecordSep, pos);
      const std::string_view rec =
          (sep == std::string_view::npos) ? locks_raw.substr(pos) : locks_raw.substr(pos, sep - pos);
      if (!rec.empty()) {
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
      if (sep == std::string_view::npos) break;
      pos = sep + 1U;
    }
  }
  if (!garages_raw.empty()) {
    size_t pos = 0U;
    int garage_cnt = 0;
    while (pos <= garages_raw.size() && garage_cnt < kMaxEntryGarageItems &&
           static_cast<int>(out_items.size()) < kMaxEntryItems) {
      const size_t sep = garages_raw.find(kProtocolRecordSep, pos);
      const std::string_view rec =
          (sep == std::string_view::npos) ? garages_raw.substr(pos) : garages_raw.substr(pos, sep - pos);
      if (!rec.empty()) {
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
      if (sep == std::string_view::npos) break;
      pos = sep + 1U;
    }
  }
  return static_cast<int>(out_items.size());
}

int parse_vacuums_summary_records(std::string_view raw,
                                  std::vector<VacuumUnitItem> &out_items) {
  out_items.clear();
  if (raw.empty()) return 0;
  size_t pos = 0U;
  while (pos <= raw.size() && static_cast<int>(out_items.size()) < kMaxVacuumUnits) {
    const size_t sep = raw.find(kProtocolRecordSep, pos);
    const std::string_view rec =
        (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    if (!rec.empty()) {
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
    if (sep == std::string_view::npos) break;
    pos = sep + 1U;
  }
  return static_cast<int>(out_items.size());
}

// Parse Protocol v1 area_context payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_area_ctx_payload(std::string_view payload,
                                  AreaContextState &st,
                                  HomeHubState &hub,
                                  uint32_t now_ms) {
  constexpr size_t kCount = static_cast<size_t>(AreaCtxField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(AreaCtxField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(AreaCtxField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(AreaCtxField::HEADER_REV)], 0);
  const uint32_t prev_epoch = st.epoch;
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  if (prev_epoch != 0U && epoch != 0U && epoch != prev_epoch) {
    reset_ephemeral_action_seq_guards();
  }
  proto_check_field_count("area_context", payload, kCount);

  const bool hub_edit_guard =
      !hub.local_edit_entity.empty() && hub.local_edit_ms != 0U && now_ms != 0U &&
      static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
      static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
  bool saved_therm_opt = false;
  std::string saved_therm_mode;
  int saved_therm_target = -1;
  if (hub_edit_guard && hub.local_edit_entity != "home_hub.alarm") {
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

  st.area_id               = std::string(f[static_cast<size_t>(AreaCtxField::AREA_ID)]);
  st.area_name             = std::string(f[static_cast<size_t>(AreaCtxField::AREA_NAME)]);
  st.site_id               = std::string(f[static_cast<size_t>(AreaCtxField::SITE_ID)]);
  st.ble_closest_proxy     = std::string(f[static_cast<size_t>(AreaCtxField::BLE_CLOSEST_PROXY)]);
  st.wallpaper_url         = std::string(f[static_cast<size_t>(AreaCtxField::WALLPAPER_URL)]);
  st.available_domains     = std::string(f[static_cast<size_t>(AreaCtxField::AVAILABLE_DOMAINS)]);
  st.area_temp             = proto_parse_float(f[static_cast<size_t>(AreaCtxField::AREA_TEMP)], NAN);
  st.area_humidity         = proto_parse_float(f[static_cast<size_t>(AreaCtxField::AREA_HUMIDITY)], NAN);
  st.lights_on             = proto_parse_int(f[static_cast<size_t>(AreaCtxField::LIGHTS_ON)], 0);
  st.covers_open           = proto_parse_int(f[static_cast<size_t>(AreaCtxField::COVERS_OPEN)], 0);
  st.area_climates_summary = std::string(f[static_cast<size_t>(AreaCtxField::AREA_CLIMATES_SUMMARY)]);

  (void)parse_thermostats_summary_records(
      st.area_climates_summary, hub.area_climates, kMaxAreaClimates, /*has_area_col=*/false);

  if (!st.area_id.empty() && (!st.boot_synced || st.area_id != prev_area_id)) {
    sync_home_hub_for_active_area(st.area_id, hub);
    if (!hub.thermostats.empty() || !hub.vacuums.empty()) {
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

  st.alert_id              = proto_parse_int(f[static_cast<size_t>(AreaCtxField::ALERT_ID)], 0);
  st.alert_title           = std::string(f[static_cast<size_t>(AreaCtxField::ALERT_TITLE)]);
  st.alert_message         = std::string(f[static_cast<size_t>(AreaCtxField::ALERT_MESSAGE)]);
  st.alert_priority        = std::string(f[static_cast<size_t>(AreaCtxField::ALERT_PRIORITY)]);
  st.alert_duration        = proto_parse_int(f[static_cast<size_t>(AreaCtxField::ALERT_DURATION)], 10);
  st.alert_chime           = proto_parse_bool(f[static_cast<size_t>(AreaCtxField::ALERT_CHIME)]);
  st.alert_camera_url      = std::string(f[static_cast<size_t>(AreaCtxField::ALERT_CAMERA_URL)]);
  st.alert_camera_entity   = std::string(f[static_cast<size_t>(AreaCtxField::ALERT_CAMERA_ENTITY)]);
  st.activity_card         = std::string(f[static_cast<size_t>(AreaCtxField::ACTIVITY_CARD)]);
  st.activity_sources      = std::string(f[static_cast<size_t>(AreaCtxField::ACTIVITY_SOURCES)]);
  st.security_pin_policy   = std::string(f[static_cast<size_t>(AreaCtxField::SECURITY_PIN_POLICY)]);
  st.area_icon             = std::string(f[static_cast<size_t>(AreaCtxField::AREA_ICON)]);
  st.local_tz_info         = std::string(f[static_cast<size_t>(AreaCtxField::LOCAL_TZ_INFO)]);
  st.world_clocks_summary  = std::string(f[static_cast<size_t>(AreaCtxField::WORLD_CLOCKS_SUMMARY)]);
  st.screensaver_photo_url = std::string(f[static_cast<size_t>(AreaCtxField::SCREENSAVER_PHOTO_URL)]);
  st.area_ambient_light    = std::string(f[static_cast<size_t>(AreaCtxField::AREA_AMBIENT_LIGHT)]);
  parse_area_ambient_light(st.area_ambient_light, st.area_ambient_pct);
  return true;
}

// Parse Protocol v1 home_hub payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_home_hub_payload(std::string_view payload,
                                  HomeHubState &hub,
                                  const AreaContextState &ac,
                                  uint32_t now_ms) {
  constexpr size_t kCount = static_cast<size_t>(HomeHubField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(HomeHubField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(HomeHubField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(HomeHubField::HEADER_REV)], 0);
  if (!apply_if_newer(hub.epoch, hub.rev, epoch, rev)) return false;
  proto_check_field_count("home_hub", payload, kCount);

  const bool hub_edit_guard =
      !hub.local_edit_entity.empty() && hub.local_edit_ms != 0U && now_ms != 0U &&
      static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
      static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
  bool saved_therm_opt = false;
  std::string saved_therm_mode;
  int saved_therm_target = -1;
  bool saved_entry_opt = false;
  LockState saved_lock_state = LockState::UNKNOWN;
  GarageState saved_garage_state = GarageState::UNKNOWN;
  bool saved_vac_opt = false;
  std::string saved_vac_state;
  const bool saved_alarm_opt = hub_edit_guard && (hub.local_edit_entity == "home_hub.alarm");
  const std::string saved_alarm_state = saved_alarm_opt ? hub.alarm_state : std::string{};
  if (hub_edit_guard && !saved_alarm_opt) {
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

  const std::string prev_therm_ent =
      (hub.thermostat_idx >= 0 && hub.thermostat_idx < hub.thermostat_count())
          ? hub.thermostats[static_cast<size_t>(hub.thermostat_idx)].entity_id
          : std::string{};
  const std::string prev_vac_ent =
      (hub.vacuum_idx >= 0 && hub.vacuum_idx < hub.vacuum_count())
          ? hub.vacuums[static_cast<size_t>(hub.vacuum_idx)].entity_id
          : std::string{};

  hub.home_categories     = std::string(f[static_cast<size_t>(HomeHubField::HOME_CATEGORIES)]);
  hub.alarm_entity        = std::string(f[static_cast<size_t>(HomeHubField::ALARM_ENTITY)]);
  hub.alarm_state         = std::string(f[static_cast<size_t>(HomeHubField::ALARM_STATE)]);
  const uint32_t raw_alarm_caps = proto_parse_u32(f[static_cast<size_t>(HomeHubField::ALARM_CAPS)], 0U);
  hub.alarm_caps = hub.alarm_entity.empty()
                       ? 0U
                       : ((raw_alarm_caps != 0U)
                              ? static_cast<uint16_t>(raw_alarm_caps & 0xFFFFU)
                              : kAlarmCapDefault);
  hub.thermostats_summary = std::string(f[static_cast<size_t>(HomeHubField::THERMOSTATS_SUMMARY)]);
  hub.locks_summary       = std::string(f[static_cast<size_t>(HomeHubField::LOCKS_SUMMARY)]);
  hub.garages_summary     = std::string(f[static_cast<size_t>(HomeHubField::GARAGES_SUMMARY)]);
  hub.vacuums_summary     = std::string(f[static_cast<size_t>(HomeHubField::VACUUMS_SUMMARY)]);
  hub.broadcast_phrases   = std::string(f[static_cast<size_t>(HomeHubField::BROADCAST_PHRASES)]);

  (void)parse_thermostats_summary_records(
      hub.thermostats_summary, hub.thermostats, kMaxThermostatZones, /*has_area_col=*/true);
  (void)parse_entry_controls_records(hub.locks_summary, hub.garages_summary, hub.entries);
  (void)parse_vacuums_summary_records(hub.vacuums_summary, hub.vacuums);

  if (hub.thermostats.empty()) {
    hub.thermostat_idx = 0;
  } else {
    int preserved = -1;
    if (!prev_therm_ent.empty()) {
      for (int i = 0; i < hub.thermostat_count(); ++i) {
        if (hub.thermostats[static_cast<size_t>(i)].entity_id == prev_therm_ent) {
          preserved = i;
          break;
        }
      }
    }
    hub.thermostat_idx = (preserved >= 0)
                             ? preserved
                             : std::clamp(hub.thermostat_idx, 0, hub.thermostat_count() - 1);
  }

  const int max_entry_pg = std::max(0, (hub.entry_count() - 1) / 2);
  hub.entry_page = std::clamp(hub.entry_page, 0, max_entry_pg);

  if (hub.vacuums.empty()) {
    hub.vacuum_idx = 0;
  } else {
    int preserved = -1;
    if (!prev_vac_ent.empty()) {
      for (int i = 0; i < hub.vacuum_count(); ++i) {
        if (hub.vacuums[static_cast<size_t>(i)].entity_id == prev_vac_ent) {
          preserved = i;
          break;
        }
      }
    }
    hub.vacuum_idx = (preserved >= 0)
                         ? preserved
                         : std::clamp(hub.vacuum_idx, 0, hub.vacuum_count() - 1);
  }

  if (!ac.area_id.empty() && (!hub.boot_synced || ac.area_id != hub.last_synced_area_id)) {
    sync_home_hub_for_active_area(ac.area_id, hub);
    hub.boot_synced = true;
  }

  if (hub_edit_guard) {
    if (saved_alarm_opt && !saved_alarm_state.empty()) {
      if (hub.alarm_state == saved_alarm_state) {
        hub.local_edit_entity.clear();
        hub.local_edit_ms = 0U;
      } else {
        hub.alarm_state = saved_alarm_state;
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

// Parse Protocol v1 cameras payload ("v1\x1f<epoch>\x1f<rev>\x1f...")
bool parse_proto_cameras_payload(std::string_view payload, CamerasState &st) {
  constexpr size_t kCount = static_cast<size_t>(CamerasField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(CamerasField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(CamerasField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(CamerasField::HEADER_REV)], 0);
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  proto_check_field_count("cameras", payload, kCount);
  st.cold_has_cameras = false;

  st.camera_snapshot_url    = std::string(f[static_cast<size_t>(CamerasField::CAMERA_SNAPSHOT_URL)]);
  st.camera_stream_url      = std::string(f[static_cast<size_t>(CamerasField::CAMERA_STREAM_URL)]);
  st.cameras_summary        = std::string(f[static_cast<size_t>(CamerasField::CAMERAS_SUMMARY)]);
  st.doorbell_talk_state    = std::string(f[static_cast<size_t>(CamerasField::DOORBELL_TALK_STATE)]);
  st.doorbell_reply_phrases = std::string(f[static_cast<size_t>(CamerasField::DOORBELL_REPLY_PHRASES)]);
  st.screensaver_cameras    = std::string(f[static_cast<size_t>(CamerasField::SCREENSAVER_CAMERAS)]);
  (void)parse_cameras_records(st.cameras_summary, st.records, MAX_CAMERA_SLOTS);
  st.parsed_cameras_summary = st.cameras_summary;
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

// Parse Protocol v1 remote_config payload ("v1\x1f<epoch>\x1f<rev>\x1f<active_slot>\x1f<count>\x1f<slots_summary>")
bool parse_proto_remote_payload(std::string_view payload, RemoteState &st) {
  constexpr size_t kCount = static_cast<size_t>(RemoteField::COUNT);
  std::string_view f[kCount]{};
  size_t n = proto_split_fields(payload, f, kCount, kProtocolFieldSep);
  if (n < kProtocolMinRequiredFields || f[static_cast<size_t>(RemoteField::HEADER_VERSION)] != "v1") return false;
  uint32_t epoch = proto_parse_u32(f[static_cast<size_t>(RemoteField::HEADER_EPOCH)], 0);
  uint32_t rev   = proto_parse_u32(f[static_cast<size_t>(RemoteField::HEADER_REV)], 0);
  if (!apply_if_newer(st.epoch, st.rev, epoch, rev)) return false;
  proto_check_field_count("remote_config", payload, kCount);
  st.cold_has_remote = false;

  int slot_1based     = proto_parse_int(f[static_cast<size_t>(RemoteField::ACTIVE_SLOT)], 1);
  st.active_slot      = (slot_1based > 0) ? (slot_1based - 1) : 0;
  st.configured_count = proto_parse_int(f[static_cast<size_t>(RemoteField::CONFIGURED_COUNT)], 0);
  st.slots_summary    = std::string(f[static_cast<size_t>(RemoteField::SLOTS_SUMMARY)]);
  st.vol_target_name  = std::string(f[static_cast<size_t>(RemoteField::VOL_TARGET_NAME)]);
  const float raw_vol = proto_parse_float(f[static_cast<size_t>(RemoteField::VOL_PCT)], NAN);
  if (!std::isnan(raw_vol) && raw_vol >= 0.0f) {
    const float clamped_vol = std::clamp(raw_vol, 0.0f, 100.0f);
    st.vol_half_pct = std::clamp(static_cast<int>(std::lround(clamped_vol * 2.0f)), 0, 200);
    st.vol_pct      = std::clamp(static_cast<int>(std::lround(clamped_vol)), 0, 100);
  } else {
    st.vol_half_pct = -1;
    st.vol_pct      = -1;
  }
  st.vol_muted        = proto_parse_bool(f[static_cast<size_t>(RemoteField::VOL_MUTED)]);
  const uint32_t raw_vcaps = proto_parse_u32(f[static_cast<size_t>(RemoteField::VOL_CAPS)], 0U);
  st.vol_caps         = static_cast<uint16_t>(raw_vcaps & 0xFFFFU);
  const uint32_t raw_rcaps = proto_parse_u32(f[static_cast<size_t>(RemoteField::REMOTE_CAPS)], 0U);
  st.remote_caps      = static_cast<uint16_t>(raw_rcaps & 0xFFFFU);
  st.session_active   = proto_parse_bool(f[static_cast<size_t>(RemoteField::SESSION_ACTIVE)]);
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
  size_t start = 0;
  while (start <= blob.size() && dst.size() < max_total) {
    size_t pos = blob.find(kProtocolRecordSep, start);
    std::string_view rec = (pos == std::string_view::npos) ? blob.substr(start) : blob.substr(start, pos - start);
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
    if (pos == std::string_view::npos) break;
    start = pos + 1;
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
