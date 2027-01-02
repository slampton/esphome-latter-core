#pragma once

// ==============================================================================
// Latter Core <-> UI Dependency Inversion Interfaces (include/latter_runtime_iface.h)
// ==============================================================================
// Pure C++20 leaf header (zero esphome/* and zero ui_*.h includes).
// Slimmed cross-component virtual dispatch between:
//   - ILatterRuntime (28 pure virtuals; implemented by LatterRuntime in latter_core)
//   - IUiBridge      (21 pure virtuals; implemented by LatterUiBridge in latter_ui)
// Both singletons default to zero-alloc Null* instances so host tests and
// stripped builds never dereference null pointers.
// ==============================================================================

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "latter_touch_types.h"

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

struct RuntimeIdentity {
  const char *device_name{"latter-device"};
  const char *friendly_name{"Latter Device"};
  const char *fw_version{"0.9.0"};
};

struct RuntimeLiveStatus {
  bool panel_is_on{true};
  bool ble_active{false};
  bool mww_running{false};
  bool va_running{false};
  bool local_mp_playing{false};
  bool local_mp_paused{false};
  bool speaker_enabled{false};
  bool speaker_busy{false};
  bool tts_active{false};
  bool announcement_running{false};
  bool remote_art_fetch_running{false};
  bool home_wallpaper_loaded{false};
  float wifi_rssi{NAN};
  float local_mp_volume{0.6f};
  std::string_view wifi_ip_addr{};
  bool wifi_ap_active{false};
  std::string_view wifi_ap_ssid{};
  std::string_view wifi_ap_password{};
};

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

enum class DevicePowerOp : uint8_t {
  InstantHibernate = 0,
  HibernateCountdown,
  Restart,
  CheckFwUpdate,
  TriggerFwUpdate,
  PublishTelemetry,
  EnableBleProfLog,
  DisableBleProfLog,
  BootSyncSettled,
  ScheduleThrottledDispUpdate,
};

enum class VaRuntimeOp : uint8_t {
  Start = 0,
  Cancel,
  Abort,
  PreemptForAlert,
  ResumeMusicAfter,
  MediaIdleFinish,
  ApplyWakeWordSensitivities,
  CyclePrimaryWakeWord,
};

enum class SoundRuntimeOp : uint8_t {
  PlayAlarm = 0,
  StopAlarm,
  PlayChime,    // arg = static_cast<int>(AlertChimeId)
  StopChime,
  PlayGameSfx,  // arg = sfx_id
};

enum class MusicRuntimeOp : uint8_t {
  PauseLocal = 0,
  ToggleHaMusic,
  ClearHaQueue,
  StepLocalVolPct,     // arg = vol_pct
  SetLocalSpeakerPct,  // arg = pct
  PlaySlot,            // arg = slot_1based
  SpeakerActivate,     // arg = transfer_queue ? 1 : 0
  SpeakerJoin,
  SpeakerUnjoin,
};

enum class IntercomRuntimeOp : uint8_t {
  CallDevice = 0,
  CallArea,
  CallDoorbell,  // flag = listen_only
  Answer,
  Decline,
  Hangup,
  ToggleMute,
  SetPtt,        // flag = talking
  QuickReply,    // target = message
  SyncCallAudio,
};

enum class MediaFetchOp : uint8_t {
  FetchRemoteArtDebounced = 0,
  StopRemoteArtFetch,
  FetchWallpaperDebounced,
  StopWallpaperFetch,
  FetchScreensaverPhotoNow,
  FetchScreensaverPhotoDebounced,
  ReleaseScreensaverPhotoArt,
  FetchCameraSnapshot,
  FetchOnDemandCamera,
  ReleaseHiddenCamera,
};

enum class UiBandTarget : uint8_t {
  DirtyFullOnly = 0,
  FullNow,
  FullCoalesced,
  RequestAnim,
  CustomY,
  VideoBand,
  QuickActionsVol,
  QuickActionsBri,
  MusicVol,
  Timer,
  AlarmBlink,
  HomeActivity,
};

