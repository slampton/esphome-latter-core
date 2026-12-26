#if __has_include("latter_actions.h")
#include "latter_actions.h"
#include "hal_manifest.h"
#include "latter_prof.h"
#include "latter_rpc.h"
#include "state/device_runtime_state.h"
#else
#include "../../include/latter_actions.h"
#include "../../include/hal_manifest.h"
#include "../../include/latter_prof.h"
#include "../../include/latter_rpc.h"
#include "../../include/state/device_runtime_state.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace latter_core {

TimerAlarmSyncTracker &timer_alarm_sync_tracker() {
  static TimerAlarmSyncTracker tr{};
  return tr;
}

namespace detail {

// 1. device_hello
uint32_t emit_device_hello_impl() {
  ensure_persisted_prefs_loaded();
  const auto &prefs = persisted_prefs();
  auto &st = device_prefs_state();
  uint32_t client_seq = 0U;
  if (prefs.dirty_mask.any()) {
    bool needs_stamp = false;
    for (size_t i = 0; i < static_cast<size_t>(PrefKey::COUNT); ++i) {
      if (!(prefs.dirty_mask & pref_key_bit(static_cast<PrefKey>(i))).empty() &&
          st.key_edit_seq[i] == 0U) {
        needs_stamp = true;
        break;
      }
    }
    if (needs_stamp) {
      if (++st.local_edit_seq == 0U) st.local_edit_seq = 1U;
      for (size_t i = 0; i < static_cast<size_t>(PrefKey::COUNT); ++i) {
        if (!(prefs.dirty_mask & pref_key_bit(static_cast<PrefKey>(i))).empty() &&
            st.key_edit_seq[i] == 0U) {
          st.key_edit_seq[i] = st.local_edit_seq;
        }
      }
    }
    client_seq = st.local_edit_seq;
  }
  const std::string boot_str = std::to_string(device_boot_id());
  const std::string cseq_str = std::to_string(client_seq);
  const std::string manifest_str = build_hardware_manifest_json();
  const std::string seq_str = std::to_string(prefs.prefs_seq);
  const std::string dirty_str = build_hello_dirty_prefs(prefs);
  const std::string contract_str = std::to_string(kManifestProtocolContractVersion);
  latter_rpc::emit(nullptr, "device_hello", {
    {"contract", contract_str},
    {"boot_id", boot_str},
    {"client_seq", cseq_str},
    {"manifest", manifest_str},
    {"prefs_seq", seq_str},
    {"dirty_prefs", dirty_str},
  });
  return client_seq;
}

// 1b. device_telemetry (consolidated heap, link, BLE, and profiler telemetry)
void emit_device_telemetry_impl(std::string_view link_json,
                                int int_ram_free_kb,
                                int int_ram_min_kb,
                                int int_ram_largest_kb,
                                int psram_min_kb,
                                bool ble_active,
                                bool profiler_on) {
  const std::string free_str = std::to_string(std::max(0, int_ram_free_kb));
  const std::string min_str = std::to_string(std::max(0, int_ram_min_kb));
  const std::string blk_str = std::to_string(std::max(0, int_ram_largest_kb));
  const std::string ps_str = std::to_string(std::max(0, psram_min_kb));
  latter_rpc::emit(nullptr, "device_telemetry", {
    {"link_json", link_json},
    {"int_ram_free_kb", free_str},
    {"int_ram_min_kb", min_str},
    {"int_ram_largest_kb", blk_str},
    {"psram_min_kb", ps_str},
    {"ble_active", ble_active ? "1" : "0"},
    {"profiler_on", profiler_on ? "1" : "0"},
  });
}

// 1c. display_state (screen light, screensaver & active Remote session sync)
void emit_display_state_impl(int power_state,
                             int brightness_pct,
                             bool screensaver_active,
                             bool remote_active) {
  const std::string pwr_str = std::to_string(std::clamp(power_state, 0, 2));
  const std::string bri_str = std::to_string(std::clamp(brightness_pct, 1, 100));
  latter_rpc::emit(nullptr, "display_state", {
    {"power_state", pwr_str},
    {"brightness_pct", bri_str},
    {"screensaver_active", screensaver_active ? "1" : "0"},
    {"remote_active", remote_active ? "1" : "0"},
  });
}

// 2. music_browse (wires MediaState::last_speaker by default when last_speaker is omitted)
int emit_music_browse_impl(std::string_view mode,
                           int page,
                           std::string_view search,
                           std::string_view speaker,
                           std::string_view last_speaker,
                           std::string_view album_sort,
                           std::string_view artist_album_sort,
                           std::string_view podcast_sort,
                           int page_size,
                           uint32_t now_ms) {
  auto &rt = runtime_state();
  if (now_ms != 0) rt.last_music_page_req_ms = now_ms;
  const int req_id = latter_rpc::issue_req_id(latter_rpc::classify_browse_mode(mode));
  const std::string req_str = std::to_string(req_id);
  const std::string page_str = std::to_string(std::max(1, page));
  const std::string size_str = std::to_string(std::max(1, page_size));
  const std::string_view eff_spk =
      !speaker.empty() ? speaker : std::string_view(rt.music.active_speaker_entity);
  const std::string_view eff_last_spk =
      !last_speaker.empty() ? last_speaker : std::string_view(media_state().last_speaker);

  const bool send_last_spk = (mode == "speakers") && !eff_last_spk.empty() && (eff_last_spk != eff_spk);
  const bool send_alb_sort = (mode == "album") && !album_sort.empty() && (album_sort != "name");
  const bool send_art_sort = (mode == "artist_albums") && !artist_album_sort.empty() && (artist_album_sort != "year");
  const bool send_pod_sort = (mode == "podcast_episodes") && !podcast_sort.empty() && (podcast_sort != "newest");

  latter_rpc::emit(nullptr, "music_browse", {
    {"req_id", req_str},
    {"mode", mode},
    {"page", page_str},
    {"page_size", size_str},
    {"search", search, !search.empty()},
    {"speaker", eff_spk, !eff_spk.empty()},
    {"last_speaker", eff_last_spk, send_last_spk},
    {"album_sort", album_sort, send_alb_sort},
    {"artist_album_sort", artist_album_sort, send_art_sort},
    {"podcast_sort", podcast_sort, send_pod_sort},
  });
  return req_id;
}

int emit_music_lyrics_fetch_impl(std::string_view track_key,
                                 std::string_view speaker,
                                 uint32_t now_ms) {
  auto &rt = runtime_state();
  const auto &ms = media_state();
  if (now_ms != 0U) rt.last_music_page_req_ms = now_ms;
  auto &lyr = rt.music.lyrics;
  lyr.latest_req_id = (lyr.latest_req_id >= 1000000) ? 1 : (lyr.latest_req_id + 1);
  lyr.loading = true;
  const int req_id = lyr.latest_req_id;
  const std::string req_str = std::to_string(req_id);
  const std::string fallback_key = build_music_track_key(ms.title, ms.artist);
  const std::string_view eff_key = !track_key.empty() ? track_key : std::string_view(fallback_key);
  const std::string_view eff_spk =
      !speaker.empty() ? speaker : std::string_view(rt.music.active_speaker_entity);

  latter_rpc::emit(nullptr, "music_browse", {
    {"req_id", req_str},
    {"mode", "lyrics_fetch"},
    {"page", "1"},
    {"page_size", "128"},
    {"search", eff_key, !eff_key.empty()},
    {"speaker", eff_spk, !eff_spk.empty()},
  });
  return req_id;
}

// 3. set_active_speaker
void emit_set_active_speaker_impl(std::string_view entity_id, bool transfer_queue) {
  latter_rpc::emit(nullptr, "set_active_speaker", {
    {"entity_id", entity_id},
    {"transfer_queue", transfer_queue ? "true" : "false"},
  });
}

// 4. media_command (transport, seek, MA enqueue/radio, queue actions, toggles & grouping)
void emit_media_command_impl(std::string_view command) {
  latter_rpc::emit(nullptr, "media_command", {
    {"command", command},
  });
}

void emit_media_seek_impl(int seek_seconds) {
  const std::string seek_str = std::to_string(std::max(0, seek_seconds));
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "seek"},
    {"seek_position", seek_str},
  });
}

