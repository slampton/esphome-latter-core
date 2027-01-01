#pragma once

// ==============================================================================
// Latter Core: Versioned Persisted Device Preferences & Brightness/DND PODs
// (include/state/state_prefs.h)
// ==============================================================================

#include "latter_traits.h"
#include "state/state_common.h"

#include <cstring>
#include <vector>

namespace latter_core {

// Versioned CRC-32 TLV Persisted Device Preferences (ESP-IDF NVS variable-length blob)
// ==============================================================================
static constexpr uint32_t kPersistedPrefsMagic = 0x4C505456U;  // "LPTV"
static constexpr uint16_t kPersistedPrefsVersion = 2U;
static constexpr uint8_t kMaxAlarms = static_cast<uint8_t>(kLimitAlarmsMax);
static constexpr const char *kPersistedPrefsNvsNamespace = "latter_prefs";
static constexpr const char *kPersistedPrefsNvsKey = "prefs";

static_assert(static_cast<uint8_t>(PrefKey::COUNT) < 256U,
              "PrefKey::COUNT must remain < 256 to fit in 256-bit PrefMask.");

struct PrefMask {
  uint64_t words[4]{0ULL, 0ULL, 0ULL, 0ULL};

  constexpr PrefMask() noexcept = default;
  constexpr PrefMask(uint64_t w0, uint64_t w1 = 0ULL, uint64_t w2 = 0ULL, uint64_t w3 = 0ULL) noexcept
      : words{w0, w1, w2, w3} {}

  constexpr bool empty() const noexcept {
    return (words[0] | words[1] | words[2] | words[3]) == 0ULL;
  }
  constexpr bool any() const noexcept { return !empty(); }
  constexpr void clear() noexcept {
    words[0] = 0ULL;
    words[1] = 0ULL;
    words[2] = 0ULL;
    words[3] = 0ULL;
  }

