#pragma once

// ==============================================================================
// Latter Core — Shared C++20 Multi-TU Host Test Harness (tests/host/test_harness.h)
// Zero unity-build `#include "*.cpp"` hacks; supports both the geometry-agnostic
// Core Host Binary (`LATTER_HOST_CORE_ONLY=1`) and the 9 UI Geometry Binaries.
// ==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../../include/audio_router.h"
#include "../../include/hal_battery.h"
#include "../../include/hal_display_lifecycle.h"
#include "../../include/hal_link_report.h"
#include "../../include/hal_manifest.h"
#include "../../include/hal_panel_power.h"
#include "../../include/hal_radio_policy.h"
#include "../../include/hal_sleep_pm.h"
#include "../../include/hal_touch.h"
#include "../../include/hal_video_stream.h"
#include "../../include/latter_actions.h"
#include "../../include/latter_json.h"
#include "../../include/latter_protocol.h"
#include "../../include/latter_rpc.h"
#include "../../include/latter_runtime_iface.h"
#include "../../include/latter_tlv.h"
#include "../../include/latter_touch_types.h"
#include "../../include/hal/hal_drivers.h"
#include "../../include/state/device_runtime_state.h"
#include "../../include/state/state_nvs_snapshot.h"

#ifndef LATTER_HOST_CORE_ONLY
#include "../../include/ui_app_module.h"
#include "host_font.h"
#include "../../include/ui_cadence.h"
#include "../../include/ui_color.h"
#include "../../include/ui_compositor.h"
#include "../../include/ui_dirty_band.h"
#include "../../include/ui_frame_context.h"
#include "../../include/ui_gfx.h"
#include "../../include/ui_hit_table.h"
#include "../../include/ui_layout.h"
#include "../../include/ui_mdi.h"
#include "../../include/ui_page_geoms.h"
#include "../../include/ui_pages.h"
#include "../../include/ui_panel_metrics.h"
#include "../../include/ui_scale.h"
#include "../../include/ui_surface.h"
#include "../../include/ui_tile_grid.h"
#include "../../include/ui_touch_engine.h"
#include "../../include/ui_touch_recognizer.h"
#include "../../include/ui_types.h"
#include "../../include/ui_widgets.h"
#endif

namespace latter_test {

// Executed-assertion counter (printed per suite by `--count-checks`) so table-driven
// refactors can prove they preserve every behavioral assertion at runtime.
inline unsigned long long g_executed_checks = 0ULL;

}  // namespace latter_test

