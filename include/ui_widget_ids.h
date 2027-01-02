#pragma once

// ==============================================================================
// Latter UI Hit Flags & Canonical Widget IDs (include/ui_widget_ids.h)
// Pure C++20 UI leaf — zero ESPHome, HAL, or runtime-state includes.
// Composite & repeated slot widgets share one WidgetId addressed by (slot_idx, WidgetPart).
// ==============================================================================

#include <cstdint>

namespace latter_ui {

static constexpr uint8_t kHitTap         = 0x01;
static constexpr uint8_t kHitHorizSlider = 0x02;
static constexpr uint8_t kHitRapid       = 0x04;
static constexpr uint8_t kHitCircle      = 0x08;
static constexpr uint8_t kHitLongPress   = 0x10;
static constexpr uint8_t kHitVertSlider  = 0x20;
static constexpr uint8_t kHitDismiss     = 0x40;
static constexpr uint8_t kHitNoDebounce  = 0x80;

enum class WidgetPart : uint8_t {
  Primary   = 0,
  Medallion = 1,
  Decrement = 2,
  Increment = 3,
  Slider    = 4,
  Secondary = 5,
  Action0   = 6,
  Action1   = 7,
};

enum MusicActionCode : int16_t {
  kMusicActPlayNow      = 0,
  kMusicActPlayNext     = 1,
  kMusicActAddQueue     = 2,
  kMusicActReplaceQueue = 3,
  kMusicActStartRadio   = 4,
  kMusicActMoveUp       = 5,
  kMusicActMoveDown     = 6,
  kMusicActRemoveQueue  = 7,
  kMusicActPlayShuffled = 8,
};

namespace WidgetId {
  static constexpr uint16_t NONE               = 0;

  // Universal navigation, pagers, mode bar & shared slot/part widgets
  static constexpr uint16_t BACK_BUTTON        = 10;
  static constexpr uint16_t PAGER_CHEVRON      = 13;  // part = Decrement | Increment
  static constexpr uint16_t CHEVRON_UP         = 15;
  static constexpr uint16_t CHEVRON_DOWN       = 16;
  static constexpr uint16_t MODE_BAR_LEFT      = 17;
  static constexpr uint16_t MODE_BAR_RIGHT     = 18;
  static constexpr uint16_t LIST_ROW           = 20;  // slot_idx = row, part = Primary | Medallion | Action0
  static constexpr uint16_t DOCK_SLOT          = 21;  // slot_idx = vis slot, param = dock item idx
  static constexpr uint16_t MODE_BAR_SLOT      = 22;  // slot_idx = vis slot, param = global mode idx
  static constexpr uint16_t TILE_GRID_CARD     = 23;  // slot_idx = page slot, param = item idx / subpage
  static constexpr uint16_t CONTROL_TILE       = 24;  // slot_idx = tile slot, part = Primary | Medallion
  static constexpr uint16_t PILL_DECK_BTN      = 25;  // slot_idx = pill slot, param = action/mode code
  static constexpr uint16_t STEPPER_PAIR       = 26;  // part = Decrement | Increment
  static constexpr uint16_t STEPPER_BTN        = 27;  // slot_idx = col 0..3
  static constexpr uint16_t SWATCH_BTN         = 28;  // slot_idx = swatch 0..9