enum class OnlineImgSlot : uint8_t {
  RemoteAlbum = 0,
  HomeWallpaper = 1,
  ScreensaverPhoto = 2,
  CameraSnapshot = 3,
  COUNT = 4,
};

enum class UiPsramTrimOp : uint8_t {
  ScreensaverHeavyBuffers = 0,
  HeavyCaches,
  RegisteredCaches,
  ArtCanvasDropAll,
  ArtCanvasTrimToOne,
  ForVaSession,
  PrepareOnlineArtCold,  // w != 0 -> already_loaded
  PrepareCameraStream,   // w, h
  ReleaseRemoteAlbumArt,
  ReleaseHomeWallpaperArt,
  ReleaseScreensaverPhotoArt,
  ReleaseCameraSnapshotArt,
};

enum class UiSkyOp : uint8_t {
  SetWeatherSimDirty = 0,
  CancelWeatherStep,
  RecordAmbientFrameMs,
};

enum class UiCadenceKind : uint8_t {
  Active20ms = 0,
  Active250ms,
  Screensaver20ms,
};

enum class UiQueryFlag : uint8_t {
  PinPadOpen = 0,
  TouchActive,
  OnAnchorRoot,
  ScreensaverClockNeedsAnim,
  ActiveAppNeedsAnim,
  ActiveAppKeepsAwake,
  ActiveAppNeedsImuGyro,
  ActiveAppNeedsAudioPath,
  AnyDockOrBounceAnim,
  DeferVideoFrameForTouch,
};

struct UiMetrics {
  int w{466};
  int h{466};
  uint32_t motion_ms{210U};
};

class ILatterRuntime {
 public:
  virtual ~ILatterRuntime() = default;

  // Coalesced identity, clock & live hardware/audio queries (6)
  virtual RuntimeIdentity identity() const noexcept = 0;
  virtual RuntimeLiveStatus live_status() const noexcept = 0;
  virtual void query_system_strings(std::string &fw_latest, std::string &fw_summary,
                                    std::string &wake_word) const = 0;
  virtual RuntimeTimeSnapshot current_time() const noexcept = 0;
  virtual bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept = 0;
  virtual void fill_audio_hw_snapshot(AudioHwSnapshot &out) const noexcept = 0;

  // Display, power, sleep & device lifecycle actions (12)
  virtual void wake_to_active() noexcept = 0;
  virtual void turn_screen_off() noexcept = 0;
  virtual void enter_screensaver(bool manual, bool refresh_only = false) noexcept = 0;
  virtual void device_power_op(DevicePowerOp op,
                               HibernateReason reason = HibernateReason::OTHER) noexcept = 0;
  virtual void apply_power_policy() noexcept = 0;
  virtual void sync_display_brightness(bool preview_skip_publish = false) noexcept = 0;
  virtual void publish_display_state() noexcept = 0;
  virtual void apply_device_prefs_effects(uint32_t now_ms) noexcept = 0;
  virtual void dismiss_notification(
      uint32_t now_ms, AlertDismissReason reason = AlertDismissReason::Other) noexcept = 0;
  virtual void toggle_find_my(uint32_t now_ms) noexcept = 0;
  virtual void menu_scroll_transition(uint32_t now_ms) noexcept = 0;
  virtual void set_ui_anim_poller(bool want) noexcept = 0;

  // Audio, Voice Assistant, Media & Intercom actions (7)
  virtual void sync_audio_hw(int hint_flags = 0) noexcept = 0;
  virtual void va_op(VaRuntimeOp op) noexcept = 0;
  virtual void sound_op(SoundRuntimeOp op, int arg = 0) noexcept = 0;
  virtual void set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept = 0;
  virtual void music_op(MusicRuntimeOp op, int arg = 0, uint32_t now_ms = 0U) noexcept = 0;
  virtual void intercom_op(IntercomRuntimeOp op, std::string_view target = {},
                           bool flag = false, uint32_t now_ms = 0U) noexcept = 0;
  virtual void start_dictation(DictationTarget target) noexcept = 0;

