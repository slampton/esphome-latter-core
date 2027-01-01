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
                                      PsramVector<ThermostatZoneItem> &out_items,
                                      int max_items,
                                      bool has_area_col) {
  out_items.clear();
  if (raw.empty() || max_items <= 0) return 0;
  const int cap = std::min(max_items, kMaxThermostatZones);
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  uint32_t dropped = 0U;
  std::string key_scratch;
  while (cur.next_elem(arr)) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (static_cast<int>(out_items.size()) >= cap) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    ThermostatZoneItem dst{};
    float th_temp = NAN;
    uint32_t raw_caps = 0U;
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "id") {
        ok = cur.read_string_or_null(dst.entity_id);
      } else if (key == "n") {
        ok = cur.read_string_or_null(dst.name);
      } else if (key == "a") {
        ok = cur.read_string_or_null(dst.area_id);
      } else if (key == "s") {
        ok = cur.read_string_or_null(dst.mode);
      } else if (key == "t") {
        ok = cur.read_float_or(th_temp, NAN);
      } else if (key == "c") {
        ok = cur.read_float_or(dst.current_temp, NAN);
      } else if (key == "caps") {
        ok = cur.read_u32_or(raw_caps, 0U);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (dst.entity_id.empty()) continue;
    if (dst.name.empty()) dst.name = fallback_entity_label_sv(dst.entity_id);
    if (!has_area_col) dst.area_id.clear();
    dst.caps = (raw_caps != 0U) ? static_cast<uint16_t>(raw_caps & 0xFFFFU) : kClimateCapDefault;
    const bool is_celsius = (dst.caps & kClimateCapCelsius) != 0U;
    const float min_valid_t = is_celsius ? 4.0f : 35.0f;
    const float max_valid_t = is_celsius ? 45.0f : 110.0f;
    dst.target_temp = (!std::isnan(th_temp) && th_temp >= min_valid_t && th_temp <= max_valid_t)
                          ? static_cast<int>(std::round(th_temp))
                          : -1;
    out_items.push_back(std::move(dst));
  }
  if (dropped > 0U) {
    note_proto_truncated_records(has_area_col ? "thermostats" : "area_climates", dropped);
  }
  return static_cast<int>(out_items.size());
}

namespace {

struct ParsedHubMetaRow {
  PsramString entity_id{};
  PsramString name{};
  PsramString area_id{};
  uint32_t raw_caps{0U};
};

template <typename EmitFn>
void parse_hub_meta_rows_(std::string_view raw, int max_keep, int existing_count,
                          const char *trunc_tag, EmitFn &&emit_fn) {
  if (raw.empty()) return;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return;
  int kept = existing_count;
  uint32_t dropped = 0U;
  std::string key_scratch;
  while (cur.next_elem(arr)) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (kept >= max_keep) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    ParsedHubMetaRow row{};
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "id") ok = cur.read_string_or_null(row.entity_id);
      else if (key == "n") ok = cur.read_string_or_null(row.name);
      else if (key == "a") ok = cur.read_string_or_null(row.area_id);
      else if (key == "c") ok = cur.read_u32_or(row.raw_caps, 0U);
      else ok = cur.skip_value();
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (row.entity_id.empty()) continue;
    if (row.name.empty()) row.name = fallback_entity_label_sv(row.entity_id);
    if (emit_fn(std::move(row))) ++kept;
    else ++dropped;
  }
  if (dropped > 0U) note_proto_truncated_records(trunc_tag, dropped);
}

void append_alarms_meta_records(std::string_view raw, PsramVector<AlarmPanelItem> &out) {
  parse_hub_meta_rows_(raw, kMaxAlarmPanels, static_cast<int>(out.size()), "home_hub_alarms",
                       [&](ParsedHubMetaRow &&r) {
                         AlarmPanelItem dst{};
                         dst.entity_id = std::move(r.entity_id);
                         dst.name = std::move(r.name);
                         dst.area_id = std::move(r.area_id);
                         dst.caps = (r.raw_caps != 0U) ? static_cast<uint16_t>(r.raw_caps & 0xFFFFU)
                                                       : kAlarmCapDefault;
                         out.push_back(std::move(dst));
                         return true;
                       });
}

void append_thermostats_meta_records(std::string_view raw, PsramVector<ThermostatZoneItem> &out) {
  parse_hub_meta_rows_(raw, kMaxThermostatZones, static_cast<int>(out.size()),
                       "home_hub_thermostats", [&](ParsedHubMetaRow &&r) {
                         ThermostatZoneItem dst{};
                         dst.entity_id = std::move(r.entity_id);
                         dst.name = std::move(r.name);
                         dst.area_id = std::move(r.area_id);
                         dst.caps = (r.raw_caps != 0U) ? static_cast<uint16_t>(r.raw_caps & 0xFFFFU)
                                                       : kClimateCapDefault;
                         out.push_back(std::move(dst));
                         return true;
                       });
}

void append_entry_meta_records(std::string_view raw, bool is_lock,
                               PsramVector<EntryControlItem> &out, int max_of_kind) {
  int existing_of_kind = 0;
  for (const auto &it : out) {
    if (it.is_lock == is_lock) ++existing_of_kind;
  }
  parse_hub_meta_rows_(
      raw, max_of_kind, existing_of_kind, is_lock ? "home_hub_locks" : "home_hub_garages",
      [&](ParsedHubMetaRow &&r) {
        if (static_cast<int>(out.size()) >= kMaxEntryItems) return false;
        EntryControlItem dst{};
        dst.is_lock = is_lock;
        dst.entity_id = std::move(r.entity_id);
        dst.name = std::move(r.name);
        dst.area_id = std::move(r.area_id);
        out.push_back(std::move(dst));
        return true;
      });
}

void append_vacuums_meta_records(std::string_view raw, PsramVector<VacuumUnitItem> &out) {
  parse_hub_meta_rows_(raw, kMaxVacuumUnits, static_cast<int>(out.size()), "home_hub_vacuums",
                       [&](ParsedHubMetaRow &&r) {
                         VacuumUnitItem dst{};
                         dst.entity_id = std::move(r.entity_id);
                         dst.name = std::move(r.name);
                         dst.area_id = std::move(r.area_id);
                         dst.caps = (r.raw_caps != 0U) ? static_cast<uint16_t>(r.raw_caps & 0xFFFFU)
                                                       : kVacuumCapDefault;
                         out.push_back(std::move(dst));
                         return true;
                       });
}

template <typename Fn>
void for_each_json_string_elem_(std::string_view raw, Fn &&fn) {
  if (raw.empty()) return;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return;
  std::string_view sv;
  std::string scratch;
  while (cur.next_elem(arr)) {
    if (!cur.read_string_view_or_null(sv, scratch)) break;
    if (!fn(sv)) break;
  }
}

