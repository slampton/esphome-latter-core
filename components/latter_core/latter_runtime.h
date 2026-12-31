#pragma once

// ==============================================================================
// Latter Core Native C++20 Runtime Component (components/latter_core/latter_runtime.h)
// ==============================================================================
// Replaces LatterLoopProbe, AudioRuntimeHooks, UiHostCmd switch, and ~3,500 lines
// of YAML scripts/intervals across system_core, system_ui_sync, power_policy,
// sleep_lifecycle, timers_and_fetchers, audio_scripts, battery_service, and
// motion_service with one typed, zero-heap ESPHome Component implementing
// ILatterRuntime.
// ==============================================================================

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"

#include "audio_router.h"
#include "esphome_bridge.h"
#include "hal/hal_registry.h"
#include "hal_battery.h"
#include "hal_display_lifecycle.h"
#include "hal_imu_qmi8658.h"
#include "hal_intercom_audio.h"
#include "hal_link_report.h"
#include "hal_panel_power.h"
#include "hal_radio_policy.h"
#include "hal_sleep_pm.h"
#include "hal_touch.h"
#include "hal_video_stream.h"
#include "latter_prof.h"
#include "latter_rpc.h"
#include "latter_runtime_iface.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace latter_core {

// Zero-alloc view adapter accepting std::string_view, std::string, const char*, and
// esphome::StringRef (whose c_str() may be nullptr when empty() is true).
struct StringViewArg {
  std::string_view sv{};
  constexpr StringViewArg() noexcept = default;
  constexpr StringViewArg(std::string_view v) noexcept : sv(v) {}
  StringViewArg(const std::string &s) noexcept : sv(s.data(), s.size()) {}
  constexpr StringViewArg(const char *s) noexcept
      : sv((s != nullptr) ? std::string_view(s) : std::string_view{}) {}
  template <typename T>
    requires requires(const T &t) {
      t.empty();
      t.c_str();
      t.size();
    } && (!std::is_same_v<std::remove_cvref_t<T>, std::string>) &&
             (!std::is_same_v<std::remove_cvref_t<T>, std::string_view>)
  constexpr StringViewArg(const T &ref) noexcept
      : sv(ref.empty() ? std::string_view{} : std::string_view(ref.c_str(), ref.size())) {}
};

// Reserved LatterRuntime timeout IDs (0x4C410020U..0x4C41003FU; non-overlapping with UI & panel DCS IDs)
inline constexpr uint32_t kTimeoutFetchRemoteArtId = 0x4C410020U;
inline constexpr uint32_t kTimeoutFetchWallpaperId = 0x4C410021U;
inline constexpr uint32_t kTimeoutFetchSsPhotoId = 0x4C410022U;
inline constexpr uint32_t kTimeoutReleaseHiddenSsId = 0x4C410023U;
inline constexpr uint32_t kTimeoutFetchCamSnapId = 0x4C410024U;
inline constexpr uint32_t kTimeoutFetchOnDemandCamId = 0x4C410025U;
inline constexpr uint32_t kTimeoutReleaseHiddenCamId = 0x4C410026U;
inline constexpr uint32_t kTimeoutThrottledDispId = 0x4C410027U;
inline constexpr uint32_t kTimeoutMenuScrollId = 0x4C410028U;
inline constexpr uint32_t kTimeoutPwrKeyLongPressId = 0x4C410029U;
inline constexpr uint32_t kTimeoutLogBootReplayId = 0x4C41002AU;

enum class OnlineImgSlot : uint8_t {
  RemoteAlbum = 0,
  HomeWallpaper = 1,
  ScreensaverPhoto = 2,
  CameraSnapshot = 3,
  COUNT = 4,
};

enum class MixerSlot : uint8_t {
  Media = 0,
  Announcement = 1,
  Sound = 2,
  Intercom = 3,
  COUNT = 4,
};

enum class MediaPlayerSlot : uint8_t {
  Local = 0,
  Sound = 1,
  SendspinGroup = 2,
  COUNT = 3,
};

enum class TrackMetaSlot : uint8_t {
  Title = 0,
  Artist = 1,
  Album = 2,
  COUNT = 3,
};

// Tiny zero-alloc POD adapters populated by templated bind_*() methods in main.cpp so
// latter_runtime.cpp never includes optional or heavily-templated ESPHome component headers.
struct DisplayAdapter {
  void *ctx{nullptr};
  void (*update_fn)(void *){nullptr};
  void (*sync_poller_fn)(void *, bool){nullptr};
  void (*cut_off_fn)(void *, bool){nullptr};
  void (*dcs_poll_fn)(void *){nullptr};
  bool (*set_bri_f_fn)(void *, float){nullptr};
  void (*ota_begin_fn)(void *){nullptr};
  void (*ota_progress_fn)(void *, float, uint32_t){nullptr};
  void (*ota_end_fn)(void *){nullptr};
  void (*ota_error_fn)(void *, uint32_t){nullptr};
};

struct BleBeaconAdapter {
  void *ctx{nullptr};
  bool (*is_active_fn)(void *){nullptr};
  bool (*is_paused_fn)(void *){nullptr};
  bool (*is_transport_up_fn)(void *){nullptr};
  bool (*is_failed_fn)(void *){nullptr};
  void (*enable_fn)(void *){nullptr};
  void (*pause_fn)(void *){nullptr};
  void (*disable_fn)(void *){nullptr};
  void (*set_prof_fn)(void *, bool){nullptr};
  void (*format_uuid_fn)(void *, char *){nullptr};
  bool (*set_uuid_hex_fn)(void *, std::string_view){nullptr};

  bool is_active() const noexcept { return is_active_fn != nullptr && is_active_fn(ctx); }
  bool is_paused() const noexcept { return is_paused_fn != nullptr && is_paused_fn(ctx); }
  bool is_transport_up() const noexcept {
    return is_transport_up_fn != nullptr && is_transport_up_fn(ctx);
  }
  bool is_failed() const noexcept { return is_failed_fn != nullptr && is_failed_fn(ctx); }
  void enable() noexcept {
    if (enable_fn != nullptr) enable_fn(ctx);
  }
  void pause() noexcept {
    if (pause_fn != nullptr) pause_fn(ctx);
    else if (disable_fn != nullptr) disable_fn(ctx);
  }
  void disable() noexcept {
    if (disable_fn != nullptr) disable_fn(ctx);
  }
};

struct BacklightLightAdapter {
  void *ctx{nullptr};
  bool (*is_on_fn)(void *){nullptr};
  float (*brightness_fn)(void *){nullptr};
  void (*turn_on_fn)(void *, float, uint32_t){nullptr};
  void (*turn_off_fn)(void *){nullptr};
};

struct TimeClockAdapter {
  void *ctx{nullptr};
  RuntimeTimeSnapshot (*now_fn)(void *){nullptr};
};

struct FirmwareUpdateAdapter {
  void *ctx{nullptr};
  std::string (*latest_ver_fn)(void *){nullptr};
  std::string (*summary_fn)(void *){nullptr};
  void (*check_fn)(void *){nullptr};
  void (*perform_fn)(void *){nullptr};
};

struct OnlineImageAdapter {
  void *ctx{nullptr};
  int (*width_fn)(void *){nullptr};
  void (*set_url_and_update_fn)(void *, const std::string &){nullptr};
};

struct LocalAlbumArtAdapter {
  void *ctx{nullptr};
  bool (*read_fn)(void *, const uint16_t *&, int &, int &){nullptr};
};