  // Online art & camera fetchers (3)
  virtual void media_fetch_op(MediaFetchOp op) noexcept = 0;
  virtual void sync_camera_stream() noexcept = 0;
  virtual void stop_camera_stream() noexcept = 0;
};

class IUiBridge {
 public:
  virtual ~IUiBridge() = default;

  // Multi-touch & touch runtime sync (2)
  virtual void on_touch_frame(const TouchFrame &frame) noexcept = 0;
  virtual void sync_touch_runtime(bool fast_only) noexcept = 0;

  // Parameterized display band invalidation & poller sync (2)
  virtual bool invalidate_band(UiBandTarget target, bool anim = false, int y0 = 0, int y1 = 0,
                               uint32_t now_ms = 0U) noexcept = 0;
  virtual void sync_disp_poller_for_anim(bool anim_active) noexcept = 0;

  // Theme, navigation, showcase & modal lifecycle (8)
  virtual void apply_theme_preset(uint32_t now_ms) noexcept = 0;
  virtual void navigate_root(bool start_screen, uint32_t now_ms) noexcept = 0;
  virtual void execute_device_ui_command(std::string_view cmd, uint32_t now_ms) noexcept = 0;
  virtual void tick_showcase(uint32_t now_ms) noexcept = 0;
  virtual void scrub_security_modals(bool schedule_redraw) noexcept = 0;
  virtual void teardown_active_app_for_sleep() noexcept = 0;
  virtual bool on_hardware_button(HardwareButtonKind kind, uint32_t now_ms) noexcept = 0;
  virtual bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept = 0;

  // Parameterized PSRAM / art buffer management, sky, cadence & shake UX (4)
  virtual void trim_psram(UiPsramTrimOp op, uint16_t w = 0U, uint16_t h = 0U) noexcept = 0;
  virtual void ambient_sky_op(UiSkyOp op, uint32_t ms = 0U) noexcept = 0;
  virtual void step_cadence(UiCadenceKind kind, uint32_t now_ms) noexcept = 0;
  virtual void trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept = 0;

  // UI state & geometry queries needed by core supervisors (5)
  virtual uint32_t last_touch_ms() const noexcept = 0;
  virtual void set_last_touch_ms(uint32_t ms) noexcept = 0;
  virtual bool query_flag(UiQueryFlag flag, uint32_t now_ms = 0U) const noexcept = 0;
  virtual bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept = 0;
  virtual UiMetrics metrics(bool camera_grid = false, bool has_pager = false) const noexcept = 0;
};

class NullLatterRuntime : public ILatterRuntime {
 public:
  RuntimeIdentity identity() const noexcept override { return {}; }
  RuntimeLiveStatus live_status() const noexcept override { return {}; }
  void query_system_strings(std::string &fw_latest, std::string &fw_summary,
                            std::string &wake_word) const override {
    fw_latest.clear();
    fw_summary.clear();
    wake_word = "None";
  }
  RuntimeTimeSnapshot current_time() const noexcept override { return {}; }
  bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept override {
    data = nullptr;
    w = 0;
    h = 0;
    return false;
  }
  void fill_audio_hw_snapshot(AudioHwSnapshot &) const noexcept override {}

  void wake_to_active() noexcept override {}
  void turn_screen_off() noexcept override {}
  void enter_screensaver(bool, bool) noexcept override {}
  void device_power_op(DevicePowerOp, HibernateReason) noexcept override {}
  void apply_power_policy() noexcept override {}
  void sync_display_brightness(bool) noexcept override {}
  void publish_display_state() noexcept override {}
  void apply_device_prefs_effects(uint32_t) noexcept override {}
  void dismiss_notification(uint32_t, AlertDismissReason) noexcept override {}
  void toggle_find_my(uint32_t) noexcept override {}
  void menu_scroll_transition(uint32_t) noexcept override {}
  void set_ui_anim_poller(bool) noexcept override {}

