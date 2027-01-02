#pragma once
// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include "state/state_common.h"

namespace latter_core {

static constexpr uint32_t kNvsPrefsTlvMagic = 0x4C505456U;  // "LPTV"
static constexpr uint16_t kNvsPrefsTlvFormatVersion = 2U;
static constexpr size_t kNvsPrefsMaxBlobBytes = 2048U;

static_assert(static_cast<uint8_t>(PrefKey::COUNT) < 256U,
              "PrefKey::COUNT must remain < 256 to fit in 256-bit PrefMask.");

struct PrefMask {
  uint64_t words[4]{0ULL, 0ULL, 0ULL, 0ULL};

  constexpr PrefMask() noexcept = default;
  constexpr PrefMask(uint64_t w0, uint64_t w1 = 0ULL, uint64_t w2 = 0ULL, uint64_t w3 = 0ULL) noexcept
      : words{w0, w1, w2, w3} {}

  constexpr bool empty() const noexcept { return (words[0] | words[1] | words[2] | words[3]) == 0ULL; }
  constexpr bool any() const noexcept { return !empty(); }
  constexpr void clear() noexcept { words[0] = words[1] = words[2] = words[3] = 0ULL; }

  constexpr PrefMask operator|(const PrefMask &o) const noexcept {
    return {words[0] | o.words[0], words[1] | o.words[1], words[2] | o.words[2], words[3] | o.words[3]};
  }
  constexpr PrefMask operator&(const PrefMask &o) const noexcept {
    return {words[0] & o.words[0], words[1] & o.words[1], words[2] & o.words[2], words[3] & o.words[3]};
  }
  constexpr PrefMask operator~() const noexcept { return {~words[0], ~words[1], ~words[2], ~words[3]}; }
  constexpr PrefMask &operator|=(const PrefMask &o) noexcept {
    words[0] |= o.words[0]; words[1] |= o.words[1]; words[2] |= o.words[2]; words[3] |= o.words[3];
    return *this;
  }
  constexpr PrefMask &operator&=(const PrefMask &o) noexcept {
    words[0] &= o.words[0]; words[1] &= o.words[1]; words[2] &= o.words[2]; words[3] &= o.words[3];
    return *this;
  }
  constexpr bool operator==(const PrefMask &o) const noexcept = default;
  constexpr bool operator!=(const PrefMask &o) const noexcept = default;
  constexpr bool operator==(uint64_t v) const noexcept {
    return words[0] == v && words[1] == 0ULL && words[2] == 0ULL && words[3] == 0ULL;
  }
  constexpr bool operator!=(uint64_t v) const noexcept { return !(*this == v); }
  constexpr PrefMask &operator=(uint64_t v) noexcept {
    words[0] = v; words[1] = 0ULL; words[2] = 0ULL; words[3] = 0ULL;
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
  bool defaults_seeded = false;
  uint32_t prefs_seq = 0;
  PrefMask dirty_mask{};
  uint32_t custom_theme_rgb = 0x3898FFU;
  PersistedAlarmPref alarms[static_cast<uint8_t>(kLimitAlarmsMax)] = {
      {7, 0, false, 1},
      {8, 30, false, 2},
      {8, 0, false, 0},
      {8, 0, false, 0},
      {8, 0, false, 0},
      {8, 0, false, 0},
  };
  uint8_t alarm_count = 2U;
  uint8_t speaker_volume_pct = 60;
  uint8_t wake_word_mode = kPrefDefaultWakeWordModeIdx;
  uint8_t tap_to_wake = kPrefDefaultTapToWakeIdx;
  uint8_t pickup_to_wake = kPrefDefaultPickupToWakeIdx;
  uint8_t battery_screen_timeout = kPrefDefaultBatteryScreenTimeoutIdx;
  uint8_t docked_screen_timeout = kPrefDefaultDockedScreenTimeoutIdx;
  uint8_t battery_hibernate_timeout = kPrefDefaultBatteryHibernateTimeoutIdx;
  uint8_t screensaver_mode = kPrefDefaultScreensaverModeIdx;
  uint8_t screensaver_timeout = kPrefDefaultScreensaverTimeoutIdx;
  uint8_t screensaver_style = kPrefDefaultScreensaverStyleIdx;
  uint8_t auto_brightness_mode = kPrefDefaultAutoBrightnessModeIdx;
  uint8_t manual_brightness = static_cast<uint8_t>(kPrefDefaultManualBrightness);
  uint8_t day_brightness = static_cast<uint8_t>(kPrefDefaultDayBrightness);
  uint8_t night_brightness = static_cast<uint8_t>(kPrefDefaultNightBrightness);
  uint8_t day_start_hour = static_cast<uint8_t>(kPrefDefaultDayStartHour);
  uint8_t night_start_hour = static_cast<uint8_t>(kPrefDefaultNightStartHour);
  uint8_t accent_color = kPrefDefaultAccentColorIdx;
  uint8_t va_visual_profile = kPrefDefaultVaVisualProfileIdx;
  uint8_t start_screen = kPrefDefaultStartScreenIdx;
  uint8_t clock_face = kPrefDefaultClockFaceIdx;
  uint8_t time_format = kPrefDefaultTimeFormatIdx;
  bool weather_background = kPrefDefaultWeatherBackground;
  bool home_sun = kPrefDefaultHomeSun;
  bool home_moon = kPrefDefaultHomeMoon;
  bool wake_greeting = kPrefDefaultWakeGreeting;
  uint8_t album_art_style = kPrefDefaultAlbumArtStyleIdx;
  uint8_t music_overlay_style = kPrefDefaultMusicOverlayStyleIdx;
  uint8_t album_sort_order = kPrefDefaultAlbumSortOrderIdx;
  uint8_t artist_album_sort_order = kPrefDefaultArtistAlbumSortOrderIdx;
  uint8_t podcast_sort_order = kPrefDefaultPodcastSortOrderIdx;
  uint8_t ww_sens_okay_nabu = kPrefDefaultWwSensOkayNabuIdx;
  uint8_t ww_sens_hey_jarvis = kPrefDefaultWwSensHeyJarvisIdx;
  uint8_t ww_sens_hey_mycroft = kPrefDefaultWwSensHeyMycroftIdx;
  bool wake_screen_on_assist = kPrefDefaultWakeScreenOnAssist;
  uint8_t alert_volume = static_cast<uint8_t>(kPrefDefaultAlertVolume);
  uint8_t volume_step_size = static_cast<uint8_t>(kPrefDefaultVolumeStepSize);
  bool game_sound_effects = kPrefDefaultGameSoundEffects;
  bool ble_beacon_enabled = false;
  uint8_t ble_beacon_mode = kPrefDefaultBleBeaconModeIdx;
  bool home_screen_enabled = kPrefDefaultHomeScreenEnabled;
  uint8_t return_to_home_timeout = kPrefDefaultReturnToHomeTimeoutIdx;
  uint8_t home_clock_tap_action = kPrefDefaultHomeClockTapActionIdx;
  bool show_utc_clock = kPrefDefaultShowUtcClock;
  uint8_t home_date_tap_action = kPrefDefaultHomeDateTapActionIdx;
  uint8_t calendar_lookahead_days = kPrefDefaultCalendarLookaheadDaysIdx;
  uint8_t calendar_week_start = kPrefDefaultCalendarWeekStartIdx;
  bool bedtime_active = kPrefDefaultBedtimeActive;
  uint8_t bedtime_display = kPrefDefaultBedtimeDisplayIdx;
  bool bedtime_schedule = kPrefDefaultBedtimeSchedule;
  uint8_t bedtime_start_hour = static_cast<uint8_t>(kPrefDefaultBedtimeStartHour);
  uint8_t bedtime_end_hour = static_cast<uint8_t>(kPrefDefaultBedtimeEndHour);
  uint8_t bedtime_brightness = static_cast<uint8_t>(kPrefDefaultBedtimeBrightness);
  uint8_t camera_default_view = kPrefDefaultCameraDefaultViewIdx;
  uint8_t camera_carousel_interval = kPrefDefaultCameraCarouselIntervalIdx;
  uint8_t camera_framing = kPrefDefaultCameraFramingIdx;
  uint8_t camera_stream_mode = kPrefDefaultCameraStreamModeIdx;
  uint8_t camera_doorbell_popup = kPrefDefaultCameraDoorbellPopupIdx;
  bool screensaver_photo_clock = kPrefDefaultScreensaverPhotoClock;
  bool weather_app_background = kPrefDefaultWeatherAppBackground;
  bool do_not_disturb = kPrefDefaultDoNotDisturb;
  uint8_t music_auto_open = kPrefDefaultMusicAutoOpenIdx;
  uint8_t glass_style = kPrefDefaultGlassStyleIdx;
  bool home_show_date = kPrefDefaultHomeShowDate;
  bool home_show_time = kPrefDefaultHomeShowTime;
  bool home_show_weather = kPrefDefaultHomeShowWeather;
  uint8_t home_weather_tap_action = kPrefDefaultHomeWeatherTapActionIdx;
  bool home_show_battery = kPrefDefaultHomeShowBattery;
  uint8_t settings_access_policy = kPrefDefaultSettingsAccessPolicyIdx;
  bool bedtime_mute_wake_word = kPrefDefaultBedtimeMuteWakeWord;
  uint8_t notify_wake_policy = kPrefDefaultNotifyWakePolicyIdx;
  bool dnd_allow_critical = kPrefDefaultDndAllowCritical;
  uint8_t screensaver_brightness = static_cast<uint8_t>(kPrefDefaultScreensaverBrightness);
  uint8_t wallpaper_scrim = kPrefDefaultWallpaperScrimIdx;
  uint8_t calendar_default_tab = kPrefDefaultCalendarDefaultTabIdx;
  uint8_t music_default_tab = kPrefDefaultMusicDefaultTabIdx;
  uint8_t camera_hud_timeout = kPrefDefaultCameraHudTimeoutIdx;
  bool show_clock_seconds = kPrefDefaultShowClockSeconds;
  uint8_t ww_cutoff_okay_nabu = static_cast<uint8_t>(kPrefDefaultWwCutoffOkayNabu);
  uint8_t ww_cutoff_hey_jarvis = static_cast<uint8_t>(kPrefDefaultWwCutoffHeyJarvis);
  uint8_t ww_cutoff_hey_mycroft = static_cast<uint8_t>(kPrefDefaultWwCutoffHeyMycroft);
  uint8_t screensaver_clock_face = kPrefDefaultScreensaverClockFaceIdx;
  bool clock_show_weather = kPrefDefaultClockShowWeather;
  bool clock_show_alarm = kPrefDefaultClockShowAlarm;
  uint8_t nav_bar_overflow = kPrefDefaultNavBarOverflowIdx;
  uint8_t screensaver_camera_layout = kPrefDefaultScreensaverCameraLayoutIdx;
  bool screensaver_camera_clock = kPrefDefaultScreensaverCameraClock;
  char local_clock_label[static_cast<size_t>(kLimitClockLabelMaxBytes) + 1U]{};
  char world_clocks_spec[kLimitWorldClocksSpecBufBytes]{};
  char tools_items[80]{};
  char games_items[64]{};

  constexpr MusicAutoOpenMode music_auto_open_enum() const noexcept {
    return static_cast<MusicAutoOpenMode>((music_auto_open < kPrefOptsMusicAutoOpen.size()) ? music_auto_open : kPrefDefaultMusicAutoOpenIdx);
  }
  constexpr SettingsAccessPolicy settings_access_policy_enum() const noexcept {
    return static_cast<SettingsAccessPolicy>((settings_access_policy < kPrefOptsSettingsAccessPolicy.size()) ? settings_access_policy : kPrefDefaultSettingsAccessPolicyIdx);
  }
  constexpr NotifyWakePolicy notify_wake_policy_enum() const noexcept {
    return static_cast<NotifyWakePolicy>((notify_wake_policy < kPrefOptsNotifyWakePolicy.size()) ? notify_wake_policy : kPrefDefaultNotifyWakePolicyIdx);
  }
  constexpr WallpaperScrim wallpaper_scrim_enum() const noexcept {
    return static_cast<WallpaperScrim>((wallpaper_scrim < kPrefOptsWallpaperScrim.size()) ? wallpaper_scrim : kPrefDefaultWallpaperScrimIdx);
  }
  constexpr CalendarDefaultTab calendar_default_tab_enum() const noexcept {
    return static_cast<CalendarDefaultTab>((calendar_default_tab < kPrefOptsCalendarDefaultTab.size()) ? calendar_default_tab : kPrefDefaultCalendarDefaultTabIdx);
  }
  constexpr MusicDefaultTab music_default_tab_enum() const noexcept {
    return static_cast<MusicDefaultTab>((music_default_tab < kPrefOptsMusicDefaultTab.size()) ? music_default_tab : kPrefDefaultMusicDefaultTabIdx);
  }
  constexpr NavBarOverflowMode nav_bar_overflow_enum() const noexcept {
    return static_cast<NavBarOverflowMode>((nav_bar_overflow < kPrefOptsNavBarOverflow.size()) ? nav_bar_overflow : kPrefDefaultNavBarOverflowIdx);
  }
  constexpr ScreensaverCameraLayout screensaver_camera_layout_enum() const noexcept {
    return static_cast<ScreensaverCameraLayout>((screensaver_camera_layout < kPrefOptsScreensaverCameraLayout.size()) ? screensaver_camera_layout : kPrefDefaultScreensaverCameraLayoutIdx);
  }
  constexpr GlassStyle glass_style_enum() const noexcept {
    return static_cast<GlassStyle>((glass_style < kPrefOptsGlassStyle.size()) ? glass_style : kPrefDefaultGlassStyleIdx);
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
  constexpr uint32_t camera_hud_timeout_ms() const noexcept {
    constexpr uint32_t kMs[4] = {3000U, 6000U, 10000U, 0U};
    return kMs[(camera_hud_timeout < kPrefOptsCameraHudTimeout.size()) ? camera_hud_timeout : kPrefDefaultCameraHudTimeoutIdx];
  }
  constexpr uint32_t battery_screen_timeout_ms() const noexcept {
    constexpr uint32_t kMs[6] = {10000U, 15000U, 30000U, 60000U, 120000U, 0U};
    return kMs[(battery_screen_timeout < kPrefOptsBatteryScreenTimeout.size()) ? battery_screen_timeout : kPrefDefaultBatteryScreenTimeoutIdx];
  }
  constexpr uint32_t docked_screen_timeout_ms() const noexcept {
    constexpr uint32_t kMs[8] = {30000U, 60000U, 120000U, 300000U, 600000U, 900000U, 1800000U, 0U};
    return kMs[(docked_screen_timeout < kPrefOptsDockedScreenTimeout.size()) ? docked_screen_timeout : kPrefDefaultDockedScreenTimeoutIdx];
  }
  constexpr uint32_t screensaver_timeout_ms() const noexcept {
    constexpr uint32_t kMs[8] = {10000U, 15000U, 30000U, 60000U, 120000U, 300000U, 600000U, 900000U};
    return kMs[(screensaver_timeout < kPrefOptsScreensaverTimeout.size()) ? screensaver_timeout : kPrefDefaultScreensaverTimeoutIdx];
  }
  constexpr uint32_t battery_hibernate_timeout_ms() const noexcept {
    constexpr uint32_t kMs[5] = {300000U, 600000U, 900000U, 1800000U, 0U};
    return kMs[(battery_hibernate_timeout < kPrefOptsBatteryHibernateTimeout.size()) ? battery_hibernate_timeout : kPrefDefaultBatteryHibernateTimeoutIdx];
  }
  constexpr uint32_t return_to_home_ms() const noexcept {
    constexpr uint32_t kMs[7] = {15000U, 30000U, 60000U, 120000U, 300000U, 600000U, 0U};
    return kMs[(return_to_home_timeout < kPrefOptsReturnToHomeTimeout.size()) ? return_to_home_timeout : kPrefDefaultReturnToHomeTimeoutIdx];
  }
  constexpr uint32_t camera_carousel_interval_ms() const noexcept {
    constexpr uint32_t kMs[4] = {10000U, 15000U, 30000U, 60000U};
    return kMs[(camera_carousel_interval < kPrefOptsCameraCarouselInterval.size()) ? camera_carousel_interval : kPrefDefaultCameraCarouselIntervalIdx];
  }
  constexpr uint8_t manual_brightness_pct() const noexcept {
    return (manual_brightness >= static_cast<uint8_t>(kPrefMinManualBrightness) && manual_brightness <= static_cast<uint8_t>(kPrefMaxManualBrightness))
               ? manual_brightness
               : static_cast<uint8_t>(kPrefDefaultManualBrightness);
  }
  constexpr uint8_t day_brightness_pct() const noexcept {
    return (day_brightness >= static_cast<uint8_t>(kPrefMinDayBrightness) && day_brightness <= static_cast<uint8_t>(kPrefMaxDayBrightness))
               ? day_brightness
               : static_cast<uint8_t>(kPrefDefaultDayBrightness);
  }
  constexpr uint8_t night_brightness_pct() const noexcept {
    return (night_brightness >= static_cast<uint8_t>(kPrefMinNightBrightness) && night_brightness <= static_cast<uint8_t>(kPrefMaxNightBrightness))
               ? night_brightness
               : static_cast<uint8_t>(kPrefDefaultNightBrightness);
  }
  constexpr uint8_t bedtime_brightness_pct() const noexcept {
    return (bedtime_brightness >= static_cast<uint8_t>(kPrefMinBedtimeBrightness) && bedtime_brightness <= static_cast<uint8_t>(kPrefMaxBedtimeBrightness))
               ? bedtime_brightness
               : static_cast<uint8_t>(kPrefDefaultBedtimeBrightness);
  }
  constexpr uint8_t screensaver_brightness_pct() const noexcept {
    return (screensaver_brightness == 0U) ? 0U : ((screensaver_brightness <= 100U) ? screensaver_brightness : 100U);
  }
  constexpr bool is_24h() const noexcept { return time_format == 1U; }
  constexpr uint8_t calendar_lookahead_days_val() const noexcept {
    constexpr uint8_t kDays[4] = {7U, 14U, 30U, 60U};
    return kDays[(calendar_lookahead_days < kPrefOptsCalendarLookaheadDays.size())
                     ? calendar_lookahead_days
                     : kPrefDefaultCalendarLookaheadDaysIdx];
  }
};

struct DevicePrefsState {
  uint32_t epoch = 0;
  uint32_t rev = 0;
  uint32_t last_effects = 0;
  uint8_t weather_sim_condition = kPrefDefaultWeatherSimConditionIdx;
  bool loaded = false;
  bool nvs_save_pending = false;
  uint32_t nvs_dirty_since_ms = 0;
  uint32_t local_edit_seq = 0;
  std::array<uint32_t, static_cast<size_t>(PrefKey::COUNT)> key_edit_seq{};
};

extern constinit DevicePrefsState g_device_prefs_state;
extern constinit PersistedDevicePrefs g_persisted_prefs;

inline DevicePrefsState &device_prefs_state() noexcept { return g_device_prefs_state; }
inline PersistedDevicePrefs &persisted_prefs() noexcept { return g_persisted_prefs; }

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
inline const char *pref_docked_screen_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsDockedScreenTimeout, p.docked_screen_timeout, kPrefDefaultDockedScreenTimeoutIdx); }
inline const char *pref_battery_hibernate_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBatteryHibernateTimeout, p.battery_hibernate_timeout, kPrefDefaultBatteryHibernateTimeoutIdx); }
inline const char *pref_screensaver_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverMode, p.screensaver_mode, kPrefDefaultScreensaverModeIdx); }
inline const char *pref_screensaver_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverTimeout, p.screensaver_timeout, kPrefDefaultScreensaverTimeoutIdx); }
inline const char *pref_screensaver_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverStyle, p.screensaver_style, kPrefDefaultScreensaverStyleIdx); }
inline const char *pref_auto_brightness_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAutoBrightnessMode, p.auto_brightness_mode, kPrefDefaultAutoBrightnessModeIdx); }
inline const char *pref_accent_color_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAccentColor, p.accent_color, kPrefDefaultAccentColorIdx); }
inline const char *pref_va_visual_profile_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsVaVisualProfile, p.va_visual_profile, kPrefDefaultVaVisualProfileIdx); }
inline const char *pref_start_screen_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsStartScreen, p.start_screen, kPrefDefaultStartScreenIdx); }
inline const char *pref_clock_face_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsClockFace, p.clock_face, kPrefDefaultClockFaceIdx); }
inline const char *pref_time_format_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsTimeFormat, p.time_format, kPrefDefaultTimeFormatIdx); }
inline const char *pref_album_art_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAlbumArtStyle, p.album_art_style, kPrefDefaultAlbumArtStyleIdx); }
inline const char *pref_music_overlay_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsMusicOverlayStyle, p.music_overlay_style, kPrefDefaultMusicOverlayStyleIdx); }
inline const char *pref_album_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsAlbumSortOrder, p.album_sort_order, kPrefDefaultAlbumSortOrderIdx); }
inline const char *pref_artist_album_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsArtistAlbumSortOrder, p.artist_album_sort_order, kPrefDefaultArtistAlbumSortOrderIdx); }
inline const char *pref_podcast_sort_order_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsPodcastSortOrder, p.podcast_sort_order, kPrefDefaultPodcastSortOrderIdx); }
inline const char *pref_ww_sens_okay_nabu_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsWwSensOkayNabu, p.ww_sens_okay_nabu, kPrefDefaultWwSensOkayNabuIdx); }
inline const char *pref_ww_sens_hey_jarvis_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsWwSensHeyJarvis, p.ww_sens_hey_jarvis, kPrefDefaultWwSensHeyJarvisIdx); }
inline const char *pref_ww_sens_hey_mycroft_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsWwSensHeyMycroft, p.ww_sens_hey_mycroft, kPrefDefaultWwSensHeyMycroftIdx); }
inline const char *pref_ble_beacon_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBleBeaconMode, p.ble_beacon_mode, kPrefDefaultBleBeaconModeIdx); }
inline const char *pref_return_to_home_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsReturnToHomeTimeout, p.return_to_home_timeout, kPrefDefaultReturnToHomeTimeoutIdx); }
inline const char *pref_home_clock_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeClockTapAction, p.home_clock_tap_action, kPrefDefaultHomeClockTapActionIdx); }
inline const char *pref_home_date_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeDateTapAction, p.home_date_tap_action, kPrefDefaultHomeDateTapActionIdx); }
inline const char *pref_calendar_lookahead_days_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCalendarLookaheadDays, p.calendar_lookahead_days, kPrefDefaultCalendarLookaheadDaysIdx); }
inline const char *pref_calendar_week_start_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCalendarWeekStart, p.calendar_week_start, kPrefDefaultCalendarWeekStartIdx); }
inline const char *pref_bedtime_display_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsBedtimeDisplay, p.bedtime_display, kPrefDefaultBedtimeDisplayIdx); }
inline const char *pref_camera_default_view_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraDefaultView, p.camera_default_view, kPrefDefaultCameraDefaultViewIdx); }
inline const char *pref_camera_carousel_interval_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraCarouselInterval, p.camera_carousel_interval, kPrefDefaultCameraCarouselIntervalIdx); }
inline const char *pref_camera_framing_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraFraming, p.camera_framing, kPrefDefaultCameraFramingIdx); }
inline const char *pref_camera_stream_mode_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraStreamMode, p.camera_stream_mode, kPrefDefaultCameraStreamModeIdx); }
inline const char *pref_camera_doorbell_popup_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraDoorbellPopup, p.camera_doorbell_popup, kPrefDefaultCameraDoorbellPopupIdx); }
inline const char *pref_music_auto_open_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsMusicAutoOpen, p.music_auto_open, kPrefDefaultMusicAutoOpenIdx); }
inline const char *pref_glass_style_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsGlassStyle, p.glass_style, kPrefDefaultGlassStyleIdx); }
inline const char *pref_home_weather_tap_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsHomeWeatherTapAction, p.home_weather_tap_action, kPrefDefaultHomeWeatherTapActionIdx); }
inline const char *pref_settings_access_policy_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsSettingsAccessPolicy, p.settings_access_policy, kPrefDefaultSettingsAccessPolicyIdx); }
inline const char *pref_notify_wake_policy_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsNotifyWakePolicy, p.notify_wake_policy, kPrefDefaultNotifyWakePolicyIdx); }
inline const char *pref_wallpaper_scrim_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsWallpaperScrim, p.wallpaper_scrim, kPrefDefaultWallpaperScrimIdx); }
inline const char *pref_calendar_default_tab_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCalendarDefaultTab, p.calendar_default_tab, kPrefDefaultCalendarDefaultTabIdx); }
inline const char *pref_music_default_tab_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsMusicDefaultTab, p.music_default_tab, kPrefDefaultMusicDefaultTabIdx); }
inline const char *pref_camera_hud_timeout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsCameraHudTimeout, p.camera_hud_timeout, kPrefDefaultCameraHudTimeoutIdx); }
inline const char *pref_screensaver_clock_face_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverClockFace, p.screensaver_clock_face, kPrefDefaultScreensaverClockFaceIdx); }
inline const char *pref_nav_bar_overflow_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsNavBarOverflow, p.nav_bar_overflow, kPrefDefaultNavBarOverflowIdx); }
inline const char *pref_screensaver_camera_layout_cstr(const PersistedDevicePrefs &p = persisted_prefs()) { return pref_opt_cstr(kPrefOptsScreensaverCameraLayout, p.screensaver_camera_layout, kPrefDefaultScreensaverCameraLayoutIdx); }
inline const char *pref_ww_sens_cstr(uint8_t idx) { return pref_opt_cstr(kPrefOptsWwSensOkayNabu, idx, kPrefDefaultWwSensOkayNabuIdx); }
inline const char *pref_weather_sim_cstr(const DevicePrefsState &st = device_prefs_state()) { return pref_opt_cstr(kPrefOptsWeatherSimCondition, st.weather_sim_condition, kPrefDefaultWeatherSimConditionIdx); }

