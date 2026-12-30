#pragma once
// AUTO-GENERATED FROM protocol/latter_v1.json BY tools/gen_protocol.py — DO NOT EDIT MANUALLY.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace latter_core {

static constexpr int kProtocolContractVersion = 1;
static constexpr int kProtocolRev = 2;
static constexpr int kMinProtocolRev = 2;

// Protocol capability bitmasks (advertised in device_hello manifest['proto_caps'])
inline constexpr uint32_t kProtoCapJsonV1 = (1U << 0U);
inline constexpr uint32_t kProtoCapHkdfPin = (1U << 1U);
inline constexpr uint32_t kProtoCapIconCache = (1U << 2U);
inline constexpr uint32_t kProtoCapMultiTouch = (1U << 3U);
inline constexpr uint32_t kProtoCapCameraRoi = (1U << 4U);
inline constexpr uint32_t kProtoCapTwoWayAudio = (1U << 5U);
inline constexpr uint32_t kProtoCapGames = (1U << 6U);
inline constexpr uint32_t kFirmwareProtoCapsMask = kProtoCapJsonV1 | kProtoCapHkdfPin | kProtoCapIconCache | kProtoCapMultiTouch | kProtoCapTwoWayAudio;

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
inline constexpr int kLimitIntercomCallIdMaxBytes = 24;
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

// Domain: area_telemetry
enum class AreaTelemetryField : size_t {
  AREA_ID = 0,  // area_id (string)
  AREA_NAME = 1,  // area_name (string)
  BLE_CLOSEST_PROXY = 2,  // ble_closest_proxy (string)
  AVAILABLE_DOMAINS = 3,  // available_domains (csv)
  AREA_TEMP = 4,  // area_temp (string)
  AREA_HUMIDITY = 5,  // area_humidity (string)
  LIGHTS_ON = 6,  // lights_on (u16)
  COVERS_OPEN = 7,  // covers_open (u16)
  AREA_CLIMATES_SUMMARY = 8,  // area_climates_summary (array)
  AREA_ICON = 9,  // area_icon (string)
  AREA_AMBIENT_LIGHT = 10,  // area_ambient_light (string)
  COUNT = 11
};

// Domain: device_media_urls
enum class DeviceMediaUrlsField : size_t {
  WALLPAPER_URL = 0,  // wallpaper_url (url)
  SCREENSAVER_PHOTO_URL = 1,  // screensaver_photo_url (url)
  COUNT = 2
};

// Domain: device_runtime_config
enum class DeviceRuntimeConfigField : size_t {
  SITE_ID = 0,  // site_id (string)
  ACTIVITY_CARD = 1,  // activity_card (bool)
  ACTIVITY_SOURCES = 2,  // activity_sources (csv)
  SECURITY_PIN_POLICY = 3,  // security_pin_policy (string)
  HOME_CATEGORIES = 4,  // home_categories (csv)
  LOCAL_TZ_INFO = 5,  // local_tz_info (object)
  WORLD_CLOCKS_SUMMARY = 6,  // world_clocks_summary (array)
  COUNT = 7
};

// Domain: home_hub_catalog
enum class HomeHubCatalogField : size_t {
  CHUNK_INDEX = 0,  // chunk_index (u16)
  CHUNK_COUNT = 1,  // chunk_count (u16)
  ALARMS_META = 2,  // alarms_meta (array)
  THERMOSTATS_META = 3,  // thermostats_meta (array)
  LOCKS_META = 4,  // locks_meta (array)
  GARAGES_META = 5,  // garages_meta (array)
  VACUUMS_META = 6,  // vacuums_meta (array)
  BROADCAST_PHRASES = 7,  // broadcast_phrases (array)
  COUNT = 8
};

// Domain: home_hub_live
enum class HomeHubLiveField : size_t {
  CATALOG_REV = 0,  // catalog_rev (u32)
  ALARMS_STATE = 1,  // alarms_state (array)
  THERMOSTATS_STATE = 2,  // thermostats_state (array)
  LOCKS_STATE = 3,  // locks_state (array)
  GARAGES_STATE = 4,  // garages_state (array)
  VACUUMS_STATE = 5,  // vacuums_state (array)
  COUNT = 6
};

// Domain: cameras_catalog
enum class CamerasCatalogField : size_t {
  CHUNK_INDEX = 0,  // chunk_index (u16)
  CHUNK_COUNT = 1,  // chunk_count (u16)
  CAMERA_SNAPSHOT_URL = 2,  // camera_snapshot_url (url)
  CAMERA_STREAM_URL = 3,  // camera_stream_url (url)
  CAMERAS_SUMMARY = 4,  // cameras_summary (array)
  DOORBELL_REPLY_PHRASES = 5,  // doorbell_reply_phrases (array)
  SCREENSAVER_CAMERAS = 6,  // screensaver_cameras (string)
  COUNT = 7
};

// Domain: intercom_call
enum class IntercomCallField : size_t {
  CALL_ID = 0,  // call_id (string)
  STATE = 1,  // state (string)
  KIND = 2,  // kind (string)
  PEER_ID = 3,  // peer_id (string)
  PEER_NAME = 4,  // peer_name (string)
  PEER_AREA = 5,  // peer_area (string)
  CAMERA_ENTITY = 6,  // camera_entity (entity_id)
  DUPLEX = 7,  // duplex (string)
  MUTED = 8,  // muted (bool)
  TALKING = 9,  // talking (bool)
  WS_URL = 10,  // ws_url (url)
  STARTED_AT = 11,  // started_at (u32)
  COUNT = 12
};

// Domain: intercom_peers
enum class IntercomPeersField : size_t {
  PEERS = 0,  // peers (array)
  COUNT = 1
};

// Domain: active_media
enum class MediaField : size_t {
  STATE = 0,  // state (string)
  TITLE = 1,  // title (string)
  ARTIST = 2,  // artist (string)
  ALBUM = 3,  // album (string)
  DURATION = 4,  // duration (f32)
  POSITION = 5,  // position (f32)
  VOLUME = 6,  // volume (f32)
  MEDIA_TYPE = 7,  // media_type (string)
  ART_URL = 8,  // art_url (url)
  ACTIVE_SPEAKER = 9,  // active_speaker (entity_id)
  SPEAKER_NAME = 10,  // speaker_name (string)
  LAST_SPEAKER = 11,  // last_speaker (entity_id)
  LOCAL_SPEAKER = 12,  // local_speaker (entity_id)
  IS_LOCAL = 13,  // is_local (bool)
  SHUFFLE = 14,  // shuffle (bool)
  REPEAT = 15,  // repeat (string)
  MUTED = 16,  // muted (bool)
  FAVORITE = 17,  // favorite (bool)
  QUEUE_COUNT = 18,  // queue_count (u16)
  MEDIA_CAPS = 19,  // media_caps (u16)
  IS_DEFAULT_SPEAKER = 20,  // is_default_speaker (bool)
  COUNT = 21
};

