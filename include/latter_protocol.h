#pragma once
// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace latter_core {

static constexpr int kProtocolContractVersion = 1;
static constexpr int kProtocolRev = 4;
static constexpr int kMinProtocolRev = 4;

// Protocol capability bitmasks (advertised in device_hello manifest['proto_caps'])
inline constexpr uint32_t kProtoCapIconCache = (1U << 0U);
inline constexpr uint32_t kProtoCapTwoWayAudio = (1U << 1U);
inline constexpr uint32_t kProtoCapGames = (1U << 2U);
inline constexpr uint32_t kFirmwareProtoCapsMask = kProtoCapIconCache | kProtoCapTwoWayAudio;

// Single-source wire & firmware contract limits (protocol/latter_v1.json['limits'])
inline constexpr int kLimitRpcMaxPayloadBytes = 16384;
inline constexpr int kLimitPinMinDigits = 4;
inline constexpr int kLimitPinMaxDigits = 12;
inline constexpr int kLimitPinSessionKeyBytes = 32;
inline constexpr int kLimitAlarmsPanelsMax = 8;
inline constexpr int kLimitThermostatsMaxRecords = 32;
inline constexpr int kLimitLocksMaxRecords = 32;
inline constexpr int kLimitGaragesMaxRecords = 16;
inline constexpr int kLimitVacuumsMaxRecords = 16;
inline constexpr int kLimitAreaClimatesMaxRecords = 16;
inline constexpr int kLimitHomeHubChunkSize = 16;
inline constexpr int kLimitHomeHubMaxChunks = 12;
inline constexpr int kLimitHubEntityNameMaxBytes = 32;
inline constexpr int kLimitHubEntityStateMaxBytes = 24;
inline constexpr int kLimitBroadcastPhrasesMaxRecords = 32;
inline constexpr int kLimitBroadcastPhraseMaxBytes = 64;
inline constexpr int kLimitCamerasMaxRecords = 64;
inline constexpr int kLimitCamerasChunkSize = 12;
inline constexpr int kLimitCamerasMaxChunks = 8;
inline constexpr int kLimitCameraNameMaxBytes = 32;
inline constexpr int kLimitDoorbellReplyPhrasesMaxRecords = 32;
inline constexpr int kLimitDoorbellReplyPhraseMaxBytes = 64;
inline constexpr int kLimitScreensaverCameraGridMax = 4;
inline constexpr int kLimitRemotesMaxRecords = 64;
inline constexpr int kLimitRemoteChunkSize = 16;
inline constexpr int kLimitRemoteMaxChunks = 8;
inline constexpr int kLimitRemoteLabelMaxBytes = 32;
inline constexpr int kLimitRemoteTextMaxBytes = 120;
inline constexpr int kLimitForecastMaxRecords = 5;
inline constexpr int kLimitForecastCondMaxBytes = 24;
inline constexpr int kLimitCalendarSummaryMaxRecords = 5;
inline constexpr int kLimitCalendarSummaryTimeMaxBytes = 16;
inline constexpr int kLimitCalendarSummaryTitleMaxBytes = 48;
inline constexpr int kLimitCalendarSummaryLocationMaxBytes = 64;
inline constexpr int kLimitCalendarSourcesMaxRecords = 8;
inline constexpr int kLimitCalendarSourceLabelMaxBytes = 32;
inline constexpr int kLimitCalendarLocationsMaxRecords = 12;
inline constexpr int kLimitCalendarLocationMaxBytes = 64;
inline constexpr int kLimitCalendarWindowMaxEvents = 128;
inline constexpr int kLimitCalendarWindowChunkSize = 10;
inline constexpr int kLimitCalendarWindowMaxChunks = 16;
inline constexpr int kLimitCalendarWindowUidMaxBytes = 96;
inline constexpr int kLimitCalendarWindowTitleMaxBytes = 64;
inline constexpr int kLimitCalendarWindowLocationMaxBytes = 64;
inline constexpr int kLimitCalendarWindowDescMaxBytes = 160;
inline constexpr int kLimitCalendarEntityIdMaxBytes = 128;
inline constexpr int kLimitWorldClocksMax = 4;
inline constexpr int kLimitClockLabelMaxBytes = 32;
inline constexpr int kLimitIanaZoneMaxBytes = 48;
inline constexpr int kLimitAlarmsMax = 6;
inline constexpr int kLimitTimersMax = 6;
inline constexpr int kLimitDockItemsMax = 24;
inline constexpr int kLimitPinnedItemsMax = 256;
inline constexpr int kLimitShortcutsChunkSize = 16;
inline constexpr int kLimitShortcutsMaxChunks = 32;
inline constexpr int kLimitShortcutLabelMaxChars = 24;
inline constexpr int kLimitShortcutValueTextMaxBytes = 24;
inline constexpr int kLimitPinnedPageTitleMaxChars = 24;
inline constexpr int kLimitPinnedPageTitlesMax = 32;
inline constexpr int kLimitPinnedGridMaxPages = 32;
inline constexpr int kLimitPinnedGridMaxCols = 4;
inline constexpr int kLimitPinnedGridMaxRows = 3;
inline constexpr int kLimitLyricsMaxLines = 128;
inline constexpr int kLimitLyricsChunkSize = 32;
inline constexpr int kLimitLyricsMaxChunks = 16;
inline constexpr int kLimitLyricsTrackTitleMaxBytes = 96;
inline constexpr int kLimitLyricsTrackArtistMaxBytes = 64;
inline constexpr int kLimitLyricsLineMaxBytes = 200;
inline constexpr int kLimitAlertQueueMax = 8;
inline constexpr int kLimitNotifyDurationMinS = 2;
inline constexpr int kLimitNotifyDurationMaxS = 60;
inline constexpr int kLimitNotifyDurationDefaultS = 8;
inline constexpr int kLimitNotifyTitleMaxBytes = 64;
inline constexpr int kLimitNotifyMessageMaxBytes = 160;
inline constexpr int kLimitIconPackChunkSize = 16;
inline constexpr int kLimitIconPackMaxBytes = 1024;
inline constexpr int kLimitIntercomPeersMax = 32;
inline constexpr int kLimitIntercomPeerNameMaxBytes = 32;
inline constexpr size_t kLimitWorldClocksSpecMinBytes = 328U;  // exact worst-case 4-clock wire length + NUL
inline constexpr size_t kLimitWorldClocksSpecBufBytes = 328U;  // 4-byte aligned NVS POD buffer

// Per-domain single-frame UTF-8 byte budgets (protocol/latter_v1.json['domains'])
inline constexpr size_t kDomainMaxPayloadBytesAreaTelemetry = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesDeviceMediaUrls = 2048U;
inline constexpr size_t kDomainMaxPayloadBytesDeviceRuntimeConfig = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesHomeHubCatalog = 8192U;
inline constexpr size_t kDomainMaxPayloadBytesHomeHubLive = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesCamerasCatalog = 8192U;
inline constexpr size_t kDomainMaxPayloadBytesIntercomCall = 1024U;
inline constexpr size_t kDomainMaxPayloadBytesIntercomPeers = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesActiveMedia = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesRemoteCatalog = 8192U;
inline constexpr size_t kDomainMaxPayloadBytesRemoteLive = 2048U;
inline constexpr size_t kDomainMaxPayloadBytesWeatherForecast = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesCalendarAgenda = 4096U;
inline constexpr size_t kDomainMaxPayloadBytesDevicePrefs = 8192U;
inline constexpr size_t kDomainMaxPayloadBytesDevicePrefsPatch = 2048U;
inline constexpr size_t kDomainMaxPayloadBytesShortcuts = 16384U;
inline constexpr size_t kDomainMaxPayloadBytesIconPack = 16384U;

// Canonical per-model micro_wake_word sensitivity presets (protocol/latter_v1.json['wake_word_presets'])
struct WakeWordPresetCutoffs {
  uint8_t slightly;
  uint8_t moderately;
  uint8_t very;
};
inline constexpr WakeWordPresetCutoffs kWakeWordStandaloneOkayNabu = {217U, 176U, 143U};
inline constexpr WakeWordPresetCutoffs kWakeWordVerifiedOkayNabu = {128U, 102U, 77U};
inline constexpr WakeWordPresetCutoffs kWakeWordStandaloneHeyJarvis = {247U, 235U, 212U};
inline constexpr WakeWordPresetCutoffs kWakeWordVerifiedHeyJarvis = {128U, 102U, 77U};
inline constexpr WakeWordPresetCutoffs kWakeWordStandaloneHeyMycroft = {253U, 242U, 237U};
inline constexpr WakeWordPresetCutoffs kWakeWordVerifiedHeyMycroft = {128U, 102U, 77U};

static constexpr const char *kDefaultDockRoutes = "app:pinned,app:music,app:home_hub,app:cameras,app:area,app:remote,app:games,app:tools";  // defaults.dock_routes
static constexpr const char *kDefaultActivityCard = "1";  // defaults.activity_card
static constexpr const char *kDefaultActivitySources = "calendar,music_queue,stopwatch,alarms,timers";  // defaults.activity_sources
static constexpr const char *kDefaultAreaCategories = "pinned,scene,light,cover,fan,switch,climate,media";  // defaults.area_categories
static constexpr const char *kDefaultHomeCategories = "alarm,intercom,thermostat,entry,vacuum";  // defaults.home_categories
static constexpr const char *kDefaultToolsItems = "stopwatch,level,flashlight,calculator,dice,coin_flip";  // defaults.tools_items
static constexpr const char *kDefaultGamesItems = "blocks,drop_four,marbles,archery,bricks";  // defaults.games_items

enum class ShortcutRouteCap : uint8_t {
  NONE = 0,
  ROUND = 1,
  IMU = 2,
  NO_IMU = 3,
};

enum class RouteId : uint8_t {
  NONE = 0,
  APP_PINNED = 1,
  APP_MUSIC = 2,
  APP_HOME_HUB = 3,
  APP_CAMERAS = 4,
  APP_AREA = 5,
  APP_REMOTE = 6,
  APP_WEATHER = 7,
  APP_TIME = 8,
  APP_CALENDAR = 9,
  APP_TOOLS = 10,
  APP_GAMES = 11,
  APP_CLOCK = 12,
  HOME_HUB_ALARM = 13,
  HOME_HUB_INTERCOM = 14,
  HOME_HUB_THERMOSTAT = 15,
  HOME_HUB_ENTRY = 16,
  HOME_HUB_VACUUM = 17,
  CAMERAS_GRID = 18,
  CAMERAS_SINGLE = 19,
  CAMERAS_CAROUSEL = 20,
  CAMERAS_PINNED = 21,
  AREA_PICKER = 22,
  AREA_PINNED = 23,
  AREA_SCENE = 24,
  AREA_LIGHT = 25,
  AREA_COVER = 26,
  AREA_FAN = 27,
  AREA_SWITCH = 28,
  AREA_CLIMATE = 29,
  AREA_MEDIA = 30,
  WEATHER_CURRENT = 31,
  WEATHER_FORECAST = 32,
  WEATHER_SUN = 33,
  WEATHER_MOON = 34,
  TIME_CLOCK = 35,
  TIME_TIMERS = 36,
  TIME_ALARMS = 37,
  TIME_STOPWATCH = 38,
  CALENDAR_OVERVIEW = 39,
  CALENDAR_DAY = 40,
  CALENDAR_WEEK = 41,
  CALENDAR_MONTH = 42,
  MUSIC_SPEAKERS = 43,
  MUSIC_LIBRARY = 44,
  MUSIC_FAVORITES = 45,
  MUSIC_PLAYLISTS = 46,
  MUSIC_QUEUE = 47,
  MUSIC_ALBUM_TRACKS = 48,
  MUSIC_LYRICS = 49,
  MUSIC_INFO = 50,
  REMOTE_DEVICES = 51,
  TOOLS_STOPWATCH = 52,
  TOOLS_LEVEL = 53,
  TOOLS_FLASHLIGHT = 54,
  TOOLS_CALCULATOR = 55,
  TOOLS_DICE = 56,
  TOOLS_COIN_FLIP = 57,
  GAMES_MARBLES = 58,
  GAMES_ARCHERY = 59,
  GAMES_BRICKS = 60,
  GAMES_BLOCKS = 61,
  GAMES_DROP_FOUR = 62,
  SETTINGS_DISPLAY = 63,
  SETTINGS_INTERFACE = 64,
  SETTINGS_AUDIO = 65,
  SETTINGS_POWER = 66,
  SETTINGS_PRESENCE = 67,
  SETTINGS_SYSTEM = 68,
  SETTINGS_UPDATE = 69,
  SETTINGS_INFO = 70,
  SETTINGS_ROOT = 250,
};

