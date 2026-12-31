#pragma once

// ==============================================================================
// Latter Core <-> UI Dependency Inversion Interfaces (include/latter_runtime_iface.h)
// ==============================================================================
// Pure C++20 leaf header (zero esphome/* and zero ui_*.h includes).
// Replaces all 3 legacy glue layers (AudioRuntimeHooks 43-fn-ptr bag, UiHostCmd
// 42-variant enum switch, and 13 boolean-struct effect interpreters) with direct,
// type-safe virtual dispatch between:
//   - ILatterRuntime (implemented by LatterRuntime in components/latter_core/)
//   - IUiBridge      (implemented by LatterUiBridge in components/latter_ui/)
// Both singletons default to zero-alloc Null* instances so host tests and
// stripped builds never dereference null pointers.
// ==============================================================================

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#if __has_include("latter_touch_types.h")
#include "latter_touch_types.h"
#else
#include "latter_touch_types.h"
#endif

namespace latter_core {

enum class AlertChimeId : uint8_t;
enum class AlertDismissReason : uint8_t {
  Other = 0,
  Timeout = 1,
  Touch = 2,
  Button = 3,
  Command = 4,
  Showcase = 5,
};

inline constexpr const char *alert_dismiss_reason_name(AlertDismissReason r) noexcept {
  switch (r) {
    case AlertDismissReason::Timeout:  return "timeout";
    case AlertDismissReason::Touch:    return "touch";
    case AlertDismissReason::Button:   return "button";
    case AlertDismissReason::Command:  return "cmd";
    case AlertDismissReason::Showcase: return "showcase";
    default:                           return "other";
  }
}

enum class HibernateReason : uint8_t { OTHER = 0, CRITICAL = 1, IDLE = 2, KEY = 3, BUTTON = 4 };
enum class WakeReason : uint8_t { TOUCH = 0, RAISE, CROWN, VOICE, NOTIFY, ALERT, MEDIA, OTHER, COUNT };
enum class HardwareButtonKind : uint8_t { Action = 0, CrownShort = 1 };
enum class DictationTarget : uint8_t;
struct AudioHwSnapshot;

struct RuntimeTimeSnapshot {
  bool valid{false};
  int year{2026};
  int month{1};
  int day{1};
  int hour{-1};
  int minute{-1};
  int second{0};
  int day_of_week{-1};  // 1=SUN .. 7=SAT
  uint32_t epoch{0U};

  constexpr bool is_valid() const noexcept { return valid; }
};

class ILatterRuntime {
 public:
  virtual ~ILatterRuntime() = default;

  // Identity, clock & live hardware queries
  virtual const char *device_name() const noexcept = 0;
  virtual const char *friendly_name() const noexcept = 0;
  virtual const char *fw_version() const noexcept = 0;
  virtual std::string fw_latest_version() const = 0;
  virtual std::string fw_release_summary() const = 0;
  virtual RuntimeTimeSnapshot current_time() const noexcept = 0;
  virtual bool panel_is_on() const noexcept = 0;
  virtual float panel_brightness() const noexcept = 0;
  virtual bool wifi_connected() const noexcept = 0;
  virtual float wifi_rssi() const noexcept = 0;
  virtual std::string_view wifi_ip_addr() const noexcept = 0;
  virtual bool ble_active() const noexcept = 0;
  virtual bool api_connected_with_state_sub() const noexcept = 0;
  virtual bool va_has_api_connection() const noexcept = 0;

  // Audio / media / wake-word live queries
  virtual bool is_mww_running() const noexcept = 0;
  virtual bool is_va_running() const noexcept = 0;
  virtual bool is_local_mp_playing() const noexcept = 0;
  virtual bool is_local_mp_paused() const noexcept = 0;
  virtual bool is_local_mp_announcing() const noexcept = 0;
  virtual bool is_local_mp_not_idle() const noexcept = 0;
  virtual float local_mp_volume() const noexcept = 0;
  virtual bool is_speaker_enabled() const noexcept = 0;
  virtual bool is_speaker_busy() const noexcept = 0;
  virtual bool is_tts_active() const noexcept = 0;
  virtual bool is_announcement_running() const noexcept = 0;
  virtual bool is_audio_busy_for_pm() const noexcept = 0;
  virtual bool is_resume_music_running() const noexcept = 0;
  virtual std::string primary_wake_word() const = 0;
  virtual bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept = 0;
  virtual int local_album_art_w() const noexcept = 0;
  virtual bool remote_art_fetch_running() const noexcept = 0;
  virtual bool home_wallpaper_loaded() const noexcept = 0;
  virtual bool screensaver_photo_loaded() const noexcept = 0;
  virtual bool camera_snapshot_loaded() const noexcept = 0;
  virtual void fill_audio_hw_snapshot(AudioHwSnapshot &out) const noexcept = 0;