// Domain: remote_catalog
enum class RemoteCatalogField : size_t {
  CHUNK_INDEX = 0,  // chunk_index (u16)
  CHUNK_COUNT = 1,  // chunk_count (u16)
  TOTAL_COUNT = 2,  // total_count (u16)
  SLOTS_META = 3,  // slots_meta (array)
  COUNT = 4
};

// Domain: remote_live
enum class RemoteLiveField : size_t {
  CATALOG_REV = 0,  // catalog_rev (u32)
  ACTIVE_SLOT = 1,  // active_slot (u16)
  CONFIGURED_COUNT = 2,  // configured_count (u16)
  SLOT_STATES = 3,  // slot_states (string)
  VOL_TARGET_NAME = 4,  // vol_target_name (string)
  VOL_PCT = 5,  // vol_pct (f32)
  VOL_MUTED = 6,  // vol_muted (bool)
  VOL_CAPS = 7,  // vol_caps (u16)
  REMOTE_CAPS = 8,  // remote_caps (u16)
  SESSION_ACTIVE = 9,  // session_active (bool)
  COUNT = 10
};

// Domain: weather_forecast
enum class WeatherField : size_t {
  CONDITION = 0,  // condition (string)
  TEMPERATURE = 1,  // temperature (f32)
  HUMIDITY = 2,  // humidity (f32)
  WIND_SPEED = 3,  // wind_speed (f32)
  WIND_BEARING = 4,  // wind_bearing (f32)
  HIGH = 5,  // high (f32)
  LOW = 6,  // low (f32)
  FORECAST_5D = 7,  // forecast_5d (array)
  SUN_STATE = 8,  // sun_state (string)
  SUN_ELEVATION = 9,  // sun_elevation (f32)
  SUN_AZIMUTH = 10,  // sun_azimuth (f32)
  SUN_NEXT_RISING = 11,  // sun_next_rising (string)
  SUN_NEXT_SETTING = 12,  // sun_next_setting (string)
  MOON_PHASE = 13,  // moon_phase (string)
  TEMP_UNIT = 14,  // temp_unit (string)
  COUNT = 15
};

// Domain: calendar_agenda
enum class CalendarField : size_t {
  SUMMARY = 0,  // summary (array)
  EVENT_COUNT = 1,  // count (u16)
  CALENDARS_META = 2,  // calendars_meta (array)
  LOCATIONS_CATALOG = 3,  // locations_catalog (array)
  COUNT = 4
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
  DOCKED_IDLE_TIMEOUT = 7,  // docked_idle_timeout (string)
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
  SCREENSAVER_STYLE = 23,  // screensaver_style (string)
  SCREENSAVER_BRIGHTNESS = 24,  // screensaver_brightness (u16)
  SCREENSAVER_CLOCK_FACE = 25,  // screensaver_clock_face (string)
  SCREENSAVER_PHOTO_CLOCK = 26,  // screensaver_photo_clock (bool)
  SCREENSAVER_CAMERA_LAYOUT = 27,  // screensaver_camera_layout (string)
  SCREENSAVER_CAMERA_CLOCK = 28,  // screensaver_camera_clock (bool)
  ACCENT_COLOR = 29,  // accent_color (string)
  THEME_COLOR_HEX = 30,  // theme_color_hex (string)
  GLASS_STYLE = 31,  // glass_style (string)
  WALLPAPER_SCRIM = 32,  // wallpaper_scrim (string)
  VA_VISUAL_PROFILE = 33,  // va_visual_profile (string)
  START_SCREEN = 34,  // start_screen (string)
  RETURN_TO_HOME_TIMEOUT = 35,  // return_to_home_timeout (string)
  NAV_BAR_OVERFLOW = 36,  // nav_bar_overflow (string)
  HOME_SCREEN_ENABLED = 37,  // home_screen_enabled (bool)
  HOME_SHOW_DATE = 38,  // home_show_date (bool)
  HOME_SHOW_TIME = 39,  // home_show_time (bool)
  HOME_SHOW_WEATHER = 40,  // home_show_weather (bool)
  HOME_SHOW_BATTERY = 41,  // home_show_battery (bool)
  HOME_CLOCK_TAP_ACTION = 42,  // home_clock_tap_action (string)
  HOME_DATE_TAP_ACTION = 43,  // home_date_tap_action (string)
  HOME_WEATHER_TAP_ACTION = 44,  // home_weather_tap_action (string)
  HOME_SUN = 45,  // home_sun (bool)
  HOME_MOON = 46,  // home_moon (bool)
  WAKE_GREETING = 47,  // wake_greeting (bool)
  WEATHER_BACKGROUND = 48,  // weather_background (bool)
  WEATHER_APP_BACKGROUND = 49,  // weather_app_background (bool)
  WEATHER_SIM_CONDITION = 50,  // weather_sim_condition (string)
  CLOCK_FACE = 51,  // clock_face (string)
  TIME_FORMAT = 52,  // time_format (string)
  SHOW_CLOCK_SECONDS = 53,  // show_clock_seconds (bool)
  CLOCK_SHOW_WEATHER = 54,  // clock_show_weather (bool)
  CLOCK_SHOW_ALARM = 55,  // clock_show_alarm (bool)
  SHOW_UTC_CLOCK = 56,  // show_utc_clock (bool)
  LOCAL_CLOCK_LABEL = 57,  // local_clock_label (string)
  WORLD_CLOCKS = 58,  // world_clocks (string)
  ALARMS_SUMMARY = 59,  // alarms_summary (string)
  CALENDAR_DEFAULT_TAB = 60,  // calendar_default_tab (string)
  CALENDAR_LOOKAHEAD_DAYS = 61,  // calendar_lookahead_days (u16)
  CALENDAR_WEEK_START = 62,  // calendar_week_start (string)
  MUSIC_DEFAULT_TAB = 63,  // music_default_tab (string)
  MUSIC_AUTO_OPEN = 64,  // music_auto_open (string)
  ALBUM_ART_STYLE = 65,  // album_art_style (string)
  MUSIC_OVERLAY_STYLE = 66,  // music_overlay_style (string)
  ALBUM_SORT_ORDER = 67,  // album_sort_order (string)
  ARTIST_ALBUM_SORT_ORDER = 68,  // artist_album_sort_order (string)
  PODCAST_SORT_ORDER = 69,  // podcast_sort_order (string)
  CAMERA_DEFAULT_VIEW = 70,  // camera_default_view (string)
  CAMERA_CAROUSEL_INTERVAL = 71,  // camera_carousel_interval (string)
  CAMERA_FRAMING = 72,  // camera_framing (string)
  CAMERA_STREAM_MODE = 73,  // camera_stream_mode (string)
  CAMERA_DOORBELL_POPUP = 74,  // camera_doorbell_popup (string)
  CAMERA_HUD_TIMEOUT = 75,  // camera_hud_timeout (string)
  WAKE_SCREEN_ON_ASSIST = 76,  // wake_screen_on_assist (bool)
  WW_SENS_OKAY_NABU = 77,  // ww_sens_okay_nabu (string)
  WW_SENS_HEY_JARVIS = 78,  // ww_sens_hey_jarvis (string)
  WW_SENS_HEY_MYCROFT = 79,  // ww_sens_hey_mycroft (string)
  WW_CUTOFF_OKAY_NABU = 80,  // ww_cutoff_okay_nabu (u16)
  WW_CUTOFF_HEY_JARVIS = 81,  // ww_cutoff_hey_jarvis (u16)
  WW_CUTOFF_HEY_MYCROFT = 82,  // ww_cutoff_hey_mycroft (u16)
  ALERT_VOLUME = 83,  // alert_volume (u16)
  VOLUME_STEP_SIZE = 84,  // volume_step_size (u16)
  GAME_SOUND_EFFECTS = 85,  // game_sound_effects (bool)
  DO_NOT_DISTURB = 86,  // do_not_disturb (bool)
  DND_ALLOW_CRITICAL = 87,  // dnd_allow_critical (bool)
  NOTIFY_WAKE_POLICY = 88,  // notify_wake_policy (string)
  SETTINGS_ACCESS_POLICY = 89,  // settings_access_policy (string)
  BLE_BEACON_ENABLED = 90,  // ble_beacon_enabled (bool)
  BLE_BEACON_MODE = 91,  // ble_beacon_mode (string)
  TOOLS_ITEMS = 92,  // tools_items (csv)
  GAMES_ITEMS = 93,  // games_items (csv)
  COUNT = 94
};