void emit_media_play_item_impl(std::string_view entity_id,
                               std::string_view media_id,
                               std::string_view media_type,
                               std::string_view enqueue,
                               bool radio_mode) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  const std::string_view eff_enq = enqueue.empty() ? std::string_view("play") : enqueue;
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "play_media"},
    {"entity_id", eff_spk},
    {"media_id", media_id},
    {"media_type", media_type},
    {"enqueue", eff_enq},
    {"radio_mode", radio_mode ? "true" : "false"},
  });
}

void emit_media_queue_play_impl(std::string_view queue_item_id, std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "queue_play"},
    {"entity_id", eff_spk},
    {"queue_item_id", queue_item_id},
  });
}

void emit_media_queue_move_impl(std::string_view queue_item_id,
                                std::string_view pos_shift,
                                std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "queue_move"},
    {"entity_id", eff_spk},
    {"queue_item_id", queue_item_id},
    {"pos_shift", pos_shift},
  });
}

void emit_media_queue_move_int_impl(std::string_view queue_item_id,
                                    int pos_shift,
                                    std::string_view entity_id) {
  const std::string shift_str = std::to_string(pos_shift);
  emit_media_queue_move_impl(queue_item_id, shift_str, entity_id);
}

void emit_media_queue_delete_impl(std::string_view queue_item_id, std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "queue_delete"},
    {"entity_id", eff_spk},
    {"queue_item_id", queue_item_id},
  });
}

