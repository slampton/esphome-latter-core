#pragma once

// ==============================================================================
// Latter Core: Pure C++20 State Enums, Capabilities & Protocol Primitives
// (include/state/state_common.h)
// ==============================================================================
// Thread affinity: main-loop only (ESPHome loop() / API / script context).
// ==============================================================================

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

#include "latter_traits.h"
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include "latter_protocol.h"
#include "latter_json.h"

#if defined(ESP_PLATFORM) && !defined(LATTER_HOST_TEST) && __has_include(<esp_heap_caps.h>)
#include <esp_heap_caps.h>
#ifndef LATTER_HAS_SPIRAM_ALLOC
#define LATTER_HAS_SPIRAM_ALLOC 1
#endif
#else
#ifndef LATTER_HAS_SPIRAM_ALLOC
#define LATTER_HAS_SPIRAM_ALLOC 0
#endif
#endif

#ifndef LATTER_NOINLINE
#if defined(__GNUC__) || defined(__clang__)
#define LATTER_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define LATTER_NOINLINE __declspec(noinline)
#else
#define LATTER_NOINLINE
#endif
#endif

namespace latter_core {

// ==============================================================================
// SPIRAM-Backed Allocator, Vector & Compact Zero-SSO String (PsramString)
// ==============================================================================
// ESP-IDF's default malloc() places allocations < 16 KB (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL)
// into internal SRAM. High-cardinality Protocol v1 catalogs (shortcuts, cameras,
// Home Hub, remotes, synced lyrics, intercom peers) use PsramAllocator / PsramString
// so 1,000+ small strings & dynamic arrays occupy 0 B of internal SRAM on ESP32-S3/P4.
// ==============================================================================

inline void *psram_raw_alloc(size_t bytes) noexcept {
  if (bytes == 0U) return nullptr;
#if LATTER_HAS_SPIRAM_ALLOC
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p == nullptr) {
    p = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
  }
  return p;
#else
  return std::malloc(bytes);
#endif
}

inline void *psram_raw_calloc(size_t count, size_t elem_bytes) noexcept {
  if (count == 0U || elem_bytes == 0U) return nullptr;
#if LATTER_HAS_SPIRAM_ALLOC
  void *p = heap_caps_calloc(count, elem_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p == nullptr) {
    p = heap_caps_calloc(count, elem_bytes, MALLOC_CAP_8BIT);
  }
  return p;
#else
  return std::calloc(count, elem_bytes);
#endif
}

inline void psram_raw_free(void *ptr) noexcept {
  if (ptr == nullptr) return;
#if LATTER_HAS_SPIRAM_ALLOC
  heap_caps_free(ptr);
#else
  std::free(ptr);
#endif
}

template <typename T>
struct PsramAllocator {
  using value_type = T;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using propagate_on_container_move_assignment = std::true_type;
  using is_always_equal = std::true_type;

  constexpr PsramAllocator() noexcept = default;
  template <typename U>
  constexpr PsramAllocator(const PsramAllocator<U> &) noexcept {}

  [[nodiscard]] T *allocate(std::size_t n) {
    if (n == 0U) return nullptr;
    if (n > (static_cast<std::size_t>(-1) / sizeof(T))) {
      std::abort();
    }
    void *p = psram_raw_alloc(n * sizeof(T));
    if (p == nullptr) {
      std::abort();
    }
    return static_cast<T *>(p);
  }

  void deallocate(T *p, std::size_t /*n*/) noexcept {
    psram_raw_free(p);
  }

  template <typename U>
  constexpr bool operator==(const PsramAllocator<U> &) const noexcept { return true; }
  template <typename U>
  constexpr bool operator!=(const PsramAllocator<U> &) const noexcept { return false; }
};

template <typename T>
class PsramVector : public std::vector<T, PsramAllocator<T>> {
  using Base = std::vector<T, PsramAllocator<T>>;

 public:
  using Base::Base;
  using Base::operator=;

