#pragma once
// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "state/state_prefs.h"

namespace latter_core {

static constexpr uint32_t kNvsPrefsTlvMagic = 0x4C505456U;  // "LPTV"
static constexpr uint16_t kNvsPrefsTlvFormatVersion = 2U;
static constexpr size_t kNvsPrefsMaxBlobBytes = 2048U;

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
  DOCKED_IDLE_TIMEOUT = 260U,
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
    {PrefKey::DOCKED_IDLE_TIMEOUT, NvsPrefTag::DOCKED_IDLE_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, docked_idle_timeout)), 0U, std::span<const std::string_view>{kPrefOptsDockedIdleTimeout}, kPrefDefaultDockedIdleTimeoutIdx, 0, 0, 0, kPrefEffectSleepTimer, kPrefFlagNone},
    {PrefKey::BATTERY_HIBERNATE_TIMEOUT, NvsPrefTag::BATTERY_HIBERNATE_TIMEOUT, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, battery_hibernate_timeout)), 0U, std::span<const std::string_view>{kPrefOptsBatteryHibernateTimeout}, kPrefDefaultBatteryHibernateTimeoutIdx, 0, 0, 0, kPrefEffectPowerPolicy, kPrefFlagClampBattHibernate},
    {PrefKey::SCREENSAVER_MODE, NvsPrefTag::SCREENSAVER_MODE, PrefCodecKind::ENUM_U8, PrefTextNorm::NONE, static_cast<uint16_t>(offsetof(PersistedDevicePrefs, screensaver_mode)), 0U, std::span<const std::string_view>{kPrefOptsScreensaverMode}, kPrefDefaultScreensaverModeIdx, 0, 0, 0, kPrefEffectSleepTimer | kPrefEffectScreensaverChange, kPrefFlagNone},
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
    p.docked_idle_timeout = 6U;  // 'never'
    p.battery_hibernate_timeout = 4U;  // 'disabled'
    p.screensaver_mode = 2U;  // 'never'
    p.wake_word_mode = 1U;  // 'always_on'
    p.ble_beacon_mode = 0U;  // 'handheld_only'
  } else if (is_wearable) {
    p.tap_to_wake = 1U;  // 'double_tap'
    p.pickup_to_wake = 0U;  // 'always_on'
    p.battery_screen_timeout = 1U;  // '15s'
    p.docked_idle_timeout = 3U;  // '1_min'
    p.battery_hibernate_timeout = 2U;  // '15_min'
    p.screensaver_mode = 0U;  // 'docked_only'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
    p.day_brightness = 70U;
    p.night_brightness = 15U;
  } else if (is_round_display && has_battery) {
    p.tap_to_wake = 2U;  // 'docked_only'
    p.pickup_to_wake = 2U;  // 'disabled'
    p.battery_screen_timeout = 2U;  // '30s'
    p.docked_idle_timeout = 3U;  // '1_min'
    p.battery_hibernate_timeout = 2U;  // '15_min'
    p.screensaver_mode = 0U;  // 'docked_only'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
  } else {
    p.tap_to_wake = 0U;  // 'single_tap'
    p.pickup_to_wake = 0U;  // 'always_on'
    p.battery_screen_timeout = 2U;  // '30s'
    p.docked_idle_timeout = 3U;  // '1_min'
    p.battery_hibernate_timeout = 3U;  // '30_min'
    p.screensaver_mode = 0U;  // 'docked_only'
    p.wake_word_mode = 0U;  // 'docked_only'
    p.ble_beacon_mode = 1U;  // 'handheld_screen_off'
  }
}

}  // namespace latter_core