void append_remote_meta_records(std::string_view raw, PsramVector<RemoteSlotItem> &out) {
  if (raw.empty()) return;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return;
  uint32_t dropped = 0U;
  std::string key_scratch;
  while (cur.next_elem(arr)) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    int slot_num = 0;
    PsramString label, entity_id;
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "i") {
        ok = cur.read_int_or(slot_num, 0);
      } else if (key == "n") {
        ok = cur.read_string_or_null(label);
      } else if (key == "id") {
        ok = cur.read_string_or_null(entity_id);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (entity_id.empty()) continue;
    if (slot_num >= 1 && slot_num <= MAX_REMOTE_SLOTS) {
      const size_t idx = static_cast<size_t>(slot_num - 1);
      if (out.size() <= idx) out.resize(idx + 1U);
      auto &dst = out[idx];
      dst.entity_id = std::move(entity_id);
      if (label.empty()) {
        dst.name = format_remote_entity_fallback(dst.entity_id.view());
      } else {
        dst.name = std::move(label);
      }
    } else {
      ++dropped;
    }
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
  h = fnv1a_64_mix(h, st.camera_grid_url);
  h ^= st.screensaver_cameras.wire_hash * kFnv1a64Prime;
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

void parse_pinned_page_titles_json(std::string_view raw_obj, PsramVector<PinnedPageTitle> &dst) {
  dst.clear();
  if (raw_obj.empty()) return;
  JsonCursor cur(raw_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return;
  std::string_view key;
  std::string key_scratch;
  PsramString val;
  uint32_t dropped = 0U;
  while (cur.next_key(obj, key, key_scratch)) {
    if (dst.size() >= ShortcutsState::kMaxPinnedPageTitles) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    int pg_idx = -1;
    if (!parse_strict_nonneg_int(key, pg_idx) || pg_idx < 0 || pg_idx >= kTileGridMaxLogicalPages) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (!cur.read_string_or_null(val)) break;
    const std::string_view trimmed = trim_ascii_ws(val.view());
    if (!trimmed.empty()) {
      PsramString clamped(utf8_safe_prefix(trimmed, static_cast<size_t>(kLimitPinnedPageTitleMaxChars)));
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
  if (dropped > 0U) {
    note_proto_truncated_records("pinned_page_titles", dropped);
  }
}

template <typename ClearFn>
bool advance_chunk_staging_(int raw_cidx, int raw_ccnt, int max_chunks, uint32_t epoch,
                            uint32_t rev, uint32_t &stage_epoch, uint32_t &stage_rev,
                            uint16_t &stage_next_chunk, uint16_t &stage_chunk_count,
                            uint16_t &out_chunk_idx, uint16_t &out_chunk_cnt, ClearFn &&clear_fn) {
  if (raw_cidx < 0 || raw_ccnt <= 0 || raw_cidx >= raw_ccnt || raw_ccnt > max_chunks) {
    return false;
  }
  out_chunk_idx = static_cast<uint16_t>(raw_cidx);
  out_chunk_cnt = static_cast<uint16_t>(raw_ccnt);
  if (out_chunk_idx == 0U) {
    if (stage_chunk_count > 0U && stage_epoch == epoch && rev < stage_rev) return false;
    clear_fn();
    stage_epoch = epoch;
    stage_rev = rev;
    stage_chunk_count = out_chunk_cnt;
    stage_next_chunk = 1U;
    return true;
  }
  if (stage_epoch != epoch || stage_rev != rev) return false;
  if (stage_chunk_count != out_chunk_cnt || out_chunk_idx != stage_next_chunk) {
    clear_fn();
    return false;
  }
  stage_next_chunk = static_cast<uint16_t>(out_chunk_idx + 1U);
  return true;
}

template <typename VecT>
const auto *find_by_entity_id_(const VecT &vec, std::string_view eid) noexcept {
  for (const auto &item : vec) {
    if (item.entity_id == eid) return &item;
  }
  return static_cast<const typename VecT::value_type *>(nullptr);
}

inline bool is_hub_edit_guarded_(const HomeHubState &hub, uint32_t now_ms) noexcept {
  return !hub.local_edit_entity.empty() && hub.local_edit_ms != 0U && now_ms != 0U &&
         static_cast<int32_t>(now_ms - hub.local_edit_ms) >= 0 &&
         static_cast<uint32_t>(now_ms - hub.local_edit_ms) < 1500U;
}

bool reconcile_climate_edit_holdoff_(PsramVector<ThermostatZoneItem> &items,
                                     std::string_view entity_id,
                                     std::string_view saved_mode,
                                     int saved_target) {
  bool matched_all = true;
  for (auto &it : items) {
    if (it.entity_id == entity_id && (it.mode != saved_mode || it.target_temp != saved_target)) {
      matched_all = false;
      it.mode = saved_mode;
      it.target_temp = saved_target;
    }
  }
  return matched_all;
}

}  // namespace

// Parse Protocol v1 JSON area_telemetry payload
bool parse_proto_area_telemetry_payload(std::string_view payload,
                                        AreaContextState &st,
                                        HomeHubState &hub,
                                        uint32_t now_ms) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  const uint32_t prev_epoch = st.telemetry_epoch;
  if (!is_newer_epoch_rev(st.telemetry_epoch, st.telemetry_rev, epoch, rev)) return false;

  const bool hub_edit_guard = is_hub_edit_guarded_(hub, now_ms);
  bool saved_therm_opt = false;
  std::string saved_therm_mode;
  int saved_therm_target = -1;
  if (hub_edit_guard && !is_alarm_entity_target(hub.local_edit_entity)) {
    if (const auto *ac = find_by_entity_id_(hub.area_climates, hub.local_edit_entity)) {
      saved_therm_opt = true;
      saved_therm_mode = ac->mode;
      saved_therm_target = ac->target_temp;
    }
  }

  const std::string prev_area_id = st.area_id;
  std::string area_id, area_name, ble_proxy, avail_doms, area_icon, area_ambient;
  int8_t area_ambient_pct = -1;
  float area_temp = NAN, area_hum = NAN;
  int lights_on = 0, covers_open = 0;
  std::string_view climates_raw;

  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "area_id") {
      ok = cur.read_string_or_null(area_id);
    } else if (key == "area_name") {
      ok = cur.read_string_or_null(area_name);
    } else if (key == "ble_closest_proxy") {
      ok = cur.read_string_or_null(ble_proxy);
    } else if (key == "available_domains") {
      ok = cur.read_string_or_null(avail_doms);
    } else if (key == "area_temp") {
      ok = cur.read_float_or(area_temp, NAN);
    } else if (key == "area_humidity") {
      ok = cur.read_float_or(area_hum, NAN);
    } else if (key == "lights_on") {
      ok = cur.read_int_or(lights_on, 0);
    } else if (key == "covers_open") {
      ok = cur.read_int_or(covers_open, 0);
    } else if (key == "area_climates_summary") {
      if (cur.peek_type() == JsonType::Array) {
        ok = cur.read_raw_value(climates_raw);
      } else {
        ok = cur.skip_value();
      }
    } else if (key == "area_icon") {
      ok = cur.read_string_or_null(area_icon);
    } else if (key == "area_ambient_light") {
      if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
        area_ambient.clear();
        area_ambient_pct = -1;
      } else if (cur.peek_type() == JsonType::Object) {
        JsonObjectIter amb_obj{};
        ok = cur.enter_object(amb_obj);
        int raw_pct = -1;
        bool has_pct = false;
        std::string lux_str, amb_key_scratch;
        std::string_view amb_key;
        while (ok && cur.next_key(amb_obj, amb_key, amb_key_scratch)) {
          if (amb_key == "pct") {
            ok = cur.read_int(raw_pct);
            has_pct = ok;
          } else if (amb_key == "lux") {
            ok = cur.read_string_or_null(lux_str);
          } else {
            ok = cur.skip_value();
          }
        }
        if (ok) {
          if (has_pct && raw_pct >= 0 && raw_pct <= 100) {
            area_ambient_pct = static_cast<int8_t>(raw_pct);
            area_ambient = std::to_string(raw_pct);
            area_ambient.push_back(':');
            area_ambient.append(lux_str);
          } else {
            area_ambient.clear();
            area_ambient_pct = -1;
          }
        }
      } else {
        ok = false;
      }
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  st.area_id = std::move(area_id);
  st.area_name = std::move(area_name);
  st.ble_closest_proxy = std::move(ble_proxy);
  st.available_domains = std::move(avail_doms);
  st.area_temp = area_temp;
  st.area_humidity = area_hum;
  st.lights_on = lights_on;
  st.covers_open = covers_open;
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

  if (hub_edit_guard && saved_therm_opt &&
      reconcile_climate_edit_holdoff_(hub.area_climates, hub.local_edit_entity, saved_therm_mode,
                                      saved_therm_target)) {
    const auto *th = find_by_entity_id_(hub.thermostats, hub.local_edit_entity);
    if (th == nullptr || (th->mode == saved_therm_mode && th->target_temp == saved_therm_target)) {
      hub.local_edit_entity.clear();
      hub.local_edit_ms = 0U;
    }
  }

  commit_epoch_rev(st.telemetry_epoch, st.telemetry_rev, epoch, rev);
  if (prev_epoch != 0U && epoch != 0U && epoch != prev_epoch) {
    reset_ephemeral_action_seq_guards();
  }
  st.area_icon = std::move(area_icon);
  st.area_ambient_light = std::move(area_ambient);
  st.area_ambient_pct = area_ambient_pct;
  return true;
}

// Parse Protocol v1 JSON device_media_urls payload
bool parse_proto_device_media_urls_payload(std::string_view payload, AreaContextState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.media_epoch, st.media_rev, epoch, rev)) return false;

  PsramString wp_url, ss_url, va_url;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "wallpaper_url") {
      ok = cur.read_string_or_null(wp_url);
    } else if (key == "screensaver_photo_url") {
      ok = cur.read_string_or_null(ss_url);
    } else if (key == "va_asset_url") {
      ok = cur.read_string_or_null(va_url);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  const uint32_t prev_media_epoch = st.media_epoch;
  commit_epoch_rev(st.media_epoch, st.media_rev, epoch, rev);
  if (prev_media_epoch != 0U && epoch != prev_media_epoch) {
    reset_ephemeral_action_seq_guards();
  }
  st.wallpaper_url = std::move(wp_url);
  st.screensaver_photo_url = std::move(ss_url);
  st.va_asset_url = std::move(va_url);
  return true;
}