void emit_media_mute_toggle_impl(std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "mute_toggle"},
    {"entity_id", eff_spk},
  });
}

void emit_media_shuffle_toggle_impl(std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "shuffle_toggle"},
    {"entity_id", eff_spk},
  });
}

void emit_media_repeat_cycle_impl(std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "repeat_cycle"},
    {"entity_id", eff_spk},
  });
}

void emit_media_favorite_toggle_impl(std::string_view media_id, std::string_view entity_id) {
  const std::string_view eff_spk =
      !entity_id.empty() ? entity_id
                         : std::string_view(runtime_state().music.active_speaker_entity);
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "favorite_toggle"},
    {"entity_id", eff_spk},
    {"media_id", media_id},
  });
}

void emit_speaker_join_impl(std::string_view active_speaker_entity,
                            std::string_view group_member_entity) {
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "join"},
    {"entity_id", active_speaker_entity},
    {"group_members", group_member_entity},
  });
}

void emit_speaker_unjoin_impl(std::string_view target_speaker_entity) {
  latter_rpc::emit(nullptr, "media_command", {
    {"command", "unjoin"},
    {"entity_id", target_speaker_entity},
  });
}

// 5. media_volume
void emit_media_volume_impl(std::string_view entity_id,
                            std::string_view action,
                            int volume_pct) {
  const std::string vol_str = (volume_pct >= 0) ? std::to_string(volume_pct) : std::string{};
  latter_rpc::emit(nullptr, "media_volume", {
    {"entity_id", entity_id},
    {"action", action},
    {"volume_level", vol_str},
  });
}

// 6. area_browse (entities & areas list)
int emit_area_browse_entities_impl(std::string_view area_id,
                                   std::string_view domain_filter,
                                   int page,
                                   int page_size) {
  const int req_id = latter_rpc::issue_req_id(latter_rpc::SlotChannel::AREA_ENTITIES);
  const std::string req_str = std::to_string(req_id);
  const std::string page_str = std::to_string(std::max(1, page));
  const std::string size_str = std::to_string(std::max(1, page_size));
  latter_rpc::emit(nullptr, "area_browse", {
    {"req_id", req_str},
    {"mode", "entities"},
    {"area_id", area_id},
    {"domain_filter", domain_filter},
    {"page", page_str},
    {"page_size", size_str},
  });
  return req_id;
}

int emit_area_browse_list_impl(std::string_view area_id, int page, int page_size) {
  const int req_id = latter_rpc::issue_req_id(latter_rpc::SlotChannel::AREA_LIST);
  const std::string req_str = std::to_string(req_id);
  const std::string page_str = std::to_string(std::max(1, page));
  const std::string size_str = std::to_string(std::max(1, page_size));
  latter_rpc::emit(nullptr, "area_browse", {
    {"req_id", req_str},
    {"mode", "areas"},
    {"area_id", area_id},
    {"page", page_str},
    {"page_size", size_str},
  });
  return req_id;
}

int emit_area_browse_entity_impl(std::string_view entity_id) {
  const int req_id = latter_rpc::issue_req_id(latter_rpc::SlotChannel::AREA_ENTITIES);
  const std::string req_str = std::to_string(req_id);
  latter_rpc::emit(nullptr, "area_browse", {
    {"req_id", req_str},
    {"mode", "entity"},
    {"area_id", ""},
    {"domain_filter", entity_id},
    {"page", "1"},
    {"page_size", "1"},
  });
  return req_id;
}