#define LATTER_CHECK(expr)                                                                         \
  do {                                                                                             \
    ++::latter_test::g_executed_checks;                                                            \
    if (!(expr)) {                                                                                 \
      std::fprintf(stderr, "[HOST TEST FAIL] %s:%d: %s\n", __FILE__, __LINE__, #expr);             \
      std::exit(1);                                                                                \
    }                                                                                              \
  } while (false)

// LATTER_CHECK plus a printf-style diagnostic (label, widget id, geometry) on failure.
#define LATTER_CHECKF(expr, ...)                                                                   \
  do {                                                                                             \
    ++::latter_test::g_executed_checks;                                                            \
    if (!(expr)) {                                                                                 \
      std::fprintf(stderr, "[HOST TEST FAIL] %s:%d: %s: ", __FILE__, __LINE__, #expr);             \
      std::fprintf(stderr, __VA_ARGS__);                                                           \
      std::fputc('\n', stderr);                                                                    \
      std::exit(1);                                                                                \
    }                                                                                              \
  } while (false)

namespace latter_core {

inline uint32_t hash_persisted_prefs(const PersistedDevicePrefs &p) noexcept {
  const std::vector<uint8_t> blob = encode_persisted_prefs_tlv(p);
  if (blob.size() < kTlvHeaderBytes) return 0U;
  return tlv_read_u32_le(blob.data() + 8) ^ (static_cast<uint32_t>(blob.size()) * 2654435761U);
}

}  // namespace latter_core

namespace latter_test {

using latter_core::hash_persisted_prefs;

struct MockRpcOutbox {
  std::vector<std::string> published{};
  void publish_state(const std::string &payload) { published.push_back(payload); }
};

template <typename BoxT>
inline void bind_test_rpc_outbox(BoxT *box) noexcept {
  if (box == nullptr) {
    latter_rpc::bind_sink(nullptr, nullptr);
    return;
  }
  latter_rpc::bind_sink(
      static_cast<void *>(box),
      [](void *ctx, const std::string &frame) {
        static_cast<BoxT *>(ctx)->publish_state(frame);
      });
}

inline void reset_test_rpc_outbox() noexcept {
  latter_rpc::bind_sink(nullptr, nullptr);
}

struct ScopedRpcOutbox {
  MockRpcOutbox box{};

  explicit ScopedRpcOutbox(bool ha_connected = true) noexcept {
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&box);
    latter_core::link_state().ha_connected = ha_connected;
  }

  ~ScopedRpcOutbox() noexcept { reset_test_rpc_outbox(); }

  ScopedRpcOutbox(const ScopedRpcOutbox &) = delete;
  ScopedRpcOutbox &operator=(const ScopedRpcOutbox &) = delete;

  void clear() noexcept { box.published.clear(); }
  bool empty() const noexcept { return box.published.empty(); }
  size_t size() const noexcept { return box.published.size(); }

  std::string joined() const {
    std::string out;
    for (const auto &f : box.published) out += f;
    return out;
  }

  bool contains(std::string_view needle) const {
    return joined().find(needle) != std::string::npos;
  }
};

struct SpyLatterRuntime final : public latter_core::NullLatterRuntime {
  bool panel_on{true};
  float panel_bri{0.8f};
  bool wifi_up{false};
  bool mww_running{false};
  bool va_running{false};
  bool local_mp_playing{false};
  bool local_mp_paused{false};
  float local_mp_vol{0.6f};
  bool spk_enabled{false};
  bool spk_busy{false};
  bool tts_active{false};
  bool ann_running{false};
  bool home_wp_loaded{false};
  std::string friendly{"Host Verify Display"};
  std::string fw_ver{"0.9.0"};
  std::string fw_latest{};
  latter_core::RuntimeTimeSnapshot now_snap{};
  latter_core::AudioHwSnapshot hw_snap{};

  int wake_to_active_calls{0};
  int turn_screen_off_calls{0};
  int enter_screensaver_calls{0};
  bool last_ss_manual{false};
  bool last_ss_refresh_only{false};
  int apply_power_policy_calls{0};
  int sync_display_brightness_calls{0};
  bool last_sync_bri_preview{false};
  std::function<void()> on_sync_display_brightness{};
  int publish_display_state_calls{0};
  std::function<void()> on_publish_display_state{};
  int publish_device_telemetry_calls{0};
  int start_instant_hibernation_calls{0};
  latter_core::HibernateReason last_hibernate_reason{latter_core::HibernateReason::OTHER};
  int start_hibernation_countdown_calls{0};
  int restart_device_calls{0};
  int check_firmware_update_calls{0};
  int trigger_firmware_update_calls{0};
  int set_ble_profile_logging_calls{0};
  bool last_ble_prof_log{false};
  int apply_device_prefs_effects_calls{0};
  int dismiss_notification_calls{0};
  latter_core::AlertDismissReason last_dismiss_reason{latter_core::AlertDismissReason::Other};
  int toggle_find_my_calls{0};
  int menu_scroll_transition_calls{0};
  int ensure_ui_anim_poller_calls{0};
  int set_ui_anim_poller_calls{0};
  bool last_ui_anim_poller_want{false};
  int schedule_throttled_disp_update_calls{0};
  int on_boot_sync_settled_calls{0};

  int sync_audio_hw_calls{0};
  int last_audio_hw_hint{0};
  int apply_wake_word_sensitivities_calls{0};
  int cycle_primary_wake_word_calls{0};
  int start_va_calls{0};
  int cancel_va_calls{0};
  int abort_va_calls{0};
  int preempt_va_for_alert_calls{0};
  int play_alarm_sound_calls{0};
  int stop_alarm_sound_calls{0};
  int play_alert_chime_calls{0};
  int stop_alert_chime_calls{0};
  latter_core::AlertChimeId last_chime_id{latter_core::AlertChimeId::Notify};
  int play_game_sfx_calls{0};
  int last_sfx_id{0};
  int resume_music_after_va_calls{0};
  int media_idle_finish_calls{0};
  int set_local_volume_calls{0};
  int set_local_speaker_vol_pct_calls{0};
  int pause_local_mp_calls{0};
  int toggle_ha_music_calls{0};
  int clear_ha_music_queue_calls{0};
  int step_music_local_volume_pct_calls{0};
  int last_music_vol_pct{0};
  int play_music_slot_calls{0};
  int last_music_slot{0};
  int speaker_activate_target_calls{0};
  bool last_speaker_transfer{false};
  std::function<void(bool)> on_speaker_activate_target{};
  int speaker_join_target_calls{0};
  int speaker_unjoin_target_calls{0};
  int intercom_call_device_calls{0};
  std::string last_intercom_target{};
  int intercom_call_area_calls{0};
  int intercom_call_doorbell_calls{0};
  bool last_intercom_listen_only{false};
  int intercom_answer_call_calls{0};
  int intercom_decline_call_calls{0};
  int intercom_hangup_call_calls{0};
  int intercom_toggle_mute_calls{0};
  int intercom_set_ptt_calls{0};
  bool last_intercom_ptt_talking{false};
  int intercom_quick_reply_calls{0};
  int sync_intercom_call_audio_calls{0};
  int start_dictation_calls{0};
  latter_core::DictationTarget last_dictation_target{latter_core::DictationTarget::Calendar};

  int fetch_remote_art_debounced_calls{0};
  int stop_remote_art_fetch_calls{0};
  int fetch_wallpaper_debounced_calls{0};
  int stop_wallpaper_fetch_calls{0};
  int fetch_screensaver_photo_now_calls{0};
  int fetch_screensaver_photo_debounced_calls{0};
  int release_screensaver_photo_art_calls{0};
  int fetch_camera_snapshot_calls{0};
  int fetch_on_demand_camera_calls{0};
  int release_hidden_camera_calls{0};
  int sync_camera_stream_calls{0};
  int stop_camera_stream_calls{0};

  latter_core::RuntimeIdentity identity() const noexcept override {
    return {"latter-device", friendly.c_str(), fw_ver.c_str()};
  }
  latter_core::RuntimeLiveStatus live_status() const noexcept override {
    latter_core::RuntimeLiveStatus st{};
    st.panel_is_on = panel_on;
    st.mww_running = mww_running;
    st.va_running = va_running;
    st.local_mp_playing = local_mp_playing;
    st.local_mp_paused = local_mp_paused;
    st.speaker_enabled = spk_enabled;
    st.speaker_busy = spk_busy;
    st.tts_active = tts_active;
    st.announcement_running = ann_running;
    st.home_wallpaper_loaded = home_wp_loaded;
    st.local_mp_volume = local_mp_vol;
    return st;
  }
  void query_system_strings(std::string &fw_l, std::string &fw_s, std::string &ww) const override {
    fw_l = fw_latest;
    fw_s.clear();
    ww = "None";
  }
  latter_core::RuntimeTimeSnapshot current_time() const noexcept override { return now_snap; }
  void fill_audio_hw_snapshot(latter_core::AudioHwSnapshot &out) const noexcept override { out = hw_snap; }

  void wake_to_active() noexcept override { ++wake_to_active_calls; }
  void turn_screen_off() noexcept override { ++turn_screen_off_calls; }
  void enter_screensaver(bool manual, bool refresh_only) noexcept override {
    ++enter_screensaver_calls;
    last_ss_manual = manual;
    last_ss_refresh_only = refresh_only;
  }
  void device_power_op(latter_core::DevicePowerOp op, latter_core::HibernateReason r) noexcept override {
    using Op = latter_core::DevicePowerOp;
    switch (op) {
      case Op::InstantHibernate: ++start_instant_hibernation_calls; last_hibernate_reason = r; break;
      case Op::HibernateCountdown: ++start_hibernation_countdown_calls; break;
      case Op::Restart: ++restart_device_calls; break;
      case Op::CheckFwUpdate: ++check_firmware_update_calls; break;
      case Op::TriggerFwUpdate: ++trigger_firmware_update_calls; break;
      case Op::PublishTelemetry: ++publish_device_telemetry_calls; break;
      case Op::EnableBleProfLog: ++set_ble_profile_logging_calls; last_ble_prof_log = true; break;
      case Op::DisableBleProfLog: ++set_ble_profile_logging_calls; last_ble_prof_log = false; break;
      case Op::BootSyncSettled: ++on_boot_sync_settled_calls; break;
      case Op::ScheduleThrottledDispUpdate: ++schedule_throttled_disp_update_calls; break;
    }
  }
  void apply_power_policy() noexcept override { ++apply_power_policy_calls; }
  void sync_display_brightness(bool preview_skip_publish) noexcept override {
    ++sync_display_brightness_calls;
    last_sync_bri_preview = preview_skip_publish;
    if (on_sync_display_brightness) on_sync_display_brightness();
  }
  void publish_display_state() noexcept override {
    ++publish_display_state_calls;
    if (on_publish_display_state) on_publish_display_state();
  }
  void apply_device_prefs_effects(uint32_t) noexcept override { ++apply_device_prefs_effects_calls; }
  void dismiss_notification(uint32_t, latter_core::AlertDismissReason reason) noexcept override {
    ++dismiss_notification_calls;
    last_dismiss_reason = reason;
  }
  void toggle_find_my(uint32_t) noexcept override { ++toggle_find_my_calls; }
  void menu_scroll_transition(uint32_t) noexcept override { ++menu_scroll_transition_calls; }
  void set_ui_anim_poller(bool want) noexcept override {
    ++set_ui_anim_poller_calls;
    last_ui_anim_poller_want = want;
    if (want) ++ensure_ui_anim_poller_calls;
  }

  void sync_audio_hw(int hint_flags) noexcept override {
    ++sync_audio_hw_calls;
    last_audio_hw_hint = hint_flags;
  }
  void va_op(latter_core::VaRuntimeOp op) noexcept override {
    using Op = latter_core::VaRuntimeOp;
    switch (op) {
      case Op::Start: ++start_va_calls; break;
      case Op::Cancel: ++cancel_va_calls; break;
      case Op::Abort: ++abort_va_calls; break;
      case Op::PreemptForAlert: ++preempt_va_for_alert_calls; break;
      case Op::ResumeMusicAfter: ++resume_music_after_va_calls; break;
      case Op::MediaIdleFinish: ++media_idle_finish_calls; break;
      case Op::ApplyWakeWordSensitivities: ++apply_wake_word_sensitivities_calls; break;
      case Op::CyclePrimaryWakeWord: ++cycle_primary_wake_word_calls; break;
    }
  }
  void sound_op(latter_core::SoundRuntimeOp op, int arg) noexcept override {
    using Op = latter_core::SoundRuntimeOp;
    switch (op) {
      case Op::PlayAlarm: ++play_alarm_sound_calls; break;
      case Op::StopAlarm: ++stop_alarm_sound_calls; break;
      case Op::PlayChime: ++play_alert_chime_calls; last_chime_id = static_cast<latter_core::AlertChimeId>(arg); break;
      case Op::StopChime: ++stop_alert_chime_calls; break;
      case Op::PlayGameSfx: ++play_game_sfx_calls; last_sfx_id = arg; break;
    }
  }
  void set_local_volume(float, bool, bool) noexcept override { ++set_local_volume_calls; }
  void music_op(latter_core::MusicRuntimeOp op, int arg, uint32_t) noexcept override {
    using Op = latter_core::MusicRuntimeOp;
    switch (op) {
      case Op::PauseLocal: ++pause_local_mp_calls; break;
      case Op::ToggleHaMusic: ++toggle_ha_music_calls; break;
      case Op::ClearHaQueue: ++clear_ha_music_queue_calls; break;
      case Op::StepLocalVolPct: ++step_music_local_volume_pct_calls; last_music_vol_pct = arg; break;
      case Op::SetLocalSpeakerPct: ++set_local_speaker_vol_pct_calls; break;
      case Op::PlaySlot: ++play_music_slot_calls; last_music_slot = arg; break;
      case Op::SpeakerActivate:
        ++speaker_activate_target_calls;
        last_speaker_transfer = (arg != 0);
        if (on_speaker_activate_target) on_speaker_activate_target(last_speaker_transfer);
        break;
      case Op::SpeakerJoin: ++speaker_join_target_calls; break;
      case Op::SpeakerUnjoin: ++speaker_unjoin_target_calls; break;
    }
  }
  void intercom_op(latter_core::IntercomRuntimeOp op, std::string_view target, bool flag, uint32_t) noexcept override {
    using Op = latter_core::IntercomRuntimeOp;
    switch (op) {
      case Op::CallDevice: ++intercom_call_device_calls; last_intercom_target.assign(target); break;
      case Op::CallArea: ++intercom_call_area_calls; last_intercom_target.assign(target); break;
      case Op::CallDoorbell: ++intercom_call_doorbell_calls; last_intercom_listen_only = flag; break;
      case Op::Answer: ++intercom_answer_call_calls; break;
      case Op::Decline: ++intercom_decline_call_calls; break;
      case Op::Hangup: ++intercom_hangup_call_calls; break;
      case Op::ToggleMute: ++intercom_toggle_mute_calls; break;
      case Op::SetPtt: ++intercom_set_ptt_calls; last_intercom_ptt_talking = flag; break;
      case Op::QuickReply: ++intercom_quick_reply_calls; break;
      case Op::SyncCallAudio: ++sync_intercom_call_audio_calls; break;
    }
  }
  void start_dictation(latter_core::DictationTarget target) noexcept override {
    ++start_dictation_calls;
    last_dictation_target = target;
  }

  void media_fetch_op(latter_core::MediaFetchOp op) noexcept override {
    using Op = latter_core::MediaFetchOp;
    switch (op) {
      case Op::FetchRemoteArtDebounced: ++fetch_remote_art_debounced_calls; break;
      case Op::StopRemoteArtFetch: ++stop_remote_art_fetch_calls; break;
      case Op::FetchWallpaperDebounced: ++fetch_wallpaper_debounced_calls; break;
      case Op::StopWallpaperFetch: ++stop_wallpaper_fetch_calls; break;
      case Op::FetchScreensaverPhotoNow: ++fetch_screensaver_photo_now_calls; break;
      case Op::FetchScreensaverPhotoDebounced: ++fetch_screensaver_photo_debounced_calls; break;
      case Op::ReleaseScreensaverPhotoArt: ++release_screensaver_photo_art_calls; break;
      case Op::FetchCameraSnapshot: ++fetch_camera_snapshot_calls; break;
      case Op::FetchOnDemandCamera: ++fetch_on_demand_camera_calls; break;
      case Op::ReleaseHiddenCamera: ++release_hidden_camera_calls; break;
    }
  }
  void sync_camera_stream() noexcept override { ++sync_camera_stream_calls; }
  void stop_camera_stream() noexcept override { ++stop_camera_stream_calls; }
};

struct SpyUiBridge final : public latter_core::NullUiBridge {
  bool pin_pad_open_override{false};
  bool touch_active_override{false};
  uint32_t last_touch_override{0U};
  int mark_dirty_full_calls{0};
  int schedule_disp_calls{0};
  int schedule_coalesced_disp_calls{0};
  int schedule_band_calls{0};
  int last_band_y0{-1};
  int last_band_y1{-1};
  int schedule_quick_actions_vol_band_calls{0};
  int schedule_quick_actions_bri_band_calls{0};
  int schedule_music_vol_band_calls{0};
  int apply_theme_preset_calls{0};
  int navigate_home_calls{0};
  int navigate_to_start_screen_calls{0};
  int execute_device_ui_command_calls{0};
  std::string last_ui_cmd{};
  int scrub_security_modals_calls{0};
  int teardown_active_app_calls{0};
  int install_dynamic_mdi_icon_calls{0};
  int set_weather_sim_dirty_calls{0};
  int release_home_wallpaper_art_calls{0};
  int release_camera_snapshot_art_calls{0};

  bool invalidate_band(latter_core::UiBandTarget target, bool, int y0, int y1, uint32_t) noexcept override {
    using T = latter_core::UiBandTarget;
    switch (target) {
      case T::DirtyFullOnly:
        ++mark_dirty_full_calls;
#ifndef LATTER_HOST_CORE_ONLY
        latter_ui::mark_dirty_full();
#endif
        return true;
      case T::FullNow:
        ++schedule_disp_calls;
        return true;
      case T::FullCoalesced:
        ++schedule_coalesced_disp_calls;
        ++schedule_disp_calls;
        return true;
      case T::CustomY:
      case T::VideoBand:
        ++schedule_band_calls;
        last_band_y0 = y0;
        last_band_y1 = y1;
        return true;
      case T::QuickActionsVol: ++schedule_quick_actions_vol_band_calls; return true;
      case T::QuickActionsBri: ++schedule_quick_actions_bri_band_calls; return true;
      case T::MusicVol: ++schedule_music_vol_band_calls; return true;
      default: return true;
    }
  }
  void apply_theme_preset(uint32_t) noexcept override { ++apply_theme_preset_calls; }
  void navigate_root(bool start_screen, uint32_t) noexcept override {
    if (start_screen) ++navigate_to_start_screen_calls;
    else ++navigate_home_calls;
  }
  void execute_device_ui_command(std::string_view cmd, uint32_t) noexcept override {
    ++execute_device_ui_command_calls;
    last_ui_cmd.assign(cmd.data(), cmd.size());
  }
  void scrub_security_modals(bool) noexcept override { ++scrub_security_modals_calls; }
  void teardown_active_app_for_sleep() noexcept override {
    ++teardown_active_app_calls;
#ifndef LATTER_HOST_CORE_ONLY
    for (size_t i = 0U; i < latter_ui::kAppModuleCount; ++i) {
      latter_ui::app_module(static_cast<int>(i)).on_sleep_teardown();
    }
#else
    latter_core::runtime_state().nav.active_game = 0;
#endif
  }
  bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept override {
    ++install_dynamic_mdi_icon_calls;
#ifndef LATTER_HOST_CORE_ONLY
    return latter_ui::mdi_install_dynamic_icon(hash, bytecode, len);
#else
    (void)hash;
    (void)bytecode;
    return len > 0U;
#endif
  }
  void trim_psram(latter_core::UiPsramTrimOp op, uint16_t, uint16_t) noexcept override {
    if (op == latter_core::UiPsramTrimOp::ReleaseHomeWallpaperArt) ++release_home_wallpaper_art_calls;
    else if (op == latter_core::UiPsramTrimOp::ReleaseCameraSnapshotArt) ++release_camera_snapshot_art_calls;
  }
  void ambient_sky_op(latter_core::UiSkyOp op, uint32_t) noexcept override {
    if (op == latter_core::UiSkyOp::SetWeatherSimDirty) ++set_weather_sim_dirty_calls;
  }
#ifndef LATTER_HOST_CORE_ONLY
  bool on_hardware_button(latter_core::HardwareButtonKind kind, uint32_t now_ms) noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).on_hardware_button(
        latter_ui::HardwareButtonEvent{kind, now_ms});
  }
  bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept override {
    auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).check_idle_timeout(rs, touch_idle_ms, now_ms);
  }
