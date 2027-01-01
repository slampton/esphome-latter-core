#pragma once

// ==============================================================================
// Latter Core Native C++20 Runtime Component (components/latter_core/latter_runtime.h)
// ==============================================================================
// Direct ESPHome Component implementing ILatterRuntime using standard ESPHome
// base-class pointers (zero intermediate {void *ctx, op_fn} adapter structs,
// except LocalArtBinding where upstream display::BaseImage lacks get_data_start).
// ==============================================================================

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/components/audio/audio.h"
#include "esphome/components/audio_dac/audio_dac.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/display/display.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/media_player/media_player.h"
#include "esphome/components/microphone/microphone.h"
#include "esphome/components/mixer/speaker/mixer_speaker.h"
#include "esphome/components/online_image/online_image.h"
#include "esphome/components/safe_mode/safe_mode.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/speaker/speaker.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/components/update/update_entity.h"

#if __has_include("esphome/components/latter_beacon/latter_beacon.h")
#include "esphome/components/latter_beacon/latter_beacon.h"
#define LATTER_HAS_BEACON_HDR 1
#elif __has_include("../latter_beacon/latter_beacon.h")
#include "../latter_beacon/latter_beacon.h"
#define LATTER_HAS_BEACON_HDR 1
#elif __has_include("latter_beacon.h")
#include "latter_beacon.h"
#define LATTER_HAS_BEACON_HDR 1
#else
#define LATTER_HAS_BEACON_HDR 0
namespace esphome::latter_beacon { class LatterBeacon; }
#endif

#if defined(USE_MICRO_WAKE_WORD) && __has_include("esphome/components/micro_wake_word/micro_wake_word.h")
#include "esphome/components/micro_wake_word/micro_wake_word.h"
#define LATTER_HAS_MWW_HDR 1
#else
#define LATTER_HAS_MWW_HDR 0
namespace esphome::micro_wake_word { class MicroWakeWord; }
#endif

#if defined(USE_VOICE_ASSISTANT) && __has_include("esphome/components/voice_assistant/voice_assistant.h")
#include "esphome/components/voice_assistant/voice_assistant.h"
#define LATTER_HAS_VA_HDR 1
#else
#define LATTER_HAS_VA_HDR 0
namespace esphome::voice_assistant { class VoiceAssistant; }
#endif

#if __has_include("esphome/components/i2s_audio/i2s_audio.h")
#include "esphome/components/i2s_audio/i2s_audio.h"
#define LATTER_HAS_I2S_AUDIO_HDR 1
#else
#define LATTER_HAS_I2S_AUDIO_HDR 0
namespace esphome::i2s_audio { class I2SAudioComponent; }
#endif

#include "audio_router.h"
#include "esphome_bridge.h"
#include "hal/hal_drivers.h"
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
#include <cstddef>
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
    requires requires(const T &t) { t.empty(); t.c_str(); t.size(); } &&
             (!std::is_same_v<std::remove_cvref_t<T>, std::string>) &&
             (!std::is_same_v<std::remove_cvref_t<T>, std::string_view>)
  constexpr StringViewArg(const T &ref) noexcept
      : sv(ref.empty() ? std::string_view{} : std::string_view(ref.c_str(), ref.size())) {}
};

// Reserved LatterRuntime timeout IDs (0x4C410020U..0x4C41003FU)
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

enum class OnlineImgSlot : uint8_t { RemoteAlbum = 0, HomeWallpaper = 1, ScreensaverPhoto = 2, CameraSnapshot = 3, COUNT = 4 };
enum class MixerSlot : uint8_t { Media = 0, Announcement = 1, Sound = 2, Intercom = 3, COUNT = 4 };
enum class MediaPlayerSlot : uint8_t { Local = 0, Sound = 1, SendspinGroup = 2, COUNT = 3 };
enum class TrackMetaSlot : uint8_t { Title = 0, Artist = 1, Album = 2, COUNT = 3 };
enum class DispPanelOp : uint8_t { CutOffNoWait = 0, CutOffWait = 1, DcsPoll = 2, SetBri = 3, OtaBegin = 4, OtaEnd = 5 };

inline constexpr int kMpIdle = 1;
inline constexpr int kMpPlaying = 2;
inline constexpr int kMpPaused = 3;
inline constexpr int kMpAnnouncing = 4;
inline constexpr uint8_t kMpCmdPlay = 0U;
inline constexpr uint8_t kMpCmdPause = 1U;
inline constexpr uint8_t kMpCmdStop = 2U;

