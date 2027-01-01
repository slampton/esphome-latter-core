#pragma once

// ==============================================================================
// Latter Core: Complete DeviceRuntimeState POD Umbrella & Controller APIs
// (include/state/device_runtime_state.h)
// ==============================================================================
// Thread affinity: main-loop only. DeviceRuntimeState, runtime_state(), and all
// core controllers (ProtoDomainReducer, TimerAlarmController,
// CameraSupervisorController, evaluate_power_supervisor_1s) execute exclusively
// on the main ESPHome loop() / API / script thread without locks. Cross-thread
// ISR/worker-task communication goes through dedicated lock-free atomic bridges
// (hal_touch.h, hal_video_stream.h, audio_router.h, hal_link_report.h).
// ==============================================================================

#include "state/state_common.h"
#include "state/state_tile_grid.h"
#include "state/state_prefs.h"
#include "state/state_shortcuts.h"
#include "state/state_nav.h"
#include "state/state_media.h"
#include "state/state_areas.h"
#include "state/state_weather_cal.h"
#include "state/state_time_alarms.h"
#include "state/state_alerts_intercom.h"
#if __has_include("hal_display_lifecycle.h")
#include "hal/hal_drivers.h"
#include "hal_display_lifecycle.h"
#include "latter_prof.h"
#include "latter_runtime_iface.h"
#else
#include "../hal/hal_drivers.h"
#include "../hal_display_lifecycle.h"
#include "../latter_prof.h"
#include "../latter_runtime_iface.h"
#endif

#include <cmath>

namespace latter_core {

struct AudioHwSnapshot;

struct DeviceRuntimeState {
  static constexpr size_t kSlotChannelCount = static_cast<size_t>(latter_rpc::SlotChannel::COUNT);
  static constexpr size_t kActiveBrowseSlotChannels = 3U;  // MUSIC, AREA_LIST, AREA_ENTITIES (CALENDAR uses CalendarWindowStore)
  static constexpr size_t kListSlotsPerPage = static_cast<size_t>(LATTER_SLOT_COUNT);
  static constexpr size_t kCardSlotsPerPage = static_cast<size_t>(effective_card_slot_count());
  static constexpr size_t kSlotsPerPage =
      (kListSlotsPerPage > kCardSlotsPerPage) ? kListSlotsPerPage : kCardSlotsPerPage;

  BrowseSlotItem slots[kActiveBrowseSlotChannels][kSlotsPerPage]{};
  int slot_page[kSlotChannelCount] = {1, 1, 1, 1};
  int slot_total_pages[kSlotChannelCount] = {1, 1, 1, 1};
  int slot_last_push_seq[kSlotChannelCount] = {0, 0, 0, 0};
  uint32_t slot_rev[kSlotChannelCount] = {0U, 0U, 0U, 0U};
  uint32_t last_music_page_req_ms = 0;

  AlertBannerState alert{};
  TimerRuntimeState timers{};
  StopwatchRuntimeState stopwatch{};
  AlarmRuntimeState alarms{};
  VoiceSessionState voice{};
  NavRuntimeState nav{};
  MusicRuntimeState music{};
  AreaRuntimeState area{};
  RemoteRuntimeState remote{};
  CalendarUiState cal{};
  IntercomRuntimeState intercom{};
  CamerasRuntimeState cameras{};
  HelloSyncState hello_sync{};
  ShowcaseState showcase{};

  // Live hardware telemetry & optional third-party custom backlight callback
  // (populated by board HALs & LatterRuntime; safe defaults for mains-only, IMU-less, and host builds).
  bool hw_usb_connected = true;
  bool hw_batt_charging = false;
  bool hw_pickup_detected = false;
  float hw_batt_level = NAN;
  float hw_batt_voltage = NAN;
  float hw_accel_x = 0.0f;
  float hw_accel_y = 0.0f;
  float hw_accel_z = 1.0f;
  float hw_imu_roll = 0.0f;
  float hw_imu_pitch = 0.0f;
  float hw_imu_temp = 30.0f;
  float hw_motion_mag = 0.0f;
  void (*hw_set_backlight_level)(uint8_t pct) = nullptr;

  DeviceRuntimeState() {
    for (size_t i = 0; i < kSlotsPerPage; ++i) {
      slots[static_cast<size_t>(latter_rpc::SlotChannel::MUSIC)][i].type = "player";
    }
    slots[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)][0].name = "Tap Header for Areas";
    slots[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)][0].type = "text";
  }

  static constexpr size_t slot_storage_index(latter_rpc::SlotChannel ch) noexcept {
    const size_t idx = static_cast<size_t>(ch);
    return (idx < kActiveBrowseSlotChannels) ? idx : 0U;
  }

  BrowseSlotItem *slots_for(latter_rpc::SlotChannel ch) {
    return slots[slot_storage_index(ch)];
  }
  const BrowseSlotItem *slots_for(latter_rpc::SlotChannel ch) const {
    return slots[slot_storage_index(ch)];
  }
  BrowseSlotItem *music_slots() { return slots_for(latter_rpc::SlotChannel::MUSIC); }
  const BrowseSlotItem *music_slots() const { return slots_for(latter_rpc::SlotChannel::MUSIC); }
  BrowseSlotItem *area_list_slots() { return slots_for(latter_rpc::SlotChannel::AREA_LIST); }
  const BrowseSlotItem *area_list_slots() const { return slots_for(latter_rpc::SlotChannel::AREA_LIST); }
  BrowseSlotItem *area_entity_slots() { return slots_for(latter_rpc::SlotChannel::AREA_ENTITIES); }
  const BrowseSlotItem *area_entity_slots() const { return slots_for(latter_rpc::SlotChannel::AREA_ENTITIES); }

  int &slot_page_for(latter_rpc::SlotChannel ch) { return slot_page[static_cast<size_t>(ch)]; }
  int slot_page_for(latter_rpc::SlotChannel ch) const { return slot_page[static_cast<size_t>(ch)]; }
  int &slot_total_pages_for(latter_rpc::SlotChannel ch) { return slot_total_pages[static_cast<size_t>(ch)]; }
  int slot_total_pages_for(latter_rpc::SlotChannel ch) const { return slot_total_pages[static_cast<size_t>(ch)]; }
  uint32_t &slot_rev_for(latter_rpc::SlotChannel ch) noexcept { return slot_rev[static_cast<size_t>(ch)]; }
  uint32_t slot_rev_for(latter_rpc::SlotChannel ch) const noexcept { return slot_rev[static_cast<size_t>(ch)]; }
};

extern DeviceRuntimeState g_runtime_state;

inline DeviceRuntimeState &runtime_state() noexcept {
  return g_runtime_state;
}

inline MultiTimerSlot *timer_slots() {
  return runtime_state().timers.slots;
}