// 7. area_action (entity control + alarm panel service)
void emit_area_action_impl(std::string_view entity_id,
                           std::string_view action,
                           int level,
                           std::string_view area_id,
                           std::string_view code) {
  const std::string lvl_str = std::to_string(level);
  const std::string_view eff_area =
      !area_id.empty() ? area_id : std::string_view(runtime_state().area.active_area_id);
  if (code.empty()) {
    latter_rpc::emit(nullptr, "area_action", {
      {"entity_id", entity_id},
      {"action", action},
      {"level", lvl_str},
      {"area_id", eff_area},
      {"code", ""},
    });
    return;
  }
  if (action == "set_color") {
    if (parse_hex_rgb_u24(code, 0xFFFFFFFFU) == 0xFFFFFFFFU) {
#ifdef ESP_LOGW
      ESP_LOGW("latter_rpc", "Blocked area_action set_color: invalid hex color");
#endif
      return;
    }
    latter_rpc::emit(nullptr, "area_action", {
      {"entity_id", entity_id},
      {"action", action},
      {"level", lvl_str},
      {"area_id", eff_area},
      {"code", code},
    });
    return;
  }
  std::string wrapped = latter_rpc::wrap_pin_code(entity_id, action, code);
  if (wrapped.empty()) {
#ifdef ESP_LOGW
    ESP_LOGW("latter_rpc", "Blocked area_action PIN dispatch: session key unavailable or invalid PIN");
#endif
    return;
  }
  latter_rpc::emit(nullptr, "area_action", {
    {"entity_id", entity_id},
    {"action", action},
    {"level", lvl_str},
    {"area_id", eff_area},
    {"code", wrapped},
  });
  latter_rpc::secure_zero_string(wrapped);
}

void emit_alarm_action_impl(std::string_view action, std::string_view code) {
  if (code.empty()) {
    latter_rpc::emit(nullptr, "area_action", {
      {"entity_id", "home_hub.alarm"},
      {"action", action},
    });
    return;
  }
  std::string wrapped = latter_rpc::wrap_pin_code("home_hub.alarm", action, code);
  if (wrapped.empty()) {
#ifdef ESP_LOGW
    ESP_LOGW("latter_rpc", "Blocked alarm_action PIN dispatch: session key unavailable or invalid PIN");
#endif
    return;
  }
  latter_rpc::emit(nullptr, "area_action", {
    {"entity_id", "home_hub.alarm"},
    {"action", action},
    {"code", wrapped},
  });
  latter_rpc::secure_zero_string(wrapped);
}

// 8. set_active_area
void emit_set_active_area_impl(std::string_view area_id) {
  latter_rpc::emit(nullptr, "set_active_area", {
    {"area_id", area_id},
  });
}

// 9. remote_action
void emit_remote_action_impl(int slot_1based,
                             std::string_view action,
                             std::string_view command,
                             float hold_secs,
                             int volume_level,
                             std::string_view text) {
  const std::string slot_str = std::to_string(std::max(1, slot_1based));
  char hold_buf[16]{};
  const bool has_hold = (hold_secs > 0.0f);
  if (has_hold) {
    std::snprintf(hold_buf, sizeof(hold_buf), "%.2f", static_cast<double>(hold_secs));
  }
  const bool has_vol = (volume_level >= 0);
  const std::string vol_str =
      has_vol ? std::to_string(std::clamp(volume_level, 0, 100)) : std::string{};
  latter_rpc::emit(nullptr, "remote_action", {
    {"slot", slot_str},
    {"action", action},
    {"command", command},
    {"hold_secs", hold_buf, has_hold},
    {"volume_level", vol_str, has_vol},
    {"text", text, !text.empty()},
  });
}

// 10. calendar_fetch (windowed events)
int emit_calendar_fetch_window_impl(std::string_view start_date,
                                    std::string_view end_date,
                                    int days) {
  const int req_id = latter_rpc::issue_req_id(latter_rpc::SlotChannel::CALENDAR);
  const std::string req_str = std::to_string(req_id);
  const std::string days_str = std::to_string(std::max(1, days));
  latter_rpc::emit(nullptr, "calendar_fetch", {
    {"req_id", req_str},
    {"start_date", start_date},
    {"end_date", end_date},
    {"days", days_str},
  });
  return req_id;
}