struct AlarmTimeAdapter {
  bool valid{false};
  int hour{0}, minute{0}, second{0}, day_of_week{1};
  uint32_t timestamp{0U};
  constexpr bool is_valid() const noexcept { return valid; }
};

// Kept 2-pointer binding ONLY where upstream display::BaseImage lacks get_data_start().
struct LocalArtBinding {
  ::esphome::display::BaseImage *img{nullptr};
  const uint8_t *(*data_fn)(const ::esphome::display::BaseImage *){nullptr};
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

  void set_device_identity(const char *name, const char *friendly_name, const char *fw_version) noexcept {
    if (name != nullptr) device_name_ = name;
    if (friendly_name != nullptr) friendly_name_ = friendly_name;
    if (fw_version != nullptr) fw_version_ = fw_version;
  }
  void set_announcement_buffer_s(uint32_t sec) noexcept { announcement_buffer_s_ = (sec > 0U) ? sec : 1U; }
  void configure_hibernate_holds(const hal::HibernateHoldPin *pins, size_t count) noexcept {
    hal::hal_power_sleep().configure_hibernate_holds(pins, count);
  }

  // Direct ESPHome base-class pointer bindings invoked by components/latter_core/__init__.py
  template <typename DispT>
  void bind_display(DispT *disp) noexcept {
    if (disp == nullptr) return;
    disp_ = disp;
    disp_panel_op_ = +[](::esphome::display::Display *d, DispPanelOp op, float val) -> bool {
      auto *typed = static_cast<DispT *>(d);
      switch (op) {
        case DispPanelOp::CutOffNoWait: ::latter_core::hal_panel_cut_off(typed, false); return true;
        case DispPanelOp::CutOffWait: ::latter_core::hal_panel_cut_off(typed, true); return true;
        case DispPanelOp::DcsPoll: ::latter_core::hal_panel_dcs_poll(typed); return true;
        case DispPanelOp::SetBri: return ::latter_core::hal_set_display_brightness_f(typed, val);
        case DispPanelOp::OtaBegin: ::latter_core::handle_ota_begin(typed, ::latter_core::runtime_state()); return true;
        case DispPanelOp::OtaEnd: ::latter_core::handle_ota_end(typed, ::latter_core::runtime_state()); return true;
      }
      return false;
    };
  }

