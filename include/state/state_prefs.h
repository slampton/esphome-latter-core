#pragma once

// ==============================================================================
// Latter Core: Versioned Persisted Device Preferences & Brightness/DND PODs
// (include/state/state_prefs.h)
// ==============================================================================

#include "latter_traits.h"
#include "state/state_common.h"
#include "latter_prefs_codec.h"

#include <cstring>
#include <vector>

namespace latter_core {

// Versioned CRC-32 TLV Persisted Device Preferences (ESP-IDF NVS variable-length blob)
// ==============================================================================
static constexpr uint32_t kPersistedPrefsMagic = kNvsPrefsTlvMagic;
static constexpr uint16_t kPersistedPrefsVersion = kNvsPrefsTlvFormatVersion;
static constexpr uint8_t kMaxAlarms = static_cast<uint8_t>(kLimitAlarmsMax);
static constexpr const char *kPersistedPrefsNvsNamespace = "latter_prefs";
static constexpr const char *kPersistedPrefsNvsKey = "prefs";

static_assert(std::is_standard_layout_v<PersistedDevicePrefs>,
              "PersistedDevicePrefs must remain standard-layout for generated offsetof() TLV codec.");
static_assert(sizeof(PersistedDevicePrefs::local_clock_label) >=
                  static_cast<size_t>(kLimitClockLabelMaxBytes) + 1U,
              "PersistedDevicePrefs::local_clock_label must fit kLimitClockLabelMaxBytes + NUL");
static_assert(sizeof(PersistedDevicePrefs::world_clocks_spec) >= kLimitWorldClocksSpecMinBytes &&
                  sizeof(PersistedDevicePrefs::world_clocks_spec) == kLimitWorldClocksSpecBufBytes,
              "PersistedDevicePrefs::world_clocks_spec must fit all configured World Clocks without truncation");
static_assert(std::char_traits<char>::length(kDefaultToolsItems) < sizeof(PersistedDevicePrefs::tools_items),
              "PersistedDevicePrefs::tools_items must fit kDefaultToolsItems.");
static_assert(std::char_traits<char>::length(kDefaultGamesItems) < sizeof(PersistedDevicePrefs::games_items),
              "PersistedDevicePrefs::games_items must fit kDefaultGamesItems.");

inline const char *effective_screensaver_style_cstr(const PersistedDevicePrefs &p = persisted_prefs(),
                                                    bool manual_override = false) {
  return (!manual_override && p.bedtime_active) ? "clock_face" : pref_screensaver_style_cstr(p);
}

inline constexpr bool is_hour_in_bedtime_window(uint8_t hour, uint8_t start_h, uint8_t end_h) noexcept {
  if (hour > 23U || start_h > 23U || end_h > 23U || start_h == end_h) return false;
  if (start_h < end_h) return hour >= start_h && hour < end_h;
  return hour >= start_h || hour < end_h;
}

inline constexpr bool should_suppress_alert_in_bedtime(bool bedtime_active,
                                                       AlertPriority prio) noexcept {
  return bedtime_active && (prio != AlertPriority::Critical);
}

// Under Do Not Disturb, suppress normal/warning notifications & chimes;
// doorbell rings (!camera_entity.empty() / !camera_url.empty()) still show the silent
// visual popup (chime = false), while true critical non-doorbell security/safety alerts
// break through when dnd_allow_critical is true.
inline constexpr bool should_suppress_alert_in_dnd(bool dnd_active,
                                                   int priority_level,
                                                   bool is_doorbell,
                                                   bool dnd_allow_critical = true) noexcept {
  if (!dnd_active) return false;
  if (is_doorbell) return false;
  if (priority_level == static_cast<int>(AlertPriority::Critical)) {
    return !dnd_allow_critical;
  }
  return true;
}

inline constexpr bool should_suppress_alert_in_dnd(bool dnd_active,
                                                   AlertPriority prio,
                                                   bool is_doorbell = false,
                                                   bool dnd_allow_critical = true) noexcept {
  return should_suppress_alert_in_dnd(dnd_active, static_cast<int>(prio), is_doorbell, dnd_allow_critical);
}

inline constexpr bool should_suppress_alert_chime_in_dnd(bool dnd_active,
                                                         int priority_level,
                                                         bool is_doorbell,
                                                         bool dnd_allow_critical = true) noexcept {
  if (!dnd_active) return false;
  if (is_doorbell) return true;
  if (priority_level == static_cast<int>(AlertPriority::Critical)) {
    return !dnd_allow_critical;
  }
  return true;
}

inline constexpr bool should_wake_display_for_alert(uint8_t notify_wake_policy_idx,
                                                    AlertPriority prio,
                                                    bool is_doorbell = false) noexcept {
  switch (notify_wake_policy_idx) {
    case 0U: return true;  // Always
    case 1U: return is_doorbell || (static_cast<int>(prio) >= static_cast<int>(AlertPriority::Warning));
    case 2U: return is_doorbell || (static_cast<int>(prio) >= static_cast<int>(AlertPriority::Critical));
    case 3U: return false;  // Never
    default: return true;
  }
}

struct BedtimeScheduleTracker {
  bool initialized = false;
  bool prev_in_window = false;
  uint8_t prev_start_h = 255U;
  uint8_t prev_end_h = 255U;