// 11. calendar_create_event
void emit_calendar_create_event_impl(std::string_view calendar_entity,
                                     std::string_view summary,
                                     bool all_day,
                                     std::string_view start_val,
                                     std::string_view end_val,
                                     std::string_view location,
                                     std::string_view rrule) {
  if (all_day) {
    latter_rpc::emit(nullptr, "calendar_create_event", {
      {"calendar_entity", calendar_entity},
      {"summary", summary},
      {"all_day", "1"},
      {"start_date", start_val},
      {"end_date", end_val},
      {"location", location},
      {"rrule", rrule},
    });
  } else {
    latter_rpc::emit(nullptr, "calendar_create_event", {
      {"calendar_entity", calendar_entity},
      {"summary", summary},
      {"all_day", "0"},
      {"start_date_time", start_val},
      {"end_date_time", end_val},
      {"location", location},
      {"rrule", rrule},
    });
  }
}

// 11b. calendar_delete_event
void emit_calendar_delete_event_impl(std::string_view calendar_entity,
                                     std::string_view uid,
                                     std::string_view recurrence_id) {
  latter_rpc::emit(nullptr, "calendar_delete_event", {
    {"calendar_entity", calendar_entity},
    {"uid", uid},
    {"recurrence_id", recurrence_id},
  });
}

// 12. intercom_broadcast
void emit_intercom_broadcast_impl(std::string_view message) {
  latter_rpc::emit(nullptr, "intercom_broadcast", {
    {"message", message},
  });
}

// 13. doorbell_intercom
void emit_doorbell_intercom_impl(std::string_view action,
                                 std::string_view camera_entity,
                                 int camera_index,
                                 std::string_view message,
                                 std::string_view noise_reduction,
                                 bool resume_listen) {
  const std::string idx_str = std::to_string(std::max(0, camera_index));
  latter_rpc::emit(nullptr, "doorbell_intercom", {
    {"action", action},
    {"camera_entity", camera_entity},
    {"camera_index", idx_str},
    {"message", message},
    {"noise_reduction", noise_reduction},
    {"resume_listen", "true", resume_listen},
  });
}

// 14. save_custom_color
void emit_save_custom_color_impl(std::string_view hex_color, uint32_t client_seq) {
  const std::string boot_str = std::to_string(device_boot_id());
  const std::string cseq_str = std::to_string(client_seq);
  latter_rpc::emit(nullptr, "save_custom_color", {
    {"boot_id", boot_str},
    {"client_seq", cseq_str},
    {"hex_color", hex_color},
  });
}

void emit_save_custom_color_rgb_impl(uint32_t rgb24, uint32_t client_seq) {
  char buf[12];
  std::snprintf(buf, sizeof(buf), "#%06lX", static_cast<unsigned long>(rgb24 & 0xFFFFFFUL));
  emit_save_custom_color_impl(buf, client_seq);
}

bool record_local_custom_color_save_impl(uint32_t rgb24, uint32_t now_ms, uint32_t &out_effects) {
  auto &p = persisted_prefs();
  const uint32_t clamped_rgb = rgb24 & 0xFFFFFFUL;
  if (p.custom_theme_rgb == clamped_rgb && p.accent_color == 4U) {
    out_effects = kPrefEffectNone;
    return false;
  }
  p.custom_theme_rgb = clamped_rgb;
  p.accent_color = 4U;  // Custom
  const PrefMask mask =
      pref_key_bit(PrefKey::ACCENT_COLOR) | pref_key_bit(PrefKey::THEME_COLOR_HEX);
  const uint32_t seq = stamp_local_pref_dirty(mask, p, device_prefs_state());
  out_effects = kPrefEffectThemePreset | kPrefEffectRedraw;
  schedule_persisted_prefs_save(now_ms);
  if (link_state().ha_connected) {
    const PrefMask sibling_dirty = p.dirty_mask & ~mask;
    if (!sibling_dirty.empty()) {
      const std::string changes = encode_prefs_mask(p.dirty_mask, p);
      emit_set_device_prefs_impl(p.prefs_seq, changes, seq);
    }
    emit_save_custom_color_rgb_impl(p.custom_theme_rgb, seq);
  }
  return true;
}