// Domain: device_prefs_patch
enum class DevicePrefsPatchField : size_t {
  PREFS_SEQ = 0,  // prefs_seq (u32)
  ACKED_BOOT_ID = 1,  // acked_boot_id (u32)
  ACKED_CLIENT_SEQ = 2,  // acked_client_seq (u32)
  CHANGES = 3,  // changes (object)
  COUNT = 4
};

// Domain: shortcuts
enum class ShortcutsField : size_t {
  CHUNK_INDEX = 0,  // chunk_index (u16)
  CHUNK_COUNT = 1,  // chunk_count (u16)
  DOCK_ITEMS = 2,  // dock_items (array)
  PINNED_TOTAL = 3,  // pinned_total (u16)
  PINNED_ITEMS = 4,  // pinned_items (array)
  PINNED_PAGE_TITLES = 5,  // pinned_page_titles (object)
  COUNT = 6
};

// Domain: icon_pack
enum class IconPackField : size_t {
  ICONS = 0,  // icons (object)
  COUNT = 1
};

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

inline constexpr std::array<std::string_view, 3> kPrefOptsWakeWordMode = {{"Docked Only", "Always On", "Disabled"}};
inline constexpr uint8_t kPrefDefaultWakeWordModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultWakeWordMode = "Docked Only";
inline constexpr std::array<std::string_view, 4> kPrefOptsTapToWake = {{"Single Tap", "Double Tap", "Docked Only", "Disabled"}};
inline constexpr uint8_t kPrefDefaultTapToWakeIdx = 2U;
inline constexpr std::string_view kPrefDefaultTapToWake = "Docked Only";
inline constexpr std::array<std::string_view, 3> kPrefOptsPickupToWake = {{"Always On", "Docked Only", "Disabled"}};
inline constexpr uint8_t kPrefDefaultPickupToWakeIdx = 1U;
inline constexpr std::string_view kPrefDefaultPickupToWake = "Docked Only";
inline constexpr std::array<std::string_view, 6> kPrefOptsBatteryScreenTimeout = {{"10s", "15s", "30s", "1 min", "2 min", "Never"}};
inline constexpr uint8_t kPrefDefaultBatteryScreenTimeoutIdx = 2U;
inline constexpr std::string_view kPrefDefaultBatteryScreenTimeout = "30s";
inline constexpr std::array<std::string_view, 7> kPrefOptsDockedIdleTimeout = {{"10s", "15s", "30s", "1 min", "2 min", "5 min", "Never"}};
inline constexpr uint8_t kPrefDefaultDockedIdleTimeoutIdx = 3U;
inline constexpr std::string_view kPrefDefaultDockedIdleTimeout = "1 min";
inline constexpr std::array<std::string_view, 5> kPrefOptsBatteryHibernateTimeout = {{"5 min", "10 min", "15 min", "30 min", "Disabled"}};
inline constexpr uint8_t kPrefDefaultBatteryHibernateTimeoutIdx = 2U;
inline constexpr std::string_view kPrefDefaultBatteryHibernateTimeout = "15 min";
inline constexpr std::array<std::string_view, 3> kPrefOptsScreensaverMode = {{"Docked Only", "Always", "Never"}};
inline constexpr uint8_t kPrefDefaultScreensaverModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverMode = "Docked Only";
inline constexpr std::array<std::string_view, 11> kPrefOptsScreensaverStyle = {{"Clock Face", "Photo Frame", "Camera View", "Aurora", "Starfield", "Digital Rain", "Fireworks", "Bioluminescent Reef", "Orbital Orrery", "Prism Silk", "Rain on Glass"}};
inline constexpr uint8_t kPrefDefaultScreensaverStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverStyle = "Clock Face";
inline constexpr std::array<std::string_view, 4> kPrefOptsAutoBrightnessMode = {{"Disabled", "Sun Synchronized", "Time Schedule", "Ambient Light"}};
inline constexpr uint8_t kPrefDefaultAutoBrightnessModeIdx = 1U;
inline constexpr std::string_view kPrefDefaultAutoBrightnessMode = "Sun Synchronized";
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
inline constexpr std::array<std::string_view, 5> kPrefOptsAccentColor = {{"Steel Blue", "Pink", "Blue", "Green", "Custom"}};
inline constexpr uint8_t kPrefDefaultAccentColorIdx = 0U;
inline constexpr std::string_view kPrefDefaultAccentColor = "Steel Blue";
inline constexpr std::array<std::string_view, 9> kPrefOptsVaVisualProfile = {{"Nebula", "Solaris", "Reticle", "Filament", "Mirage", "Ridge", "Bloom", "Rim Aura", "Jazzy"}};
inline constexpr uint8_t kPrefDefaultVaVisualProfileIdx = 0U;
inline constexpr std::string_view kPrefDefaultVaVisualProfile = "Nebula";
inline constexpr bool kPrefDefaultHomeScreenEnabled = true;
inline constexpr std::array<std::string_view, 13> kPrefOptsStartScreen = {{"Home", "Pinned", "Time App", "Calendar", "Clock Face", "Media", "Home Hub", "Area Controls", "Remote", "Weather", "Cameras", "Games", "Tools"}};
inline constexpr uint8_t kPrefDefaultStartScreenIdx = 0U;
inline constexpr std::string_view kPrefDefaultStartScreen = "Home";
inline constexpr std::array<std::string_view, 7> kPrefOptsReturnToHomeTimeout = {{"15s", "30s", "1 min", "2 min", "5 min", "10 min", "Never"}};
inline constexpr uint8_t kPrefDefaultReturnToHomeTimeoutIdx = 1U;
inline constexpr std::string_view kPrefDefaultReturnToHomeTimeout = "30s";
inline constexpr std::array<std::string_view, 8> kPrefOptsClockFace = {{"Minimal Digital", "Split-Flap", "Hybrid Ring", "Chronograph", "Poster Stack", "Nixie Tube", "Word Clock", "Live Weather"}};
inline constexpr uint8_t kPrefDefaultClockFaceIdx = 0U;
inline constexpr std::string_view kPrefDefaultClockFace = "Minimal Digital";
inline constexpr std::array<std::string_view, 2> kPrefOptsTimeFormat = {{"12-Hour (AM/PM)", "24-Hour"}};
inline constexpr uint8_t kPrefDefaultTimeFormatIdx = 0U;
inline constexpr std::string_view kPrefDefaultTimeFormat = "12-Hour (AM/PM)";
inline constexpr bool kPrefDefaultWeatherBackground = true;
inline constexpr bool kPrefDefaultHomeSun = true;
inline constexpr bool kPrefDefaultHomeMoon = true;
inline constexpr bool kPrefDefaultWakeGreeting = true;
inline constexpr std::array<std::string_view, 4> kPrefOptsAlbumArtStyle = {{"Full Screen", "Letterbox", "Standard", "None"}};
inline constexpr uint8_t kPrefDefaultAlbumArtStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultAlbumArtStyle = "Full Screen";
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicOverlayStyle = {{"Art Only", "Art + Metadata", "Always Visible"}};
inline constexpr uint8_t kPrefDefaultMusicOverlayStyleIdx = 1U;
inline constexpr std::string_view kPrefDefaultMusicOverlayStyle = "Art + Metadata";
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicAutoOpen = {{"Now Playing", "Lyrics", "Off"}};
inline constexpr uint8_t kPrefDefaultMusicAutoOpenIdx = 0U;
inline constexpr std::string_view kPrefDefaultMusicAutoOpen = "Now Playing";
inline constexpr std::array<std::string_view, 3> kPrefOptsAlbumSortOrder = {{"Alphabetical", "Newest on Top", "Oldest on Top"}};
inline constexpr uint8_t kPrefDefaultAlbumSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultAlbumSortOrder = "Alphabetical";
inline constexpr std::array<std::string_view, 3> kPrefOptsArtistAlbumSortOrder = {{"Oldest on Top", "Newest on Top", "Alphabetical"}};
inline constexpr uint8_t kPrefDefaultArtistAlbumSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultArtistAlbumSortOrder = "Oldest on Top";
inline constexpr std::array<std::string_view, 2> kPrefOptsPodcastSortOrder = {{"Newest on Top", "Oldest on Top"}};
inline constexpr uint8_t kPrefDefaultPodcastSortOrderIdx = 0U;
inline constexpr std::string_view kPrefDefaultPodcastSortOrder = "Newest on Top";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensOkayNabu = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensOkayNabuIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensOkayNabu = "Slightly sensitive";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensHeyJarvis = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensHeyJarvisIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensHeyJarvis = "Slightly sensitive";
inline constexpr std::array<std::string_view, 4> kPrefOptsWwSensHeyMycroft = {{"Slightly sensitive", "Moderately sensitive", "Very sensitive", "Custom"}};
inline constexpr uint8_t kPrefDefaultWwSensHeyMycroftIdx = 0U;
inline constexpr std::string_view kPrefDefaultWwSensHeyMycroft = "Slightly sensitive";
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
inline constexpr std::array<std::string_view, 3> kPrefOptsBleBeaconMode = {{"Handheld Only", "Handheld + Screen Off", "Always"}};
inline constexpr uint8_t kPrefDefaultBleBeaconModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultBleBeaconMode = "Handheld Only";
inline constexpr std::array<std::string_view, 19> kPrefOptsWeatherSimCondition = {{"Live (Home Assistant)", "Clear Night", "Sunny / Clear Day", "Partly Cloudy (Day)", "Partly Cloudy (Night)", "Cloudy / Overcast (Day)", "Cloudy / Overcast (Night)", "Fog / Mist (Day)", "Fog / Mist (Night)", "Rainy (Day)", "Rainy (Night)", "Pouring / Heavy Rain (Day)", "Pouring / Heavy Rain (Night)", "Snow (Day)", "Snow (Night)", "Thunderstorm (Day)", "Thunderstorm (Night)", "Windy (Day)", "Windy (Night)"}};
inline constexpr uint8_t kPrefDefaultWeatherSimConditionIdx = 0U;
inline constexpr std::string_view kPrefDefaultWeatherSimCondition = "Live (Home Assistant)";
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeClockTapAction = {{"Time App", "Clock Face", "None"}};
inline constexpr uint8_t kPrefDefaultHomeClockTapActionIdx = 0U;
inline constexpr std::string_view kPrefDefaultHomeClockTapAction = "Time App";
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeDateTapAction = {{"Day View", "Overview", "None"}};
inline constexpr uint8_t kPrefDefaultHomeDateTapActionIdx = 1U;
inline constexpr std::string_view kPrefDefaultHomeDateTapAction = "Overview";
inline constexpr std::string_view kPrefDefaultLocalClockLabel = "";
inline constexpr bool kPrefDefaultShowUtcClock = false;
inline constexpr std::string_view kPrefDefaultWorldClocks = "";
inline constexpr std::string_view kPrefDefaultAlarmsSummary = "07:00|0|1;08:30|0|2";
inline constexpr int32_t kPrefDefaultCalendarLookaheadDays = 30;  // [7..60, step 1]
inline constexpr int32_t kPrefMinCalendarLookaheadDays = 7;
inline constexpr int32_t kPrefMaxCalendarLookaheadDays = 60;
inline constexpr int32_t kPrefStepCalendarLookaheadDays = 1;
inline constexpr std::array<std::string_view, 2> kPrefOptsCalendarWeekStart = {{"Sunday", "Monday"}};
inline constexpr uint8_t kPrefDefaultCalendarWeekStartIdx = 0U;
inline constexpr std::string_view kPrefDefaultCalendarWeekStart = "Sunday";
inline constexpr bool kPrefDefaultBedtimeActive = false;
inline constexpr std::array<std::string_view, 2> kPrefOptsBedtimeDisplay = {{"Screen Off", "Ambient Clock"}};
inline constexpr uint8_t kPrefDefaultBedtimeDisplayIdx = 1U;
inline constexpr std::string_view kPrefDefaultBedtimeDisplay = "Ambient Clock";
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
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraDefaultView = {{"Grid", "Single", "Carousel", "Pinned"}};
inline constexpr uint8_t kPrefDefaultCameraDefaultViewIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraDefaultView = "Grid";
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraCarouselInterval = {{"10s", "15s", "30s", "60s"}};
inline constexpr uint8_t kPrefDefaultCameraCarouselIntervalIdx = 1U;
inline constexpr std::string_view kPrefDefaultCameraCarouselInterval = "15s";
inline constexpr std::array<std::string_view, 2> kPrefOptsCameraFraming = {{"Uncropped", "Fill"}};
inline constexpr uint8_t kPrefDefaultCameraFramingIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraFraming = "Uncropped";
inline constexpr std::array<std::string_view, 3> kPrefOptsCameraStreamMode = {{"Auto", "Low Bandwidth", "Snapshots"}};
inline constexpr uint8_t kPrefDefaultCameraStreamModeIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraStreamMode = "Auto";
inline constexpr std::array<std::string_view, 2> kPrefOptsCameraDoorbellPopup = {{"Snapshot", "Live Video"}};
inline constexpr uint8_t kPrefDefaultCameraDoorbellPopupIdx = 0U;
inline constexpr std::string_view kPrefDefaultCameraDoorbellPopup = "Snapshot";
inline constexpr bool kPrefDefaultScreensaverPhotoClock = false;
inline constexpr bool kPrefDefaultWeatherAppBackground = true;
inline constexpr bool kPrefDefaultDoNotDisturb = false;
inline constexpr std::array<std::string_view, 3> kPrefOptsGlassStyle = {{"Auto", "Clear", "Dark"}};
inline constexpr uint8_t kPrefDefaultGlassStyleIdx = 0U;
inline constexpr std::string_view kPrefDefaultGlassStyle = "Auto";
inline constexpr bool kPrefDefaultHomeShowDate = true;
inline constexpr bool kPrefDefaultHomeShowTime = true;
inline constexpr bool kPrefDefaultHomeShowWeather = true;
inline constexpr std::array<std::string_view, 3> kPrefOptsHomeWeatherTapAction = {{"Current Weather", "5-Day Forecast", "None"}};
inline constexpr uint8_t kPrefDefaultHomeWeatherTapActionIdx = 0U;
inline constexpr std::string_view kPrefDefaultHomeWeatherTapAction = "Current Weather";
inline constexpr bool kPrefDefaultHomeShowBattery = true;
inline constexpr std::array<std::string_view, 3> kPrefOptsSettingsAccessPolicy = {{"Open", "Require PIN", "Studio Only"}};
inline constexpr uint8_t kPrefDefaultSettingsAccessPolicyIdx = 0U;
inline constexpr std::string_view kPrefDefaultSettingsAccessPolicy = "Open";
inline constexpr bool kPrefDefaultBedtimeMuteWakeWord = false;
inline constexpr std::array<std::string_view, 4> kPrefOptsNotifyWakePolicy = {{"Always", "Warning & Critical", "Critical Only", "Never"}};
inline constexpr uint8_t kPrefDefaultNotifyWakePolicyIdx = 0U;
inline constexpr std::string_view kPrefDefaultNotifyWakePolicy = "Always";
inline constexpr bool kPrefDefaultDndAllowCritical = true;
inline constexpr int32_t kPrefDefaultScreensaverBrightness = 0;  // [0..100, step 1]
inline constexpr int32_t kPrefMinScreensaverBrightness = 0;
inline constexpr int32_t kPrefMaxScreensaverBrightness = 100;
inline constexpr int32_t kPrefStepScreensaverBrightness = 1;
inline constexpr std::array<std::string_view, 3> kPrefOptsWallpaperScrim = {{"Light", "Medium", "Dark"}};
inline constexpr uint8_t kPrefDefaultWallpaperScrimIdx = 1U;
inline constexpr std::string_view kPrefDefaultWallpaperScrim = "Medium";
inline constexpr std::array<std::string_view, 4> kPrefOptsCalendarDefaultTab = {{"Overview", "Day", "Week", "Month"}};
inline constexpr uint8_t kPrefDefaultCalendarDefaultTabIdx = 0U;
inline constexpr std::string_view kPrefDefaultCalendarDefaultTab = "Overview";
inline constexpr std::array<std::string_view, 3> kPrefOptsMusicDefaultTab = {{"Now Playing", "Library", "Queue"}};
inline constexpr uint8_t kPrefDefaultMusicDefaultTabIdx = 0U;
inline constexpr std::string_view kPrefDefaultMusicDefaultTab = "Now Playing";
inline constexpr std::array<std::string_view, 4> kPrefOptsCameraHudTimeout = {{"3s", "6s", "10s", "Always On"}};
inline constexpr uint8_t kPrefDefaultCameraHudTimeoutIdx = 1U;
inline constexpr std::string_view kPrefDefaultCameraHudTimeout = "6s";
inline constexpr bool kPrefDefaultShowClockSeconds = true;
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
inline constexpr std::array<std::string_view, 9> kPrefOptsScreensaverClockFace = {{"Match Clock Face", "Minimal Digital", "Split-Flap", "Hybrid Ring", "Chronograph", "Poster Stack", "Nixie Tube", "Word Clock", "Live Weather"}};
inline constexpr uint8_t kPrefDefaultScreensaverClockFaceIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverClockFace = "Match Clock Face";
inline constexpr bool kPrefDefaultClockShowWeather = true;
inline constexpr bool kPrefDefaultClockShowAlarm = true;
inline constexpr std::array<std::string_view, 2> kPrefOptsNavBarOverflow = {{"Scrollable", "More Menu"}};
inline constexpr uint8_t kPrefDefaultNavBarOverflowIdx = 0U;
inline constexpr std::string_view kPrefDefaultNavBarOverflow = "Scrollable";
inline constexpr std::array<std::string_view, 2> kPrefOptsScreensaverCameraLayout = {{"Grid", "Single"}};
inline constexpr uint8_t kPrefDefaultScreensaverCameraLayoutIdx = 0U;
inline constexpr std::string_view kPrefDefaultScreensaverCameraLayout = "Grid";
inline constexpr bool kPrefDefaultScreensaverCameraClock = false;