  // System takeover, Quick Actions & modal buttons
  static constexpr uint16_t ALERT_SNOOZE_BTN      = 50;
  static constexpr uint16_t ALERT_DISMISS_BTN     = 51;
  static constexpr uint16_t NOTIF_DISMISS_BTN     = 53;
  static constexpr uint16_t VA_CANCEL_BTN         = 54;
  static constexpr uint16_t NOTIF_ANSWER_BTN      = 56;
  static constexpr uint16_t NOTIF_VIEW_BTN        = 57;
  static constexpr uint16_t NOTIF_TALK_BTN        = 58;
  static constexpr uint16_t NOTIF_REPLY_BTN       = 59;
  static constexpr uint16_t NOTIF_UNLOCK_BTN      = 60;
  static constexpr uint16_t NOTIF_EXPAND_BTN      = 61;
  static constexpr uint16_t CALL_ANSWER_BTN       = 62;
  static constexpr uint16_t CALL_DECLINE_BTN      = 63;
  static constexpr uint16_t CALL_HANGUP_BTN       = 64;
  static constexpr uint16_t CALL_MUTE_BTN         = 65;
  static constexpr uint16_t CALL_PTT_BTN          = 66;
  static constexpr uint16_t QUICK_VOL_TARGET_BTN  = 69;
  static constexpr uint16_t QUICK_ASSIST_BTN      = 70;
  static constexpr uint16_t QUICK_BRI_SLIDER      = 71;
  static constexpr uint16_t QUICK_BEDTIME_TOGGLE  = 72;
  static constexpr uint16_t QUICK_HIBERNATE_BTN   = 73;
  static constexpr uint16_t QUICK_SCREEN_OFF_BTN  = 74;
  static constexpr uint16_t QUICK_SCREENSAVER_BTN = 75;
  static constexpr uint16_t QUICK_DND_TOGGLE      = 76;
  static constexpr uint16_t QUICK_VOL_MUTE_BTN    = 77;
  static constexpr uint16_t QUICK_VOL_DOWN_BTN    = 78;
  static constexpr uint16_t QUICK_VOL_UP_BTN      = 79;
  static constexpr uint16_t WIFI_AP_DISMISS_BTN   = 80;
  static constexpr uint16_t WIFI_AP_OPEN_BTN      = 81;
  static constexpr uint16_t CONFIRM_CANCEL        = 100;
  static constexpr uint16_t CONFIRM_ACCEPT        = 101;

  // Games launcher & touch arcade controls
  static constexpr uint16_t GAME_OVER_CTA   = 110;
  static constexpr uint16_t GAMES_PLAY_BTN  = 111;
  static constexpr uint16_t GAMES_SOUND_BTN = 112;
  static constexpr uint16_t GAMES_HERO_CARD = 115;
  static constexpr uint16_t GAME_CTRL_LEFT  = 1010;
  static constexpr uint16_t GAME_CTRL_RIGHT = 1011;
  static constexpr uint16_t GAME_CTRL_ROTATE = 1012;
  static constexpr uint16_t GAME_CTRL_DROP  = 1013;
  static constexpr uint16_t GAME_CTRL_HOLD  = 1014;
  static constexpr uint16_t GAME_BOARD_TAP  = 1015;
  static constexpr uint16_t GAME_MODE_AI    = 1016;
  static constexpr uint16_t GAME_MODE_2P    = 1017;
  static constexpr uint16_t GAME_COL        = 1020;  // slot_idx = col 0..6