// 15. shortcut_action (App Dock & Pinned App entity actions)
void emit_shortcut_action_impl(std::string_view entity_id,
                               std::string_view action,
                               std::string_view code) {
  if (code.empty()) {
    latter_rpc::emit(nullptr, "shortcut_action", {
      {"entity_id", entity_id},
      {"action", action},
      {"code", ""},
    });
    return;
  }
  std::string wrapped = latter_rpc::wrap_pin_code(entity_id, action, code);
  if (wrapped.empty()) {
#ifdef ESP_LOGW
    ESP_LOGW("latter_rpc", "Blocked shortcut_action PIN dispatch: session key unavailable or invalid PIN");
#endif
    return;
  }
  latter_rpc::emit(nullptr, "shortcut_action", {
    {"entity_id", entity_id},
    {"action", action},
    {"code", wrapped},
  });
  latter_rpc::secure_zero_string(wrapped);
}

// 15b. verify_settings_pin (Settings PIN unlock round-trip)
bool emit_verify_settings_pin_impl(std::string_view code) {
  if (!link_state().ha_connected || code.empty()) return false;
  std::string wrapped = latter_rpc::wrap_pin_code("system.settings", "unlock", code);
  if (wrapped.empty()) {
#ifdef ESP_LOGW
    ESP_LOGW("latter_rpc", "Blocked verify_settings_pin dispatch: session key unavailable or invalid PIN");
#endif
    return false;
  }
  latter_rpc::emit(nullptr, "verify_settings_pin", {
    {"code", wrapped},
  });
  latter_rpc::secure_zero_string(wrapped);
  return true;
}

// 16. set_device_prefs (outbound local touchscreen preference edits)
void emit_set_device_prefs_impl(uint32_t base_seq, std::string_view changes, uint32_t client_seq) {
  if (changes.empty()) return;
  const std::string boot_str = std::to_string(device_boot_id());
  const std::string cseq_str = std::to_string(client_seq);
  const std::string seq_str = std::to_string(base_seq);
  latter_rpc::emit(nullptr, "set_device_prefs", {
    {"boot_id", boot_str},
    {"client_seq", cseq_str},
    {"base_seq", seq_str},
    {"changes", changes},
  });
}

bool record_local_pref_edit_impl(PrefKey key,
                                 std::string_view val,
                                 uint32_t now_ms,
                                 uint32_t &out_effects) {
  out_effects = 0;
  auto &p = persisted_prefs();
  PrefMask changed_mask{};
  if (!set_pref_by_key_str(p, key, val, changed_mask, out_effects)) {
    return false;
  }
  const uint32_t seq = stamp_local_pref_dirty(changed_mask, p, device_prefs_state());
  schedule_persisted_prefs_save(now_ms);
  if (link_state().ha_connected) {
    const std::string changes = encode_prefs_mask(p.dirty_mask, p);
    emit_set_device_prefs_impl(p.prefs_seq, changes, seq);
  }
  return true;
}

// 17. timer_alarm_state (event-driven timer, alarm & stopwatch transition sync to Tier 2 HA entities)
void emit_timer_alarm_state_impl(bool timer_running,
                                 bool timer_paused,
                                 int remaining_sec,
                                 bool ringing,
                                 bool stopwatch_running,
                                 bool stopwatch_paused,
                                 int stopwatch_elapsed_sec) {
  const std::string rem_str = std::to_string(std::max(0, remaining_sec));
  const std::string sw_el_str = std::to_string(std::max(0, stopwatch_elapsed_sec));
  latter_rpc::emit(nullptr, "timer_alarm_state", {
    {"timer_running", timer_running ? "1" : "0"},
    {"timer_paused", timer_paused ? "1" : "0"},
    {"remaining_sec", rem_str},
    {"ringing", ringing ? "1" : "0"},
    {"stopwatch_running", stopwatch_running ? "1" : "0"},
    {"stopwatch_paused", stopwatch_paused ? "1" : "0"},
    {"stopwatch_elapsed_sec", sw_el_str},
  });
}

