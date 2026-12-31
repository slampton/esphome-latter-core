#pragma once

// ==============================================================================
// Latter Core — Shared C++20 Multi-TU Host Test Harness (tests/host/test_harness.h)
// Zero unity-build `#include "*.cpp"` hacks; links cleanly against compiled
// latter_core + latter_ui TUs across all 5 canonical panel geometries.
// ==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <sstream>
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
#include "../../include/latter_touch_types.h"
#include "../../include/hal/hal_registry.h"
#include "../../include/state/device_runtime_state.h"
#include "../../include/state/state_nvs_snapshot.h"
#include "../../include/ui_app_module.h"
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

#define LATTER_CHECK(expr)                                                                         \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      std::fprintf(stderr, "[HOST TEST FAIL] %s:%d: %s\n", __FILE__, __LINE__, #expr);             \
      std::exit(1);                                                                                \
    }                                                                                              \
  } while (false)

namespace latter_test {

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

struct SpyLatterRuntime final : public latter_core::NullLatterRuntime {
  // Configurable live hardware queries
  bool panel_on{true};
  float panel_bri{0.8f};
  bool wifi_up{false};
  bool mww_running{false};
  bool va_running{false};
  bool local_mp_playing{false};
  bool local_mp_paused{false};
  bool local_mp_announcing{false};
  bool local_mp_not_idle{false};
  float local_mp_vol{0.6f};
  bool spk_enabled{false};
  bool spk_busy{false};
  bool tts_active{false};
  bool ann_running{false};
  bool home_wp_loaded{false};
  bool ss_photo_loaded{false};
  bool cam_snap_loaded{false};
  std::string friendly{"Host Verify Display"};
  std::string fw_ver{"0.9.0"};
  std::string fw_latest{};
  latter_core::RuntimeTimeSnapshot now_snap{};
  latter_core::AudioHwSnapshot hw_snap{};

  // Recorded action counters & last arguments
  int note_wake_reason_calls{0};
  latter_core::WakeReason last_wake_reason{latter_core::WakeReason::OTHER};
  int wake_to_active_calls{0};
  int turn_screen_off_calls{0};
  int enter_screensaver_calls{0};
  bool last_ss_manual{false};
  bool last_ss_refresh_only{false};
  int apply_power_policy_calls{0};
  int sync_display_brightness_calls{0};
  bool last_sync_bri_preview{false};
  std::function<void()> on_sync_display_brightness{};
  int apply_panel_brightness_output_calls{0};
  float last_panel_bri_out{0.0f};
  int publish_display_state_calls{0};
  std::function<void()> on_publish_display_state{};
  int publish_device_telemetry_calls{0};
  int start_instant_hibernation_calls{0};
  latter_core::HibernateReason last_hibernate_reason{latter_core::HibernateReason::OTHER};
  int start_hibernation_countdown_calls{0};
  int enter_deep_sleep_calls{0};
  int restart_device_calls{0};
  int factory_reset_device_calls{0};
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

  int sync_output_volume_calls{0};
  int last_output_vol_mode{0};
  int sync_audio_hw_calls{0};
  int last_audio_hw_hint{0};
  int apply_wake_word_sensitivities_calls{0};
  int stop_mww_calls{0};
  int cycle_primary_wake_word_calls{0};
  int start_va_calls{0};
  int toggle_va_calls{0};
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
  int stop_local_mp_calls{0};
  int clear_local_track_meta_calls{0};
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
  int stop_doorbell_audio_calls{0};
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
  int stop_and_release_all_fetchers_calls{0};