#else
  bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t) noexcept override {
    auto &rs = latter_core::runtime_state();
    if (rs.nav.gui_page == latter_core::PageId::GAMES && rs.nav.active_game > 0 && touch_idle_ms >= 180000U) {
      rs.nav.active_game = 0;
      return true;
    }
    return false;
  }
#endif
  bool query_flag(latter_core::UiQueryFlag flag, uint32_t now_ms) const noexcept override {
    using F = latter_core::UiQueryFlag;
    const auto &rs = latter_core::runtime_state();
    switch (flag) {
      case F::PinPadOpen:
#ifndef LATTER_HOST_CORE_ONLY
        return pin_pad_open_override || latter_ui::ui::pin_pad_state().open;
#else
        return pin_pad_open_override;
#endif
      case F::TouchActive:
#ifndef LATTER_HOST_CORE_ONLY
        return touch_active_override || latter_ui::touch_gesture().active;
#else
        return touch_active_override;
#endif
      case F::OnAnchorRoot: return true;
#ifndef LATTER_HOST_CORE_ONLY
      case F::ActiveAppNeedsAnim: return latter_ui::active_app_module(rs).needs_anim(rs, now_ms);
      case F::ActiveAppKeepsAwake: return latter_ui::active_app_module(rs).keeps_awake(rs);
      case F::ActiveAppNeedsImuGyro: return latter_ui::active_app_module(rs).needs_imu_gyro(rs);
      case F::ActiveAppNeedsAudioPath: return latter_ui::active_app_module(rs).needs_audio_path(rs);
#else
      case F::ActiveAppKeepsAwake:
        (void)now_ms;
        return rs.nav.gui_page == latter_core::PageId::GAMES && rs.nav.active_game > 0;
#endif
      default: return false;
    }
  }
  uint32_t last_touch_ms() const noexcept override {
#ifndef LATTER_HOST_CORE_ONLY
    return (last_touch_override != 0U) ? last_touch_override : latter_ui::touch_gesture().last_touch_ms;
#else
    return last_touch_override;
#endif
  }
  latter_core::UiMetrics metrics(bool, bool) const noexcept override {
    return {LATTER_SCREEN_W, LATTER_SCREEN_H, 210U};
  }
};