  PsramVector() noexcept = default;
  PsramVector(const PsramVector &) = default;
  PsramVector(PsramVector &&) noexcept = default;
  PsramVector &operator=(const PsramVector &) = default;
  PsramVector &operator=(PsramVector &&) noexcept = default;

  template <typename OtherAlloc>
    requires(!std::is_same_v<OtherAlloc, PsramAllocator<T>>)
  PsramVector(const std::vector<T, OtherAlloc> &other) : Base(other.begin(), other.end()) {}

  template <typename OtherAlloc>
    requires(!std::is_same_v<OtherAlloc, PsramAllocator<T>>)
  PsramVector &operator=(const std::vector<T, OtherAlloc> &other) {
    this->assign(other.begin(), other.end());
    return *this;
  }
};

// Compact 12-byte (32-bit ESP32) / 16-byte (64-bit host) zero-SSO SPIRAM string.
// Empty instances perform 0 heap allocations; non-empty buffers allocate directly in SPIRAM.
class PsramString {
 public:
  using value_type = char;
  using size_type = std::size_t;
  using const_iterator = const char *;
  using iterator = const char *;
  static constexpr size_t npos = std::string_view::npos;

  constexpr PsramString() noexcept = default;

  PsramString(const char *s) {
    if (s != nullptr && s[0] != '\0') {
      assign(s, std::strlen(s));
    }
  }

  PsramString(const char *s, size_t len) {
    assign(s, len);
  }

  PsramString(std::string_view sv) {
    assign(sv.data(), sv.size());
  }

  explicit PsramString(const std::string &s) {
    assign(s.data(), s.size());
  }

  PsramString(const PsramString &other) {
    assign(other.data_, other.size_);
  }

  PsramString(PsramString &&other) noexcept
      : data_(other.data_), size_(other.size_), cap_(other.cap_) {
    other.data_ = nullptr;
    other.size_ = 0U;
    other.cap_ = 0U;
  }

  ~PsramString() noexcept {
    psram_raw_free(data_);
  }

  PsramString &operator=(const PsramString &other) {
    if (this != &other) {
      assign(other.data_, other.size_);
    }
    return *this;
  }

  PsramString &operator=(PsramString &&other) noexcept {
    if (this != &other) {
      psram_raw_free(data_);
      data_ = other.data_;
      size_ = other.size_;
      cap_ = other.cap_;
      other.data_ = nullptr;
      other.size_ = 0U;
      other.cap_ = 0U;
    }
    return *this;
  }

  PsramString &operator=(const char *s) {
    assign(s);
    return *this;
  }

  PsramString &operator=(std::string_view sv) {
    assign(sv.data(), sv.size());
    return *this;
  }

  PsramString &operator=(const std::string &s) {
    assign(s.data(), s.size());
    return *this;
  }

  void clear() noexcept {
    psram_raw_free(data_);
    data_ = nullptr;
    size_ = 0U;
    cap_ = 0U;
  }

  void reserve(size_t new_cap) {
    if (new_cap <= cap_) return;
    const uint32_t target = static_cast<uint32_t>(new_cap);
    char *next = static_cast<char *>(psram_raw_alloc(static_cast<size_t>(target) + 1U));
    if (next == nullptr) std::abort();
    if (size_ > 0U && data_ != nullptr) {
      std::memcpy(next, data_, size_);
    }
    next[size_] = '\0';
    psram_raw_free(data_);
    data_ = next;
    cap_ = target;
  }

  void assign(const char *s, size_t len) {
    if (s == nullptr || len == 0U) {
      clear();
      return;
    }
    // Safe against self/aliasing slices before freeing data_.
    if (data_ != nullptr && s >= data_ && s <= data_ + size_) {
      std::memmove(data_, s, len);
      size_ = static_cast<uint32_t>(len);
      data_[size_] = '\0';
      return;
    }
    if (len > cap_) {
      psram_raw_free(data_);
      data_ = static_cast<char *>(psram_raw_alloc(len + 1U));
      if (data_ == nullptr) std::abort();
      cap_ = static_cast<uint32_t>(len);
    }
    std::memcpy(data_, s, len);
    size_ = static_cast<uint32_t>(len);
    data_[size_] = '\0';
  }