  // Display, power, sleep & device lifecycle actions
  virtual void note_wake_reason(WakeReason reason) noexcept = 0;
  virtual void wake_to_active() noexcept = 0;
  virtual void turn_screen_off() noexcept = 0;
  virtual void enter_screensaver(bool manual, bool refresh_only = false) noexcept = 0;
  virtual void apply_power_policy() noexcept = 0;
  virtual void sync_display_brightness(bool preview_skip_publish = false) noexcept = 0;
  virtual void apply_panel_brightness_output(float state) noexcept = 0;
  virtual void publish_display_state() noexcept = 0;
  virtual void publish_device_telemetry() noexcept = 0;
  virtual void start_instant_hibernation(HibernateReason reason) noexcept = 0;
  virtual void start_hibernation_countdown() noexcept = 0;
  virtual void enter_deep_sleep() noexcept = 0;
  virtual void restart_device() noexcept = 0;
  virtual void factory_reset_device() noexcept = 0;
  virtual void check_firmware_update() noexcept = 0;
  virtual void trigger_firmware_update() noexcept = 0;
  virtual void set_ble_profile_logging(bool enabled) noexcept = 0;
  virtual void apply_device_prefs_effects(uint32_t now_ms) noexcept = 0;
  virtual void dismiss_notification(
      uint32_t now_ms, AlertDismissReason reason = AlertDismissReason::Other) noexcept = 0;
  virtual void toggle_find_my(uint32_t now_ms) noexcept = 0;
  virtual void menu_scroll_transition(uint32_t now_ms) noexcept = 0;
  virtual void ensure_ui_anim_poller() noexcept = 0;
  virtual void set_ui_anim_poller(bool want) noexcept = 0;
  virtual void schedule_throttled_disp_update() noexcept = 0;
  virtual void on_boot_sync_settled(uint32_t now_ms) noexcept = 0;

  // Audio, Voice Assistant, Media & Intercom actions
  virtual void sync_output_volume(int mode_hint = 0) noexcept = 0;
  virtual void sync_audio_hw(int hint_flags = 0) noexcept = 0;
  virtual void apply_wake_word_sensitivities() noexcept = 0;
  virtual void stop_mww() noexcept = 0;
  virtual void cycle_primary_wake_word() noexcept = 0;
  virtual void start_va() noexcept = 0;
  virtual void toggle_va() noexcept = 0;
  virtual void cancel_va() noexcept = 0;
  virtual void abort_va() noexcept = 0;
  virtual void preempt_va_for_alert() noexcept = 0;
  virtual void play_alarm_sound() noexcept = 0;
  virtual void stop_alarm_sound() noexcept = 0;
  virtual void play_alert_chime(AlertChimeId chime_id) noexcept = 0;
  virtual void stop_alert_chime() noexcept = 0;
  virtual void play_game_sfx(int sfx_id) noexcept = 0;
  virtual void resume_music_after_va() noexcept = 0;
  virtual void media_idle_finish() noexcept = 0;
  virtual void set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept = 0;
  virtual void set_local_speaker_vol_pct(int pct) noexcept = 0;
  virtual void pause_local_mp() noexcept = 0;
  virtual void stop_local_mp() noexcept = 0;
  virtual void clear_local_track_meta() noexcept = 0;
  virtual void toggle_ha_music(uint32_t now_ms) noexcept = 0;
  virtual void clear_ha_music_queue(uint32_t now_ms) noexcept = 0;
  virtual void step_music_local_volume_pct(int vol_pct) noexcept = 0;
  virtual void play_music_slot(int slot_1based, uint32_t now_ms) noexcept = 0;
  virtual void speaker_activate_target(bool transfer_queue, uint32_t now_ms) noexcept = 0;
  virtual void speaker_join_target(uint32_t now_ms) noexcept = 0;
  virtual void speaker_unjoin_target(uint32_t now_ms) noexcept = 0;
  virtual void stop_doorbell_audio() noexcept = 0;
  virtual void intercom_call_device(std::string_view target_slug, uint32_t now_ms) noexcept = 0;
  virtual void intercom_call_area(std::string_view area_id, uint32_t now_ms) noexcept = 0;
  virtual void intercom_call_doorbell(bool listen_only, uint32_t now_ms) noexcept = 0;
  virtual void intercom_answer_call(uint32_t now_ms) noexcept = 0;
  virtual void intercom_decline_call(uint32_t now_ms) noexcept = 0;
  virtual void intercom_hangup_call(uint32_t now_ms) noexcept = 0;
  virtual void intercom_toggle_mute(uint32_t now_ms) noexcept = 0;
  virtual void intercom_set_ptt(bool talking, uint32_t now_ms) noexcept = 0;
  virtual void intercom_quick_reply(std::string_view message, uint32_t now_ms) noexcept = 0;
  virtual void sync_intercom_call_audio(uint32_t now_ms) noexcept = 0;
  virtual void start_dictation(DictationTarget target) noexcept = 0;

