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

inline std::string proto_escape_subfield(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (char ch : sv) {
    if (ch == '\\') {
      out += "\\\\";
    } else if (ch == '|') {
      out += "\\p";
    } else if (ch == ';') {
      out += "\\s";
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

inline std::string proto_unescape_subfield(std::string_view sv) {
  if (sv.find('\\') == std::string_view::npos) {
    return std::string(sv);
  }
  std::string out;
  out.reserve(sv.size());
  for (size_t i = 0; i < sv.size(); ++i) {
    if (sv[i] == '\\' && (i + 1U) < sv.size()) {
      const char nxt = sv[i + 1U];
      if (nxt == '\\') {
        out.push_back('\\');
        ++i;
        continue;
      }
      if (nxt == 'p') {
        out.push_back('|');
        ++i;
        continue;
      }
      if (nxt == 's') {
        out.push_back(';');
        ++i;
        continue;
      }
    }
    out.push_back(sv[i]);
  }
  return out;
}


template <size_t N>
inline void copy_bounded_cstr(char (&dst)[N], std::string_view src) {
  static_assert(N > 0, "Destination buffer must be non-empty");
  const std::string_view safe = utf8_safe_prefix(src, N - 1U);
  if (!safe.empty()) std::memcpy(dst, safe.data(), safe.size());
  dst[safe.size()] = '\0';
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


// Zero-allocation tokenizer for \x1f-delimited Protocol v1 payloads
inline size_t proto_split_fields(std::string_view payload, std::string_view *out, size_t max_fields, char sep = '\x1f') {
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


inline bool apply_if_newer(uint32_t &cur_epoch, uint32_t &cur_rev, uint32_t in_epoch, uint32_t in_rev) {
  if (in_epoch == 0 || in_rev == 0) return false;
  if (in_epoch != cur_epoch) {
    cur_epoch = in_epoch;
    cur_rev = in_rev;
    return true;
  }
  if (in_rev > cur_rev) {
    cur_rev = in_rev;
    return true;
  }
  return false;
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


inline void proto_check_field_count(const char *domain, std::string_view payload, size_t expected) {
  const size_t got = payload.empty() ? 0 : (1U + static_cast<size_t>(
      std::count(payload.begin(), payload.end(), kProtocolFieldSep)));
  if (got < expected) {
    const uint32_t count = ++proto_mismatch_warn_count();
#if defined(USE_ESP32) && defined(ESP_LOGW)
    if (count <= 8U || (count % 64U) == 0U) {
      ESP_LOGW("latter_proto", "Domain '%s' truncated payload: got=%u expected=%u (total=%lu)",
               domain != nullptr ? domain : "?",
               static_cast<unsigned>(got),
               static_cast<unsigned>(expected),
               static_cast<unsigned long>(count));
    }
#else
    (void)domain;
    (void)count;
#endif
  } else if (got > expected) {
#if defined(USE_ESP32) && defined(ESP_LOGD)
    ESP_LOGD("latter_proto", "Domain '%s' forward-extended payload: got=%u expected=%u (tail ignored)",
             domain != nullptr ? domain : "?",
             static_cast<unsigned>(got),
             static_cast<unsigned>(expected));
#else
    (void)domain;
#endif
  }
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