  void assign(const char *s) {
    assign(s, (s != nullptr) ? std::strlen(s) : 0U);
  }

  void assign(std::string_view sv) {
    assign(sv.data(), sv.size());
  }

  void append(const char *s, size_t len) {
    if (s == nullptr || len == 0U) return;
    const size_t next_len = static_cast<size_t>(size_) + len;
    if (next_len > cap_) {
      const size_t grow = std::max(next_len, static_cast<size_t>(cap_) * 2U);
      reserve(grow);
    }
    std::memcpy(data_ + size_, s, len);
    size_ = static_cast<uint32_t>(next_len);
    data_[size_] = '\0';
  }

  void append(std::string_view sv) {
    append(sv.data(), sv.size());
  }

  void push_back(char ch) {
    append(&ch, 1U);
  }

  PsramString &operator+=(std::string_view sv) {
    append(sv);
    return *this;
  }

  PsramString &operator+=(char ch) {
    push_back(ch);
    return *this;
  }

  constexpr const char *c_str() const noexcept { return (data_ != nullptr) ? data_ : ""; }
  constexpr const char *data() const noexcept { return c_str(); }
  constexpr size_t size() const noexcept { return size_; }
  constexpr size_t length() const noexcept { return size_; }
  constexpr size_t capacity() const noexcept { return cap_; }
  constexpr bool empty() const noexcept { return size_ == 0U; }

  constexpr std::string_view view() const noexcept { return std::string_view(c_str(), size_); }
  std::string str() const { return std::string(c_str(), size_); }

  constexpr operator std::string_view() const noexcept { return view(); }
  operator std::string() const { return str(); }

  constexpr char operator[](size_t i) const noexcept { return c_str()[i]; }
  constexpr char front() const noexcept { return c_str()[0]; }
  constexpr char back() const noexcept { return (size_ > 0U) ? data_[size_ - 1U] : '\0'; }

  constexpr const char *begin() const noexcept { return c_str(); }
  constexpr const char *end() const noexcept { return c_str() + size_; }
  constexpr const char *cbegin() const noexcept { return begin(); }
  constexpr const char *cend() const noexcept { return end(); }

  constexpr size_t find(std::string_view sv, size_t pos = 0U) const noexcept { return view().find(sv, pos); }
  constexpr size_t find(char ch, size_t pos = 0U) const noexcept { return view().find(ch, pos); }
  constexpr size_t rfind(std::string_view sv, size_t pos = npos) const noexcept { return view().rfind(sv, pos); }
  constexpr size_t rfind(char ch, size_t pos = npos) const noexcept { return view().rfind(ch, pos); }
  constexpr bool starts_with(std::string_view sv) const noexcept { return view().starts_with(sv); }
  constexpr bool starts_with(char ch) const noexcept { return view().starts_with(ch); }
  constexpr bool ends_with(std::string_view sv) const noexcept { return view().ends_with(sv); }
  constexpr bool ends_with(char ch) const noexcept { return view().ends_with(ch); }
  std::string substr(size_t pos = 0U, size_t count = npos) const {
    return std::string(view().substr(pos, count));
  }