  // Music App, HSV wheel & Universal Remote
  static constexpr uint16_t MUSIC_QUEUE_CLEAR        = 120;
  static constexpr uint16_t MUSIC_PREV_BTN           = 121;
  static constexpr uint16_t MUSIC_PLAY_PAUSE         = 122;
  static constexpr uint16_t MUSIC_NEXT_BTN           = 123;
  static constexpr uint16_t MUSIC_SCRUB_BAR          = 124;
  static constexpr uint16_t MUSIC_SHUFFLE_BTN        = 127;
  static constexpr uint16_t MUSIC_REPEAT_BTN         = 128;
  static constexpr uint16_t COLOR_WHEEL_RING         = 130;
  static constexpr uint16_t COLOR_WHEEL_SAVE         = 131;
  static constexpr uint16_t REMOTE_PRIMARY_PWR       = 200;
  static constexpr uint16_t REMOTE_SLOT_PILL         = 230;
  static constexpr uint16_t REMOTE_DPAD_UP           = 231;
  static constexpr uint16_t REMOTE_DPAD_DOWN         = 232;
  static constexpr uint16_t REMOTE_DPAD_LEFT         = 233;
  static constexpr uint16_t REMOTE_DPAD_RIGHT        = 234;
  static constexpr uint16_t REMOTE_DPAD_OK           = 235;
  static constexpr uint16_t REMOTE_VOL_DOWN          = 240;
  static constexpr uint16_t REMOTE_VOL_UP            = 241;
  static constexpr uint16_t REMOTE_VOL_MUTE          = 243;
  static constexpr uint16_t REMOTE_MENU_BTN          = 245;
  static constexpr uint16_t REMOTE_VOL_BACKDROP      = 246;
  static constexpr uint16_t MUSIC_SCRUB_OPEN_BTN     = 950;
  static constexpr uint16_t MUSIC_TAKEOVER_BACKDROP  = 951;
  static constexpr uint16_t MUSIC_VOL_DOWN_STEP      = 952;
  static constexpr uint16_t MUSIC_VOL_UP_STEP        = 953;
  static constexpr uint16_t MUSIC_VOL_MUTE_BTN       = 954;
  static constexpr uint16_t MUSIC_SCRUB_STEP_BACK    = 955;
  static constexpr uint16_t MUSIC_SCRUB_STEP_FWD     = 956;
  static constexpr uint16_t MUSIC_FAVORITE_BTN       = 957;
  static constexpr uint16_t MUSIC_SPEAKER_PICKER_BTN = 958;
  static constexpr uint16_t MUSIC_ACTION_ITEM        = 965;  // slot_idx = row, param = MusicActionCode
  static constexpr uint16_t MUSIC_SPK_CONTROL_BTN    = 975;
  static constexpr uint16_t MUSIC_SPK_TRANSFER_BTN   = 976;
  static constexpr uint16_t MUSIC_SPK_GROUP_BTN      = 977;
  static constexpr uint16_t MUSIC_LYRICS_HUD_BTN     = 978;
  static constexpr uint16_t MUSIC_LYRIC_SYNC_BTN     = 979;
  static constexpr uint16_t MUSIC_LYRIC_LINE         = 1110; // slot_idx = vis slot, param = line idx

  // Security PIN pad, System Settings & Home Dashboard
  static constexpr uint16_t PIN_PAD_KEY          = 300;  // slot_idx = 0..9, param = digit
  static constexpr uint16_t PIN_PAD_BACKSPACE    = 310;
  static constexpr uint16_t PIN_PAD_SUBMIT       = 311;
  static constexpr uint16_t PIN_PAD_CANCEL       = 312;
  static constexpr uint16_t SYS_BRI_SLIDER       = 410;
  static constexpr uint16_t SYS_PRIMARY_BTN      = 412;
  static constexpr uint16_t SYS_SECONDARY_BTN    = 413;
  static constexpr uint16_t SYS_ALERT_VOL_SLIDER = 414;
  static constexpr uint16_t HOME_WEATHER_HERO    = 500;
  static constexpr uint16_t HOME_TIME_READOUT    = 501;
  static constexpr uint16_t HOME_QUICK_BTN       = 505;
  static constexpr uint16_t HOME_DATE_HERO       = 507;
  static constexpr uint16_t HOME_ACT_CARD        = 530;  // slot_idx = 0/1, part = Primary | Action0 | Secondary