  const char *friendly_name() const noexcept override { return friendly.c_str(); }
  const char *fw_version() const noexcept override { return fw_ver.c_str(); }
  std::string fw_latest_version() const override { return fw_latest; }
  latter_core::RuntimeTimeSnapshot current_time() const noexcept override { return now_snap; }
  bool panel_is_on() const noexcept override { return panel_on; }
  float panel_brightness() const noexcept override { return panel_bri; }
  bool wifi_connected() const noexcept override { return wifi_up; }
  bool is_mww_running() const noexcept override { return mww_running; }
  bool is_va_running() const noexcept override { return va_running; }
  bool is_local_mp_playing() const noexcept override { return local_mp_playing; }
  bool is_local_mp_paused() const noexcept override { return local_mp_paused; }
  bool is_local_mp_announcing() const noexcept override { return local_mp_announcing; }
  bool is_local_mp_not_idle() const noexcept override { return local_mp_not_idle; }
  float local_mp_volume() const noexcept override { return local_mp_vol; }
  bool is_speaker_enabled() const noexcept override { return spk_enabled; }
  bool is_speaker_busy() const noexcept override { return spk_busy; }
  bool is_tts_active() const noexcept override { return tts_active; }
  bool is_announcement_running() const noexcept override { return ann_running; }
  bool home_wallpaper_loaded() const noexcept override { return home_wp_loaded; }
  bool screensaver_photo_loaded() const noexcept override { return ss_photo_loaded; }
  bool camera_snapshot_loaded() const noexcept override { return cam_snap_loaded; }
  void fill_audio_hw_snapshot(latter_core::AudioHwSnapshot &out) const noexcept override { out = hw_snap; }

  void note_wake_reason(latter_core::WakeReason r) noexcept override {
    ++note_wake_reason_calls;
    last_wake_reason = r;
  }
  void wake_to_active() noexcept override { ++wake_to_active_calls; }
  void turn_screen_off() noexcept override { ++turn_screen_off_calls; }
  void enter_screensaver(bool manual, bool refresh_only) noexcept override {
    ++enter_screensaver_calls;
    last_ss_manual = manual;
    last_ss_refresh_only = refresh_only;
  }
  void apply_power_policy() noexcept override { ++apply_power_policy_calls; }
  void sync_display_brightness(bool preview_skip_publish) noexcept override {
    ++sync_display_brightness_calls;
    last_sync_bri_preview = preview_skip_publish;
    if (on_sync_display_brightness) on_sync_display_brightness();
  }
  void apply_panel_brightness_output(float st) noexcept override {
    ++apply_panel_brightness_output_calls;
    last_panel_bri_out = st;
  }
  void publish_display_state() noexcept override {
    ++publish_display_state_calls;
    if (on_publish_display_state) on_publish_display_state();
  }
  void publish_device_telemetry() noexcept override { ++publish_device_telemetry_calls; }
  void start_instant_hibernation(latter_core::HibernateReason r) noexcept override {
    ++start_instant_hibernation_calls;
    last_hibernate_reason = r;
  }
  void start_hibernation_countdown() noexcept override { ++start_hibernation_countdown_calls; }
  void enter_deep_sleep() noexcept override { ++enter_deep_sleep_calls; }
  void restart_device() noexcept override { ++restart_device_calls; }
  void factory_reset_device() noexcept override { ++factory_reset_device_calls; }
  void check_firmware_update() noexcept override { ++check_firmware_update_calls; }
  void trigger_firmware_update() noexcept override { ++trigger_firmware_update_calls; }
  void set_ble_profile_logging(bool enabled) noexcept override {
    ++set_ble_profile_logging_calls;
    last_ble_prof_log = enabled;
  }
  void apply_device_prefs_effects(uint32_t) noexcept override { ++apply_device_prefs_effects_calls; }
  void dismiss_notification(uint32_t, latter_core::AlertDismissReason reason) noexcept override {
    ++dismiss_notification_calls;
    last_dismiss_reason = reason;
  }
  void toggle_find_my(uint32_t) noexcept override { ++toggle_find_my_calls; }
  void menu_scroll_transition(uint32_t) noexcept override { ++menu_scroll_transition_calls; }
  void ensure_ui_anim_poller() noexcept override { ++ensure_ui_anim_poller_calls; }
  void set_ui_anim_poller(bool want) noexcept override {
    ++set_ui_anim_poller_calls;
    last_ui_anim_poller_want = want;
  }
  void schedule_throttled_disp_update() noexcept override { ++schedule_throttled_disp_update_calls; }
  void on_boot_sync_settled(uint32_t) noexcept override { ++on_boot_sync_settled_calls; }