  constexpr PrefMask operator|(const PrefMask &o) const noexcept {
    return {words[0] | o.words[0], words[1] | o.words[1],
            words[2] | o.words[2], words[3] | o.words[3]};
  }
  constexpr PrefMask operator&(const PrefMask &o) const noexcept {
    return {words[0] & o.words[0], words[1] & o.words[1],
            words[2] & o.words[2], words[3] & o.words[3]};
  }
  constexpr PrefMask operator~() const noexcept {
    return {~words[0], ~words[1], ~words[2], ~words[3]};
  }
  constexpr PrefMask &operator|=(const PrefMask &o) noexcept {
    words[0] |= o.words[0];
    words[1] |= o.words[1];
    words[2] |= o.words[2];
    words[3] |= o.words[3];
    return *this;
  }
  constexpr PrefMask &operator&=(const PrefMask &o) noexcept {
    words[0] &= o.words[0];
    words[1] &= o.words[1];
    words[2] &= o.words[2];
    words[3] &= o.words[3];
    return *this;
  }
  constexpr bool operator==(const PrefMask &o) const noexcept = default;
  constexpr bool operator!=(const PrefMask &o) const noexcept = default;
  constexpr bool operator==(uint64_t v) const noexcept {
    return words[0] == v && words[1] == 0ULL && words[2] == 0ULL && words[3] == 0ULL;
  }
  constexpr bool operator!=(uint64_t v) const noexcept { return !(*this == v); }
  constexpr PrefMask &operator=(uint64_t v) noexcept {
    words[0] = v;
    words[1] = 0ULL;
    words[2] = 0ULL;
    words[3] = 0ULL;
    return *this;
  }
  constexpr explicit operator bool() const noexcept { return any(); }
};
static_assert(sizeof(PrefMask) == 32U && std::is_trivially_copyable_v<PrefMask>,
              "PrefMask must remain 256-bit trivially copyable for PersistedDevicePrefs POD.");

inline constexpr PrefMask pref_key_bit(PrefKey k) noexcept {
  const uint8_t idx = static_cast<uint8_t>(k);
  PrefMask m{};
  m.words[idx >> 6U] = 1ULL << (idx & 63U);
  return m;
}

// Side-effect bitmask returned when device_prefs or local preferences mutate.
static constexpr uint32_t kPrefEffectNone              = 0U;
static constexpr uint32_t kPrefEffectWakeWordSync      = 1U << 0;
static constexpr uint32_t kPrefEffectWakeWordSens      = 1U << 1;
static constexpr uint32_t kPrefEffectBrightness        = 1U << 2;
static constexpr uint32_t kPrefEffectSleepTimer        = 1U << 3;
static constexpr uint32_t kPrefEffectScreensaverChange = 1U << 4;
static constexpr uint32_t kPrefEffectThemePreset       = 1U << 5;
static constexpr uint32_t kPrefEffectPowerPolicy       = 1U << 6;
static constexpr uint32_t kPrefEffectRedraw            = 1U << 7;
static constexpr uint32_t kPrefEffectNavPolicy         = 1U << 8;
static constexpr uint32_t kPrefEffectBedtime           = 1U << 9;
static constexpr uint32_t kPrefEffectWeatherSky        = 1U << 10;

enum class MusicAutoOpenMode : uint8_t {
  NowPlaying = 0,
  Lyrics = 1,
  Off = 2,
};

enum class SettingsAccessPolicy : uint8_t {
  Open = 0,
  RequirePin = 1,
  StudioOnly = 2,
};

enum class NotifyWakePolicy : uint8_t {
  Always = 0,
  WarningAndCritical = 1,
  CriticalOnly = 2,
  Never = 3,
};

enum class WallpaperScrim : uint8_t {
  Light = 0,
  Medium = 1,
  Dark = 2,
};

enum class CalendarDefaultTab : uint8_t {
  Overview = 0,
  Day = 1,
  Week = 2,
  Month = 3,
};

enum class MusicDefaultTab : uint8_t {
  NowPlaying = 0,
  Library = 1,
  Queue = 2,
};

enum class NavBarOverflowMode : uint8_t {
  Scrollable = 0,
  MoreMenu = 1,
};

struct PersistedAlarmPref {
  uint8_t hour = 7;
  uint8_t minute = 0;
  bool enabled = false;
  uint8_t recurrence = 1;  // 0 = Daily, 1 = Weekdays, 2 = Weekends, 3 = Once
};

struct PersistedDevicePrefs {
  // Protocol v1 sync tracking & NVS default-seeding state (serialized via versioned TLV tags)
  bool defaults_seeded = false;
  uint32_t prefs_seq = 0;
  PrefMask dirty_mask{};
  uint32_t custom_theme_rgb = 0x3898FFU;

  // Scheduled alarms (0..6 dynamic slots)
  PersistedAlarmPref alarms[kMaxAlarms] = {
      {7, 0, false, 1},
      {8, 30, false, 2},
      {8, 0, false, 0},
      {8, 0, false, 0},
      {8, 0, false, 0},
      {8, 0, false, 0},
  };
  uint8_t alarm_count = 2U;

  // Power, wake, display brightness & bedtime
  uint8_t wake_word_mode = kPrefDefaultWakeWordModeIdx;
  uint8_t tap_to_wake = kPrefDefaultTapToWakeIdx;
  uint8_t pickup_to_wake = kPrefDefaultPickupToWakeIdx;
  uint8_t battery_screen_timeout = kPrefDefaultBatteryScreenTimeoutIdx;
  uint8_t docked_idle_timeout = kPrefDefaultDockedIdleTimeoutIdx;
  uint8_t battery_hibernate_timeout = kPrefDefaultBatteryHibernateTimeoutIdx;
  uint8_t auto_brightness_mode = kPrefDefaultAutoBrightnessModeIdx;
  uint8_t manual_brightness = static_cast<uint8_t>(kPrefDefaultManualBrightness);
  uint8_t day_brightness = static_cast<uint8_t>(kPrefDefaultDayBrightness);
  uint8_t night_brightness = static_cast<uint8_t>(kPrefDefaultNightBrightness);
  uint8_t day_start_hour = static_cast<uint8_t>(kPrefDefaultDayStartHour);
  uint8_t night_start_hour = static_cast<uint8_t>(kPrefDefaultNightStartHour);
  bool bedtime_active = kPrefDefaultBedtimeActive;
  uint8_t bedtime_display = kPrefDefaultBedtimeDisplayIdx;
  uint8_t bedtime_brightness = static_cast<uint8_t>(kPrefDefaultBedtimeBrightness);
  bool bedtime_schedule = kPrefDefaultBedtimeSchedule;
  uint8_t bedtime_start_hour = static_cast<uint8_t>(kPrefDefaultBedtimeStartHour);
  uint8_t bedtime_end_hour = static_cast<uint8_t>(kPrefDefaultBedtimeEndHour);
  bool bedtime_mute_wake_word = kPrefDefaultBedtimeMuteWakeWord;