  // Area Control, Home Hub, Time, Tools, Calendar & Cameras
  static constexpr uint16_t AREA_PICKER_PILL           = 600;
  static constexpr uint16_t LIGHT_POWER_BTN            = 630;
  static constexpr uint16_t LIGHT_BRI_SLIDER           = 631;
  static constexpr uint16_t LIGHT_TEMP_SLIDER          = 632;
  static constexpr uint16_t LIGHT_COLOR_BTN            = 633;
  static constexpr uint16_t TIMER_PRIMARY_BTN          = 720;
  static constexpr uint16_t TIMER_RESET_BTN            = 721;
  static constexpr uint16_t TIMER_PLUS_1M_BTN          = 722;
  static constexpr uint16_t TIMER_ADD_BTN              = 723;
  static constexpr uint16_t TIMER_DELETE_BTN           = 724;
  static constexpr uint16_t SW_PRIMARY_BTN             = 725;
  static constexpr uint16_t SW_RESET_BTN               = 726;
  static constexpr uint16_t SW_LAP_BTN                 = 728;
  static constexpr uint16_t ALARM_RECUR_BTN            = 740;
  static constexpr uint16_t ALARM_DELETE_BTN           = 741;
  static constexpr uint16_t ALARM_HH_BTN               = 742;
  static constexpr uint16_t ALARM_MM_BTN               = 743;
  static constexpr uint16_t ALARM_SNOOZE_CANCEL        = 744;
  static constexpr uint16_t ALARM_ADD_BTN              = 745;
  static constexpr uint16_t CALC_KEY                   = 750;  // slot_idx = key idx
  static constexpr uint16_t DICE_ROLL_BTN              = 770;
  static constexpr uint16_t COIN_FLIP_BTN              = 775;
  static constexpr uint16_t CAL_EVENT_CARD             = 790;  // slot_idx = row, param = event idx
  static constexpr uint16_t CAL_TODAY_BTN              = 797;
  static constexpr uint16_t CAL_ADD_BTN                = 798;
  static constexpr uint16_t CAL_DELETE_BTN             = 800;
  static constexpr uint16_t HUB_INTERCOM_TAB_CALL      = 806;
  static constexpr uint16_t HUB_INTERCOM_TAB_BROADCAST = 807;
  static constexpr uint16_t INTERCOM_SPEAK_BTN         = 819;
  static constexpr uint16_t CAM_LISTEN_BTN             = 822;
  static constexpr uint16_t CAM_PTT_BTN                = 823;
  static constexpr uint16_t CAM_REPLY_MENU_BTN         = 824;
  static constexpr uint16_t CAM_ORIENT_BTN             = 826;
  static constexpr uint16_t CAM_UNLOCK_BTN             = 828;
  static constexpr uint16_t CAL_WEEK_DAY               = 850;  // slot_idx = day 0..6
  static constexpr uint16_t CAL_MONTH_WEEK             = 860;  // slot_idx = week 0..5
  static constexpr uint16_t CAL_MONTH_CELL             = 870;  // slot_idx = cell 0..41
  static constexpr uint16_t CAL_ADD_TITLE_BTN          = 920;
  static constexpr uint16_t CAL_ADD_TITLE_MIC          = 921;
  static constexpr uint16_t CAL_ADD_LOC_BTN            = 922;
  static constexpr uint16_t CAL_ADD_LOC_MIC            = 923;
  static constexpr uint16_t CAL_ADD_CAL_BTN            = 924;
  static constexpr uint16_t CAL_ADD_REPEAT_BTN         = 925;
  static constexpr uint16_t CAL_ADD_NEXT_BTN           = 926;
  static constexpr uint16_t CAL_ADD_ALLDAY_BTN         = 929;
  static constexpr uint16_t CAL_ADD_START_BTN          = 930;
  static constexpr uint16_t CAL_ADD_END_BTN            = 931;
  static constexpr uint16_t CAL_ADD_SAVE_BTN           = 932;
  static constexpr uint16_t CAM_GRID_TILE              = 990;  // slot_idx = tile 0..3, param = cam idx
  static constexpr uint16_t CAM_CAROUSEL_PAUSE_BTN     = 997;
  static constexpr uint16_t CAM_VIDEO_TAP              = 998;
}  // namespace WidgetId

inline constexpr int kMaxMusicLyricHitSlots = 16;
inline constexpr int kMaxIntercomRowHitSlots = 9;
inline constexpr int kMaxCamReplyHitSlots = 6;

}  // namespace latter_ui