  // Online art & camera fetchers
  virtual void fetch_remote_art_debounced() noexcept = 0;
  virtual void stop_remote_art_fetch() noexcept = 0;
  virtual void fetch_wallpaper_debounced() noexcept = 0;
  virtual void stop_wallpaper_fetch() noexcept = 0;
  virtual void fetch_screensaver_photo_now() noexcept = 0;
  virtual void fetch_screensaver_photo_debounced() noexcept = 0;
  virtual void release_screensaver_photo_art() noexcept = 0;
  virtual void fetch_camera_snapshot() noexcept = 0;
  virtual void fetch_on_demand_camera() noexcept = 0;
  virtual void release_hidden_camera() noexcept = 0;
  virtual void sync_camera_stream() noexcept = 0;
  virtual void stop_camera_stream() noexcept = 0;
  virtual void stop_and_release_all_fetchers(bool keep_wallpaper) noexcept = 0;

  // HAL hardware event callbacks (invoked by PMU / IMU / button drivers)
  virtual void on_pwr_key_press(uint32_t now_ms) noexcept = 0;
  virtual void on_pwr_key_release(uint32_t now_ms) noexcept = 0;
  virtual void on_usb_power_changed(bool usb_connected, uint32_t now_ms) noexcept = 0;
  virtual void on_battery_status_updated(bool is_charging, const char *charge_state_text,
                                         uint32_t now_ms) noexcept = 0;
  virtual void on_battery_sample_updated(bool cutoff_tripped, uint32_t now_ms) noexcept = 0;
  virtual void update_battery_level_sensor() noexcept = 0;
  virtual void on_imu_wom_wake(uint32_t now_ms) noexcept = 0;
  virtual void on_motion_poller_changed(bool active) noexcept = 0;
};

class IUiBridge {
 public:
  virtual ~IUiBridge() = default;

  // Multi-touch & touch runtime sync
  virtual void on_touch_frame(const TouchFrame &frame) noexcept = 0;
  virtual void sync_touch_runtime(bool fast_only) noexcept = 0;

  // Display invalidation & scheduling
  virtual void mark_dirty_full() noexcept = 0;
  virtual void schedule_disp_update() noexcept = 0;
  virtual void schedule_coalesced_disp_update() noexcept = 0;
  virtual void schedule_anim_disp_update() noexcept = 0;
  virtual void request_anim_disp_update() noexcept = 0;
  virtual void schedule_band_disp_update(int y0, int y1) noexcept = 0;
  virtual void schedule_anim_band_disp_update(int y0, int y1) noexcept = 0;
  virtual void schedule_video_band_disp_update(int y0, int y1) noexcept = 0;
  virtual void schedule_quick_actions_vol_band(uint32_t now_ms, bool anim) noexcept = 0;
  virtual void schedule_quick_actions_bri_band() noexcept = 0;
  virtual void schedule_music_vol_band(bool anim) noexcept = 0;
  virtual void schedule_timer_band() noexcept = 0;
  virtual void schedule_alarm_blink_band() noexcept = 0;
  virtual bool schedule_home_activity_band(bool anim, bool only_if_music_in_card) noexcept = 0;
  virtual void sync_disp_poller_for_anim(bool anim_active) noexcept = 0;