  void sync_output_volume(int mode_hint) noexcept override {
    ++sync_output_volume_calls;
    last_output_vol_mode = mode_hint;
  }
  void sync_audio_hw(int hint_flags) noexcept override {
    ++sync_audio_hw_calls;
    last_audio_hw_hint = hint_flags;
  }
  void apply_wake_word_sensitivities() noexcept override { ++apply_wake_word_sensitivities_calls; }
  void stop_mww() noexcept override { ++stop_mww_calls; }
  void cycle_primary_wake_word() noexcept override { ++cycle_primary_wake_word_calls; }
  void start_va() noexcept override { ++start_va_calls; }
  void toggle_va() noexcept override { ++toggle_va_calls; }
  void cancel_va() noexcept override { ++cancel_va_calls; }
  void abort_va() noexcept override { ++abort_va_calls; }
  void preempt_va_for_alert() noexcept override { ++preempt_va_for_alert_calls; }
  void play_alarm_sound() noexcept override { ++play_alarm_sound_calls; }
  void stop_alarm_sound() noexcept override { ++stop_alarm_sound_calls; }
  void play_alert_chime(latter_core::AlertChimeId cid) noexcept override {
    ++play_alert_chime_calls;
    last_chime_id = cid;
  }
  void stop_alert_chime() noexcept override { ++stop_alert_chime_calls; }
  void play_game_sfx(int sfx_id) noexcept override {
    ++play_game_sfx_calls;
    last_sfx_id = sfx_id;
  }
  void resume_music_after_va() noexcept override { ++resume_music_after_va_calls; }
  void media_idle_finish() noexcept override { ++media_idle_finish_calls; }
  void set_local_volume(float, bool, bool) noexcept override { ++set_local_volume_calls; }
  void set_local_speaker_vol_pct(int) noexcept override { ++set_local_speaker_vol_pct_calls; }
  void pause_local_mp() noexcept override { ++pause_local_mp_calls; }
  void stop_local_mp() noexcept override { ++stop_local_mp_calls; }
  void clear_local_track_meta() noexcept override { ++clear_local_track_meta_calls; }
  void toggle_ha_music(uint32_t) noexcept override { ++toggle_ha_music_calls; }
  void clear_ha_music_queue(uint32_t) noexcept override { ++clear_ha_music_queue_calls; }
  void step_music_local_volume_pct(int vol_pct) noexcept override {
    ++step_music_local_volume_pct_calls;
    last_music_vol_pct = vol_pct;
  }
  void play_music_slot(int slot, uint32_t) noexcept override {
    ++play_music_slot_calls;
    last_music_slot = slot;
  }
  void speaker_activate_target(bool transfer, uint32_t) noexcept override {
    ++speaker_activate_target_calls;
    last_speaker_transfer = transfer;
    if (on_speaker_activate_target) on_speaker_activate_target(transfer);
  }
  void speaker_join_target(uint32_t) noexcept override { ++speaker_join_target_calls; }
  void speaker_unjoin_target(uint32_t) noexcept override { ++speaker_unjoin_target_calls; }
  void stop_doorbell_audio() noexcept override { ++stop_doorbell_audio_calls; }
  void intercom_call_device(std::string_view target_slug, uint32_t) noexcept override {
    ++intercom_call_device_calls;
    last_intercom_target = std::string(target_slug);
  }
  void intercom_call_area(std::string_view area_id, uint32_t) noexcept override {
    ++intercom_call_area_calls;
    last_intercom_target = std::string(area_id);
  }
  void intercom_call_doorbell(bool listen_only, uint32_t) noexcept override {
    ++intercom_call_doorbell_calls;
    last_intercom_listen_only = listen_only;
  }
  void intercom_answer_call(uint32_t) noexcept override { ++intercom_answer_call_calls; }
  void intercom_decline_call(uint32_t) noexcept override { ++intercom_decline_call_calls; }
  void intercom_hangup_call(uint32_t) noexcept override { ++intercom_hangup_call_calls; }
  void intercom_toggle_mute(uint32_t) noexcept override { ++intercom_toggle_mute_calls; }
  void intercom_set_ptt(bool talking, uint32_t) noexcept override {
    ++intercom_set_ptt_calls;
    last_intercom_ptt_talking = talking;
  }
  void intercom_quick_reply(std::string_view, uint32_t) noexcept override {
    ++intercom_quick_reply_calls;
  }
  void sync_intercom_call_audio(uint32_t) noexcept override { ++sync_intercom_call_audio_calls; }
  void start_dictation(latter_core::DictationTarget target) noexcept override {
    ++start_dictation_calls;
    last_dictation_target = target;
  }