std::string normalize_tools_items_csv(std::string_view sv);
std::string normalize_games_items_csv(std::string_view sv);

enum class NvsPrefTag : uint16_t {
  NONE = 0U,
  DEFAULTS_SEEDED = 1U,
  PREFS_SEQ = 2U,
  DIRTY_MASK = 3U,
  SPEAKER_VOLUME_PCT = 4U,
  WAKE_WORD_MODE = 256U,
  TAP_TO_WAKE = 257U,
  PICKUP_TO_WAKE = 258U,
  BATTERY_SCREEN_TIMEOUT = 259U,
  BATTERY_HIBERNATE_TIMEOUT = 261U,
  SCREENSAVER_MODE = 262U,
  SCREENSAVER_STYLE = 263U,
  AUTO_BRIGHTNESS_MODE = 264U,
  MANUAL_BRIGHTNESS = 265U,
  DAY_BRIGHTNESS = 266U,
  NIGHT_BRIGHTNESS = 267U,
  DAY_START_HOUR = 268U,
  NIGHT_START_HOUR = 269U,
  ACCENT_COLOR = 270U,
  VA_VISUAL_PROFILE = 271U,
  HOME_SCREEN_ENABLED = 272U,
  START_SCREEN = 273U,
  RETURN_TO_HOME_TIMEOUT = 274U,
  CLOCK_FACE = 275U,
  TIME_FORMAT = 276U,
  WEATHER_BACKGROUND = 277U,
  HOME_SUN = 278U,
  HOME_MOON = 279U,
  WAKE_GREETING = 280U,
  ALBUM_ART_STYLE = 281U,
  MUSIC_OVERLAY_STYLE = 282U,
  MUSIC_AUTO_OPEN = 283U,
  ALBUM_SORT_ORDER = 284U,
  ARTIST_ALBUM_SORT_ORDER = 285U,
  PODCAST_SORT_ORDER = 286U,
  WW_SENS_OKAY_NABU = 287U,
  WW_SENS_HEY_JARVIS = 288U,
  WW_SENS_HEY_MYCROFT = 289U,
  WAKE_SCREEN_ON_ASSIST = 290U,
  ALERT_VOLUME = 291U,
  VOLUME_STEP_SIZE = 292U,
  GAME_SOUND_EFFECTS = 293U,
  BLE_BEACON_MODE = 294U,
  HOME_CLOCK_TAP_ACTION = 295U,
  HOME_DATE_TAP_ACTION = 296U,
  LOCAL_CLOCK_LABEL = 297U,
  SHOW_UTC_CLOCK = 298U,
  WORLD_CLOCKS = 299U,
  ALARMS_SUMMARY = 300U,
  CALENDAR_LOOKAHEAD_DAYS = 301U,
  CALENDAR_WEEK_START = 302U,
  BEDTIME_ACTIVE = 303U,
  BEDTIME_DISPLAY = 304U,
  BEDTIME_SCHEDULE = 305U,
  BEDTIME_START_HOUR = 306U,
  BEDTIME_END_HOUR = 307U,
  BEDTIME_BRIGHTNESS = 308U,
  CAMERA_DEFAULT_VIEW = 309U,
  CAMERA_CAROUSEL_INTERVAL = 310U,
  CAMERA_FRAMING = 311U,
  CAMERA_STREAM_MODE = 312U,
  CAMERA_DOORBELL_POPUP = 313U,
  SCREENSAVER_PHOTO_CLOCK = 314U,
  WEATHER_APP_BACKGROUND = 315U,
  DO_NOT_DISTURB = 316U,
  GLASS_STYLE = 317U,
  HOME_SHOW_DATE = 318U,
  HOME_SHOW_TIME = 319U,
  HOME_SHOW_WEATHER = 320U,
  HOME_WEATHER_TAP_ACTION = 321U,
  HOME_SHOW_BATTERY = 322U,
  SETTINGS_ACCESS_POLICY = 323U,
  BEDTIME_MUTE_WAKE_WORD = 324U,
  NOTIFY_WAKE_POLICY = 325U,
  DND_ALLOW_CRITICAL = 326U,
  SCREENSAVER_BRIGHTNESS = 327U,
  WALLPAPER_SCRIM = 328U,
  CALENDAR_DEFAULT_TAB = 329U,
  MUSIC_DEFAULT_TAB = 330U,
  CAMERA_HUD_TIMEOUT = 331U,
  SHOW_CLOCK_SECONDS = 332U,
  WW_CUTOFF_OKAY_NABU = 333U,
  WW_CUTOFF_HEY_JARVIS = 334U,
  WW_CUTOFF_HEY_MYCROFT = 335U,
  SCREENSAVER_CLOCK_FACE = 336U,
  CLOCK_SHOW_WEATHER = 337U,
  CLOCK_SHOW_ALARM = 338U,
  NAV_BAR_OVERFLOW = 339U,
  SCREENSAVER_CAMERA_LAYOUT = 340U,
  SCREENSAVER_CAMERA_CLOCK = 341U,
  BLE_BEACON_ENABLED = 342U,
  TOOLS_ITEMS = 343U,
  GAMES_ITEMS = 344U,
  THEME_COLOR_HEX = 345U,
  SCREENSAVER_TIMEOUT = 346U,
  DOCKED_SCREEN_TIMEOUT = 347U,
};