  // Theme, navigation, showcase & modal lifecycle
  virtual void apply_theme_preset(uint32_t now_ms) noexcept = 0;
  virtual void navigate_home(uint32_t now_ms) noexcept = 0;
  virtual void navigate_to_start_screen(uint32_t now_ms) noexcept = 0;
  virtual void execute_device_ui_command(std::string_view cmd, uint32_t now_ms) noexcept = 0;
  virtual void tick_showcase(uint32_t now_ms) noexcept = 0;
  virtual void scrub_security_modals(bool schedule_redraw) noexcept = 0;
  virtual void teardown_active_app_for_sleep() noexcept = 0;
  virtual bool on_hardware_button(HardwareButtonKind kind, uint32_t now_ms) noexcept = 0;
  virtual bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept = 0;

  // PSRAM / art buffer management
  virtual void release_screensaver_heavy_buffers() noexcept = 0;
  virtual void evict_heavy_psram_caches() noexcept = 0;
  virtual void evict_registered_psram_caches() noexcept = 0;
  virtual void art_canvas_drop_all() noexcept = 0;
  virtual void art_canvas_trim_to_one() noexcept = 0;
  virtual void trim_psram_for_va_session() noexcept = 0;
  virtual void prepare_online_art_psram_if_cold(bool already_loaded) noexcept = 0;
  virtual void prepare_camera_stream_psram(uint16_t req_w, uint16_t req_h) noexcept = 0;
  virtual void release_remote_album_art() noexcept = 0;
  virtual void release_home_wallpaper_art() noexcept = 0;
  virtual void release_screensaver_photo_art_buf() noexcept = 0;
  virtual void release_camera_snapshot_art() noexcept = 0;

  // Cadence, sky/ambient & shake UX
  virtual void set_weather_sim_dirty() noexcept = 0;
  virtual void cancel_ambient_weather_step() noexcept = 0;
  virtual void record_ambient_frame_ms(uint32_t ms) noexcept = 0;
  virtual void step_cadence_20ms(uint32_t now_ms) noexcept = 0;
  virtual void step_cadence_250ms(uint32_t now_ms) noexcept = 0;
  virtual void step_cadence_screensaver_20ms(uint32_t now_ms) noexcept = 0;
  virtual void trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept = 0;

  // UI state & geometry queries needed by core supervisors
  virtual bool is_pin_pad_open() const noexcept = 0;
  virtual bool is_touch_active() const noexcept = 0;
  virtual uint32_t touch_start_ms() const noexcept = 0;
  virtual uint32_t last_touch_ms() const noexcept = 0;
  virtual void set_last_touch_ms(uint32_t ms) noexcept = 0;
  virtual bool is_on_anchor_root() const noexcept = 0;
  virtual bool screensaver_clock_needs_anim_tick(uint32_t now_ms) const noexcept = 0;
  virtual bool active_app_needs_anim(uint32_t now_ms) const noexcept = 0;
  virtual bool active_app_keeps_awake() const noexcept = 0;
  virtual bool active_app_needs_imu_gyro() const noexcept = 0;
  virtual bool active_app_needs_audio_path() const noexcept = 0;
  virtual bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept = 0;
  virtual bool any_dock_or_bounce_anim_active(uint32_t now_ms) const noexcept = 0;
  virtual bool has_screensaver_photo_frame_art(bool ss_loaded, bool wp_loaded) const noexcept = 0;
  virtual bool can_reuse_wallpaper_for_photo_frame(std::string_view ss_url,
                                                   std::string_view wp_url,
                                                   bool wp_loaded) const noexcept = 0;
  virtual bool should_defer_video_frame_for_touch(uint32_t now_ms) const noexcept = 0;
  virtual void compute_camera_grid_frame_dims(bool has_pager, int &out_w,
                                              int &out_h) const noexcept = 0;
  virtual int screen_w() const noexcept = 0;
  virtual int screen_h() const noexcept = 0;
  virtual uint32_t motion_ms() const noexcept = 0;
};

class NullLatterRuntime : public ILatterRuntime {
 public:
  const char *device_name() const noexcept override { return "latter-device"; }
  const char *friendly_name() const noexcept override { return "Latter Device"; }
  const char *fw_version() const noexcept override { return "0.9.0"; }
  std::string fw_latest_version() const override { return ""; }
  std::string fw_release_summary() const override { return ""; }
  RuntimeTimeSnapshot current_time() const noexcept override { return RuntimeTimeSnapshot{}; }
  bool panel_is_on() const noexcept override { return true; }
  float panel_brightness() const noexcept override { return 0.8f; }
  bool wifi_connected() const noexcept override { return false; }
  float wifi_rssi() const noexcept override { return NAN; }
  std::string_view wifi_ip_addr() const noexcept override { return {}; }
  bool ble_active() const noexcept override { return false; }
  bool api_connected_with_state_sub() const noexcept override { return false; }
  bool va_has_api_connection() const noexcept override { return false; }