  // Screensaver
  uint8_t screensaver_mode = kPrefDefaultScreensaverModeIdx;
  uint8_t screensaver_style = kPrefDefaultScreensaverStyleIdx;
  uint8_t screensaver_brightness = static_cast<uint8_t>(kPrefDefaultScreensaverBrightness);
  uint8_t screensaver_clock_face = kPrefDefaultScreensaverClockFaceIdx;
  bool screensaver_photo_clock = kPrefDefaultScreensaverPhotoClock;
  uint8_t screensaver_camera_layout = kPrefDefaultScreensaverCameraLayoutIdx;
  bool screensaver_camera_clock = kPrefDefaultScreensaverCameraClock;

  // Theme, visuals & navigation
  uint8_t accent_color = kPrefDefaultAccentColorIdx;
  uint8_t glass_style = kPrefDefaultGlassStyleIdx;
  uint8_t wallpaper_scrim = kPrefDefaultWallpaperScrimIdx;
  uint8_t va_visual_profile = kPrefDefaultVaVisualProfileIdx;
  uint8_t start_screen = kPrefDefaultStartScreenIdx;
  uint8_t return_to_home_timeout = kPrefDefaultReturnToHomeTimeoutIdx;
  uint8_t nav_bar_overflow = kPrefDefaultNavBarOverflowIdx;

  // Home screen & weather
  bool home_screen_enabled = kPrefDefaultHomeScreenEnabled;
  bool home_show_date = kPrefDefaultHomeShowDate;
  bool home_show_time = kPrefDefaultHomeShowTime;
  bool home_show_weather = kPrefDefaultHomeShowWeather;
  bool home_show_battery = kPrefDefaultHomeShowBattery;
  uint8_t home_clock_tap_action = kPrefDefaultHomeClockTapActionIdx;
  uint8_t home_date_tap_action = kPrefDefaultHomeDateTapActionIdx;
  uint8_t home_weather_tap_action = kPrefDefaultHomeWeatherTapActionIdx;
  bool home_sun = kPrefDefaultHomeSun;
  bool home_moon = kPrefDefaultHomeMoon;
  bool wake_greeting = kPrefDefaultWakeGreeting;
  bool weather_background = kPrefDefaultWeatherBackground;
  bool weather_app_background = kPrefDefaultWeatherAppBackground;

  // Clock, world clocks & calendar
  uint8_t clock_face = kPrefDefaultClockFaceIdx;
  uint8_t time_format = kPrefDefaultTimeFormatIdx;
  bool show_clock_seconds = kPrefDefaultShowClockSeconds;
  bool clock_show_weather = kPrefDefaultClockShowWeather;
  bool clock_show_alarm = kPrefDefaultClockShowAlarm;
  bool show_utc_clock = kPrefDefaultShowUtcClock;
  uint8_t calendar_default_tab = kPrefDefaultCalendarDefaultTabIdx;
  uint8_t calendar_lookahead_days = kPrefDefaultCalendarLookaheadDaysIdx;
  uint8_t calendar_week_start = kPrefDefaultCalendarWeekStartIdx;