enum class PrefCodecKind : uint8_t {
  ENUM_U8 = 0,
  BOOL = 1,
  NUM_U8 = 2,
  CSTR = 3,
  ALARMS = 4,
  THEME_RGB = 5,
};

enum class PrefTextNorm : uint8_t {
  NONE = 0,
  WORLD_CLOCKS = 1,
  CLOCK_LABEL = 2,
  TOOLS_CSV = 3,
  GAMES_CSV = 4,
};

static constexpr uint8_t kPrefFlagNone                 = 0U;
static constexpr uint8_t kPrefFlagClampImuPickup       = 1U << 0;
static constexpr uint8_t kPrefFlagClampBattHibernate   = 1U << 1;
static constexpr uint8_t kPrefFlagCoerceStartScreen    = 1U << 2;
static constexpr uint8_t kPrefFlagClampHwJpegDoorbell  = 1U << 3;
static constexpr uint8_t kPrefFlagZeroOr1To100         = 1U << 5;
static constexpr uint8_t kPrefFlagAllowEmpty           = 1U << 6;
static constexpr uint8_t kPrefFlagHomeScreenCoerce     = 1U << 7;

struct PrefCodecRow {
  PrefKey key;
  NvsPrefTag tag;
  PrefCodecKind kind;
  PrefTextNorm text_norm;
  uint16_t offset;
  uint16_t capacity;
  std::span<const std::string_view> options;
  uint8_t default_idx;
  int32_t default_int;
  int32_t min_val;
  int32_t max_val;
  uint32_t effects_mask;
  uint8_t flags;
};

