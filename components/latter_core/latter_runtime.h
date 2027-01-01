#pragma once

// ==============================================================================
// Latter Core Native C++20 Runtime Component (components/latter_core/latter_runtime.h)
// ==============================================================================
// Direct ESPHome Component implementing ILatterRuntime without intermediate
// function-pointer adapter tables (latter_runtime_adapters.h retired).
// Holds typed ESPHome component pointers for core/first-party components and
// compact 2-pointer multiplexed bindings for template-duck-typed entities.
// ==============================================================================

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/components/display/display.h"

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
namespace esphome::latter_beacon {
class LatterBeacon;
}  // namespace esphome::latter_beacon
#endif

#if defined(USE_MICRO_WAKE_WORD) && __has_include("esphome/components/micro_wake_word/micro_wake_word.h")
#include "esphome/components/micro_wake_word/micro_wake_word.h"
#define LATTER_HAS_MWW_HDR 1
#else
#define LATTER_HAS_MWW_HDR 0
namespace esphome::micro_wake_word {
class MicroWakeWord;
}  // namespace esphome::micro_wake_word
#endif

#if defined(USE_VOICE_ASSISTANT) && __has_include("esphome/components/voice_assistant/voice_assistant.h")
#include "esphome/components/voice_assistant/voice_assistant.h"
#define LATTER_HAS_VA_HDR 1
#else
#define LATTER_HAS_VA_HDR 0
namespace esphome::voice_assistant {
class VoiceAssistant;
}  // namespace esphome::voice_assistant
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
    requires requires(const T &t) {
      t.empty();
      t.c_str();
      t.size();
    } && (!std::is_same_v<std::remove_cvref_t<T>, std::string>) &&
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

inline constexpr int kMpIdle = 1;
inline constexpr int kMpPlaying = 2;
inline constexpr int kMpPaused = 3;
inline constexpr int kMpAnnouncing = 4;

inline constexpr uint8_t kMpCmdPlay = 0U;
inline constexpr uint8_t kMpCmdPause = 1U;
inline constexpr uint8_t kMpCmdStop = 2U;

struct AlarmTimeAdapter {
  bool valid{false};
  int hour{0};
  int minute{0};
  int second{0};
  int day_of_week{1};
  uint32_t timestamp{0U};

  constexpr bool is_valid() const noexcept { return valid; }
};

enum class DispPanelOp : uint8_t {
  CutOffNoWait = 0,
  CutOffWait = 1,
  DcsPoll = 2,
  SetBri = 3,
  OtaBegin = 4,
  OtaEnd = 5,
};

struct LightBinding {
  void *ctx{nullptr};
  float (*op_fn)(void *, uint8_t, float, uint32_t){nullptr};

  bool is_on() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U, 0.0f, 0U) > 0.5f; }
  float brightness() const noexcept { return (op_fn != nullptr) ? op_fn(ctx, 1U, 0.0f, 0U) : 0.8f; }
  void turn_on(float bri, uint32_t trans_ms) const noexcept {
    if (op_fn != nullptr) (void)op_fn(ctx, 2U, bri, trans_ms);
  }
  void turn_off() const noexcept {
    if (op_fn != nullptr) (void)op_fn(ctx, 3U, 0.0f, 0U);
  }
};

struct ClockBinding {
  void *ctx{nullptr};
  RuntimeTimeSnapshot (*now_fn)(void *){nullptr};

  RuntimeTimeSnapshot now() const noexcept {
    return (now_fn != nullptr) ? now_fn(ctx) : RuntimeTimeSnapshot{};
  }
};

struct FwUpdateBinding {
  void *ctx{nullptr};
  std::string (*op_fn)(void *, uint8_t){nullptr};

  std::string latest_version() const { return (op_fn != nullptr) ? op_fn(ctx, 0U) : std::string{}; }
  std::string summary() const { return (op_fn != nullptr) ? op_fn(ctx, 1U) : std::string{}; }
  void check() const noexcept {
    if (op_fn != nullptr) (void)op_fn(ctx, 2U);
  }
  void perform() const noexcept {
    if (op_fn != nullptr) (void)op_fn(ctx, 3U);
  }
};