  void bind_ble_beacon(::esphome::latter_beacon::LatterBeacon *ble) noexcept { ble_ = ble; }
  void bind_backlight_light(::esphome::light::LightState *light) noexcept { light_ = light; }
  void bind_time_source(bool is_ha, ::esphome::time::RealTimeClock *clk) noexcept {
    (is_ha ? ha_time_ : sntp_time_) = clk;
  }
  void bind_firmware_update(::esphome::update::UpdateEntity *upd) noexcept { fw_upd_ = upd; }
  void bind_ota_esphome(::esphome::Component *ota) noexcept { ota_esphome_ = ota; }
  void bind_safe_mode(::esphome::safe_mode::SafeModeComponent *sm) noexcept { safe_mode_ = sm; }
  void bind_internal_button(bool is_factory_reset, ::esphome::button::Button *btn) noexcept {
    (is_factory_reset ? btn_factory_reset_ : btn_restart_) = btn;
  }
  void bind_online_image(OnlineImgSlot slot, ::esphome::online_image::OnlineImage *img) noexcept {
    online_imgs_[static_cast<size_t>(slot)] = img;
  }
  template <typename ImgT>
  void bind_local_album_art(ImgT *img) noexcept {
    if (img == nullptr) return;
    local_art_.img = img;
    local_art_.data_fn = +[](const ::esphome::display::BaseImage *b) -> const uint8_t * {
      return static_cast<const ImgT *>(b)->get_data_start();
    };
  }
  void bind_media_player(MediaPlayerSlot slot, ::esphome::media_player::MediaPlayer *mp) noexcept {
    media_players_[static_cast<size_t>(slot)] = mp;
  }
  void bind_physical_speaker(::esphome::speaker::Speaker *spk) noexcept { phys_spk_ = spk; }
  void bind_mixer_source(MixerSlot slot, ::esphome::mixer_speaker::SourceSpeaker *src) noexcept {
    mixers_[static_cast<size_t>(slot)] = src;
  }
  void bind_microphone(bool is_i2s_raw, ::esphome::microphone::Microphone *mic) noexcept {
    (is_i2s_raw ? mic_i2s_ : mic_resampled_) = mic;
  }
  void bind_speaker_enable(::esphome::switch_::Switch *sw) noexcept { spk_en_ = sw; }
  void bind_mww(::esphome::micro_wake_word::MicroWakeWord *mww) noexcept { mww_ = mww; }
  void bind_va(::esphome::voice_assistant::VoiceAssistant *va) noexcept { va_ = va; }
  void bind_track_meta(TrackMetaSlot slot, ::esphome::text_sensor::TextSensor *ts) noexcept {
    track_meta_[static_cast<size_t>(slot)] = ts;
  }
  void bind_wifi_signal(::esphome::sensor::Sensor *s) noexcept { wifi_signal_ = s; }
  void bind_wifi_ip(::esphome::text_sensor::TextSensor *s) noexcept { wifi_ip_ = s; }
  void bind_battery_binary_sensor(uint8_t slot, ::esphome::binary_sensor::BinarySensor *bs) noexcept {
    if (slot < 4U) batt_bs_[slot] = bs;
  }
  void bind_battery_float_sensor(uint8_t slot, ::esphome::sensor::Sensor *s) noexcept {
    if (slot < 2U) batt_fs_[slot] = s;
  }
  void bind_battery_charge_state(::esphome::text_sensor::TextSensor *ts) noexcept {
    batt_chg_text_ = ts;
  }

#ifdef USE_I2C
  void bind_audio_codec_hw(::esphome::i2c::I2CBus *bus, ::esphome::audio_dac::AudioDac *dac,
                           ::esphome::i2s_audio::I2SAudioComponent *i2s_bus, bool has_es7210) noexcept {
    if (bus != nullptr && dac != nullptr) {
      register_es8311_audio_codec(
          bus, dac,
          +[](void *c, bool muted) {
            auto *d = static_cast<::esphome::audio_dac::AudioDac *>(c);
            if (muted) (void)d->set_mute_on();
            else (void)d->set_mute_off();
          },
          has_es7210);
    }
    i2s_bus_ = i2s_bus;
  }
  void bind_pmu_axp2101(::esphome::i2c::I2CBus *bus) noexcept { register_axp2101_pmu(bus); }
  void bind_rtc_pcf85063(::esphome::i2c::I2CBus *bus) noexcept { register_pcf85063_rtc(bus); }
  void bind_imu_qmi8658(::esphome::i2c::I2CBus *bus, ::esphome::PollingComponent *imu_poller) noexcept {
    register_qmi8658_imu(
        bus, imu_poller,
        +[](void *c) { if (c != nullptr) static_cast<::esphome::PollingComponent *>(c)->start_poller(); },
        +[](void *c) { if (c != nullptr) static_cast<::esphome::PollingComponent *>(c)->stop_poller(); },
        +[](void *c, uint32_t ms) {
          if (c != nullptr) static_cast<::esphome::PollingComponent *>(c)->set_update_interval(ms);
        });
  }
#endif

  // Direct YAML event entry points
  void on_boot_early() noexcept;
  void on_boot_late() noexcept;
  void on_api_client_connected(StringViewArg client_info, StringViewArg client_address) noexcept;
  void on_api_client_synced(StringViewArg client_info) noexcept;
  void on_api_client_disconnected(StringViewArg client_info) noexcept;
  void on_api_ping() noexcept;
  void on_api_push_v1(StringViewArg domain, StringViewArg payload) noexcept;
  void on_api_device_command(StringViewArg cmd) noexcept;
  void on_api_set_beacon_uuid(StringViewArg uuid) noexcept;
  void on_api_set_slots(bool is_area_slots, int req_id, int push_seq, StringViewArg area_id,
                        StringViewArg mode, int page, int total_pages, StringViewArg slots) noexcept;
  void on_api_set_music_lyrics(int req_id, int push_seq, int chunk_index, int chunk_count,
                               StringViewArg track_key, bool synced, StringViewArg lines) noexcept;
  void on_api_set_calendar_view(int req_id, int push_seq, int chunk_index, int chunk_count,
                                StringViewArg window_start, StringViewArg window_end,
                                StringViewArg events) noexcept;
  void on_api_show_notification(StringViewArg title, StringViewArg message, StringViewArg priority,
                                int duration, bool chime, StringViewArg camera_url,
                                StringViewArg camera_entity, int alert_id) noexcept;
  void on_ota_begin() noexcept;
  void on_ota_progress(float pct) noexcept;
  void on_ota_end() noexcept;
  void on_ota_error_or_abort() noexcept;
  void on_time_sync(bool from_ha) noexcept;
  void on_boot_button_press() noexcept;