struct PrefContractSpec {
  DevicePrefsField field;
  std::string_view key;
  PrefContractDomain domain;
  PrefContractCap capability;
  std::span<const std::string_view> options;
  std::string_view default_str;
  bool default_bool;
  int32_t default_int;
  uint8_t default_option_idx;
  bool has_bounds;
  int32_t min_val;
  int32_t max_val;
  int32_t step;
};

inline constexpr std::array<PrefContractSpec, 87> kPrefContractSpecs = {{
    {DevicePrefsField::WAKE_WORD_MODE, "wake_word_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWakeWordMode}, kPrefDefaultWakeWordMode, false, 0, kPrefDefaultWakeWordModeIdx, false, 0, 0, 0},
    {DevicePrefsField::TAP_TO_WAKE, "tap_to_wake", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsTapToWake}, kPrefDefaultTapToWake, false, 2, kPrefDefaultTapToWakeIdx, false, 0, 0, 0},
    {DevicePrefsField::PICKUP_TO_WAKE, "pickup_to_wake", PrefContractDomain::SELECT, PrefContractCap::IMU, std::span<const std::string_view>{kPrefOptsPickupToWake}, kPrefDefaultPickupToWake, false, 1, kPrefDefaultPickupToWakeIdx, false, 0, 0, 0},
    {DevicePrefsField::BATTERY_SCREEN_TIMEOUT, "battery_screen_timeout", PrefContractDomain::SELECT, PrefContractCap::BATTERY, std::span<const std::string_view>{kPrefOptsBatteryScreenTimeout}, kPrefDefaultBatteryScreenTimeout, false, 2, kPrefDefaultBatteryScreenTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::DOCKED_IDLE_TIMEOUT, "docked_idle_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsDockedIdleTimeout}, kPrefDefaultDockedIdleTimeout, false, 3, kPrefDefaultDockedIdleTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::BATTERY_HIBERNATE_TIMEOUT, "battery_hibernate_timeout", PrefContractDomain::SELECT, PrefContractCap::BATTERY, std::span<const std::string_view>{kPrefOptsBatteryHibernateTimeout}, kPrefDefaultBatteryHibernateTimeout, false, 2, kPrefDefaultBatteryHibernateTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_MODE, "screensaver_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverMode}, kPrefDefaultScreensaverMode, false, 0, kPrefDefaultScreensaverModeIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_STYLE, "screensaver_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverStyle}, kPrefDefaultScreensaverStyle, false, 0, kPrefDefaultScreensaverStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::AUTO_BRIGHTNESS_MODE, "auto_brightness_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAutoBrightnessMode}, kPrefDefaultAutoBrightnessMode, false, 1, kPrefDefaultAutoBrightnessModeIdx, false, 0, 0, 0},
    {DevicePrefsField::MANUAL_BRIGHTNESS, "manual_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "70", false, kPrefDefaultManualBrightness, 0U, true, kPrefMinManualBrightness, kPrefMaxManualBrightness, kPrefStepManualBrightness},
    {DevicePrefsField::DAY_BRIGHTNESS, "day_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "80", false, kPrefDefaultDayBrightness, 0U, true, kPrefMinDayBrightness, kPrefMaxDayBrightness, kPrefStepDayBrightness},
    {DevicePrefsField::NIGHT_BRIGHTNESS, "night_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "20", false, kPrefDefaultNightBrightness, 0U, true, kPrefMinNightBrightness, kPrefMaxNightBrightness, kPrefStepNightBrightness},
    {DevicePrefsField::DAY_START_HOUR, "day_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "7", false, kPrefDefaultDayStartHour, 0U, true, kPrefMinDayStartHour, kPrefMaxDayStartHour, kPrefStepDayStartHour},
    {DevicePrefsField::NIGHT_START_HOUR, "night_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "20", false, kPrefDefaultNightStartHour, 0U, true, kPrefMinNightStartHour, kPrefMaxNightStartHour, kPrefStepNightStartHour},
    {DevicePrefsField::ACCENT_COLOR, "accent_color", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAccentColor}, kPrefDefaultAccentColor, false, 0, kPrefDefaultAccentColorIdx, false, 0, 0, 0},
    {DevicePrefsField::VA_VISUAL_PROFILE, "va_visual_profile", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsVaVisualProfile}, kPrefDefaultVaVisualProfile, false, 0, kPrefDefaultVaVisualProfileIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SCREEN_ENABLED, "home_screen_enabled", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeScreenEnabled, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::START_SCREEN, "start_screen", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsStartScreen}, kPrefDefaultStartScreen, false, 0, kPrefDefaultStartScreenIdx, false, 0, 0, 0},
    {DevicePrefsField::RETURN_TO_HOME_TIMEOUT, "return_to_home_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsReturnToHomeTimeout}, kPrefDefaultReturnToHomeTimeout, false, 1, kPrefDefaultReturnToHomeTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_FACE, "clock_face", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsClockFace}, kPrefDefaultClockFace, false, 0, kPrefDefaultClockFaceIdx, false, 0, 0, 0},
    {DevicePrefsField::TIME_FORMAT, "time_format", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsTimeFormat}, kPrefDefaultTimeFormat, false, 0, kPrefDefaultTimeFormatIdx, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_BACKGROUND, "weather_background", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultWeatherBackground, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SUN, "home_sun", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeSun, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_MOON, "home_moon", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeMoon, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::WAKE_GREETING, "wake_greeting", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultWakeGreeting, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALBUM_ART_STYLE, "album_art_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAlbumArtStyle}, kPrefDefaultAlbumArtStyle, false, 0, kPrefDefaultAlbumArtStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_OVERLAY_STYLE, "music_overlay_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicOverlayStyle}, kPrefDefaultMusicOverlayStyle, false, 1, kPrefDefaultMusicOverlayStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_AUTO_OPEN, "music_auto_open", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicAutoOpen}, kPrefDefaultMusicAutoOpen, false, 0, kPrefDefaultMusicAutoOpenIdx, false, 0, 0, 0},
    {DevicePrefsField::ALBUM_SORT_ORDER, "album_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsAlbumSortOrder}, kPrefDefaultAlbumSortOrder, false, 0, kPrefDefaultAlbumSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::ARTIST_ALBUM_SORT_ORDER, "artist_album_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsArtistAlbumSortOrder}, kPrefDefaultArtistAlbumSortOrder, false, 0, kPrefDefaultArtistAlbumSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::PODCAST_SORT_ORDER, "podcast_sort_order", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsPodcastSortOrder}, kPrefDefaultPodcastSortOrder, false, 0, kPrefDefaultPodcastSortOrderIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_OKAY_NABU, "ww_sens_okay_nabu", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensOkayNabu}, kPrefDefaultWwSensOkayNabu, false, 0, kPrefDefaultWwSensOkayNabuIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_HEY_JARVIS, "ww_sens_hey_jarvis", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensHeyJarvis}, kPrefDefaultWwSensHeyJarvis, false, 0, kPrefDefaultWwSensHeyJarvisIdx, false, 0, 0, 0},
    {DevicePrefsField::WW_SENS_HEY_MYCROFT, "ww_sens_hey_mycroft", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWwSensHeyMycroft}, kPrefDefaultWwSensHeyMycroft, false, 0, kPrefDefaultWwSensHeyMycroftIdx, false, 0, 0, 0},
    {DevicePrefsField::WAKE_SCREEN_ON_ASSIST, "wake_screen_on_assist", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultWakeScreenOnAssist, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALERT_VOLUME, "alert_volume", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "80", false, kPrefDefaultAlertVolume, 0U, true, kPrefMinAlertVolume, kPrefMaxAlertVolume, kPrefStepAlertVolume},
    {DevicePrefsField::VOLUME_STEP_SIZE, "volume_step_size", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "5", false, kPrefDefaultVolumeStepSize, 0U, true, kPrefMinVolumeStepSize, kPrefMaxVolumeStepSize, kPrefStepVolumeStepSize},
    {DevicePrefsField::GAME_SOUND_EFFECTS, "game_sound_effects", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultGameSoundEffects, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::BLE_BEACON_MODE, "ble_beacon_mode", PrefContractDomain::SELECT, PrefContractCap::BEACON_BATTERY, std::span<const std::string_view>{kPrefOptsBleBeaconMode}, kPrefDefaultBleBeaconMode, false, 0, kPrefDefaultBleBeaconModeIdx, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_SIM_CONDITION, "weather_sim_condition", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWeatherSimCondition}, kPrefDefaultWeatherSimCondition, false, 0, kPrefDefaultWeatherSimConditionIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_CLOCK_TAP_ACTION, "home_clock_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeClockTapAction}, kPrefDefaultHomeClockTapAction, false, 0, kPrefDefaultHomeClockTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_DATE_TAP_ACTION, "home_date_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeDateTapAction}, kPrefDefaultHomeDateTapAction, false, 1, kPrefDefaultHomeDateTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::LOCAL_CLOCK_LABEL, "local_clock_label", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, kPrefDefaultLocalClockLabel, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::SHOW_UTC_CLOCK, "show_utc_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultShowUtcClock, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WORLD_CLOCKS, "world_clocks", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, kPrefDefaultWorldClocks, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::ALARMS_SUMMARY, "alarms_summary", PrefContractDomain::TEXT, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, kPrefDefaultAlarmsSummary, false, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::CALENDAR_LOOKAHEAD_DAYS, "calendar_lookahead_days", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "30", false, kPrefDefaultCalendarLookaheadDays, 0U, true, kPrefMinCalendarLookaheadDays, kPrefMaxCalendarLookaheadDays, kPrefStepCalendarLookaheadDays},
    {DevicePrefsField::CALENDAR_WEEK_START, "calendar_week_start", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCalendarWeekStart}, kPrefDefaultCalendarWeekStart, false, 0, kPrefDefaultCalendarWeekStartIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_ACTIVE, "bedtime_active", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeActive, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_DISPLAY, "bedtime_display", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsBedtimeDisplay}, kPrefDefaultBedtimeDisplay, false, 1, kPrefDefaultBedtimeDisplayIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_SCHEDULE, "bedtime_schedule", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeSchedule, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_START_HOUR, "bedtime_start_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "22", false, kPrefDefaultBedtimeStartHour, 0U, true, kPrefMinBedtimeStartHour, kPrefMaxBedtimeStartHour, kPrefStepBedtimeStartHour},
    {DevicePrefsField::BEDTIME_END_HOUR, "bedtime_end_hour", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "7", false, kPrefDefaultBedtimeEndHour, 0U, true, kPrefMinBedtimeEndHour, kPrefMaxBedtimeEndHour, kPrefStepBedtimeEndHour},
    {DevicePrefsField::BEDTIME_BRIGHTNESS, "bedtime_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "5", false, kPrefDefaultBedtimeBrightness, 0U, true, kPrefMinBedtimeBrightness, kPrefMaxBedtimeBrightness, kPrefStepBedtimeBrightness},
    {DevicePrefsField::CAMERA_DEFAULT_VIEW, "camera_default_view", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraDefaultView}, kPrefDefaultCameraDefaultView, false, 0, kPrefDefaultCameraDefaultViewIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_CAROUSEL_INTERVAL, "camera_carousel_interval", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraCarouselInterval}, kPrefDefaultCameraCarouselInterval, false, 1, kPrefDefaultCameraCarouselIntervalIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_FRAMING, "camera_framing", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraFraming}, kPrefDefaultCameraFraming, false, 0, kPrefDefaultCameraFramingIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_STREAM_MODE, "camera_stream_mode", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraStreamMode}, kPrefDefaultCameraStreamMode, false, 0, kPrefDefaultCameraStreamModeIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_DOORBELL_POPUP, "camera_doorbell_popup", PrefContractDomain::SELECT, PrefContractCap::HW_JPEG, std::span<const std::string_view>{kPrefOptsCameraDoorbellPopup}, kPrefDefaultCameraDoorbellPopup, false, 0, kPrefDefaultCameraDoorbellPopupIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_PHOTO_CLOCK, "screensaver_photo_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultScreensaverPhotoClock, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::WEATHER_APP_BACKGROUND, "weather_app_background", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultWeatherAppBackground, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::DO_NOT_DISTURB, "do_not_disturb", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultDoNotDisturb, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::GLASS_STYLE, "glass_style", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsGlassStyle}, kPrefDefaultGlassStyle, false, 0, kPrefDefaultGlassStyleIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_DATE, "home_show_date", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowDate, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_TIME, "home_show_time", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowTime, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_WEATHER, "home_show_weather", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowWeather, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::HOME_WEATHER_TAP_ACTION, "home_weather_tap_action", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsHomeWeatherTapAction}, kPrefDefaultHomeWeatherTapAction, false, 0, kPrefDefaultHomeWeatherTapActionIdx, false, 0, 0, 0},
    {DevicePrefsField::HOME_SHOW_BATTERY, "home_show_battery", PrefContractDomain::SWITCH, PrefContractCap::BATTERY, std::span<const std::string_view>{}, "1", kPrefDefaultHomeShowBattery, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::SETTINGS_ACCESS_POLICY, "settings_access_policy", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsSettingsAccessPolicy}, kPrefDefaultSettingsAccessPolicy, false, 0, kPrefDefaultSettingsAccessPolicyIdx, false, 0, 0, 0},
    {DevicePrefsField::BEDTIME_MUTE_WAKE_WORD, "bedtime_mute_wake_word", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultBedtimeMuteWakeWord, 0, 0U, false, 0, 0, 0},
    {DevicePrefsField::NOTIFY_WAKE_POLICY, "notify_wake_policy", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsNotifyWakePolicy}, kPrefDefaultNotifyWakePolicy, false, 0, kPrefDefaultNotifyWakePolicyIdx, false, 0, 0, 0},
    {DevicePrefsField::DND_ALLOW_CRITICAL, "dnd_allow_critical", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultDndAllowCritical, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_BRIGHTNESS, "screensaver_brightness", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", false, kPrefDefaultScreensaverBrightness, 0U, true, kPrefMinScreensaverBrightness, kPrefMaxScreensaverBrightness, kPrefStepScreensaverBrightness},
    {DevicePrefsField::WALLPAPER_SCRIM, "wallpaper_scrim", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsWallpaperScrim}, kPrefDefaultWallpaperScrim, false, 1, kPrefDefaultWallpaperScrimIdx, false, 0, 0, 0},
    {DevicePrefsField::CALENDAR_DEFAULT_TAB, "calendar_default_tab", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCalendarDefaultTab}, kPrefDefaultCalendarDefaultTab, false, 0, kPrefDefaultCalendarDefaultTabIdx, false, 0, 0, 0},
    {DevicePrefsField::MUSIC_DEFAULT_TAB, "music_default_tab", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsMusicDefaultTab}, kPrefDefaultMusicDefaultTab, false, 0, kPrefDefaultMusicDefaultTabIdx, false, 0, 0, 0},
    {DevicePrefsField::CAMERA_HUD_TIMEOUT, "camera_hud_timeout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsCameraHudTimeout}, kPrefDefaultCameraHudTimeout, false, 1, kPrefDefaultCameraHudTimeoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SHOW_CLOCK_SECONDS, "show_clock_seconds", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultShowClockSeconds, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::WW_CUTOFF_OKAY_NABU, "ww_cutoff_okay_nabu", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "230", false, kPrefDefaultWwCutoffOkayNabu, 0U, true, kPrefMinWwCutoffOkayNabu, kPrefMaxWwCutoffOkayNabu, kPrefStepWwCutoffOkayNabu},
    {DevicePrefsField::WW_CUTOFF_HEY_JARVIS, "ww_cutoff_hey_jarvis", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "251", false, kPrefDefaultWwCutoffHeyJarvis, 0U, true, kPrefMinWwCutoffHeyJarvis, kPrefMaxWwCutoffHeyJarvis, kPrefStepWwCutoffHeyJarvis},
    {DevicePrefsField::WW_CUTOFF_HEY_MYCROFT, "ww_cutoff_hey_mycroft", PrefContractDomain::NUMBER, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "254", false, kPrefDefaultWwCutoffHeyMycroft, 0U, true, kPrefMinWwCutoffHeyMycroft, kPrefMaxWwCutoffHeyMycroft, kPrefStepWwCutoffHeyMycroft},
    {DevicePrefsField::SCREENSAVER_CLOCK_FACE, "screensaver_clock_face", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverClockFace}, kPrefDefaultScreensaverClockFace, false, 0, kPrefDefaultScreensaverClockFaceIdx, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_SHOW_WEATHER, "clock_show_weather", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultClockShowWeather, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::CLOCK_SHOW_ALARM, "clock_show_alarm", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "1", kPrefDefaultClockShowAlarm, 1, 0U, false, 0, 0, 0},
    {DevicePrefsField::NAV_BAR_OVERFLOW, "nav_bar_overflow", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsNavBarOverflow}, kPrefDefaultNavBarOverflow, false, 0, kPrefDefaultNavBarOverflowIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_CAMERA_LAYOUT, "screensaver_camera_layout", PrefContractDomain::SELECT, PrefContractCap::ALWAYS, std::span<const std::string_view>{kPrefOptsScreensaverCameraLayout}, kPrefDefaultScreensaverCameraLayout, false, 0, kPrefDefaultScreensaverCameraLayoutIdx, false, 0, 0, 0},
    {DevicePrefsField::SCREENSAVER_CAMERA_CLOCK, "screensaver_camera_clock", PrefContractDomain::SWITCH, PrefContractCap::ALWAYS, std::span<const std::string_view>{}, "0", kPrefDefaultScreensaverCameraClock, 0, 0U, false, 0, 0, 0},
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