struct ActionBinding {
  void *ctx{nullptr};
  void (*fn)(void *){nullptr};

  void run() const noexcept {
    if (fn != nullptr) fn(ctx);
  }
};

struct OnlineImgBinding {
  ::esphome::display::BaseImage *img{nullptr};
  void (*fetch_fn)(::esphome::display::BaseImage *, const std::string &){nullptr};

  int width() const noexcept { return (img != nullptr) ? img->get_width() : 0; }
  void set_url_and_update(const std::string &url) const {
    if (img != nullptr && fetch_fn != nullptr) fetch_fn(img, url);
  }
};

struct LocalArtBinding {
  ::esphome::display::BaseImage *img{nullptr};
  const uint8_t *(*data_fn)(const ::esphome::display::BaseImage *){nullptr};
};

struct MediaPlayerBinding {
  void *ctx{nullptr};
  float (*op_fn)(void *, uint8_t, float, const std::string *){nullptr};

  int state() const noexcept {
    return (op_fn != nullptr) ? static_cast<int>(op_fn(ctx, 0U, 0.0f, nullptr)) : kMpIdle;
  }
  float volume() const noexcept { return (op_fn != nullptr) ? op_fn(ctx, 1U, 0.0f, nullptr) : NAN; }
  void set_volume(float v, bool perform_call) const {
    if (op_fn != nullptr) (void)op_fn(ctx, perform_call ? 3U : 2U, v, nullptr);
  }
  void play_media(const std::string &url) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 4U, 0.0f, &url);
  }
  void command(uint8_t cmd, bool announce) const {
    if (op_fn != nullptr) (void)op_fn(ctx, static_cast<uint8_t>(5U + (announce ? 3U : 0U) + cmd), 0.0f, nullptr);
  }
};

struct SpeakerBinding {
  void *ctx{nullptr};
  float (*op_fn)(void *, uint8_t, float, uint32_t){nullptr};
  size_t (*play_fn)(void *, const uint8_t *, size_t, uint32_t){nullptr};

  bool is_running() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U, 0.0f, 0U) > 0.5f; }
  bool is_stopped() const noexcept { return op_fn == nullptr || op_fn(ctx, 1U, 0.0f, 0U) > 0.5f; }
  bool is_played_out() const noexcept { return op_fn != nullptr && op_fn(ctx, 2U, 0.0f, 0U) > 0.5f; }
  bool has_buffered() const noexcept { return op_fn != nullptr && op_fn(ctx, 3U, 0.0f, 0U) > 0.5f; }
  float get_volume() const noexcept { return (op_fn != nullptr) ? op_fn(ctx, 4U, 0.0f, 0U) : 0.0f; }
  void set_volume(float v) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 5U, v, 0U);
  }
  void start_with_info(uint8_t bits, uint8_t ch, uint32_t rate) const {
    if (op_fn != nullptr) {
      const uint32_t packed = (static_cast<uint32_t>(bits) << 24U) |
                              (static_cast<uint32_t>(ch) << 16U) |
                              (rate / 100U);
      (void)op_fn(ctx, 6U, 0.0f, packed);
    }
  }
  void stop() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 7U, 0.0f, 0U);
  }
  void duck(uint8_t db, uint32_t dur_ms) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 8U, static_cast<float>(db), dur_ms);
  }
  void bind_output_cb() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 9U, 0.0f, 0U);
  }
  size_t play(const uint8_t *data, size_t len, uint32_t timeout_ms) const {
    return (play_fn != nullptr) ? play_fn(ctx, data, len, timeout_ms) : 0U;
  }
};

struct MicBinding {
  void *ctx{nullptr};
  bool (*op_fn)(void *, uint8_t, bool){nullptr};

  bool is_running() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U, false); }
  bool is_stopped() const noexcept { return op_fn == nullptr || op_fn(ctx, 1U, false); }
  bool get_mute() const noexcept { return op_fn != nullptr && op_fn(ctx, 2U, false); }
  void set_mute(bool m) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 3U, m);
  }
  void start() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 4U, false);
  }
  void stop() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 5U, false);
  }
  void bind_cb() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 6U, false);
  }
};