inline constexpr std::array<PrefCodecRow, static_cast<size_t>(PrefKey::COUNT)> kPrefCodecTable = {{
    {PrefKey::WAKE_WORD_MODE, NvsPrefTag::WAKE_WORD_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, wake_word_mode)), 0U, std::span<const std::string_view>{kPrefOptsWakeWordMode}, kPrefDefaultWakeWordModeIdx, 0, 0, 0, kPrefEffectWakeWordSync, kPrefFlagNone},
    {PrefKey::TAP_TO_WAKE, NvsPrefTag::TAP_TO_WAKE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, tap_to_wake)), 0U, std::span<const std::string_view>{kPrefOptsTapToWake}, kPrefDefaultTapToWakeIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagNone},
    {PrefKey::PICKUP_TO_WAKE, NvsPrefTag::PICKUP_TO_WAKE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, pickup_to_wake)), 0U, std::span<const std::string_view>{kPrefOptsPickupToWake}, kPrefDefaultPickupToWakeIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagClampImuPickup},
    {PrefKey::BATTERY_SCREEN_TIMEOUT, NvsPrefTag::BATTERY_SCREEN_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, battery_screen_timeout)), 0U, std::span<const std::string_view>{kPrefOptsBatteryScreenTimeout}, kPrefDefaultBatteryScreenTimeoutIdx, 0, 0, 0, kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::DOCKED_SCREEN_TIMEOUT, NvsPrefTag::DOCKED_SCREEN_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, docked_screen_timeout)), 0U, std::span<const std::string_view>{kPrefOptsDockedScreenTimeout}, kPrefDefaultDockedScreenTimeoutIdx, 0, 0, 0, kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::BATTERY_HIBERNATE_TIMEOUT, NvsPrefTag::BATTERY_HIBERNATE_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, battery_hibernate_timeout)), 0U, std::span<const std::string_view>{kPrefOptsBatteryHibernateTimeout}, kPrefDefaultBatteryHibernateTimeoutIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagClampBattHibernate},
    {PrefKey::SCREENSAVER_MODE, NvsPrefTag::SCREENSAVER_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_mode)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverMode}, kPrefDefaultScreensaverModeIdx, 0, 0, 0, kPrefEffectSleepTimer | kPrefEffectScreensaverChange, kPrefFlagNone},
    {PrefKey::SCREENSAVER_TIMEOUT, NvsPrefTag::SCREENSAVER_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_timeout)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverTimeout}, kPrefDefaultScreensaverTimeoutIdx, 0, 0, 0, kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::SCREENSAVER_STYLE, NvsPrefTag::SCREENSAVER_STYLE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_style)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverStyle}, kPrefDefaultScreensaverStyleIdx, 0, 0, 0, kPrefEffectScreensaverChange, kPrefFlagNone},
    {PrefKey::AUTO_BRIGHTNESS_MODE, NvsPrefTag::AUTO_BRIGHTNESS_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, auto_brightness_mode)), 0U, std::span<const std::string_view>{kPrefOptsAutoBrightnessMode}, kPrefDefaultAutoBrightnessModeIdx, 0, 0, 0, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::MANUAL_BRIGHTNESS, NvsPrefTag::MANUAL_BRIGHTNESS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, manual_brightness)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultManualBrightness, kPrefMinManualBrightness, kPrefMaxManualBrightness, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::DAY_BRIGHTNESS, NvsPrefTag::DAY_BRIGHTNESS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, day_brightness)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultDayBrightness, kPrefMinDayBrightness, kPrefMaxDayBrightness, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::NIGHT_BRIGHTNESS, NvsPrefTag::NIGHT_BRIGHTNESS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, night_brightness)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultNightBrightness, kPrefMinNightBrightness, kPrefMaxNightBrightness, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::DAY_START_HOUR, NvsPrefTag::DAY_START_HOUR, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, day_start_hour)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultDayStartHour, kPrefMinDayStartHour, kPrefMaxDayStartHour, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::NIGHT_START_HOUR, NvsPrefTag::NIGHT_START_HOUR, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, night_start_hour)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultNightStartHour, kPrefMinNightStartHour, kPrefMaxNightStartHour, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::ACCENT_COLOR, NvsPrefTag::ACCENT_COLOR, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, accent_color)), 0U, std::span<const std::string_view>{kPrefOptsAccentColor}, kPrefDefaultAccentColorIdx, 0, 0, 0, kPrefEffectThemePreset, kPrefFlagNone},
    {PrefKey::VA_VISUAL_PROFILE, NvsPrefTag::VA_VISUAL_PROFILE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, va_visual_profile)), 0U, std::span<const std::string_view>{kPrefOptsVaVisualProfile}, kPrefDefaultVaVisualProfileIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::START_SCREEN, NvsPrefTag::START_SCREEN, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, start_screen)), 0U, std::span<const std::string_view>{kPrefOptsStartScreen}, kPrefDefaultStartScreenIdx, 0, 0, 0, kPrefEffectNavPolicy, kPrefFlagCoerceStartScreen},
    {PrefKey::CLOCK_FACE, NvsPrefTag::CLOCK_FACE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, clock_face)), 0U, std::span<const std::string_view>{kPrefOptsClockFace}, kPrefDefaultClockFaceIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagNone},
    {PrefKey::TIME_FORMAT, NvsPrefTag::TIME_FORMAT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, time_format)), 0U, std::span<const std::string_view>{kPrefOptsTimeFormat}, kPrefDefaultTimeFormatIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::WEATHER_BACKGROUND, NvsPrefTag::WEATHER_BACKGROUND, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, weather_background)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectWeatherSky, kPrefFlagNone},
    {PrefKey::HOME_SUN, NvsPrefTag::HOME_SUN, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_sun)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_MOON, NvsPrefTag::HOME_MOON, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_moon)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::WAKE_GREETING, NvsPrefTag::WAKE_GREETING, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, wake_greeting)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::ALBUM_ART_STYLE, NvsPrefTag::ALBUM_ART_STYLE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, album_art_style)), 0U, std::span<const std::string_view>{kPrefOptsAlbumArtStyle}, kPrefDefaultAlbumArtStyleIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::MUSIC_OVERLAY_STYLE, NvsPrefTag::MUSIC_OVERLAY_STYLE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, music_overlay_style)), 0U, std::span<const std::string_view>{kPrefOptsMusicOverlayStyle}, kPrefDefaultMusicOverlayStyleIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::ALBUM_SORT_ORDER, NvsPrefTag::ALBUM_SORT_ORDER, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, album_sort_order)), 0U, std::span<const std::string_view>{kPrefOptsAlbumSortOrder}, kPrefDefaultAlbumSortOrderIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::ARTIST_ALBUM_SORT_ORDER, NvsPrefTag::ARTIST_ALBUM_SORT_ORDER, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, artist_album_sort_order)), 0U, std::span<const std::string_view>{kPrefOptsArtistAlbumSortOrder}, kPrefDefaultArtistAlbumSortOrderIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::PODCAST_SORT_ORDER, NvsPrefTag::PODCAST_SORT_ORDER, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, podcast_sort_order)), 0U, std::span<const std::string_view>{kPrefOptsPodcastSortOrder}, kPrefDefaultPodcastSortOrderIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::WW_SENS_OKAY_NABU, NvsPrefTag::WW_SENS_OKAY_NABU, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_sens_okay_nabu)), 0U, std::span<const std::string_view>{kPrefOptsWwSensOkayNabu}, kPrefDefaultWwSensOkayNabuIdx, 0, 0, 0, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::WW_SENS_HEY_JARVIS, NvsPrefTag::WW_SENS_HEY_JARVIS, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_sens_hey_jarvis)), 0U, std::span<const std::string_view>{kPrefOptsWwSensHeyJarvis}, kPrefDefaultWwSensHeyJarvisIdx, 0, 0, 0, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::WW_SENS_HEY_MYCROFT, NvsPrefTag::WW_SENS_HEY_MYCROFT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_sens_hey_mycroft)), 0U, std::span<const std::string_view>{kPrefOptsWwSensHeyMycroft}, kPrefDefaultWwSensHeyMycroftIdx, 0, 0, 0, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::WAKE_SCREEN_ON_ASSIST, NvsPrefTag::WAKE_SCREEN_ON_ASSIST, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, wake_screen_on_assist)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::ALERT_VOLUME, NvsPrefTag::ALERT_VOLUME, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, alert_volume)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultAlertVolume, kPrefMinAlertVolume, kPrefMaxAlertVolume, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::VOLUME_STEP_SIZE, NvsPrefTag::VOLUME_STEP_SIZE, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, volume_step_size)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultVolumeStepSize, kPrefMinVolumeStepSize, kPrefMaxVolumeStepSize, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::GAME_SOUND_EFFECTS, NvsPrefTag::GAME_SOUND_EFFECTS, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, game_sound_effects)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::BLE_BEACON_ENABLED, NvsPrefTag::BLE_BEACON_ENABLED, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ble_beacon_enabled)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectPowerPolicy, kPrefFlagNone},
    {PrefKey::BLE_BEACON_MODE, NvsPrefTag::BLE_BEACON_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ble_beacon_mode)), 0U, std::span<const std::string_view>{kPrefOptsBleBeaconMode}, kPrefDefaultBleBeaconModeIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagNone},
    {PrefKey::HOME_SCREEN_ENABLED, NvsPrefTag::HOME_SCREEN_ENABLED, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_screen_enabled)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNavPolicy, kPrefFlagHomeScreenCoerce},
    {PrefKey::RETURN_TO_HOME_TIMEOUT, NvsPrefTag::RETURN_TO_HOME_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, return_to_home_timeout)), 0U, std::span<const std::string_view>{kPrefOptsReturnToHomeTimeout}, kPrefDefaultReturnToHomeTimeoutIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_CLOCK_TAP_ACTION, NvsPrefTag::HOME_CLOCK_TAP_ACTION, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_clock_tap_action)), 0U, std::span<const std::string_view>{kPrefOptsHomeClockTapAction}, kPrefDefaultHomeClockTapActionIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::SHOW_UTC_CLOCK, NvsPrefTag::SHOW_UTC_CLOCK, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, show_utc_clock)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::WORLD_CLOCKS, NvsPrefTag::WORLD_CLOCKS, PrefCodecKind::CSTR, PrefTextNorm::WORLD_CLOCKS, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, world_clocks_spec)), static_cast<uint16_t>(sizeof(PersistedDevicePrefs::world_clocks_spec)), std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectNone, kPrefFlagAllowEmpty},
    {PrefKey::ALARMS_SUMMARY, NvsPrefTag::ALARMS_SUMMARY, PrefCodecKind::ALARMS, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, alarms)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectNone, kPrefFlagAllowEmpty},
    {PrefKey::LOCAL_CLOCK_LABEL, NvsPrefTag::LOCAL_CLOCK_LABEL, PrefCodecKind::CSTR, PrefTextNorm::CLOCK_LABEL, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, local_clock_label)), static_cast<uint16_t>(sizeof(PersistedDevicePrefs::local_clock_label)), std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectNone, kPrefFlagAllowEmpty},
    {PrefKey::TOOLS_ITEMS, NvsPrefTag::TOOLS_ITEMS, PrefCodecKind::CSTR, PrefTextNorm::TOOLS_CSV, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, tools_items)), static_cast<uint16_t>(sizeof(PersistedDevicePrefs::tools_items)), std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectNavPolicy, kPrefFlagAllowEmpty},
    {PrefKey::GAMES_ITEMS, NvsPrefTag::GAMES_ITEMS, PrefCodecKind::CSTR, PrefTextNorm::GAMES_CSV, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, games_items)), static_cast<uint16_t>(sizeof(PersistedDevicePrefs::games_items)), std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectNavPolicy, kPrefFlagAllowEmpty},
    {PrefKey::HOME_DATE_TAP_ACTION, NvsPrefTag::HOME_DATE_TAP_ACTION, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_date_tap_action)), 0U, std::span<const std::string_view>{kPrefOptsHomeDateTapAction}, kPrefDefaultHomeDateTapActionIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CALENDAR_LOOKAHEAD_DAYS, NvsPrefTag::CALENDAR_LOOKAHEAD_DAYS, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, calendar_lookahead_days)), 0U, std::span<const std::string_view>{kPrefOptsCalendarLookaheadDays}, kPrefDefaultCalendarLookaheadDaysIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CALENDAR_WEEK_START, NvsPrefTag::CALENDAR_WEEK_START, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, calendar_week_start)), 0U, std::span<const std::string_view>{kPrefOptsCalendarWeekStart}, kPrefDefaultCalendarWeekStartIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::BEDTIME_ACTIVE, NvsPrefTag::BEDTIME_ACTIVE, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_active)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectBedtime | kPrefEffectBrightness | kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::BEDTIME_DISPLAY, NvsPrefTag::BEDTIME_DISPLAY, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_display)), 0U, std::span<const std::string_view>{kPrefOptsBedtimeDisplay}, kPrefDefaultBedtimeDisplayIdx, 0, 0, 0, kPrefEffectBedtime | kPrefEffectBrightness | kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::BEDTIME_SCHEDULE, NvsPrefTag::BEDTIME_SCHEDULE, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_schedule)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectBedtime, kPrefFlagNone},
    {PrefKey::BEDTIME_START_HOUR, NvsPrefTag::BEDTIME_START_HOUR, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_start_hour)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultBedtimeStartHour, kPrefMinBedtimeStartHour, kPrefMaxBedtimeStartHour, kPrefEffectBedtime, kPrefFlagNone},
    {PrefKey::BEDTIME_END_HOUR, NvsPrefTag::BEDTIME_END_HOUR, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_end_hour)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultBedtimeEndHour, kPrefMinBedtimeEndHour, kPrefMaxBedtimeEndHour, kPrefEffectBedtime, kPrefFlagNone},
    {PrefKey::BEDTIME_BRIGHTNESS, NvsPrefTag::BEDTIME_BRIGHTNESS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_brightness)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultBedtimeBrightness, kPrefMinBedtimeBrightness, kPrefMaxBedtimeBrightness, kPrefEffectBrightness, kPrefFlagNone},
    {PrefKey::CAMERA_DEFAULT_VIEW, NvsPrefTag::CAMERA_DEFAULT_VIEW, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_default_view)), 0U, std::span<const std::string_view>{kPrefOptsCameraDefaultView}, kPrefDefaultCameraDefaultViewIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CAMERA_CAROUSEL_INTERVAL, NvsPrefTag::CAMERA_CAROUSEL_INTERVAL, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_carousel_interval)), 0U, std::span<const std::string_view>{kPrefOptsCameraCarouselInterval}, kPrefDefaultCameraCarouselIntervalIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CAMERA_FRAMING, NvsPrefTag::CAMERA_FRAMING, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_framing)), 0U, std::span<const std::string_view>{kPrefOptsCameraFraming}, kPrefDefaultCameraFramingIdx, 0, 0, 0, kPrefEffectRedraw, kPrefFlagNone},
    {PrefKey::CAMERA_STREAM_MODE, NvsPrefTag::CAMERA_STREAM_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_stream_mode)), 0U, std::span<const std::string_view>{kPrefOptsCameraStreamMode}, kPrefDefaultCameraStreamModeIdx, 0, 0, 0, kPrefEffectRedraw, kPrefFlagNone},
    {PrefKey::CAMERA_DOORBELL_POPUP, NvsPrefTag::CAMERA_DOORBELL_POPUP, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_doorbell_popup)), 0U, std::span<const std::string_view>{kPrefOptsCameraDoorbellPopup}, kPrefDefaultCameraDoorbellPopupIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagClampHwJpegDoorbell},
    {PrefKey::SCREENSAVER_PHOTO_CLOCK, NvsPrefTag::SCREENSAVER_PHOTO_CLOCK, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_photo_clock)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectScreensaverChange, kPrefFlagNone},
    {PrefKey::WEATHER_APP_BACKGROUND, NvsPrefTag::WEATHER_APP_BACKGROUND, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, weather_app_background)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectWeatherSky, kPrefFlagNone},
    {PrefKey::DO_NOT_DISTURB, NvsPrefTag::DO_NOT_DISTURB, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, do_not_disturb)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::MUSIC_AUTO_OPEN, NvsPrefTag::MUSIC_AUTO_OPEN, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, music_auto_open)), 0U, std::span<const std::string_view>{kPrefOptsMusicAutoOpen}, kPrefDefaultMusicAutoOpenIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::GLASS_STYLE, NvsPrefTag::GLASS_STYLE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, glass_style)), 0U, std::span<const std::string_view>{kPrefOptsGlassStyle}, kPrefDefaultGlassStyleIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_SHOW_DATE, NvsPrefTag::HOME_SHOW_DATE, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_show_date)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_SHOW_TIME, NvsPrefTag::HOME_SHOW_TIME, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_show_time)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_SHOW_WEATHER, NvsPrefTag::HOME_SHOW_WEATHER, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_show_weather)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_WEATHER_TAP_ACTION, NvsPrefTag::HOME_WEATHER_TAP_ACTION, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_weather_tap_action)), 0U, std::span<const std::string_view>{kPrefOptsHomeWeatherTapAction}, kPrefDefaultHomeWeatherTapActionIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::HOME_SHOW_BATTERY, NvsPrefTag::HOME_SHOW_BATTERY, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, home_show_battery)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::SETTINGS_ACCESS_POLICY, NvsPrefTag::SETTINGS_ACCESS_POLICY, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, settings_access_policy)), 0U, std::span<const std::string_view>{kPrefOptsSettingsAccessPolicy}, kPrefDefaultSettingsAccessPolicyIdx, 0, 0, 0, kPrefEffectNavPolicy, kPrefFlagNone},
    {PrefKey::BEDTIME_MUTE_WAKE_WORD, NvsPrefTag::BEDTIME_MUTE_WAKE_WORD, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, bedtime_mute_wake_word)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectWakeWordSync, kPrefFlagNone},
    {PrefKey::NOTIFY_WAKE_POLICY, NvsPrefTag::NOTIFY_WAKE_POLICY, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, notify_wake_policy)), 0U, std::span<const std::string_view>{kPrefOptsNotifyWakePolicy}, kPrefDefaultNotifyWakePolicyIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::DND_ALLOW_CRITICAL, NvsPrefTag::DND_ALLOW_CRITICAL, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, dnd_allow_critical)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::SCREENSAVER_BRIGHTNESS, NvsPrefTag::SCREENSAVER_BRIGHTNESS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_brightness)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultScreensaverBrightness, kPrefMinScreensaverBrightness, kPrefMaxScreensaverBrightness, kPrefEffectBrightness, kPrefFlagZeroOr1To100},
    {PrefKey::WALLPAPER_SCRIM, NvsPrefTag::WALLPAPER_SCRIM, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, wallpaper_scrim)), 0U, std::span<const std::string_view>{kPrefOptsWallpaperScrim}, kPrefDefaultWallpaperScrimIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CALENDAR_DEFAULT_TAB, NvsPrefTag::CALENDAR_DEFAULT_TAB, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, calendar_default_tab)), 0U, std::span<const std::string_view>{kPrefOptsCalendarDefaultTab}, kPrefDefaultCalendarDefaultTabIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::MUSIC_DEFAULT_TAB, NvsPrefTag::MUSIC_DEFAULT_TAB, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, music_default_tab)), 0U, std::span<const std::string_view>{kPrefOptsMusicDefaultTab}, kPrefDefaultMusicDefaultTabIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CAMERA_HUD_TIMEOUT, NvsPrefTag::CAMERA_HUD_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, camera_hud_timeout)), 0U, std::span<const std::string_view>{kPrefOptsCameraHudTimeout}, kPrefDefaultCameraHudTimeoutIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::SHOW_CLOCK_SECONDS, NvsPrefTag::SHOW_CLOCK_SECONDS, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, show_clock_seconds)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectPowerPolicy, kPrefFlagNone},
    {PrefKey::THEME_COLOR_HEX, NvsPrefTag::THEME_COLOR_HEX, PrefCodecKind::THEME_RGB, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, custom_theme_rgb)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 0, kPrefEffectThemePreset, kPrefFlagNone},
    {PrefKey::WW_CUTOFF_OKAY_NABU, NvsPrefTag::WW_CUTOFF_OKAY_NABU, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_cutoff_okay_nabu)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultWwCutoffOkayNabu, kPrefMinWwCutoffOkayNabu, kPrefMaxWwCutoffOkayNabu, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::WW_CUTOFF_HEY_JARVIS, NvsPrefTag::WW_CUTOFF_HEY_JARVIS, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_cutoff_hey_jarvis)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultWwCutoffHeyJarvis, kPrefMinWwCutoffHeyJarvis, kPrefMaxWwCutoffHeyJarvis, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::WW_CUTOFF_HEY_MYCROFT, NvsPrefTag::WW_CUTOFF_HEY_MYCROFT, PrefCodecKind::NUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, ww_cutoff_hey_mycroft)), 0U, std::span<const std::string_view>{}, 0U, kPrefDefaultWwCutoffHeyMycroft, kPrefMinWwCutoffHeyMycroft, kPrefMaxWwCutoffHeyMycroft, kPrefEffectWakeWordSens, kPrefFlagNone},
    {PrefKey::SCREENSAVER_CLOCK_FACE, NvsPrefTag::SCREENSAVER_CLOCK_FACE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_clock_face)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverClockFace}, kPrefDefaultScreensaverClockFaceIdx, 0, 0, 0, kPrefEffectScreensaverChange, kPrefFlagNone},
    {PrefKey::CLOCK_SHOW_WEATHER, NvsPrefTag::CLOCK_SHOW_WEATHER, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, clock_show_weather)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::CLOCK_SHOW_ALARM, NvsPrefTag::CLOCK_SHOW_ALARM, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, clock_show_alarm)), 0U, std::span<const std::string_view>{}, 0U, 1, 0, 1, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::NAV_BAR_OVERFLOW, NvsPrefTag::NAV_BAR_OVERFLOW, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, nav_bar_overflow)), 0U, std::span<const std::string_view>{kPrefOptsNavBarOverflow}, kPrefDefaultNavBarOverflowIdx, 0, 0, 0, kPrefEffectNone, kPrefFlagNone},
    {PrefKey::SCREENSAVER_CAMERA_LAYOUT, NvsPrefTag::SCREENSAVER_CAMERA_LAYOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_camera_layout)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverCameraLayout}, kPrefDefaultScreensaverCameraLayoutIdx, 0, 0, 0, kPrefEffectScreensaverChange, kPrefFlagNone},
    {PrefKey::SCREENSAVER_CAMERA_CLOCK, NvsPrefTag::SCREENSAVER_CAMERA_CLOCK, PrefCodecKind::BOOL, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_camera_clock)), 0U, std::span<const std::string_view>{}, 0U, 0, 0, 1, kPrefEffectScreensaverChange, kPrefFlagNone},
}};