inline std::string format_timer_header_upper(int slot_idx) {
  if (slot_idx < 0 || slot_idx >= kMaxTimers) return "TIMER";
  const auto &s = timer_slots()[slot_idx];
  if (!s.name.empty()) {
    std::string up = s.name;
    for (char &c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return up;
  }
  char buf[20];
  std::snprintf(buf, sizeof(buf), "TIMER %d", slot_idx + 1);
  return std::string(buf);
}


void sync_multi_timer_globals(bool &out_any_running, bool &out_any_paused,
                              int &out_min_rem_sec, int &out_active_dur_sec,
                              uint32_t &out_min_target_ms, int view_slot = -1);

inline void sync_multi_timer_state(int view_slot = -1, TimerRuntimeState &ts = runtime_state().timers) {
  sync_multi_timer_globals(ts.running, ts.paused, ts.remaining_sec, ts.duration_sec, ts.target_ms,
                           view_slot >= 0 ? view_slot : ts.view_slot);
}


int upsert_voice_timer_slot(const std::string &id_str, const std::string &name_str,
                            int total_sec, int left_sec, bool is_act, uint32_t now_ms);

inline ShortcutConfirmState &shortcut_confirm_state() {
  return runtime_state().nav.shortcut_confirm;
}

inline bool &ui_dirty_full() noexcept {
  return runtime_state().nav.ui_dirty_full;
}

inline void invalidate_published_display_state(DeviceRuntimeState &rs = runtime_state()) noexcept {
  rs.nav.last_pub_display_power_state = -1;
  rs.nav.last_pub_display_bri_pct = -1;
  rs.nav.last_pub_remote_active = -1;
}

inline void reset_transient_display_ui_state(DeviceRuntimeState &rs = runtime_state()) noexcept {
  rs.nav.clear_quick_actions();
  rs.cameras.quick_reply_open = false;
  rs.nav.settings_pin_unlocked = false;
  rs.nav.pending_settings_route = RouteId::NONE;
  rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
  const auto &prefs = persisted_prefs();
  if (rs.nav.gui_page == PageId::SYSTEM &&
      prefs.settings_access_policy_enum() != SettingsAccessPolicy::Open) {
    rs.nav.system_menu_mode = 0;  // SystemMenuMode::DASHBOARD
    int next_page = resolve_start_screen_page(prefs);
    if (next_page == PageId::SYSTEM) {
      next_page = prefs.home_screen_enabled ? PageId::HOME : PageId::TIME;
    }
    rs.nav.gui_page = next_page;
    rs.nav.home_subpage = 0;
    rs.nav.ui_dirty_full = true;
  }
}


inline void reset_ephemeral_action_seq_guards(DeviceRuntimeState &rt = runtime_state()) {
  rt.alert.last_seen_alert_id = -1;
  rt.music.lyrics.clear_staging();
  rt.music.lyrics.last_applied_push_seq = 0;
  if (has_calendar_window_store()) {
    calendar_window_store().clear_staging();
    calendar_window_store().last_applied_push_seq = 0;
  }
  for (int &seq : rt.slot_last_push_seq) {
    seq = 0;
  }
}


inline void reset_all_proto_rev_guards() {
  auto &ac = area_ctx_state();
  ac.telemetry_epoch = 0;
  ac.telemetry_rev = 0;
  ac.media_epoch = 0;
  ac.media_rev = 0;
  ac.config_epoch = 0;
  ac.config_rev = 0;
  auto &hh = home_hub_state();
  hh.catalog_epoch = 0;
  hh.catalog_rev = 0;
  hh.live_epoch = 0;
  hh.live_rev = 0;
  hh.clear_catalog_staging();
  auto &cs = cameras_state();
  cs.catalog_epoch = 0;
  cs.catalog_rev = 0;
  cs.clear_catalog_staging();
  auto &ic = intercom_call_state();
  ic.epoch = 0;
  ic.rev = 0;
  auto &ip = intercom_peers_state();
  ip.epoch = 0;
  ip.rev = 0;
  media_state().epoch = 0;
  media_state().rev = 0;
  auto &rem = remote_state();
  rem.catalog_epoch = 0;
  rem.catalog_rev = 0;
  rem.live_epoch = 0;
  rem.live_rev = 0;
  rem.clear_catalog_staging();
  weather_state().epoch = 0;
  weather_state().rev = 0;
  calendar_state().epoch = 0;
  calendar_state().rev = 0;
  device_prefs_state().epoch = 0;
  device_prefs_state().rev = 0;
  shortcuts_state().epoch = 0;
  shortcuts_state().rev = 0;
  shortcuts_state().staging_epoch = 0;
  shortcuts_state().staging_rev = 0;
  shortcuts_state().staging_chunk_count = 0;
  shortcuts_state().staging_next_chunk = 0;
  shortcuts_state().staging_pinned_total = 0;
  shortcuts_state().staging_dock_items.clear();
  shortcuts_state().staging_pinned_items.clear();
  shortcuts_state().staged_pinned_page_titles.clear();
  reset_ephemeral_action_seq_guards();
  proto_mismatch_warn_count() = 0;
  proto_truncated_records() = 0;
}


bool apply_calendar_view_action(int req_id,
                                int push_seq,
                                int chunk_index,
                                int chunk_count,
                                std::string_view window_start,
                                std::string_view window_end,
                                std::string_view events,
                                CalendarWindowStore &store = calendar_window_store(),
                                DeviceRuntimeState &rs = runtime_state());

inline bool cal_dictation_active(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return rs.cal.dictation_field != 0U;
}

inline void start_calendar_dictation(uint8_t field,
                                     uint32_t now_ms,
                                     DeviceRuntimeState &rs = runtime_state()) {
  rs.cal.dictation_field = field;
  rs.cal.feedback_text = "Listening — speak now...";
  rs.cal.feedback_ms = now_ms;
}

inline bool finish_calendar_dictation(std::string_view stt_text,
                                      uint32_t now_ms,
                                      DeviceRuntimeState &rs = runtime_state()) {
  const uint8_t field = rs.cal.dictation_field;
  rs.cal.dictation_field = 0U;
  std::string_view sv = trim_ascii_ws(stt_text);
  while (sv.size() > 1U && (sv.back() == '.' || sv.back() == '!' || sv.back() == '?')) {
    sv.remove_suffix(1);
    sv = trim_ascii_ws(sv);
  }
  if (sv.empty() || field == 0U) {
    rs.cal.feedback_text = "Didn't catch that";
    rs.cal.feedback_ms = now_ms;
    return false;
  }
  std::string cleaned(utf8_safe_prefix(sv, (field == 1U) ? 56U : 64U));
  if (!cleaned.empty() && std::islower(static_cast<unsigned char>(cleaned[0]))) {
    cleaned[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cleaned[0])));
  }
  if (field == 1U) {
    rs.cal.draft_title = std::move(cleaned);
  } else if (field == 2U) {
    rs.cal.draft_location = std::move(cleaned);
  }
  rs.cal.feedback_text = "Captured";
  rs.cal.feedback_ms = now_ms;
  return true;
}

inline void cancel_calendar_dictation(const char *msg,
                                      uint32_t now_ms,
                                      DeviceRuntimeState &rs = runtime_state()) {
  rs.cal.dictation_field = 0U;
  rs.cal.feedback_text = (msg != nullptr) ? msg : "";
  rs.cal.feedback_ms = now_ms;
}

inline bool broadcast_dictation_active(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return rs.intercom.broadcast_dictation_active;
}

inline void start_broadcast_dictation(uint32_t now_ms,
                                      DeviceRuntimeState &rs = runtime_state()) {
  rs.intercom.broadcast_dictation_active = true;
  rs.intercom.broadcast_feedback = "Listening...";
  rs.intercom.broadcast_feedback_ms = now_ms;
}

inline bool finish_broadcast_dictation(std::string_view stt_text,
                                       uint32_t now_ms,
                                       DeviceRuntimeState &rs = runtime_state()) {
  rs.intercom.broadcast_dictation_active = false;
  std::string_view sv = trim_ascii_ws(stt_text);
  if (sv.empty()) {
    rs.intercom.broadcast_feedback = "Didn't catch that";
    rs.intercom.broadcast_feedback_ms = now_ms;
    return false;
  }
  std::string cleaned(utf8_safe_prefix(sv, 160U));
  if (!cleaned.empty() && std::islower(static_cast<unsigned char>(cleaned[0]))) {
    cleaned[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cleaned[0])));
  }
  rs.intercom.broadcast_message = std::move(cleaned);
  rs.intercom.broadcast_feedback = "Broadcast sent";
  rs.intercom.broadcast_feedback_ms = now_ms;
  return true;
}

inline void cancel_broadcast_dictation(const char *msg,
                                       uint32_t now_ms,
                                       DeviceRuntimeState &rs = runtime_state()) {
  rs.intercom.broadcast_dictation_active = false;
  if (msg != nullptr && msg[0] != '\0') {
    rs.intercom.broadcast_feedback = msg;
    rs.intercom.broadcast_feedback_ms = now_ms;
  }
}