  void fetch_remote_art_debounced() noexcept override { ++fetch_remote_art_debounced_calls; }
  void stop_remote_art_fetch() noexcept override { ++stop_remote_art_fetch_calls; }
  void fetch_wallpaper_debounced() noexcept override { ++fetch_wallpaper_debounced_calls; }
  void stop_wallpaper_fetch() noexcept override { ++stop_wallpaper_fetch_calls; }
  void fetch_screensaver_photo_now() noexcept override { ++fetch_screensaver_photo_now_calls; }
  void fetch_screensaver_photo_debounced() noexcept override { ++fetch_screensaver_photo_debounced_calls; }
  void release_screensaver_photo_art() noexcept override { ++release_screensaver_photo_art_calls; }
  void fetch_camera_snapshot() noexcept override { ++fetch_camera_snapshot_calls; }
  void fetch_on_demand_camera() noexcept override { ++fetch_on_demand_camera_calls; }
  void release_hidden_camera() noexcept override { ++release_hidden_camera_calls; }
  void sync_camera_stream() noexcept override { ++sync_camera_stream_calls; }
  void stop_camera_stream() noexcept override { ++stop_camera_stream_calls; }
  void stop_and_release_all_fetchers(bool) noexcept override { ++stop_and_release_all_fetchers_calls; }
};

struct SpyUiBridge final : public latter_core::NullUiBridge {
  bool pin_pad_open_override{false};
  bool touch_active_override{false};
  uint32_t last_touch_override{0U};
  int mark_dirty_full_calls{0};
  int schedule_disp_calls{0};
  int schedule_coalesced_disp_calls{0};
  int schedule_anim_disp_calls{0};
  int request_anim_disp_calls{0};
  int schedule_band_calls{0};
  int last_band_y0{-1};
  int last_band_y1{-1};
  int schedule_quick_actions_vol_band_calls{0};
  int schedule_quick_actions_bri_band_calls{0};
  int schedule_music_vol_band_calls{0};
  int schedule_timer_band_calls{0};
  int schedule_alarm_blink_band_calls{0};
  int schedule_home_activity_band_calls{0};
  int apply_theme_preset_calls{0};
  int navigate_home_calls{0};
  int navigate_to_start_screen_calls{0};
  int execute_device_ui_command_calls{0};
  std::string last_ui_cmd{};
  int scrub_security_modals_calls{0};
  int teardown_active_app_calls{0};
  int install_dynamic_mdi_icon_calls{0};
  int set_weather_sim_dirty_calls{0};
  int cancel_ambient_weather_step_calls{0};
  int release_remote_album_art_calls{0};
  int release_home_wallpaper_art_calls{0};
  int release_screensaver_photo_art_buf_calls{0};
  int release_camera_snapshot_art_calls{0};