inline SpyLatterRuntime &spy_runtime() noexcept {
  static SpyLatterRuntime s{};
  return s;
}

inline SpyUiBridge &spy_ui_bridge() noexcept {
  static SpyUiBridge s{};
  return s;
}

inline void reset_test_spies() noexcept {
  spy_runtime() = SpyLatterRuntime{};
  spy_ui_bridge() = SpyUiBridge{};
  latter_core::set_latter_runtime(&spy_runtime());
  latter_core::set_ui_bridge(&spy_ui_bridge());
}

struct PanelSpec5 {
  const char *name;
  int w;
  int h;
  bool round;
  bool wearable;
  int corner_r;
  int ppi;
  bool chip_p4;
  int view_scale_pct;
  bool stationary;
};

inline constexpr PanelSpec5 kAllNinePanels[9] = {
    {"p4_320x480_rect",    320, 480, false, false,   0, 165, true,  145, false},
    {"s3_410x502_wrist",   410, 502, false, true,  116, 315, false, 100, false},
    {"s3_466x466_pocket",  466, 466, true,  false, 233, 266, false, 100, false},
    {"s3_480x480_mobile",  480, 480, false, false,  76, 313, false, 100, false},
    {"p4_720x720_desk",    720, 720, false, false,   0, 254, true,  145, true},
    {"s3_360x360_mini",    360, 360, true,  false, 180, 255, false, 100, false},
    {"p4_800x480_wide",    800, 480, false, false,   0, 187, true,  135, true},
    {"p4_1024x600_wall",  1024, 600, false, false,   0, 170, true,  145, true},
    {"p4_1280x800_tab",   1280, 800, false, false,   0, 149, true,  150, true},
};