inline bool remote_has_mic_slot(const DeviceRuntimeState & = runtime_state()) noexcept {
  return (remote_state().remote_caps & kRemCapTextInput) != 0U;
}

inline int remote_mode_bar_count(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return remote_has_mic_slot(rs) ? 4 : 3;
}

inline int remote_vol_slot_index(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return remote_has_mic_slot(rs) ? 3 : 2;
}

inline bool remote_dictation_active(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return rs.remote.dictation_active;
}

inline void start_remote_dictation(uint32_t now_ms,
                                   DeviceRuntimeState &rs = runtime_state()) {
  rs.remote.dictation_active = true;
  rs.remote.dictation_text.clear();
  rs.remote.action_feedback = "Listening...";
  rs.remote.feedback_timer = now_ms;
}

inline bool finish_remote_dictation(std::string_view stt_text,
                                    uint32_t now_ms,
                                    DeviceRuntimeState &rs = runtime_state()) {
  rs.remote.dictation_active = false;
  std::string_view sv = trim_ascii_ws(stt_text);
  while (!sv.empty()) {
    const char last = sv.back();
    if (last == '.' || last == ',' || last == '!' || last == '?' ||
        last == ' ' || last == '\t' || last == '\r' || last == '\n') {
      sv.remove_suffix(1U);
    } else {
      break;
    }
  }
  sv = trim_ascii_ws(sv);
  if (sv.empty()) {
    rs.remote.dictation_text.clear();
    rs.remote.action_feedback = "Didn't catch that";
    rs.remote.feedback_timer = now_ms;
    return false;
  }
  rs.remote.dictation_text = std::string(utf8_safe_prefix(sv, 120U));
  rs.remote.action_feedback = "Sent: " + rs.remote.dictation_text;
  rs.remote.feedback_timer = now_ms;
  return true;
}

inline void cancel_remote_dictation(const char *msg,
                                    uint32_t now_ms,
                                    DeviceRuntimeState &rs = runtime_state()) {
  rs.remote.dictation_active = false;
  rs.remote.dictation_text.clear();
  if (msg != nullptr && msg[0] != '\0') {
    rs.remote.action_feedback = msg;
    rs.remote.feedback_timer = now_ms;
  }
}


size_t parse_proto_slots_payload(std::string_view slots_blob, BrowseSlotItem *out_slots, size_t max_slots);
bool parse_proto_icon_pack_payload(std::string_view payload, uint32_t *out_installed = nullptr);

template <typename StrT, typename = decltype(std::declval<const StrT &>().c_str())>
inline size_t parse_proto_slots_payload(const StrT &slots_blob, BrowseSlotItem *out_slots, size_t max_slots) {
  return parse_proto_slots_payload(std::string_view(slots_blob.c_str(), slots_blob.size()), out_slots, max_slots);
}

bool apply_music_lyrics_action(int req_id,
                               int push_seq,
                               int chunk_index,
                               int chunk_count,
                               std::string_view track_key,
                               bool synced,
                               std::string_view lines_blob,
                               MusicLyricsState &st = runtime_state().music.lyrics);

bool apply_slots_action(int req_id,
                        int push_seq,
                        std::string_view area_id,
                        std::string_view mode,
                        int page,
                        int total_pages,
                        std::string_view slots_blob,
                        uint32_t now_ms = 0,
                        bool force_area_entities = false,
                        DeviceRuntimeState &rt = runtime_state(),
                        bool *out_changed = nullptr);

// Canonical notification/alert banner enqueue & activation helper (bounded 8-slot priority queue).
inline bool trigger_alert_banner(std::string_view title, std::string_view message,
                                 std::string_view priority, int duration_s,
                                 std::string_view camera_url, int alert_id,
                                 uint32_t now_ms, bool seed_only_if_unseen = false,
                                 AlertBannerState &ab = runtime_state().alert,
                                 std::string_view camera_entity = "",
                                 bool chime = true,
                                 bool *out_activated = nullptr) {
  if (out_activated != nullptr) *out_activated = false;
  bool is_live_update = false;
  if (alert_id > 0) {
    if (ab.active && ab.active_alert_id == alert_id) {
      is_live_update = true;
    } else {
      for (const auto &q : ab.queue) {
        if (q.alert_id == alert_id) {
          is_live_update = true;
          break;
        }
      }
    }
  }
  if (seed_only_if_unseen) {
    if (alert_id < 0) return false;
    if (ab.last_seen_alert_id < 0) {
      ab.last_seen_alert_id = alert_id;
      return false;
    }
    if (!is_live_update && alert_id <= ab.last_seen_alert_id) return false;
    if (alert_id > ab.last_seen_alert_id) ab.last_seen_alert_id = alert_id;
  } else {
    if (!is_live_update && alert_id > 0 && alert_id <= ab.last_seen_alert_id) return false;
    if (alert_id > ab.last_seen_alert_id) ab.last_seen_alert_id = alert_id;
  }

  AlertQueueEntry entry{};
  entry.alert_id = alert_id;
  entry.title = title.empty() ? std::string("Notification") : std::string(title);
  entry.message = std::string(message);
  entry.priority = priority.empty() ? std::string("normal") : std::string(priority);
  entry.priority_level = parse_alert_priority(entry.priority);
  int dur = (duration_s > 0) ? duration_s : 10;
  if (dur < kLimitNotifyDurationMinS) dur = kLimitNotifyDurationMinS;
  if (dur > kLimitNotifyDurationMaxS) dur = kLimitNotifyDurationMaxS;
  entry.duration_ms = static_cast<uint32_t>(dur) * 1000U;
  entry.chime = chime;
  entry.camera_url = std::string(camera_url);
  entry.camera_entity = std::string(camera_entity);
  if (entry.camera_entity.empty() && !entry.camera_url.empty()) {
    const size_t epos = entry.camera_url.find("entity_id=");
    if (epos != std::string::npos) {
      const size_t start = epos + 10U;
      const size_t amp = entry.camera_url.find('&', start);
      entry.camera_entity = (amp == std::string::npos)
                                ? entry.camera_url.substr(start)
                                : entry.camera_url.substr(start, amp - start);
    }
  }

  bool activated = false;
  const bool accepted = ab.enqueue_or_activate(std::move(entry), now_ms, activated);
  if (out_activated != nullptr) *out_activated = activated;
  return accepted;
}

// ==============================================================================
// Canonical Music Playback Override & Volume Feedback Helpers
// ==============================================================================

inline int &remote_vol_pct() { return runtime_state().music.remote_vol_pct; }
inline int &remote_vol_half_pct() { return runtime_state().music.remote_vol_half_pct; }
inline uint32_t &last_local_vol_tap_ms() { return runtime_state().music.last_local_vol_tap_ms; }
inline uint32_t &remote_play_override_ms() { return runtime_state().music.remote_play_override_ms; }
inline bool &remote_play_override_state() { return runtime_state().music.remote_play_override_state; }

inline void set_remote_play_override(bool playing, uint32_t now_ms) {
  remote_play_override_state() = playing;
  remote_play_override_ms() = now_ms;
}

inline void clear_remote_play_override() {
  remote_play_override_ms() = 0;
  remote_play_override_state() = false;
}

inline bool is_music_playing_effective(bool is_remote, bool local_playing,
                                       std::string_view remote_state_str, uint32_t now_ms) {
  if (!is_remote) {
    return local_playing;
  }
  if (remote_play_override_ms() > 0U && (now_ms - remote_play_override_ms() < 2500U)) {
    return remote_play_override_state();
  }
  return (remote_state_str == "playing" || remote_state_str == "buffering");
}