  // Music & media
  uint8_t music_default_tab = kPrefDefaultMusicDefaultTabIdx;
  uint8_t music_auto_open = kPrefDefaultMusicAutoOpenIdx;
  uint8_t album_art_style = kPrefDefaultAlbumArtStyleIdx;
  uint8_t music_overlay_style = kPrefDefaultMusicOverlayStyleIdx;
  uint8_t album_sort_order = kPrefDefaultAlbumSortOrderIdx;
  uint8_t artist_album_sort_order = kPrefDefaultArtistAlbumSortOrderIdx;
  uint8_t podcast_sort_order = kPrefDefaultPodcastSortOrderIdx;

  // Cameras & doorbell
  uint8_t camera_default_view = kPrefDefaultCameraDefaultViewIdx;
  uint8_t camera_carousel_interval = kPrefDefaultCameraCarouselIntervalIdx;
  uint8_t camera_framing = kPrefDefaultCameraFramingIdx;
  uint8_t camera_stream_mode = kPrefDefaultCameraStreamModeIdx;
  uint8_t camera_doorbell_popup = kPrefDefaultCameraDoorbellPopupIdx;
  uint8_t camera_hud_timeout = kPrefDefaultCameraHudTimeoutIdx;

  // Voice assistant, wake word & audio
  bool wake_screen_on_assist = kPrefDefaultWakeScreenOnAssist;
  uint8_t ww_sens_okay_nabu = kPrefDefaultWwSensOkayNabuIdx;
  uint8_t ww_sens_hey_jarvis = kPrefDefaultWwSensHeyJarvisIdx;
  uint8_t ww_sens_hey_mycroft = kPrefDefaultWwSensHeyMycroftIdx;
  uint8_t ww_cutoff_okay_nabu = static_cast<uint8_t>(kPrefDefaultWwCutoffOkayNabu);
  uint8_t ww_cutoff_hey_jarvis = static_cast<uint8_t>(kPrefDefaultWwCutoffHeyJarvis);
  uint8_t ww_cutoff_hey_mycroft = static_cast<uint8_t>(kPrefDefaultWwCutoffHeyMycroft);
  uint8_t alert_volume = static_cast<uint8_t>(kPrefDefaultAlertVolume);
  uint8_t volume_step_size = static_cast<uint8_t>(kPrefDefaultVolumeStepSize);
  uint8_t speaker_volume_pct = 60;         // 0..100 (%) local speaker boot restore level (0 = muted)
  bool game_sound_effects = kPrefDefaultGameSoundEffects;

  // Notifications, privacy & presence
  bool do_not_disturb = kPrefDefaultDoNotDisturb;
  bool dnd_allow_critical = kPrefDefaultDndAllowCritical;
  uint8_t notify_wake_policy = kPrefDefaultNotifyWakePolicyIdx;
  uint8_t settings_access_policy = kPrefDefaultSettingsAccessPolicyIdx;
  bool ble_beacon_enabled = false;         // Off until Latter pushes ble_beacon_enabled
  uint8_t ble_beacon_mode = kPrefDefaultBleBeaconModeIdx;

  // Fixed-width string buffers (sized directly from generated Protocol v1 wire limits)
  char local_clock_label[static_cast<size_t>(kLimitClockLabelMaxBytes) + 1U]{};
  char world_clocks_spec[kLimitWorldClocksSpecBufBytes]{};
  char tools_items[80]{};
  char games_items[64]{};

