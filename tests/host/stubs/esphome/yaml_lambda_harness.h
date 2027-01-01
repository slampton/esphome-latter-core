#pragma once

#ifndef LATTER_CHIP_P4
#define LATTER_CHIP_P4 0
#endif

#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include "esphome/core/preferences.h"
#include "esphome/core/time.h"
#include "esphome/components/font/font.h"
#include "esphome/components/api/api_server.h"
#include "esphome/components/i2c/i2c_bus.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/components/voice_assistant/voice_assistant.h"
#include "esphome/components/micro_wake_word/micro_wake_word.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "esphome_bridge.h"
#include "latter_actions.h"
#include "state/state_nvs_snapshot.h"
#include "audio_router.h"
#include "hal_battery.h"
#include "hal_imu_qmi8658.h"
#include "hal_intercom_audio.h"
#include "hal_link_report.h"
#include "hal_touch.h"
#include "hal_video_stream.h"
#include "latter_runtime.h"
#include "latter_ui_bridge.h"
#include "latter_beacon.h"
#include "ui_esphome_display.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using std::isnan;
using std::to_string;
using esphome::Color;
using esphome::global_preferences;
using esphome::micros;
using esphome::millis;

struct AppStub {
  void feed_wdt() {}
  void safe_reboot() {}
};
inline AppStub App;

namespace audio {
struct AudioStreamInfo {
  constexpr AudioStreamInfo(int = 16, int = 1, uint32_t = 48000) {}
};
}  // namespace audio

namespace speaker {
class Speaker {
 public:
  bool is_running() const { return false; }
  bool is_stopped() const { return true; }
  bool is_played_out() const { return false; }
  bool has_buffered_data() const { return false; }
  float get_volume() const { return 0.5f; }
  void set_volume(float) {}
  audio::AudioStreamInfo get_audio_stream_info() const { return {}; }
  void set_audio_stream_info(const audio::AudioStreamInfo &) {}
  void start() {}
  void stop() {}
  template <typename... Args>
  void apply_ducking(Args &&...) {}
};
}  // namespace speaker

namespace media_player {
enum MediaPlayerState {
  MEDIA_PLAYER_STATE_NONE = 0,
  MEDIA_PLAYER_STATE_IDLE = 1,
  MEDIA_PLAYER_STATE_PLAYING = 2,
  MEDIA_PLAYER_STATE_PAUSED = 3,
  MEDIA_PLAYER_STATE_ANNOUNCING = 4,
};
enum MediaPlayerCommand {
  MEDIA_PLAYER_COMMAND_PLAY = 0,
  MEDIA_PLAYER_COMMAND_PAUSE = 1,
  MEDIA_PLAYER_COMMAND_STOP = 2,
};
}  // namespace media_player

namespace microphone {
struct StreamInfo {
  uint8_t get_bits_per_sample() const { return 16; }
  uint8_t get_channels() const { return 1; }
  uint32_t get_sample_rate() const { return 16000; }
};
struct AudioCapture {
  StreamInfo stream_info;
  std::vector<uint8_t> data;
};
}  // namespace microphone

struct AnyCall {
  std::optional<media_player::MediaPlayerCommand> cmd_{media_player::MEDIA_PLAYER_COMMAND_PLAY};
  template <typename... Args>
  AnyCall &set_volume(Args &&...) {
    return *this;
  }
  template <typename... Args>
  AnyCall &set_brightness(Args &&...) {
    return *this;
  }
  AnyCall &set_command(media_player::MediaPlayerCommand c) {
    cmd_ = c;
    return *this;
  }
  const std::optional<media_player::MediaPlayerCommand> &get_command() const { return cmd_; }
  template <typename... Args>
  AnyCall &set_transition_length(Args &&...) {
    return *this;
  }
  template <typename... Args>
  AnyCall &set_media_url(Args &&...) {
    return *this;
  }
  template <typename... Args>
  AnyCall &set_announcement(Args &&...) {
    return *this;
  }
  void perform() {}
};