struct MediaPlayerAdapter {
  void *ctx{nullptr};
  int (*state_fn)(void *){nullptr};  // 1=IDLE, 2=PLAYING, 3=PAUSED, 4=ANNOUNCING
  float (*volume_fn)(void *){nullptr};
  void (*set_volume_fn)(void *, float, bool){nullptr};
  void (*play_media_fn)(void *, const std::string &){nullptr};
  void (*command_fn)(void *, uint8_t, bool){nullptr};  // 0=PLAY, 1=PAUSE, 2=STOP
};

struct SpeakerAdapter {
  void *ctx{nullptr};
  bool (*is_running_fn)(void *){nullptr};
  bool (*is_stopped_fn)(void *){nullptr};
  bool (*is_played_out_fn)(void *){nullptr};
  bool (*has_buffered_fn)(void *){nullptr};
  float (*get_volume_fn)(void *){nullptr};
  void (*set_volume_fn)(void *, float){nullptr};
  void (*start_with_info_fn)(void *, uint8_t, uint8_t, uint32_t){nullptr};
  size_t (*play_fn)(void *, const uint8_t *, size_t, uint32_t){nullptr};
  void (*stop_fn)(void *){nullptr};
  void (*duck_fn)(void *, uint8_t, uint32_t){nullptr};
  void (*add_output_cb_fn)(void *){nullptr};
};

struct MicAdapter {
  void *ctx{nullptr};
  bool (*is_running_fn)(void *){nullptr};
  bool (*is_stopped_fn)(void *){nullptr};
  bool (*get_mute_fn)(void *){nullptr};
  void (*set_mute_fn)(void *, bool){nullptr};
  void (*start_fn)(void *){nullptr};
  void (*stop_fn)(void *){nullptr};
  void (*add_echo_cb_fn)(void *){nullptr};
  void (*add_intercom_cb_fn)(void *){nullptr};
};

struct MwwAdapter {
  void *ctx{nullptr};
  bool (*is_running_fn)(void *){nullptr};
  void (*start_fn)(void *){nullptr};
  void (*stop_fn)(void *){nullptr};
  std::string (*primary_name_fn)(void *){nullptr};
  void (*apply_cutoffs_fn)(void *, uint8_t, uint8_t, uint8_t){nullptr};
};

struct VaAdapter {
  void *ctx{nullptr};
  bool (*is_running_fn)(void *){nullptr};
  bool (*is_running_or_cont_fn)(void *){nullptr};
  bool (*has_api_conn_fn)(void *){nullptr};
  bool (*is_ww_audio_active_fn)(void *){nullptr};
  void (*start_fn)(void *, const std::string *){nullptr};
  void (*stop_fn)(void *){nullptr};
  void (*abort_fn)(void *){nullptr};
  void (*on_client_auth_fn)(void *, std::string_view, std::string_view){nullptr};
  void (*clean_disconnect_fn)(void *){nullptr};
  void (*cycle_primary_ww_fn)(void *, void *){nullptr};
};

struct SwitchAdapter {
  void *ctx{nullptr};
  bool (*state_fn)(void *){nullptr};
  void (*turn_on_fn)(void *){nullptr};
  void (*turn_off_fn)(void *){nullptr};
};

struct ButtonAdapter {
  void *ctx{nullptr};
  void (*press_fn)(void *){nullptr};
};

struct BinarySensorAdapter {
  void *ctx{nullptr};
  bool (*has_state_fn)(void *){nullptr};
  bool (*state_fn)(void *){nullptr};
  void (*publish_fn)(void *, bool){nullptr};
};

struct FloatSensorAdapter {
  void *ctx{nullptr};
  bool (*has_state_fn)(void *){nullptr};
  float (*state_fn)(void *){nullptr};
  void (*publish_fn)(void *, float){nullptr};
};

struct TextSensorAdapter {
  void *ctx{nullptr};
  std::string_view (*state_fn)(void *){nullptr};
  void (*publish_fn)(void *, const char *){nullptr};
};

class LatterRuntime final : public ILatterRuntime,
                            public ::esphome::Component
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
                            ,
                            public ::esphome::wifi::WiFiPowerSaveListener
#endif
{
 public:
  LatterRuntime();

  float get_setup_priority() const override { return ::esphome::setup_priority::LATE + 5.0f; }
  void setup() override;
  void loop() override;

#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  void on_wifi_power_save(::esphome::wifi::WiFiPowerSaveMode mode) override {
    handle_wifi_power_save_changed(mode);
  }