struct SwitchBinding {
  void *ctx{nullptr};
  bool (*op_fn)(void *, uint8_t){nullptr};

  bool state() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U); }
  void turn_on() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 1U);
  }
  void turn_off() const {
    if (op_fn != nullptr) (void)op_fn(ctx, 2U);
  }
};

struct BinSensorBinding {
  void *ctx{nullptr};
  bool (*op_fn)(void *, uint8_t, bool){nullptr};

  bool has_state() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U, false); }
  bool state() const noexcept { return op_fn != nullptr && op_fn(ctx, 1U, false); }
  void publish(bool v) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 2U, v);
  }
};

struct FloatSensorBinding {
  void *ctx{nullptr};
  float (*op_fn)(void *, uint8_t, float){nullptr};

  bool has_state() const noexcept { return op_fn != nullptr && op_fn(ctx, 0U, 0.0f) > 0.5f; }
  float state() const noexcept { return (op_fn != nullptr) ? op_fn(ctx, 1U, 0.0f) : NAN; }
  void publish(float v) const {
    if (op_fn != nullptr) (void)op_fn(ctx, 2U, v);
  }
};

struct TextSensorBinding {
  void *ctx{nullptr};
  std::string_view (*op_fn)(void *, const char *){nullptr};

  std::string_view state() const noexcept {
    return (op_fn != nullptr) ? op_fn(ctx, nullptr) : std::string_view{};
  }
  void publish(const char *s) const {
    if (op_fn != nullptr && s != nullptr) (void)op_fn(ctx, s);
  }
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

  void set_announcement_buffer_s(uint32_t sec) noexcept {
    announcement_buffer_s_ = (sec > 0U) ? sec : 1U;
  }

  void configure_hibernate_holds(const hal::HibernateHoldPin *pins, size_t count) noexcept {
    hal::hal_power_sleep().configure_hibernate_holds(pins, count);
  }

  // Direct typed & single-op bindings invoked by components/latter_core/__init__.py
  template <typename DispT>
  void bind_display(DispT *disp) noexcept {
    if (disp == nullptr) return;
    disp_ = disp;
    disp_panel_op_ = +[](::esphome::display::Display *d, DispPanelOp op, float val) -> bool {
      auto *typed = static_cast<DispT *>(d);
      switch (op) {
        case DispPanelOp::CutOffNoWait:
          ::latter_core::hal_panel_cut_off(typed, false);
          return true;
        case DispPanelOp::CutOffWait:
          ::latter_core::hal_panel_cut_off(typed, true);
          return true;
        case DispPanelOp::DcsPoll:
          ::latter_core::hal_panel_dcs_poll(typed);
          return true;
        case DispPanelOp::SetBri:
          return ::latter_core::hal_set_display_brightness_f(typed, val);
        case DispPanelOp::OtaBegin:
          ::latter_core::handle_ota_begin(typed, ::latter_core::runtime_state());
          return true;
        case DispPanelOp::OtaEnd:
          ::latter_core::handle_ota_end(typed, ::latter_core::runtime_state());
          return true;
      }
      return false;
    };
  }

  void bind_ble_beacon(::esphome::latter_beacon::LatterBeacon *ble) noexcept { ble_ = ble; }

  template <typename LightT>
  void bind_backlight_light(LightT *light) noexcept {
    if (light == nullptr) return;
    light_.ctx = light;
    light_.op_fn = +[](void *c, uint8_t op, float bri, uint32_t trans_ms) -> float {
      auto *l = static_cast<LightT *>(c);
      switch (op) {
        case 0U: return l->current_values.is_on() ? 1.0f : 0.0f;
        case 1U: return l->current_values.get_brightness();
        case 2U: {
          auto call = l->turn_on();
          call.set_brightness(bri);
          call.set_transition_length(trans_ms);
          call.perform();
          return 0.0f;
        }
        default:
          l->turn_off().perform();
          return 0.0f;
      }
    };
  }