  // Online image, media player & Voice Assistant event hooks
  void on_remote_album_art_finished() noexcept;
  void on_remote_album_art_error() noexcept;
  void on_home_wallpaper_finished() noexcept;
  void on_home_wallpaper_error() noexcept;
  void on_screensaver_photo_finished() noexcept;
  void on_screensaver_photo_error() noexcept;
  void on_camera_snapshot_finished() noexcept;
  void on_camera_snapshot_error() noexcept;
  void on_local_album_art_display() noexcept;
  void on_sound_player_play() noexcept;
  void on_sound_player_idle() noexcept;
  void on_sendspin_group_state() noexcept;
  void on_local_mp_state() noexcept;
  void on_local_mp_announcement() noexcept;
  void on_local_mp_play() noexcept;
  void on_local_mp_pause() noexcept;
  void on_local_mp_idle() noexcept;
  void on_track_meta_changed(TrackMetaSlot slot, StringViewArg value) noexcept;
  void on_mww_detected(StringViewArg wake_word) noexcept;
  void on_va_client_connected() noexcept;
  void on_va_client_disconnected() noexcept;
  void on_va_wake_word_detected() noexcept;
  void on_va_wake_word_rejected() noexcept;
  void on_va_listening() noexcept;
  void on_va_vad_changed(bool vad_start) noexcept;
  void on_va_stt_end(StringViewArg stt_text) noexcept;
  void on_va_intent_progress(StringViewArg text) noexcept;
  void on_va_tts_start() noexcept;
  void on_va_tts_end(StringViewArg url) noexcept;
  void on_va_error(StringViewArg code, StringViewArg message) noexcept;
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

  // ILatterRuntime overrides (28 slimmed cross-component virtuals)
  RuntimeIdentity identity() const noexcept override { return {device_name_, friendly_name_, fw_version_}; }
  RuntimeLiveStatus live_status() const noexcept override;
  void query_system_strings(std::string &fw_latest, std::string &fw_summary,
                            std::string &wake_word) const override;
  RuntimeTimeSnapshot current_time() const noexcept override;
  bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept override;
  void fill_audio_hw_snapshot(AudioHwSnapshot &out) const noexcept override;

  void wake_to_active() noexcept override;
  void turn_screen_off() noexcept override;
  void enter_screensaver(bool manual, bool refresh_only = false) noexcept override;
  void device_power_op(DevicePowerOp op, HibernateReason reason = HibernateReason::OTHER) noexcept override;
  void apply_power_policy() noexcept override;
  void sync_display_brightness(bool preview_skip_publish = false) noexcept override;
  void publish_display_state() noexcept override;
  void apply_device_prefs_effects(uint32_t now_ms) noexcept override;
  void dismiss_notification(uint32_t now_ms, AlertDismissReason reason = AlertDismissReason::Other) noexcept override;
  void toggle_find_my(uint32_t now_ms) noexcept override;
  void menu_scroll_transition(uint32_t now_ms) noexcept override;
  void set_ui_anim_poller(bool want) noexcept override;

  void sync_audio_hw(int hint_flags = 0) noexcept override;
  void va_op(VaRuntimeOp op) noexcept override;
  void sound_op(SoundRuntimeOp op, int arg = 0) noexcept override;
  void set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept override;
  void music_op(MusicRuntimeOp op, int arg = 0, uint32_t now_ms = 0U) noexcept override;
  void intercom_op(IntercomRuntimeOp op, std::string_view target = {}, bool flag = false,
                   uint32_t now_ms = 0U) noexcept override;
  void start_dictation(DictationTarget target) noexcept override;

  void media_fetch_op(MediaFetchOp op) noexcept override;
  void sync_camera_stream() noexcept override;
  void stop_camera_stream() noexcept override;