  // Zero-size constexpr typed preference accessors (preserves exact NVS POD layout)
  constexpr SettingsAccessPolicy settings_access_policy_enum() const noexcept {
    return static_cast<SettingsAccessPolicy>(
        (settings_access_policy < kPrefOptsSettingsAccessPolicy.size())
            ? settings_access_policy
            : kPrefDefaultSettingsAccessPolicyIdx);
  }
  constexpr NotifyWakePolicy notify_wake_policy_enum() const noexcept {
    return static_cast<NotifyWakePolicy>(
        (notify_wake_policy < kPrefOptsNotifyWakePolicy.size())
            ? notify_wake_policy
            : kPrefDefaultNotifyWakePolicyIdx);
  }
  constexpr WallpaperScrim wallpaper_scrim_enum() const noexcept {
    return static_cast<WallpaperScrim>(
        (wallpaper_scrim < kPrefOptsWallpaperScrim.size())
            ? wallpaper_scrim
            : kPrefDefaultWallpaperScrimIdx);
  }
  constexpr CalendarDefaultTab calendar_default_tab_enum() const noexcept {
    return static_cast<CalendarDefaultTab>(
        (calendar_default_tab < kPrefOptsCalendarDefaultTab.size())
            ? calendar_default_tab
            : kPrefDefaultCalendarDefaultTabIdx);
  }
  constexpr MusicDefaultTab music_default_tab_enum() const noexcept {
    return static_cast<MusicDefaultTab>(
        (music_default_tab < kPrefOptsMusicDefaultTab.size())
            ? music_default_tab
            : kPrefDefaultMusicDefaultTabIdx);
  }
  constexpr NavBarOverflowMode nav_bar_overflow_enum() const noexcept {
    return static_cast<NavBarOverflowMode>(
        (nav_bar_overflow < kPrefOptsNavBarOverflow.size())
            ? nav_bar_overflow
            : kPrefDefaultNavBarOverflowIdx);
  }
  constexpr ScreensaverCameraLayout screensaver_camera_layout_enum() const noexcept {
    return static_cast<ScreensaverCameraLayout>(
        (screensaver_camera_layout < kPrefOptsScreensaverCameraLayout.size())
            ? screensaver_camera_layout
            : kPrefDefaultScreensaverCameraLayoutIdx);
  }
  constexpr uint32_t camera_hud_timeout_ms() const noexcept {
    constexpr uint32_t kMs[4] = {3000U, 6000U, 10000U, 0U};
    static_assert(kPrefOptsCameraHudTimeout.size() == 4U);
    return kMs[(camera_hud_timeout < kPrefOptsCameraHudTimeout.size())
                   ? camera_hud_timeout
                   : kPrefDefaultCameraHudTimeoutIdx];
  }
  constexpr uint8_t screensaver_brightness_pct() const noexcept {
    if (screensaver_brightness == 0U) return 0U;
    return (screensaver_brightness <= 100U) ? screensaver_brightness : 100U;
  }
  constexpr bool is_24h() const noexcept { return time_format == 1U; }
  constexpr GlassStyle glass_style_enum() const noexcept {
    return static_cast<GlassStyle>((glass_style < kPrefOptsGlassStyle.size()) ? glass_style : kPrefDefaultGlassStyleIdx);
  }
  constexpr MusicAutoOpenMode music_auto_open_enum() const noexcept {
    return static_cast<MusicAutoOpenMode>((music_auto_open < kPrefOptsMusicAutoOpen.size()) ? music_auto_open : kPrefDefaultMusicAutoOpenIdx);
  }
  constexpr WakeWordMode wake_word_mode_enum() const noexcept {
    return static_cast<WakeWordMode>((wake_word_mode < kPrefOptsWakeWordMode.size()) ? wake_word_mode : kPrefDefaultWakeWordModeIdx);
  }
  constexpr ScreensaverStyle screensaver_style_enum() const noexcept {
    return static_cast<ScreensaverStyle>((screensaver_style < kPrefOptsScreensaverStyle.size()) ? screensaver_style : kPrefDefaultScreensaverStyleIdx);
  }
  constexpr AutoBrightnessMode auto_brightness_enum() const noexcept {
    return static_cast<AutoBrightnessMode>((auto_brightness_mode < kPrefOptsAutoBrightnessMode.size()) ? auto_brightness_mode : kPrefDefaultAutoBrightnessModeIdx);
  }
  constexpr VaVisualStyle va_style() const noexcept {
    return static_cast<VaVisualStyle>((va_visual_profile < kPrefOptsVaVisualProfile.size()) ? va_visual_profile : kPrefDefaultVaVisualProfileIdx);
  }
  constexpr uint32_t battery_screen_timeout_ms() const noexcept {
    constexpr uint32_t kMs[6] = {10000U, 15000U, 30000U, 60000U, 120000U, 0U};
    static_assert(kPrefOptsBatteryScreenTimeout.size() == 6U);
    return kMs[(battery_screen_timeout < kPrefOptsBatteryScreenTimeout.size())
                   ? battery_screen_timeout
                   : kPrefDefaultBatteryScreenTimeoutIdx];
  }
  constexpr uint32_t docked_idle_timeout_ms() const noexcept {
    constexpr uint32_t kMs[7] = {10000U, 15000U, 30000U, 60000U, 120000U, 300000U, 0U};
    static_assert(kPrefOptsDockedIdleTimeout.size() == 7U);
    return kMs[(docked_idle_timeout < kPrefOptsDockedIdleTimeout.size())
                   ? docked_idle_timeout
                   : kPrefDefaultDockedIdleTimeoutIdx];
  }
  constexpr uint32_t battery_hibernate_timeout_ms() const noexcept {
    constexpr uint32_t kMs[5] = {300000U, 600000U, 900000U, 1800000U, 0U};
    static_assert(kPrefOptsBatteryHibernateTimeout.size() == 5U);
    return kMs[(battery_hibernate_timeout < kPrefOptsBatteryHibernateTimeout.size())
                   ? battery_hibernate_timeout
                   : kPrefDefaultBatteryHibernateTimeoutIdx];
  }
  constexpr uint8_t manual_brightness_pct() const noexcept {
    return (manual_brightness >= static_cast<uint8_t>(kPrefMinManualBrightness) &&
            manual_brightness <= static_cast<uint8_t>(kPrefMaxManualBrightness))
               ? manual_brightness
               : static_cast<uint8_t>(kPrefDefaultManualBrightness);
  }
  constexpr uint8_t day_brightness_pct() const noexcept {
    return (day_brightness >= static_cast<uint8_t>(kPrefMinDayBrightness) &&
            day_brightness <= static_cast<uint8_t>(kPrefMaxDayBrightness))
               ? day_brightness
               : static_cast<uint8_t>(kPrefDefaultDayBrightness);
  }
  constexpr uint8_t night_brightness_pct() const noexcept {
    return (night_brightness >= static_cast<uint8_t>(kPrefMinNightBrightness) &&
            night_brightness <= static_cast<uint8_t>(kPrefMaxNightBrightness))
               ? night_brightness
               : static_cast<uint8_t>(kPrefDefaultNightBrightness);
  }
  constexpr uint8_t bedtime_brightness_pct() const noexcept {
    return (bedtime_brightness >= static_cast<uint8_t>(kPrefMinBedtimeBrightness) &&
            bedtime_brightness <= static_cast<uint8_t>(kPrefMaxBedtimeBrightness))
               ? bedtime_brightness
               : static_cast<uint8_t>(kPrefDefaultBedtimeBrightness);
  }
  constexpr uint32_t return_to_home_ms() const noexcept {
    constexpr uint32_t kMs[7] = {15000U, 30000U, 60000U, 120000U, 300000U, 600000U, 0U};
    static_assert(kPrefOptsReturnToHomeTimeout.size() == 7U);
    return kMs[(return_to_home_timeout < kPrefOptsReturnToHomeTimeout.size())
                   ? return_to_home_timeout
                   : kPrefDefaultReturnToHomeTimeoutIdx];
  }
  constexpr uint32_t camera_carousel_interval_ms() const noexcept {
    constexpr uint32_t kMs[4] = {10000U, 15000U, 30000U, 60000U};
    static_assert(kPrefOptsCameraCarouselInterval.size() == 4U);
    return kMs[(camera_carousel_interval < kPrefOptsCameraCarouselInterval.size())
                   ? camera_carousel_interval
                   : kPrefDefaultCameraCarouselIntervalIdx];
  }
  constexpr uint8_t calendar_lookahead_days_val() const noexcept {
    constexpr uint8_t kDays[4] = {7U, 14U, 30U, 60U};
    static_assert(kPrefOptsCalendarLookaheadDays.size() == 4U);
    return kDays[(calendar_lookahead_days < kPrefOptsCalendarLookaheadDays.size())
                     ? calendar_lookahead_days
                     : kPrefDefaultCalendarLookaheadDaysIdx];
  }
};

static_assert(std::is_standard_layout_v<PersistedDevicePrefs>,
              "PersistedDevicePrefs must remain standard-layout for generated offsetof() TLV codec.");
static_assert(sizeof(PersistedDevicePrefs::local_clock_label) >=
                  static_cast<size_t>(kLimitClockLabelMaxBytes) + 1U,
              "PersistedDevicePrefs::local_clock_label must fit kLimitClockLabelMaxBytes + NUL");
static_assert(sizeof(PersistedDevicePrefs::world_clocks_spec) >= kLimitWorldClocksSpecMinBytes,
              "PersistedDevicePrefs::world_clocks_spec must fit all configured World Clocks without truncation");
static_assert(std::char_traits<char>::length(kDefaultToolsItems) < sizeof(PersistedDevicePrefs::tools_items),
              "PersistedDevicePrefs::tools_items must fit kDefaultToolsItems.");
static_assert(std::char_traits<char>::length(kDefaultGamesItems) < sizeof(PersistedDevicePrefs::games_items),
              "PersistedDevicePrefs::games_items must fit kDefaultGamesItems.");

struct DevicePrefsState {
  uint32_t epoch = 0;
  uint32_t rev = 0;
  uint32_t last_effects = 0;
  uint8_t weather_sim_condition = kPrefDefaultWeatherSimConditionIdx;  // Volatile; resets to "live" on boot
  bool loaded = false;
  bool nvs_save_pending = false;
  uint32_t nvs_dirty_since_ms = 0;
  uint32_t local_edit_seq = 0;
  std::array<uint32_t, static_cast<size_t>(PrefKey::COUNT)> key_edit_seq{};
};

extern constinit DevicePrefsState g_device_prefs_state;
extern constinit PersistedDevicePrefs g_persisted_prefs;

inline DevicePrefsState &device_prefs_state() noexcept {
  return g_device_prefs_state;
}

inline PersistedDevicePrefs &persisted_prefs() noexcept {
  return g_persisted_prefs;
}

inline constexpr uint8_t kStartScreenTimeAppIdx =
    static_cast<uint8_t>(find_pref_option_index(std::span<const std::string_view>{kPrefOptsStartScreen}, "time_app"));
static_assert(kStartScreenTimeAppIdx == 2U, "Start screen time_app option index mismatch");

template <size_t N>
inline constexpr const char *pref_opt_cstr(const std::array<std::string_view, N> &opts,
                                           size_t idx, size_t fallback = 0U) noexcept {
  const std::string_view sv = pref_option_at_clamped(std::span<const std::string_view>{opts}, idx, fallback);
  return sv.empty() ? "" : sv.data();
}

inline const char *pref_wake_word_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsWakeWordMode, p.wake_word_mode, kPrefDefaultWakeWordModeIdx); }
inline const char *pref_tap_to_wake_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsTapToWake, p.tap_to_wake, kPrefDefaultTapToWakeIdx); }
inline const char *pref_pickup_to_wake_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsPickupToWake, p.pickup_to_wake, kPrefDefaultPickupToWakeIdx); }
inline const char *pref_battery_screen_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBatteryScreenTimeout, p.battery_screen_timeout, kPrefDefaultBatteryScreenTimeoutIdx); }
inline const char *pref_docked_idle_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsDockedIdleTimeout, p.docked_idle_timeout, kPrefDefaultDockedIdleTimeoutIdx); }
inline const char *pref_battery_hibernate_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBatteryHibernateTimeout, p.battery_hibernate_timeout, kPrefDefaultBatteryHibernateTimeoutIdx); }
inline const char *pref_screensaver_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverMode, p.screensaver_mode, kPrefDefaultScreensaverModeIdx); }
inline const char *pref_screensaver_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverStyle, p.screensaver_style, kPrefDefaultScreensaverStyleIdx); }
inline const char *pref_screensaver_clock_face_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverClockFace, p.screensaver_clock_face, kPrefDefaultScreensaverClockFaceIdx); }
inline const char *pref_bedtime_display_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBedtimeDisplay, p.bedtime_display, kPrefDefaultBedtimeDisplayIdx); }
inline const char *pref_glass_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsGlassStyle, p.glass_style, kPrefDefaultGlassStyleIdx); }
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