// Quick Actions contextual remote-volume target predicates (D-142, amends D-134):
// Shows the inline target switcher only when a controllable remote speaker is actively playing,
// smart-defaulting to that speaker on shade open unless the user flips to `This Device`.
inline bool quick_actions_remote_vol_eligible(const DeviceRuntimeState &,
                                              const MediaState &ms,
                                              uint32_t now_ms) noexcept {
  if (ms.is_local) return false;
  if (ms.active_speaker.empty()) return false;
  if (!is_music_playing_effective(/*is_remote=*/true, /*local_playing=*/false, ms.state, now_ms)) {
    return false;
  }
  return (ms.media_caps == 0U) ||
         ((ms.media_caps & (kMediaCapVolumeSet | kMediaCapVolumeMute)) != 0U);
}

inline bool quick_actions_controls_remote_volume(const DeviceRuntimeState &rs,
                                                 const MediaState &ms,
                                                 uint32_t now_ms) noexcept {
  return !rs.nav.qa_vol_force_local && quick_actions_remote_vol_eligible(rs, ms, now_ms);
}

inline bool &music_queue_cleared() noexcept { return runtime_state().music.queue_cleared; }

inline bool is_music_paused_effective(bool is_effectively_playing,
                                      bool is_local_speaker,
                                      std::string_view ms_state,
                                      bool local_mp_paused = false) noexcept {
  return !is_effectively_playing && !music_queue_cleared() &&
         (local_mp_paused || ms_state == "paused" ||
          (is_local_speaker && (ms_state == "playing" || ms_state == "buffering")));
}


void sync_audio_session_media_observation(bool local_mp_playing,
                                          bool local_mp_paused,
                                          uint32_t now_ms,
                                          const MediaState &ms = media_state(),
                                          const AreaContextState &ac = area_ctx_state());

inline bool has_showcase_screensaver_override(const DeviceRuntimeState &rs,
                                              uint32_t now_ms) noexcept {
  return rs.showcase.is_active(now_ms) &&
         rs.showcase.screensaver_style_override >= 0 &&
         rs.showcase.screensaver_style_override <
             static_cast<int>(kPrefOptsScreensaverStyle.size());
}

inline bool is_bedtime_standby_screensaver(
    const PersistedDevicePrefs &p,
    const DeviceRuntimeState &rs,
    uint32_t now_ms,
    bool manual_override = display_lifecycle().manual_screensaver) noexcept {
  return p.bedtime_active && !has_showcase_screensaver_override(rs, now_ms) && !manual_override;
}

inline const char *effective_screensaver_style_cstr(
    const PersistedDevicePrefs &p,
    const DeviceRuntimeState &rs,
    uint32_t now_ms,
    bool manual_override = display_lifecycle().manual_screensaver) noexcept {
  if (has_showcase_screensaver_override(rs, now_ms)) {
    return pref_opt_cstr(kPrefOptsScreensaverStyle, static_cast<size_t>(rs.showcase.screensaver_style_override));
  }
  return effective_screensaver_style_cstr(p, manual_override);
}

inline uint8_t effective_clock_face(const PersistedDevicePrefs &p,
                                    const DeviceRuntimeState &rs,
                                    uint32_t now_ms) noexcept {
  if (rs.showcase.is_active(now_ms) &&
      rs.showcase.clock_face_override >= 0 &&
      rs.showcase.clock_face_override < static_cast<int>(kPrefOptsClockFace.size())) {
    return static_cast<uint8_t>(rs.showcase.clock_face_override);
  }
  return (p.clock_face < kPrefOptsClockFace.size()) ? p.clock_face : kPrefDefaultClockFaceIdx;
}

inline const char *effective_clock_face_cstr(const PersistedDevicePrefs &p,
                                             const DeviceRuntimeState &rs,
                                             uint32_t now_ms) noexcept {
  return pref_opt_cstr(kPrefOptsClockFace, effective_clock_face(p, rs, now_ms), kPrefDefaultClockFaceIdx);
}

inline uint8_t effective_screensaver_clock_face(const PersistedDevicePrefs &p,
                                                const DeviceRuntimeState &rs,
                                                uint32_t now_ms) noexcept {
  if (is_bedtime_standby_screensaver(p, rs, now_ms)) {
    return 0U;  // D-063: Bedtime Mode standby always renders dim 0-FPS Minimal Digital
  }
  if (p.screensaver_clock_face == 0U || p.screensaver_clock_face > kPrefOptsClockFace.size()) {
    return effective_clock_face(p, rs, now_ms);
  }
  return static_cast<uint8_t>(p.screensaver_clock_face - 1U);
}

inline const char *effective_va_visual_profile_cstr(const PersistedDevicePrefs &p,
                                                    const DeviceRuntimeState &rs,
                                                    uint32_t now_ms) noexcept {
  if (rs.showcase.is_active(now_ms) &&
      rs.showcase.va_profile_override >= 0 &&
      rs.showcase.va_profile_override < static_cast<int>(kPrefOptsVaVisualProfile.size())) {
    return pref_opt_cstr(kPrefOptsVaVisualProfile, static_cast<size_t>(rs.showcase.va_profile_override));
  }
  return pref_va_visual_profile_cstr(p);
}

inline const char *effective_weather_sim_cstr(const DevicePrefsState &st,
                                              const DeviceRuntimeState &rs,
                                              uint32_t now_ms) noexcept {
  if (rs.showcase.is_active(now_ms) &&
      rs.showcase.weather_sim_override >= 0 &&
      rs.showcase.weather_sim_override < static_cast<int>(kPrefOptsWeatherSimCondition.size())) {
    return pref_opt_cstr(kPrefOptsWeatherSimCondition, static_cast<size_t>(rs.showcase.weather_sim_override));
  }
  return pref_weather_sim_cstr(st);
}

enum class ScreensaverExitAction : uint8_t {
  KEEP_SCREENSAVER = 0,
  TURN_SCREEN_OFF = 1,
  WAKE_TO_ACTIVE = 2,
};

inline ScreensaverExitAction evaluate_persisted_screensaver_exit_action(
    const PersistedDevicePrefs &prefs,
    bool is_stationary,
    bool usb_connected) noexcept {
  if (prefs.bedtime_active) {
    const bool bt_clock =
        (is_stationary || usb_connected) &&
        (std::string_view(pref_bedtime_display_cstr(prefs)) == "ambient_clock");
    return bt_clock ? ScreensaverExitAction::KEEP_SCREENSAVER
                    : ScreensaverExitAction::TURN_SCREEN_OFF;
  }
  const bool mode_allowed =
      (prefs.screensaver_mode == 1U) ||
      (prefs.screensaver_mode == 0U && (is_stationary || usb_connected));
  if (mode_allowed) {
    return ScreensaverExitAction::KEEP_SCREENSAVER;
  }
  return is_stationary ? ScreensaverExitAction::WAKE_TO_ACTIVE
                       : ScreensaverExitAction::TURN_SCREEN_OFF;
}

inline float resolve_effective_panel_brightness(const DeviceRuntimeState &rs,
                                                const PersistedDevicePrefs &prefs,
                                                float active_bri,
                                                bool photo_frame_art_active,
                                                uint32_t now_ms,
                                                bool camera_view_active = false) noexcept {
  if (rs.showcase.is_active(now_ms) && rs.showcase.brightness_override_pct > 0U) {
    return static_cast<float>(std::clamp<int>(rs.showcase.brightness_override_pct, 1, 100)) * 0.01f;
  }
  if (rs.nav.display_power_state == 0) {
    return active_bri;
  }
  const std::string_view ss_style(effective_screensaver_style_cstr(prefs, rs, now_ms));
  const bool sc_ss_override = has_showcase_screensaver_override(rs, now_ms);
  const bool use_bedtime_dim = is_bedtime_standby_screensaver(prefs, rs, now_ms);
  const bool is_media_screensaver =
      !use_bedtime_dim &&
      ((ss_style == "photo_frame" && photo_frame_art_active) ||
       (ss_style == "camera_view" && camera_view_active));
  if (use_bedtime_dim) {
    return resolve_bedtime_ambient_brightness(active_bri);
  }
  const uint8_t ss_override = prefs.screensaver_brightness_pct();
  if (ss_override > 0U && !sc_ss_override) {
    return static_cast<float>(ss_override) * 0.01f;
  }
  return resolve_screensaver_brightness(active_bri, is_media_screensaver);
}