inline std::string build_proto_json_packet(uint32_t epoch, uint32_t rev,
                                           std::string_view data_json_object) {
  std::string out;
  out.reserve(data_json_object.size() + 48U);
  latter_core::JsonWriter w(out);
  w.begin_object();
  w.kv_int("v", 1);
  w.kv_u32("e", epoch);
  w.kv_u32("r", rev);
  w.key("d");
  w.val_raw(data_json_object.empty() ? std::string_view("{}") : data_json_object);
  w.end_object();
  return out;
}

inline std::string build_proto_kv_packet(
    uint32_t epoch, uint32_t rev,
    std::initializer_list<std::pair<std::string_view, std::string_view>> str_fields,
    std::initializer_list<std::pair<std::string_view, std::string_view>> raw_fields = {}) {
  std::string data;
  latter_core::JsonWriter dw(data);
  dw.begin_object();
  for (const auto &kv : str_fields) {
    dw.kv_str(kv.first, kv.second);
  }
  for (const auto &kv : raw_fields) {
    dw.key(kv.first);
    dw.val_raw(kv.second);
  }
  dw.end_object();
  return build_proto_json_packet(epoch, rev, data);
}

inline std::string derive_test_pin_session_key(uint8_t seed_byte = 0x42U,
                                               std::string_view boot_id = "1001") {
  uint8_t psk[latter_rpc::kPinSessionKeyBytes]{};
  for (size_t i = 0; i < latter_rpc::kPinSessionKeyBytes; ++i) {
    psk[i] = static_cast<uint8_t>(seed_byte ^ static_cast<uint8_t>(i * 7U + 1U));
  }
  LATTER_CHECK(latter_rpc::derive_pin_session_key(psk, boot_id));
  return std::string(latter_rpc::detail::pin_session_state().key_id);
}