#endif

  // Static device identity & board parameters configured by components/latter_core/__init__.py
  void set_device_identity(const char *name, const char *friendly_name, const char *fw_version) noexcept {
    if (name != nullptr) device_name_ = name;
    if (friendly_name != nullptr) friendly_name_ = friendly_name;
    if (fw_version != nullptr) fw_version_ = fw_version;
  }

  void set_announcement_buffer_s(uint32_t sec) noexcept {
    announcement_buffer_s_ = (sec > 0U) ? sec : 1U;
  }

  void configure_hibernate_holds(const hal::HibernateHoldPin *pins, size_t count) noexcept {
    register_esp32_power_sleep_hal();
    hal::hal_power_sleep().configure_hibernate_holds(pins, count);
  }

  // Templated zero-alloc component bindings (called from main.cpp generated by latter_core/__init__.py)
  template <typename DispT>
  void bind_display(DispT *disp) noexcept {
    if (disp == nullptr) return;
    disp_.ctx = disp;
    disp_.update_fn = +[](void *c) { static_cast<DispT *>(c)->update(); };
    disp_.sync_poller_fn = +[](void *c, bool f) { ::latter_core::sync_display_poller(static_cast<DispT *>(c), f); };
    disp_.cut_off_fn = +[](void *c, bool w) { ::latter_core::hal_panel_cut_off(static_cast<DispT *>(c), w); };
    disp_.dcs_poll_fn = +[](void *c) { ::latter_core::hal_panel_dcs_poll(static_cast<DispT *>(c)); };
    disp_.set_bri_f_fn = +[](void *c, float b) -> bool {
      return ::latter_core::hal_set_display_brightness_f(static_cast<DispT *>(c), b);
    };
    disp_.ota_begin_fn = +[](void *c) { ::latter_core::handle_ota_begin(static_cast<DispT *>(c), ::latter_core::runtime_state()); };
    disp_.ota_progress_fn = +[](void *c, float p, uint32_t m) {
      ::latter_core::handle_ota_progress(static_cast<DispT *>(c), p, m, ::latter_core::runtime_state());
    };
    disp_.ota_end_fn = +[](void *c) { ::latter_core::handle_ota_end(static_cast<DispT *>(c), ::latter_core::runtime_state()); };
    disp_.ota_error_fn = +[](void *c, uint32_t m) {
      ::latter_core::handle_ota_error(static_cast<DispT *>(c), m, ::latter_core::runtime_state());
    };
  }

  template <typename BleT>
  void bind_ble_beacon(BleT *ble) noexcept {
    if (ble == nullptr) return;
    ble_.ctx = ble;
    ble_.is_active_fn = +[](void *c) -> bool { return static_cast<BleT *>(c)->is_active(); };
    ble_.is_paused_fn = +[](void *c) -> bool { return static_cast<BleT *>(c)->is_paused(); };
    ble_.is_transport_up_fn = +[](void *c) -> bool {
      return static_cast<BleT *>(c)->is_transport_up();
    };
    ble_.is_failed_fn = +[](void *c) -> bool { return static_cast<BleT *>(c)->is_failed(); };
    ble_.enable_fn = +[](void *c) { static_cast<BleT *>(c)->enable(); };
    ble_.pause_fn = +[](void *c) { static_cast<BleT *>(c)->pause(); };
    ble_.disable_fn = +[](void *c) { static_cast<BleT *>(c)->disable(); };
    ble_.set_prof_fn = +[](void *c, bool en) { static_cast<BleT *>(c)->set_profile_logging(en); };
    ble_.format_uuid_fn = +[](void *c, char *buf) { static_cast<BleT *>(c)->format_uuid_cstr(buf); };
    ble_.set_uuid_hex_fn = +[](void *c, std::string_view sv) -> bool {
      return static_cast<BleT *>(c)->set_uuid_hex(sv);
    };
  }

  template <typename LightT>
  void bind_backlight_light(LightT *light) noexcept {
    if (light == nullptr) return;
    light_.ctx = light;
    light_.is_on_fn = +[](void *c) -> bool { return static_cast<LightT *>(c)->current_values.is_on(); };
    light_.brightness_fn = +[](void *c) -> float {
      return static_cast<LightT *>(c)->current_values.get_brightness();
    };
    light_.turn_on_fn = +[](void *c, float bri, uint32_t trans_ms) {
      auto call = static_cast<LightT *>(c)->turn_on();
      call.set_brightness(bri);
      call.set_transition_length(trans_ms);
      call.perform();
    };
    light_.turn_off_fn = +[](void *c) { static_cast<LightT *>(c)->turn_off().perform(); };
  }

  template <typename ClockT>
  void bind_time_source(bool is_ha, ClockT *clk) noexcept {
    if (clk == nullptr) return;
    TimeClockAdapter &slot = is_ha ? ha_time_ : sntp_time_;
    slot.ctx = clk;
    slot.now_fn = +[](void *c) -> RuntimeTimeSnapshot {
      const auto t = static_cast<ClockT *>(c)->now();
      RuntimeTimeSnapshot s{};
      s.valid = t.is_valid();
      if (s.valid) {
        s.year = t.year;
        s.month = t.month;
        s.day = t.day_of_month;
        s.hour = t.hour;
        s.minute = t.minute;
        s.second = t.second;
        s.day_of_week = t.day_of_week;
        s.epoch = static_cast<uint32_t>(t.timestamp);
      }
      return s;
    };
  }

  template <typename UpdT>
  void bind_firmware_update(UpdT *upd) noexcept {
    if (upd == nullptr) return;
    fw_upd_.ctx = upd;
    fw_upd_.latest_ver_fn = +[](void *c) -> std::string {
      return ::latter_core::fw_update_latest_version(static_cast<UpdT *>(c));
    };
    fw_upd_.summary_fn = +[](void *c) -> std::string {
      return ::latter_core::fw_update_release_summary(static_cast<UpdT *>(c));
    };
    fw_upd_.check_fn = +[](void *c) { static_cast<UpdT *>(c)->check(); };
    fw_upd_.perform_fn = +[](void *c) { static_cast<UpdT *>(c)->perform(false); };
  }

  template <typename OtaT>
  void bind_ota_esphome(OtaT *ota) noexcept {
    if (ota == nullptr) return;
    ota_esphome_ctx_ = ota;
    ota_esphome_in_loop_fn_ = +[](void *c) -> bool { return static_cast<OtaT *>(c)->is_in_loop_state(); };
  }

  template <typename SafeModeT>
  void bind_safe_mode(SafeModeT *sm) noexcept {
    if (sm == nullptr) return;
    safe_mode_ctx_ = sm;
    safe_mode_mark_ok_fn_ = +[](void *c) { static_cast<SafeModeT *>(c)->mark_successful(); };
  }

  template <typename BtnT>
  void bind_internal_button(bool is_factory_reset, BtnT *btn) noexcept {
    if (btn == nullptr) return;
    ButtonAdapter &slot = is_factory_reset ? btn_factory_reset_ : btn_restart_;
    slot.ctx = btn;
    slot.press_fn = +[](void *c) { static_cast<BtnT *>(c)->press(); };
  }

  template <typename ImgT>
  void bind_online_image(OnlineImgSlot slot, ImgT *img) noexcept {
    if (img == nullptr) return;
    auto &a = online_imgs_[static_cast<size_t>(slot)];
    a.ctx = img;
    a.width_fn = +[](void *c) -> int { return static_cast<ImgT *>(c)->get_width(); };
    a.set_url_and_update_fn = +[](void *c, const std::string &url) {
      auto *im = static_cast<ImgT *>(c);
      im->set_url(url);
      im->update();
    };
  }

  template <typename ImgT>
  void bind_local_album_art(ImgT *img) noexcept {
    if (img == nullptr) return;
    local_art_.ctx = img;
    local_art_.read_fn = +[](void *c, const uint16_t *&data, int &w, int &h) -> bool {
      auto *im = static_cast<ImgT *>(c);
      data = reinterpret_cast<const uint16_t *>(im->get_data_start());
      w = im->get_width();
      h = im->get_height();
      return data != nullptr && w > 0 && h > 0;
    };
  }

  template <typename MpT>
  void bind_media_player(MediaPlayerSlot slot, MpT *mp) noexcept {
    if (mp == nullptr) return;
    auto &a = media_players_[static_cast<size_t>(slot)];
    a.ctx = mp;
    a.state_fn = +[](void *c) -> int { return static_cast<int>(static_cast<MpT *>(c)->state); };
    a.volume_fn = +[](void *c) -> float { return static_cast<MpT *>(c)->volume; };
    a.set_volume_fn = +[](void *c, float v, bool perform_call) {
      auto *m = static_cast<MpT *>(c);
      m->volume = v;
      if (perform_call) {
        m->make_call().set_volume(v).perform();
      }
    };
    a.play_media_fn = +[](void *c, const std::string &url) {
      static_cast<MpT *>(c)->make_call().set_media_url(url).perform();
    };
    a.command_fn = +[](void *c, uint8_t cmd, bool announce) {
      auto call = static_cast<MpT *>(c)->make_call();
      using CmdT = std::remove_cvref_t<decltype(call.get_command().value())>;
      call.set_command(static_cast<CmdT>(cmd));
      if (announce) call.set_announcement(true);
      call.perform();
    };
  }

  template <typename SpkT>
  void bind_physical_speaker(SpkT *spk) noexcept {
    if (spk == nullptr) return;
    phys_spk_.ctx = spk;
    phys_spk_.is_running_fn = +[](void *c) -> bool { return static_cast<SpkT *>(c)->is_running(); };
    phys_spk_.is_stopped_fn = +[](void *c) -> bool { return static_cast<SpkT *>(c)->is_stopped(); };
    phys_spk_.is_played_out_fn = +[](void *c) -> bool { return static_cast<SpkT *>(c)->is_played_out(); };
    phys_spk_.has_buffered_fn = +[](void *c) -> bool { return static_cast<SpkT *>(c)->has_buffered_data(); };
    phys_spk_.get_volume_fn = +[](void *c) -> float { return static_cast<SpkT *>(c)->get_volume(); };
    phys_spk_.set_volume_fn = +[](void *c, float v) { static_cast<SpkT *>(c)->set_volume(v); };
    phys_spk_.start_with_info_fn = +[](void *c, uint8_t bits, uint8_t ch, uint32_t rate) {
      auto *s = static_cast<SpkT *>(c);
      if (s->is_stopped()) {
        using StreamInfoT = std::remove_cvref_t<decltype(s->get_audio_stream_info())>;
        s->set_audio_stream_info(StreamInfoT(bits, ch, rate));
        s->start();
      }
    };
    phys_spk_.stop_fn = +[](void *c) { static_cast<SpkT *>(c)->stop(); };
  }

  template <typename SrcT>
  void bind_mixer_source(MixerSlot slot, SrcT *src) noexcept {
    if (src == nullptr) return;
    auto &a = mixers_[static_cast<size_t>(slot)];
    a.ctx = src;
    a.is_running_fn = +[](void *c) -> bool { return static_cast<SrcT *>(c)->is_running(); };
    a.is_stopped_fn = +[](void *c) -> bool { return static_cast<SrcT *>(c)->is_stopped(); };
    a.is_played_out_fn = +[](void *c) -> bool { return static_cast<SrcT *>(c)->is_played_out(); };
    a.has_buffered_fn = +[](void *c) -> bool { return static_cast<SrcT *>(c)->has_buffered_data(); };
    a.start_with_info_fn = +[](void *c, uint8_t bits, uint8_t ch, uint32_t rate) {
      auto *s = static_cast<SrcT *>(c);
      using StreamInfoT = std::remove_cvref_t<decltype(s->get_audio_stream_info())>;
      s->set_audio_stream_info(StreamInfoT(bits, ch, rate));
      if (s->is_stopped()) {
        s->start();
      }
    };
    a.play_fn = +[](void *c, const uint8_t *data, size_t len, uint32_t timeout_ms) -> size_t {
#ifdef USE_ESP32
      return static_cast<SrcT *>(c)->play(data, len, pdMS_TO_TICKS(timeout_ms));
#else
      (void)timeout_ms;
      return static_cast<SrcT *>(c)->play(data, len);
#endif
    };
    a.stop_fn = +[](void *c) { static_cast<SrcT *>(c)->stop(); };
    a.duck_fn = +[](void *c, uint8_t db, uint32_t dur_ms) {
      if constexpr (requires(SrcT *s) { s->apply_ducking(db, dur_ms); }) {
        static_cast<SrcT *>(c)->apply_ducking(db, dur_ms);
      }
    };
    if (slot == MixerSlot::Intercom) {
      a.add_output_cb_fn = +[](void *c) {
        if constexpr (requires(SrcT *s) {
                        s->add_audio_output_callback([](uint32_t, int64_t) {});
                      }) {
          static_cast<SrcT *>(c)->add_audio_output_callback(
              [](uint32_t frames, int64_t end_ts_us) {
                intercom_audio_client().on_speaker_played(frames, end_ts_us);
              });
        } else {
          (void)c;
        }
      };
    }
  }

  template <typename MicT>
  void bind_microphone(bool is_i2s_raw, MicT *mic) noexcept {
    if (mic == nullptr) return;
    MicAdapter &a = is_i2s_raw ? mic_i2s_ : mic_resampled_;
    a.ctx = mic;
    a.is_running_fn = +[](void *c) -> bool { return static_cast<MicT *>(c)->is_running(); };
    a.is_stopped_fn = +[](void *c) -> bool { return static_cast<MicT *>(c)->is_stopped(); };
    a.get_mute_fn = +[](void *c) -> bool { return static_cast<MicT *>(c)->get_mute_state(); };
    a.set_mute_fn = +[](void *c, bool m) { static_cast<MicT *>(c)->set_mute_state(m); };
    a.start_fn = +[](void *c) { static_cast<MicT *>(c)->start(); };
    a.stop_fn = +[](void *c) { static_cast<MicT *>(c)->stop(); };
    if (is_i2s_raw) {
      a.add_echo_cb_fn = +[](void *c) {
        static_cast<MicT *>(c)->add_data_callback([](const auto &cap) {
          if (cap.stream_info.get_bits_per_sample() == 16) {
            echo_meter_feed(cap.data.data(), cap.data.size());
          }
        });
      };
    } else {
      a.add_intercom_cb_fn = +[](void *c) {
        static_cast<MicT *>(c)->add_data_callback([](const auto &cap) {
          if (cap.stream_info.get_bits_per_sample() == 16 &&
              cap.stream_info.get_channels() == 1 && !cap.data.empty()) {
            int64_t cap_ts_us = 0;
            if constexpr (requires { cap.capture_time_us; }) {
              cap_ts_us = cap.capture_time_us;
            }
            intercom_audio_client().on_mic_pcm16(
                reinterpret_cast<const int16_t *>(cap.data.data()),
                cap.data.size() / sizeof(int16_t),
                cap_ts_us);
          }
        });
      };
    }
  }

  template <typename SwT>
  void bind_speaker_enable(SwT *sw) noexcept {
    if (sw == nullptr) return;
    spk_en_.ctx = sw;
    spk_en_.state_fn = +[](void *c) -> bool { return static_cast<SwT *>(c)->state; };
    spk_en_.turn_on_fn = +[](void *c) { static_cast<SwT *>(c)->turn_on(); };
    spk_en_.turn_off_fn = +[](void *c) { static_cast<SwT *>(c)->turn_off(); };
  }

  template <typename MwwT>
  void bind_mww(MwwT *mww) noexcept {
    if (mww == nullptr) return;
    mww_.ctx = mww;
    mww_.is_running_fn = +[](void *c) -> bool { return static_cast<MwwT *>(c)->is_running(); };
    mww_.start_fn = +[](void *c) { static_cast<MwwT *>(c)->start(); };
    mww_.stop_fn = +[](void *c) { static_cast<MwwT *>(c)->stop(); };
    mww_.primary_name_fn = +[](void *c) -> std::string {
      return ::latter_core::primary_wake_word_name(static_cast<MwwT *>(c));
    };
    mww_.apply_cutoffs_fn = +[](void *c, uint8_t nabu, uint8_t jarvis, uint8_t mycroft) {
      for (auto *m : static_cast<MwwT *>(c)->get_wake_words()) {
        if (m == nullptr) continue;
        const auto &id = m->get_id();
        if (id == "okay_nabu") m->set_probability_cutoff(nabu);
        else if (id == "hey_jarvis") m->set_probability_cutoff(jarvis);
        else if (id == "hey_mycroft") m->set_probability_cutoff(mycroft);
      }
    };
  }

  template <typename VaT>
  void bind_va(VaT *va) noexcept {
    if (va == nullptr) return;
    va_.ctx = va;
    va_.is_running_fn = +[](void *c) -> bool { return static_cast<VaT *>(c)->is_running(); };
    va_.is_running_or_cont_fn = +[](void *c) -> bool {
      return static_cast<VaT *>(c)->is_running_or_continuous();
    };
    va_.has_api_conn_fn = +[](void *c) -> bool {
      return static_cast<VaT *>(c)->get_api_connection() != nullptr;
    };
    va_.is_ww_audio_active_fn = +[](void *c) -> bool {
      return static_cast<VaT *>(c)->is_wake_word_audio_active();
    };
    va_.start_fn = +[](void *c, const std::string *ww) {
      auto *v = static_cast<VaT *>(c);
      v->set_wake_word(ww != nullptr ? *ww : std::string{});
      v->request_start(false, true);
    };
    va_.stop_fn = +[](void *c) { static_cast<VaT *>(c)->request_stop(); };
    va_.abort_fn = +[](void *c) { ::latter_core::abort_voice_assistant(static_cast<VaT *>(c)); };
    va_.on_client_auth_fn = +[](void *c, std::string_view ci, std::string_view ca) {
      ::latter_core::on_api_client_authenticated(static_cast<VaT *>(c), ci, ca);
    };
    va_.clean_disconnect_fn = +[](void *c) {
      ::latter_core::clean_disconnect_api_before_hibernate(static_cast<VaT *>(c));
    };
    va_.cycle_primary_ww_fn = +[](void *vc, void *mc) {
      ::latter_core::cycle_primary_wake_word(
          static_cast<VaT *>(vc),
          static_cast<::esphome::micro_wake_word::MicroWakeWord *>(mc));
    };
  }

  template <typename TsT>
  void bind_track_meta(TrackMetaSlot slot, TsT *ts) noexcept {
    if (ts == nullptr) return;
    auto &a = track_meta_[static_cast<size_t>(slot)];
    a.ctx = ts;
    a.publish_fn = +[](void *c, const char *s) { static_cast<TsT *>(c)->publish_state(s); };
  }

  template <typename SnsT>
  void bind_wifi_signal(SnsT *s) noexcept {
    if (s == nullptr) return;
    wifi_signal_.ctx = s;
    wifi_signal_.state_fn = +[](void *c) -> float { return static_cast<SnsT *>(c)->state; };
  }

  template <typename TsT>
  void bind_wifi_ip(TsT *s) noexcept {
    if (s == nullptr) return;
    wifi_ip_.ctx = s;
    wifi_ip_.state_fn = +[](void *c) -> std::string_view {
      const auto &st = static_cast<TsT *>(c)->state;
      return std::string_view(st.data(), st.size());
    };
  }

  template <typename BsT>
  void bind_battery_binary_sensor(uint8_t slot, BsT *bs) noexcept {
    if (bs == nullptr || slot >= 4U) return;
    auto &a = batt_bs_[slot];  // 0=usb, 1=charging, 2=low, 3=pwr_key
    a.ctx = bs;
    a.has_state_fn = +[](void *c) -> bool { return static_cast<BsT *>(c)->has_state(); };
    a.state_fn = +[](void *c) -> bool { return static_cast<BsT *>(c)->state; };
    a.publish_fn = +[](void *c, bool v) {
      if constexpr (requires(BsT *b) { b->publish_state(v); }) {
        static_cast<BsT *>(c)->publish_state(v);
      }
    };
  }

  template <typename SnsT>
  void bind_battery_float_sensor(uint8_t slot, SnsT *s) noexcept {
    if (s == nullptr || slot >= 2U) return;
    auto &a = batt_fs_[slot];  // 0=level, 1=voltage
    a.ctx = s;
    a.has_state_fn = +[](void *c) -> bool { return static_cast<SnsT *>(c)->has_state(); };
    a.state_fn = +[](void *c) -> float { return static_cast<SnsT *>(c)->state; };
    a.publish_fn = +[](void *c, float v) { static_cast<SnsT *>(c)->publish_state(v); };
  }

  template <typename TsT>
  void bind_battery_charge_state(TsT *ts) noexcept {
    if (ts == nullptr) return;
    batt_chg_text_.ctx = ts;
    batt_chg_text_.publish_fn = +[](void *c, const char *s) { static_cast<TsT *>(c)->publish_state(s); };
  }