struct ShortcutRouteSpec {
  RouteId id;
  const char *token;
  const char *label;
  bool dock_only;
  ShortcutRouteCap cap;
};

inline constexpr ShortcutRouteSpec kShortcutRoutes[] = {
    {RouteId::APP_PINNED, "app:pinned", "Pinned", true, ShortcutRouteCap::NONE},
    {RouteId::APP_MUSIC, "app:music", "Music", false, ShortcutRouteCap::NONE},
    {RouteId::APP_HOME_HUB, "app:home_hub", "Home Hub", false, ShortcutRouteCap::NONE},
    {RouteId::APP_CAMERAS, "app:cameras", "Cameras", false, ShortcutRouteCap::NONE},
    {RouteId::APP_AREA, "app:area", "Area Control", false, ShortcutRouteCap::NONE},
    {RouteId::APP_REMOTE, "app:remote", "Remote", false, ShortcutRouteCap::NONE},
    {RouteId::APP_WEATHER, "app:weather", "Sky & Weather", false, ShortcutRouteCap::NONE},
    {RouteId::APP_TIME, "app:time", "Time", false, ShortcutRouteCap::NONE},
    {RouteId::APP_CALENDAR, "app:calendar", "Calendar", false, ShortcutRouteCap::NONE},
    {RouteId::APP_TOOLS, "app:tools", "Tools", false, ShortcutRouteCap::NONE},
    {RouteId::APP_GAMES, "app:games", "Games", false, ShortcutRouteCap::NONE},
    {RouteId::APP_CLOCK, "app:clock", "Clock Face", false, ShortcutRouteCap::NONE},
    {RouteId::HOME_HUB_ALARM, "home_hub:alarm", "Security Alarm", false, ShortcutRouteCap::NONE},
    {RouteId::HOME_HUB_INTERCOM, "home_hub:intercom", "Broadcast", false, ShortcutRouteCap::NONE},
    {RouteId::HOME_HUB_THERMOSTAT, "home_hub:thermostat", "Thermostat", false, ShortcutRouteCap::NONE},
    {RouteId::HOME_HUB_ENTRY, "home_hub:entry", "Entry & Garage", false, ShortcutRouteCap::NONE},
    {RouteId::HOME_HUB_VACUUM, "home_hub:vacuum", "Robot Vacuum", false, ShortcutRouteCap::NONE},
    {RouteId::CAMERAS_GRID, "cameras:grid", "Cameras: Grid", false, ShortcutRouteCap::NONE},
    {RouteId::CAMERAS_SINGLE, "cameras:single", "Cameras: Live", false, ShortcutRouteCap::NONE},
    {RouteId::CAMERAS_CAROUSEL, "cameras:carousel", "Cameras: Carousel", false, ShortcutRouteCap::NONE},
    {RouteId::CAMERAS_PINNED, "cameras:pinned", "Cameras: Pinned", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_PICKER, "area:picker", "Switch Area", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_PINNED, "area:pinned", "Area: Pinned", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_SCENE, "area:scene", "Area: Scenes", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_LIGHT, "area:light", "Area: Lights", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_COVER, "area:cover", "Area: Blinds & Curtains", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_FAN, "area:fan", "Area: Fans", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_SWITCH, "area:switch", "Area: Switches", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_CLIMATE, "area:climate", "Area: Climate", false, ShortcutRouteCap::NONE},
    {RouteId::AREA_MEDIA, "area:media", "Area: Media", false, ShortcutRouteCap::NONE},
    {RouteId::WEATHER_CURRENT, "weather:current", "Current Weather", false, ShortcutRouteCap::NONE},
    {RouteId::WEATHER_FORECAST, "weather:forecast", "5-Day Forecast", false, ShortcutRouteCap::NONE},
    {RouteId::WEATHER_SUN, "weather:sun", "Sun Path", false, ShortcutRouteCap::NONE},
    {RouteId::WEATHER_MOON, "weather:moon", "Moon Phase", false, ShortcutRouteCap::NONE},
    {RouteId::TIME_CLOCK, "time:clock", "World Clocks", false, ShortcutRouteCap::NONE},
    {RouteId::TIME_TIMERS, "time:timers", "Timers", false, ShortcutRouteCap::NONE},
    {RouteId::TIME_ALARMS, "time:alarms", "Alarms", false, ShortcutRouteCap::NONE},
    {RouteId::TIME_STOPWATCH, "time:stopwatch", "Stopwatch", false, ShortcutRouteCap::NONE},
    {RouteId::CALENDAR_OVERVIEW, "calendar:overview", "Upcoming Events", false, ShortcutRouteCap::NONE},
    {RouteId::CALENDAR_DAY, "calendar:day", "Day View", false, ShortcutRouteCap::NONE},
    {RouteId::CALENDAR_WEEK, "calendar:week", "Week View", false, ShortcutRouteCap::NONE},
    {RouteId::CALENDAR_MONTH, "calendar:month", "Month View", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_SPEAKERS, "music:speakers", "Speakers", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_LIBRARY, "music:library", "Music Library", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_FAVORITES, "music:favorites", "Favorites", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_PLAYLISTS, "music:playlists", "Playlists", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_QUEUE, "music:queue", "Playback Queue", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_ALBUM_TRACKS, "music:album_tracks", "Album Tracks", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_LYRICS, "music:lyrics", "Music Lyrics", false, ShortcutRouteCap::NONE},
    {RouteId::MUSIC_INFO, "music:info", "Track Info", false, ShortcutRouteCap::NONE},
    {RouteId::REMOTE_DEVICES, "remote:devices", "Remote Devices", false, ShortcutRouteCap::NONE},
    {RouteId::TOOLS_STOPWATCH, "tools:stopwatch", "Chronograph", false, ShortcutRouteCap::ROUND},
    {RouteId::TOOLS_LEVEL, "tools:level", "Bubble Level", false, ShortcutRouteCap::IMU},
    {RouteId::TOOLS_FLASHLIGHT, "tools:flashlight", "Flashlight", false, ShortcutRouteCap::NONE},
    {RouteId::TOOLS_CALCULATOR, "tools:calculator", "Calculator", false, ShortcutRouteCap::NONE},
    {RouteId::TOOLS_DICE, "tools:dice", "Dice Roll", false, ShortcutRouteCap::NONE},
    {RouteId::TOOLS_COIN_FLIP, "tools:coin_flip", "Coin Flip", false, ShortcutRouteCap::NONE},
    {RouteId::GAMES_MARBLES, "games:marbles", "Marbles", false, ShortcutRouteCap::IMU},
    {RouteId::GAMES_ARCHERY, "games:archery", "Archery", false, ShortcutRouteCap::IMU},
    {RouteId::GAMES_BRICKS, "games:bricks", "Bricks", false, ShortcutRouteCap::NONE},
    {RouteId::GAMES_BLOCKS, "games:blocks", "Blocks", false, ShortcutRouteCap::NO_IMU},
    {RouteId::GAMES_DROP_FOUR, "games:drop_four", "Drop Four", false, ShortcutRouteCap::NO_IMU},
    {RouteId::SETTINGS_DISPLAY, "settings:display", "Display", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_INTERFACE, "settings:interface", "Interface", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_AUDIO, "settings:audio", "Audio", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_POWER, "settings:power", "Power", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_PRESENCE, "settings:presence", "Presence", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_SYSTEM, "settings:system", "System", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_UPDATE, "settings:update", "Software Update", false, ShortcutRouteCap::NONE},
    {RouteId::SETTINGS_INFO, "settings:info", "Device Info", false, ShortcutRouteCap::NONE},
};