inline constexpr bool validate_pref_codec_table_order_() noexcept {
  for (size_t i = 0; i < kPrefCodecTable.size(); ++i) {
    if (static_cast<size_t>(kPrefCodecTable[i].key) != i) return false;
  }
  return true;
}
static_assert(validate_pref_codec_table_order_(),
              "kPrefCodecTable must be indexed 1:1 by PrefKey.");

inline constexpr const PrefCodecRow *find_pref_codec_by_key(PrefKey key) noexcept {
  const size_t idx = static_cast<size_t>(key);
  return (idx < kPrefCodecTable.size()) ? &kPrefCodecTable[idx] : nullptr;
}

inline constexpr const PrefCodecRow *find_pref_codec_by_tag(uint16_t tag) noexcept {
  for (const auto &row : kPrefCodecTable) {
    if (static_cast<uint16_t>(row.tag) == tag) return &row;
  }
  return nullptr;
}

inline void clamp_prefs_to_capabilities_from_codec(
    PersistedDevicePrefs &p,
    bool has_hw_jpeg,
    bool has_imu,
    bool is_stationary,
    bool has_battery,
    bool has_games) {
  auto *base = reinterpret_cast<uint8_t *>(&p);
  for (const auto &row : kPrefCodecTable) {
    if (row.kind == PrefCodecKind::ENUM_U8) {
      uint8_t &slot = *reinterpret_cast<uint8_t *>(base + row.offset);
      if (slot >= row.options.size()) slot = row.default_idx;
    } else if (row.kind == PrefCodecKind::NUM_U8) {
      uint8_t &slot = *reinterpret_cast<uint8_t *>(base + row.offset);
      if ((row.flags & kPrefFlagZeroOr1To100) != 0U) {
        if (slot > 100U) slot = 100U;
      } else if (row.key == PrefKey::BEDTIME_END_HOUR || row.key == PrefKey::BEDTIME_START_HOUR || row.key == PrefKey::DAY_START_HOUR || row.key == PrefKey::NIGHT_START_HOUR) {
        if (static_cast<int32_t>(slot) > row.max_val) slot = static_cast<uint8_t>(row.default_int);
      } else {
        slot = static_cast<uint8_t>(std::clamp<int32_t>(static_cast<int32_t>(slot), row.min_val, row.max_val));
      }
    } else if (row.kind == PrefCodecKind::CSTR && row.capacity > 0U) {
      char *buf = reinterpret_cast<char *>(base + row.offset);
      buf[row.capacity - 1U] = '\0';
    }
  }
  copy_bounded_cstr(p.tools_items, normalize_tools_items_csv(p.tools_items));
  copy_bounded_cstr(p.games_items, normalize_games_items_csv(p.games_items));
  p.speaker_volume_pct = static_cast<uint8_t>(std::clamp<int>(p.speaker_volume_pct, 0, 100));
  if (!p.home_screen_enabled && p.start_screen == kPrefDefaultStartScreenIdx) {
    p.start_screen = kStartScreenTimeAppIdx;
  }
  if (!has_hw_jpeg) p.camera_doorbell_popup = 0U;
  if (!has_imu || is_stationary) p.pickup_to_wake = 2U;
  if (!has_battery || is_stationary) p.battery_hibernate_timeout = 4U;
  if (!has_games && p.start_screen == 11U) p.start_screen = kPrefDefaultStartScreenIdx;
}