  template <typename ClockT>
  void bind_time_source(bool is_ha, ClockT *clk) noexcept {
    if (clk == nullptr) return;
    ClockBinding &slot = is_ha ? ha_time_ : sntp_time_;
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
    fw_upd_.op_fn = +[](void *c, uint8_t op) -> std::string {
      auto *u = static_cast<UpdT *>(c);
      switch (op) {
        case 0U: return ::latter_core::fw_update_latest_version(u);
        case 1U: return ::latter_core::fw_update_release_summary(u);
        case 2U: u->check(); return {};
        default: u->perform(false); return {};
      }
    };
  }

  void bind_ota_esphome(::esphome::Component *ota) noexcept { ota_esphome_ = ota; }

  template <typename SafeModeT>
  void bind_safe_mode(SafeModeT *sm) noexcept {
    if (sm == nullptr) return;
    safe_mode_.ctx = sm;
    safe_mode_.fn = +[](void *c) { static_cast<SafeModeT *>(c)->mark_successful(); };
  }

  template <typename BtnT>
  void bind_internal_button(bool is_factory_reset, BtnT *btn) noexcept {
    if (btn == nullptr) return;
    ActionBinding &slot = is_factory_reset ? btn_factory_reset_ : btn_restart_;
    slot.ctx = btn;
    slot.fn = +[](void *c) { static_cast<BtnT *>(c)->press(); };
  }

  template <typename ImgT>
  void bind_online_image(OnlineImgSlot slot, ImgT *img) noexcept {
    if (img == nullptr) return;
    auto &a = online_imgs_[static_cast<size_t>(slot)];
    a.img = img;
    a.fetch_fn = +[](::esphome::display::BaseImage *b, const std::string &url) {
      auto *im = static_cast<ImgT *>(b);
      im->set_url(url);
      im->update();
    };
  }

  template <typename ImgT>
  void bind_local_album_art(ImgT *img) noexcept {
    if (img == nullptr) return;
    local_art_.img = img;
    local_art_.data_fn = +[](const ::esphome::display::BaseImage *b) -> const uint8_t * {
      return static_cast<const ImgT *>(b)->get_data_start();
    };
  }

  template <typename MpT>
  void bind_media_player(MediaPlayerSlot slot, MpT *mp) noexcept {
    if (mp == nullptr) return;
    auto &a = media_players_[static_cast<size_t>(slot)];
    a.ctx = mp;
    a.op_fn = +[](void *c, uint8_t op, float val, const std::string *url) -> float {
      auto *m = static_cast<MpT *>(c);
      switch (op) {
        case 0U: return static_cast<float>(static_cast<int>(m->state));
        case 1U: return m->volume;
        case 2U: m->volume = val; return 0.0f;
        case 3U:
          m->volume = val;
          m->make_call().set_volume(val).perform();
          return 0.0f;
        case 4U:
          if (url != nullptr) m->make_call().set_media_url(*url).perform();
          return 0.0f;
        default: {
          const uint8_t raw = static_cast<uint8_t>(op - 5U);
          const bool announce = raw >= 3U;
          const uint8_t cmd = announce ? static_cast<uint8_t>(raw - 3U) : raw;
          auto call = m->make_call();
          using CmdT = std::remove_cvref_t<decltype(call.get_command().value())>;
          call.set_command(static_cast<CmdT>(cmd));
          if (announce) call.set_announcement(true);
          call.perform();
          return 0.0f;
        }
      }
    };
  }

  template <typename SpkT>
  void bind_physical_speaker(SpkT *spk) noexcept {
    if (spk == nullptr) return;
    phys_spk_.ctx = spk;
    phys_spk_.op_fn = +[](void *c, uint8_t op, float v, uint32_t u) -> float {
      auto *s = static_cast<SpkT *>(c);
      switch (op) {
        case 0U: return s->is_running() ? 1.0f : 0.0f;
        case 1U: return s->is_stopped() ? 1.0f : 0.0f;
        case 2U: return s->is_played_out() ? 1.0f : 0.0f;
        case 3U: return s->has_buffered_data() ? 1.0f : 0.0f;
        case 4U: return s->get_volume();
        case 5U: s->set_volume(v); return 0.0f;
        case 6U:
          if (s->is_stopped()) {
            using StreamInfoT = std::remove_cvref_t<decltype(s->get_audio_stream_info())>;
            s->set_audio_stream_info(StreamInfoT(
                static_cast<uint8_t>(u >> 24U), static_cast<uint8_t>((u >> 16U) & 0xFFU),
                (u & 0xFFFFU) * 100U));
            s->start();
          }
          return 0.0f;
        case 7U: s->stop(); return 0.0f;
        default: return 0.0f;
      }
    };
  }