// Parse Protocol v1 JSON device_runtime_config payload
bool parse_proto_device_runtime_config_payload(std::string_view payload,
                                               AreaContextState &st,
                                               HomeHubState &hub) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.config_epoch, st.config_rev, epoch, rev)) return false;

  std::string site_id, act_card, act_sources, pin_policy, home_cats;
  std::string_view local_tz_raw, world_clocks_raw;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "site_id") {
      ok = cur.read_string_or_null(site_id);
    } else if (key == "activity_card") {
      ok = cur.read_scalar_as_string(act_card);
    } else if (key == "activity_sources") {
      ok = cur.read_string_or_null(act_sources);
    } else if (key == "security_pin_policy") {
      ok = cur.read_string_or_null(pin_policy);
    } else if (key == "home_categories") {
      ok = cur.read_string_or_null(home_cats);
    } else if (key == "local_tz_info") {
      if (cur.peek_type() == JsonType::Object) {
        ok = cur.read_raw_value(local_tz_raw);
      } else {
        ok = cur.skip_value();
      }
    } else if (key == "world_clocks_summary") {
      if (cur.peek_type() == JsonType::Array) {
        ok = cur.read_raw_value(world_clocks_raw);
      } else {
        ok = cur.skip_value();
      }
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  const uint32_t prev_cfg_epoch = st.config_epoch;
  commit_epoch_rev(st.config_epoch, st.config_rev, epoch, rev);
  if (prev_cfg_epoch != 0U && epoch != prev_cfg_epoch) {
    reset_ephemeral_action_seq_guards();
  }

  st.site_id = std::move(site_id);
  st.activity_card = std::move(act_card);
  st.activity_sources = std::move(act_sources);
  st.security_pin_policy = std::move(pin_policy);
  hub.home_categories = std::move(home_cats);
  st.set_local_tz_json(local_tz_raw);
  st.set_world_clocks_json(world_clocks_raw);
  return true;
}

// Parse Protocol v1 JSON chunked home_hub_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_home_hub_catalog_payload(std::string_view payload,
                                          HomeHubState &hub,
                                          const AreaContextState &ac) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == hub.catalog_epoch && rev <= hub.catalog_rev) return false;

  int raw_cidx = -1, raw_ccnt = 0;
  std::string_view alarms_raw, therms_raw, locks_raw, garages_raw, vacs_raw, phrases_raw;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "chunk_index") {
      ok = cur.read_int_or(raw_cidx, -1);
    } else if (key == "chunk_count") {
      ok = cur.read_int_or(raw_ccnt, 0);
    } else if (key == "alarms_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(alarms_raw) : cur.skip_value();
    } else if (key == "thermostats_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(therms_raw) : cur.skip_value();
    } else if (key == "locks_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(locks_raw) : cur.skip_value();
    } else if (key == "garages_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(garages_raw) : cur.skip_value();
    } else if (key == "vacuums_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(vacs_raw) : cur.skip_value();
    } else if (key == "broadcast_phrases") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(phrases_raw) : cur.skip_value();
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  uint16_t chunk_idx = 0U, chunk_cnt = 0U;
  if (!advance_chunk_staging_(raw_cidx, raw_ccnt, kLimitHomeHubMaxChunks, epoch, rev,
                              hub.stage_epoch, hub.stage_rev, hub.stage_next_chunk,
                              hub.stage_chunk_count, chunk_idx, chunk_cnt,
                              [&]() { hub.clear_catalog_staging(); })) {
    return false;
  }
  if (chunk_idx == 0U) {
    (void)parse_broadcast_phrases(phrases_raw, hub.stage_broadcast_phrases);
  }

  append_alarms_meta_records(alarms_raw, hub.stage_alarms);
  append_thermostats_meta_records(therms_raw, hub.stage_thermostats);
  append_entry_meta_records(locks_raw, true, hub.stage_entries, kMaxEntryLockItems);
  append_entry_meta_records(garages_raw, false, hub.stage_entries, kMaxEntryGarageItems);
  append_vacuums_meta_records(vacs_raw, hub.stage_vacuums);

  if (hub.stage_next_chunk < chunk_cnt) {
    return false;
  }

  // Reorder staged entries so all locks precede all garages (matching home_hub_live index order).
  PsramVector<EntryControlItem> ordered_entries;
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
    if (const auto *old = find_by_entity_id_(hub.alarms, dst.entity_id)) dst.state = old->state;
  }
  for (auto &dst : hub.stage_thermostats) {
    if (const auto *old = find_by_entity_id_(hub.thermostats, dst.entity_id)) {
      dst.mode = old->mode;
      dst.target_temp = old->target_temp;
      dst.current_temp = old->current_temp;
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
    if (const auto *old = find_by_entity_id_(hub.vacuums, dst.entity_id)) dst.state = old->state;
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

// Parse Protocol v1 JSON home_hub_live payload
bool parse_proto_home_hub_live_payload(std::string_view payload,
                                       HomeHubState &hub,
                                       uint32_t now_ms) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == hub.live_epoch && rev <= hub.live_rev) return false;

  uint32_t cat_rev = 0U;
  std::string_view alarms_raw, therms_raw, locks_raw, garages_raw, vacs_raw;
  {
    JsonCursor cur(data_obj);
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) return false;
    std::string_view key;
    std::string key_scratch;
    while (cur.next_key(obj, key, key_scratch)) {
      bool ok = true;
      if (key == "catalog_rev") {
        ok = cur.read_u32_or(cat_rev, 0U);
      } else if (key == "alarms_state") {
        ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(alarms_raw) : cur.skip_value();
      } else if (key == "thermostats_state") {
        ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(therms_raw) : cur.skip_value();
      } else if (key == "locks_state") {
        ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(locks_raw) : cur.skip_value();
      } else if (key == "garages_state") {
        ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(garages_raw) : cur.skip_value();
      } else if (key == "vacuums_state") {
        ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(vacs_raw) : cur.skip_value();
      } else {
        ok = cur.skip_value();
      }
      if (!ok) return false;
    }
    if (!cur.ok()) return false;
  }

  if (cat_rev == 0U || hub.catalog_epoch != epoch || hub.catalog_rev != cat_rev) {
    return false;
  }
  hub.live_epoch = epoch;
  hub.live_rev = rev;

  const bool hub_edit_guard = is_hub_edit_guarded_(hub, now_ms);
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
      const AlarmPanelItem *ap = hub.find_alarm_by_id(hub.local_edit_entity);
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
      if (const auto *entry = find_by_entity_id_(hub.entries, hub.local_edit_entity)) {
        saved_entry_opt = true;
        saved_lock_state = entry->lock_state;
        saved_garage_state = entry->garage_state;
      }
      if (const auto *vac = find_by_entity_id_(hub.vacuums, hub.local_edit_entity)) {
        saved_vac_opt = true;
        saved_vac_state = vac->state;
      }
    }
  }

  // Apply alarms_state (JSON string array aligned with hub.alarms)
  {
    size_t idx = 0U;
    for_each_json_string_elem_(alarms_raw, [&](std::string_view sv) {
      if (idx >= hub.alarms.size()) return false;
      hub.alarms[idx++].state.assign(sv);
      return true;
    });
  }

  // Apply thermostats_state (JSON array of {s,t,c} aligned with hub.thermostats)
  if (!therms_raw.empty() && !hub.thermostats.empty()) {
    JsonCursor tcur(therms_raw);
    JsonArrayIter tarr{};
    if (tcur.enter_array(tarr)) {
      size_t idx = 0U;
      std::string key_scratch;
      while (tcur.next_elem(tarr) && idx < hub.thermostats.size()) {
        if (tcur.peek_type() != JsonType::Object) {
          if (!tcur.skip_value()) break;
          ++idx;
          continue;
        }
        JsonObjectIter tobj{};
        if (!tcur.enter_object(tobj)) break;
        auto &dst = hub.thermostats[idx];
        PsramString mode;
        float th_temp = NAN, cur_temp = NAN;
        std::string_view key;
        bool ok = true;
        while (tcur.next_key(tobj, key, key_scratch)) {
          if (key == "s") {
            ok = tcur.read_string_or_null(mode);
          } else if (key == "t") {
            ok = tcur.read_float_or(th_temp, NAN);
          } else if (key == "c") {
            ok = tcur.read_float_or(cur_temp, NAN);
          } else {
            ok = tcur.skip_value();
          }
          if (!ok) break;
        }
        if (!ok || !tcur.ok()) break;
        dst.mode = std::move(mode);
        const bool is_celsius = (dst.caps & kClimateCapCelsius) != 0U;
        const float min_valid_t = is_celsius ? 4.0f : 35.0f;
        const float max_valid_t = is_celsius ? 45.0f : 110.0f;
        dst.target_temp = (!std::isnan(th_temp) && th_temp >= min_valid_t && th_temp <= max_valid_t)
                              ? static_cast<int>(std::round(th_temp))
                              : -1;
        dst.current_temp = cur_temp;
        ++idx;
      }
    }
  }

  // Apply locks_state, garages_state & vacuums_state
  {
    size_t eidx = 0U;
    for_each_json_string_elem_(locks_raw, [&](std::string_view sv) {
      while (eidx < hub.entries.size() && !hub.entries[eidx].is_lock) ++eidx;
      if (eidx >= hub.entries.size()) return false;
      hub.entries[eidx++].lock_state = parse_lock_state_str(sv);
      return true;
    });
  }
  {
    size_t eidx = 0U;
    for_each_json_string_elem_(garages_raw, [&](std::string_view sv) {
      while (eidx < hub.entries.size() && hub.entries[eidx].is_lock) ++eidx;
      if (eidx >= hub.entries.size()) return false;
      hub.entries[eidx++].garage_state = parse_garage_state_str(sv);
      return true;
    });
  }
  {
    size_t idx = 0U;
    for_each_json_string_elem_(vacs_raw, [&](std::string_view sv) {
      if (idx >= hub.vacuums.size()) return false;
      hub.vacuums[idx++].state = normalize_vacuum_state_str(sv);
      return true;
    });
  }

  if (hub_edit_guard) {
    auto finish_or_hold = [&](auto &cur_val, const auto &saved_val) {
      if (cur_val == saved_val) {
        hub.local_edit_entity.clear();
        hub.local_edit_ms = 0U;
      } else {
        cur_val = saved_val;
      }
    };
    if (saved_alarm_opt) {
      if (auto *ap = hub.find_alarm_by_id_mut(saved_alarm_ent)) {
        finish_or_hold(ap->state, saved_alarm_state);
      }
    } else if (saved_therm_opt) {
      const bool m1 = reconcile_climate_edit_holdoff_(
          hub.thermostats, hub.local_edit_entity, saved_therm_mode, saved_therm_target);
      const bool m2 = reconcile_climate_edit_holdoff_(
          hub.area_climates, hub.local_edit_entity, saved_therm_mode, saved_therm_target);
      if (m1 && m2) {
        hub.local_edit_entity.clear();
        hub.local_edit_ms = 0U;
      }
    } else if (saved_entry_opt) {
      for (auto &entry : hub.entries) {
        if (entry.entity_id == hub.local_edit_entity) {
          if (entry.is_lock) finish_or_hold(entry.lock_state, saved_lock_state);
          else finish_or_hold(entry.garage_state, saved_garage_state);
          break;
        }
      }
    } else if (saved_vac_opt) {
      for (auto &vac : hub.vacuums) {
        if (vac.entity_id == hub.local_edit_entity) {
          finish_or_hold(vac.state, saved_vac_state);
          break;
        }
      }
    }
  }
  return true;
}