inline void seed_hardware_sleep_defaults_from_codec(
    PersistedDevicePrefs &p,
    bool is_stationary,
    bool is_wearable,
    bool is_round_display,
    bool has_battery) noexcept {
  p.clock_face = kPrefDefaultClockFaceIdx;
  if (is_stationary) {
    p.tap_to_wake = 0U;  // 'single_tap'
    p.pickup_to_wake = 2U;  // 'disabled'
    p.battery_screen_timeout = 5U;  // 'never'
    p.docked_screen_timeout = 7U;  // 'never'
    p.battery_hibernate_timeout = 4U;  // 'disabled'
    p.wake_word_mode = 1U;  // 'always_on'
    p.ble_beacon_mode = 0U;  // 'handheld_only'
    p.screensaver_mode = 2U;  // 'never'
  } else if (is_wearable) {
    p.tap_to_wake = 1U;  // 'double_tap'
    p.pickup_to_wake = 0U;  // 'always_on'
    p.battery_screen_timeout = 1U;  // '15s'
    p.docked_screen_timeout = 7U;  // 'never'
    p.battery_hibernate_timeout = 2U;  // '15_min'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
    p.screensaver_mode = 0U;  // 'docked_only'
    p.day_brightness = 70U;
    p.night_brightness = 15U;
  } else if (is_round_display && has_battery) {
    p.tap_to_wake = 2U;  // 'docked_only'
    p.pickup_to_wake = 2U;  // 'disabled'
    p.battery_screen_timeout = 2U;  // '30s'
    p.docked_screen_timeout = 7U;  // 'never'
    p.battery_hibernate_timeout = 2U;  // '15_min'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
    p.screensaver_mode = 0U;  // 'docked_only'
  } else {
    p.tap_to_wake = 0U;  // 'single_tap'
    p.pickup_to_wake = 0U;  // 'always_on'
    p.battery_screen_timeout = 2U;  // '30s'
    p.docked_screen_timeout = 7U;  // 'never'
    p.battery_hibernate_timeout = 3U;  // '30_min'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
    p.screensaver_mode = 0U;  // 'docked_only'
  }
}

}  // namespace latter_core