// Mirrors ESPHome HttpRequestUpdate hiding UpdateEntity::perform() with perform(bool force).
struct HostUpdateStub {
  struct UpdateInfo {
    std::string latest_version, summary;
  } update_info{};
  void check() {}
  void perform(bool) {}
};

struct HostSafeModeStub {
  void mark_successful() {}
};

struct AnyValues {
  bool is_on() const { return true; }
  float get_brightness() const { return 1.0f; }
};

struct AnyStateVal {
  operator bool() const { return false; }
  bool operator==(media_player::MediaPlayerState) const { return false; }
  bool operator!=(media_player::MediaPlayerState) const { return true; }
  bool operator==(bool) const { return false; }
  bool operator!=(bool) const { return true; }
};

struct AnyI2sPinCfg {
  int mclk{0};
  int bclk{0};
  int ws{0};
};

struct AnyId : esphome::display::Display, esphome::display::BaseImage, esphome::font::Font, speaker::Speaker {
  AnyStateVal state{};
  float volume{0.5f};
  AnyValues current_values{};
  AnyValues remote_values{};
  operator esphome::display::BaseFont *() { return static_cast<esphome::font::Font *>(this); }
  operator esphome::display::BaseImage *() { return static_cast<esphome::display::BaseImage *>(this); }
  template <typename... Args>
  void execute(Args &&...) {}
  void stop() {}
  void start() {}
  size_t play(const uint8_t *, size_t len, uint32_t = 0) { return len; }
  void press() {}
  void update() {}
  template <typename... Args>
  void publish_state(Args &&...) {}
  bool has_state() const { return true; }
  bool is_running() const { return false; }
  bool is_active() const { return false; }
  int get_port() const { return 0; }
  AnyI2sPinCfg get_pin_config() const { return {}; }
  bool is_connected() const { return true; }
  void set_url(const std::string &) {}
  const uint8_t *get_data_start() const { return nullptr; }
  void set_profile_logging(bool) {}
  bool set_uuid_hex(std::string_view) { return true; }
  void format_uuid_cstr(char out[37]) const {
    if (out) out[0] = '\0';
  }
  void set_mute_state(bool) {}
  bool get_mute_state() const { return false; }
  void set_mute_on() {}
  void set_mute_off() {}
  void set_probability_cutoff(uint8_t) {}
  void set_brightness(uint8_t) {}
  bool is_failed() const { return false; }
  void reset_to_construction_state() {}
  void call() {}
  void disable_loop() {}
  void enable_loop() {}
  bool is_in_loop_state() const { return false; }
  void release() {}
  void enable() {}
  void pause() {}
  void disable() {}
  bool is_paused() const { return false; }
  bool is_transport_up() const { return false; }
  void release_image() {}
  esphome::ESPTime now() const { return {}; }
  AnyCall make_call() { return {}; }
  AnyCall turn_on() { return {}; }
  AnyCall turn_off() { return {}; }
  template <typename F>
  void add_data_callback(F &&cb) {
    microphone::AudioCapture cap;
    cb(cap);
  }
  int get_width() const override { return 0; }
  int get_height() const override { return 0; }
};