// Parse Protocol v1 JSON chunked cameras_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_cameras_catalog_payload(std::string_view payload, CamerasState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == st.catalog_epoch && rev <= st.catalog_rev) return false;

  int raw_cidx = -1, raw_ccnt = 0;
  PsramString snap_url, stream_url, grid_url;
  ScreensaverCameraTargets ss_cams{};
  std::string_view cams_raw, replies_raw;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "chunk_index") {
      ok = cur.read_int_or(raw_cidx, -1);
    } else if (key == "chunk_count") {
      ok = cur.read_int_or(raw_ccnt, 0);
    } else if (key == "camera_snapshot_url") {
      ok = cur.read_string_or_null(snap_url);
    } else if (key == "camera_stream_url") {
      ok = cur.read_string_or_null(stream_url);
    } else if (key == "camera_grid_url") {
      ok = cur.read_string_or_null(grid_url);
    } else if (key == "cameras_summary") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(cams_raw) : cur.skip_value();
    } else if (key == "doorbell_reply_phrases") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(replies_raw) : cur.skip_value();
    } else if (key == "screensaver_cameras") {
      if (cur.peek_type() == JsonType::Object) {
        std::string_view ss_cams_raw;
        ok = cur.read_raw_value(ss_cams_raw) && parse_screensaver_camera_targets(ss_cams_raw, ss_cams);
      } else if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
        ss_cams.clear();
      } else {
        ok = false;
      }
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  uint16_t chunk_idx = 0U, chunk_cnt = 0U;
  if (!advance_chunk_staging_(raw_cidx, raw_ccnt, kLimitCamerasMaxChunks, epoch, rev,
                              st.stage_epoch, st.stage_rev, st.stage_next_chunk,
                              st.stage_chunk_count, chunk_idx, chunk_cnt,
                              [&]() { st.clear_catalog_staging(); })) {
    return false;
  }
  if (chunk_idx == 0U) {
    st.stage_snapshot_url = std::move(snap_url);
    st.stage_stream_url = std::move(stream_url);
    st.stage_grid_url = std::move(grid_url);
    st.stage_screensaver_cameras = std::move(ss_cams);
    (void)parse_doorbell_reply_phrases(replies_raw, st.stage_reply_phrases, /*include_defaults=*/false);
  }

  (void)append_cameras_records(cams_raw, st.stage_records, MAX_CAMERA_SLOTS);
  if (st.stage_next_chunk < chunk_cnt) {
    return false;
  }

  st.catalog_epoch = epoch;
  st.catalog_rev = rev;
  st.cold_has_cameras = false;
  st.camera_snapshot_url = std::move(st.stage_snapshot_url);
  st.camera_stream_url = std::move(st.stage_stream_url);
  st.camera_grid_url = std::move(st.stage_grid_url);
  st.screensaver_cameras = std::move(st.stage_screensaver_cameras);
  st.records = std::move(st.stage_records);
  st.reply_phrases = std::move(st.stage_reply_phrases);
  st.clear_catalog_staging();
  st.catalog_hash = hash_cameras_catalog(st);
  return true;
}

// Parse Protocol v1 JSON intercom_call payload
bool parse_proto_intercom_call_payload(std::string_view payload,
                                       uint32_t now_ms,
                                       IntercomCallState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  std::string call_id, state, kind, peer_name, peer_area, cam_ent, duplex, ws_url;
  bool muted = false;
  bool talking = false;

  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "call_id") {
      ok = cur.read_string_or_null(call_id);
    } else if (key == "state") {
      ok = cur.read_string_or_null(state);
    } else if (key == "kind") {
      ok = cur.read_string_or_null(kind);
    } else if (key == "peer_id") {
      std::string_view unused_sv;
      ok = cur.read_string_view_or_null(unused_sv, key_scratch);
    } else if (key == "peer_name") {
      ok = cur.read_string_or_null(peer_name);
    } else if (key == "peer_area") {
      ok = cur.read_string_or_null(peer_area);
    } else if (key == "camera_entity") {
      ok = cur.read_string_or_null(cam_ent);
    } else if (key == "duplex") {
      ok = cur.read_string_or_null(duplex);
    } else if (key == "muted") {
      ok = cur.read_bool_or(muted, false);
    } else if (key == "talking") {
      ok = cur.read_bool_or(talking, false);
    } else if (key == "ws_url") {
      ok = cur.read_string_or_null(ws_url);
    } else if (key == "started_at") {
      uint32_t unused_started_at = 0U;
      ok = cur.read_u32_or(unused_started_at, 0U);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  commit_epoch_rev(st.epoch, st.rev, epoch, rev);

  const bool was_active = st.is_active() && (st.call_id == call_id);
  st.call_id = std::move(call_id);
  st.state = state.empty() ? std::string("idle") : std::move(state);
  st.kind = std::move(kind);
  st.peer_name = std::move(peer_name);
  st.peer_area = std::move(peer_area);
  st.camera_entity = std::move(cam_ent);
  st.duplex = std::move(duplex);
  st.muted = muted;
  st.talking = talking;
  st.ws_url = std::move(ws_url);
  if (st.is_active()) {
    if (!was_active || st.local_active_since_ms == 0U) {
      st.local_active_since_ms = (now_ms == 0U) ? 1U : now_ms;
    }
  } else {
    st.local_active_since_ms = 0U;
  }
  ++st.state_rev;
  return true;
}