  void mark_dirty_full() noexcept override {
    ++mark_dirty_full_calls;
    latter_ui::mark_dirty_full();
  }
  void schedule_disp_update() noexcept override { ++schedule_disp_calls; }
  void schedule_coalesced_disp_update() noexcept override {
    ++schedule_coalesced_disp_calls;
    ++schedule_disp_calls;
  }
  void schedule_anim_disp_update() noexcept override { ++schedule_anim_disp_calls; }
  void request_anim_disp_update() noexcept override { ++request_anim_disp_calls; }
  void schedule_band_disp_update(int y0, int y1) noexcept override {
    ++schedule_band_calls;
    last_band_y0 = y0;
    last_band_y1 = y1;
  }
  void schedule_quick_actions_vol_band(uint32_t, bool) noexcept override {
    ++schedule_quick_actions_vol_band_calls;
  }
  void schedule_quick_actions_bri_band() noexcept override { ++schedule_quick_actions_bri_band_calls; }
  void schedule_music_vol_band(bool) noexcept override { ++schedule_music_vol_band_calls; }
  void schedule_timer_band() noexcept override { ++schedule_timer_band_calls; }
  void schedule_alarm_blink_band() noexcept override { ++schedule_alarm_blink_band_calls; }
  bool schedule_home_activity_band(bool, bool) noexcept override {
    ++schedule_home_activity_band_calls;
    return true;
  }
  void apply_theme_preset(uint32_t) noexcept override { ++apply_theme_preset_calls; }
  void navigate_home(uint32_t) noexcept override { ++navigate_home_calls; }
  void navigate_to_start_screen(uint32_t) noexcept override { ++navigate_to_start_screen_calls; }
  void execute_device_ui_command(std::string_view cmd, uint32_t) noexcept override {
    ++execute_device_ui_command_calls;
    last_ui_cmd.assign(cmd.data(), cmd.size());
  }
  void scrub_security_modals(bool) noexcept override { ++scrub_security_modals_calls; }
  void teardown_active_app_for_sleep() noexcept override {
    ++teardown_active_app_calls;
    for (size_t i = 0U; i < latter_ui::kAppModuleCount; ++i) {
      latter_ui::app_module(static_cast<int>(i)).on_sleep_teardown();
    }
  }
  bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept override {
    ++install_dynamic_mdi_icon_calls;
    return latter_ui::mdi_install_dynamic_icon(hash, bytecode, len);
  }
  bool on_hardware_button(latter_core::HardwareButtonKind kind, uint32_t now_ms) noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).on_hardware_button(
        latter_ui::HardwareButtonEvent{kind, now_ms});
  }
  bool active_app_needs_anim(uint32_t now_ms) const noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).needs_anim(rs, now_ms);
  }
  bool active_app_keeps_awake() const noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).keeps_awake(rs);
  }
  bool active_app_needs_imu_gyro() const noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).needs_imu_gyro(rs);
  }
  bool active_app_needs_audio_path() const noexcept override {
    const auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).needs_audio_path(rs);
  }
  bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept override {
    auto &rs = latter_core::runtime_state();
    return latter_ui::active_app_module(rs).check_idle_timeout(rs, touch_idle_ms, now_ms);
  }
  void set_weather_sim_dirty() noexcept override { ++set_weather_sim_dirty_calls; }
  void cancel_ambient_weather_step() noexcept override { ++cancel_ambient_weather_step_calls; }
  void release_remote_album_art() noexcept override { ++release_remote_album_art_calls; }
  void release_home_wallpaper_art() noexcept override { ++release_home_wallpaper_art_calls; }
  void release_screensaver_photo_art_buf() noexcept override { ++release_screensaver_photo_art_buf_calls; }
  void release_camera_snapshot_art() noexcept override { ++release_camera_snapshot_art_calls; }
  bool is_pin_pad_open() const noexcept override {
    return pin_pad_open_override || latter_ui::ui::pin_pad_state().open;
  }
  bool is_touch_active() const noexcept override {
    return touch_active_override || latter_ui::touch_gesture().active;
  }
  uint32_t last_touch_ms() const noexcept override {
    return (last_touch_override != 0U) ? last_touch_override : latter_ui::touch_gesture().last_touch_ms;
  }
  int screen_w() const noexcept override { return latter_ui::SCREEN_W; }
  int screen_h() const noexcept override { return latter_ui::SCREEN_H; }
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