  bool is_mww_running() const noexcept override { return false; }
  bool is_va_running() const noexcept override { return false; }
  bool is_local_mp_playing() const noexcept override { return false; }
  bool is_local_mp_paused() const noexcept override { return false; }
  bool is_local_mp_announcing() const noexcept override { return false; }
  bool is_local_mp_not_idle() const noexcept override { return false; }
  float local_mp_volume() const noexcept override { return 0.6f; }
  bool is_speaker_enabled() const noexcept override { return false; }
  bool is_speaker_busy() const noexcept override { return false; }
  bool is_tts_active() const noexcept override { return false; }
  bool is_announcement_running() const noexcept override { return false; }
  bool is_audio_busy_for_pm() const noexcept override { return false; }
  bool is_resume_music_running() const noexcept override { return false; }
  std::string primary_wake_word() const override { return "None"; }
  bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept override {
    data = nullptr;
    w = 0;
    h = 0;
    return false;
  }
  int local_album_art_w() const noexcept override { return 0; }
  bool remote_art_fetch_running() const noexcept override { return false; }
  bool home_wallpaper_loaded() const noexcept override { return false; }
  bool screensaver_photo_loaded() const noexcept override { return false; }
  bool camera_snapshot_loaded() const noexcept override { return false; }
  void fill_audio_hw_snapshot(AudioHwSnapshot &) const noexcept override {}

  void note_wake_reason(WakeReason) noexcept override {}
  void wake_to_active() noexcept override {}
  void turn_screen_off() noexcept override {}
  void enter_screensaver(bool, bool) noexcept override {}
  void apply_power_policy() noexcept override {}
  void sync_display_brightness(bool) noexcept override {}
  void apply_panel_brightness_output(float) noexcept override {}
  void publish_display_state() noexcept override {}
  void publish_device_telemetry() noexcept override {}
  void start_instant_hibernation(HibernateReason) noexcept override {}
  void start_hibernation_countdown() noexcept override {}
  void enter_deep_sleep() noexcept override {}
  void restart_device() noexcept override {}
  void factory_reset_device() noexcept override {}
  void check_firmware_update() noexcept override {}
  void trigger_firmware_update() noexcept override {}
  void set_ble_profile_logging(bool) noexcept override {}
  void apply_device_prefs_effects(uint32_t) noexcept override {}
  void dismiss_notification(uint32_t, AlertDismissReason) noexcept override {}
  void toggle_find_my(uint32_t) noexcept override {}
  void menu_scroll_transition(uint32_t) noexcept override {}
  void ensure_ui_anim_poller() noexcept override {}
  void set_ui_anim_poller(bool) noexcept override {}
  void schedule_throttled_disp_update() noexcept override {}
  void on_boot_sync_settled(uint32_t) noexcept override {}