  // Direct non-virtual ESP32 runtime & HAL helpers
  bool panel_is_on() const noexcept { return light_ != nullptr && light_->current_values.is_on(); }
  float panel_brightness() const noexcept {
    return (light_ != nullptr) ? light_->current_values.get_brightness() : 0.8f;
  }
  bool ble_active() const noexcept {
#if LATTER_HAS_BEACON_HDR
    return ble_ != nullptr && ble_->is_active();
#else
    return false;
#endif
  }
  bool is_mww_running() const noexcept {
#if LATTER_HAS_MWW_HDR
    return mww_ != nullptr && mww_->is_running();
#else
    return false;
#endif
  }
  bool is_va_running() const noexcept {
#if LATTER_HAS_VA_HDR
    return va_ != nullptr && va_->is_running();
#else
    return false;
#endif
  }
  bool va_has_api_connection() const noexcept {
#if LATTER_HAS_VA_HDR
    return va_ != nullptr && va_->get_api_connection() != nullptr;
#else
    return false;
#endif
  }
  std::string primary_wake_word() const {
#if LATTER_HAS_MWW_HDR
    return (mww_ != nullptr) ? primary_wake_word_name(mww_) : std::string("None");
#else
    return std::string("None");
#endif
  }
  bool is_local_mp_playing() const noexcept { return mp_state_(MediaPlayerSlot::Local) == kMpPlaying; }
  bool is_local_mp_paused() const noexcept { return mp_state_(MediaPlayerSlot::Local) == kMpPaused; }
  bool is_local_mp_announcing() const noexcept { return mp_state_(MediaPlayerSlot::Local) == kMpAnnouncing; }
  bool is_local_mp_not_idle() const noexcept { return mp_state_(MediaPlayerSlot::Local) != kMpIdle; }
  float local_mp_volume() const noexcept { return mp_vol_(MediaPlayerSlot::Local); }
  bool is_speaker_enabled() const noexcept { return spk_en_ != nullptr && spk_en_->state; }
  bool is_announcement_running() const noexcept {
    return spk_running_unplayed_(mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
  }
  int local_album_art_w() const noexcept {
    const uint16_t *d = nullptr;
    int w = 0, h = 0;
    return read_local_album_art(d, w, h) ? w : 0;
  }
  bool home_wallpaper_loaded() const noexcept { return online_img_w_(OnlineImgSlot::HomeWallpaper) > 0; }
  bool screensaver_photo_loaded() const noexcept { return online_img_w_(OnlineImgSlot::ScreensaverPhoto) > 0; }
  bool camera_snapshot_loaded() const noexcept { return online_img_w_(OnlineImgSlot::CameraSnapshot) > 0; }
  bool wifi_connected() const noexcept;
  bool api_connected_with_state_sub() const noexcept;
  bool is_speaker_busy() const noexcept;
  bool is_audio_busy_for_pm() const noexcept;

  void apply_panel_brightness_output(float state) noexcept;
  void publish_device_telemetry() noexcept;
  void start_instant_hibernation(HibernateReason reason) noexcept;
  void enter_deep_sleep() noexcept;
  void restart_device() noexcept;
  void factory_reset_device() noexcept;
  void check_firmware_update() noexcept;
  void set_ble_profile_logging(bool enabled) noexcept;
  void ensure_ui_anim_poller() noexcept { this->set_ui_anim_poller(true); }
  void schedule_throttled_disp_update() noexcept;
  void on_boot_sync_settled(uint32_t now_ms) noexcept;

  void apply_wake_word_sensitivities() noexcept;
  void start_va() noexcept;
  void cancel_va() noexcept;
  void abort_va() noexcept;
  void preempt_va_for_alert() noexcept;
  void play_alarm_sound() noexcept;
  void stop_alarm_sound() noexcept;
  void play_alert_chime(AlertChimeId chime_id) noexcept;
  void stop_alert_chime() noexcept;
  void resume_music_after_va() noexcept;
  void pause_local_mp() noexcept { mp_cmd_(MediaPlayerSlot::Local, kMpCmdPause, false); }
  void sync_intercom_call_audio(uint32_t now_ms) noexcept;
  void sync_output_volume(int mode_hint = 0) noexcept;
  void stop_mww() noexcept;
  void stop_doorbell_audio() noexcept;

  void fetch_remote_art_debounced() noexcept;
  void stop_remote_art_fetch() noexcept;
  void fetch_wallpaper_debounced() noexcept;
  void fetch_screensaver_photo_now() noexcept;
  void release_screensaver_photo_art() noexcept;
  void fetch_on_demand_camera() noexcept;
  void release_hidden_camera() noexcept;
  void stop_and_release_all_fetchers(bool keep_wallpaper) noexcept {
    stop_and_release_fetchers_impl_(keep_wallpaper, false);
  }

  void on_pwr_key_press(uint32_t now_ms) noexcept;
  void on_pwr_key_release(uint32_t now_ms) noexcept;
  void on_usb_power_changed(bool usb_connected, uint32_t now_ms) noexcept;
  void on_battery_status_updated(bool is_charging, const char *charge_state_text, uint32_t now_ms) noexcept;
  void on_battery_sample_updated(bool cutoff_tripped, uint32_t now_ms) noexcept;
  void update_battery_level_sensor() noexcept;
  void on_imu_wom_wake(uint32_t now_ms) noexcept;
  void on_motion_poller_changed(bool active) noexcept;

 protected:
  enum class AudioHwStage : uint8_t {
    Idle = 0, WaitSpeakerStart, WaitPaBiasSettle, WaitMwwAdcSettle,
    WaitMicRunning, WaitIntercomMicReady, WaitIntercomMicRunning,
  };
  enum class AudioHwCont : uint8_t {
    None = 0, StartVaNow, StartVaWakeWord, StartDictationVa, FinishBeginVaTts,
    FinishLocalPlay, FinishAnnouncement, StartAlarmClip, StartChimeClip,
    StartGameSfxClip, ResumeMusicAfterDrain, StartIntercomMic,
  };
  enum class VaDrainStage : uint8_t { Idle = 0, WaitAnnounceStart, WaitNotAnnouncing, WaitAnnMixerDrain, WaitPhysSpkDrain };
  enum class VaPauseStage : uint8_t { Idle = 0, PauseWaitMixer, PauseWaitRemoteEcho };
  enum class VaLifecycleStage : uint8_t { Idle = 0, CancelWaitIdle, VaEndWaitStop };
  enum class VaRestoreStage : uint8_t { Idle = 0, WaitResume, Delay };
  enum class SoundStage : uint8_t {
    Idle = 0, AlarmPreBoostMute, AlarmWaitPlayStart, AlarmWaitClipEnd, AlarmInterClipGap,
    ChimePreBoostMute, ChimeWaitPlayStart, ChimeWaitClipEnd, ChimeIntercomGap,
    ChimeWaitMixerDrain, ChimeTailDrain, StopAlarmWaitMixer, StopAlarmDmaFlush,
  };
  enum class PowerStage : uint8_t {
    Idle = 0, HibCountdown, HibPreSleepDelay, HibWaitPwrKeyRelease,
    HibPreDisconnectDelay, HibPostDisconnectDelay, RestartDelay, FactoryResetDelay,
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
  void try_start_remote_art_fetch_(uint32_t now_ms) noexcept;
  void execute_wallpaper_fetch_check_() noexcept;
  void stop_and_release_fetchers_impl_(bool keep_wallpaper, bool keep_remote_art) noexcept;
  void schedule_camera_snapshot_fetch_(uint32_t delay_ms) noexcept;

  bool has_active_va_flow_() const noexcept {
    return (va_pause_stage_ != VaPauseStage::Idle) || (va_lifecycle_stage_ != VaLifecycleStage::Idle) ||
           resume_music_wait_drain_ || (va_restore_stage_ != VaRestoreStage::Idle) || ann_pre_boost_mute_;
  }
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

  int online_img_w_(OnlineImgSlot s) const noexcept {
    auto *im = online_imgs_[static_cast<size_t>(s)];
    return (im != nullptr) ? im->get_width() : 0;
  }
  void online_img_fetch_(OnlineImgSlot s, std::string_view url) noexcept {
    if (auto *im = online_imgs_[static_cast<size_t>(s)]; im != nullptr) {
      im->set_url(std::string(url));
      im->update();
    }
  }
  int mp_state_(MediaPlayerSlot s) const noexcept {
    auto *m = media_players_[static_cast<size_t>(s)];
    return (m != nullptr) ? static_cast<int>(m->state) : kMpIdle;
  }
  float mp_vol_(MediaPlayerSlot s) const noexcept {
    auto *m = media_players_[static_cast<size_t>(s)];
    return (m != nullptr) ? m->volume : NAN;
  }
  void mp_set_vol_(MediaPlayerSlot s, float v, bool perform_call) noexcept {
    if (auto *m = media_players_[static_cast<size_t>(s)]; m != nullptr) {
      m->volume = v;
      if (perform_call) m->make_call().set_volume(v).perform();
    }
  }
  void mp_play_url_(MediaPlayerSlot s, const std::string &url) noexcept {
    if (auto *m = media_players_[static_cast<size_t>(s)]; m != nullptr) {
      m->make_call().set_media_url(url).perform();
    }
  }
  void mp_cmd_(MediaPlayerSlot s, uint8_t cmd, bool announce = false) noexcept {
    if (auto *m = media_players_[static_cast<size_t>(s)]; m != nullptr) {
      auto call = m->make_call();
      call.set_command((cmd == kMpCmdPlay)
                           ? ::esphome::media_player::MEDIA_PLAYER_COMMAND_PLAY
                           : (cmd == kMpCmdPause ? ::esphome::media_player::MEDIA_PLAYER_COMMAND_PAUSE
                                                 : ::esphome::media_player::MEDIA_PLAYER_COMMAND_STOP));
      if (announce) call.set_announcement(true);
      call.perform();
    }
  }
  static bool spk_unplayed_(::esphome::speaker::Speaker *s) noexcept {
    return s != nullptr && (s->has_buffered_data() || (s->is_running() && !s->is_played_out()));
  }
  static bool spk_running_unplayed_(::esphome::speaker::Speaker *s) noexcept {
    return s != nullptr && s->is_running() && !s->is_played_out();
  }
  static bool spk_running_(::esphome::speaker::Speaker *s) noexcept { return s != nullptr && s->is_running(); }
  static void spk_stop_(::esphome::speaker::Speaker *s) noexcept { if (s != nullptr) s->stop(); }
  static void spk_start_with_info_(::esphome::speaker::Speaker *s, uint8_t bits, uint8_t ch,
                                   uint32_t rate, bool set_always) noexcept {
    if (s != nullptr && (set_always || s->is_stopped())) {
      s->set_audio_stream_info(::esphome::audio::AudioStreamInfo(bits, ch, rate));
      if (s->is_stopped()) s->start();
    }
  }
  static bool mic_running_(::esphome::microphone::Microphone *m) noexcept { return m != nullptr && m->is_running(); }
  static void mic_set_mute_(::esphome::microphone::Microphone *m, bool muted) noexcept {
    if (m != nullptr) m->set_mute_state(muted);
  }
  static void mic_ctrl_(::esphome::microphone::Microphone *m, bool start) noexcept {
    if (m != nullptr) { if (start) m->start(); else m->stop(); }
  }
  void sw_set_spk_en_(bool on) noexcept {
    if (spk_en_ != nullptr) { if (on) spk_en_->turn_on(); else spk_en_->turn_off(); }
  }

  const char *device_name_{"latter-device"};
  const char *friendly_name_{"Latter Device"};
  const char *fw_version_{"0.9.0"};
  uint32_t announcement_buffer_s_{1U};

  ::esphome::display::Display *disp_{nullptr};
  bool (*disp_panel_op_)(::esphome::display::Display *, DispPanelOp, float){nullptr};
  ::esphome::latter_beacon::LatterBeacon *ble_{nullptr};
  ::esphome::Component *ota_esphome_{nullptr};
  LocalArtBinding local_art_{};
  ::esphome::micro_wake_word::MicroWakeWord *mww_{nullptr};
  ::esphome::voice_assistant::VoiceAssistant *va_{nullptr};
  ::esphome::light::LightState *light_{nullptr};
  ::esphome::time::RealTimeClock *ha_time_{nullptr};
  ::esphome::time::RealTimeClock *sntp_time_{nullptr};
  ::esphome::update::UpdateEntity *fw_upd_{nullptr};
  ::esphome::safe_mode::SafeModeComponent *safe_mode_{nullptr};
  ::esphome::button::Button *btn_restart_{nullptr};
  ::esphome::button::Button *btn_factory_reset_{nullptr};
  ::esphome::i2s_audio::I2SAudioComponent *i2s_bus_{nullptr};
  ::esphome::online_image::OnlineImage *online_imgs_[static_cast<size_t>(OnlineImgSlot::COUNT)]{};
  ::esphome::media_player::MediaPlayer *media_players_[static_cast<size_t>(MediaPlayerSlot::COUNT)]{};
  ::esphome::speaker::Speaker *phys_spk_{nullptr};
  ::esphome::mixer_speaker::SourceSpeaker *mixers_[static_cast<size_t>(MixerSlot::COUNT)]{};
  ::esphome::microphone::Microphone *mic_resampled_{nullptr};
  ::esphome::microphone::Microphone *mic_i2s_{nullptr};
  ::esphome::switch_::Switch *spk_en_{nullptr};
  ::esphome::text_sensor::TextSensor *track_meta_[static_cast<size_t>(TrackMetaSlot::COUNT)]{};
  ::esphome::sensor::Sensor *wifi_signal_{nullptr};
  ::esphome::text_sensor::TextSensor *wifi_ip_{nullptr};
  ::esphome::binary_sensor::BinarySensor *batt_bs_[4]{};
  ::esphome::sensor::Sensor *batt_fs_[2]{};
  ::esphome::text_sensor::TextSensor *batt_chg_text_{};

  ::esphome::HighFrequencyLoopRequester audio_hf_{};
  bool audio_hf_held_{false};
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  bool ps_listener_registered_{false};
#endif

  uint32_t last_1s_ms_{0U}, last_60s_ms_{0U}, last_5min_ms_{0U}, last_fast_tick_ms_{0U};
  uint32_t fast_tick_interval_ms_{250U};
  uint32_t last_anim_20ms_{0U}, last_ss_anim_20ms_{0U}, last_motion_200ms_{0U};
  uint32_t last_fw_check_ms_{0U}, last_tel_pub_ms_{0U}, last_seen_ha_conn_ms_{0U};
  bool ss_anim_on_{false}, motion_poller_active_{false};

  float grav_x_{0.0f}, grav_y_{0.0f}, grav_z_{1.0f};
  uint32_t last_grav_ms_{0U}, last_shake_ms_{0U}, pickup_last_active_ms_{0U};
  bool pickup_active_{false};

  int8_t prev_ble_active_{-1}, last_ducked_{-1};
  int last_ss_state_{-1}, last_mp_state_{-1};
  float last_mp_vol_{-1.0f};
  char last_chg_text_[24]{};
  bool low_batt_logged_{false}, prev_alarm_blink_{false};
  uint32_t last_boot_btn_ms_{0U}, last_crown_press_ms_{0U};
  bool pwr_key_watch_active_{false}, fetch_remote_art_pending_{false};
  uint8_t remote_art_wait_stage_{0U};
  uint32_t remote_art_wait_ms_{0U};
  uint32_t inflight_art_started_ms_{0U}, inflight_wp_started_ms_{0U}, inflight_ss_started_ms_{0U};
  bool listening_after_pause_pending_{false};

  AudioHwStage audio_hw_stage_{AudioHwStage::Idle};
  AudioHwCont audio_hw_cont_{AudioHwCont::None};
  AudioHwDesiredState audio_hw_desired_{};
  int audio_hw_flags_{0};
  uint32_t audio_hw_stage_ms_{0U};
  MwwStartGuard mww_start_guard_{};

  VaDrainStage va_drain_stage_{VaDrainStage::Idle};
  uint32_t va_drain_stage_ms_{0U};
  VaPauseStage va_pause_stage_{VaPauseStage::Idle};
  AudioHwCont va_pause_cont_{AudioHwCont::None};
  uint32_t va_pause_stage_ms_{0U};
  VaLifecycleStage va_lifecycle_stage_{VaLifecycleStage::Idle};
  uint32_t va_lifecycle_stage_ms_{0U};

  bool resume_music_wait_drain_{false}, resume_music_active_{false};
  uint32_t resume_music_wait_ms_{0U};
  VaRestoreStage va_restore_stage_{VaRestoreStage::Idle};
  uint32_t va_restore_stage_ms_{0U};
  bool va_restore_pending_{false}, ann_pre_boost_mute_{false};
  uint32_t ann_pre_boost_mute_ms_{0U};

  SoundStage sound_stage_{SoundStage::Idle};
  uint32_t sound_stage_ms_{0U};
  AlertChimeId pending_chime_{AlertChimeId::Notify};
  int pending_sfx_id_{1};

  PowerStage power_stage_{PowerStage::Idle};
  uint32_t power_stage_ms_{0U}, power_stage_dur_ms_{1000U};
  bool intercom_mic_owned_{false}, intercom_paused_music_{false};
};

LatterRuntime *&global_latter_runtime_ptr() noexcept;
inline LatterRuntime &latter_runtime_component() noexcept { return *global_latter_runtime_ptr(); }

}  // namespace latter_core