inline constexpr PanelSpec5 kFlagshipPanels[5] = {
    {"p4_320x480_rect",   320, 480, false, false,   0, 165, true,  145, false},
    {"s3_410x502_wrist",  410, 502, false, true,  116, 315, false, 100, false},
    {"s3_466x466_pocket", 466, 466, true,  false, 233, 266, false, 100, false},
    {"s3_480x480_mobile", 480, 480, false, false,  76, 313, false, 100, false},
    {"p4_720x720_desk",   720, 720, false, false,   0, 254, true,  145, true},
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

inline std::filesystem::path host_test_dir() {
  return std::filesystem::path(__FILE__).parent_path();
}

inline std::string read_repo_file(const std::filesystem::path &rel_from_test_dir) {
  const auto target = host_test_dir() / rel_from_test_dir;
  std::ifstream ifs(target, std::ios::binary);
  if (!ifs.good()) {
    std::fprintf(stderr, "[HOST TEST FAIL] Missing repo file: %s\n", target.string().c_str());
    std::exit(1);
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  return oss.str();
}

inline std::string read_repo_files(std::initializer_list<const char *> rel_paths) {
  std::string out;
  for (const char *rel : rel_paths) {
    if (!out.empty()) out.push_back('\n');
    out += read_repo_file(rel);
  }
  return out;
}

inline std::string read_repo_glob(const std::filesystem::path &rel_dir,
                                  std::string_view prefix,
                                  std::string_view suffix) {
  const auto dir = host_test_dir() / rel_dir;
  LATTER_CHECK(std::filesystem::is_directory(dir));
  std::vector<std::filesystem::path> matched;
  for (const auto &entry : std::filesystem::directory_iterator(dir)) {
    if (!entry.is_regular_file()) continue;
    const std::string fname = entry.path().filename().string();
    if (!prefix.empty() && fname.rfind(prefix, 0) != 0U) continue;
    if (!suffix.empty() &&
        (fname.size() < suffix.size() ||
         std::string_view(fname).substr(fname.size() - suffix.size()) != suffix)) {
      continue;
    }
    matched.push_back(entry.path());
  }
  std::sort(matched.begin(), matched.end());
  LATTER_CHECK(!matched.empty());
  std::string out;
  for (const auto &p : matched) {
    if (!out.empty()) out.push_back('\n');
    std::ifstream ifs(p, std::ios::binary);
    LATTER_CHECK(ifs.good());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out += oss.str();
  }
  return out;
}

struct HostSurfaceFixture {
  std::vector<uint16_t> pixels;
  latter_ui::Rgb565Surface surf{};
  latter_ui::UiFrameContext ctx{};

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
    ctx.font_time = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.time, kHostSubsetFontTime);
    ctx.font_chrono_time = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.chrono, kHostSubsetFontChronoTime);
    ctx.font_date = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.date);
    ctx.font_btn_bold = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.btn_bold);
    ctx.font_small = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.small);
    ctx.font_micro = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.micro);
    ctx.font_games_title = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.games, kHostSubsetFontGamesTitle);
    ctx.font_ambient_time = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.ambient_time, kHostSubsetFontAmbientTime);
    ctx.font_ambient_date = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.ambient_date, kHostSubsetFontAmbientDate);
    ctx.font_home_weather = latter_ui::UiFontView::make_host_font(latter_ui::kAutoFonts.home_weather, kHostSubsetFontHomeWeather);
  }

  ~HostSurfaceFixture() {
    latter_ui::reset_clip_y_band();
    latter_ui::active_frame_buf16() = nullptr;
  }

  void fill(uint16_t val = 0U) {
    std::fill(pixels.begin(), pixels.end(), val);
    latter_ui::frame_base_begin();
  }
};

void run_json_fuzz_tests();
void run_nvs_tlv_migration_tests();
void run_protocol_rpc_tests();
void run_state_prefs_nvs_tests();
void run_power_audio_hal_tests();
void run_ui_layout_compositor_tests();
void run_ui_rgb565_5geom_tests();
void run_touch_engine_tests();
void run_pages_apps_tests();
void run_showcase_nav_tests();
void run_mdi_plus_tests();
void run_games_tests();
void run_tile_grid_tests();
void run_intercom_audio_tests();

}  // namespace latter_test