inline bool is_valid_utf8(std::string_view sv) {
  size_t i = 0;
  while (i < sv.size()) {
    const uint8_t b0 = static_cast<uint8_t>(sv[i]);
    if (b0 < 0x80U) {
      ++i;
    } else if ((b0 & 0xE0U) == 0xC0U) {
      if (i + 1 >= sv.size() || (static_cast<uint8_t>(sv[i + 1]) & 0xC0U) != 0x80U) return false;
      i += 2;
    } else if ((b0 & 0xF0U) == 0xE0U) {
      if (i + 2 >= sv.size() ||
          (static_cast<uint8_t>(sv[i + 1]) & 0xC0U) != 0x80U ||
          (static_cast<uint8_t>(sv[i + 2]) & 0xC0U) != 0x80U) {
        return false;
      }
      i += 3;
    } else if ((b0 & 0xF8U) == 0xF0U) {
      if (i + 3 >= sv.size() ||
          (static_cast<uint8_t>(sv[i + 1]) & 0xC0U) != 0x80U ||
          (static_cast<uint8_t>(sv[i + 2]) & 0xC0U) != 0x80U ||
          (static_cast<uint8_t>(sv[i + 3]) & 0xC0U) != 0x80U) {
        return false;
      }
      i += 4;
    } else {
      return false;
    }
  }
  return true;
}