// Parse Protocol v1 JSON intercom_peers payload
bool parse_proto_intercom_peers_payload(std::string_view payload,
                                        IntercomPeersState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  PsramVector<IntercomPeerRecord> parsed_peers{};
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "peers") {
      if (cur.peek_type() == JsonType::Array) {
        JsonArrayIter arr{};
        ok = cur.enter_array(arr);
        std::string item_key_scratch;
        uint32_t dropped = 0U;
        while (ok && cur.next_elem(arr)) {
          if (cur.peek_type() != JsonType::Object) {
            ok = cur.skip_value();
            continue;
          }
          if (static_cast<int>(parsed_peers.size()) >= kLimitIntercomPeersMax) {
            ++dropped;
            ok = cur.skip_value();
            continue;
          }
          JsonObjectIter item_obj{};
          if (!cur.enter_object(item_obj)) {
            ok = false;
            break;
          }
          IntercomPeerRecord rec{};
          std::string kind_s, status_s;
          std::string_view ik;
          while (cur.next_key(item_obj, ik, item_key_scratch)) {
            if (ik == "id") ok = cur.read_string_or_null(rec.id);
            else if (ik == "n") ok = cur.read_string_or_null(rec.name);
            else if (ik == "a") ok = cur.read_string_or_null(rec.area);
            else if (ik == "k") ok = cur.read_string_or_null(kind_s);
            else if (ik == "s") ok = cur.read_string_or_null(status_s);
            else ok = cur.skip_value();
            if (!ok) break;
          }
          if (ok && !rec.id.empty()) {
            rec.kind = (kind_s == "a") ? 'a' : 'd';
            rec.status = (!status_s.empty()) ? status_s[0] : 'r';
            if (rec.name.empty()) rec.name = rec.id;
            parsed_peers.push_back(std::move(rec));
          }
        }
        if (dropped > 0U) {
          note_proto_truncated_records("intercom_peers", dropped);
        }
      } else {
        ok = cur.skip_value();
      }
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  commit_epoch_rev(st.epoch, st.rev, epoch, rev);
  st.peers = std::move(parsed_peers);
  ++st.state_rev;
  return true;
}

// Parse Protocol v1 JSON active_media payload
bool parse_proto_media_payload(std::string_view payload,
                               MediaState &st,
                               uint32_t now_ms) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  const std::string prev_spk = st.active_speaker;
  const std::string prev_title = st.title;
  const std::string prev_artist = st.artist;

  std::string state_s, title, artist, album, media_type, active_spk, spk_name, last_spk, local_spk, repeat_s;
  PsramString art_url;
  float duration = 0.0f, in_pos = 0.0f, raw_vol = NAN;
  bool is_local = false, in_shuffle = false, in_muted = false, in_favorite = false, is_def_spk = false;
  int queue_count = 0;
  uint32_t raw_mcaps = 0U;

  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "state") {
      ok = cur.read_string_or_null(state_s);
    } else if (key == "title") {
      ok = cur.read_string_or_null(title);
    } else if (key == "artist") {
      ok = cur.read_string_or_null(artist);
    } else if (key == "album") {
      ok = cur.read_string_or_null(album);
    } else if (key == "duration") {
      ok = cur.read_float_or(duration, 0.0f);
    } else if (key == "position") {
      ok = cur.read_float_or(in_pos, 0.0f);
    } else if (key == "volume") {
      ok = cur.read_float_or(raw_vol, NAN);
    } else if (key == "media_type") {
      ok = cur.read_string_or_null(media_type);
    } else if (key == "art_url") {
      ok = cur.read_string_or_null(art_url);
    } else if (key == "active_speaker") {
      ok = cur.read_string_or_null(active_spk);
    } else if (key == "speaker_name") {
      ok = cur.read_string_or_null(spk_name);
    } else if (key == "last_speaker") {
      ok = cur.read_string_or_null(last_spk);
    } else if (key == "local_speaker") {
      ok = cur.read_string_or_null(local_spk);
    } else if (key == "is_local") {
      ok = cur.read_bool_or(is_local, false);
    } else if (key == "shuffle") {
      ok = cur.read_bool_or(in_shuffle, false);
    } else if (key == "repeat") {
      ok = cur.read_scalar_as_string(repeat_s);
    } else if (key == "muted") {
      ok = cur.read_bool_or(in_muted, false);
    } else if (key == "favorite") {
      ok = cur.read_bool_or(in_favorite, false);
    } else if (key == "queue_count") {
      ok = cur.read_int_or(queue_count, 0);
    } else if (key == "media_caps") {
      ok = cur.read_u32_or(raw_mcaps, 0U);
    } else if (key == "is_default_speaker") {
      ok = cur.read_bool_or(is_def_spk, false);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  st.state = std::move(state_s);
  st.playback_state = parse_media_playback_state(st.state);
  st.playing = (st.playback_state == MediaPlaybackState::Playing);
  st.title = std::move(title);
  st.artist = std::move(artist);
  st.album = std::move(album);
  st.duration = duration;
  if (!std::isnan(raw_vol)) {
    st.volume = std::max(0.0f, std::min(1.0f, raw_vol * 0.01f));
    st.has_volume = true;
  } else {
    st.has_volume = false;
  }
  st.media_type = std::move(media_type);
  st.art_url = std::move(art_url);
  if (!active_spk.empty()) {
    if (last_spk.empty() && !prev_spk.empty() && prev_spk != active_spk && st.last_speaker.empty()) {
      st.last_speaker = prev_spk;
    }
    st.active_speaker = std::move(active_spk);
  }
  if (!last_spk.empty()) {
    st.last_speaker = std::move(last_spk);
  } else if (active_spk.empty() && st.last_speaker.empty()) {
    // preserve existing st.last_speaker when omitted
  }
  st.local_speaker = std::move(local_spk);
  st.is_local = is_local;
  if (!spk_name.empty()) {
    st.speaker_name = std::move(spk_name);
  } else if (!st.is_local && !st.active_speaker.empty()) {
    st.speaker_name = format_remote_entity_fallback(st.active_speaker);
  } else {
    st.speaker_name.clear();
  }
  const uint8_t in_repeat = parse_music_repeat_mode(repeat_s);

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
    auto apply_opt = [&](uint32_t &ts, auto &canon, auto &dst, auto in_val) {
      if (holdoff_active(ts)) {
        canon = in_val;
        if (in_val == dst) ts = 0U;
      } else {
        dst = in_val;
        ts = 0U;
      }
    };
    apply_opt(m.opt_shuffle_ms, m.opt_shuffle_canonical, st.shuffle, in_shuffle);
    apply_opt(m.opt_repeat_ms, m.opt_repeat_canonical, st.repeat_mode, in_repeat);
    apply_opt(m.opt_muted_ms, m.opt_muted_canonical, st.muted, in_muted);
    apply_opt(m.opt_favorite_ms, m.opt_favorite_canonical, st.favorite, in_favorite);
  } else {
    st.position = in_pos;
    if (now_ms != 0U) st.position_updated_ms = now_ms;
    st.shuffle = in_shuffle;
    st.repeat_mode = in_repeat;
    st.muted = in_muted;
    st.favorite = in_favorite;
  }

  st.queue_count = std::max(0, queue_count);
  st.media_caps = (raw_mcaps != 0U)
                      ? static_cast<uint16_t>(raw_mcaps & 0xFFFFU)
                      : (st.active_speaker.empty() ? 0U : kMediaCapDefault);
  st.is_default_speaker = is_def_spk;
  commit_epoch_rev(st.epoch, st.rev, epoch, rev);
  return true;
}

// Parse Protocol v1 JSON chunked remote_catalog payload; returns true ONLY on atomic final-chunk commit.
bool parse_proto_remote_catalog_payload(std::string_view payload, RemoteState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == st.catalog_epoch && rev <= st.catalog_rev) return false;

  int raw_cidx = -1, raw_ccnt = 0, raw_total = 0;
  std::string_view slots_raw;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "chunk_index") {
      ok = cur.read_int_or(raw_cidx, -1);
    } else if (key == "chunk_count") {
      ok = cur.read_int_or(raw_ccnt, 0);
    } else if (key == "total_count") {
      ok = cur.read_int_or(raw_total, 0);
    } else if (key == "slots_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(slots_raw) : cur.skip_value();
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  const int total_count = std::clamp(raw_total, 0, MAX_REMOTE_SLOTS);
  uint16_t chunk_idx = 0U, chunk_cnt = 0U;
  if (!advance_chunk_staging_(raw_cidx, raw_ccnt, kLimitRemoteMaxChunks, epoch, rev,
                              st.stage_epoch, st.stage_rev, st.stage_next_chunk,
                              st.stage_chunk_count, chunk_idx, chunk_cnt,
                              [&]() { st.clear_catalog_staging(); })) {
    return false;
  }
  if (chunk_idx == 0U) {
    st.stage_total_count = total_count;
  }

  append_remote_meta_records(slots_raw, st.stage_slots);
  if (st.stage_next_chunk < chunk_cnt) {
    return false;
  }

  for (auto &dst : st.stage_slots) {
    if (dst.entity_id.empty()) continue;
    if (const auto *old = find_by_entity_id_(st.catalog_slots, dst.entity_id)) {
      dst.is_on = old->is_on;
    }
  }

  st.catalog_epoch = epoch;
  st.catalog_rev = rev;
  st.cold_has_remote = false;
  st.configured_count = st.stage_total_count;
  const auto &rs = runtime_state();
  const bool hold_active_slots =
      (&st == &remote_state()) && (rs.nav.gui_page == PageId::REMOTE) &&
      !rs.nav.is_hibernating && st.stage_slots.empty() && !st.catalog_slots.empty();
  if (hold_active_slots) {
    st.deferred_empty_catalog = true;
  } else {
    st.deferred_empty_catalog = false;
    st.catalog_slots = std::move(st.stage_slots);
  }
  st.clear_catalog_staging();
  st.catalog_hash = hash_remote_catalog(st);
  return true;
}