  friend constexpr bool operator==(const PsramString &a, const PsramString &b) noexcept {
    return a.view() == b.view();
  }
  friend constexpr bool operator!=(const PsramString &a, const PsramString &b) noexcept {
    return a.view() != b.view();
  }
  friend constexpr bool operator==(const PsramString &a, std::string_view b) noexcept {
    return a.view() == b;
  }
  friend constexpr bool operator!=(const PsramString &a, std::string_view b) noexcept {
    return a.view() != b;
  }
  friend constexpr bool operator==(std::string_view a, const PsramString &b) noexcept {
    return a == b.view();
  }
  friend constexpr bool operator!=(std::string_view a, const PsramString &b) noexcept {
    return a != b.view();
  }
  friend constexpr bool operator==(const PsramString &a, const char *b) noexcept {
    return a.view() == (b != nullptr ? std::string_view(b) : std::string_view{});
  }
  friend constexpr bool operator!=(const PsramString &a, const char *b) noexcept {
    return !(a == b);
  }
  friend constexpr bool operator==(const char *a, const PsramString &b) noexcept {
    return b == a;
  }
  friend constexpr bool operator!=(const char *a, const PsramString &b) noexcept {
    return !(b == a);
  }
  friend bool operator==(const PsramString &a, const std::string &b) noexcept {
    return a.view() == std::string_view(b);
  }
  friend bool operator!=(const PsramString &a, const std::string &b) noexcept {
    return a.view() != std::string_view(b);
  }
  friend bool operator==(const std::string &a, const PsramString &b) noexcept {
    return std::string_view(a) == b.view();
  }
  friend bool operator!=(const std::string &a, const PsramString &b) noexcept {
    return std::string_view(a) != b.view();
  }

  friend std::string operator+(const PsramString &a, std::string_view b) {
    std::string out;
    out.reserve(a.size() + b.size());
    out.append(a.data(), a.size());
    out.append(b.data(), b.size());
    return out;
  }
  friend std::string operator+(std::string_view a, const PsramString &b) {
    std::string out;
    out.reserve(a.size() + b.size());
    out.append(a.data(), a.size());
    out.append(b.data(), b.size());
    return out;
  }
  friend std::string operator+(const PsramString &a, const char *b) {
    return a + (b != nullptr ? std::string_view(b) : std::string_view{});
  }
  friend std::string operator+(const char *a, const PsramString &b) {
    return (a != nullptr ? std::string_view(a) : std::string_view{}) + b;
  }
  friend std::string operator+(const PsramString &a, const std::string &b) {
    return a + std::string_view(b);
  }
  friend std::string operator+(const std::string &a, const PsramString &b) {
    return std::string_view(a) + b;
  }
  friend std::string operator+(const PsramString &a, const PsramString &b) {
    return a + b.view();
  }

 private:
  char *data_{nullptr};
  uint32_t size_{0U};
  uint32_t cap_{0U};
};

// Canonical top-level page IDs.
namespace PageId {
  static constexpr int CLOCK      = 0;
  static constexpr int HOME       = 1;
  static constexpr int MUSIC      = 2;
  static constexpr int GAMES      = 3;
  static constexpr int SYSTEM     = 4;
  static constexpr int WEATHER    = 5;
  static constexpr int AREA       = 6;
  static constexpr int REMOTE     = 7;
  static constexpr int TOOLS      = 8;
  static constexpr int HOME_HUB   = 9;
  static constexpr int TIME       = 10;
  static constexpr int PINNED     = 11;
  static constexpr int CALENDAR   = 12;
  static constexpr int CAMERAS    = 13;
}  // namespace PageId

namespace CamerasTab {
  static constexpr int GRID     = 0;
  static constexpr int SINGLE   = 1;
  static constexpr int CAROUSEL = 2;
  static constexpr int PINNED   = 3;
}  // namespace CamerasTab

inline constexpr uint8_t kCamCapAudio    = 0x01U;
inline constexpr uint8_t kCamCapTalkback = 0x02U;
inline constexpr uint8_t kCamCapDoorbell = 0x04U;
inline constexpr uint8_t kCamCapCarousel = 0x08U;
inline constexpr uint8_t kCamCapReply    = 0x10U;
inline constexpr uint8_t kCamCapUnlock   = 0x20U;
inline constexpr uint8_t kCamCapPinned   = 0x40U;

namespace CalendarSubpage {
  static constexpr int OVERVIEW = 0;
  static constexpr int DAY      = 1;
  static constexpr int WEEK     = 2;
  static constexpr int MONTH    = 3;
}  // namespace CalendarSubpage