#ifdef USE_I2C
  template <typename DacT, typename I2sT>
  void bind_audio_codec_hw(::esphome::i2c::I2CBus *bus, DacT *dac, I2sT *i2s_bus, bool has_es7210) noexcept {
    if (bus != nullptr && dac != nullptr) {
      register_es8311_audio_codec(
          bus, dac,
          +[](void *c, bool muted) {
            if (muted) static_cast<DacT *>(c)->set_mute_on();
            else static_cast<DacT *>(c)->set_mute_off();
          },
          has_es7210);
    }
    if (i2s_bus != nullptr) {
      i2s_bus_ctx_ = i2s_bus;
      i2s_init_low_emi_fn_ = +[](void *c) {
        auto *b = static_cast<I2sT *>(c);
        const auto pins = b->get_pin_config();
        hal::hal_audio_codec().init_low_emi(
            static_cast<int>(pins.mclk), static_cast<int>(pins.bclk),
            static_cast<int>(pins.ws), static_cast<int>(b->get_port()));
        hal::hal_audio_codec().configure_soft_ramp();
      };
    }
  }

  void bind_pmu_axp2101(::esphome::i2c::I2CBus *bus) noexcept {
    register_axp2101_pmu(bus);
  }

  void bind_rtc_pcf85063(::esphome::i2c::I2CBus *bus) noexcept {
    register_pcf85063_rtc(bus);
  }

  template <typename ImuT>
  void bind_imu_qmi8658(::esphome::i2c::I2CBus *bus, ImuT *imu_poller) noexcept {
    register_qmi8658_imu(
        bus, imu_poller,
        +[](void *c) {
          if (c != nullptr) static_cast<ImuT *>(c)->start_poller();
        },
        +[](void *c) {
          if (c != nullptr) static_cast<ImuT *>(c)->stop_poller();
        },
        +[](void *c, uint32_t ms) {
          if (c != nullptr) static_cast<ImuT *>(c)->set_update_interval(ms);
        });
  }