inline bool should_wake_for_nav(bool silent,
                                const DeviceRuntimeState &rs,
                                const PersistedDevicePrefs &prefs,
                                uint32_t now_ms,
                                bool panel_is_on = true) noexcept {
  if (silent) return false;
  if (rs.nav.display_power_state == 0 && panel_is_on) return false;
  if (prefs.bedtime_active && !rs.showcase.is_active(now_ms)) return false;
  return true;
}

inline bool should_return_to_home_on_idle(const DeviceRuntimeState &rt,
                                          const PersistedDevicePrefs &p,
                                          bool media_playing,
                                          bool cam_session_active = false,
                                          bool is_stationary = (LATTER_IS_STATIONARY != 0),
                                          uint32_t now_ms = 0U) {
  (void)is_stationary;
  if (rt.showcase.active && (now_ms == 0U || rt.showcase.is_active(now_ms))) return false;
  if (!p.home_screen_enabled) return false;
  if (return_to_home_timeout_ms(p) == 0U) return false;
  if (rt.nav.gui_page == PageId::HOME && rt.nav.home_subpage == 0) return false;
  if (rt.nav.is_hibernating || rt.nav.ota_in_progress) return false;
  if (rt.alarms.ringing || rt.timers.ringing || rt.alarms.find_my_active || rt.alert.active) {
    return false;
  }
  if (rt.voice.active || rt.voice.tts_received || !rt.voice.status_text.empty() ||
      cam_session_active || rt.nav.shortcut_confirm.open) {
    return false;
  }
  if (rt.nav.gui_page == PageId::GAMES && rt.nav.active_game > 0) return false;
  if (rt.nav.gui_page == PageId::REMOTE) return false;
  if (rt.nav.gui_page == PageId::MUSIC &&
      is_music_ambient_tab(rt.music.view) &&
      rt.music.drilldown == MusicDrilldown::NONE &&
      rt.music.takeover == MusicTakeover::NONE &&
      media_playing) {
    return false;
  }
  if (rt.nav.gui_page == PageId::CAMERAS) return false;
  if (rt.nav.gui_page == PageId::TIME) {
    if (rt.nav.time_subpage == 1 && rt.timers.running) return false;
    if (rt.nav.time_subpage == 3 && rt.stopwatch.running) return false;
  }
  if (rt.nav.gui_page == PageId::TOOLS) {
    if (rt.nav.tools_subpage == ToolsSubpage::STOPWATCH && rt.stopwatch.running) return false;
    if (rt.nav.tools_subpage == ToolsSubpage::FLASHLIGHT || rt.nav.tools_subpage == ToolsSubpage::LEVEL) {
      return false;
    }
  }
  if (rt.nav.gui_page == PageId::CALENDAR) {
    if (rt.cal.drilldown >= CalDrilldown::ADD_STEP1 || rt.cal.dictation_field != 0U ||
        rt.cal.delete_confirm_open) {
      return false;
    }
  }
  return true;
}

inline constexpr uint32_t quick_actions_idle_timeout_ms(const PersistedDevicePrefs &p) noexcept {
  const uint32_t rth = return_to_home_timeout_ms(p);
  return (rth > 0U) ? rth : 30000U;
}


// ==============================================================================
// Handshake Deduplication, Crown Wake Latch & Animation Poller Coordination
// ==============================================================================
inline HelloSyncState &hello_sync_state() { return runtime_state().hello_sync; }

inline void reset_hello_sync_on_connect() {
  auto &st = hello_sync_state();
  st.in_flight = false;
  st.started_ms = 0;
  st.last_sent_ms = 0;
  st.last_ping_ms = 0;
  st.hello_client_seq = 0;
  st.last_sent_dirty_mask.clear();
  st.synced_domains_mask = 0;
  st.wallpaper_fetch_pending = false;
  st.post_hello_settled = false;
  st.post_hello_settled_ms = 0;
}

inline void mark_hello_in_flight(bool active, uint32_t now_ms = 0) {
  auto &st = hello_sync_state();
  st.in_flight = active;
  st.started_ms = active ? ((now_ms == 0U) ? 1U : now_ms) : 0U;
}

inline void mark_hello_sent(uint32_t now_ms, PrefMask dirty_mask, uint32_t client_seq = 0) {
  auto &st = hello_sync_state();
  st.in_flight = false;
  st.started_ms = 0;
  st.last_sent_ms = (now_ms == 0U) ? 1U : now_ms;
  st.hello_client_seq = client_seq;
  st.last_sent_dirty_mask = dirty_mask;
  boot_timing_note(BootMilestone::HELLO_SENT, now_ms);
}

inline bool try_settle_boot_sync(uint32_t now_ms) noexcept {
  auto &st = hello_sync_state();
  if (st.post_hello_settled) return false;
  if (st.in_flight || st.last_sent_ms == 0U) return false;
  if ((st.synced_domains_mask & kBootSyncRequiredMask) != kBootSyncRequiredMask) return false;
  if (st.wallpaper_fetch_pending) return false;
  st.post_hello_settled = true;
  st.post_hello_settled_ms = (now_ms == 0U) ? 1U : now_ms;
  boot_timing_note(BootMilestone::SYNC_SETTLED, now_ms);
  return true;
}

inline bool note_boot_sync_domain_pushed(std::string_view domain, bool starts_cold_wallpaper,
                                         uint32_t now_ms) noexcept {
  auto &st = hello_sync_state();
  if (domain == "device_prefs" || domain == "device_prefs_patch") {
    st.synced_domains_mask |= kBootSyncDomPrefs;
  } else if (domain == "area_telemetry") {
    st.synced_domains_mask |= kBootSyncDomArea;
    boot_timing_note(BootMilestone::AREA_CTX, now_ms);
  } else if (domain == "device_media_urls") {
    if (starts_cold_wallpaper) {
      st.wallpaper_fetch_pending = true;
    }
    return try_settle_boot_sync(now_ms);
  } else if (domain == "shortcuts") {
    st.synced_domains_mask |= kBootSyncDomShortcuts;
  } else {
    return false;
  }
  return try_settle_boot_sync(now_ms);
}

inline bool clear_boot_sync_wallpaper_pending(uint32_t now_ms) noexcept {
  auto &st = hello_sync_state();
  if (!st.wallpaper_fetch_pending) return false;
  st.wallpaper_fetch_pending = false;
  return try_settle_boot_sync(now_ms);
}

inline bool boot_sync_settled_for_audio() noexcept {
  return link_state().ha_connected && hello_sync_state().post_hello_settled;
}

inline bool should_trigger_hello_on_ping(uint32_t now_ms,
                                         PrefMask dirty_mask,
                                         uint32_t current_edit_seq = device_prefs_state().local_edit_seq) {
  auto &st = hello_sync_state();
  if (st.in_flight && (st.started_ms == 0U || static_cast<uint32_t>(now_ms - st.started_ms) < 31000U)) {
    return false;
  }
  // If HA has not yet hydrated prefs after connect, always answer latter_ping (subject only to a
  // brief 500 ms ping-burst guard) so a device_hello sent right before HA attached is never stranded.
  if (!st.post_hello_settled && (st.synced_domains_mask & kBootSyncDomPrefs) == 0U) {
    if (st.last_ping_ms != 0U && static_cast<uint32_t>(now_ms - st.last_ping_ms) < 500U) {
      return false;
    }
    st.last_ping_ms = (now_ms == 0U) ? 1U : now_ms;
    return true;
  }
  if (st.last_sent_ms != 0U &&
      static_cast<uint32_t>(now_ms - st.last_sent_ms) < 1500U &&
      dirty_mask == st.last_sent_dirty_mask &&
      (dirty_mask.empty() || current_edit_seq == st.hello_client_seq)) {
    return false;
  }
  st.last_ping_ms = (now_ms == 0U) ? 1U : now_ms;
  return true;
}