namespace CalDrilldown {
  static constexpr int NONE          = 0;
  static constexpr int DETAIL        = 1;
  static constexpr int ADD_STEP1     = 2;
  static constexpr int ADD_STEP2     = 3;
  static constexpr int PICK_TITLE    = 4;
  static constexpr int PICK_LOCATION = 5;
  static constexpr int PICK_CALENDAR = 6;
  static constexpr int PICK_REPEAT   = 7;
}  // namespace CalDrilldown


// Em-dash placeholder rendered when Home Assistant / Protocol v1 state is not yet populated.
inline constexpr const char *kUnknownGlyph = "—";

enum class LockState : uint8_t {
  UNKNOWN  = 0,
  UNLOCKED = 1,
  LOCKED   = 2,
};

enum class GarageState : uint8_t {
  UNKNOWN = 0,
  CLOSED  = 1,
  OPEN    = 2,
};

enum class WakeWordMode : uint8_t {
  DockedOnly = 0,
  AlwaysOn   = 1,
  Disabled   = 2,
};

enum class ScreensaverMode : uint8_t {
  DockedOnly = 0,
  Always     = 1,
  Never      = 2,
};

enum class ScreensaverStyle : uint8_t {
  ClockFace          = 0,
  PhotoFrame         = 1,
  CameraView         = 2,
  Aurora             = 3,
  Starfield          = 4,
  DigitalRain        = 5,
  Fireworks          = 6,
  BioluminescentReef = 7,
  OrbitalOrrery      = 8,
  PrismSilk          = 9,
  RainOnGlass        = 10,
};

enum class ScreensaverCameraLayout : uint8_t {
  Grid   = 0,
  Single = 1,
};

inline constexpr std::string_view kDayNightSkyWallpaperUrl = "latter://day_night_sky";

inline constexpr bool is_day_night_sky_wallpaper_url(std::string_view url) noexcept {
  return url == kDayNightSkyWallpaperUrl;
}

inline constexpr bool has_known_day_night_phase(
    std::string_view sun_state, bool time_valid, int hour) noexcept {
  if (sun_state == "below_horizon" || sun_state == "above_horizon") return true;
  return time_valid && hour >= 0 && hour <= 23;
}

inline constexpr bool resolve_day_night_sky_is_night(
    std::string_view sun_state, bool time_valid, int hour) noexcept {
  if (sun_state == "below_horizon") return true;
  if (sun_state == "above_horizon") return false;
  if (time_valid && hour >= 0 && hour <= 23) {
    return (hour < 6 || hour >= 20);
  }
  return false;
}

enum class AutoBrightnessMode : uint8_t {
  Disabled        = 0,
  SunSynchronized = 1,
  TimeSchedule    = 2,
  AmbientLight    = 3,
};

enum class VaVisualStyle : uint8_t {
  Nebula   = 0,
  Solaris  = 1,
  Reticle  = 2,
  Filament = 3,
  Mirage   = 4,
  Ridge    = 5,
  Bloom    = 6,
  RimAura  = 7,
  Jazzy    = 8,
};

enum class ClockFaceStyle : uint8_t {
  MinimalDigital = 0,
  SplitFlap      = 1,
  HybridRing     = 2,
  Chronograph    = 3,
  PosterStack    = 4,
  NixieTube      = 5,
  WordClock      = 6,
  LiveWeather    = 7,
};

enum class GlassStyle : uint8_t {
  Auto  = 0,
  Clear = 1,
  Dark  = 2,
};

enum class MediaPlaybackState : uint8_t {
  Idle       = 0,
  Playing    = 1,
  Paused     = 2,
  Buffering  = 3,
  Announcing = 4,
};

enum class AlertPriority : uint8_t {
  Normal   = 0,
  Warning  = 1,
  Critical = 2,
};

enum class UpdateCheckState : uint8_t {
  Idle     = 0,
  Checking = 1,
  Checked  = 2,
};