  void sync_audio_hw(int) noexcept override {}
  void va_op(VaRuntimeOp) noexcept override {}
  void sound_op(SoundRuntimeOp, int) noexcept override {}
  void set_local_volume(float, bool, bool) noexcept override {}
  void music_op(MusicRuntimeOp, int, uint32_t) noexcept override {}
  void intercom_op(IntercomRuntimeOp, std::string_view, bool, uint32_t) noexcept override {}
  void start_dictation(DictationTarget) noexcept override {}

  void media_fetch_op(MediaFetchOp) noexcept override {}
  void sync_camera_stream() noexcept override {}
  void stop_camera_stream() noexcept override {}
};

class NullUiBridge : public IUiBridge {
 public:
  void on_touch_frame(const TouchFrame &) noexcept override {}
  void sync_touch_runtime(bool) noexcept override {}
  bool invalidate_band(UiBandTarget, bool, int, int, uint32_t) noexcept override { return false; }
  void sync_disp_poller_for_anim(bool) noexcept override {}
  void apply_theme_preset(uint32_t) noexcept override {}
  void navigate_root(bool, uint32_t) noexcept override {}
  void execute_device_ui_command(std::string_view, uint32_t) noexcept override {}
  void tick_showcase(uint32_t) noexcept override {}
  void scrub_security_modals(bool) noexcept override {}
  void teardown_active_app_for_sleep() noexcept override {}
  bool on_hardware_button(HardwareButtonKind, uint32_t) noexcept override { return false; }
  bool install_dynamic_mdi_icon(uint32_t, const uint8_t *, size_t) noexcept override { return false; }
  void trim_psram(UiPsramTrimOp, uint16_t, uint16_t) noexcept override {}
  void ambient_sky_op(UiSkyOp, uint32_t) noexcept override {}
  void step_cadence(UiCadenceKind, uint32_t) noexcept override {}
  void trigger_shake_tool(uint32_t, uint32_t, uint32_t) noexcept override {}
  uint32_t last_touch_ms() const noexcept override { return 0U; }
  void set_last_touch_ms(uint32_t) noexcept override {}
  bool query_flag(UiQueryFlag f, uint32_t) const noexcept override {
    return f == UiQueryFlag::OnAnchorRoot;
  }
  bool check_active_app_idle_timeout(uint32_t, uint32_t) noexcept override { return false; }
  UiMetrics metrics(bool, bool) const noexcept override { return {}; }
};

namespace detail {
inline NullLatterRuntime &default_null_runtime() noexcept {
  static NullLatterRuntime s{};
  return s;
}
inline NullUiBridge &default_null_ui_bridge() noexcept {
  static NullUiBridge s{};
  return s;
}
inline ILatterRuntime *&runtime_slot() noexcept {
  static ILatterRuntime *s_ptr = &default_null_runtime();
  return s_ptr;
}
inline IUiBridge *&ui_bridge_slot() noexcept {
  static IUiBridge *s_ptr = &default_null_ui_bridge();
  return s_ptr;
}
}  // namespace detail

inline ILatterRuntime &latter_runtime() noexcept { return *detail::runtime_slot(); }
inline void set_latter_runtime(ILatterRuntime *rt) noexcept {
  detail::runtime_slot() = (rt != nullptr) ? rt : &detail::default_null_runtime();
}
inline IUiBridge &ui_bridge() noexcept { return *detail::ui_bridge_slot(); }
inline void set_ui_bridge(IUiBridge *bridge) noexcept {
  detail::ui_bridge_slot() = (bridge != nullptr) ? bridge : &detail::default_null_ui_bridge();
}

}  // namespace latter_core