inline latter_core::TouchFrame make_touch_frame(
    uint32_t ts_ms, std::initializer_list<latter_core::TouchPointState> pts) noexcept {
  latter_core::TouchFrame f{};
  f.ts_ms = ts_ms;
  for (const auto &pt : pts) {
    if (f.count < latter_core::TouchFrame::kMaxPoints) {
      f.points[f.count++] = pt;
    }
  }
  return f;
}

#ifndef LATTER_HOST_CORE_ONLY
inline latter_ui::UiColor decode_rgb888(uint16_t hw) noexcept {
  const uint16_t p = latter_ui::decode_hw_rgb565_raw(hw);
  const uint8_t r5 = static_cast<uint8_t>((p >> 11) & 0x1FU);
  const uint8_t g6 = static_cast<uint8_t>((p >> 5) & 0x3FU);
  const uint8_t b5 = static_cast<uint8_t>(p & 0x1FU);
  return latter_ui::UiColor{
      static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
      static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
      static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
  };
}

struct HostSurfaceFixture {
  std::vector<uint16_t> pixels;
  latter_ui::Rgb565Surface surf{};
  latter_ui::UiFrameContext ctx{};
  latter_ui::UiFrameContext base_ctx_{};

  HostSurfaceFixture()
      : pixels(static_cast<size_t>(latter_ui::SCREEN_W) * static_cast<size_t>(latter_ui::SCREEN_H), 0U) {
    surf = latter_ui::bind_host_surface(pixels.data(), latter_ui::SCREEN_W, latter_ui::SCREEN_H, 1);
    latter_ui::reset_clip_y_band();
    ctx.cx = latter_ui::SCREEN_CX;
    ctx.cy = latter_ui::SCREEN_CY;
    ctx.now_ms = 25000U;
    ctx.friendly_name = "Host Verify Display";
    ctx.fw_version = "0.9.0";
    ctx.now.year = 2026;
    ctx.now.month = 11;
    ctx.now.day_of_month = 21;
    ctx.now.day_of_week = 7;  // Saturday
    ctx.now.day_of_year = 325;
    ctx.now.hour = 14;
    ctx.now.minute = 35;
    ctx.now.second = 20;
    ctx.now.timestamp = 1795271720LL;
    // Exact subset glyph allowlists mirrored from modules/gui.yaml (enforced by ui_checks.py).
    static constexpr const char *kHostSubsetFontTime = "0123456789:.- \xC2\xB0%\xE2\x80\x94";
    static constexpr const char *kHostSubsetFontChronoTime = "0123456789:.- sAMP\xC2\xB0%\xE2\x80\x94";
    static constexpr const char *kHostSubsetFontGamesTitle = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:.-\xE2\x80\xA2!";
    static constexpr const char *kHostSubsetFontAmbientTime = "0123456789:-\xE2\x80\x94";
    static constexpr const char *kHostSubsetFontAmbientDate =
        " ,0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\xE2\x80\x94";
    static constexpr const char *kHostSubsetFontHomeWeather =
        " !&-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\xC2\xB0\xE2\x80\xA2\xE2\x80\x94\xE2\x80\xA6";
    ctx.font_time = latter_ui::make_host_font(latter_ui::kAutoFonts.time, kHostSubsetFontTime);
    ctx.font_chrono_time = latter_ui::make_host_font(latter_ui::kAutoFonts.chrono, kHostSubsetFontChronoTime);
    ctx.font_date = latter_ui::make_host_font(latter_ui::kAutoFonts.date);
    ctx.font_btn_bold = latter_ui::make_host_font(latter_ui::kAutoFonts.btn_bold);
    ctx.font_small = latter_ui::make_host_font(latter_ui::kAutoFonts.small);
    ctx.font_micro = latter_ui::make_host_font(latter_ui::kAutoFonts.micro);
    ctx.font_games_title = latter_ui::make_host_font(latter_ui::kAutoFonts.games, kHostSubsetFontGamesTitle);
    ctx.font_ambient_time = latter_ui::make_host_font(latter_ui::kAutoFonts.ambient_time, kHostSubsetFontAmbientTime);
    ctx.font_ambient_date = latter_ui::make_host_font(latter_ui::kAutoFonts.ambient_date, kHostSubsetFontAmbientDate);
    ctx.font_home_weather = latter_ui::make_host_font(latter_ui::kAutoFonts.home_weather, kHostSubsetFontHomeWeather);
    base_ctx_ = ctx;
  }

  ~HostSurfaceFixture() {
    latter_ui::reset_clip_y_band();
    latter_ui::active_frame_buf16() = nullptr;
  }

