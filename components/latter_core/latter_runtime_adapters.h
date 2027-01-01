#pragma once

// ==============================================================================
// Latter Runtime Type-Erased Component Adapters (latter_runtime_adapters.h)
// ==============================================================================
// Zero-alloc POD adapters populated by templated bind_*() methods in main.cpp
// so latter_runtime*.cpp never includes optional ESPHome component headers.
// ==============================================================================

#include "latter_runtime_iface.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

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
  uint16_t (*major_fn)(void *){nullptr};
  uint16_t (*minor_fn)(void *){nullptr};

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

// Media player state & command constants shared across latter_runtime*.cpp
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

  bool is_valid() const noexcept { return valid; }
};

}  // namespace latter_core