#endif

  // Direct YAML 1-line event entry points (invoked from slimmed modules/*.yaml)
  void on_boot_early() noexcept;
  void on_boot_late() noexcept;
  void on_api_client_connected(StringViewArg client_info, StringViewArg client_address) noexcept {
    this->on_api_client_connected_sv_(client_info.sv, client_address.sv);
  }
  void on_api_client_synced(StringViewArg client_info) noexcept {
    this->on_api_client_synced_sv_(client_info.sv);
  }
  void on_api_client_disconnected(StringViewArg client_info) noexcept {
    this->on_api_client_disconnected_sv_(client_info.sv);
  }
  void on_api_ping() noexcept;
  void on_api_push_v1(StringViewArg domain, StringViewArg payload) noexcept {
    this->on_api_push_v1_sv_(domain.sv, payload.sv);
  }
  void on_api_device_command(StringViewArg cmd) noexcept {
    this->on_api_device_command_sv_(cmd.sv);
  }
  void on_api_set_beacon_uuid(StringViewArg uuid) noexcept {
    this->on_api_set_beacon_uuid_sv_(uuid.sv);
  }
  void on_api_set_slots(bool is_area_slots, int req_id, int push_seq, StringViewArg area_id,
                        StringViewArg mode, int page, int total_pages, StringViewArg slots) noexcept {
    this->on_api_set_slots_sv_(is_area_slots, req_id, push_seq, area_id.sv, mode.sv, page,
                               total_pages, slots.sv);
  }
  void on_api_set_music_lyrics(int req_id, int push_seq, int chunk_index, int chunk_count,
                               StringViewArg track_key, bool synced, StringViewArg lines) noexcept {
    this->on_api_set_music_lyrics_sv_(req_id, push_seq, chunk_index, chunk_count, track_key.sv,
                                      synced, lines.sv);
  }
  void on_api_set_calendar_view(int req_id, int push_seq, int chunk_index, int chunk_count,
                                StringViewArg window_start, StringViewArg window_end,
                                StringViewArg events) noexcept {
    this->on_api_set_calendar_view_sv_(req_id, push_seq, chunk_index, chunk_count,
                                       window_start.sv, window_end.sv, events.sv);
  }
  void on_api_show_notification(StringViewArg title, StringViewArg message, StringViewArg priority,
                                int duration, bool chime, StringViewArg camera_url,
                                StringViewArg camera_entity, int alert_id) noexcept {
    this->on_api_show_notification_sv_(title.sv, message.sv, priority.sv, duration, chime,
                                       camera_url.sv, camera_entity.sv, alert_id);
  }

  void on_ota_begin() noexcept;
  void on_ota_progress(float pct) noexcept;
  void on_ota_end() noexcept;
  void on_ota_error_or_abort() noexcept;
  void on_time_sync(bool from_ha) noexcept;
  void on_boot_button_press() noexcept;

  // Online image / album art event hooks
  void on_remote_album_art_finished() noexcept;
  void on_remote_album_art_error() noexcept;
  void on_home_wallpaper_finished() noexcept;
  void on_home_wallpaper_error() noexcept;
  void on_screensaver_photo_finished() noexcept;
  void on_screensaver_photo_error() noexcept;
  void on_camera_snapshot_finished() noexcept;
  void on_camera_snapshot_error() noexcept;
  void on_local_album_art_display() noexcept;

  // Media player / Sendspin event hooks
  void on_sound_player_play() noexcept;
  void on_sound_player_idle() noexcept;
  void on_sendspin_group_state() noexcept;
  void on_local_mp_state() noexcept;
  void on_local_mp_announcement() noexcept;
  void on_local_mp_play() noexcept;
  void on_local_mp_pause() noexcept;
  void on_local_mp_idle() noexcept;
  void on_track_meta_changed(TrackMetaSlot slot, StringViewArg value) noexcept {
    this->on_track_meta_changed_sv_(slot, value.sv);
  }

  // Wake word & Voice Assistant event hooks
  void on_mww_detected(StringViewArg wake_word) noexcept {
    this->on_mww_detected_sv_(wake_word.sv);
  }
  void on_va_client_connected() noexcept;
  void on_va_client_disconnected() noexcept;
  void on_va_wake_word_detected() noexcept;
  void on_va_wake_word_rejected() noexcept;
  void on_va_listening() noexcept;
  void on_va_vad_changed(bool vad_start) noexcept;
  void on_va_stt_end(StringViewArg stt_text) noexcept {
    this->on_va_stt_end_sv_(stt_text.sv);
  }
  void on_va_intent_progress(StringViewArg text) noexcept {
    this->on_va_intent_progress_sv_(text.sv);
  }
  void on_va_tts_start() noexcept;
  void on_va_tts_end(StringViewArg url) noexcept {
    this->on_va_tts_end_sv_(url.sv);
  }
  void on_va_error(StringViewArg code, StringViewArg message) noexcept {
    this->on_va_error_sv_(code.sv, message.sv);
  }
  void on_va_timer_started(const std::string &id, const std::string &name,
                           uint32_t total_sec, uint32_t left_sec, bool is_active) noexcept;
  void on_va_timer_updated(const std::string &id, const std::string &name,
                           uint32_t total_sec, uint32_t left_sec, bool is_active) noexcept;
  void on_va_timer_cancelled(const std::string &id, const std::string &name) noexcept;
  void on_va_timer_finished(const std::string &id, const std::string &name) noexcept;
  void on_va_end() noexcept;

  void schedule_timeout(uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
    this->set_timeout(id, delay_ms, std::move(fn));
  }
  void cancel_scheduled_timeout(uint32_t id) { this->cancel_timeout(id); }

  // ============================================================================
  // ILatterRuntime overrides
  // ============================================================================
  const char *device_name() const noexcept override { return device_name_; }
  const char *friendly_name() const noexcept override { return friendly_name_; }
  const char *fw_version() const noexcept override { return fw_version_; }
  std::string fw_latest_version() const override;
  std::string fw_release_summary() const override;
  RuntimeTimeSnapshot current_time() const noexcept override;
  bool panel_is_on() const noexcept override;
  float panel_brightness() const noexcept override;
  bool wifi_connected() const noexcept override;
  float wifi_rssi() const noexcept override;
  std::string_view wifi_ip_addr() const noexcept override;
  bool ble_active() const noexcept override;
  bool api_connected_with_state_sub() const noexcept override;
  bool va_has_api_connection() const noexcept override;

  bool is_mww_running() const noexcept override;
  bool is_va_running() const noexcept override;
  bool is_local_mp_playing() const noexcept override;
  bool is_local_mp_paused() const noexcept override;
  bool is_local_mp_announcing() const noexcept override;
  bool is_local_mp_not_idle() const noexcept override;
  float local_mp_volume() const noexcept override;
  bool is_speaker_enabled() const noexcept override;
  bool is_speaker_busy() const noexcept override;
  bool is_tts_active() const noexcept override;
  bool is_announcement_running() const noexcept override;
  bool is_audio_busy_for_pm() const noexcept override;
  bool is_resume_music_running() const noexcept override;
  std::string primary_wake_word() const override;
  bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept override;
  int local_album_art_w() const noexcept override;
  bool remote_art_fetch_running() const noexcept override { return fetch_remote_art_pending_; }
  bool home_wallpaper_loaded() const noexcept override;
  bool screensaver_photo_loaded() const noexcept override;
  bool camera_snapshot_loaded() const noexcept override;
  void fill_audio_hw_snapshot(AudioHwSnapshot &out) const noexcept override;

  void note_wake_reason(WakeReason reason) noexcept override { ::latter_core::note_wake_reason(reason); }
  void wake_to_active() noexcept override;
  void turn_screen_off() noexcept override;
  void enter_screensaver(bool manual, bool refresh_only = false) noexcept override;
  void apply_power_policy() noexcept override;
  void sync_display_brightness(bool preview_skip_publish = false) noexcept override;
  void apply_panel_brightness_output(float state) noexcept override;
  void publish_display_state() noexcept override;
  void publish_device_telemetry() noexcept override;
  void start_instant_hibernation(HibernateReason reason) noexcept override;
  void start_hibernation_countdown() noexcept override;
  void enter_deep_sleep() noexcept override;
  void restart_device() noexcept override;
  void factory_reset_device() noexcept override;
  void check_firmware_update() noexcept override;
  void trigger_firmware_update() noexcept override;
  void set_ble_profile_logging(bool enabled) noexcept override;
  void apply_device_prefs_effects(uint32_t now_ms) noexcept override;
  void dismiss_notification(
      uint32_t now_ms, AlertDismissReason reason = AlertDismissReason::Other) noexcept override;
  void toggle_find_my(uint32_t now_ms) noexcept override;
  void menu_scroll_transition(uint32_t now_ms) noexcept override;
  void ensure_ui_anim_poller() noexcept override;
  void set_ui_anim_poller(bool want) noexcept override;
  void schedule_throttled_disp_update() noexcept override;
  void on_boot_sync_settled(uint32_t now_ms) noexcept override;

  void sync_output_volume(int mode_hint = 0) noexcept override;
  void sync_audio_hw(int hint_flags = 0) noexcept override;
  void apply_wake_word_sensitivities() noexcept override;
  void stop_mww() noexcept override;
  void cycle_primary_wake_word() noexcept override;
  void start_va() noexcept override;
  void toggle_va() noexcept override;
  void cancel_va() noexcept override;
  void abort_va() noexcept override;
  void preempt_va_for_alert() noexcept override;
  void play_alarm_sound() noexcept override;
  void stop_alarm_sound() noexcept override;
  void play_alert_chime(AlertChimeId chime_id) noexcept override;
  void stop_alert_chime() noexcept override;
  void play_game_sfx(int sfx_id) noexcept override;
  void resume_music_after_va() noexcept override;
  void media_idle_finish() noexcept override;
  void set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept override;
  void set_local_speaker_vol_pct(int pct) noexcept override;
  void pause_local_mp() noexcept override;
  void stop_local_mp() noexcept override;
  void clear_local_track_meta() noexcept override;
  void toggle_ha_music(uint32_t now_ms) noexcept override;
  void clear_ha_music_queue(uint32_t now_ms) noexcept override;
  void step_music_local_volume_pct(int vol_pct) noexcept override;
  void play_music_slot(int slot_1based, uint32_t now_ms) noexcept override;
  void speaker_activate_target(bool transfer_queue, uint32_t now_ms) noexcept override;
  void speaker_join_target(uint32_t now_ms) noexcept override;
  void speaker_unjoin_target(uint32_t now_ms) noexcept override;
  void stop_doorbell_audio() noexcept override;
  void intercom_call_device(std::string_view target_slug, uint32_t now_ms) noexcept override;
  void intercom_call_area(std::string_view area_id, uint32_t now_ms) noexcept override;
  void intercom_call_doorbell(bool listen_only, uint32_t now_ms) noexcept override;
  void intercom_answer_call(uint32_t now_ms) noexcept override;
  void intercom_decline_call(uint32_t now_ms) noexcept override;
  void intercom_hangup_call(uint32_t now_ms) noexcept override;
  void intercom_toggle_mute(uint32_t now_ms) noexcept override;
  void intercom_set_ptt(bool talking, uint32_t now_ms) noexcept override;
  void intercom_quick_reply(std::string_view message, uint32_t now_ms) noexcept override;
  void sync_intercom_call_audio(uint32_t now_ms) noexcept override;
  void start_dictation(DictationTarget target) noexcept override;

  void fetch_remote_art_debounced() noexcept override;
  void stop_remote_art_fetch() noexcept override;
  void fetch_wallpaper_debounced() noexcept override;
  void stop_wallpaper_fetch() noexcept override;
  void fetch_screensaver_photo_now() noexcept override;
  void fetch_screensaver_photo_debounced() noexcept override;
  void release_screensaver_photo_art() noexcept override;
  void fetch_camera_snapshot() noexcept override;
  void fetch_on_demand_camera() noexcept override;
  void release_hidden_camera() noexcept override;
  void sync_camera_stream() noexcept override;
  void stop_camera_stream() noexcept override;
  void stop_and_release_all_fetchers(bool keep_wallpaper) noexcept override;

  void on_pwr_key_press(uint32_t now_ms) noexcept override;
  void on_pwr_key_release(uint32_t now_ms) noexcept override;
  void on_usb_power_changed(bool usb_connected, uint32_t now_ms) noexcept override;
  void on_battery_status_updated(bool is_charging, const char *charge_state_text,
                                 uint32_t now_ms) noexcept override;
  void on_battery_sample_updated(bool cutoff_tripped, uint32_t now_ms) noexcept override;
  void update_battery_level_sensor() noexcept override;
  void on_imu_wom_wake(uint32_t now_ms) noexcept override;
  void on_motion_poller_changed(bool active) noexcept override;

 protected:
  void on_api_client_connected_sv_(std::string_view client_info, std::string_view client_address) noexcept;
  void on_api_client_synced_sv_(std::string_view client_info) noexcept;
  void on_api_client_disconnected_sv_(std::string_view client_info) noexcept;
  void on_api_push_v1_sv_(std::string_view domain, std::string_view payload) noexcept;
  void on_api_device_command_sv_(std::string_view cmd) noexcept;
  void on_api_set_beacon_uuid_sv_(std::string_view uuid) noexcept;
  void on_api_set_slots_sv_(bool is_area_slots, int req_id, int push_seq, std::string_view area_id,
                            std::string_view mode, int page, int total_pages, std::string_view slots) noexcept;
  void on_api_set_music_lyrics_sv_(int req_id, int push_seq, int chunk_index, int chunk_count,
                                   std::string_view track_key, bool synced, std::string_view lines) noexcept;
  void on_api_set_calendar_view_sv_(int req_id, int push_seq, int chunk_index, int chunk_count,
                                    std::string_view window_start, std::string_view window_end,
                                    std::string_view events) noexcept;
  void on_api_show_notification_sv_(std::string_view title, std::string_view message,
                                    std::string_view priority, int duration, bool chime,
                                    std::string_view camera_url, std::string_view camera_entity,
                                    int alert_id) noexcept;
  void on_track_meta_changed_sv_(TrackMetaSlot slot, std::string_view value) noexcept;
  void on_mww_detected_sv_(std::string_view wake_word) noexcept;
  void on_va_stt_end_sv_(std::string_view stt_text) noexcept;
  void on_va_intent_progress_sv_(std::string_view text) noexcept;
  void on_va_tts_end_sv_(std::string_view url) noexcept;
  void on_va_error_sv_(std::string_view code, std::string_view message) noexcept;

  // Non-blocking FSM enums replacing YAML delay / wait_until / script.wait blocks
  enum class AudioHwStage : uint8_t {
    Idle = 0,
    WaitSpeakerStart,
    WaitPaBiasSettle,
    WaitMwwAdcSettle,
    WaitMicRunning,
    WaitIntercomMicReady,
    WaitIntercomMicRunning,
  };

  enum class AudioHwCont : uint8_t {
    None = 0,
    StartVaNow,
    StartVaWakeWord,
    StartDictationVa,
    FinishBeginVaTts,
    FinishLocalPlay,
    FinishAnnouncement,
    StartAlarmClip,
    StartChimeClip,
    StartGameSfxClip,
    ResumeMusicAfterDrain,
    StartIntercomMic,
  };

  enum class VaDrainStage : uint8_t {
    Idle = 0,
    WaitAnnounceStart,
    WaitNotAnnouncing,
    WaitAnnMixerDrain,
    WaitPhysSpkDrain,
  };

  enum class VaPauseStage : uint8_t {
    Idle = 0,
    PauseWaitMixer,
    PauseWaitRemoteEcho,
  };

  enum class VaLifecycleStage : uint8_t {
    Idle = 0,
    CancelWaitIdle,
    VaEndWaitStop,
  };

  enum class VaRestoreStage : uint8_t {
    Idle = 0,
    WaitResume,
    Delay,
  };

  enum class SoundStage : uint8_t {
    Idle = 0,
    AlarmPreBoostMute,
    AlarmWaitPlayStart,
    AlarmWaitClipEnd,
    AlarmInterClipGap,
    ChimePreBoostMute,
    ChimeWaitPlayStart,
    ChimeWaitClipEnd,
    ChimeIntercomGap,
    ChimeWaitMixerDrain,
    ChimeTailDrain,
    StopAlarmWaitMixer,
    StopAlarmDmaFlush,
  };

  enum class PowerStage : uint8_t {
    Idle = 0,
    HibCountdown,
    HibPreSleepDelay,
    HibWaitPwrKeyRelease,
    HibPreDisconnectDelay,
    HibPostDisconnectDelay,
    RestartDelay,
    FactoryResetDelay,
  };

  void bind_timeout_bridge_() noexcept;
  void send_device_hello_() noexcept;
  void panel_prepare_power_down_(bool update_lifecycle, bool wait_dcs_sleep) noexcept;
  void prepare_hibernation_teardown_(int countdown_sec) noexcept;
  void enter_hardware_hibernate_() noexcept;
  void handle_crown_button_press_(bool is_long, uint32_t now_ms) noexcept;
  void begin_va_tts_response_() noexcept;
  void start_va_tts_drain_() noexcept;
  void begin_pause_music_then_(AudioHwCont next_cont, uint32_t now_ms) noexcept;
  void finish_va_listening_after_pause_() noexcept;
  void arm_va_restore_display_(uint32_t now_ms) noexcept;
  void cancel_va_subflows_() noexcept;
  void start_sync_audio_hw_(int hint_flags, AudioHwCont cont) noexcept;
  void run_audio_hw_cont_(AudioHwCont cont) noexcept;
  void finish_audio_hw_mww_stage_(uint32_t now_ms) noexcept;
  void finish_announcement_after_mute_(uint32_t now_ms) noexcept;
  void execute_remote_art_fetch_check_() noexcept;
  void execute_wallpaper_fetch_check_() noexcept;

  bool has_active_va_flow_() const noexcept {
    return (this->va_pause_stage_ != VaPauseStage::Idle) ||
           (this->va_lifecycle_stage_ != VaLifecycleStage::Idle) ||
           this->resume_music_wait_drain_ ||
           (this->va_restore_stage_ != VaRestoreStage::Idle) ||
           this->ann_pre_boost_mute_;
  }
  // Periodic & FSM steppers invoked from loop()
  void step_audio_hw_fsm_(uint32_t now_ms) noexcept;
  void step_va_drain_fsm_(uint32_t now_ms) noexcept;
  void step_va_flow_fsm_(uint32_t now_ms) noexcept;
  void step_sound_fsm_(uint32_t now_ms) noexcept;
  void step_power_fsm_(uint32_t now_ms) noexcept;
  void step_remote_art_wait_(uint32_t now_ms) noexcept;
  void tick_1s_(uint32_t now_ms) noexcept;
  void tick_60s_(uint32_t now_ms) noexcept;
  void tick_250ms_(uint32_t now_ms) noexcept;
  void tick_motion_200ms_(uint32_t now_ms) noexcept;
  void tick_audio_arbitrator_(uint32_t now_ms) noexcept;
  void stop_doorbell_audio_and_hw_(uint32_t now_ms) noexcept;
  void stop_doorbell_audio_blocking_(uint32_t wait_ms) noexcept;

  static bool spk_unplayed_(const SpeakerAdapter &s) noexcept;
  static bool spk_running_unplayed_(const SpeakerAdapter &s) noexcept;
  void schedule_camera_snapshot_fetch_(uint32_t delay_ms) noexcept;

  const char *device_name_{"latter-device"};
  const char *friendly_name_{"Latter Device"};
  const char *fw_version_{"0.9.0"};
  uint32_t announcement_buffer_s_{1U};

  // Bound ESPHome component adapters
  DisplayAdapter disp_{};
  BleBeaconAdapter ble_{};
  BacklightLightAdapter light_{};
  TimeClockAdapter ha_time_{};
  TimeClockAdapter sntp_time_{};
  FirmwareUpdateAdapter fw_upd_{};
  void *ota_esphome_ctx_{nullptr};
  bool (*ota_esphome_in_loop_fn_)(void *){nullptr};
  void *safe_mode_ctx_{nullptr};
  void (*safe_mode_mark_ok_fn_)(void *){nullptr};
  ButtonAdapter btn_restart_{};
  ButtonAdapter btn_factory_reset_{};
  OnlineImageAdapter online_imgs_[static_cast<size_t>(OnlineImgSlot::COUNT)]{};
  LocalAlbumArtAdapter local_art_{};
  MediaPlayerAdapter media_players_[static_cast<size_t>(MediaPlayerSlot::COUNT)]{};
  SpeakerAdapter phys_spk_{};
  SpeakerAdapter mixers_[static_cast<size_t>(MixerSlot::COUNT)]{};
  MicAdapter mic_resampled_{};
  MicAdapter mic_i2s_{};
  SwitchAdapter spk_en_{};
  MwwAdapter mww_{};
  VaAdapter va_{};
  TextSensorAdapter track_meta_[static_cast<size_t>(TrackMetaSlot::COUNT)]{};
  FloatSensorAdapter wifi_signal_{};
  TextSensorAdapter wifi_ip_{};
  BinarySensorAdapter batt_bs_[4]{};
  FloatSensorAdapter batt_fs_[2]{};
  TextSensorAdapter batt_chg_text_{};
  void *i2s_bus_ctx_{nullptr};
  void (*i2s_init_low_emi_fn_)(void *){nullptr};

  // High-frequency loop requester during active audio FSMs
  ::esphome::HighFrequencyLoopRequester audio_hf_{};
  bool audio_hf_held_{false};
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  bool ps_listener_registered_{false};
#endif

  // Periodic loop() schedules
  uint32_t last_1s_ms_{0U};
  uint32_t last_60s_ms_{0U};
  uint32_t last_5min_ms_{0U};
  uint32_t last_fast_tick_ms_{0U};
  uint32_t fast_tick_interval_ms_{250U};  // 0 = stopped, 250 or 1000
  uint32_t last_anim_20ms_{0U};
  uint32_t last_ss_anim_20ms_{0U};
  uint32_t last_motion_200ms_{0U};
  uint32_t last_fw_check_ms_{0U};
  uint32_t last_tel_pub_ms_{0U};
  uint32_t last_seen_ha_conn_ms_{0U};
  bool ss_anim_on_{false};
  bool motion_poller_active_{false};

  // Motion & pickup filter state (moved from modules/motion_service.yaml)
  float grav_x_{0.0f};
  float grav_y_{0.0f};
  float grav_z_{1.0f};
  uint32_t last_grav_ms_{0U};
  uint32_t last_shake_ms_{0U};
  uint32_t pickup_last_active_ms_{0U};
  bool pickup_active_{false};

  // Cached delta trackers
  int8_t prev_ble_active_{-1};
  int8_t last_ducked_{-1};
  int last_ss_state_{-1};
  int last_mp_state_{-1};
  float last_mp_vol_{-1.0f};
  char last_chg_text_[24]{};
  bool low_batt_logged_{false};
  bool prev_alarm_blink_{false};
  uint32_t last_boot_btn_ms_{0U};
  uint32_t last_crown_press_ms_{0U};
  bool pwr_key_watch_active_{false};
  bool fetch_remote_art_pending_{false};
  uint8_t remote_art_wait_stage_{0U};  // 0=idle, 1=wait_not_playing, 2=delay_250ms
  uint32_t remote_art_wait_ms_{0U};
  uint32_t inflight_art_started_ms_{0U};
  uint32_t inflight_wp_started_ms_{0U};
  uint32_t inflight_ss_started_ms_{0U};
  bool listening_after_pause_pending_{false};

  // Non-blocking FSM state
  AudioHwStage audio_hw_stage_{AudioHwStage::Idle};
  AudioHwCont audio_hw_cont_{AudioHwCont::None};
  AudioHwDesiredState audio_hw_desired_{};
  int audio_hw_flags_{0};
  uint32_t audio_hw_stage_ms_{0U};
  MwwStartGuard mww_start_guard_{};

  VaDrainStage va_drain_stage_{VaDrainStage::Idle};
  uint32_t va_drain_stage_ms_{0U};

  // Orthogonal VA / Announcement / Music-Resume / Display-Restore sub-FSMs (zero cross-clobber)
  VaPauseStage va_pause_stage_{VaPauseStage::Idle};
  AudioHwCont va_pause_cont_{AudioHwCont::None};
  uint32_t va_pause_stage_ms_{0U};

  VaLifecycleStage va_lifecycle_stage_{VaLifecycleStage::Idle};
  uint32_t va_lifecycle_stage_ms_{0U};

  bool resume_music_wait_drain_{false};
  uint32_t resume_music_wait_ms_{0U};
  bool resume_music_active_{false};

  VaRestoreStage va_restore_stage_{VaRestoreStage::Idle};
  uint32_t va_restore_stage_ms_{0U};
  bool va_restore_pending_{false};

  bool ann_pre_boost_mute_{false};
  uint32_t ann_pre_boost_mute_ms_{0U};

  SoundStage sound_stage_{SoundStage::Idle};
  uint32_t sound_stage_ms_{0U};
  AlertChimeId pending_chime_{AlertChimeId::Notify};
  int pending_sfx_id_{1};

  PowerStage power_stage_{PowerStage::Idle};
  uint32_t power_stage_ms_{0U};
  uint32_t power_stage_dur_ms_{1000U};

  bool intercom_mic_owned_{false};
  bool intercom_paused_music_{false};
};

LatterRuntime *&global_latter_runtime_ptr() noexcept;

inline LatterRuntime &latter_runtime_component() noexcept {
  return *global_latter_runtime_ptr();
}

}  // namespace latter_core