inline constexpr MediaPlaybackState parse_media_playback_state(std::string_view sv) noexcept {
  if (sv == "playing") return MediaPlaybackState::Playing;
  if (sv == "paused") return MediaPlaybackState::Paused;
  if (sv == "buffering") return MediaPlaybackState::Buffering;
  if (sv == "announcing") return MediaPlaybackState::Announcing;
  return MediaPlaybackState::Idle;
}

inline constexpr AlertPriority parse_alert_priority(std::string_view sv) noexcept {
  if (sv == "critical") return AlertPriority::Critical;
  if (sv == "warning") return AlertPriority::Warning;
  return AlertPriority::Normal;
}

struct LinkState {
  bool ha_connected = false;
  bool ha_actions_pending = false;
  bool wifi_connected = false;
  uint32_t last_ha_connect_ms = 0;
  uint32_t last_ha_disconnect_ms = 0;
  uint32_t last_wifi_connect_ms = 0;

  constexpr bool ha_rpc_ready() const noexcept { return ha_connected && !ha_actions_pending; }
};

namespace HomeHubTab {
  static constexpr int ALARM      = 0;
  static constexpr int INTERCOM   = 1;
  static constexpr int THERMOSTAT = 2;
  static constexpr int ENTRY      = 3;
  static constexpr int VACUUM     = 4;
}  // namespace HomeHubTab

namespace ToolsSubpage {
  static constexpr int LAUNCHER   = 0;
  static constexpr int STOPWATCH  = 1;
  static constexpr int DICE       = 2;
  static constexpr int FLASHLIGHT = 3;
  static constexpr int CALCULATOR = 4;
  static constexpr int LEVEL      = 5;
  static constexpr int COIN_FLIP  = 6;
}  // namespace ToolsSubpage

inline constexpr int kMaxHomeHubTabs = 5;


inline constexpr uint16_t kLightCapBrightness = 0x01U;
inline constexpr uint16_t kLightCapColorTemp  = 0x02U;
inline constexpr uint16_t kLightCapColor      = 0x04U;
inline constexpr uint16_t kLightCapModeColor  = 0x08U;
inline constexpr uint16_t kCoverCapPosition   = 0x01U;
inline constexpr uint16_t kCoverCapStop       = 0x02U;
inline constexpr uint16_t kFanCapSpeed        = 0x01U;

struct BrowseSlotItem {
  std::string name = "";
  std::string id = "";
  std::string type = "";
  bool active = false;
  int level = -1;
  std::string queue_item_id = "";
  bool is_current = false;
  uint32_t color_rgb = 0U;
  bool has_color = false;
  int kelvin = 0;
  bool has_kelvin = false;
  uint16_t caps = 0U;
  uint16_t min_kelvin = 0U;
  uint16_t max_kelvin = 0U;
  std::string icon = "";
  std::string subtitle = "";
};


extern constinit LinkState g_link_state;

inline LinkState &link_state() noexcept {
  return g_link_state;
}

inline constexpr std::string_view utf8_safe_prefix(std::string_view sv, size_t max_bytes) noexcept {
  if (sv.size() <= max_bytes) return sv;
  if (max_bytes == 0U) return {};
  size_t end = max_bytes;
  while (end > 0U && (static_cast<unsigned char>(sv[end]) & 0xC0U) == 0x80U) {
    --end;
  }
  if (end > 0U) {
    size_t lead = end - 1U;
    while (lead > 0U && (static_cast<unsigned char>(sv[lead]) & 0xC0U) == 0x80U) {
      --lead;
    }
    const unsigned char lb = static_cast<unsigned char>(sv[lead]);
    size_t seq_len = 1U;
    if ((lb & 0x80U) == 0x00U) seq_len = 1U;
    else if ((lb & 0xE0U) == 0xC0U) seq_len = 2U;
    else if ((lb & 0xF0U) == 0xE0U) seq_len = 3U;
    else if ((lb & 0xF8U) == 0xF0U) seq_len = 4U;
    else return sv.substr(0U, lead);
    if (lead + seq_len > end) {
      end = lead;
    }
  }
  return sv.substr(0U, end);
}