// Domain: device_prefs
enum class DevicePrefsField : size_t {
  PREFS_SEQ = 0,  // prefs_seq (u32)
  ACKED_BOOT_ID = 1,  // acked_boot_id (u32)
  ACKED_CLIENT_SEQ = 2,  // acked_client_seq (u32)
  WAKE_WORD_MODE = 3,  // wake_word_mode (string)
  TAP_TO_WAKE = 4,  // tap_to_wake (string)
  PICKUP_TO_WAKE = 5,  // pickup_to_wake (string)
  BATTERY_SCREEN_TIMEOUT = 6,  // battery_screen_timeout (string)
  DOCKED_SCREEN_TIMEOUT = 7,  // docked_screen_timeout (string)
  BATTERY_HIBERNATE_TIMEOUT = 8,  // battery_hibernate_timeout (string)
  AUTO_BRIGHTNESS_MODE = 9,  // auto_brightness_mode (string)
  MANUAL_BRIGHTNESS = 10,  // manual_brightness (u16)
  DAY_BRIGHTNESS = 11,  // day_brightness (u16)
  NIGHT_BRIGHTNESS = 12,  // night_brightness (u16)
  DAY_START_HOUR = 13,  // day_start_hour (u16)
  NIGHT_START_HOUR = 14,  // night_start_hour (u16)
  BEDTIME_ACTIVE = 15,  // bedtime_active (bool)
  BEDTIME_DISPLAY = 16,  // bedtime_display (string)
  BEDTIME_BRIGHTNESS = 17,  // bedtime_brightness (u16)
  BEDTIME_SCHEDULE = 18,  // bedtime_schedule (bool)
  BEDTIME_START_HOUR = 19,  // bedtime_start_hour (u16)
  BEDTIME_END_HOUR = 20,  // bedtime_end_hour (u16)
  BEDTIME_MUTE_WAKE_WORD = 21,  // bedtime_mute_wake_word (bool)
  SCREENSAVER_MODE = 22,  // screensaver_mode (string)
  SCREENSAVER_TIMEOUT = 23,  // screensaver_timeout (string)
  SCREENSAVER_STYLE = 24,  // screensaver_style (string)
  SCREENSAVER_BRIGHTNESS = 25,  // screensaver_brightness (u16)
  SCREENSAVER_CLOCK_FACE = 26,  // screensaver_clock_face (string)
  SCREENSAVER_PHOTO_CLOCK = 27,  // screensaver_photo_clock (bool)
  SCREENSAVER_CAMERA_LAYOUT = 28,  // screensaver_camera_layout (string)
  SCREENSAVER_CAMERA_CLOCK = 29,  // screensaver_camera_clock (bool)
  ACCENT_COLOR = 30,  // accent_color (string)
  THEME_COLOR_HEX = 31,  // theme_color_hex (string)
  GLASS_STYLE = 32,  // glass_style (string)
  WALLPAPER_SCRIM = 33,  // wallpaper_scrim (string)
  VA_VISUAL_PROFILE = 34,  // va_visual_profile (string)
  START_SCREEN = 35,  // start_screen (string)
  RETURN_TO_HOME_TIMEOUT = 36,  // return_to_home_timeout (string)
  NAV_BAR_OVERFLOW = 37,  // nav_bar_overflow (string)
  HOME_SCREEN_ENABLED = 38,  // home_screen_enabled (bool)
  HOME_SHOW_DATE = 39,  // home_show_date (bool)
  HOME_SHOW_TIME = 40,  // home_show_time (bool)
  HOME_SHOW_WEATHER = 41,  // home_show_weather (bool)
  HOME_SHOW_BATTERY = 42,  // home_show_battery (bool)
  HOME_CLOCK_TAP_ACTION = 43,  // home_clock_tap_action (string)
  HOME_DATE_TAP_ACTION = 44,  // home_date_tap_action (string)
  HOME_WEATHER_TAP_ACTION = 45,  // home_weather_tap_action (string)
  HOME_SUN = 46,  // home_sun (bool)
  HOME_MOON = 47,  // home_moon (bool)
  WAKE_GREETING = 48,  // wake_greeting (bool)
  WEATHER_BACKGROUND = 49,  // weather_background (bool)
  WEATHER_APP_BACKGROUND = 50,  // weather_app_background (bool)
  WEATHER_SIM_CONDITION = 51,  // weather_sim_condition (string)
  CLOCK_FACE = 52,  // clock_face (string)
  TIME_FORMAT = 53,  // time_format (string)
  SHOW_CLOCK_SECONDS = 54,  // show_clock_seconds (bool)
  CLOCK_SHOW_WEATHER = 55,  // clock_show_weather (bool)
  CLOCK_SHOW_ALARM = 56,  // clock_show_alarm (bool)
  SHOW_UTC_CLOCK = 57,  // show_utc_clock (bool)
  LOCAL_CLOCK_LABEL = 58,  // local_clock_label (string)
  WORLD_CLOCKS = 59,  // world_clocks (string)
  ALARMS_SUMMARY = 60,  // alarms_summary (string)
  CALENDAR_DEFAULT_TAB = 61,  // calendar_default_tab (string)
  CALENDAR_LOOKAHEAD_DAYS = 62,  // calendar_lookahead_days (string)
  CALENDAR_WEEK_START = 63,  // calendar_week_start (string)
  MUSIC_DEFAULT_TAB = 64,  // music_default_tab (string)
  MUSIC_AUTO_OPEN = 65,  // music_auto_open (string)
  ALBUM_ART_STYLE = 66,  // album_art_style (string)
  MUSIC_OVERLAY_STYLE = 67,  // music_overlay_style (string)
  ALBUM_SORT_ORDER = 68,  // album_sort_order (string)
  ARTIST_ALBUM_SORT_ORDER = 69,  // artist_album_sort_order (string)
  PODCAST_SORT_ORDER = 70,  // podcast_sort_order (string)
  CAMERA_DEFAULT_VIEW = 71,  // camera_default_view (string)
  CAMERA_CAROUSEL_INTERVAL = 72,  // camera_carousel_interval (string)
  CAMERA_FRAMING = 73,  // camera_framing (string)
  CAMERA_STREAM_MODE = 74,  // camera_stream_mode (string)
  CAMERA_DOORBELL_POPUP = 75,  // camera_doorbell_popup (string)
  CAMERA_HUD_TIMEOUT = 76,  // camera_hud_timeout (string)
  WAKE_SCREEN_ON_ASSIST = 77,  // wake_screen_on_assist (bool)
  WW_SENS_OKAY_NABU = 78,  // ww_sens_okay_nabu (string)
  WW_SENS_HEY_JARVIS = 79,  // ww_sens_hey_jarvis (string)
  WW_SENS_HEY_MYCROFT = 80,  // ww_sens_hey_mycroft (string)
  WW_CUTOFF_OKAY_NABU = 81,  // ww_cutoff_okay_nabu (u16)
  WW_CUTOFF_HEY_JARVIS = 82,  // ww_cutoff_hey_jarvis (u16)
  WW_CUTOFF_HEY_MYCROFT = 83,  // ww_cutoff_hey_mycroft (u16)
  ALERT_VOLUME = 84,  // alert_volume (u16)
  VOLUME_STEP_SIZE = 85,  // volume_step_size (u16)
  GAME_SOUND_EFFECTS = 86,  // game_sound_effects (bool)
  DO_NOT_DISTURB = 87,  // do_not_disturb (bool)
  DND_ALLOW_CRITICAL = 88,  // dnd_allow_critical (bool)
  NOTIFY_WAKE_POLICY = 89,  // notify_wake_policy (string)
  SETTINGS_ACCESS_POLICY = 90,  // settings_access_policy (string)
  BLE_BEACON_ENABLED = 91,  // ble_beacon_enabled (bool)
  BLE_BEACON_MODE = 92,  // ble_beacon_mode (string)
  TOOLS_ITEMS = 93,  // tools_items (csv)
  GAMES_ITEMS = 94,  // games_items (csv)
  COUNT = 95
};

enum class PrefKey : uint8_t {
  WAKE_WORD_MODE = 0,
  TAP_TO_WAKE = 1,
  PICKUP_TO_WAKE = 2,
  BATTERY_SCREEN_TIMEOUT = 3,
  DOCKED_SCREEN_TIMEOUT = 4,
  BATTERY_HIBERNATE_TIMEOUT = 5,
  SCREENSAVER_MODE = 6,
  SCREENSAVER_TIMEOUT = 7,
  SCREENSAVER_STYLE = 8,
  AUTO_BRIGHTNESS_MODE = 9,
  MANUAL_BRIGHTNESS = 10,
  DAY_BRIGHTNESS = 11,
  NIGHT_BRIGHTNESS = 12,
  DAY_START_HOUR = 13,
  NIGHT_START_HOUR = 14,
  ACCENT_COLOR = 15,
  VA_VISUAL_PROFILE = 16,
  START_SCREEN = 17,
  CLOCK_FACE = 18,
  TIME_FORMAT = 19,
  WEATHER_BACKGROUND = 20,
  HOME_SUN = 21,
  HOME_MOON = 22,
  WAKE_GREETING = 23,
  ALBUM_ART_STYLE = 24,
  MUSIC_OVERLAY_STYLE = 25,
  ALBUM_SORT_ORDER = 26,
  ARTIST_ALBUM_SORT_ORDER = 27,
  PODCAST_SORT_ORDER = 28,
  WW_SENS_OKAY_NABU = 29,
  WW_SENS_HEY_JARVIS = 30,
  WW_SENS_HEY_MYCROFT = 31,
  WAKE_SCREEN_ON_ASSIST = 32,
  ALERT_VOLUME = 33,
  VOLUME_STEP_SIZE = 34,
  GAME_SOUND_EFFECTS = 35,
  BLE_BEACON_ENABLED = 36,
  BLE_BEACON_MODE = 37,
  HOME_SCREEN_ENABLED = 38,
  RETURN_TO_HOME_TIMEOUT = 39,
  HOME_CLOCK_TAP_ACTION = 40,
  SHOW_UTC_CLOCK = 41,
  WORLD_CLOCKS = 42,
  ALARMS_SUMMARY = 43,
  LOCAL_CLOCK_LABEL = 44,
  TOOLS_ITEMS = 45,
  GAMES_ITEMS = 46,
  HOME_DATE_TAP_ACTION = 47,
  CALENDAR_LOOKAHEAD_DAYS = 48,
  CALENDAR_WEEK_START = 49,
  BEDTIME_ACTIVE = 50,
  BEDTIME_DISPLAY = 51,
  BEDTIME_SCHEDULE = 52,
  BEDTIME_START_HOUR = 53,
  BEDTIME_END_HOUR = 54,
  BEDTIME_BRIGHTNESS = 55,
  CAMERA_DEFAULT_VIEW = 56,
  CAMERA_CAROUSEL_INTERVAL = 57,
  CAMERA_FRAMING = 58,
  CAMERA_STREAM_MODE = 59,
  CAMERA_DOORBELL_POPUP = 60,
  SCREENSAVER_PHOTO_CLOCK = 61,
  WEATHER_APP_BACKGROUND = 62,
  DO_NOT_DISTURB = 63,
  MUSIC_AUTO_OPEN = 64,
  GLASS_STYLE = 65,
  HOME_SHOW_DATE = 66,
  HOME_SHOW_TIME = 67,
  HOME_SHOW_WEATHER = 68,
  HOME_WEATHER_TAP_ACTION = 69,
  HOME_SHOW_BATTERY = 70,
  SETTINGS_ACCESS_POLICY = 71,
  BEDTIME_MUTE_WAKE_WORD = 72,
  NOTIFY_WAKE_POLICY = 73,
  DND_ALLOW_CRITICAL = 74,
  SCREENSAVER_BRIGHTNESS = 75,
  WALLPAPER_SCRIM = 76,
  CALENDAR_DEFAULT_TAB = 77,
  MUSIC_DEFAULT_TAB = 78,
  CAMERA_HUD_TIMEOUT = 79,
  SHOW_CLOCK_SECONDS = 80,
  THEME_COLOR_HEX = 81,
  WW_CUTOFF_OKAY_NABU = 82,
  WW_CUTOFF_HEY_JARVIS = 83,
  WW_CUTOFF_HEY_MYCROFT = 84,
  SCREENSAVER_CLOCK_FACE = 85,
  CLOCK_SHOW_WEATHER = 86,
  CLOCK_SHOW_ALARM = 87,
  NAV_BAR_OVERFLOW = 88,
  SCREENSAVER_CAMERA_LAYOUT = 89,
  SCREENSAVER_CAMERA_CLOCK = 90,
  COUNT = 91,
};

inline constexpr std::array<const char *, 91> kPrefKeyNames = {{
    "wake_word_mode",
    "tap_to_wake",
    "pickup_to_wake",
    "battery_screen_timeout",
    "docked_screen_timeout",
    "battery_hibernate_timeout",
    "screensaver_mode",
    "screensaver_timeout",
    "screensaver_style",
    "auto_brightness_mode",
    "manual_brightness",
    "day_brightness",
    "night_brightness",
    "day_start_hour",
    "night_start_hour",
    "accent_color",
    "va_visual_profile",
    "start_screen",
    "clock_face",
    "time_format",
    "weather_background",
    "home_sun",
    "home_moon",
    "wake_greeting",
    "album_art_style",
    "music_overlay_style",
    "album_sort_order",
    "artist_album_sort_order",
    "podcast_sort_order",
    "ww_sens_okay_nabu",
    "ww_sens_hey_jarvis",
    "ww_sens_hey_mycroft",
    "wake_screen_on_assist",
    "alert_volume",
    "volume_step_size",
    "game_sound_effects",
    "ble_beacon_enabled",
    "ble_beacon_mode",
    "home_screen_enabled",
    "return_to_home_timeout",
    "home_clock_tap_action",
    "show_utc_clock",
    "world_clocks",
    "alarms_summary",
    "local_clock_label",
    "tools_items",
    "games_items",
    "home_date_tap_action",
    "calendar_lookahead_days",
    "calendar_week_start",
    "bedtime_active",
    "bedtime_display",
    "bedtime_schedule",
    "bedtime_start_hour",
    "bedtime_end_hour",
    "bedtime_brightness",
    "camera_default_view",
    "camera_carousel_interval",
    "camera_framing",
    "camera_stream_mode",
    "camera_doorbell_popup",
    "screensaver_photo_clock",
    "weather_app_background",
    "do_not_disturb",
    "music_auto_open",
    "glass_style",
    "home_show_date",
    "home_show_time",
    "home_show_weather",
    "home_weather_tap_action",
    "home_show_battery",
    "settings_access_policy",
    "bedtime_mute_wake_word",
    "notify_wake_policy",
    "dnd_allow_critical",
    "screensaver_brightness",
    "wallpaper_scrim",
    "calendar_default_tab",
    "music_default_tab",
    "camera_hud_timeout",
    "show_clock_seconds",
    "theme_color_hex",
    "ww_cutoff_okay_nabu",
    "ww_cutoff_hey_jarvis",
    "ww_cutoff_hey_mycroft",
    "screensaver_clock_face",
    "clock_show_weather",
    "clock_show_alarm",
    "nav_bar_overflow",
    "screensaver_camera_layout",
    "screensaver_camera_clock",
}};