// Parse Protocol v1 JSON remote_live payload
bool parse_proto_remote_live_payload(std::string_view payload, RemoteState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == st.live_epoch && rev <= st.live_rev) return false;

  uint32_t cat_rev = 0U, raw_vcaps = 0U, raw_rcaps = 0U;
  int slot_1based = 1, configured_cnt = 0;
  std::string bits, vol_target;
  float raw_vol = NAN;
  bool vol_muted = false, sess_active = false;

  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "catalog_rev") {
      ok = cur.read_u32_or(cat_rev, 0U);
    } else if (key == "active_slot") {
      ok = cur.read_int_or(slot_1based, 1);
    } else if (key == "configured_count") {
      ok = cur.read_int_or(configured_cnt, 0);
    } else if (key == "slot_states") {
      ok = cur.read_string_or_null(bits);
    } else if (key == "vol_target_name") {
      ok = cur.read_string_or_null(vol_target);
    } else if (key == "vol_pct") {
      ok = cur.read_float_or(raw_vol, NAN);
    } else if (key == "vol_muted") {
      ok = cur.read_bool_or(vol_muted, false);
    } else if (key == "vol_caps") {
      ok = cur.read_u32_or(raw_vcaps, 0U);
    } else if (key == "remote_caps") {
      ok = cur.read_u32_or(raw_rcaps, 0U);
    } else if (key == "session_active") {
      ok = cur.read_bool_or(sess_active, false);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  if (cat_rev == 0U || st.catalog_epoch != epoch || st.catalog_rev != cat_rev) {
    return false;
  }
  st.live_epoch = epoch;
  st.live_rev = rev;
  st.cold_has_remote = false;
  st.session_active = sess_active;
  if (st.deferred_empty_catalog) {
    if (!sess_active) {
      return true;
    }
    st.deferred_empty_catalog = false;
    st.catalog_slots.clear();
  }

  const int raw_slot = (slot_1based > 0) ? (slot_1based - 1) : 0;
  st.configured_count = configured_cnt;
  for (size_t i = 0U; i < st.catalog_slots.size(); ++i) {
    if (i < bits.size()) {
      st.catalog_slots[i].is_on = (bits[i] == '1');
    }
  }
  st.active_slot = raw_slot;
  st.vol_target_name = std::move(vol_target);
  if (!std::isnan(raw_vol) && raw_vol >= 0.0f) {
    const float clamped_vol = std::clamp(raw_vol, 0.0f, 100.0f);
    st.vol_half_pct = std::clamp(static_cast<int>(std::lround(clamped_vol * 2.0f)), 0, 200);
    st.vol_pct = std::clamp(static_cast<int>(std::lround(clamped_vol)), 0, 100);
  } else {
    st.vol_half_pct = -1;
    st.vol_pct = -1;
  }
  st.vol_muted = vol_muted;
  st.vol_caps = static_cast<uint16_t>(raw_vcaps & 0xFFFFU);
  st.remote_caps = static_cast<uint16_t>(raw_rcaps & 0xFFFFU);
  return true;
}

// Parse Protocol v1 JSON weather_forecast payload
bool parse_proto_weather_payload(std::string_view payload, WeatherState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  std::string cond, sun_state, sun_rise, sun_set, moon_phase, temp_unit;
  std::string_view fc5_raw;
  float temp = NAN, hum = NAN, wind_s = NAN, wind_b = NAN, hi = NAN, lo = NAN, sun_el = NAN, sun_az = NAN;

  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "condition") {
      ok = cur.read_string_or_null(cond);
    } else if (key == "temperature") {
      ok = cur.read_float_or(temp, NAN);
    } else if (key == "humidity") {
      ok = cur.read_float_or(hum, NAN);
    } else if (key == "wind_speed") {
      ok = cur.read_float_or(wind_s, NAN);
    } else if (key == "wind_bearing") {
      ok = cur.read_float_or(wind_b, NAN);
    } else if (key == "high") {
      ok = cur.read_float_or(hi, NAN);
    } else if (key == "low") {
      ok = cur.read_float_or(lo, NAN);
    } else if (key == "forecast_5d") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(fc5_raw) : cur.skip_value();
    } else if (key == "sun_state") {
      ok = cur.read_string_or_null(sun_state);
    } else if (key == "sun_elevation") {
      ok = cur.read_float_or(sun_el, NAN);
    } else if (key == "sun_azimuth") {
      ok = cur.read_float_or(sun_az, NAN);
    } else if (key == "sun_next_rising") {
      ok = cur.read_string_or_null(sun_rise);
    } else if (key == "sun_next_setting") {
      ok = cur.read_string_or_null(sun_set);
    } else if (key == "moon_phase") {
      ok = cur.read_string_or_null(moon_phase);
    } else if (key == "temp_unit") {
      ok = cur.read_string_or_null(temp_unit);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  commit_epoch_rev(st.epoch, st.rev, epoch, rev);

  st.condition = std::move(cond);
  st.temperature = temp;
  st.humidity = hum;
  st.wind_speed = wind_s;
  st.wind_bearing = wind_b;
  st.high = hi;
  st.low = lo;
  st.set_forecast_5d_json(fc5_raw);
  st.sun_state = std::move(sun_state);
  st.sun_elevation = sun_el;
  st.sun_azimuth = sun_az;
  st.sun_next_rising = std::move(sun_rise);
  st.sun_next_setting = std::move(sun_set);
  st.moon_phase = std::move(moon_phase);
  st.temp_unit = normalize_weather_temp_unit(temp_unit);
  return true;
}

// Parse Protocol v1 JSON calendar_agenda payload
bool parse_proto_calendar_payload(std::string_view payload, CalendarState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  std::string_view sum_raw, meta_raw, locs_raw;
  int cnt = 0;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "summary") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(sum_raw) : cur.skip_value();
    } else if (key == "count") {
      ok = cur.read_int_or(cnt, 0);
    } else if (key == "calendars_meta") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(meta_raw) : cur.skip_value();
    } else if (key == "locations_catalog") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(locs_raw) : cur.skip_value();
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;
  commit_epoch_rev(st.epoch, st.rev, epoch, rev);

  st.set_summary_json(sum_raw);
  st.count = cnt;
  st.calendars_meta.assign(meta_raw);
  st.set_locations_json(locs_raw);
  return true;
}