  void sync_output_volume(int) noexcept override {}
  void sync_audio_hw(int) noexcept override {}
  void apply_wake_word_sensitivities() noexcept override {}
  void stop_mww() noexcept override {}
  void cycle_primary_wake_word() noexcept override {}
  void start_va() noexcept override {}
  void toggle_va() noexcept override {}
  void cancel_va() noexcept override {}
  void abort_va() noexcept override {}
  void preempt_va_for_alert() noexcept override {}
  void play_alarm_sound() noexcept override {}
  void stop_alarm_sound() noexcept override {}
  void play_alert_chime(AlertChimeId) noexcept override {}
  void stop_alert_chime() noexcept override {}
  void play_game_sfx(int) noexcept override {}
  void resume_music_after_va() noexcept override {}
  void media_idle_finish() noexcept override {}
  void set_local_volume(float, bool, bool) noexcept override {}
  void set_local_speaker_vol_pct(int) noexcept override {}
  void pause_local_mp() noexcept override {}
  void stop_local_mp() noexcept override {}
  void clear_local_track_meta() noexcept override {}
  void toggle_ha_music(uint32_t) noexcept override {}
  void clear_ha_music_queue(uint32_t) noexcept override {}
  void step_music_local_volume_pct(int) noexcept override {}
  void play_music_slot(int, uint32_t) noexcept override {}
  void speaker_activate_target(bool, uint32_t) noexcept override {}
  void speaker_join_target(uint32_t) noexcept override {}
  void speaker_unjoin_target(uint32_t) noexcept override {}
  void stop_doorbell_audio() noexcept override {}
  void intercom_call_device(std::string_view, uint32_t) noexcept override {}
  void intercom_call_area(std::string_view, uint32_t) noexcept override {}
  void intercom_call_doorbell(bool, uint32_t) noexcept override {}
  void intercom_answer_call(uint32_t) noexcept override {}
  void intercom_decline_call(uint32_t) noexcept override {}
  void intercom_hangup_call(uint32_t) noexcept override {}
  void intercom_toggle_mute(uint32_t) noexcept override {}
  void intercom_set_ptt(bool, uint32_t) noexcept override {}
  void intercom_quick_reply(std::string_view, uint32_t) noexcept override {}
  void sync_intercom_call_audio(uint32_t) noexcept override {}
  void start_dictation(DictationTarget) noexcept override {}

  void fetch_remote_art_debounced() noexcept override {}
  void stop_remote_art_fetch() noexcept override {}
  void fetch_wallpaper_debounced() noexcept override {}
  void stop_wallpaper_fetch() noexcept override {}
  void fetch_screensaver_photo_now() noexcept override {}
  void fetch_screensaver_photo_debounced() noexcept override {}
  void release_screensaver_photo_art() noexcept override {}
  void fetch_camera_snapshot() noexcept override {}
  void fetch_on_demand_camera() noexcept override {}
  void release_hidden_camera() noexcept override {}
  void sync_camera_stream() noexcept override {}
  void stop_camera_stream() noexcept override {}
  void stop_and_release_all_fetchers(bool) noexcept override {}