inline constexpr const char *pref_key_name(PrefKey key) noexcept {
  const size_t idx = static_cast<size_t>(key);
  return (idx < kPrefKeyNames.size()) ? kPrefKeyNames[idx] : "";
}

inline constexpr bool find_pref_key_by_name(std::string_view name, PrefKey &out_key) noexcept {
  if (name.empty()) return false;
  for (size_t idx = 0U; idx < kPrefKeyNames.size(); ++idx) {
    if (std::string_view(kPrefKeyNames[idx]) == name) {
      out_key = static_cast<PrefKey>(idx);
      return true;
    }
  }
  return false;
}

enum class PrefContractDomain : uint8_t {
  SELECT = 0,
  SWITCH = 1,
  NUMBER = 2,
  TEXT = 3,
};

enum class PrefContractCap : uint8_t {
  ALWAYS = 0,
  IMU = 1,
  BATTERY = 2,
  BEACON_BATTERY = 3,
  HW_JPEG = 4,
};

inline constexpr std::array<std::string_view, 3> kPrefOptsWakeWordMode = {{"docked_only", "always_on", "disabled"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsWakeWordMode = {{"Docked Only", "Always On", "Disabled"}};
inline constexpr uint8_t kPrefDefaultWakeWordModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultWakeWordMode = "docked_only";
inline constexpr std::array<std::string_view, 4> kPrefOptsTapToWake = {{"single_tap", "double_tap", "docked_only", "disabled"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsTapToWake = {{"Single Tap", "Double Tap", "Docked Only", "Disabled"}};
inline constexpr uint8_t kPrefDefaultTapToWakeIdx = 2U;
inline constexpr std::string_view kPrefDefaultTapToWake = "docked_only";
inline constexpr std::array<std::string_view, 3> kPrefOptsPickupToWake = {{"always_on", "docked_only", "disabled"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsPickupToWake = {{"Always On", "Docked Only", "Disabled"}};
inline constexpr uint8_t kPrefDefaultPickupToWakeIdx = 1U;
inline constexpr std::string_view kPrefDefaultPickupToWake = "docked_only";
inline constexpr std::array<std::string_view, 6> kPrefOptsBatteryScreenTimeout = {{"10s", "15s", "30s", "1_min", "2_min", "never"}};
inline constexpr std::array<std::string_view, 6> kPrefOptLabelsBatteryScreenTimeout = {{"10s", "15s", "30s", "1 min", "2 min", "Never"}};
inline constexpr uint8_t kPrefDefaultBatteryScreenTimeoutIdx = 2U;
inline constexpr std::string_view kPrefDefaultBatteryScreenTimeout = "30s";
inline constexpr std::array<std::string_view, 8> kPrefOptsDockedScreenTimeout = {{"30s", "1_min", "2_min", "5_min", "10_min", "15_min", "30_min", "never"}};
inline constexpr std::array<std::string_view, 8> kPrefOptLabelsDockedScreenTimeout = {{"30s", "1 min", "2 min", "5 min", "10 min", "15 min", "30 min", "Never"}};
inline constexpr uint8_t kPrefDefaultDockedScreenTimeoutIdx = 7U;
inline constexpr std::string_view kPrefDefaultDockedScreenTimeout = "never";
inline constexpr std::array<std::string_view, 5> kPrefOptsBatteryHibernateTimeout = {{"5_min", "10_min", "15_min", "30_min", "disabled"}};
inline constexpr std::array<std::string_view, 5> kPrefOptLabelsBatteryHibernateTimeout = {{"5 min", "10 min", "15 min", "30 min", "Disabled"}};
inline constexpr uint8_t kPrefDefaultBatteryHibernateTimeoutIdx = 2U;
inline constexpr std::string_view kPrefDefaultBatteryHibernateTimeout = "15_min";
inline constexpr std::array<std::string_view, 3> kPrefOptsScreensaverMode = {{"docked_only", "always", "never"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsScreensaverMode = {{"Docked Only", "Always", "Never"}};
inline constexpr uint8_t kPrefDefaultScreensaverModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverMode = "docked_only";
inline constexpr std::array<std::string_view, 8> kPrefOptsScreensaverTimeout = {{"10s", "15s", "30s", "1_min", "2_min", "5_min", "10_min", "15_min"}};
inline constexpr std::array<std::string_view, 8> kPrefOptLabelsScreensaverTimeout = {{"10s", "15s", "30s", "1 min", "2 min", "5 min", "10 min", "15 min"}};
inline constexpr uint8_t kPrefDefaultScreensaverTimeoutIdx = 3U;
inline constexpr std::string_view kPrefDefaultScreensaverTimeout = "1_min";
inline constexpr std::array<std::string_view, 11> kPrefOptsScreensaverStyle = {{"clock_face", "photo_frame", "camera_view", "aurora", "starfield", "digital_rain", "fireworks", "bioluminescent_reef", "orbital_orrery", "prism_silk", "rain_on_glass"}};
inline constexpr std::array<std::string_view, 11> kPrefOptLabelsScreensaverStyle = {{"Clock Face", "Photo Frame", "Camera View", "Aurora", "Starfield", "Digital Rain", "Fireworks", "Bioluminescent Reef", "Orbital Orrery", "Prism Silk", "Rain on Glass"}};
inline constexpr uint8_t kPrefDefaultScreensaverStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverStyle = "clock_face";
inline constexpr std::array<std::string_view, 4> kPrefOptsAutoBrightnessMode = {{"disabled", "sun_synchronized", "time_schedule", "ambient_light"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsAutoBrightnessMode = {{"Disabled", "Sun Synchronized", "Time Schedule", "Ambient Light"}};
inline constexpr uint8_t kPrefDefaultAutoBrightnessModeIdx = 1U;
inline constexpr std::string_view kPrefDefaultAutoBrightnessMode = "sun_synchronized";
inline constexpr int32_t kPrefDefaultManualBrightness = 70;  // [1..100, step 1]
inline constexpr int32_t kPrefMinManualBrightness = 1;
inline constexpr int32_t kPrefMaxManualBrightness = 100;
inline constexpr int32_t kPrefStepManualBrightness = 1;
inline constexpr int32_t kPrefDefaultDayBrightness = 80;  // [1..100, step 1]
inline constexpr int32_t kPrefMinDayBrightness = 1;
inline constexpr int32_t kPrefMaxDayBrightness = 100;
inline constexpr int32_t kPrefStepDayBrightness = 1;
inline constexpr int32_t kPrefDefaultNightBrightness = 20;  // [1..100, step 1]
inline constexpr int32_t kPrefMinNightBrightness = 1;
inline constexpr int32_t kPrefMaxNightBrightness = 100;
inline constexpr int32_t kPrefStepNightBrightness = 1;
inline constexpr int32_t kPrefDefaultDayStartHour = 7;  // [0..23, step 1]
inline constexpr int32_t kPrefMinDayStartHour = 0;
inline constexpr int32_t kPrefMaxDayStartHour = 23;
inline constexpr int32_t kPrefStepDayStartHour = 1;
inline constexpr int32_t kPrefDefaultNightStartHour = 20;  // [0..23, step 1]
inline constexpr int32_t kPrefMinNightStartHour = 0;
inline constexpr int32_t kPrefMaxNightStartHour = 23;
inline constexpr int32_t kPrefStepNightStartHour = 1;
inline constexpr std::array<std::string_view, 5> kPrefOptsAccentColor = {{"steel_blue", "pink", "blue", "green", "custom"}};
inline constexpr std::array<std::string_view, 5> kPrefOptLabelsAccentColor = {{"Steel Blue", "Pink", "Blue", "Green", "Custom"}};
inline constexpr uint8_t kPrefDefaultAccentColorIdx = 0U;
inline constexpr std::string_view kPrefDefaultAccentColor = "steel_blue";
inline constexpr std::array<std::string_view, 9> kPrefOptsVaVisualProfile = {{"nebula", "solaris", "reticle", "filament", "mirage", "ridge", "bloom", "rim_aura", "jazzy"}};
inline constexpr std::array<std::string_view, 9> kPrefOptLabelsVaVisualProfile = {{"Nebula", "Solaris", "Reticle", "Filament", "Mirage", "Ridge", "Bloom", "Rim Aura", "Jazzy"}};
inline constexpr uint8_t kPrefDefaultVaVisualProfileIdx = 0U;
inline constexpr std::string_view kPrefDefaultVaVisualProfile = "nebula";
inline constexpr std::array<std::string_view, 13> kPrefOptsStartScreen = {{"home", "pinned", "time_app", "calendar", "clock_face", "media", "home_hub", "area_controls", "remote", "weather", "cameras", "games", "tools"}};
inline constexpr std::array<std::string_view, 13> kPrefOptLabelsStartScreen = {{"Home", "Pinned", "Time App", "Calendar", "Clock Face", "Media", "Home Hub", "Area Controls", "Remote", "Weather", "Cameras", "Games", "Tools"}};
inline constexpr uint8_t kPrefDefaultStartScreenIdx = 0U;
inline constexpr std::string_view kPrefDefaultStartScreen = "home";
inline constexpr std::array<std::string_view, 8> kPrefOptsClockFace = {{"minimal_digital", "split_flap", "hybrid_ring", "chronograph", "poster_stack", "nixie_tube", "word_clock", "live_weather"}};
inline constexpr std::array<std::string_view, 8> kPrefOptLabelsClockFace = {{"Minimal Digital", "Split-Flap", "Hybrid Ring", "Chronograph", "Poster Stack", "Nixie Tube", "Word Clock", "Live Weather"}};
inline constexpr uint8_t kPrefDefaultClockFaceIdx = 0U;
inline constexpr std::string_view kPrefDefaultClockFace = "minimal_digital";
inline constexpr std::array<std::string_view, 2> kPrefOptsTimeFormat = {{"12h", "24h"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsTimeFormat = {{"12-Hour (AM/PM)", "24-Hour"}};
inline constexpr uint8_t kPrefDefaultTimeFormatIdx = 0U;
inline constexpr std::string_view kPrefDefaultTimeFormat = "12h";
inline constexpr bool kPrefDefaultWeatherBackground = true;
inline constexpr bool kPrefDefaultHomeSun = true;
inline constexpr bool kPrefDefaultHomeMoon = true;
inline constexpr bool kPrefDefaultWakeGreeting = true;
inline constexpr std::array<std::string_view, 4> kPrefOptsAlbumArtStyle = {{"full_screen", "letterbox", "standard", "none"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsAlbumArtStyle = {{"Full Screen", "Letterbox", "Standard", "None"}};
inline constexpr uint8_t kPrefDefaultAlbumArtStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultAlbumArtStyle = "full_screen";
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicOverlayStyle = {{"art_only", "art_and_metadata", "always_visible"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsMusicOverlayStyle = {{"Art Only", "Art + Metadata", "Always Visible"}};
inline constexpr uint8_t kPrefDefaultMusicOverlayStyleIdx = 1U;
inline constexpr std::string_view kPrefDefaultMusicOverlayStyle = "art_and_metadata";
inline constexpr std::array<std::string_view, 3> kPrefOptsAlbumSortOrder = {{"alphabetical", "newest_on_top", "oldest_on_top"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsAlbumSortOrder = {{"Alphabetical", "Newest on Top", "Oldest on Top"}};
inline constexpr uint8_t kPrefDefaultAlbumSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultAlbumSortOrder = "alphabetical";
inline constexpr std::array<std::string_view, 3> kPrefOptsArtistAlbumSortOrder = {{"oldest_on_top", "newest_on_top", "alphabetical"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsArtistAlbumSortOrder = {{"Oldest on Top", "Newest on Top", "Alphabetical"}};
inline constexpr uint8_t kPrefDefaultArtistAlbumSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultArtistAlbumSortOrder = "oldest_on_top";
inline constexpr std::array<std::string_view, 2> kPrefOptsPodcastSortOrder = {{"newest_on_top", "oldest_on_top"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsPodcastSortOrder = {{"Newest on Top", "Oldest on Top"}};
inline constexpr uint8_t kPrefDefaultPodcastSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultPodcastSortOrder = "newest_on_top";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensOkayNabu = {{"slightly_sensitive", "moderately_sensitive", "very_sensitive", "custom"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsWwSensOkayNabu = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensOkayNabuIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensOkayNabu = "slightly_sensitive";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensHeyJarvis = {{"slightly_sensitive", "moderately_sensitive", "very_sensitive", "custom"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsWwSensHeyJarvis = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensHeyJarvisIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensHeyJarvis = "slightly_sensitive";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensHeyMycroft = {{"slightly_sensitive", "moderately_sensitive", "very_sensitive", "custom"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsWwSensHeyMycroft = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensHeyMycroftIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensHeyMycroft = "slightly_sensitive";
inline constexpr bool kPrefDefaultWakeScreenOnAssist = true;
inline constexpr int32_t kPrefDefaultAlertVolume = 80;  // [20..100, step 5]
inline constexpr int32_t kPrefMinAlertVolume = 20;
inline constexpr int32_t kPrefMaxAlertVolume = 100;
inline constexpr int32_t kPrefStepAlertVolume = 5;
inline constexpr int32_t kPrefDefaultVolumeStepSize = 5;  // [1..10, step 1]
inline constexpr int32_t kPrefMinVolumeStepSize = 1;
inline constexpr int32_t kPrefMaxVolumeStepSize = 10;
inline constexpr int32_t kPrefStepVolumeStepSize = 1;
inline constexpr bool kPrefDefaultGameSoundEffects = true;
inline constexpr bool kPrefDefaultBleBeaconEnabled = true;
inline constexpr std::array<std::string_view, 3> kPrefOptsBleBeaconMode = {{"handheld_only", "handheld_screen_off", "always"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsBleBeaconMode = {{"Handheld Only", "Handheld + Screen Off", "Always"}};
inline constexpr uint8_t kPrefDefaultBleBeaconModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultBleBeaconMode = "handheld_only";
inline constexpr bool kPrefDefaultHomeScreenEnabled = true;
inline constexpr std::array<std::string_view, 7> kPrefOptsReturnToHomeTimeout = {{"15s", "30s", "1_min", "2_min", "5_min", "10_min", "never"}};
inline constexpr std::array<std::string_view, 7> kPrefOptLabelsReturnToHomeTimeout = {{"15s", "30s", "1 min", "2 min", "5 min", "10 min", "Never"}};
inline constexpr uint8_t kPrefDefaultReturnToHomeTimeoutIdx = 1U;
inline constexpr std::string_view kPrefDefaultReturnToHomeTimeout = "30s";
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeClockTapAction = {{"time_app", "clock_face", "none"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsHomeClockTapAction = {{"Time App", "Clock Face", "None"}};
inline constexpr uint8_t kPrefDefaultHomeClockTapActionIdx = 0U;
inline constexpr std::string_view kPrefDefaultHomeClockTapAction = "time_app";
inline constexpr bool kPrefDefaultShowUtcClock = false;
inline constexpr std::string_view kPrefDefaultWorldClocks = "";
inline constexpr std::string_view kPrefDefaultAlarmsSummary = "07:00|0|1;08:30|0|2";
inline constexpr std::string_view kPrefDefaultLocalClockLabel = "";
inline constexpr std::string_view kPrefDefaultToolsItems = "stopwatch,level,flashlight,calculator,dice,coin_flip";
inline constexpr std::string_view kPrefDefaultGamesItems = "blocks,drop_four,marbles,archery,bricks";
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeDateTapAction = {{"day_view", "overview", "none"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsHomeDateTapAction = {{"Day View", "Overview", "None"}};
inline constexpr uint8_t kPrefDefaultHomeDateTapActionIdx = 1U;
inline constexpr std::string_view kPrefDefaultHomeDateTapAction = "overview";
inline constexpr std::array<std::string_view, 4> kPrefOptsCalendarLookaheadDays = {{"7", "14", "30", "60"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsCalendarLookaheadDays = {{"7 Days", "14 Days", "30 Days", "60 Days"}};
inline constexpr uint8_t kPrefDefaultCalendarLookaheadDaysIdx = 1U;
inline constexpr std::string_view kPrefDefaultCalendarLookaheadDays = "14";
inline constexpr std::array<std::string_view, 2> kPrefOptsCalendarWeekStart = {{"sunday", "monday"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsCalendarWeekStart = {{"Sunday", "Monday"}};
inline constexpr uint8_t kPrefDefaultCalendarWeekStartIdx = 0U;
inline constexpr std::string_view kPrefDefaultCalendarWeekStart = "sunday";
inline constexpr bool kPrefDefaultBedtimeActive = false;
inline constexpr std::array<std::string_view, 2> kPrefOptsBedtimeDisplay = {{"screen_off", "ambient_clock"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsBedtimeDisplay = {{"Screen Off", "Ambient Clock"}};
inline constexpr uint8_t kPrefDefaultBedtimeDisplayIdx = 1U;
inline constexpr std::string_view kPrefDefaultBedtimeDisplay = "ambient_clock";
inline constexpr bool kPrefDefaultBedtimeSchedule = false;
inline constexpr int32_t kPrefDefaultBedtimeStartHour = 22;  // [0..23, step 1]
inline constexpr int32_t kPrefMinBedtimeStartHour = 0;
inline constexpr int32_t kPrefMaxBedtimeStartHour = 23;
inline constexpr int32_t kPrefStepBedtimeStartHour = 1;
inline constexpr int32_t kPrefDefaultBedtimeEndHour = 7;  // [0..23, step 1]
inline constexpr int32_t kPrefMinBedtimeEndHour = 0;
inline constexpr int32_t kPrefMaxBedtimeEndHour = 23;
inline constexpr int32_t kPrefStepBedtimeEndHour = 1;
inline constexpr int32_t kPrefDefaultBedtimeBrightness = 5;  // [1..100, step 1]
inline constexpr int32_t kPrefMinBedtimeBrightness = 1;
inline constexpr int32_t kPrefMaxBedtimeBrightness = 100;
inline constexpr int32_t kPrefStepBedtimeBrightness = 1;
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraDefaultView = {{"grid", "single", "carousel", "pinned"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsCameraDefaultView = {{"Grid", "Single", "Carousel", "Pinned"}};
inline constexpr uint8_t kPrefDefaultCameraDefaultViewIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraDefaultView = "grid";
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraCarouselInterval = {{"10s", "15s", "30s", "60s"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsCameraCarouselInterval = {{"10s", "15s", "30s", "60s"}};
inline constexpr uint8_t kPrefDefaultCameraCarouselIntervalIdx = 1U;
inline constexpr std::string_view kPrefDefaultCameraCarouselInterval = "15s";
inline constexpr std::array<std::string_view, 2> kPrefOptsCameraFraming = {{"uncropped", "fill"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsCameraFraming = {{"Uncropped", "Fill"}};
inline constexpr uint8_t kPrefDefaultCameraFramingIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraFraming = "uncropped";
inline constexpr std::array<std::string_view, 3> kPrefOptsCameraStreamMode = {{"auto", "low_bandwidth", "snapshots"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsCameraStreamMode = {{"Auto", "Low Bandwidth", "Snapshots"}};
inline constexpr uint8_t kPrefDefaultCameraStreamModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraStreamMode = "auto";
inline constexpr std::array<std::string_view, 2> kPrefOptsCameraDoorbellPopup = {{"snapshot", "live_video"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsCameraDoorbellPopup = {{"Snapshot", "Live Video"}};
inline constexpr uint8_t kPrefDefaultCameraDoorbellPopupIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraDoorbellPopup = "snapshot";
inline constexpr bool kPrefDefaultScreensaverPhotoClock = false;
inline constexpr bool kPrefDefaultWeatherAppBackground = true;
inline constexpr bool kPrefDefaultDoNotDisturb = false;
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicAutoOpen = {{"now_playing", "lyrics", "off"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsMusicAutoOpen = {{"Now Playing", "Lyrics", "Off"}};
inline constexpr uint8_t kPrefDefaultMusicAutoOpenIdx = 0U;
inline constexpr std::string_view kPrefDefaultMusicAutoOpen = "now_playing";
inline constexpr std::array<std::string_view, 3> kPrefOptsGlassStyle = {{"auto", "clear", "dark"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsGlassStyle = {{"Auto", "Clear", "Dark"}};
inline constexpr uint8_t kPrefDefaultGlassStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultGlassStyle = "auto";
inline constexpr bool kPrefDefaultHomeShowDate = true;
inline constexpr bool kPrefDefaultHomeShowTime = true;
inline constexpr bool kPrefDefaultHomeShowWeather = true;
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeWeatherTapAction = {{"current_weather", "forecast_5d", "none"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsHomeWeatherTapAction = {{"Current Weather", "5-Day Forecast", "None"}};
inline constexpr uint8_t kPrefDefaultHomeWeatherTapActionIdx = 0U;
inline constexpr std::string_view kPrefDefaultHomeWeatherTapAction = "current_weather";
inline constexpr bool kPrefDefaultHomeShowBattery = true;
inline constexpr std::array<std::string_view, 3> kPrefOptsSettingsAccessPolicy = {{"open", "require_pin", "studio_only"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsSettingsAccessPolicy = {{"Open", "Require PIN", "Studio Only"}};
inline constexpr uint8_t kPrefDefaultSettingsAccessPolicyIdx = 0U;
inline constexpr std::string_view kPrefDefaultSettingsAccessPolicy = "open";
inline constexpr bool kPrefDefaultBedtimeMuteWakeWord = false;
inline constexpr std::array<std::string_view, 4> kPrefOptsNotifyWakePolicy = {{"always", "warning_and_critical", "critical_only", "never"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsNotifyWakePolicy = {{"Always", "Warning & Critical", "Critical Only", "Never"}};
inline constexpr uint8_t kPrefDefaultNotifyWakePolicyIdx = 0U;
inline constexpr std::string_view kPrefDefaultNotifyWakePolicy = "always";
inline constexpr bool kPrefDefaultDndAllowCritical = true;
inline constexpr int32_t kPrefDefaultScreensaverBrightness = 0;  // [0..100, step 1]
inline constexpr int32_t kPrefMinScreensaverBrightness = 0;
inline constexpr int32_t kPrefMaxScreensaverBrightness = 100;
inline constexpr int32_t kPrefStepScreensaverBrightness = 1;
inline constexpr std::array<std::string_view, 3> kPrefOptsWallpaperScrim = {{"light", "medium", "dark"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsWallpaperScrim = {{"Light", "Medium", "Dark"}};
inline constexpr uint8_t kPrefDefaultWallpaperScrimIdx = 1U;
inline constexpr std::string_view kPrefDefaultWallpaperScrim = "medium";
inline constexpr std::array<std::string_view, 4> kPrefOptsCalendarDefaultTab = {{"overview", "day", "week", "month"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsCalendarDefaultTab = {{"Overview", "Day", "Week", "Month"}};
inline constexpr uint8_t kPrefDefaultCalendarDefaultTabIdx = 0U;
inline constexpr std::string_view kPrefDefaultCalendarDefaultTab = "overview";
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicDefaultTab = {{"now_playing", "library", "queue"}};
inline constexpr std::array<std::string_view, 3> kPrefOptLabelsMusicDefaultTab = {{"Now Playing", "Library", "Queue"}};
inline constexpr uint8_t kPrefDefaultMusicDefaultTabIdx = 0U;
inline constexpr std::string_view kPrefDefaultMusicDefaultTab = "now_playing";
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraHudTimeout = {{"3s", "6s", "10s", "always_on"}};
inline constexpr std::array<std::string_view, 4> kPrefOptLabelsCameraHudTimeout = {{"3s", "6s", "10s", "Always On"}};
inline constexpr uint8_t kPrefDefaultCameraHudTimeoutIdx = 1U;
inline constexpr std::string_view kPrefDefaultCameraHudTimeout = "6s";
inline constexpr bool kPrefDefaultShowClockSeconds = true;
inline constexpr std::string_view kPrefDefaultThemeColorHex = "#3898FF";
inline constexpr int32_t kPrefDefaultWwCutoffOkayNabu = 230;  // [77..254, step 1]
inline constexpr int32_t kPrefMinWwCutoffOkayNabu = 77;
inline constexpr int32_t kPrefMaxWwCutoffOkayNabu = 254;
inline constexpr int32_t kPrefStepWwCutoffOkayNabu = 1;
inline constexpr int32_t kPrefDefaultWwCutoffHeyJarvis = 251;  // [77..254, step 1]
inline constexpr int32_t kPrefMinWwCutoffHeyJarvis = 77;
inline constexpr int32_t kPrefMaxWwCutoffHeyJarvis = 254;
inline constexpr int32_t kPrefStepWwCutoffHeyJarvis = 1;
inline constexpr int32_t kPrefDefaultWwCutoffHeyMycroft = 254;  // [77..254, step 1]
inline constexpr int32_t kPrefMinWwCutoffHeyMycroft = 77;
inline constexpr int32_t kPrefMaxWwCutoffHeyMycroft = 254;
inline constexpr int32_t kPrefStepWwCutoffHeyMycroft = 1;
inline constexpr std::array<std::string_view, 9> kPrefOptsScreensaverClockFace = {{"match_clock_face", "minimal_digital", "split_flap", "hybrid_ring", "chronograph", "poster_stack", "nixie_tube", "word_clock", "live_weather"}};
inline constexpr std::array<std::string_view, 9> kPrefOptLabelsScreensaverClockFace = {{"Match App Dock Clock Face", "Minimal Digital", "Split-Flap", "Hybrid Ring", "Chronograph", "Poster Stack", "Nixie Tube", "Word Clock", "Live Weather"}};
inline constexpr uint8_t kPrefDefaultScreensaverClockFaceIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverClockFace = "match_clock_face";
inline constexpr bool kPrefDefaultClockShowWeather = true;
inline constexpr bool kPrefDefaultClockShowAlarm = true;
inline constexpr std::array<std::string_view, 2> kPrefOptsNavBarOverflow = {{"scrollable", "more_menu"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsNavBarOverflow = {{"Scrollable", "More Menu"}};
inline constexpr uint8_t kPrefDefaultNavBarOverflowIdx = 0U;
inline constexpr std::string_view kPrefDefaultNavBarOverflow = "scrollable";
inline constexpr std::array<std::string_view, 2> kPrefOptsScreensaverCameraLayout = {{"grid", "single"}};
inline constexpr std::array<std::string_view, 2> kPrefOptLabelsScreensaverCameraLayout = {{"Grid", "Single"}};
inline constexpr uint8_t kPrefDefaultScreensaverCameraLayoutIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverCameraLayout = "grid";
inline constexpr bool kPrefDefaultScreensaverCameraClock = false;
inline constexpr std::array<std::string_view, 19> kPrefOptsWeatherSimCondition = {{"live", "clear_night", "sunny_day", "partly_cloudy_day", "partly_cloudy_night", "cloudy_day", "cloudy_night", "fog_day", "fog_night", "rainy_day", "rainy_night", "pouring_day", "pouring_night", "snow_day", "snow_night", "thunderstorm_day", "thunderstorm_night", "windy_day", "windy_night"}};
inline constexpr std::array<std::string_view, 19> kPrefOptLabelsWeatherSimCondition = {{"Live (Home Assistant)", "Clear Night", "Sunny / Clear Day", "Partly Cloudy (Day)", "Partly Cloudy (Night)", "Cloudy / Overcast (Day)", "Cloudy / Overcast (Night)", "Fog / Mist (Day)", "Fog / Mist (Night)", "Rainy (Day)", "Rainy (Night)", "Pouring / Heavy Rain (Day)", "Pouring / Heavy Rain (Night)", "Snow (Day)", "Snow (Night)", "Thunderstorm (Day)", "Thunderstorm (Night)", "Windy (Day)", "Windy (Night)"}};
inline constexpr uint8_t kPrefDefaultWeatherSimConditionIdx = 0U;
inline constexpr std::string_view kPrefDefaultWeatherSimCondition = "live";

struct PrefContractSpec {
  DevicePrefsField field;
  PrefKey pref_key;
  std::string_view key;
  PrefContractDomain domain;
  PrefContractCap capability;
  std::span<const std::string_view> options;
  std::span<const std::string_view> option_labels;
  std::string_view default_str;
  bool default_bool;
  int32_t default_int;
  uint8_t default_option_idx;
  bool has_bounds;
  int32_t min_val;
  int32_t max_val;
  int32_t step;
};

inline constexpr std::array<PrefContractSpec, 92> kPrefContractSpecs = {{
    {DevicePrefsField::WAKE_WORD_MODE, PrefKey::WAKE_WORD_MODE, "wake_word_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWakeWordMode}, std::span<const std::string_view>{kPrefOptLabelsWakeWordMode}, kPrefDefaultWakeWordMode, false, 0, kPrefDefaultWakeWordModeIdx, false, 0, 0, 0},
    {DevicePrefsField::TAP_TO_WAKE, PrefKey::TAP_TO_WAKE, "tap_to_wake", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsTapToWake}, std::span<const std::string_view>{kPrefOptLabelsTapToWake}, kPrefDefaultTapToWake, false, 2, kPrefDefaultTapToWakeIdx, false, 0, 0, 0},
    {DevicePrefsField::PICKUP_TO_WAKE, PrefKey::PICKUP_TO_WAKE, "pickup_to_wake", PrefContractDomain::SELECT, PrefContractCap::IMU, std::span<const std::string_view>{kPrefOptsPickupToWake}, std::span<const std::string_view>{kPrefOptLabelsPickupToWake}, kPrefDefaultPickupToWake, false, 1, kPrefDefaultPickupToWakeIdx, false, 0, 0, 0},
    {DevicePrefsField::BATTERY_SCREEN_TIMEOUT, PrefKey::BATTERY_SCREEN_TIMEOUT, "battery_screen_timeout", PrefContractDomain::SELECT, PrefContractCap::BATTERY, std::span<const std::string_view>{kPrefOptsBatteryScreenTimeout}, std::span<const std::string_view>{kPrefOptLabelsBatteryScreenTimeout}, kPrefDefaultBatteryScreenTimeout, false, 2, kPrefDefaultBatteryScreenTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::DOCKED_SCREEN_TIMEOUT, PrefKey::DOCKED_SCREEN_TIMEOUT, "docked_screen_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsDockedScreenTimeout}, std::span<const std::string_view>{kPrefOptLabelsDockedScreenTimeout}, kPrefDefaultDockedScreenTimeout, false, 7, kPrefDefaultDockedScreenTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::BATTERY_HIBERNATE_TIMEOUT, PrefKey::BATTERY_HIBERNATE_TIMEOUT, "battery_hibernate_timeout", PrefContractDomain::SELECT, PrefContractCap::BATTERY, std::span<const std::string_view>{kPrefOptsBatteryHibernateTimeout}, std::span<const std::string_view>{kPrefOptLabelsBatteryHibernateTimeout}, kPrefDefaultBatteryHibernateTimeout, false, 2, kPrefDefaultBatteryHibernateTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_MODE, PrefKey::SCREENSAVER_MODE, "screensaver_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverMode}, std::span<const std::string_view>{kPrefOptLabelsScreensaverMode}, kPrefDefaultScreensaverMode, false, 0, kPrefDefaultScreensaverModeIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_TIMEOUT, PrefKey::SCREENSAVER_TIMEOUT, "screensaver_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverTimeout}, std::span<const std::string_view>{kPrefOptLabelsScreensaverTimeout}, kPrefDefaultScreensaverTimeout, false, 3, kPrefDefaultScreensaverTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_STYLE, PrefKey::SCREENSAVER_STYLE, "screensaver_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverStyle}, std::span<const std::string_view>{kPrefOptLabelsScreensaverStyle}, kPrefDefaultScreensaverStyle, false, 0, kPrefDefaultScreensaverStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::AUTO_BRIGHTNESS_MODE, PrefKey::AUTO_BRIGHTNESS_MODE, "auto_brightness_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAutoBrightnessMode}, std::span<const std::string_view>{kPrefOptLabelsAutoBrightnessMode}, kPrefDefaultAutoBrightnessMode, false, 1, kPrefDefaultAutoBrightnessModeIdx, false, 0, 0, 0},
    {DevicePrefsField::MANUAL_BRIGHTNESS, PrefKey::MANUAL_BRIGHTNESS, "manual_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "70", false, kPrefDefaultManualBrightness, 0U, true, kPrefMinManualBrightness, kPrefMaxManualBrightness, kPrefStepManualBrightness},
    {DevicePrefsField::DAY_BRIGHTNESS, PrefKey::DAY_BRIGHTNESS, "day_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "80", false, kPrefDefaultDayBrightness, 0U, true, kPrefMinDayBrightness, kPrefMaxDayBrightness, kPrefStepDayBrightness},
    {DevicePrefsField::NIGHT_BRIGHTNESS, PrefKey::NIGHT_BRIGHTNESS, "night_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "20", false, kPrefDefaultNightBrightness, 0U, true, kPrefMinNightBrightness, kPrefMaxNightBrightness, kPrefStepNightBrightness},
    {DevicePrefsField::DAY_START_HOUR, PrefKey::DAY_START_HOUR, "day_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "7", false, kPrefDefaultDayStartHour, 0U, true, kPrefMinDayStartHour, kPrefMaxDayStartHour, kPrefStepDayStartHour},
    {DevicePrefsField::NIGHT_START_HOUR, PrefKey::NIGHT_START_HOUR, "night_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "20", false, kPrefDefaultNightStartHour, 0U, true, kPrefMinNightStartHour, kPrefMaxNightStartHour, kPrefStepNightStartHour},
    {DevicePrefsField::ACCENT_COLOR, PrefKey::ACCENT_COLOR, "accent_color", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAccentColor}, std::span<const std::string_view>{kPrefOptLabelsAccentColor}, kPrefDefaultAccentColor, false, 0, kPrefDefaultAccentColorIdx, false, 0, 0, 0},
    {DevicePrefsField::VA_VISUAL_PROFILE, PrefKey::VA_VISUAL_PROFILE, "va_visual_profile", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsVaVisualProfile}, std::span<const std::string_view>{kPrefOptLabelsVaVisualProfile}, kPrefDefaultVaVisualProfile, false, 0, kPrefDefaultVaVisualProfileIdx, false, 0, 0, 0},
    {DevicePrefsField::START_SCREEN, PrefKey::START_SCREEN, "start_screen", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsStartScreen}, std::span<const std::string_view>{kPrefOptLabelsStartScreen}, kPrefDefaultStartScreen, false, 0, kPrefDefaultStartScreenIdx, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_FACE, PrefKey::CLOCK_FACE, "clock_face", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsClockFace}, std::span<const std::string_view>{kPrefOptLabelsClockFace}, kPrefDefaultClockFace, false, 0, kPrefDefaultClockFaceIdx, false, 0, 0, 0},
    {DevicePrefsField::TIME_FORMAT, PrefKey::TIME_FORMAT, "time_format", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsTimeFormat}, std::span<const std::string_view>{kPrefOptLabelsTimeFormat}, kPrefDefaultTimeFormat, false, 0, kPrefDefaultTimeFormatIdx, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_BACKGROUND, PrefKey::WEATHER_BACKGROUND, "weather_background", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultWeatherBackground, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SUN, PrefKey::HOME_SUN, "home_sun", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeSun, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_MOON, PrefKey::HOME_MOON, "home_moon", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeMoon, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::WAKE_GREETING, PrefKey::WAKE_GREETING, "wake_greeting", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultWakeGreeting, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALBUM_ART_STYLE, PrefKey::ALBUM_ART_STYLE, "album_art_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAlbumArtStyle}, std::span<const std::string_view>{kPrefOptLabelsAlbumArtStyle}, kPrefDefaultAlbumArtStyle, false, 0, kPrefDefaultAlbumArtStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_OVERLAY_STYLE, PrefKey::MUSIC_OVERLAY_STYLE, "music_overlay_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicOverlayStyle}, std::span<const std::string_view>{kPrefOptLabelsMusicOverlayStyle}, kPrefDefaultMusicOverlayStyle, false, 1, kPrefDefaultMusicOverlayStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::ALBUM_SORT_ORDER, PrefKey::ALBUM_SORT_ORDER, "album_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAlbumSortOrder}, std::span<const std::string_view>{kPrefOptLabelsAlbumSortOrder}, kPrefDefaultAlbumSortOrder, false, 0, kPrefDefaultAlbumSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::ARTIST_ALBUM_SORT_ORDER, PrefKey::ARTIST_ALBUM_SORT_ORDER, "artist_album_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsArtistAlbumSortOrder}, std::span<const std::string_view>{kPrefOptLabelsArtistAlbumSortOrder}, kPrefDefaultArtistAlbumSortOrder, false, 0, kPrefDefaultArtistAlbumSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::PODCAST_SORT_ORDER, PrefKey::PODCAST_SORT_ORDER, "podcast_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsPodcastSortOrder}, std::span<const std::string_view>{kPrefOptLabelsPodcastSortOrder}, kPrefDefaultPodcastSortOrder, false, 0, kPrefDefaultPodcastSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_OKAY_NABU, PrefKey::WW_SENS_OKAY_NABU, "ww_sens_okay_nabu", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensOkayNabu}, std::span<const std::string_view>{kPrefOptLabelsWwSensOkayNabu}, kPrefDefaultWwSensOkayNabu, false, 0, kPrefDefaultWwSensOkayNabuIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_HEY_JARVIS, PrefKey::WW_SENS_HEY_JARVIS, "ww_sens_hey_jarvis", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensHeyJarvis}, std::span<const std::string_view>{kPrefOptLabelsWwSensHeyJarvis}, kPrefDefaultWwSensHeyJarvis, false, 0, kPrefDefaultWwSensHeyJarvisIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_HEY_MYCROFT, PrefKey::WW_SENS_HEY_MYCROFT, "ww_sens_hey_mycroft", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensHeyMycroft}, std::span<const std::string_view>{kPrefOptLabelsWwSensHeyMycroft}, kPrefDefaultWwSensHeyMycroft, false, 0, kPrefDefaultWwSensHeyMycroftIdx, false, 0, 0, 0},
    {DevicePrefsField::WAKE_SCREEN_ON_ASSIST, PrefKey::WAKE_SCREEN_ON_ASSIST, "wake_screen_on_assist", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultWakeScreenOnAssist, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALERT_VOLUME, PrefKey::ALERT_VOLUME, "alert_volume", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "80", false, kPrefDefaultAlertVolume, 0U, true, kPrefMinAlertVolume, kPrefMaxAlertVolume, kPrefStepAlertVolume},
    {DevicePrefsField::VOLUME_STEP_SIZE, PrefKey::VOLUME_STEP_SIZE, "volume_step_size", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "5", false, kPrefDefaultVolumeStepSize, 0U, true, kPrefMinVolumeStepSize, kPrefMaxVolumeStepSize, kPrefStepVolumeStepSize},
    {DevicePrefsField::GAME_SOUND_EFFECTS, PrefKey::GAME_SOUND_EFFECTS, "game_sound_effects", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultGameSoundEffects, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::BLE_BEACON_ENABLED, PrefKey::BLE_BEACON_ENABLED, "ble_beacon_enabled", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultBleBeaconEnabled, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::BLE_BEACON_MODE, PrefKey::BLE_BEACON_MODE, "ble_beacon_mode", PrefContractDomain::SELECT, PrefContractCap::BEACON_BATTERY, std::span<const std::string_view>{kPrefOptsBleBeaconMode}, std::span<const std::string_view>{kPrefOptLabelsBleBeaconMode}, kPrefDefaultBleBeaconMode, false, 0, kPrefDefaultBleBeaconModeIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SCREEN_ENABLED, PrefKey::HOME_SCREEN_ENABLED, "home_screen_enabled", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeScreenEnabled, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::RETURN_TO_HOME_TIMEOUT, PrefKey::RETURN_TO_HOME_TIMEOUT, "return_to_home_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsReturnToHomeTimeout}, std::span<const std::string_view>{kPrefOptLabelsReturnToHomeTimeout}, kPrefDefaultReturnToHomeTimeout, false, 1, kPrefDefaultReturnToHomeTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_CLOCK_TAP_ACTION, PrefKey::HOME_CLOCK_TAP_ACTION, "home_clock_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeClockTapAction}, std::span<const std::string_view>{kPrefOptLabelsHomeClockTapAction}, kPrefDefaultHomeClockTapAction, false, 0, kPrefDefaultHomeClockTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::SHOW_UTC_CLOCK, PrefKey::SHOW_UTC_CLOCK, "show_utc_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultShowUtcClock, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WORLD_CLOCKS, PrefKey::WORLD_CLOCKS, "world_clocks", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultWorldClocks, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALARMS_SUMMARY, PrefKey::ALARMS_SUMMARY, "alarms_summary", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultAlarmsSummary, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::LOCAL_CLOCK_LABEL, PrefKey::LOCAL_CLOCK_LABEL, "local_clock_label", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultLocalClockLabel, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::TOOLS_ITEMS, PrefKey::TOOLS_ITEMS, "tools_items", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultToolsItems, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::GAMES_ITEMS, PrefKey::GAMES_ITEMS, "games_items", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultGamesItems, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_DATE_TAP_ACTION, PrefKey::HOME_DATE_TAP_ACTION, "home_date_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeDateTapAction}, std::span<const std::string_view>{kPrefOptLabelsHomeDateTapAction}, kPrefDefaultHomeDateTapAction, false, 1, kPrefDefaultHomeDateTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::CALENDAR_LOOKAHEAD_DAYS, PrefKey::CALENDAR_LOOKAHEAD_DAYS, "calendar_lookahead_days", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCalendarLookaheadDays}, std::span<const std::string_view>{kPrefOptLabelsCalendarLookaheadDays}, kPrefDefaultCalendarLookaheadDays, false, 1, kPrefDefaultCalendarLookaheadDaysIdx, false, 0, 0, 0},
    {DevicePrefsField::CALENDAR_WEEK_START, PrefKey::CALENDAR_WEEK_START, "calendar_week_start", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCalendarWeekStart}, std::span<const std::string_view>{kPrefOptLabelsCalendarWeekStart}, kPrefDefaultCalendarWeekStart, false, 0, kPrefDefaultCalendarWeekStartIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_ACTIVE, PrefKey::BEDTIME_ACTIVE, "bedtime_active", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeActive, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_DISPLAY, PrefKey::BEDTIME_DISPLAY, "bedtime_display", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsBedtimeDisplay}, std::span<const std::string_view>{kPrefOptLabelsBedtimeDisplay}, kPrefDefaultBedtimeDisplay, false, 1, kPrefDefaultBedtimeDisplayIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_SCHEDULE, PrefKey::BEDTIME_SCHEDULE, "bedtime_schedule", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeSchedule, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_START_HOUR, PrefKey::BEDTIME_START_HOUR, "bedtime_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "22", false, kPrefDefaultBedtimeStartHour, 0U, true, kPrefMinBedtimeStartHour, kPrefMaxBedtimeStartHour, kPrefStepBedtimeStartHour},
    {DevicePrefsField::BEDTIME_END_HOUR, PrefKey::BEDTIME_END_HOUR, "bedtime_end_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "7", false, kPrefDefaultBedtimeEndHour, 0U, true, kPrefMinBedtimeEndHour, kPrefMaxBedtimeEndHour, kPrefStepBedtimeEndHour},
    {DevicePrefsField::BEDTIME_BRIGHTNESS, PrefKey::BEDTIME_BRIGHTNESS, "bedtime_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "5", false, kPrefDefaultBedtimeBrightness, 0U, true, kPrefMinBedtimeBrightness, kPrefMaxBedtimeBrightness, kPrefStepBedtimeBrightness},
    {DevicePrefsField::CAMERA_DEFAULT_VIEW, PrefKey::CAMERA_DEFAULT_VIEW, "camera_default_view", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraDefaultView}, std::span<const std::string_view>{kPrefOptLabelsCameraDefaultView}, kPrefDefaultCameraDefaultView, false, 0, kPrefDefaultCameraDefaultViewIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_CAROUSEL_INTERVAL, PrefKey::CAMERA_CAROUSEL_INTERVAL, "camera_carousel_interval", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraCarouselInterval}, std::span<const std::string_view>{kPrefOptLabelsCameraCarouselInterval}, kPrefDefaultCameraCarouselInterval, false, 1, kPrefDefaultCameraCarouselIntervalIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_FRAMING, PrefKey::CAMERA_FRAMING, "camera_framing", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraFraming}, std::span<const std::string_view>{kPrefOptLabelsCameraFraming}, kPrefDefaultCameraFraming, false, 0, kPrefDefaultCameraFramingIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_STREAM_MODE, PrefKey::CAMERA_STREAM_MODE, "camera_stream_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraStreamMode}, std::span<const std::string_view>{kPrefOptLabelsCameraStreamMode}, kPrefDefaultCameraStreamMode, false, 0, kPrefDefaultCameraStreamModeIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_DOORBELL_POPUP, PrefKey::CAMERA_DOORBELL_POPUP, "camera_doorbell_popup", PrefContractDomain::SELECT, PrefContractCap::HW_JPEG, std::span<const std::string_view>{kPrefOptsCameraDoorbellPopup}, std::span<const std::string_view>{kPrefOptLabelsCameraDoorbellPopup}, kPrefDefaultCameraDoorbellPopup, false, 0, kPrefDefaultCameraDoorbellPopupIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_PHOTO_CLOCK, PrefKey::SCREENSAVER_PHOTO_CLOCK, "screensaver_photo_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultScreensaverPhotoClock, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_APP_BACKGROUND, PrefKey::WEATHER_APP_BACKGROUND, "weather_app_background", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultWeatherAppBackground, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::DO_NOT_DISTURB, PrefKey::DO_NOT_DISTURB, "do_not_disturb", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultDoNotDisturb, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_AUTO_OPEN, PrefKey::MUSIC_AUTO_OPEN, "music_auto_open", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicAutoOpen}, std::span<const std::string_view>{kPrefOptLabelsMusicAutoOpen}, kPrefDefaultMusicAutoOpen, false, 0, kPrefDefaultMusicAutoOpenIdx, false, 0, 0, 0},
    {DevicePrefsField::GLASS_STYLE, PrefKey::GLASS_STYLE, "glass_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsGlassStyle}, std::span<const std::string_view>{kPrefOptLabelsGlassStyle}, kPrefDefaultGlassStyle, false, 0, kPrefDefaultGlassStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_DATE, PrefKey::HOME_SHOW_DATE, "home_show_date", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowDate, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_TIME, PrefKey::HOME_SHOW_TIME, "home_show_time", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowTime, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_WEATHER, PrefKey::HOME_SHOW_WEATHER, "home_show_weather", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowWeather, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_WEATHER_TAP_ACTION, PrefKey::HOME_WEATHER_TAP_ACTION, "home_weather_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeWeatherTapAction}, std::span<const std::string_view>{kPrefOptLabelsHomeWeatherTapAction}, kPrefDefaultHomeWeatherTapAction, false, 0, kPrefDefaultHomeWeatherTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_BATTERY, PrefKey::HOME_SHOW_BATTERY, "home_show_battery", PrefContractDomain::SWITCH, PrefContractCap::BATTERY, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowBattery, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::SETTINGS_ACCESS_POLICY, PrefKey::SETTINGS_ACCESS_POLICY, "settings_access_policy", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsSettingsAccessPolicy}, std::span<const std::string_view>{kPrefOptLabelsSettingsAccessPolicy}, kPrefDefaultSettingsAccessPolicy, false, 0, kPrefDefaultSettingsAccessPolicyIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_MUTE_WAKE_WORD, PrefKey::BEDTIME_MUTE_WAKE_WORD, "bedtime_mute_wake_word", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeMuteWakeWord, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::NOTIFY_WAKE_POLICY, PrefKey::NOTIFY_WAKE_POLICY, "notify_wake_policy", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsNotifyWakePolicy}, std::span<const std::string_view>{kPrefOptLabelsNotifyWakePolicy}, kPrefDefaultNotifyWakePolicy, false, 0, kPrefDefaultNotifyWakePolicyIdx, false, 0, 0, 0},
    {DevicePrefsField::DND_ALLOW_CRITICAL, PrefKey::DND_ALLOW_CRITICAL, "dnd_allow_critical", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultDndAllowCritical, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_BRIGHTNESS, PrefKey::SCREENSAVER_BRIGHTNESS, "screensaver_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", false, kPrefDefaultScreensaverBrightness, 0U, true, kPrefMinScreensaverBrightness, kPrefMaxScreensaverBrightness, kPrefStepScreensaverBrightness},
    {DevicePrefsField::WALLPAPER_SCRIM, PrefKey::WALLPAPER_SCRIM, "wallpaper_scrim", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWallpaperScrim}, std::span<const std::string_view>{kPrefOptLabelsWallpaperScrim}, kPrefDefaultWallpaperScrim, false, 1, kPrefDefaultWallpaperScrimIdx, false, 0, 0, 0},
    {DevicePrefsField::CALENDAR_DEFAULT_TAB, PrefKey::CALENDAR_DEFAULT_TAB, "calendar_default_tab", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCalendarDefaultTab}, std::span<const std::string_view>{kPrefOptLabelsCalendarDefaultTab}, kPrefDefaultCalendarDefaultTab, false, 0, kPrefDefaultCalendarDefaultTabIdx, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_DEFAULT_TAB, PrefKey::MUSIC_DEFAULT_TAB, "music_default_tab", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicDefaultTab}, std::span<const std::string_view>{kPrefOptLabelsMusicDefaultTab}, kPrefDefaultMusicDefaultTab, false, 0, kPrefDefaultMusicDefaultTabIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_HUD_TIMEOUT, PrefKey::CAMERA_HUD_TIMEOUT, "camera_hud_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraHudTimeout}, std::span<const std::string_view>{kPrefOptLabelsCameraHudTimeout}, kPrefDefaultCameraHudTimeout, false, 1, kPrefDefaultCameraHudTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SHOW_CLOCK_SECONDS, PrefKey::SHOW_CLOCK_SECONDS, "show_clock_seconds", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultShowClockSeconds, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::THEME_COLOR_HEX, PrefKey::THEME_COLOR_HEX, "theme_color_hex", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, kPrefDefaultThemeColorHex, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WW_CUTOFF_OKAY_NABU, PrefKey::WW_CUTOFF_OKAY_NABU, "ww_cutoff_okay_nabu", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "230", false, kPrefDefaultWwCutoffOkayNabu, 0U, true, kPrefMinWwCutoffOkayNabu, kPrefMaxWwCutoffOkayNabu, kPrefStepWwCutoffOkayNabu},
    {DevicePrefsField::WW_CUTOFF_HEY_JARVIS, PrefKey::WW_CUTOFF_HEY_JARVIS, "ww_cutoff_hey_jarvis", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "251", false, kPrefDefaultWwCutoffHeyJarvis, 0U, true, kPrefMinWwCutoffHeyJarvis, kPrefMaxWwCutoffHeyJarvis, kPrefStepWwCutoffHeyJarvis},
    {DevicePrefsField::WW_CUTOFF_HEY_MYCROFT, PrefKey::WW_CUTOFF_HEY_MYCROFT, "ww_cutoff_hey_mycroft", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "254", false, kPrefDefaultWwCutoffHeyMycroft, 0U, true, kPrefMinWwCutoffHeyMycroft, kPrefMaxWwCutoffHeyMycroft, kPrefStepWwCutoffHeyMycroft},
    {DevicePrefsField::SCREENSAVER_CLOCK_FACE, PrefKey::SCREENSAVER_CLOCK_FACE, "screensaver_clock_face", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverClockFace}, std::span<const std::string_view>{kPrefOptLabelsScreensaverClockFace}, kPrefDefaultScreensaverClockFace, false, 0, kPrefDefaultScreensaverClockFaceIdx, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_SHOW_WEATHER, PrefKey::CLOCK_SHOW_WEATHER, "clock_show_weather", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultClockShowWeather, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_SHOW_ALARM, PrefKey::CLOCK_SHOW_ALARM, "clock_show_alarm", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "1", kPrefDefaultClockShowAlarm, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::NAV_BAR_OVERFLOW, PrefKey::NAV_BAR_OVERFLOW, "nav_bar_overflow", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsNavBarOverflow}, std::span<const std::string_view>{kPrefOptLabelsNavBarOverflow}, kPrefDefaultNavBarOverflow, false, 0, kPrefDefaultNavBarOverflowIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_CAMERA_LAYOUT, PrefKey::SCREENSAVER_CAMERA_LAYOUT, "screensaver_camera_layout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverCameraLayout}, std::span<const std::string_view>{kPrefOptLabelsScreensaverCameraLayout}, kPrefDefaultScreensaverCameraLayout, false, 0, kPrefDefaultScreensaverCameraLayoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_CAMERA_CLOCK, PrefKey::SCREENSAVER_CAMERA_CLOCK, "screensaver_camera_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, std::span<const std::string_view>{}, "0", kPrefDefaultScreensaverCameraClock, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_SIM_CONDITION, PrefKey::COUNT, "weather_sim_condition", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWeatherSimCondition}, std::span<const std::string_view>{kPrefOptLabelsWeatherSimCondition}, kPrefDefaultWeatherSimCondition, false, 0, kPrefDefaultWeatherSimConditionIdx, false, 0, 0, 0},
}};

inline constexpr const PrefContractSpec *find_pref_contract(std::string_view key) noexcept {
  for (const auto &spec : kPrefContractSpecs) {
    if (spec.key == key) return &spec;
  }
  return nullptr;
}

inline constexpr const PrefContractSpec *find_pref_contract(DevicePrefsField field) noexcept {
  for (const auto &spec : kPrefContractSpecs) {
    if (spec.field == field) return &spec;
  }
  return nullptr;
}

inline constexpr const PrefContractSpec *find_pref_contract(PrefKey key) noexcept {
  const size_t idx = static_cast<size_t>(key);
  return (idx < 91U) ? &kPrefContractSpecs[idx] : nullptr;
}

inline constexpr int find_pref_option_index(std::span<const std::string_view> options,
                                            std::string_view value) noexcept {
  for (size_t i = 0; i < options.size(); ++i) {
    if (options[i] == value) return static_cast<int>(i);
  }
  return -1;
}

inline constexpr int find_pref_option_index(const PrefContractSpec &spec,
                                            std::string_view value) noexcept {
  return find_pref_option_index(spec.options, value);
}

inline constexpr std::string_view pref_option_at_clamped(std::span<const std::string_view> options,
                                                         size_t idx,
                                                         size_t fallback = 0U) noexcept {
  if (options.empty()) return {};
  if (idx < options.size()) return options[idx];
  return options[(fallback < options.size()) ? fallback : 0U];
}

inline constexpr std::string_view pref_option_at_clamped(const PrefContractSpec &spec,
                                                         size_t idx) noexcept {
  return pref_option_at_clamped(spec.options, idx, spec.default_option_idx);
}

inline constexpr std::string_view pref_option_label(std::span<const std::string_view> labels,
                                                    size_t idx,
                                                    size_t fallback = 0U) noexcept {
  return pref_option_at_clamped(labels, idx, fallback);
}

inline constexpr const char *pref_option_label_cstr(std::span<const std::string_view> labels,
                                                    size_t idx,
                                                    size_t fallback = 0U) noexcept {
  const std::string_view sv = pref_option_at_clamped(labels, idx, fallback);
  return sv.empty() ? "" : sv.data();
}

inline constexpr std::string_view pref_option_label(const PrefContractSpec &spec,
                                                    size_t idx) noexcept {
  return pref_option_at_clamped(spec.option_labels, idx, spec.default_option_idx);
}

inline constexpr std::string_view pref_option_label_for_value(const PrefContractSpec &spec,
                                                              std::string_view wire_value) noexcept {
  const int idx = find_pref_option_index(spec.options, wire_value);
  return (idx >= 0) ? pref_option_label(spec, static_cast<size_t>(idx)) : wire_value;
}

inline constexpr const char *pref_option_label_cstr(PrefKey key, std::string_view wire_value) noexcept {
  const auto *spec = find_pref_contract(key);
  if (spec == nullptr) return wire_value.empty() ? "" : wire_value.data();
  const std::string_view sv = pref_option_label_for_value(*spec, wire_value);
  return sv.empty() ? "" : sv.data();
}

inline constexpr int32_t clamp_pref_number(const PrefContractSpec &spec, int32_t value) noexcept {
  if (!spec.has_bounds) return value;
  if (value < spec.min_val) return spec.min_val;
  if (value > spec.max_val) return spec.max_val;
  return value;
}

}  // namespace latter_core

namespace latter_rpc {

enum class SlotChannel : uint8_t {
  MUSIC = 0,
  AREA_LIST = 1,
  AREA_ENTITIES = 2,
  CALENDAR = 3,
  COUNT = 4,
};

}  // namespace latter_rpc