// Parse one Protocol v1 JSON shortcut object ({k,t,a,l,i,cf,s,bs,ac,p,c,r,cs,rs,v})
bool parse_shortcut_record(std::string_view rec, ShortcutItem &out_item) {
  if (rec.empty()) return false;
  JsonCursor cur(rec);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;

  PsramString kind_s, target_s, action_s, label_s, icon_s, badge_s, accent_s, val_s;
  bool confirm = false;
  int state_i = -1;
  bool has_p = false, has_c = false, has_r = false;
  int p_val = -1, c_val = -1, r_val = -1;
  int cs_val = 1, rs_val = 1;

  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "k") {
      ok = cur.read_string_or_null(kind_s);
    } else if (key == "t") {
      ok = cur.read_scalar_as_string(target_s);
    } else if (key == "a") {
      ok = cur.read_string_or_null(action_s);
    } else if (key == "l") {
      ok = cur.read_string_or_null(label_s);
    } else if (key == "i") {
      ok = cur.read_string_or_null(icon_s);
    } else if (key == "cf") {
      ok = cur.read_bool_or(confirm, false);
    } else if (key == "s") {
      ok = cur.read_int_or(state_i, -1);
    } else if (key == "bs") {
      ok = cur.read_string_or_null(badge_s);
    } else if (key == "ac") {
      ok = cur.read_string_or_null(accent_s);
    } else if (key == "p") {
      if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
      } else {
        ok = cur.read_int_or(p_val, -1);
        has_p = ok && p_val >= 0;
      }
    } else if (key == "c") {
      if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
      } else {
        ok = cur.read_int_or(c_val, -1);
        has_c = ok && c_val >= 0;
      }
    } else if (key == "r") {
      if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
      } else {
        ok = cur.read_int_or(r_val, -1);
        has_r = ok && r_val >= 0;
      }
    } else if (key == "cs") {
      ok = cur.read_int_or(cs_val, 1);
    } else if (key == "rs") {
      ok = cur.read_int_or(rs_val, 1);
    } else if (key == "v") {
      ok = cur.read_string_or_null(val_s);
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  out_item = ShortcutItem{};
  const bool explicit_pos =
      has_p && has_c && has_r &&
      p_val >= 0 && p_val < kTileGridMaxLogicalPages &&
      c_val >= 0 && c_val < kTileGridMaxCols &&
      r_val >= 0 && r_val < kTileGridMaxRows;
  const int8_t parsed_page = explicit_pos ? static_cast<int8_t>(p_val) : static_cast<int8_t>(-1);
  const int8_t parsed_col  = explicit_pos ? static_cast<int8_t>(c_val) : static_cast<int8_t>(-1);
  const int8_t parsed_row  = explicit_pos ? static_cast<int8_t>(r_val) : static_cast<int8_t>(-1);
  const uint8_t parsed_col_span = static_cast<uint8_t>(std::clamp(cs_val, 1, kTileGridMaxCols));
  const uint8_t parsed_row_span = static_cast<uint8_t>(std::clamp(rs_val, 1, kTileGridMaxRows));

  PsramString parsed_value_text;
  {
    const std::string_view trimmed_val = trim_ascii_ws(val_s.view());
    if (!trimmed_val.empty()) {
      parsed_value_text.assign(utf8_safe_prefix(trimmed_val, static_cast<size_t>(kLimitShortcutValueTextMaxBytes)));
    }
  }

  const std::string_view badge_sv = trim_ascii_ws(badge_s.view());
  const ShortcutBadgeStyle parsed_badge =
      eq_ascii_ci_sv(badge_sv, "inverted") ? ShortcutBadgeStyle::INVERTED : ShortcutBadgeStyle::GLASS;

  uint32_t parsed_custom_rgb = 0U;
  const std::string_view accent_sv = trim_ascii_ws(accent_s.view());
  ShortcutAccent parsed_accent = ShortcutAccent::DEFAULT;
  if (eq_ascii_ci_sv(accent_sv, "primary")) parsed_accent = ShortcutAccent::PRIMARY;
  else if (eq_ascii_ci_sv(accent_sv, "gold")) parsed_accent = ShortcutAccent::GOLD;
  else if (eq_ascii_ci_sv(accent_sv, "green")) parsed_accent = ShortcutAccent::GREEN;
  else if (eq_ascii_ci_sv(accent_sv, "red")) parsed_accent = ShortcutAccent::RED;
  else if (eq_ascii_ci_sv(accent_sv, "orange")) parsed_accent = ShortcutAccent::ORANGE;
  else {
    const uint32_t rgb = parse_hex_rgb_u24(accent_sv, 0xFFFFFFFFU);
    if (rgb != 0xFFFFFFFFU) {
      parsed_custom_rgb = rgb;
      parsed_accent = ShortcutAccent::CUSTOM;
    }
  }

  out_item.icon = std::move(icon_s);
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

  if (kind_s == "route") {
    out_item.kind = ShortcutKind::ROUTE;
    if (target_s == "app:settings") {
      out_item.route_id = RouteId::SETTINGS_ROOT;
      out_item.target = "app:settings";
      out_item.label = label_s.empty() ? PsramString("Settings") : std::move(label_s);
    } else {
      const auto *spec = find_shortcut_route(target_s.view());
      if (spec == nullptr) return false;
      out_item.route_id = spec->id;
      out_item.target = spec->token;
      out_item.label = label_s.empty() ? PsramString(spec->label) : std::move(label_s);
    }
    return true;
  }

  if (kind_s == "entity") {
    if (target_s.empty() || target_s.find('.') == PsramString::npos || action_s.empty()) {
      return false;
    }
    out_item.kind = ShortcutKind::ENTITY;
    out_item.route_id = RouteId::NONE;
    out_item.target = std::move(target_s);
    out_item.action = std::move(action_s);
    out_item.label = label_s.empty() ? out_item.target : std::move(label_s);
    out_item.confirm = confirm;
    out_item.state = static_cast<int8_t>(std::clamp(state_i, -1, 2));
    return true;
  }

  if (kind_s == "page") {
    int pg_target = -1;
    if (!parse_strict_nonneg_int(target_s.view(), pg_target) ||
        pg_target < 0 || pg_target >= kTileGridMaxLogicalPages) {
      return false;
    }
    out_item.kind = ShortcutKind::PAGE;
    out_item.route_id = RouteId::NONE;
    out_item.page_target = static_cast<int8_t>(pg_target);
    char num_buf[16];
    std::snprintf(num_buf, sizeof(num_buf), "%d", pg_target);
    out_item.target = num_buf;
    out_item.action.clear();
    if (label_s.empty()) {
      char lbl_buf[24];
      std::snprintf(lbl_buf, sizeof(lbl_buf), "Page %d", pg_target + 1);
      out_item.label = lbl_buf;
    } else {
      out_item.label = std::move(label_s);
    }
    return true;
  }

  return false;
}

void append_shortcut_records_blob(std::string_view blob,
                                  PsramVector<ShortcutItem> &dst,
                                  size_t max_total,
                                  bool is_pinned_list) {
  if (blob.empty()) return;
  JsonCursor cur(blob);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return;
  uint32_t dropped = 0U;
  std::string_view raw_item;
  while (cur.next_elem(arr)) {
    if (!cur.read_raw_value(raw_item)) break;
    if (dst.size() >= max_total) {
      ++dropped;
      continue;
    }
    ShortcutItem item{};
    if (parse_shortcut_record(raw_item, item)) {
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
  if (dropped > 0U) {
    note_proto_truncated_records(is_pinned_list ? "shortcuts_pinned" : "shortcuts_dock", dropped);
  }
}

// Parse Protocol v1 JSON shortcuts payload; returns true ONLY when final chunk commits atomically.
bool parse_proto_shortcuts_payload(std::string_view payload, ShortcutsState &st) {
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (epoch == st.epoch && rev <= st.rev) return false;

  int raw_chunk_idx = -1, raw_chunk_cnt = 0, raw_pinned_total = 0;
  std::string_view dock_raw, pinned_raw, titles_raw;
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "chunk_index") {
      ok = cur.read_int_or(raw_chunk_idx, -1);
    } else if (key == "chunk_count") {
      ok = cur.read_int_or(raw_chunk_cnt, 0);
    } else if (key == "dock_items") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(dock_raw) : cur.skip_value();
    } else if (key == "pinned_total") {
      ok = cur.read_int_or(raw_pinned_total, 0);
    } else if (key == "pinned_items") {
      ok = (cur.peek_type() == JsonType::Array) ? cur.read_raw_value(pinned_raw) : cur.skip_value();
    } else if (key == "pinned_page_titles") {
      ok = (cur.peek_type() == JsonType::Object) ? cur.read_raw_value(titles_raw) : cur.skip_value();
    } else {
      ok = cur.skip_value();
    }
    if (!ok) return false;
  }
  if (!cur.ok()) return false;

  uint16_t chunk_idx = 0U, chunk_cnt = 0U;
  if (!advance_chunk_staging_(raw_chunk_idx, raw_chunk_cnt, kLimitShortcutsMaxChunks, epoch, rev,
                              st.staging_epoch, st.staging_rev, st.staging_next_chunk,
                              st.staging_chunk_count, chunk_idx, chunk_cnt,
                              [&]() { st.clear_staging(); })) {
    return false;
  }
  const uint16_t pinned_total = static_cast<uint16_t>(
      std::min<size_t>(static_cast<size_t>(std::max(0, raw_pinned_total)), ShortcutsState::kMaxPinnedItems));

  if (chunk_idx == 0U) {
    st.staging_pinned_total = pinned_total;
    if (pinned_total > 0U) st.staging_pinned_items.reserve(pinned_total);
    append_shortcut_records_blob(dock_raw, st.staging_dock_items, ShortcutsState::kMaxDockItems, false);
    append_shortcut_records_blob(pinned_raw, st.staging_pinned_items, ShortcutsState::kMaxPinnedItems, true);
    parse_pinned_page_titles_json(titles_raw, st.staged_pinned_page_titles);
  } else {
    append_shortcut_records_blob(pinned_raw, st.staging_pinned_items, ShortcutsState::kMaxPinnedItems, true);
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
  st.clear_staging();
  return true;
}