inline AnyId &any_id_singleton() {
  static AnyId inst;
  return inst;
}
inline Color &any_color_singleton() {
  static Color c;
  return c;
}
inline esphome::latter_beacon::LatterBeacon &beacon_id_singleton() {
  static std::array<uint8_t, 16> u{};
  static esphome::latter_beacon::LatterBeacon b(u);
  return b;
}
inline ::latter_core::LatterRuntime &runtime_comp_singleton() {
  static ::latter_core::LatterRuntime r;
  return r;
}
inline esphome::i2c::I2CBus &i2c_bus_singleton() {
  static esphome::i2c::I2CBus b;
  return b;
}
inline esphome::wifi::WiFiComponent &wifi_comp_singleton() {
  static esphome::wifi::WiFiComponent w;
  return w;
}
inline esphome::voice_assistant::VoiceAssistant &va_comp_singleton() {
  static esphome::voice_assistant::VoiceAssistant v;
  return v;
}
inline esphome::micro_wake_word::MicroWakeWord &mww_comp_singleton() {
  static esphome::micro_wake_word::MicroWakeWord m;
  return m;
}
struct AnyStrId {
  std::string state;
  bool has_state() const { return true; }
  void update() {}
  template <typename... A>
  void publish_state(A &&...) {}
};
struct AnyFltId {
  float state{0.0f};
  bool has_state() const { return true; }
  void update() {}
  void stop_poller() {}
  void start_poller() {}
  void set_update_interval(uint32_t) {}
  template <typename... A>
  void publish_state(A &&...) {}
};
inline AnyStrId &any_str_id_singleton() {
  static AnyStrId s;
  return s;
}
inline AnyFltId &any_flt_id_singleton() {
  static AnyFltId s;
  return s;
}
struct TouchPointStub {
  int x{0}, y{0}, state{1};
};
struct VaTimerStub {
  std::string id;
  std::string name;
  uint32_t total_seconds{60};
  uint32_t seconds_left{30};
  bool is_active{true};
};
struct HostApiStringRef {
  const char *p{""};
  size_t n{0U};
  const char *c_str() const noexcept { return p; }
  size_t size() const noexcept { return n; }
  size_t length() const noexcept { return n; }
  bool empty() const noexcept { return n == 0U; }
  std::string str() const { return std::string(p, n); }
  operator std::string() const { return str(); }
  // Intentionally NO operator std::string_view(): mirrors real esphome::StringRef.
  bool operator==(const char *o) const noexcept { return std::string_view(p, n) == (o ? o : ""); }
  bool operator!=(const char *o) const noexcept { return !(*this == o); }
};

[[maybe_unused]] inline void instantiate_runtime_and_ui_bindings_() {
  auto &rt = runtime_comp_singleton();
  auto &disp = any_id_singleton();
  HostUpdateStub upd{};
  HostSafeModeStub sm{};
  rt.bind_display(&disp);
  rt.bind_ble_beacon(&beacon_id_singleton());
  rt.bind_backlight_light(&disp);
  rt.bind_time_source(true, &disp);
  rt.bind_firmware_update(&upd);
  rt.bind_ota_esphome(&disp);
  rt.bind_safe_mode(&sm);
  rt.bind_internal_button(false, &disp);
  rt.bind_online_image(::latter_core::OnlineImgSlot::RemoteAlbum, &disp);
  rt.bind_local_album_art(&disp);
  rt.bind_media_player(::latter_core::MediaPlayerSlot::Local, &disp);
  rt.bind_physical_speaker(&disp);
  rt.bind_mixer_source(::latter_core::MixerSlot::Media, &disp);
  rt.bind_microphone(true, &disp);
  rt.bind_speaker_enable(&disp);
  rt.bind_mww(&mww_comp_singleton());
  rt.bind_va(&va_comp_singleton());
  rt.bind_track_meta(::latter_core::TrackMetaSlot::Title, &any_str_id_singleton());
  rt.bind_wifi_signal(&any_flt_id_singleton());
  rt.bind_wifi_ip(&any_str_id_singleton());
  rt.bind_battery_binary_sensor(0U, &disp);
  rt.bind_battery_float_sensor(0U, &any_flt_id_singleton());
  rt.bind_battery_charge_state(&any_str_id_singleton());
#ifdef USE_I2C
  rt.bind_audio_codec_hw(&i2c_bus_singleton(), &disp, &disp, true);
  rt.bind_pmu_axp2101(&i2c_bus_singleton());
  rt.bind_rtc_pcf85063(&i2c_bus_singleton());
  rt.bind_imu_qmi8658(&i2c_bus_singleton(), &any_flt_id_singleton());
#endif
  static ::latter_ui::LatterUiBridge uib{};
  uib.bind_display(&disp);
  uib.bind_theme_primary(&any_color_singleton());
  uib.bind_online_image_release(0U, &disp);
  uib.bind_fallback_touchscreen(&disp);
}