inline void copy_bounded_cstr(char *dst, size_t cap, std::string_view src) noexcept {
  if (dst == nullptr || cap == 0U) return;
  const std::string_view safe = utf8_safe_prefix(src, cap - 1U);
  if (!safe.empty()) std::memcpy(dst, safe.data(), safe.size());
  dst[safe.size()] = '\0';
}

template <size_t N>
inline void copy_bounded_cstr(char (&dst)[N], std::string_view src) noexcept {
  static_assert(N > 0, "Destination buffer must be non-empty");
  copy_bounded_cstr(dst, N, src);
}

inline std::string_view trim_ascii_ws(std::string_view sv) noexcept {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}


// Zero-allocation tokenizer for explicit ASCII delimiter strings (CSV, alarms_summary, world_clocks_spec).
inline size_t proto_split_fields(std::string_view payload, std::string_view *out, size_t max_fields, char sep) {
  if (payload.empty() || max_fields == 0) return 0;
  size_t count = 0;
  size_t start = 0;
  while (count < max_fields) {
    size_t pos = payload.find(sep, start);
    if (pos == std::string_view::npos) {
      out[count++] = payload.substr(start);
      break;
    }
    out[count++] = payload.substr(start, pos - start);
    start = pos + 1;
  }
  return count;
}

inline std::string_view trim_proto_num_sv(std::string_view sv) noexcept {
  while (!sv.empty() &&
         (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' ||
          sv.front() == '\n' || sv.front() == '\v' || sv.front() == '\f')) {
    sv.remove_prefix(1);
  }
  return sv;
}

inline int proto_parse_int(std::string_view sv, int fallback = 0) noexcept {
  sv = trim_proto_num_sv(sv);
  if (sv.size() >= 2 && sv.front() == '+' && sv[1] != '-' && sv[1] != '+') {
    sv.remove_prefix(1);
  }
  if (sv.empty()) return fallback;
  int val = 0;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, 10);
  if (ec != std::errc{} || ptr == sv.data()) return fallback;
  return val;
}

inline uint32_t proto_parse_u32(std::string_view sv, uint32_t fallback = 0) noexcept {
  sv = trim_proto_num_sv(sv);
  if (sv.empty() || sv.front() == '-') return fallback;
  if (sv.size() >= 2 && sv.front() == '+' && sv[1] != '-' && sv[1] != '+') {
    sv.remove_prefix(1);
  }
  uint32_t val = 0;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, 10);
  if (ec != std::errc{} || ptr == sv.data()) return fallback;
  return val;
}

inline float proto_parse_float(std::string_view sv, float fallback = NAN) noexcept {
  sv = trim_proto_num_sv(sv);
  if (sv.size() >= 2 && sv.front() == '+' && sv[1] != '-' && sv[1] != '+') {
    sv.remove_prefix(1);
  }
  if (sv.empty()) return fallback;
  float val = 0.0f;
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
  if (ec != std::errc{} || ptr == sv.data()) return fallback;
  return val;
}

inline bool proto_parse_bool(std::string_view sv) {
  return (sv == "1" || sv == "true" || sv == "True" || sv == "on");
}


inline constexpr bool is_newer_epoch_rev(uint32_t cur_epoch, uint32_t cur_rev,
                                         uint32_t in_epoch, uint32_t in_rev) noexcept {
  if (in_epoch == 0U || in_rev == 0U) return false;
  if (in_epoch != cur_epoch) return true;
  return in_rev > cur_rev;
}

inline void commit_epoch_rev(uint32_t &cur_epoch, uint32_t &cur_rev,
                             uint32_t in_epoch, uint32_t in_rev) noexcept {
  cur_epoch = in_epoch;
  cur_rev = in_rev;
}

inline constexpr uint64_t kFnv1a64Offset = 14695981039346656037ULL;
inline constexpr uint64_t kFnv1a64Prime  = 1099511628211ULL;