  template <typename SrcT>
  void bind_mixer_source(MixerSlot slot, SrcT *src) noexcept {
    if (src == nullptr) return;
    auto &a = mixers_[static_cast<size_t>(slot)];
    a.ctx = src;
    a.op_fn = +[](void *c, uint8_t op, float v, uint32_t u) -> float {
      auto *s = static_cast<SrcT *>(c);
      switch (op) {
        case 0U: return s->is_running() ? 1.0f : 0.0f;
        case 1U: return s->is_stopped() ? 1.0f : 0.0f;
        case 2U: return s->is_played_out() ? 1.0f : 0.0f;
        case 3U: return s->has_buffered_data() ? 1.0f : 0.0f;
        case 6U: {
          using StreamInfoT = std::remove_cvref_t<decltype(s->get_audio_stream_info())>;
          s->set_audio_stream_info(StreamInfoT(
              static_cast<uint8_t>(u >> 24U), static_cast<uint8_t>((u >> 16U) & 0xFFU),
              (u & 0xFFFFU) * 100U));
          if (s->is_stopped()) s->start();
          return 0.0f;
        }
        case 7U: s->stop(); return 0.0f;
        case 8U:
          if constexpr (requires(SrcT *x) { x->apply_ducking(uint8_t{}, uint32_t{}); }) {
            s->apply_ducking(static_cast<uint8_t>(v), u);
          }
          return 0.0f;
        case 9U:
          if constexpr (requires(SrcT *x) {
                          x->add_audio_output_callback([](uint32_t, int64_t) {});
                        }) {
            s->add_audio_output_callback([](uint32_t frames, int64_t end_ts_us) {
              latter_afe_microphone().on_speaker_dma_played(frames, end_ts_us);
            });
          }
          return 0.0f;
        default: return 0.0f;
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
  }

  template <typename MicT>
  void bind_microphone(bool is_i2s_raw, MicT *mic) noexcept {
    if (mic == nullptr) return;
    if (is_i2s_raw) {
      mic_i2s_.ctx = mic;
      mic_i2s_.op_fn = +[](void *c, uint8_t op, bool m) -> bool {
        auto *mc = static_cast<MicT *>(c);
        switch (op) {
          case 0U: return mc->is_running();
          case 1U: return mc->is_stopped();
          case 2U: return mc->get_mute_state();
          case 3U: mc->set_mute_state(m); return true;
          case 4U: mc->start(); return true;
          case 5U: mc->stop(); return true;
          case 6U:
            mc->add_data_callback([](const auto &cap) {
              if (cap.stream_info.get_bits_per_sample() == 16) {
                echo_meter_feed(cap.data.data(), cap.data.size());
              }
            });
            return true;
          default: return false;
        }
      };
    } else {
      mic_resampled_.ctx = mic;
      mic_resampled_.op_fn = +[](void *c, uint8_t op, bool m) -> bool {
        auto *mc = static_cast<MicT *>(c);
        switch (op) {
          case 0U: return mc->is_running();
          case 1U: return mc->is_stopped();
          case 2U: return mc->get_mute_state();
          case 3U: mc->set_mute_state(m); return true;
          case 4U: mc->start(); return true;
          case 5U: mc->stop(); return true;
          case 6U:
            mc->add_data_callback([](const auto &cap) {
              if (cap.stream_info.get_bits_per_sample() == 16 &&
                  cap.stream_info.get_channels() == 1 && !cap.data.empty()) {
                int64_t cap_ts_us = 0;
                if constexpr (requires { cap.capture_time_us; }) {
                  cap_ts_us = cap.capture_time_us;
                }
                latter_afe_microphone().on_raw_mic_pcm16(
                    reinterpret_cast<const int16_t *>(cap.data.data()),
                    cap.data.size() / sizeof(int16_t), cap_ts_us);
              }
            });
            return true;
          default: return false;
        }
      };
    }
  }

  template <typename SwT>
  void bind_speaker_enable(SwT *sw) noexcept {
    if (sw == nullptr) return;
    spk_en_.ctx = sw;
    spk_en_.op_fn = +[](void *c, uint8_t op) -> bool {
      auto *s = static_cast<SwT *>(c);
      switch (op) {
        case 0U: return static_cast<bool>(s->state);
        case 1U: s->turn_on(); return true;
        default: s->turn_off(); return false;
      }
    };
  }

  void bind_mww(::esphome::micro_wake_word::MicroWakeWord *mww) noexcept { mww_ = mww; }
  void bind_va(::esphome::voice_assistant::VoiceAssistant *va) noexcept { va_ = va; }

  template <typename TsT>
  void bind_track_meta(TrackMetaSlot slot, TsT *ts) noexcept {
    if (ts == nullptr) return;
    auto &a = track_meta_[static_cast<size_t>(slot)];
    a.ctx = ts;
    a.op_fn = +[](void *c, const char *s) -> std::string_view {
      if (s != nullptr) static_cast<TsT *>(c)->publish_state(s);
      return {};
    };
  }

  template <typename SnsT>
  void bind_wifi_signal(SnsT *s) noexcept {
    if (s == nullptr) return;
    wifi_signal_.ctx = s;
    wifi_signal_.op_fn = +[](void *c, uint8_t op, float) -> float {
      return (op == 1U) ? static_cast<SnsT *>(c)->state : 1.0f;
    };
  }

  template <typename TsT>
  void bind_wifi_ip(TsT *s) noexcept {
    if (s == nullptr) return;
    wifi_ip_.ctx = s;
    wifi_ip_.op_fn = +[](void *c, const char *) -> std::string_view {
      const auto &st = static_cast<TsT *>(c)->state;
      return std::string_view(st.data(), st.size());
    };
  }

  template <typename BsT>
  void bind_battery_binary_sensor(uint8_t slot, BsT *bs) noexcept {
    if (bs == nullptr || slot >= 4U) return;
    auto &a = batt_bs_[slot];
    a.ctx = bs;
    a.op_fn = +[](void *c, uint8_t op, bool v) -> bool {
      auto *b = static_cast<BsT *>(c);
      switch (op) {
        case 0U: return b->has_state();
        case 1U: return static_cast<bool>(b->state);
        default:
          if constexpr (requires(BsT *x) { x->publish_state(v); }) {
            b->publish_state(v);
          }
          return v;
      }
    };
  }

  template <typename SnsT>
  void bind_battery_float_sensor(uint8_t slot, SnsT *s) noexcept {
    if (s == nullptr || slot >= 2U) return;
    auto &a = batt_fs_[slot];
    a.ctx = s;
    a.op_fn = +[](void *c, uint8_t op, float v) -> float {
      auto *sn = static_cast<SnsT *>(c);
      switch (op) {
        case 0U: return sn->has_state() ? 1.0f : 0.0f;
        case 1U: return sn->state;
        default: sn->publish_state(v); return v;
      }
    };
  }

  template <typename TsT>
  void bind_battery_charge_state(TsT *ts) noexcept {
    if (ts == nullptr) return;
    batt_chg_text_.ctx = ts;
    batt_chg_text_.op_fn = +[](void *c, const char *s) -> std::string_view {
      if (s != nullptr) static_cast<TsT *>(c)->publish_state(s);
      return {};
    };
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
      i2s_low_emi_.ctx = i2s_bus;
      i2s_low_emi_.fn = +[](void *c) {
        auto *b = static_cast<I2sT *>(c);
        const auto pins = b->get_pin_config();
        hal::hal_audio_codec().init_low_emi(
            static_cast<int>(pins.mclk), static_cast<int>(pins.bclk),
            static_cast<int>(pins.ws), static_cast<int>(b->get_port()));
        hal::hal_audio_codec().configure_soft_ramp();
      };
    }
  }

  void bind_pmu_axp2101(::esphome::i2c::I2CBus *bus) noexcept { register_axp2101_pmu(bus); }
  void bind_rtc_pcf85063(::esphome::i2c::I2CBus *bus) noexcept { register_pcf85063_rtc(bus); }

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
  // ILatterRuntime overrides (cross-component UI / core-controller surface)
  // ============================================================================
  const char *device_name() const noexcept override { return device_name_; }
  const char *friendly_name() const noexcept override { return friendly_name_; }
  const char *fw_version() const noexcept override { return fw_version_; }
  std::string fw_latest_version() const override;
  std::string fw_release_summary() const override;
  RuntimeTimeSnapshot current_time() const noexcept override;
  bool panel_is_on() const noexcept override;
  float wifi_rssi() const noexcept override;
  std::string_view wifi_ip_addr() const noexcept override;
  bool ble_active() const noexcept override;

  bool is_mww_running() const noexcept override;
  bool is_va_running() const noexcept override;
  bool is_local_mp_playing() const noexcept override;
  bool is_local_mp_paused() const noexcept override;
  float local_mp_volume() const noexcept override;
  bool is_speaker_enabled() const noexcept override;
  bool is_speaker_busy() const noexcept override;
  bool is_tts_active() const noexcept override;
  bool is_announcement_running() const noexcept override;
  std::string primary_wake_word() const override;
  bool read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept override;
  int local_album_art_w() const noexcept override;
  bool remote_art_fetch_running() const noexcept override { return fetch_remote_art_pending_; }
  bool home_wallpaper_loaded() const noexcept override;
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

  void sync_audio_hw(int hint_flags = 0) noexcept override;
  void apply_wake_word_sensitivities() noexcept override;
  void cycle_primary_wake_word() noexcept override;
  void start_va() noexcept override;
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
  void toggle_ha_music(uint32_t now_ms) noexcept override;
  void clear_ha_music_queue(uint32_t now_ms) noexcept override;
  void step_music_local_volume_pct(int vol_pct) noexcept override;
  void play_music_slot(int slot_1based, uint32_t now_ms) noexcept override;
  void speaker_activate_target(bool transfer_queue, uint32_t now_ms) noexcept override;
  void speaker_join_target(uint32_t now_ms) noexcept override;
  void speaker_unjoin_target(uint32_t now_ms) noexcept override;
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

  void on_pwr_key_press(uint32_t now_ms) noexcept override;
  void on_pwr_key_release(uint32_t now_ms) noexcept override;

  // ============================================================================
  // Direct non-virtual ESP32 runtime & HAL methods (pruned from ILatterRuntime)
  // ============================================================================
  float panel_brightness() const noexcept;
  bool wifi_connected() const noexcept;
  bool api_connected_with_state_sub() const noexcept;
  bool va_has_api_connection() const noexcept;
  bool is_local_mp_announcing() const noexcept;
  bool is_local_mp_not_idle() const noexcept;
  bool is_audio_busy_for_pm() const noexcept;
  bool screensaver_photo_loaded() const noexcept;
  bool camera_snapshot_loaded() const noexcept;

  void sync_output_volume(int mode_hint = 0) noexcept;
  void stop_mww() noexcept;
  void toggle_va() noexcept;
  void stop_local_mp() noexcept;
  void clear_local_track_meta() noexcept;
  void stop_doorbell_audio() noexcept;
  void stop_and_release_all_fetchers(bool keep_wallpaper) noexcept;

  void on_usb_power_changed(bool usb_connected, uint32_t now_ms) noexcept;
  void on_battery_status_updated(bool is_charging, const char *charge_state_text,
                                 uint32_t now_ms) noexcept;
  void on_battery_sample_updated(bool cutoff_tripped, uint32_t now_ms) noexcept;
  void update_battery_level_sensor() noexcept;
  void on_imu_wom_wake(uint32_t now_ms) noexcept;
  void on_motion_poller_changed(bool active) noexcept;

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
  void stop_and_release_fetchers_impl_(bool keep_wallpaper, bool keep_remote_art) noexcept;

  bool has_active_va_flow_() const noexcept {
    return (this->va_pause_stage_ != VaPauseStage::Idle) ||
           (this->va_lifecycle_stage_ != VaLifecycleStage::Idle) ||
           this->resume_music_wait_drain_ ||
           (this->va_restore_stage_ != VaRestoreStage::Idle) ||
           this->ann_pre_boost_mute_;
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

  static bool spk_unplayed_(const SpeakerBinding &s) noexcept;
  static bool spk_running_unplayed_(const SpeakerBinding &s) noexcept;
  void schedule_camera_snapshot_fetch_(uint32_t delay_ms) noexcept;

  const char *device_name_{"latter-device"};
  const char *friendly_name_{"Latter Device"};
  const char *fw_version_{"0.9.0"};
  uint32_t announcement_buffer_s_{1U};

  // Direct typed ESPHome pointers + compact single-op entity bindings
  ::esphome::display::Display *disp_{nullptr};
  bool (*disp_panel_op_)(::esphome::display::Display *, DispPanelOp, float){nullptr};
  ::esphome::latter_beacon::LatterBeacon *ble_{nullptr};
  ::esphome::Component *ota_esphome_{nullptr};
  LocalArtBinding local_art_{};
  ::esphome::micro_wake_word::MicroWakeWord *mww_{nullptr};
  ::esphome::voice_assistant::VoiceAssistant *va_{nullptr};
  LightBinding light_{};
  ClockBinding ha_time_{};
  ClockBinding sntp_time_{};
  FwUpdateBinding fw_upd_{};
  ActionBinding safe_mode_{};
  ActionBinding btn_restart_{};
  ActionBinding btn_factory_reset_{};
  ActionBinding i2s_low_emi_{};
  OnlineImgBinding online_imgs_[static_cast<size_t>(OnlineImgSlot::COUNT)]{};
  MediaPlayerBinding media_players_[static_cast<size_t>(MediaPlayerSlot::COUNT)]{};
  SpeakerBinding phys_spk_{};
  SpeakerBinding mixers_[static_cast<size_t>(MixerSlot::COUNT)]{};
  MicBinding mic_resampled_{};
  MicBinding mic_i2s_{};
  SwitchBinding spk_en_{};
  TextSensorBinding track_meta_[static_cast<size_t>(TrackMetaSlot::COUNT)]{};
  FloatSensorBinding wifi_signal_{};
  TextSensorBinding wifi_ip_{};
  BinSensorBinding batt_bs_[4]{};
  FloatSensorBinding batt_fs_[2]{};
  TextSensorBinding batt_chg_text_{};

  ::esphome::HighFrequencyLoopRequester audio_hf_{};
  bool audio_hf_held_{false};
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  bool ps_listener_registered_{false};
#endif

  uint32_t last_1s_ms_{0U};
  uint32_t last_60s_ms_{0U};
  uint32_t last_5min_ms_{0U};
  uint32_t last_fast_tick_ms_{0U};
  uint32_t fast_tick_interval_ms_{250U};
  uint32_t last_anim_20ms_{0U};
  uint32_t last_ss_anim_20ms_{0U};
  uint32_t last_motion_200ms_{0U};
  uint32_t last_fw_check_ms_{0U};
  uint32_t last_tel_pub_ms_{0U};
  uint32_t last_seen_ha_conn_ms_{0U};
  bool ss_anim_on_{false};
  bool motion_poller_active_{false};

  float grav_x_{0.0f};
  float grav_y_{0.0f};
  float grav_z_{1.0f};
  uint32_t last_grav_ms_{0U};
  uint32_t last_shake_ms_{0U};
  uint32_t pickup_last_active_ms_{0U};
  bool pickup_active_{false};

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
  uint8_t remote_art_wait_stage_{0U};
  uint32_t remote_art_wait_ms_{0U};
  uint32_t inflight_art_started_ms_{0U};
  uint32_t inflight_wp_started_ms_{0U};
  uint32_t inflight_ss_started_ms_{0U};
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