namespace {

bool parse_hex_u32_exact(std::string_view sv, uint32_t &out) noexcept {
  if (sv.empty() || sv.size() > 8U) return false;
  uint32_t val = 0U;
  for (char ch : sv) {
    uint32_t nib = 0U;
    if (ch >= '0' && ch <= '9') nib = static_cast<uint32_t>(ch - '0');
    else if (ch >= 'a' && ch <= 'f') nib = static_cast<uint32_t>(ch - 'a' + 10);
    else if (ch >= 'A' && ch <= 'F') nib = static_cast<uint32_t>(ch - 'A' + 10);
    else return false;
    val = (val << 4) | nib;
  }
  out = val;
  return val != 0U;
}

int b64_val_(char ch) noexcept {
  if (ch >= 'A' && ch <= 'Z') return ch - 'A';
  if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
  if (ch >= '0' && ch <= '9') return ch - '0' + 52;
  if (ch == '+') return 62;
  if (ch == '/') return 63;
  return -1;
}

bool decode_base64_bounded_(std::string_view in, uint8_t *out, size_t out_cap, size_t &out_len) noexcept {
  out_len = 0U;
  if (in.empty() || (in.size() & 3U) != 0U || out == nullptr) return false;
  const size_t n = in.size();
  size_t w = 0U;
  for (size_t i = 0U; i < n; i += 4U) {
    const int v0 = b64_val_(in[i]);
    const int v1 = b64_val_(in[i + 1U]);
    if (v0 < 0 || v1 < 0) return false;
    const bool pad2 = (in[i + 2U] == '=');
    const bool pad3 = (in[i + 3U] == '=');
    if ((pad2 && !pad3) || ((pad2 || pad3) && (i + 4U != n))) return false;
    const int v2 = pad2 ? 0 : b64_val_(in[i + 2U]);
    const int v3 = pad3 ? 0 : b64_val_(in[i + 3U]);
    if (v2 < 0 || v3 < 0) return false;

    if (w >= out_cap) return false;
    out[w++] = static_cast<uint8_t>((v0 << 2) | (v1 >> 4));
    if (!pad2) {
      if (w >= out_cap) return false;
      out[w++] = static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2));
      if (!pad3) {
        if (w >= out_cap) return false;
        out[w++] = static_cast<uint8_t>(((v2 & 0x03) << 6) | v3);
      }
    }
  }
  out_len = w;
  return w > 0U;
}

LATTER_NOINLINE bool decode_and_install_icon_b64_(uint32_t hash, std::string_view b64) noexcept {
  uint8_t raw[kLimitIconPackMaxBytes];
  size_t raw_len = 0U;
  if (!decode_base64_bounded_(b64, raw, sizeof(raw), raw_len)) {
    return false;
  }
  return ui_bridge().install_dynamic_mdi_icon(hash, raw, raw_len);
}

}  // namespace

// Parse Protocol v1 JSON `icon_pack` payload (`{"icons":{"<hex_hash>":"<base64>",...}}`).
// Stateless idempotent PSRAM LRU cache fill (zero flash/SRAM growth).
bool parse_proto_icon_pack_payload(std::string_view payload, uint32_t *out_installed) {
  if (out_installed != nullptr) *out_installed = 0U;
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  JsonCursor cur(data_obj);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) return false;

  uint32_t installed = 0U;
  std::string_view key;
  std::string key_scratch;
  std::string b64_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    if (key == "icons" && cur.peek_type() == JsonType::Object) {
      JsonObjectIter icons_obj{};
      if (!cur.enter_object(icons_obj)) return false;
      std::string_view ikey;
      std::string ikey_scratch;
      int seen = 0;
      uint32_t dropped = 0U;
      while (cur.next_key(icons_obj, ikey, ikey_scratch)) {
        if (seen >= kLimitIconPackChunkSize) {
          ++dropped;
          if (!cur.skip_value()) return false;
          continue;
        }
        if (cur.peek_type() != JsonType::String) {
          if (!cur.skip_value()) return false;
          continue;
        }
        ++seen;
        if (!cur.read_string(b64_scratch)) return false;
        uint32_t hash = 0U;
        if (parse_hex_u32_exact(ikey, hash) &&
            decode_and_install_icon_b64_(hash, b64_scratch)) {
          ++installed;
        }
      }
      if (dropped > 0U) {
        note_proto_truncated_records("icon_pack", dropped);
      }
    } else {
      if (!cur.skip_value()) return false;
    }
  }
  if (!cur.ok()) return false;
  if (out_installed != nullptr) *out_installed = installed;
  return installed > 0U;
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

namespace {

int resolve_effective_dock_items_(ShortcutItem *out_items, int max_items,
                                  const ShortcutsState &st) {
  if (max_items <= 0) return 0;
  const bool has_pinned = !st.pinned_items.empty() || (!st.live_received && st.cold_pinned_total > 0U);
  const bool has_remote = has_effective_remote_available();
  const bool has_cameras = has_effective_cameras_available();
  RouteId seen_routes[kMaxEffectiveDockItems]{};
  int seen_n = 0;
  int count = 0;

  auto accept_route = [&](RouteId rid) noexcept -> bool {
    if (count >= max_items - 1 || rid == RouteId::SETTINGS_ROOT || !is_route_supported_on_board(rid)) {
      return false;
    }
    if (rid == RouteId::APP_PINNED && !has_pinned) return false;
    if ((rid == RouteId::APP_REMOTE || rid == RouteId::REMOTE_DEVICES) && !has_remote) return false;
    if ((rid == RouteId::APP_CAMERAS || rid == RouteId::CAMERAS_GRID ||
         rid == RouteId::CAMERAS_SINGLE || rid == RouteId::CAMERAS_CAROUSEL ||
         rid == RouteId::CAMERAS_PINNED) &&
        !has_cameras) {
      return false;
    }
    for (int i = 0; i < seen_n; ++i) {
      if (seen_routes[i] == rid) return false;
    }
    if (seen_n < kMaxEffectiveDockItems) seen_routes[seen_n++] = rid;
    return true;
  };

  if (st.dock_configured) {
    for (const auto &src : st.dock_items) {
      if (count >= max_items - 1) break;
      if (src.kind == ShortcutKind::PAGE) continue;
      if (src.kind == ShortcutKind::ROUTE) {
        if (!accept_route(src.route_id)) continue;
      } else if (src.target.empty() || src.action.empty()) {
        continue;
      }
      if (out_items != nullptr) out_items[count] = src;
      ++count;
    }
  } else {
    std::string_view csv(kDefaultDockRoutes);
    size_t start = 0;
    while (start <= csv.size()) {
      const size_t pos = csv.find(',', start);
      const std::string_view tok = trim_ascii_ws(
          (pos == std::string_view::npos) ? csv.substr(start) : csv.substr(start, pos - start));
      if (const auto *spec = find_shortcut_route(tok); spec != nullptr && accept_route(spec->id)) {
        if (out_items != nullptr) {
          ShortcutItem item{};
          item.kind = ShortcutKind::ROUTE;
          item.route_id = spec->id;
          item.target = spec->token;
          item.label = spec->label;
          out_items[count] = std::move(item);
        }
        ++count;
      }
      if (pos == std::string_view::npos) break;
      start = pos + 1;
    }
  }

  if (count < max_items) {
    if (out_items != nullptr) {
      ShortcutItem settings_item{};
      settings_item.kind = ShortcutKind::ROUTE;
      settings_item.route_id = RouteId::SETTINGS_ROOT;
      settings_item.target = "app:settings";
      settings_item.label = "Settings";
      out_items[count] = std::move(settings_item);
    }
    ++count;
  }
  return count;
}

}  // namespace

int collect_effective_dock_items(ShortcutItem *out_items, int max_items,
                                 const ShortcutsState &st) {
  if (out_items == nullptr || max_items <= 0) return 0;
  return resolve_effective_dock_items_(out_items, max_items, st);
}

int count_effective_dock_items(int max_items, const ShortcutsState &st) noexcept {
  if (max_items <= 0) return 0;
  return resolve_effective_dock_items_(nullptr, std::min(max_items, kMaxEffectiveDockItems), st);
}

}  // namespace latter_core