// 17b. timer_action (two-way Home Assistant timer_list synchronization)
void emit_timer_action_impl(std::string_view action,
                            int slot,
                            std::string_view timer_id,
                            int duration_sec,
                            int delta_sec,
                            std::string_view name) {
  if (!link_state().ha_connected || action.empty()) return;
  const std::string slot_str = std::to_string(std::clamp(slot, 0, kMaxTimers - 1));
  const std::string dur_str = std::to_string(std::max(0, duration_sec));
  const std::string delta_str = std::to_string(delta_sec);
  latter_rpc::emit(nullptr, "timer_action", {
    {"action", action},
    {"slot", slot_str},
    {"timer_id", timer_id},
    {"duration_sec", dur_str},
    {"delta_sec", delta_str},
    {"name", name},
  });
}

bool check_and_emit_timer_alarm_state_impl(uint32_t now_ms, bool force_if_active, bool force_emit) {
  const auto &rs = runtime_state();
  const bool sc_active = rs.showcase.active;
  const bool hide_slot0 = sc_active && rs.showcase.timer_owned;
  const bool hide_sw = sc_active && rs.showcase.stopwatch_owned;

  bool cur_run = false;
  bool cur_pau = false;
  int cur_rem = 0;
  if (!hide_slot0) {
    cur_run = rs.timers.running;
    cur_pau = !cur_run && rs.timers.paused;
    cur_rem = (cur_run || cur_pau) ? std::max(0, rs.timers.remaining_sec) : 0;
  } else {
    int min_run_rem = 0;
    int min_pau_rem = 0;
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    for (int i = 1; i < t_cnt; ++i) {
      const auto &sl = rs.timers.slots[i];
      if (sl.running) {
        const int r = std::max(0, sl.remaining_sec);
        if (!cur_run || r < min_run_rem) min_run_rem = r;
        cur_run = true;
      } else if (sl.paused) {
        const int r = std::max(0, sl.remaining_sec);
        if (!cur_pau || r < min_pau_rem) min_pau_rem = r;
        cur_pau = true;
      }
    }
    if (cur_run) {
      cur_pau = false;
      cur_rem = min_run_rem;
    } else if (cur_pau) {
      cur_rem = min_pau_rem;
    }
  }
  const bool cur_ring = (rs.alarms.ringing || rs.timers.ringing);
  const bool cur_sw_run = !hide_sw && rs.stopwatch.running;
  const bool cur_sw_pau = !hide_sw && !cur_sw_run && (rs.stopwatch.elapsed_ms > 0U);
  const uint32_t raw_sw_ms =
      cur_sw_run
          ? ((now_ms >= rs.stopwatch.start_time_ms) ? (now_ms - rs.stopwatch.start_time_ms)
                                                    : rs.stopwatch.elapsed_ms)
          : rs.stopwatch.elapsed_ms;
  const int cur_sw_sec = (cur_sw_run || cur_sw_pau) ? std::max(0, static_cast<int>(raw_sw_ms / 1000U)) : 0;

  auto &tr = timer_alarm_sync_tracker();
  const bool any_active = (cur_run || cur_pau || cur_ring || cur_sw_run || cur_sw_pau);
  bool should_emit = false;
  if (force_emit || tr.pending_sync) {
    should_emit = true;
  } else if (force_if_active && any_active) {
    should_emit = true;
  } else if (!tr.inited) {
    if (!any_active && link_state().ha_rpc_ready()) {
      tr.inited = true;
    }
    should_emit = any_active;
  } else if (cur_run != tr.running || cur_pau != tr.paused || cur_ring != tr.ringing ||
             cur_sw_run != tr.sw_running || cur_sw_pau != tr.sw_paused) {
    should_emit = true;
  } else {
    const int elapsed_s = static_cast<int>((now_ms - tr.last_emitted_ms) / 1000U);
    if (cur_run) {
      const int expected_rem = std::max(0, tr.last_emitted_rem - elapsed_s);
      if (std::abs(cur_rem - expected_rem) > 3) {
        should_emit = true;
      }
    } else if (cur_pau && cur_rem != tr.last_emitted_rem) {
      should_emit = true;
    }
    if (!should_emit) {
      if (cur_sw_run) {
        const int expected_sw = tr.last_emitted_sw_sec + elapsed_s;
        if (std::abs(cur_sw_sec - expected_sw) > 3) {
          should_emit = true;
        }
      } else if (cur_sw_sec != tr.last_emitted_sw_sec) {
        should_emit = true;
      }
    }
  }

  if (!should_emit) return false;
  if (!link_state().ha_rpc_ready()) {
    tr.pending_sync = true;
    return false;
  }
  tr.inited = true;
  tr.pending_sync = false;
  tr.running = cur_run;
  tr.paused = cur_pau;
  tr.ringing = cur_ring;
  tr.last_emitted_rem = cur_rem;
  tr.sw_running = cur_sw_run;
  tr.sw_paused = cur_sw_pau;
  tr.last_emitted_sw_sec = cur_sw_sec;
  tr.last_emitted_ms = now_ms;
  emit_timer_alarm_state_impl(cur_run, cur_pau, cur_rem, cur_ring,
                              cur_sw_run, cur_sw_pau, cur_sw_sec);
  return true;
}