inline bool &pwr_key_wake_consumed() { return runtime_state().nav.pwr_key_wake_consumed; }

inline bool &ui_anim_poller_running() { return runtime_state().nav.ui_anim_poller_running; }

inline bool can_reuse_wallpaper_for_photo_frame(
    std::string_view screensaver_photo_url,
    std::string_view loaded_wallpaper_url,
    bool has_wallpaper_art) noexcept {
  return has_wallpaper_art && !screensaver_photo_url.empty() &&
         screensaver_photo_url == loaded_wallpaper_url;
}

inline bool has_screensaver_photo_frame_art(
    bool photo_art_loaded,
    bool wallpaper_loaded,
    const DeviceRuntimeState &rs = runtime_state(),
    const AreaContextState &ac = area_ctx_state()) noexcept {
  return (photo_art_loaded && !ac.screensaver_photo_url.empty()) ||
         can_reuse_wallpaper_for_photo_frame(
             ac.screensaver_photo_url, rs.music.loaded_wallpaper_url, wallpaper_loaded);
}

// ==============================================================================
// Consolidated UI / Domain State Accessors & Pure Helpers
// ==============================================================================
inline uint32_t &menu_scroll_start_ms() { return runtime_state().nav.menu_scroll_start_ms; }
inline int &pinned_menu_page() { return runtime_state().nav.pinned_menu_page; }
inline int &timer_view_slot() { return runtime_state().timers.view_slot; }
inline bool &cam_quick_reply_open() { return runtime_state().cameras.quick_reply_open; }
inline int &home_dock_page() { return runtime_state().nav.home_dock_page; }
inline uint32_t &last_music_page_req_ms() { return runtime_state().last_music_page_req_ms; }
inline uint32_t &music_scroll_tap_lockout_until_ms() { return runtime_state().music.scroll_tap_lockout_until_ms; }


inline int &remote_active_slot() { return remote_state().active_slot; }
inline PsramVector<RemoteSlotItem> &remote_slots() { return remote_state().catalog_slots; }
inline const RemoteSlotItem *remote_slot_at(int idx) noexcept {
  const auto &slots = remote_state().catalog_slots;
  if (idx < 0 || static_cast<size_t>(idx) >= slots.size()) return nullptr;
  return &slots[static_cast<size_t>(idx)];
}
inline int &remote_control_page() { return runtime_state().remote.control_page; }
inline std::string &remote_vol_target_name() { return remote_state().vol_target_name; }
inline int &remote_target_vol_pct() { return runtime_state().remote.vol_pct; }
inline int &remote_target_vol_half_pct() { return runtime_state().remote.vol_half_pct; }
inline bool &remote_vol_muted() { return runtime_state().remote.vol_muted; }
inline uint16_t &remote_vol_caps() { return remote_state().vol_caps; }
inline uint16_t &remote_caps() { return remote_state().remote_caps; }
inline uint32_t &remote_last_local_vol_tap_ms() { return runtime_state().remote.last_local_vol_tap_ms; }
inline bool &remote_has_local_vol_tap() { return runtime_state().remote.has_local_vol_tap; }

inline void set_remote_local_volume(int pct,
                                    uint32_t now_ms,
                                    RemoteRuntimeState &rem = runtime_state().remote) {
  const int cl = std::clamp(pct, 0, 100);
  rem.vol_pct = cl;
  rem.vol_half_pct = cl * 2;
  rem.last_local_vol_tap_ms = now_ms;
  rem.has_local_vol_tap = true;
}

inline void set_remote_local_mute(bool muted,
                                  uint32_t now_ms,
                                  RemoteRuntimeState &rem = runtime_state().remote) {
  rem.vol_muted = muted;
  rem.last_local_vol_tap_ms = now_ms;
  rem.has_local_vol_tap = true;
}

inline bool is_configured_remote_slot(std::string_view ent) noexcept {
  return !ent.empty();
}

inline bool has_any_configured_remote() {
  for (const auto &slot : remote_state().catalog_slots) {
    if (is_configured_remote_slot(slot.entity_id)) return true;
  }
  return false;
}

inline bool has_effective_remote_available() {
  if (has_any_configured_remote()) return true;
  const auto &rem = remote_state();
  return rem.catalog_epoch == 0U && rem.cold_has_remote;
}

inline bool has_effective_cameras_available() noexcept {
  const auto &cs = cameras_state();
  if (count_configured_cameras(cs) > 0) return true;
  return cs.catalog_epoch == 0U && cs.cold_has_cameras;
}