inline const char *pref_auto_brightness_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAutoBrightnessMode, p.auto_brightness_mode, kPrefDefaultAutoBrightnessModeIdx); }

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
inline const char *pref_accent_color_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAccentColor, p.accent_color, kPrefDefaultAccentColorIdx); }
inline const char *pref_va_visual_profile_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsVaVisualProfile, p.va_visual_profile, kPrefDefaultVaVisualProfileIdx); }
inline const char *pref_start_screen_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsStartScreen, p.start_screen, kPrefDefaultStartScreenIdx); }
inline const char *pref_return_to_home_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsReturnToHomeTimeout, p.return_to_home_timeout, kPrefDefaultReturnToHomeTimeoutIdx); }
inline constexpr uint32_t return_to_home_timeout_ms(const PersistedDevicePrefs &p = persisted_prefs()) noexcept {
  return p.return_to_home_ms();
}
inline const char *pref_clock_face_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsClockFace, p.clock_face, kPrefDefaultClockFaceIdx); }
inline const char *pref_time_format_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsTimeFormat, p.time_format, kPrefDefaultTimeFormatIdx); }
inline const char *pref_home_clock_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeClockTapAction, p.home_clock_tap_action, kPrefDefaultHomeClockTapActionIdx); }
inline const char *pref_home_date_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeDateTapAction, p.home_date_tap_action, kPrefDefaultHomeDateTapActionIdx); }
inline const char *pref_home_weather_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeWeatherTapAction, p.home_weather_tap_action, kPrefDefaultHomeWeatherTapActionIdx); }
inline const char *pref_album_art_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAlbumArtStyle, p.album_art_style, kPrefDefaultAlbumArtStyleIdx); }
inline const char *pref_music_overlay_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsMusicOverlayStyle, p.music_overlay_style, kPrefDefaultMusicOverlayStyleIdx); }
inline const char *pref_music_auto_open_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsMusicAutoOpen, p.music_auto_open, kPrefDefaultMusicAutoOpenIdx); }
inline const char *pref_album_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAlbumSortOrder, p.album_sort_order, kPrefDefaultAlbumSortOrderIdx); }
inline const char *pref_artist_album_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsArtistAlbumSortOrder, p.artist_album_sort_order, kPrefDefaultArtistAlbumSortOrderIdx); }
inline const char *pref_podcast_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsPodcastSortOrder, p.podcast_sort_order, kPrefDefaultPodcastSortOrderIdx); }
inline const char *pref_ww_sens_cstr(uint8_t idx) { return pref_opt_cstr(kPrefOptsWwSensOkayNabu, idx, kPrefDefaultWwSensOkayNabuIdx); }
inline const char *pref_ble_beacon_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBleBeaconMode, p.ble_beacon_mode, kPrefDefaultBleBeaconModeIdx); }
inline const char *pref_weather_sim_cstr(const DevicePrefsState &st = device_prefs_state()) { return pref_opt_cstr(kPrefOptsWeatherSimCondition, st.weather_sim_condition, kPrefDefaultWeatherSimConditionIdx); }
inline const char *pref_nav_bar_overflow_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsNavBarOverflow, p.nav_bar_overflow, kPrefDefaultNavBarOverflowIdx); }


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