inline constexpr uint64_t fnv1a_64_mix(uint64_t h, std::string_view sv) noexcept {
  for (unsigned char ch : sv) {
    h ^= static_cast<uint64_t>(ch);
    h *= kFnv1a64Prime;
  }
  return h;
}

inline constexpr uint64_t fnv1a_64(std::string_view sv) noexcept {
  return fnv1a_64_mix(kFnv1a64Offset, sv);
}

extern constinit uint32_t g_proto_mismatch_warn_count;
extern constinit uint32_t g_proto_truncated_records;

inline uint32_t &proto_mismatch_warn_count() noexcept {
  return g_proto_mismatch_warn_count;
}

inline uint32_t &proto_truncated_records() noexcept {
  return g_proto_truncated_records;
}

inline void note_proto_truncated_records(const char *domain, uint32_t dropped = 1U) noexcept {
  if (dropped == 0U) return;
  const uint32_t prev = g_proto_truncated_records;
  const uint32_t next = prev + dropped;
  g_proto_truncated_records = next;
#if defined(USE_ESP32) && defined(ESP_LOGW)
  if (prev == 0U || (next <= 8U) || ((next / 64U) != (prev / 64U))) {
    ESP_LOGW("latter_proto", "Domain '%s' capped %lu trailing record(s) (total_trunc=%lu)",
             domain != nullptr ? domain : "?",
             static_cast<unsigned long>(dropped),
             static_cast<unsigned long>(next));
  }
#else
  (void)domain;
#endif
}


inline constexpr bool eq_ascii_ci_sv(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    unsigned char ca = static_cast<unsigned char>(a[i]);
    unsigned char cb = static_cast<unsigned char>(b[i]);
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + ('a' - 'A'));
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + ('a' - 'A'));
    if (ca != cb) return false;
  }
  return true;
}

inline std::string to_ascii_upper(std::string_view sv) {
  std::string out(sv);
  for (char &ch : out) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - ('a' - 'A'));
  }
  return out;
}


inline uint32_t parse_hex_rgb_u24(std::string_view sv, uint32_t fallback) {
  if (sv.size() != 7 || sv[0] != '#') return fallback;
  auto hex_nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
  };
  uint32_t rgb = 0;
  for (size_t i = 1; i < 7; ++i) {
    int n = hex_nib(sv[i]);
    if (n < 0) return fallback;
    rgb = (rgb << 4) | static_cast<uint32_t>(n);
  }
  return rgb;
}

inline std::string format_hex_rgb_u24(uint32_t rgb24) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
                static_cast<unsigned>((rgb24 >> 16) & 0xFFU),
                static_cast<unsigned>((rgb24 >> 8) & 0xFFU),
                static_cast<unsigned>(rgb24 & 0xFFU));
  return std::string(buf);
}

inline void rgb24_to_hsv(uint32_t rgb24, float &out_hue_deg, float &out_sat) noexcept {
  const float r = static_cast<float>((rgb24 >> 16) & 0xFFU) / 255.0f;
  const float g = static_cast<float>((rgb24 >> 8) & 0xFFU) / 255.0f;
  const float b = static_cast<float>(rgb24 & 0xFFU) / 255.0f;
  const float mx = std::max(r, std::max(g, b));
  const float mn = std::min(r, std::min(g, b));
  const float delta = mx - mn;
  if (mx <= 1e-6f || delta <= 1e-6f) {
    out_hue_deg = 0.0f;
    out_sat = 0.0f;
    return;
  }
  out_sat = std::clamp(delta / mx, 0.0f, 1.0f);
  float hue = 0.0f;
  if (mx == r) {
    hue = 60.0f * ((g - b) / delta);
  } else if (mx == g) {
    hue = 60.0f * (((b - r) / delta) + 2.0f);
  } else {
    hue = 60.0f * (((r - g) / delta) + 4.0f);
  }
  while (hue < 0.0f) hue += 360.0f;
  while (hue >= 360.0f) hue -= 360.0f;
  out_hue_deg = hue;
}


}  // namespace latter_core