inline std::string format_remote_entity_fallback(std::string_view ent) {
  if (!is_configured_remote_slot(ent)) return "";
  const size_t dot = ent.find('.');
  std::string s(dot != std::string_view::npos ? ent.substr(dot + 1U) : ent);
  bool cap = true;
  for (size_t i = 0; i < s.length(); i++) {
    if (s[i] == '_') {
      s[i] = ' ';
      cap = true;
    } else if (cap) {
      s[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
      cap = false;
    }
  }
  return s;
}


int collect_configured_remote_slots(std::vector<int> &out_slots);
int collect_other_remote_slots(int active_slot, std::vector<int> &out_slots);
int resolve_active_remote_slot(int active_slot);

inline std::string &area_available_domains_csv() { return area_ctx_state().available_domains; }
inline int &area_cat_dock_page() { return runtime_state().area.cat_dock_page; }
inline std::string &light_insp_entity_id() { return runtime_state().area.light_insp_entity_id; }
inline std::string &light_insp_name() { return runtime_state().area.light_insp_name; }
inline std::string &light_insp_domain() { return runtime_state().area.light_insp_domain; }
inline int &light_insp_mode() { return runtime_state().area.light_insp_mode; }
inline int &light_insp_slot() { return runtime_state().area.light_insp_slot; }
inline bool &light_insp_active() { return runtime_state().area.light_insp_active; }
inline float &light_insp_hue_deg() { return runtime_state().area.light_insp_hue_deg; }
inline float &light_insp_sat() { return runtime_state().area.light_insp_sat; }
inline int &light_insp_kelvin() { return runtime_state().area.light_insp_kelvin; }
inline int &light_insp_bri_pct() { return runtime_state().area.light_insp_bri_pct; }
inline std::string &area_color_hex_param() { return runtime_state().area.color_hex_param; }

inline int &home_hub_tab() { return home_hub_state().tab; }
inline int &home_hub_mode_bar_page() { return home_hub_state().mode_bar_page; }
inline int &home_hub_entry_page() { return home_hub_state().entry_page; }
inline int &home_hub_broadcast_page() { return home_hub_state().broadcast_page; }

inline int collect_area_categories(std::string *out_cats) {
  const std::string_view src =
      (area_ctx_state().telemetry_epoch == 0U) ? std::string_view(kDefaultAreaCategories)
                                               : std::string_view(area_available_domains_csv());
  return parse_area_categories_csv(src, out_cats, 8);
}

inline std::string resolve_preferred_area_category() {
  std::string cats[8];
  const int cnt = collect_area_categories(cats);
  return (cnt > 0) ? cats[0] : std::string{};
}

inline std::string &latter_site_id() noexcept { return area_ctx_state().site_id; }
inline std::string &latter_ble_proxy() noexcept { return area_ctx_state().ble_closest_proxy; }
inline std::string &latter_area_label() noexcept { return area_ctx_state().area_name; }


// ==============================================================================
// Compiled Protocol v1 Domain Reducer & Timer/Alarm Controller Declarations
// (Implemented in components/latter_core/runtime_controllers.cpp)
// ==============================================================================
struct MusicAutoOpenResult {
  bool opened{false};
  bool wake_from_screensaver{false};
  bool fetch_remote_art{false};
  bool fetch_music_lyrics{false};
  bool mark_dirty_full{false};
};

MusicAutoOpenResult try_auto_open_music_on_playback_start(
    DeviceRuntimeState &rs,
    const MediaState &ms,
    const PersistedDevicePrefs &prefs,
    uint32_t now_ms,
    bool pin_pad_open = false,
    int local_album_art_w = 0,
    bool is_local_play_event = false,
    uint32_t last_touch_ms = 0U);

struct LyricsAutoViewResult {
  bool view_changed{false};
  bool fetch_remote_art{false};
};

LyricsAutoViewResult reconcile_lyrics_auto_view(
    DeviceRuntimeState &rs = runtime_state(),
    const MediaState &ms = media_state(),
    const PersistedDevicePrefs &prefs = persisted_prefs());

class ProtoDomainReducer {
 public:
  void reset();
  void sync_remote_availability(bool has_remote) noexcept;
  void sync_active_area(std::string_view area_id) noexcept;
  void reduce(std::string_view domain, uint32_t now_ms);

 private:
  LATTER_NOINLINE void reduce_area_telemetry_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_device_media_urls_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_device_runtime_config_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_home_hub_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_cameras_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_intercom_call_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_intercom_peers_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_active_media_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_remote_(uint32_t now_ms);
  LATTER_NOINLINE void reduce_other_domains_(std::string_view sv_dom, uint32_t now_ms);

  uint64_t prev_area_id_hash_{kFnv1a64Offset};
  uint64_t prev_available_domains_hash_{kFnv1a64Offset};
  uint64_t prev_area_icon_hash_{kFnv1a64Offset};
  uint64_t prev_area_ambient_light_hash_{kFnv1a64Offset};
  uint64_t prev_title_hash_{kFnv1a64Offset};
  uint64_t prev_artist_hash_{kFnv1a64Offset};
  uint64_t prev_album_hash_{kFnv1a64Offset};
  uint64_t prev_state_hash_{kFnv1a64Offset};
  uint64_t prev_spk_hash_{kFnv1a64Offset};
  uint64_t prev_spk_name_hash_{kFnv1a64Offset};
  uint64_t prev_art_hash_{kFnv1a64Offset};
  bool prev_is_local_{false};
  bool prev_area_assigned_{false};
  bool area_telemetry_primed_{false};
  bool active_media_primed_{false};
  bool prev_default_playing_{false};
  int prev_vol_pct_{-1};
  int prev_vol_half_pct_{-1};
  bool prev_shuffle_{false};
  uint8_t prev_repeat_mode_{0};
  bool prev_muted_{false};
  bool prev_favorite_{false};
  int prev_queue_count_{0};
  uint16_t prev_media_caps_{0};
  uint64_t prev_sun_hash_{kFnv1a64Offset};
  uint64_t prev_wallpaper_url_hash_{kFnv1a64Offset};
  uint64_t prev_area_name_hash_{kFnv1a64Offset};
  float prev_area_temp_{NAN};
  float prev_area_humidity_{NAN};
  uint64_t prev_climates_hash_{0ULL};
  int prev_remote_slot_{-1};
  bool remote_cfg_primed_{false};
  bool cameras_primed_{false};
  bool prev_has_remote_{false};
  bool prev_has_cameras_{false};
  uint64_t prev_cameras_catalog_hash_{0ULL};
  uint64_t prev_camera_stream_url_hash_{kFnv1a64Offset};
  uint64_t prev_camera_grid_url_hash_{kFnv1a64Offset};
  uint64_t prev_screensaver_cameras_hash_{kFnv1a64Offset};
  uint64_t prev_intercom_call_state_hash_{kFnv1a64Offset};
  uint64_t prev_intercom_call_id_hash_{kFnv1a64Offset};
  uint64_t prev_calendars_meta_hash_{0ULL};
  bool prev_dns_wallpaper_{false};
};

ProtoDomainReducer &proto_domain_reducer() noexcept;

class TimerAlarmController {
 public:
  static constexpr uint32_t kAutoSilenceMs = 300000U;
  static constexpr uint32_t kSnoozeSeconds = 300U;
  static constexpr uint32_t kFinishedDedupeMs = 5000U;

  void reset() noexcept { *this = TimerAlarmController{}; }

  void tick_timers_250ms(uint32_t now_ms);
  void tick_alarms_1s(uint32_t now_ms);

  void toggle_slot_run(int slot_idx, uint32_t now_ms);
  void add_time_to_slot(int slot_idx, int delta_sec, uint32_t now_ms);
  void reset_or_cancel_slot(int slot_idx, uint32_t now_ms);
  void note_cancelled_va_id(std::string_view id) noexcept;

  void on_va_timer_started(const std::string &id, const std::string &name,
                           int total_sec, int left_sec, bool is_active, uint32_t now_ms);
  void on_va_timer_updated(const std::string &id, const std::string &name,
                           int total_sec, int left_sec, bool is_active, uint32_t now_ms);
  void on_va_timer_cancelled(const std::string &id, const std::string &name, uint32_t now_ms);
  void on_va_timer_finished(const std::string &id, const std::string &name, uint32_t now_ms);

  bool snooze_active_alarm(bool time_valid, uint32_t now_epoch, uint32_t now_ms) noexcept;
  bool dismiss_ringing() noexcept;

 private:
  void stamp_ringing_start_(uint32_t now_ms) noexcept {
    ringing_started_ms_ = (now_ms == 0U) ? 1U : now_ms;
  }
  bool check_auto_silence_(uint32_t now_ms) noexcept;
  static bool should_redraw_va_timer_(const DeviceRuntimeState &rs) noexcept;
  static bool is_showcase_timer_slot_(const DeviceRuntimeState &rs, int slot_idx) noexcept;
  void clear_cancelled_va_id_(std::string_view id) noexcept;
  bool was_cancelled_va_id_(std::string_view id) const noexcept;
  void note_finished_va_id_(std::string_view id, uint32_t now_ms) noexcept;
  bool was_recently_finished_va_id_(std::string_view id, uint32_t now_ms) const noexcept;

  uint32_t ringing_started_ms_{0U};
  std::string cancelled_va_ids_[kMaxTimers]{};
  uint8_t cancelled_va_head_{0U};
  std::string finished_va_ids_[kMaxTimers]{};
  uint32_t finished_va_ms_[kMaxTimers]{};
  uint8_t finished_va_head_{0U};
};

TimerAlarmController &timer_alarm_controller() noexcept;

// Resets volatile runtime state, domain state, RPC state, and all core C++20 controllers
// deterministically in a single call (preserving bound hardware/lifecycle function pointers
// unless preserve_hooks is false).
void reset_runtime_state(bool preserve_hooks = false);


inline bool &cam_call_active() { return runtime_state().intercom.cam_call_active; }
inline bool &cam_listen_active() { return runtime_state().intercom.cam_listen_active; }
inline std::string &cam_intercom_status() { return runtime_state().intercom.cam_intercom_status; }
inline bool intercom_call_busy() noexcept {
  return intercom_call_state().is_busy() || cam_call_active() || cam_listen_active();
}
inline bool intercom_call_audio_active() noexcept {
  return intercom_call_state().is_active() || cam_call_active() || cam_listen_active();
}
inline bool intercom_call_takeover_active() noexcept {
  const auto &ic = intercom_call_state();
  return ic.is_busy() && !ic.is_doorbell();
}
inline bool &cam_landscape_mode() { return runtime_state().cameras.landscape_mode; }
inline uint32_t &last_cam_live_fetch_ms() { return runtime_state().intercom.last_cam_live_fetch_ms; }
inline uint32_t &cam_error_backoff_until_ms() { return runtime_state().intercom.cam_error_backoff_until_ms; }
inline bool &cam_download_in_progress() { return runtime_state().intercom.cam_download_in_progress; }


inline bool is_camera_view_active(const DeviceRuntimeState &rs = runtime_state()) noexcept {
  return rs.nav.gui_page == PageId::CAMERAS;
}

inline bool can_fetch_online_art_now(const DeviceRuntimeState &rs = runtime_state(),
                                     bool require_screen_on = true) noexcept {
  if (rs.nav.ota_in_progress || rs.nav.is_hibernating) return false;
  if (require_screen_on && rs.nav.display_power_state != 0) return false;
  return true;
}

inline bool is_screensaver_camera_active(const DeviceRuntimeState &rs = runtime_state(),
                                         const PersistedDevicePrefs &prefs = persisted_prefs(),
                                         const CamerasState &cs = cameras_state(),
                                         uint32_t now_ms = 0U) noexcept {
  if (rs.nav.display_power_state != 1 || rs.nav.is_hibernating || rs.nav.ota_in_progress) {
    return false;
  }
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active ||
      rs.voice.active || !rs.voice.status_text.empty() ||
      rs.showcase.has_va_preview(now_ms) || rs.showcase.has_silent_alert(now_ms)) {
    return false;
  }
  if (is_bedtime_standby_screensaver(prefs, rs, now_ms)) {
    return false;
  }
  if (std::string_view(effective_screensaver_style_cstr(prefs, rs, now_ms)) != "camera_view") {
    return false;
  }
  if (cs.records.empty()) {
    return false;
  }
  const auto sel = resolve_screensaver_camera_targets(
      cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
  if (sel.count <= 0) {
    return false;
  }
  if (sel.is_grid) {
    return !cs.camera_grid_url.empty();
  }
  return !cs.camera_stream_url.empty() || !cs.camera_snapshot_url.empty();
}

inline bool screensaver_camera_uses_snapshots(const DeviceRuntimeState &rs = runtime_state(),
                                              const PersistedDevicePrefs &prefs = persisted_prefs(),
                                              const CamerasState &cs = cameras_state()) noexcept {
  if (prefs.camera_stream_mode == 2U) {
    return true;
  }
  const auto sel = resolve_screensaver_camera_targets(
      cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
  const bool has_live_url = sel.is_grid ? !cs.camera_grid_url.empty() : !cs.camera_stream_url.empty();
  if (!has_live_url) {
    return true;
  }
  return (LATTER_IS_STATIONARY == 0) && !rs.hw_usb_connected;
}

inline bool is_camera_stream_visible(const DeviceRuntimeState &rs = runtime_state(),
                                     bool pin_pad_open = false,
                                     uint32_t now_ms = 0U) noexcept {
  if (pin_pad_open || rs.nav.is_hibernating || rs.nav.ota_in_progress ||
      rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
    return false;
  }
  if (rs.nav.display_power_state == 1) {
    return is_screensaver_camera_active(rs, persisted_prefs(), cameras_state(), now_ms);
  }
  if (rs.nav.display_power_state != 0 || rs.nav.quick_actions_open || rs.nav.shortcut_confirm.open) {
    return false;
  }
  const bool live_popup_now = rs.alert.active && rs.cameras.doorbell_live_popup_active;
  const bool cam_app_now = is_camera_view_active(rs) && !rs.cameras.quick_reply_open;
  return live_popup_now || cam_app_now;
}

inline bool is_camera_hud_visible(const DeviceRuntimeState &rs = runtime_state(),
                                  const PersistedDevicePrefs &prefs = persisted_prefs()) noexcept {
  return rs.cameras.hud_active || (prefs.camera_hud_timeout_ms() == 0U) ||
         rs.intercom.cam_call_active || rs.intercom.cam_listen_active;
}

inline bool is_p4_live_doorbell_popup_enabled(
    const PersistedDevicePrefs &p = persisted_prefs(),
    const CamerasState &cs = cameras_state(),
    const AlertBannerState &ab = runtime_state().alert,
    bool has_hw_jpeg = (LATTER_HAS_HW_JPEG != 0)) noexcept {
  if (!has_hw_jpeg || p.camera_doorbell_popup != 1U) return false;
  if (cs.camera_stream_url.empty()) return false;
  return !ab.camera_entity.empty() || !ab.camera_url.empty();
}


std::string resolve_active_carousel_camera_id(const CameraRecord *cams,
                                              size_t cam_cnt,
                                              std::string_view fallback_cam_url);
template <typename VecT>
inline std::string resolve_active_carousel_camera_id(const VecT &cams_vec,
                                                     std::string_view fallback_cam_url) {
  return resolve_active_carousel_camera_id(cams_vec.data(), cams_vec.size(), fallback_cam_url);
}

std::string build_carousel_camera_url(std::string_view base_cam_url,
                                      const CameraRecord *cams,
                                      size_t cam_cnt,
                                      uint32_t now_ms);
template <typename VecT>
inline std::string build_carousel_camera_url(std::string_view base_cam_url,
                                             const VecT &cams_vec,
                                             uint32_t now_ms) {
  return build_carousel_camera_url(base_cam_url, cams_vec.data(), cams_vec.size(), now_ms);
}

bool dispatch_proto_domain_push(std::string_view domain, std::string_view payload, uint32_t now_ms = 0U);

void apply_api_ha_connected_state(uint32_t now_ms);
inline void mark_api_ha_actions_ready() noexcept { link_state().ha_actions_pending = false; }
void apply_api_ha_disconnected_state(bool is_ha, uint32_t now_ms);
bool apply_remote_screen_brightness_cmd(std::string_view sv_cmd,
                                        uint32_t now_ms,
                                        bool panel_is_on,
                                        bool &out_need_wake,
                                        bool time_valid = false,
                                        int time_hour = 12);

// ==============================================================================
// 250 ms Camera/Doorbell Supervisor & 1 s Power Supervisor Controllers
// (Implemented in components/latter_core/runtime_controllers.cpp)
// ==============================================================================
class CameraSupervisorController {
 public:
  void reset() noexcept {}
  void step_250ms(uint32_t now_ms);
};

CameraSupervisorController &camera_supervisor_controller() noexcept;

void run_power_supervisor_1s(uint32_t now_ms);

// ==============================================================================
// Compiled Device Command, Prefs-Effects, Alert & Scroll Controllers
// (Implemented in components/latter_core/device_sync_controllers.cpp)
// ==============================================================================
void execute_device_command(std::string_view sv_cmd, uint32_t now_ms);
void apply_device_prefs_effects_now(uint32_t now_ms);

struct DisplayBrightnessSyncPlan {
  bool apply_call{false};
  bool apply_hal_direct{false};
  float target_bri{0.0f};
  uint32_t transition_ms{0U};
};

DisplayBrightnessSyncPlan evaluate_display_brightness_sync(
    uint32_t now_ms, bool time_valid, int hour, bool art_active,
    bool cur_panel_on, float cur_panel_bri) noexcept;

bool publish_display_state_if_changed(bool time_valid, int hour);
void reconcile_deferred_remote_config_on_exit(uint32_t now_ms);
bool reconcile_bedtime_schedule_hour(bool time_valid, int hour, uint32_t now_ms,
                                     bool queue_prefs_effects = true);
void dismiss_active_alert_banner(uint32_t now_ms,
                                 AlertDismissReason reason = AlertDismissReason::Other);
void commit_menu_scroll_target();

struct CoreStoreFootprint {
  size_t pod_bytes;
  size_t dynamic_bytes;
  size_t total_bytes;
};

CoreStoreFootprint core_store_footprint() noexcept;

}  // namespace latter_core