  void on_pwr_key_press(uint32_t) noexcept override {}
  void on_pwr_key_release(uint32_t) noexcept override {}
  void on_usb_power_changed(bool, uint32_t) noexcept override {}
  void on_battery_status_updated(bool, const char *, uint32_t) noexcept override {}
  void on_battery_sample_updated(bool, uint32_t) noexcept override {}
  void update_battery_level_sensor() noexcept override {}
  void on_imu_wom_wake(uint32_t) noexcept override {}
  void on_motion_poller_changed(bool) noexcept override {}
};

class NullUiBridge : public IUiBridge {
 public:
  void on_touch_frame(const TouchFrame &) noexcept override {}
  void sync_touch_runtime(bool) noexcept override {}
  void mark_dirty_full() noexcept override {}
  void schedule_disp_update() noexcept override {}
  void schedule_coalesced_disp_update() noexcept override {}
  void schedule_anim_disp_update() noexcept override {}
  void request_anim_disp_update() noexcept override {}
  void schedule_band_disp_update(int, int) noexcept override {}
  void schedule_anim_band_disp_update(int, int) noexcept override {}
  void schedule_video_band_disp_update(int, int) noexcept override {}
  void schedule_quick_actions_vol_band(uint32_t, bool) noexcept override {}
  void schedule_quick_actions_bri_band() noexcept override {}
  void schedule_music_vol_band(bool) noexcept override {}
  void schedule_timer_band() noexcept override {}
  void schedule_alarm_blink_band() noexcept override {}
  bool schedule_home_activity_band(bool, bool) noexcept override { return false; }
  void sync_disp_poller_for_anim(bool) noexcept override {}
  void apply_theme_preset(uint32_t) noexcept override {}
  void navigate_home(uint32_t) noexcept override {}
  void navigate_to_start_screen(uint32_t) noexcept override {}
  void execute_device_ui_command(std::string_view, uint32_t) noexcept override {}
  void tick_showcase(uint32_t) noexcept override {}
  void scrub_security_modals(bool) noexcept override {}
  void teardown_active_app_for_sleep() noexcept override {}
  bool on_hardware_button(HardwareButtonKind, uint32_t) noexcept override { return false; }
  bool install_dynamic_mdi_icon(uint32_t, const uint8_t *, size_t) noexcept override { return false; }
  void release_screensaver_heavy_buffers() noexcept override {}
  void evict_heavy_psram_caches() noexcept override {}
  void evict_registered_psram_caches() noexcept override {}
  void art_canvas_drop_all() noexcept override {}
  void art_canvas_trim_to_one() noexcept override {}
  void trim_psram_for_va_session() noexcept override {}
  void prepare_online_art_psram_if_cold(bool) noexcept override {}
  void prepare_camera_stream_psram(uint16_t, uint16_t) noexcept override {}
  void release_remote_album_art() noexcept override {}
  void release_home_wallpaper_art() noexcept override {}
  void release_screensaver_photo_art_buf() noexcept override {}
  void release_camera_snapshot_art() noexcept override {}
  void set_weather_sim_dirty() noexcept override {}
  void cancel_ambient_weather_step() noexcept override {}
  void record_ambient_frame_ms(uint32_t) noexcept override {}
  void step_cadence_20ms(uint32_t) noexcept override {}
  void step_cadence_250ms(uint32_t) noexcept override {}
  void step_cadence_screensaver_20ms(uint32_t) noexcept override {}
  void trigger_shake_tool(uint32_t, uint32_t, uint32_t) noexcept override {}
  bool is_pin_pad_open() const noexcept override { return false; }
  bool is_touch_active() const noexcept override { return false; }
  uint32_t touch_start_ms() const noexcept override { return 0U; }
  uint32_t last_touch_ms() const noexcept override { return 0U; }
  void set_last_touch_ms(uint32_t) noexcept override {}
  bool is_on_anchor_root() const noexcept override { return true; }
  bool screensaver_clock_needs_anim_tick(uint32_t) const noexcept override { return false; }
  bool active_app_needs_anim(uint32_t) const noexcept override { return false; }
  bool active_app_keeps_awake() const noexcept override { return false; }
  bool active_app_needs_imu_gyro() const noexcept override { return false; }
  bool active_app_needs_audio_path() const noexcept override { return false; }
  bool check_active_app_idle_timeout(uint32_t, uint32_t) noexcept override { return false; }
  bool any_dock_or_bounce_anim_active(uint32_t) const noexcept override { return false; }
  bool has_screensaver_photo_frame_art(bool ss, bool wp) const noexcept override { return ss || wp; }
  bool can_reuse_wallpaper_for_photo_frame(std::string_view, std::string_view, bool) const noexcept override {
    return false;
  }
  bool should_defer_video_frame_for_touch(uint32_t) const noexcept override { return false; }
  void compute_camera_grid_frame_dims(bool, int &out_w, int &out_h) const noexcept override {
    out_w = 466;
    out_h = 466;
  }
  int screen_w() const noexcept override { return 466; }
  int screen_h() const noexcept override { return 466; }
  uint32_t motion_ms() const noexcept override { return 210U; }
};

namespace detail {
inline ILatterRuntime *&runtime_slot() noexcept {
  static NullLatterRuntime s_null{};
  static ILatterRuntime *s_ptr = &s_null;
  return s_ptr;
}

inline IUiBridge *&ui_bridge_slot() noexcept {
  static NullUiBridge s_null{};
  static IUiBridge *s_ptr = &s_null;
  return s_ptr;
}

inline NullLatterRuntime &default_null_runtime() noexcept {
  static NullLatterRuntime s{};
  return s;
}

inline NullUiBridge &default_null_ui_bridge() noexcept {
  static NullUiBridge s{};
  return s;
}
}  // namespace detail

inline ILatterRuntime &latter_runtime() noexcept {
  return *detail::runtime_slot();
}

inline void set_latter_runtime(ILatterRuntime *rt) noexcept {
  detail::runtime_slot() = (rt != nullptr) ? rt : &detail::default_null_runtime();
}

inline IUiBridge &ui_bridge() noexcept {
  return *detail::ui_bridge_slot();
}

inline void set_ui_bridge(IUiBridge *bridge) noexcept {
  detail::ui_bridge_slot() = (bridge != nullptr) ? bridge : &detail::default_null_ui_bridge();
}

}  // namespace latter_core