  void reset() noexcept { *this = BedtimeScheduleTracker{}; }

  // Returns -1 when no schedule edge occurred, 1 when Bedtime should turn ON, 0 when Bedtime should turn OFF.
  constexpr int evaluate_hour(bool schedule_enabled, uint8_t start_h, uint8_t end_h,
                              int current_hour) noexcept {
    if (!schedule_enabled) {
      initialized = false;
      return -1;
    }
    if (current_hour < 0 || current_hour > 23 || start_h > 23U || end_h > 23U || start_h == end_h) {
      return -1;
    }
    const bool in_win = is_hour_in_bedtime_window(static_cast<uint8_t>(current_hour), start_h, end_h);
    if (!initialized || start_h != prev_start_h || end_h != prev_end_h) {
      initialized = true;
      prev_in_window = in_win;
      prev_start_h = start_h;
      prev_end_h = end_h;
      return in_win ? 1 : 0;
    }
    if (in_win != prev_in_window) {
      prev_in_window = in_win;
      return in_win ? 1 : 0;
    }
    return -1;
  }
};

extern constinit BedtimeScheduleTracker g_bedtime_schedule_tracker;

inline BedtimeScheduleTracker &bedtime_schedule_tracker() noexcept {
  return g_bedtime_schedule_tracker;
}
inline constexpr float resolve_screensaver_brightness(float active_bri,
                                                      bool photo_frame = false) noexcept {
  const float b = std::clamp(active_bri, 0.0f, 1.0f);
  if (photo_frame) {
    return std::min(b, std::max(0.01f, b * 0.70f));
  }
  return std::min(b, std::max(0.01f, b * 0.45f));
}

inline constexpr float resolve_bedtime_ambient_brightness(float bedtime_bri) noexcept {
  const float b = std::clamp(bedtime_bri, 0.0f, 1.0f);
  return std::min(b, std::max(0.01f, b * 0.35f));
}

enum class ActiveBrightnessTargetKind : uint8_t {
  MANUAL = 0,
  DAY = 1,
  NIGHT = 2,
  BEDTIME = 3,
  AMBIENT = 4,
  AMBIENT_OVERRIDE = 5,
};

struct ActiveBrightnessTarget {
  ActiveBrightnessTargetKind kind{ActiveBrightnessTargetKind::MANUAL};
  PrefKey pref_key{PrefKey::MANUAL_BRIGHTNESS};
  uint8_t pct{static_cast<uint8_t>(kPrefDefaultManualBrightness)};
  const char *context_label{"Manual"};  // "Bedtime", "Manual", "Auto · Day", "Auto · Night", "Ambient", "Ambient · Override"
};

inline ActiveBrightnessTarget resolve_active_brightness_target(
    const PersistedDevicePrefs &prefs,
    std::string_view sun_state,
    bool time_valid,
    int hour,
    int area_ambient_pct = -1,
    int ambient_override_pct = -1) noexcept {
  if (prefs.bedtime_active) {
    return {ActiveBrightnessTargetKind::BEDTIME, PrefKey::BEDTIME_BRIGHTNESS,
            prefs.bedtime_brightness_pct(), "Bedtime"};
  }
  const uint8_t lo_bri = std::min(prefs.night_brightness_pct(), prefs.day_brightness_pct());
  const uint8_t hi_bri = std::max(prefs.night_brightness_pct(), prefs.day_brightness_pct());
  switch (prefs.auto_brightness_enum()) {
    case AutoBrightnessMode::AmbientLight: {
      if (ambient_override_pct >= 1 && ambient_override_pct <= 100) {
        return {ActiveBrightnessTargetKind::AMBIENT_OVERRIDE, PrefKey::MANUAL_BRIGHTNESS,
                static_cast<uint8_t>(ambient_override_pct), "Ambient · Override"};
      }
      if (area_ambient_pct >= 0 && area_ambient_pct <= 100) {
        const int lo = static_cast<int>(lo_bri);
        const int hi = static_cast<int>(hi_bri);
        const int pct = std::clamp<int>(lo + (area_ambient_pct * (hi - lo) + 50) / 100, 1, 100);
        return {ActiveBrightnessTargetKind::AMBIENT, PrefKey::DAY_BRIGHTNESS,
                static_cast<uint8_t>(pct), "Ambient"};
      }
      // Missing/unavailable Area lux sensor: graceful Sun Synchronized / local-clock fallback
      const bool is_night = resolve_day_night_sky_is_night(sun_state, time_valid, hour);
      if (is_night) {
        return {ActiveBrightnessTargetKind::NIGHT, PrefKey::NIGHT_BRIGHTNESS,
                lo_bri, "Ambient · Night"};
      }
      return {ActiveBrightnessTargetKind::DAY, PrefKey::DAY_BRIGHTNESS,
              hi_bri, "Ambient · Day"};
    }
    case AutoBrightnessMode::SunSynchronized: {
      const bool is_night = resolve_day_night_sky_is_night(sun_state, time_valid, hour);
      if (is_night) {
        return {ActiveBrightnessTargetKind::NIGHT, PrefKey::NIGHT_BRIGHTNESS,
                lo_bri, "Auto · Night"};
      }
      return {ActiveBrightnessTargetKind::DAY, PrefKey::DAY_BRIGHTNESS,
              hi_bri, "Auto · Day"};
    }
    case AutoBrightnessMode::TimeSchedule: {
      const int day_h = static_cast<int>(prefs.day_start_hour);
      const int night_h = static_cast<int>(prefs.night_start_hour);
      bool is_day = true;
      if (time_valid) {
        if (day_h < night_h) {
          is_day = (hour >= day_h && hour < night_h);
        } else {
          is_day = (hour >= day_h || hour < night_h);
        }
      }
      if (is_day) {
        return {ActiveBrightnessTargetKind::DAY, PrefKey::DAY_BRIGHTNESS,
                hi_bri, "Auto · Day"};
      }
      return {ActiveBrightnessTargetKind::NIGHT, PrefKey::NIGHT_BRIGHTNESS,
              lo_bri, "Auto · Night"};
    }
    case AutoBrightnessMode::Disabled:
      break;
  }
  return {ActiveBrightnessTargetKind::MANUAL, PrefKey::MANUAL_BRIGHTNESS,
          prefs.manual_brightness_pct(), "Manual"};
}
inline constexpr uint32_t return_to_home_timeout_ms(const PersistedDevicePrefs &p = persisted_prefs()) noexcept {
  return p.return_to_home_ms();
}

inline constexpr const char *const kCanonicalToolsItemTokens[6] = {
    "stopwatch", "level", "flashlight", "calculator", "dice", "coin_flip"};
inline constexpr const char *const kCanonicalGamesItemTokens[5] = {
    "blocks", "drop_four", "marbles", "archery", "bricks"};

inline constexpr int tools_subpage_for_token(std::string_view tok) noexcept {
  if (tok == "stopwatch") return ToolsSubpage::STOPWATCH;
  if (tok == "level") return ToolsSubpage::LEVEL;
  if (tok == "flashlight") return ToolsSubpage::FLASHLIGHT;
  if (tok == "calculator") return ToolsSubpage::CALCULATOR;
  if (tok == "dice") return ToolsSubpage::DICE;
  if (tok == "coin_flip") return ToolsSubpage::COIN_FLIP;
  return 0;
}

inline constexpr const char *tools_launcher_label_for_subpage(int subpage_id) noexcept {
  switch (subpage_id) {
    case ToolsSubpage::STOPWATCH: return "Chronograph";
    case ToolsSubpage::LEVEL: return "Level";
    case ToolsSubpage::FLASHLIGHT: return "Flashlight";
    case ToolsSubpage::CALCULATOR: return "Calculator";
    case ToolsSubpage::DICE: return "Dice Roll";
    case ToolsSubpage::COIN_FLIP: return "Coin Flip";
    default: return "";
  }
}

// 1-based game IDs matching NavRuntimeState::active_game:
// 1=Marbles (IMU), 2=Archery (IMU), 3=Bricks (universal),
// 4=Blocks (non-IMU), 5=Drop Four (non-IMU).
namespace GameId {
inline constexpr int MARBLES = 1;
inline constexpr int ARCHERY = 2;
inline constexpr int BRICKS = 3;
inline constexpr int BLOCKS = 4;
inline constexpr int DROP_FOUR = 5;
inline constexpr int COUNT = 5;
}  // namespace GameId

inline constexpr int game_id_for_token(std::string_view tok) noexcept {
  if (tok == "marbles") return GameId::MARBLES;
  if (tok == "archery") return GameId::ARCHERY;
  if (tok == "bricks") return GameId::BRICKS;
  if (tok == "blocks") return GameId::BLOCKS;
  if (tok == "drop_four") return GameId::DROP_FOUR;
  return 0;
}

inline constexpr bool game_supported_for_imu(int game_id, bool has_imu) noexcept {
  if (game_id == GameId::BRICKS) return true;
  if (game_id == GameId::MARBLES || game_id == GameId::ARCHERY) return has_imu;
  if (game_id == GameId::BLOCKS || game_id == GameId::DROP_FOUR) return !has_imu;
  return false;
}

inline constexpr bool game_uses_imu_tilt(int game_id) noexcept {
  return game_id >= GameId::MARBLES && game_id <= GameId::BRICKS;
}


std::string normalize_tools_items_csv(std::string_view sv);
std::string normalize_games_items_csv(std::string_view sv);

inline std::string_view effective_tools_items_sv(const PersistedDevicePrefs &p = persisted_prefs()) noexcept {
  return (p.tools_items[0] != '\0') ? std::string_view(p.tools_items) : std::string_view(kDefaultToolsItems);
}

inline std::string_view effective_games_items_sv(const PersistedDevicePrefs &p = persisted_prefs()) noexcept {
  return (p.games_items[0] != '\0') ? std::string_view(p.games_items) : std::string_view(kDefaultGamesItems);
}


void clamp_prefs_to_capabilities_for_traits(PersistedDevicePrefs &p,
                                            bool has_hw_jpeg,
                                            bool has_imu,
                                            bool is_stationary,
                                            bool has_battery,
                                            bool has_games);

inline void clamp_prefs_to_capabilities(PersistedDevicePrefs &p = persisted_prefs()) {
  clamp_prefs_to_capabilities_for_traits(p,
                                         LATTER_HAS_HW_JPEG != 0,
                                         LATTER_HAS_IMU != 0,
                                         LATTER_IS_STATIONARY != 0,
                                         LATTER_HAS_BATTERY != 0,
                                         LATTER_HAS_GAMES != 0);
}

void seed_hardware_sleep_defaults_for_traits(PersistedDevicePrefs &p, bool is_stationary,
                                             bool is_wearable, bool is_round_display,
                                             bool has_battery) noexcept;

inline void seed_hardware_sleep_defaults(PersistedDevicePrefs &p) {
  seed_hardware_sleep_defaults_for_traits(p, LATTER_IS_STATIONARY != 0, LATTER_IS_WEARABLE != 0,
                                          LATTER_ROUND_DISPLAY != 0, LATTER_HAS_BATTERY != 0);
}


// Versioned CRC-32 TLV NVS codec (implemented in components/latter_core/state_prefs_nvs.cpp)
std::vector<uint8_t> encode_persisted_prefs_tlv(const PersistedDevicePrefs &p = persisted_prefs());
bool decode_persisted_prefs_tlv(const void *buf, size_t len,
                                PersistedDevicePrefs &out = persisted_prefs());
inline bool load_persisted_prefs_from_buffer(const void *buf, size_t len,
                                             PersistedDevicePrefs &out = persisted_prefs()) {
  return decode_persisted_prefs_tlv(buf, len, out);
}

inline uint32_t stamp_local_pref_dirty(PrefMask mask,
                                       PersistedDevicePrefs &p = persisted_prefs(),
                                       DevicePrefsState &st = device_prefs_state()) noexcept {
  if (mask.empty()) return st.local_edit_seq;
  if (++st.local_edit_seq == 0U) st.local_edit_seq = 1U;
  p.dirty_mask |= mask;
  for (size_t i = 0; i < static_cast<size_t>(PrefKey::COUNT); ++i) {
    if (!(mask & pref_key_bit(static_cast<PrefKey>(i))).empty()) {
      st.key_edit_seq[i] = st.local_edit_seq;
    }
  }
  return st.local_edit_seq;
}


uint32_t persisted_prefs_write_count() noexcept;
void reset_persisted_prefs_nvs_for_test();
bool load_persisted_prefs();
void ensure_persisted_prefs_loaded();
bool save_persisted_prefs();

inline void schedule_persisted_prefs_save(uint32_t now_ms) {
  auto &st = device_prefs_state();
  if (!st.nvs_save_pending) {
    st.nvs_save_pending = true;
    st.nvs_dirty_since_ms = now_ms;
  }
}


bool flush_persisted_prefs_if_dirty();
bool tick_persisted_prefs_flush(uint32_t now_ms, uint32_t debounce_ms = 1500U);

void seed_default_prefs_if_needed(PersistedDevicePrefs &p = persisted_prefs());
bool nvs_load_private_blob(const char *key, std::vector<uint8_t> &out);
bool nvs_save_private_blob(const char *key, const uint8_t *data, size_t len);
#ifndef USE_ESP32
void nvs_clear_private_blobs_for_test();
#endif

struct ProvisionedBeaconIdentity {
  bool has_uuid{false};
  std::array<uint8_t, 16> uuid{};
  char uuid_cstr[37]{};
  uint16_t major{0U};
  uint16_t minor{0U};
};

bool parse_beacon_uuid_hex(std::string_view uuid_str, std::array<uint8_t, 16> &out) noexcept;
void format_beacon_uuid_cstr(const std::array<uint8_t, 16> &uuid, char (&out)[37]) noexcept;
bool persist_provisioned_beacon_identity(std::string_view uuid_sv,
                                         int major = 0,
                                         int minor = 0,
                                         ProvisionedBeaconIdentity *out_applied = nullptr);
ProvisionedBeaconIdentity restore_provisioned_beacon_identity(
    const std::array<uint8_t, 16> *fallback_uuid = nullptr,
    uint16_t fallback_major = 1U,
    uint16_t fallback_minor = static_cast<uint16_t>(LATTER_BLE_MINOR));

std::string get_pref_value_str(PrefKey key, const PersistedDevicePrefs &p = persisted_prefs());
bool set_pref_by_key_str(PersistedDevicePrefs &p, PrefKey key, std::string_view sv,
                         PrefMask &changed_mask, uint32_t &effects_mask);
std::string encode_prefs_mask(PrefMask mask, const PersistedDevicePrefs &p = persisted_prefs());
std::string build_hello_dirty_prefs(const PersistedDevicePrefs &p = persisted_prefs());
bool parse_proto_device_prefs_payload(std::string_view payload,
                                      uint32_t &out_effects,
                                      uint32_t now_ms = 0,
                                      PersistedDevicePrefs &p = persisted_prefs(),
                                      DevicePrefsState &st = device_prefs_state());
bool parse_proto_device_prefs_patch_payload(std::string_view payload,
                                            uint32_t &out_effects,
                                            uint32_t now_ms = 0,
                                            PersistedDevicePrefs &p = persisted_prefs(),
                                            DevicePrefsState &st = device_prefs_state());

}  // namespace latter_core
