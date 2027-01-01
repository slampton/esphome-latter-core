#pragma once

#ifndef LATTER_CHIP_P4
#define LATTER_CHIP_P4 0
#endif

#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include "esphome/core/preferences.h"
#include "esphome/core/time.h"
#include "esphome/components/audio/audio.h"
#include "esphome/components/audio_dac/audio_dac.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/font/font.h"
#include "esphome/components/api/api_server.h"
#include "esphome/components/i2c/i2c_bus.h"
#include "esphome/components/i2s_audio/i2s_audio.h"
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
namespace audio = esphome::audio;
namespace speaker = esphome::speaker;
namespace media_player = esphome::media_player;
namespace microphone = esphome::microphone;

struct AppStub {
  void feed_wdt() {}
  void safe_reboot() {}
};
inline AppStub App;

struct AnyStateVal {
  operator bool() const { return false; }
  bool operator==(media_player::MediaPlayerState) const { return false; }
  bool operator!=(media_player::MediaPlayerState) const { return true; }
  bool operator==(bool) const { return false; }
  bool operator!=(bool) const { return true; }
};

struct AnyId : esphome::display::Display, esphome::display::BaseImage, esphome::font::Font, speaker::Speaker {
  AnyStateVal state{};
  float volume{0.5f};
  esphome::light::LightColorValues current_values{};
  esphome::light::LightColorValues remote_values{};
  operator esphome::display::BaseFont *() { return static_cast<esphome::font::Font *>(this); }
  operator esphome::display::BaseImage *() { return static_cast<esphome::display::BaseImage *>(this); }
  template <typename... Args>
  void execute(Args &&...) {}
  void stop() override {}
  void start() override {}
  size_t play(const uint8_t *, size_t len, uint32_t = 0) override { return len; }
  void press() {}
  void update() override {}
  template <typename... Args>
  void publish_state(Args &&...) {}
  bool has_state() const { return true; }
  bool is_running() const { return false; }
  bool is_active() const { return false; }
  int get_port() const { return 0; }
  esphome::i2s_audio::I2SAudioPinConfig get_pin_config() const { return {}; }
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
  media_player::MediaPlayerCall make_call() { return {}; }
  esphome::light::LightCall turn_on() { return {}; }
  esphome::light::LightCall turn_off() { return {}; }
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
struct AnyStrId : esphome::text_sensor::TextSensor {
  void update() {}
  template <typename... A>
  void publish_state(A &&...) {}
};
struct AnyFltId : esphome::sensor::Sensor, esphome::PollingComponent {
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
  bool operator==(const char *o) const noexcept { return std::string_view(p, n) == (o ? o : ""); }
  bool operator!=(const char *o) const noexcept { return !(*this == o); }
};

[[maybe_unused]] inline void instantiate_runtime_and_ui_bindings_() {
  auto &rt = runtime_comp_singleton();
  auto &disp = any_id_singleton();
  static esphome::light::LightState light{};
  static esphome::time::RealTimeClock rtc{};
  static esphome::update::UpdateEntity upd{};
  static esphome::safe_mode::SafeModeComponent sm{};
  static esphome::button::Button btn{};
  static esphome::online_image::OnlineImage oimg{};
  static esphome::media_player::MediaPlayer mp{};
  static esphome::speaker::Speaker spk{};
  static esphome::mixer_speaker::SourceSpeaker mix{};
  static esphome::microphone::Microphone mic{};
  static esphome::switch_::Switch sw{};
  static esphome::binary_sensor::BinarySensor bs{};
  static esphome::audio_dac::AudioDac dac{};
  static esphome::i2s_audio::I2SAudioComponent i2s{};
  rt.bind_display(&disp);
  rt.bind_ble_beacon(&beacon_id_singleton());
  rt.bind_backlight_light(&light);
  rt.bind_time_source(true, &rtc);
  rt.bind_firmware_update(&upd);
  rt.bind_ota_esphome(&disp);
  rt.bind_safe_mode(&sm);
  rt.bind_internal_button(false, &btn);
  rt.bind_online_image(::latter_core::OnlineImgSlot::RemoteAlbum, &oimg);
  rt.bind_local_album_art(&disp);
  rt.bind_media_player(::latter_core::MediaPlayerSlot::Local, &mp);
  rt.bind_physical_speaker(&spk);
  rt.bind_mixer_source(::latter_core::MixerSlot::Media, &mix);
  rt.bind_microphone(true, &mic);
  rt.bind_speaker_enable(&sw);
  rt.bind_mww(&mww_comp_singleton());
  rt.bind_va(&va_comp_singleton());
  rt.bind_track_meta(::latter_core::TrackMetaSlot::Title, &any_str_id_singleton());
  rt.bind_wifi_signal(&any_flt_id_singleton());
  rt.bind_wifi_ip(&any_str_id_singleton());
  rt.bind_battery_binary_sensor(0U, &bs);
  rt.bind_battery_float_sensor(0U, &any_flt_id_singleton());
  rt.bind_battery_charge_state(&any_str_id_singleton());
#ifdef USE_I2C
  rt.bind_audio_codec_hw(&i2c_bus_singleton(), &dac, &i2s, true);
  rt.bind_pmu_axp2101(&i2c_bus_singleton());
  rt.bind_rtc_pcf85063(&i2c_bus_singleton());
  rt.bind_imu_qmi8658(&i2c_bus_singleton(), &any_flt_id_singleton());
#endif
  static ::latter_ui::LatterUiBridge uib{};
  uib.bind_display(&disp);
  uib.bind_theme_primary(&any_color_singleton());
  uib.bind_online_image_release(0U, &oimg);
  uib.bind_fallback_touchscreen(&disp);
}