void sync_local_pref_key_edit_impl(PrefKey key) {
  auto &p = persisted_prefs();
  const PrefMask bit = pref_key_bit(key);
  const uint32_t seq = stamp_local_pref_dirty(bit, p, device_prefs_state());
  schedule_persisted_prefs_save(hal_millis_now());
  if (link_state().ha_connected) {
    const std::string changes = encode_prefs_mask(p.dirty_mask, p);
    emit_set_device_prefs_impl(p.prefs_seq, changes, seq);
  }
}

DeviceCommandEffects handle_device_cmd_dismiss_ringing_impl(uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  const bool was_any = (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active);
  if (rs.alarms.ringing) {
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    if (rs.alarms.ringing_idx >= 1 && rs.alarms.ringing_idx <= a_cnt) {
      auto &ap = prefs.alarms[rs.alarms.ringing_idx - 1];
      if (ap.recurrence == 3) {
        ap.enabled = false;
        sync_local_pref_key_edit_impl(PrefKey::ALARMS_SUMMARY);
      }
    }
    rs.alarms.snooze_until = 0;
    rs.alarms.snoozed_alarm_slot = 0;
  } else if (rs.alarms.snooze_until != 0U) {
    rs.alarms.snooze_until = 0;
    rs.alarms.snoozed_alarm_slot = 0;
  }
  if (rs.timers.ringing) {
    rs.timers.va_timer_name.clear();
    sync_multi_timer_state();
  }
  (void)timer_alarm_controller().dismiss_ringing();
  rs.nav.ui_dirty_full = true;
  (void)check_and_emit_timer_alarm_state_impl(now_ms, false, /*force_emit=*/true);
  return DeviceCommandEffects{was_any, was_any, true, true};
}

DeviceCommandEffects handle_device_cmd_cancel_timer_impl(uint32_t now_ms) {
  auto &rs = runtime_state();
  auto *slots = timer_slots();
  const bool was_ringing = rs.timers.ringing;
  rs.timers.ringing = false;
  if (was_ringing && !rs.alarms.ringing && !rs.alarms.find_my_active) {
    (void)timer_alarm_controller().dismiss_ringing();
  }
  for (int i = 0; i < kMaxTimers; ++i) {
    if (!slots[i].id.empty()) {
      timer_alarm_controller().note_cancelled_va_id(slots[i].id);
    }
    slots[i].id.clear();
    slots[i].running = false;
    slots[i].paused = false;
    slots[i].remaining_sec = slots[i].duration_sec;
    slots[i].target_ms = 0;
    slots[i].pending_ha_adopt = false;
    slots[i].pending_adopt_ms = 0;
    slots[i].last_local_edit_ms = 0;
  }
  rs.timers.va_timer_name.clear();
  sync_multi_timer_state();
  if (rs.nav.home_subpage == 2 && !rs.timers.running && !rs.stopwatch.running) {
    rs.nav.home_subpage = 0;
  }
  rs.nav.ui_dirty_full = true;
  (void)check_and_emit_timer_alarm_state_impl(now_ms, false, /*force_emit=*/true);
  return DeviceCommandEffects{was_ringing, was_ringing, true, true};
}

DeviceCommandEffects handle_device_cmd_reset_stopwatch_impl(uint32_t now_ms) {
  auto &rs = runtime_state();
  rs.stopwatch.reset();
  if (rs.nav.home_subpage == 2 && !rs.timers.running && !rs.stopwatch.running) {
    rs.nav.home_subpage = 0;
  }
  rs.nav.ui_dirty_full = true;
  (void)check_and_emit_timer_alarm_state_impl(now_ms, false, /*force_emit=*/true);
  return DeviceCommandEffects{false, false, true, true};
}

}  // namespace detail

}  // namespace latter_core