  void reset(int endian_mode = 1) {
    surf = latter_ui::bind_host_surface(pixels.data(), latter_ui::SCREEN_W, latter_ui::SCREEN_H, endian_mode);
    ctx = base_ctx_;
    latter_ui::reset_clip_y_band();
    latter_ui::dirty_band() = latter_ui::DirtyBandTracker{};
    latter_ui::frame_hits().clear();
    latter_ui::backdrop_active() = false;
    latter_ui::backdrop_max_lum_q8() = 256;
    fill(0U);
  }

  void fill(uint16_t val = 0U) {
    std::fill(pixels.begin(), pixels.end(), val);
    latter_ui::frame_base_begin();
  }

  void prime_full_frame(int page_id, uint32_t takeover_sig = 0U, uint16_t clear_val = 0U) {
    fill(clear_val);
    latter_ui::reset_clip_y_band();
    latter_ui::dirty_band() = latter_ui::DirtyBandTracker{};
    (void)latter_ui::dirty_band().begin_frame(
        page_id, latter_ui::compute_active_subpage_id(), takeover_sig, true);
    latter_ui::frame_hits().clear();
  }

  void render_page_full(int page_id, uint16_t clear_val = 0U) {
    latter_core::runtime_state().nav.gui_page = page_id;
    prime_full_frame(page_id, 0U, clear_val);
    latter_ui::render_active_page(surf, ctx);
  }

  size_t count_nonzero() const noexcept {
    size_t nz = 0U;
    for (uint16_t px : pixels) {
      if (px != 0U) ++nz;
    }
    return nz;
  }
};

inline HostSurfaceFixture &shared_ui_fixture(int endian_mode = 1) {
  static HostSurfaceFixture s_fix{};
  s_fix.reset(endian_mode);
  return s_fix;
}

inline void tap_point(latter_ui::TouchGestureEngine &eng, int x, int y,
                      uint32_t ts_ms, uint32_t hold_ms = 35U) {
  eng.on_touch_down(x, y, ts_ms);
  eng.on_touch_up(ts_ms + hold_ms);
}

inline const latter_ui::HitRegion *tap_hit(latter_ui::TouchGestureEngine &eng,
                                           const latter_ui::HitRegion *r,
                                           uint32_t ts_ms, uint32_t hold_ms = 35U) {
  LATTER_CHECK(r != nullptr);
  tap_point(eng, r->cx(), r->cy(), ts_ms, hold_ms);
  return r;
}

inline const latter_ui::HitRegion *tap_wid(latter_ui::TouchGestureEngine &eng,
                                           uint16_t wid, uint32_t ts_ms,
                                           uint32_t hold_ms = 35U) {
  return tap_hit(eng, latter_ui::frame_hits().find_by_id(wid), ts_ms, hold_ms);
}

inline const latter_ui::HitRegion *tap_slot(
    latter_ui::TouchGestureEngine &eng, uint16_t wid, int8_t slot, uint32_t ts_ms,
    latter_ui::WidgetPart part = latter_ui::WidgetPart::Primary, uint32_t hold_ms = 35U) {
  return tap_hit(eng, latter_ui::frame_hits().find_by_slot_part(wid, slot, part), ts_ms, hold_ms);
}

inline const latter_ui::HitRegion *tap_param(latter_ui::TouchGestureEngine &eng,
                                             uint16_t wid, int16_t param,
                                             uint32_t ts_ms, uint32_t hold_ms = 35U) {
  return tap_hit(eng, latter_ui::frame_hits().find_by_id_param(wid, param), ts_ms, hold_ms);
}

inline void drag_points(latter_ui::TouchGestureEngine &eng, int x0, int y0,
                        int x1, int y1, uint32_t ts_ms,
                        uint32_t move_dt_ms = 40U, uint32_t up_dt_ms = 60U) {
  eng.on_touch_down(x0, y0, ts_ms);
  eng.on_touch_move(x1, y1, ts_ms + move_dt_ms);
  eng.on_touch_up(ts_ms + up_dt_ms);
}

void populate_rich_host_state(latter_ui::UiFrameContext &ctx);
void assert_rendered_frame_invariants(const HostSurfaceFixture &fix, const char *label);
void render_page_full_and_check(HostSurfaceFixture &fix, int page_id, const char *label);
void verify_scissor_band_isolation(HostSurfaceFixture &fix, int page_id, int y0, int y1);
const std::vector<uint8_t> &synthetic_jazzy_lpk2_pack();
#endif

// Core Host Binary suites
void run_json_fuzz_tests();
void run_nvs_tlv_migration_tests();
void run_protocol_rpc_tests();
void run_state_prefs_nvs_tests();
void run_intercom_audio_tests();
void run_power_audio_hal_tests();
void run_beacon_vhci_tests();

// 9-Geometry UI Host Binary suites
void run_ui_layout_compositor_tests();
void run_ui_pages_9geom_tests();
void run_ui_weather_sky_tests();
void run_ui_clocks_and_va_tests();
void run_touch_engine_tests();
void run_pages_apps_tests();
void run_showcase_nav_tests();
void run_mdi_plus_tests();
void run_games_tests();
void run_tile_grid_tests();
void run_page_music_tests();

}  // namespace latter_test
