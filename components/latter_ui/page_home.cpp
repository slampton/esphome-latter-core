#include "ui_pages.h"
#include "ui_app_module.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace latter_ui {
using namespace latter_core;

namespace {

inline bool same_activity_id(const HomeActivityItem &a, const HomeActivityItem &b) {
  if (a.kind == 0 || b.kind == 0 || a.kind != b.kind) return false;
  if (a.kind == 5) return a.label == b.label;
  return a.slot_idx == b.slot_idx;
}

struct HomeActivityAnimState {
  int cur_rows = 0;
  int from_rows = 0;
  HomeActivityItem cur_top_item{};
  HomeActivityItem cur_bot_item{};
  HomeActivityItem from_top_item{};
  HomeActivityItem from_bot_item{};
  int from_h = 0;
  float from_alpha = 1.0f;
  int last_drawn_h = 0;
  float last_drawn_alpha = 0.0f;
  bool from_has_drop = false;
  bool cur_has_drop = false;
  uint32_t anim_start_ms = 0;
  bool was_visible = false;
  bool was_on_home_main = false;
  uint32_t fade_out_start_ms = 0;
  int fade_out_rows = 1;
  bool fade_out_has_drop = false;
  HomeActivityItem fade_out_top_item{};
  HomeActivityItem fade_out_bot_item{};
  int fade_out_from_h = 0;
  float fade_out_from_alpha = 1.0f;
};

struct HomeActivityStepResult {
  bool draw_active = false;
  bool draw_fade_out = false;
  bool animating = false;
  bool has_drop = false;
  int target_rows = 0;
  int target_h = 0;
  int target_cy = 0;
  int card_h = 0;
  float surf_alpha = 1.0f;
  float e = 1.0f;
};

HomeActivityAnimState &home_act_state() noexcept;
void reset_home_activity_anim_state(bool on_home_main) noexcept;
void sync_home_activity_away_sentinel() noexcept;
void set_home_activity_deck_rotates(bool rotates) noexcept;

LATTER_NOINLINE HomeActivityStepResult step_home_activity_card(
    uint32_t now_ms, int home_subpage, bool greeting_active, int weather_h,
    const HomeActivityView &view, const HomeActivityItem *act_items, int act_count);

LATTER_NOINLINE const HomeActivityItem *collect_home_activities_cached(
    const UiFrameContext &ctx, bool music_playing,
    const std::string &music_title, const std::string &music_artist,
    int &out_count);



HomeActivityItem s_rendered_act_items[kMaxHomeActivity]{};
int s_rendered_act_count = 0;
int s_act_band_y0 = 0;
int s_act_band_y1 = 0;
bool s_act_deck_rotates = false;

void store_rendered_activity_snapshot(const HomeActivityItem *items, int count) {
  const int n = std::clamp(count, 0, kMaxHomeActivity);
  for (int i = 0; i < n; ++i) s_rendered_act_items[i] = items[i];
  s_rendered_act_count = n;
}

struct HomeActivitiesMemoKey {
  uint32_t sw_tick{0xFFFFFFFFU};
  uint8_t t_count{0xFFU};
  std::array<int, kMaxTimers> t_rem{};
  uint32_t t_flags{0xFFFFFFFFU};
  std::array<std::string, kMaxTimers> t_names{};
  bool is_24h{false}, music_on{false}, music_cleared{false}, music_vis{false};
  std::string m_title{}, m_artist{};
  uint32_t snooze{0xFFFFFFFFU};
  int snooze_slot{-99};
  uint8_t a_count{0xFFU};
  std::array<uint8_t, kMaxAlarms> a_h{}, a_m{}, a_rec{};
  uint8_t a_en{0xFFU};
  int cur_h{-2}, cur_m{-2}, cur_dow{-2};
  uint8_t src_mask{0xFFU};
  std::string cal_raw{};
  bool intercom_on{false};
  std::string doorbell_st{};
  std::string intercom_peer{};
  bool operator==(const HomeActivitiesMemoKey &) const = default;
};


HomeActivityAnimState &home_act_state() noexcept { static HomeActivityAnimState st; return st; }

void reset_home_activity_anim_state(bool on_home_main) noexcept {
  auto &st = home_act_state();
  st.cur_rows = st.from_rows = 0;
  st.cur_top_item = st.cur_bot_item = st.from_top_item = st.from_bot_item = HomeActivityItem{};
  st.from_h = st.last_drawn_h = 0;
  st.from_alpha = 1.0f; st.last_drawn_alpha = 0.0f;
  st.anim_start_ms = st.fade_out_start_ms = 0U;
  st.was_visible = false; st.was_on_home_main = on_home_main;
}

void sync_home_activity_away_sentinel() noexcept {
  if (home_activity_rendered_rows() < 0) {
    s_act_deck_rotates = false;
    reset_home_activity_anim_state(false);
    home_activity_rendered_rows() = 0;
  }
}

void set_home_activity_deck_rotates(bool rotates) noexcept { s_act_deck_rotates = rotates; }

LATTER_NOINLINE HomeActivityStepResult step_home_activity_card(
    uint32_t now_ms, int home_subpage, bool greeting_active, int weather_h,
    const HomeActivityView &view, const HomeActivityItem *act_items, int act_count) {
  HomeActivityStepResult res{};
  const auto &ly = layout();
  const bool two = ly.home_activity_two_line();
  const int act_card_cy = ly.home_activity_cy(weather_h), max_card_h = ly.home_activity_h();
  const int max_card_y1 = ly.is_round ? (act_card_cy + max_card_h / 2) : ly.home_activity_bottom();
  const int max_band_y0 = std::max(0, max_card_y1 - max_card_h - 2);
  const int max_band_y1 = std::min(SCREEN_H - 1, max_card_y1 + 2);
  const int h1 = ly.home_activity_h_for_rows(1);

  const int target_rows = (home_subpage == 0 && !greeting_active) ? view.visible_rows : 0;
  home_activity_card_shown() = (target_rows > 0);
  home_activity_rendered_rows() = target_rows;

  auto &st = home_act_state();
  if (target_rows > 0) {
    const int target_h = ly.home_activity_h_for_rows(target_rows);
    const int target_y1 = ly.is_round ? (ly.home_activity_cy_for_h(weather_h, target_h) + target_h / 2) : ly.home_activity_bottom();
    const int target_y0 = target_y1 - target_h;
    const bool has_drop = ly.home_activity_has_drop(view.front_count);
    s_act_deck_rotates = two ? (view.front_count > 2) : (!view.pinned && view.front_count > 1);

    const HomeActivityItem top_item = (view.top >= 0 && view.top < act_count) ? act_items[view.top] : HomeActivityItem{};
    const HomeActivityItem bot_item = (target_rows >= 2 && view.bottom >= 0 && view.bottom < act_count) ? act_items[view.bottom] : HomeActivityItem{};
    const bool fresh_home_entry = !st.was_on_home_main;
    st.was_on_home_main = true;

    const bool had_active_anim = (st.anim_start_ms != 0U);
    if (st.anim_start_ms != 0U && now_ms >= st.anim_start_ms && (now_ms - st.anim_start_ms) >= kMotionMs) st.anim_start_ms = 0U;

    if (fresh_home_entry) {
      st.from_rows = st.cur_rows = target_rows;
      st.from_top_item = st.cur_top_item = top_item;
      st.from_bot_item = st.cur_bot_item = bot_item;
      st.from_has_drop = st.cur_has_drop = has_drop;
      st.from_h = target_h; st.from_alpha = 1.0f; st.anim_start_ms = 0U;
    } else if (!st.was_visible || st.fade_out_start_ms != 0U) {
      st.from_rows = 0; st.from_top_item = st.from_bot_item = HomeActivityItem{}; st.from_has_drop = has_drop;
      st.from_h = (st.last_drawn_h > 0) ? st.last_drawn_h : std::max(dp_px(26), (h1 * 3) / 5);
      st.from_alpha = (st.last_drawn_alpha > 0.02f) ? st.last_drawn_alpha : 0.0f;
      st.cur_rows = target_rows; st.cur_top_item = top_item; st.cur_bot_item = bot_item; st.cur_has_drop = has_drop;
      st.anim_start_ms = (now_ms == 0U) ? 1U : now_ms;
    } else if (target_rows != st.cur_rows || !same_activity_id(top_item, st.cur_top_item) ||
               (target_rows >= 2 && !same_activity_id(bot_item, st.cur_bot_item))) {
      st.from_rows = st.cur_rows; st.from_top_item = st.cur_top_item; st.from_bot_item = st.cur_bot_item; st.from_has_drop = st.cur_has_drop;
      st.from_h = (st.last_drawn_h > 0) ? st.last_drawn_h : ly.home_activity_h_for_rows(st.cur_rows);
      st.from_alpha = (st.last_drawn_alpha > 0.02f) ? st.last_drawn_alpha : 1.0f;
      st.cur_rows = target_rows; st.cur_top_item = top_item; st.cur_bot_item = bot_item; st.cur_has_drop = has_drop;
      st.anim_start_ms = (now_ms == 0U) ? 1U : now_ms;
    } else {
      st.cur_top_item = top_item; st.cur_bot_item = bot_item; st.cur_has_drop = has_drop;
    }
    st.was_visible = true; st.fade_out_start_ms = 0U;

    float e = 1.0f;
    if (st.anim_start_ms != 0U) {
      const uint32_t el = (now_ms >= st.anim_start_ms) ? (now_ms - st.anim_start_ms) : 0U;
      if (el < kMotionMs) e = ease_out_cubic(static_cast<float>(el) / static_cast<float>(kMotionMs));
      else st.anim_start_ms = 0U;
    }
    const bool animating = (e < 1.0f);
    s_act_band_y0 = (animating || had_active_anim) ? max_band_y0 : std::max(0, target_y0 - 2);
    s_act_band_y1 = (animating || had_active_anim) ? max_band_y1 : std::min(SCREEN_H - 1, target_y1 + 2);

    res.draw_active = true; res.animating = animating; res.has_drop = has_drop;
    res.target_rows = target_rows; res.target_h = target_h; res.target_cy = target_y0 + target_h / 2;
    res.e = e;
    res.card_h = animating ? static_cast<int>(std::lround(static_cast<float>(st.from_h) + static_cast<float>(target_h - st.from_h) * e)) : target_h;
    res.surf_alpha = animating ? std::clamp(st.from_alpha + (1.0f - st.from_alpha) * e, 0.0f, 1.0f) : 1.0f;
    st.last_drawn_h = res.card_h; st.last_drawn_alpha = res.surf_alpha;
    return res;
  }

  s_act_deck_rotates = false;
  if (home_subpage != 0 || greeting_active) { reset_home_activity_anim_state(false); return res; }
  st.was_on_home_main = true;
  if (st.was_visible) {
    st.was_visible = false;
    st.fade_out_rows = (st.cur_rows >= 2) ? 2 : 1; st.fade_out_has_drop = st.cur_has_drop;
    st.fade_out_top_item = st.cur_top_item; st.fade_out_bot_item = st.cur_bot_item;
    st.fade_out_from_h = (st.last_drawn_h > 0) ? st.last_drawn_h : ly.home_activity_h_for_rows(st.fade_out_rows);
    st.fade_out_from_alpha = (st.last_drawn_alpha > 0.02f) ? st.last_drawn_alpha : 1.0f;
    st.cur_rows = st.from_rows = 0; st.anim_start_ms = 0U;
    st.fade_out_start_ms = (now_ms == 0U) ? 1U : now_ms;
  }
  if (st.fade_out_start_ms != 0U) {
    s_act_band_y0 = max_band_y0; s_act_band_y1 = max_band_y1;
    const uint32_t el = (now_ms >= st.fade_out_start_ms) ? (now_ms - st.fade_out_start_ms) : 0U;
    if (el >= kMotionMs) {
      st.fade_out_start_ms = 0U; st.last_drawn_h = 0; st.last_drawn_alpha = 0.0f;
    } else {
      const float e = ease_out_cubic(static_cast<float>(el) / static_cast<float>(kMotionMs));
      const int min_collapse_h = std::max(dp_px(26), (h1 * 3) / 5);
      res.draw_fade_out = true; res.e = e;
      res.surf_alpha = std::clamp(st.fade_out_from_alpha * (1.0f - e), 0.0f, 1.0f);
      res.card_h = static_cast<int>(std::lround(static_cast<float>(st.fade_out_from_h) + static_cast<float>(min_collapse_h - st.fade_out_from_h) * e));
      st.last_drawn_h = res.card_h; st.last_drawn_alpha = res.surf_alpha;
    }
  }
  return res;
}

}  // namespace

LATTER_NOINLINE const char *resolve_wake_greeting(int hour, int minute, int day_of_year, int day_of_week,
                                                  std::string_view cond, float temp_f,
                                                  uint32_t wake_seq) noexcept {
  const uint32_t idx_base = static_cast<uint32_t>(std::max(0, day_of_year)) * 13U +
                            static_cast<uint32_t>(std::max(0, hour)) * 7U +
                            static_cast<uint32_t>(std::max(0, minute) / 10) +
                            wake_seq;
  auto pick = [idx_base](const char *const *pool, size_t n) -> const char * {
    return pool[idx_base % static_cast<uint32_t>(n)];
  };
  const bool is_day = (hour >= 6 && hour <= 20);
  const bool use_weather = (((idx_base + wake_seq) % 9U) < 5U);

  if (!cond.empty() && use_weather) {
    if (cond.find("lightning") != std::string_view::npos || cond.find("thunder") != std::string_view::npos) {
      static constexpr const char *const kStormDay[] = {"Stay dry out there", "Stormy outside", "Thunder rolling in"};
      static constexpr const char *const kStormNight[] = {"Stormy night ahead", "Stay cozy tonight"};
      return is_day ? pick(kStormDay, sizeof(kStormDay) / sizeof(kStormDay[0]))
                    : pick(kStormNight, sizeof(kStormNight) / sizeof(kStormNight[0]));
    }
    if (cond.find("rain") != std::string_view::npos || cond.find("pouring") != std::string_view::npos ||
        cond.find("drizzle") != std::string_view::npos) {
      static constexpr const char *const kRainDay[] = {"Grab an umbrella", "Rainy day ahead", "Stay dry today"};
      static constexpr const char *const kRainNight[] = {"Cozy rainy evening", "Rainy night out"};
      return is_day ? pick(kRainDay, sizeof(kRainDay) / sizeof(kRainDay[0]))
                    : pick(kRainNight, sizeof(kRainNight) / sizeof(kRainNight[0]));
    }
    if (cond.find("snow") != std::string_view::npos || cond.find("sleet") != std::string_view::npos ||
        cond.find("hail") != std::string_view::npos) {
      static constexpr const char *const kSnowDay[] = {"Bundle up out there", "Snowy day outside", "Stay warm today"};
      static constexpr const char *const kSnowNight[] = {"Snowy night ahead", "Stay warm tonight"};
      return is_day ? pick(kSnowDay, sizeof(kSnowDay) / sizeof(kSnowDay[0]))
                    : pick(kSnowNight, sizeof(kSnowNight) / sizeof(kSnowNight[0]));
    }
    if (is_day && (cond.find("wind") != std::string_view::npos || cond.find("breez") != std::string_view::npos)) {
      static constexpr const char *const kWindDay[] = {"Breezy out there", "Hold onto your hat", "Crisp & breezy"};
      return pick(kWindDay, sizeof(kWindDay) / sizeof(kWindDay[0]));
    }
    if (hour >= 5 && hour <= 11 &&
        (cond.find("fog") != std::string_view::npos || cond.find("mist") != std::string_view::npos ||
         cond.find("haze") != std::string_view::npos)) {
      static constexpr const char *const kFogAm[] = {"Misty morning out", "Foggy start today", "Take it slow today"};
      return pick(kFogAm, sizeof(kFogAm) / sizeof(kFogAm[0]));
    }
    if (hour >= 7 && hour <= 20 && !std::isnan(temp_f)) {
      if (temp_f >= 88.0f) {
        static constexpr const char *const kHot[] = {"Stay cool today", "Warm one out there", "Beat the heat"};
        return pick(kHot, sizeof(kHot) / sizeof(kHot[0]));
      }
      if (temp_f <= 42.0f) {
        static constexpr const char *const kCold[] = {"Chilly out there", "Grab a warm coat", "Crisp air today"};
        return pick(kCold, sizeof(kCold) / sizeof(kCold[0]));
      }
    }
    if ((cond == "sunny" || cond == "clear-day" || cond == "clearday") &&
        hour >= 9 && hour < 17 && !std::isnan(temp_f) && temp_f >= 64.0f && temp_f <= 85.0f) {
      static constexpr const char *const kSunny[] = {
          "Beautiful day out", "Gorgeous out there", "Soak up the sun", "Bright & sunny"};
      return pick(kSunny, sizeof(kSunny) / sizeof(kSunny[0]));
    }
    if ((cond == "clear-night" || cond == "clearnight") &&
        (hour >= 21 || hour < 5) && (idx_base % 3U) == 0U) {
      static constexpr const char *const kStarry[] = {"Clear starry night", "Quiet night ahead"};
      return pick(kStarry, sizeof(kStarry) / sizeof(kStarry[0]));
    }
  }

  if (hour >= 5 && hour < 8) {
    if (day_of_week == 1) {
      static constexpr const char *const kEarlySun[] = {
          "Good morning", "Rise and shine", "Easy Sunday morning", "Happy weekend"};
      return pick(kEarlySun, sizeof(kEarlySun) / sizeof(kEarlySun[0]));
    }
    if (day_of_week == 7) {
      static constexpr const char *const kEarlySat[] = {"Good morning", "Rise and shine", "Happy weekend"};
      return pick(kEarlySat, sizeof(kEarlySat) / sizeof(kEarlySat[0]));
    }
    static constexpr const char *const kEarly[] = {"Good morning", "Rise and shine", "Early start today"};
    return pick(kEarly, sizeof(kEarly) / sizeof(kEarly[0]));
  }
  if (hour >= 8 && hour < 12) {
    if (day_of_week == 1) {
      static constexpr const char *const kAmSun[] = {
          "Good morning", "Have a great day", "Easy Sunday morning", "Happy weekend"};
      return pick(kAmSun, sizeof(kAmSun) / sizeof(kAmSun[0]));
    }
    if (day_of_week == 7) {
      static constexpr const char *const kAmSat[] = {"Good morning", "Have a great day", "Happy weekend"};
      return pick(kAmSat, sizeof(kAmSat) / sizeof(kAmSat[0]));
    }
    static constexpr const char *const kAm[] = {"Good morning", "Have a great day", "Ready for the day?"};
    return pick(kAm, sizeof(kAm) / sizeof(kAm[0]));
  }
  if (hour >= 12 && hour < 17) {
    if (day_of_week == 6) {
      static constexpr const char *const kPmFri[] = {
          "Good afternoon", "Hope today's great", "Enjoy the afternoon", "Almost the weekend"};
      return pick(kPmFri, sizeof(kPmFri) / sizeof(kPmFri[0]));
    }
    if (day_of_week == 1 || day_of_week == 7) {
      static constexpr const char *const kPmWknd[] = {
          "Good afternoon", "Hope today's great", "Enjoy the weekend"};
      return pick(kPmWknd, sizeof(kPmWknd) / sizeof(kPmWknd[0]));
    }
    static constexpr const char *const kPm[] = {"Good afternoon", "Hope today's great", "Enjoy the afternoon"};
    return pick(kPm, sizeof(kPm) / sizeof(kPm[0]));
  }
  if (hour >= 17 && hour < 22) {
    if (day_of_week == 6) {
      static constexpr const char *const kEveFri[] = {
          "Good evening", "Time to unwind", "Happy Friday", "Weekend is here", "Relax tonight"};
      return pick(kEveFri, sizeof(kEveFri) / sizeof(kEveFri[0]));
    }
    static constexpr const char *const kEve[] = {
        "Good evening", "Time to unwind", "Hope today was good", "Relax tonight"};
    return pick(kEve, sizeof(kEve) / sizeof(kEve[0]));
  }
  static constexpr const char *const kNight[] = {
      "Up late tonight?", "Rest easy tonight", "Sleep well", "Quiet hours"};
  return pick(kNight, sizeof(kNight) / sizeof(kNight[0]));
}

int &home_activity_overlay_page() { static int pg = 0; return pg; }
int &snoozed_alarm_slot() noexcept { return runtime_state().alarms.snoozed_alarm_slot; }
uint32_t &wake_greeting_start_ms() { static uint32_t ts = 0; return ts; }
bool &wake_greeting_latched() { static bool latched = false; return latched; }
const char *&wake_greeting_latched_text() { static const char *txt = nullptr; return txt; }
uint32_t &wake_greeting_seq() noexcept { static uint32_t seq = 0U; return seq; }

void dismiss_wake_greeting() {
  wake_greeting_latched() = false;
  wake_greeting_latched_text() = nullptr;
  runtime_state().nav.wake_greeting_pending = false;
}

bool is_wake_greeting_visible(uint32_t now_ms, bool enabled) {
  return enabled && wake_greeting_latched() && now_ms >= wake_greeting_start_ms() &&
         (now_ms - wake_greeting_start_ms()) < kWakeGreetingTotalMs;
}

bool is_wake_greeting_fading(uint32_t now_ms, bool enabled) {
  if (!enabled || !wake_greeting_latched() || now_ms < wake_greeting_start_ms()) return false;
  const uint32_t el = now_ms - wake_greeting_start_ms();
  return (el >= (kWakeGreetingHoldMs - 60U) && el <= (kWakeGreetingTotalMs + 60U));
}

bool is_doorbell_or_intercom_active() {
  return intercom_call_busy();
}

bool is_home_activity_carousel_animating(uint32_t now_ms) {
  sync_home_activity_away_sentinel();
  const uint32_t t0 = home_act_state().anim_start_ms;
  return t0 != 0U && (now_ms < t0 || (now_ms - t0) < kMotionMs);
}

bool is_home_activity_fading_out(uint32_t now_ms) {
  sync_home_activity_away_sentinel();
  const uint32_t t0 = home_act_state().fade_out_start_ms;
  return t0 != 0U && (now_ms < t0 || (now_ms - t0) < kMotionMs);
}

bool has_pending_home_activity_fade_settle(uint32_t now_ms) {
  sync_home_activity_away_sentinel();
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != 0) return false;
  const auto &st = home_act_state();
  if (st.fade_out_start_ms != 0U && now_ms >= st.fade_out_start_ms) {
    const uint32_t el = now_ms - st.fade_out_start_ms;
    if (el >= kMotionMs && el < (kMotionMs + 250U)) return true;
  }
  if (st.anim_start_ms != 0U && now_ms >= st.anim_start_ms) {
    const uint32_t el = now_ms - st.anim_start_ms;
    if (el >= kMotionMs && el < (kMotionMs + 250U)) return true;
  }
  return false;
}

bool home_activity_slide_active(uint32_t now_ms) {
  sync_home_activity_away_sentinel();
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != 0) return false;
  return (home_activity_card_shown() && is_home_activity_carousel_animating(now_ms)) ||
         is_home_activity_fading_out(now_ms);
}

uint32_t home_activity_next_rotate_due_ms(uint32_t now_ms) {
  sync_home_activity_away_sentinel();
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != 0 ||
      !home_activity_card_shown() || !s_act_deck_rotates) {
    return 0U;
  }
  return std::max<uint32_t>(1U, kHomeActivityRotateMs - (now_ms % kHomeActivityRotateMs));
}

bool home_activity_band(int &out_y0, int &out_y1) {
  sync_home_activity_away_sentinel();
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != 0) return false;
  if ((!home_activity_card_shown() && home_act_state().fade_out_start_ms == 0U) ||
      s_act_band_y1 <= s_act_band_y0) {
    return false;
  }
  out_y0 = s_act_band_y0;
  out_y1 = s_act_band_y1;
  return true;
}

const HomeActivityItem *home_activity_rendered_items(int &out_count) {
  out_count = s_rendered_act_count;
  return s_rendered_act_items;
}

int collect_home_activities(
    uint32_t now_ms, bool is_24h_format,
    bool stopwatch_running, uint32_t stopwatch_start_time, uint32_t stopwatch_elapsed_ms,
    bool music_playing, const std::string &music_title, const std::string &music_artist,
    uint32_t alarm_snooze_until,
    HomeActivityItem out_items[kMaxHomeActivity],
    int cur_hour, int cur_min,
    const std::string &calendar_agenda_raw,
    int cur_day_of_week,
    int snoozed_slot) {
  int count = 0;
  const uint8_t mask = activity_source_mask();
  auto source_enabled = [mask](int kind) noexcept -> bool {
    return (kind == 6) || ((mask & (1U << kind)) != 0U);
  };
  auto push_item = [&](HomeActivityItem &&item) {
    if (count >= kMaxHomeActivity || !source_enabled(item.kind)) return;
    out_items[count++] = std::move(item);
  };

  if (is_doorbell_or_intercom_active() && count < kMaxHomeActivity) {
    const auto &ic = intercom_call_state();
    std::string lbl = "Intercom • Live";
    if (ic.is_doorbell() || cam_call_active() || cam_listen_active()) {
      lbl = "Doorbell • Live";
    } else if (!ic.peer_name.empty()) {
      lbl = ic.peer_name + " • Live";
    }
    push_item({6, 0, true, true, true, std::move(lbl)});
  }

  auto *t_slots = timer_slots();
  const int t_cnt = std::clamp<int>(runtime_state().timers.active_count, 1, kMaxTimers);
  if (source_enabled(1)) {
    int run_order[kMaxTimers]{};
    int n_run = 0;
    for (int i = 0; i < t_cnt; ++i) {
      if (t_slots[i].running) run_order[n_run++] = i;
    }
    for (int a = 0; a < n_run - 1; ++a) {
      for (int b = a + 1; b < n_run; ++b) {
        if (t_slots[run_order[b]].remaining_sec < t_slots[run_order[a]].remaining_sec) {
          std::swap(run_order[a], run_order[b]);
        }
      }
    }
    for (int k = 0; k < n_run && count < kMaxHomeActivity; ++k) {
      const int i = run_order[k];
      const auto &s = t_slots[i];
      const std::string t_name = s.name.empty() ? ("Timer " + std::to_string(i + 1)) : s.name;
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%s • %02d:%02d", t_name.c_str(), s.remaining_sec / 60, s.remaining_sec % 60);
      push_item({1, i, true, true, true, std::string(buf)});
    }
  }

  if (alarm_snooze_until > 0 && source_enabled(4)) {
    push_item({4, 0, true, true, true, "Alarm • Snoozed"});
  }

  const uint32_t sw_ms = stopwatch_running ? (now_ms - stopwatch_start_time) : stopwatch_elapsed_ms;
  char sw_buf[48] = "";
  if (source_enabled(2) && (stopwatch_running || sw_ms > 0)) {
    std::snprintf(sw_buf, sizeof(sw_buf), "Stopwatch • %02d:%02d.%d",
                  static_cast<int>((sw_ms / 60000U) % 60U), static_cast<int>((sw_ms / 1000U) % 60U),
                  static_cast<int>((sw_ms / 100U) % 10U));
    if (stopwatch_running) {
      push_item({2, 0, true, true, true, std::string(sw_buf)});
    }
  }

  struct PendingAlarmEntry { int slot_1based = 0, mins_until = -1; std::string label{}; };
  PendingAlarmEntry pend_alarms[kMaxAlarms]{};
  int n_pend_alarms = 0;
  const int eff_snoozed = (alarm_snooze_until > 0) ? ((snoozed_slot >= 0) ? snoozed_slot : snoozed_alarm_slot()) : -1;
  if (source_enabled(4) && (alarm_snooze_until == 0 || eff_snoozed >= 1)) {
    const auto &prefs = persisted_prefs();
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    for (int i = 0; i < a_cnt; ++i) {
      if (alarm_snooze_until > 0 && (i + 1) == eff_snoozed) continue;
      const auto &ap = prefs.alarms[i];
      if (!ap.enabled || ap.hour > 23 || ap.minute > 59) continue;
      char t_buf[16], ap_buf[8] = "", buf[48];
      format_time_hhmm(ap.hour, ap.minute, is_24h_format, t_buf, sizeof(t_buf), ap_buf);
      if (!is_24h_format && ap_buf[0] != '\0') std::snprintf(buf, sizeof(buf), "Alarm • %s %s", t_buf, ap_buf);
      else std::snprintf(buf, sizeof(buf), "Alarm • %s", t_buf);
      const int mins_u = next_alarm_minutes_until(
          ap.hour, ap.minute, true, ap.recurrence, cur_hour, cur_min, cur_day_of_week);
      pend_alarms[n_pend_alarms++] = {i + 1, mins_u, std::string(buf)};
    }
    for (int a = 0; a < n_pend_alarms - 1; ++a) {
      for (int b = a + 1; b < n_pend_alarms; ++b) {
        const int ma = (pend_alarms[a].mins_until > 0) ? pend_alarms[a].mins_until : 999999;
        const int mb = (pend_alarms[b].mins_until > 0) ? pend_alarms[b].mins_until : 999999;
        if (mb < ma) std::swap(pend_alarms[a], pend_alarms[b]);
      }
    }
  }

  for (int a = 0; a < n_pend_alarms && count < kMaxHomeActivity; ++a) {
    const int mu = pend_alarms[a].mins_until;
    if (mu > 0 && mu <= kUpcomingAlarmPinMinutes) {
      push_item({4, pend_alarms[a].slot_1based, false, true, true, pend_alarms[a].label});
    }
  }

  const auto &ms = media_state();
  if (music_playing) music_queue_cleared() = false;
  const bool is_paused_st = is_music_paused_effective(music_playing, ms.is_local, ms.state);
  const bool has_valid_track = !music_title.empty() || !ms.title.empty();
  if (source_enabled(3) && (music_playing || !music_queue_cleared()) &&
      audio_session().is_music_visible_on_home_activity(music_playing, is_paused_st, has_valid_track, now_ms)) {
    std::string m_txt = !music_title.empty() ? music_title : ms.title;
    if (m_txt.empty()) m_txt = "Now Playing";
    else if (!music_artist.empty()) m_txt = music_artist + " • " + m_txt;
    push_item({3, 0, music_playing, false, true, std::move(m_txt)});
  }

  for (int a = 0; a < n_pend_alarms && count < kMaxHomeActivity; ++a) {
    const int mu = pend_alarms[a].mins_until;
    if (mu > kUpcomingAlarmPinMinutes && mu <= kUpcomingAlarmDeckMinutes) {
      push_item({4, pend_alarms[a].slot_1based, false, false, true, pend_alarms[a].label});
    }
  }

  if (source_enabled(1)) {
    for (int i = 0; i < t_cnt && count < kMaxHomeActivity; ++i) {
      if (!t_slots[i].running && t_slots[i].paused) {
        const auto &s = t_slots[i];
        const std::string t_name = s.name.empty() ? ("Timer " + std::to_string(i + 1)) : s.name;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s • %02d:%02d", t_name.c_str(), s.remaining_sec / 60, s.remaining_sec % 60);
        push_item({1, i, false, false, true, std::string(buf)});
      }
    }
  }
  if (source_enabled(2) && !stopwatch_running && sw_ms > 0) {
    push_item({2, 0, false, false, true, std::string(sw_buf)});
  }

  CalendarRecord cal_recs[8];
  size_t n_cal = 0U;
  int added_today = 0;
  if (source_enabled(5)) {
    n_cal = parse_calendar_records(calendar_agenda_raw, cal_recs, 8);
    for (size_t c = 0; c < n_cal && added_today < 3 && count < kMaxHomeActivity; ++c) {
      if (cal_recs[c].time.rfind("TODAY", 0) == 0) {
        push_item({5, static_cast<int>(c), false, false, true,
                   format_agenda_time_label(cal_recs[c].time, is_24h_format) + " • " + std::string(cal_recs[c].title)});
        ++added_today;
      }
    }
  }

  for (int a = 0; a < n_pend_alarms && count < kMaxHomeActivity; ++a) {
    const int mu = pend_alarms[a].mins_until;
    if (mu <= 0 || mu > kUpcomingAlarmDeckMinutes) {
      push_item({4, pend_alarms[a].slot_1based, false, false, false, pend_alarms[a].label});
    }
  }
  if (source_enabled(5) && added_today == 0 && n_cal > 0) {
    push_item({5, 0, false, false, false,
               format_agenda_time_label(cal_recs[0].time, is_24h_format) + " • " + std::string(cal_recs[0].title)});
  }

  return count;
}

namespace {

LATTER_NOINLINE const HomeActivityItem *collect_home_activities_cached(
    const UiFrameContext &ctx, bool music_playing,
    const std::string &music_title, const std::string &music_artist,
    int &out_count) {
  static HomeActivityItem s_memo_items[kMaxHomeActivity]{};
  static int s_memo_count = -1;
  static HomeActivitiesMemoKey s_memo_key{};

  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ms = media_state();
  const auto &cs = calendar_state();
  const auto *ts_chk = timer_slots();
  const uint32_t now_ms = ctx.now_ms;
  const bool is_24h = prefs.is_24h();
  const bool eff_cleared = music_playing ? false : music_queue_cleared();
  const bool eff_paused = !eff_cleared && is_music_paused_effective(music_playing, ms.is_local, ms.state);

  HomeActivitiesMemoKey cur_key{};
  cur_key.sw_tick = rs.stopwatch.running ? ((now_ms - rs.stopwatch.start_time_ms) / 100U)
                                         : (rs.stopwatch.elapsed_ms / 100U);
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
  cur_key.t_count = static_cast<uint8_t>(t_cnt);
  cur_key.a_count = static_cast<uint8_t>(a_cnt);
  cur_key.t_flags = rs.stopwatch.running ? (1U << 16) : 0U;
  for (int i = 0; i < t_cnt; ++i) {
    if (ts_chk[i].running) cur_key.t_flags |= (1U << (i * 2));
    if (ts_chk[i].paused) cur_key.t_flags |= (1U << (i * 2 + 1));
    cur_key.t_rem[i] = ts_chk[i].remaining_sec;
    cur_key.t_names[i] = ts_chk[i].name;
  }
  cur_key.a_en = 0U;
  for (int i = 0; i < a_cnt; ++i) {
    cur_key.a_h[i] = prefs.alarms[i].hour;
    cur_key.a_m[i] = prefs.alarms[i].minute;
    cur_key.a_rec[i] = prefs.alarms[i].recurrence;
    if (prefs.alarms[i].enabled) cur_key.a_en |= static_cast<uint8_t>(1U << i);
  }
  cur_key.is_24h = is_24h;
  cur_key.music_on = music_playing;
  cur_key.music_cleared = eff_cleared;
  cur_key.music_vis = (music_playing || !eff_cleared) &&
                      audio_session().is_music_visible_on_home_activity(
                          music_playing, eff_paused, !music_title.empty() || !ms.title.empty(), now_ms);
  cur_key.m_title = music_title;
  cur_key.m_artist = music_artist;
  cur_key.snooze = rs.alarms.snooze_until;
  cur_key.snooze_slot = (rs.alarms.snooze_until > 0) ? snoozed_alarm_slot() : -1;
  cur_key.cur_h = ctx.now.is_valid() ? ctx.now.hour : -1;
  cur_key.cur_m = ctx.now.is_valid() ? ctx.now.minute : -1;
  cur_key.cur_dow = ctx.now.is_valid() ? ctx.now.day_of_week : -1;
  cur_key.src_mask = activity_source_mask();
  cur_key.cal_raw = cs.summary;
  cur_key.intercom_on = is_doorbell_or_intercom_active();
  cur_key.doorbell_st = intercom_call_state().state;
  cur_key.intercom_peer = intercom_call_state().peer_name;

  if (s_memo_count < 0 || !(s_memo_key == cur_key)) {
    s_memo_count = collect_home_activities(
        now_ms, is_24h, rs.stopwatch.running, rs.stopwatch.start_time_ms, rs.stopwatch.elapsed_ms,
        music_playing, music_title, music_artist, rs.alarms.snooze_until,
        s_memo_items, cur_key.cur_h, cur_key.cur_m, cs.summary, cur_key.cur_dow, cur_key.snooze_slot);
    cur_key.music_cleared = music_queue_cleared();
    s_memo_key = std::move(cur_key);
  }
  out_count = s_memo_count;
  store_rendered_activity_snapshot(s_memo_items, s_memo_count);
  return s_memo_items;
}

#if LATTER_HAS_BATTERY
LATTER_NOINLINE void render_battery_indicator(
    Rgb565Surface &it, int anchor_x, int by, float batt, bool is_charging,
    UiFontView font_batt, const UiColor &text_col,
    const UiColor &col_gold, const UiColor &col_green, bool right_align = false) {
  if (std::isnan(batt) || font_batt == nullptr) return;
  char batt_str[16];
  std::snprintf(batt_str, sizeof(batt_str), "%.0f%%", batt);
  int tw = 0, xo = 0, base = 0, th = 0;
  font_batt->measure(batt_str, &tw, &xo, &base, &th);
  const int ref_h = std::max(10, th > 0 ? th : dp_px(18));
  const int body_h = std::clamp((ref_h * 78) / 100, 10, 22);
  const int body_w = std::max(7, (body_h * 62) / 100);
  const int cap_w = std::max(3, body_w / 2);
  const int cap_h = (body_h >= 14) ? 2 : 1;
  const int gap = std::max(4, body_w / 2);
  const int total_w = body_w + gap + tw;
  const int left_x = right_align ? (anchor_x - total_w) : (anchor_x - total_w / 2);
  const int bx = left_x + body_w / 2;
  const int text_cx = left_x + body_w + gap + tw / 2;
  ui::shadow_print(it, text_cx, by, font_batt, text_col, UiTextAlign::CENTER, batt_str);
  if (is_charging) {
    const int dx = std::max(2, body_w / 3);
    const int dy = std::max(5, body_h / 2 + 1);
    fast_filled_triangle(it, bx + dx, by - dy, bx - dx, by, bx + 1, by, col_gold);
    fast_filled_triangle(it, bx - 1, by, bx + 2, by, bx - dx, by + dy, col_gold);
  } else {
    const int y0 = by - body_h / 2;
    fill_rect_row_major(it, bx - cap_w / 2, y0 - cap_h, cap_w, cap_h, col_green);
    fast_rect_outline(it, bx - body_w / 2, y0, body_w, body_h, col_green);
    const int inner_h = std::max(2, body_h - 4);
    const int inner_w = std::max(2, body_w - 4);
    const int fill_h = static_cast<int>(std::clamp((batt / 100.0f) * static_cast<float>(inner_h), 1.0f, static_cast<float>(inner_h)));
    fill_rect_row_major(it, bx - inner_w / 2, (y0 + body_h - 2) - fill_h, inner_w, fill_h, col_green);
  }
}
#endif

LATTER_NOINLINE void draw_home_activity_row_contents(
    Rgb565Surface &it, int row_y, const HomeActivityItem &cur_act,
    bool has_dropdown_ext, bool is_list_row, UiFontView font_small,
    UiColor card_bg, UiColor btn_bg, UiColor col_silver, UiColor col_white,
    float alpha = 1.0f, bool is_two_row_card = false) {
  const UiColor fg_w   = (alpha >= 0.99f) ? col_white       : lerp_color(card_bg, col_white, alpha);
  const UiColor fg_sh  = (alpha >= 0.99f) ? kChromeShadow   : lerp_color(card_bg, kChromeShadow, alpha);
  const UiColor fg_sec = (alpha >= 0.99f) ? col_silver : lerp_color(card_bg, col_silver, alpha);
  const UiColor fg_btn = (alpha >= 0.99f) ? btn_bg          : lerp_color(card_bg, btn_bg, alpha);

  const int card_w     = is_list_row ? layout().list_card_w : layout().home_activity_w();
  const int card_left  = SCREEN_CX - (card_w / 2), card_right = card_left + card_w;
  const int act_col_w  = dp_px(56);
  const int drop_col_w = dp_px(52);
  const int gx         = is_list_row ? (card_left + dp_px(18)) : (card_left + dp_px(28));
  const int txt_x      = is_list_row ? (card_left + dp_px(33)) : (card_left + dp_px(48));
  const int div1_x     = is_list_row ? (card_right - dp_px(44))
                                     : (has_dropdown_ext ? (card_right - drop_col_w - act_col_w) : (card_right - act_col_w));
  const int act_bx     = is_list_row ? (card_right - dp_px(22))
                                     : (has_dropdown_ext ? (card_right - drop_col_w - act_col_w / 2) : (card_right - act_col_w / 2));
  const int max_txt    = std::max(64, div1_x - txt_x - dp_px(8));
  const int btn_r      = is_list_row ? dp_px(13)
                                     : (is_two_row_card ? dp_px(17) : dp_px(18));
  const int icon_r = is_list_row ? dp_px(8) : dp_px(10);
  const int icon_px = std::max(14, 2 * icon_r);
  const bool icon_sh = (alpha >= 0.85f);
  if (cur_act.kind == 1) render_mdi_icon(it, "mdi:timer-sand", gx, row_y, icon_px, fg_w, icon_sh);
  else if (cur_act.kind == 2) render_mdi_icon(it, "mdi:timer-outline", gx, row_y, icon_px, fg_w, icon_sh);
  else if (cur_act.kind == 3) render_mdi_icon(it, "mdi:music", gx, row_y, icon_px, fg_w, icon_sh);
  else if (cur_act.kind == 5) render_mdi_icon(it, "mdi:calendar-month", gx, row_y, icon_px, fg_w, icon_sh);
  else if (cur_act.kind == 6) render_mdi_icon(it, "mdi:phone-in-talk", gx, row_y, icon_px, fg_w, icon_sh);
  else render_mdi_icon(it, "mdi:alarm", gx, row_y, icon_px, fg_w, icon_sh);

  struct FitActMemo { std::string raw{}, fitted{}; int max_w{-1}; const void *font{nullptr}; };
  static FitActMemo fit_memos[4];
  static uint8_t fit_memo_rr = 0;
  const std::string *fit_ptr = nullptr;
  for (auto &m : fit_memos) {
    if (m.max_w == max_txt && m.font == font_small.handle && m.raw == cur_act.label) {
      fit_ptr = &m.fitted;
      break;
    }
  }
  if (fit_ptr == nullptr) {
    auto &slot = fit_memos[fit_memo_rr++ & 3U];
    slot = {cur_act.label, fit_text_to_width_font(cur_act.label, max_txt, font_small), max_txt, font_small.handle};
    fit_ptr = &slot.fitted;
  }
  fast_print(it, txt_x + 1, row_y + 1, font_small, fg_sh, UiTextAlign::CENTER_LEFT, fit_ptr->c_str());
  fast_print(it, txt_x, row_y, font_small, fg_w, UiTextAlign::CENTER_LEFT, fit_ptr->c_str());

  if (alpha >= 0.99f) {
    render_glass_circle(it, act_bx, row_y, btn_r, fg_btn, fg_sec);
  } else if (alpha > 0.01f && btn_r > 1) {
    const int d = 2 * btn_r + 1;
    GlassBackdrop btn_bd{};
    UiColor btn_eff{}, btn_rim{};
    int raw_at = 0, raw_ab = 0, raw_rt = 0, raw_rb = 0;
    resolve_styled_glass(act_bx - btn_r, row_y - btn_r, d, d, fg_btn, fg_sec,
                         GlassVariant::Clear, kChromeGlassSheen, -1, false,
                         btn_bd, btn_eff, btn_rim, raw_at, raw_ab, raw_rt, raw_rb);
    const int at = static_cast<int>(std::lround(static_cast<float>(raw_at) * alpha));
    const int ab = static_cast<int>(std::lround(static_cast<float>(raw_ab) * alpha));
    const int rt_a = static_cast<int>(std::lround(static_cast<float>(raw_rt) * alpha));
    const int rb_a = static_cast<int>(std::lround(static_cast<float>(raw_rb) * alpha));
    if (rt_a > 0 || rb_a > 0 || at > 0 || ab > 0) {
      fill_round_rect_glass_rimmed(it, act_bx - btn_r, row_y - btn_r, d, d, static_cast<float>(btn_r) + 0.5f,
                                   btn_rim, rt_a, rb_a, btn_eff, at, ab,
                                   std::max(0.5f, static_cast<float>(btn_r) - 0.5f));
    }
  }

  const char *act_slug = (cur_act.kind == 5) ? "mdi:chevron-right"
                       : (cur_act.kind == 4) ? "mdi:close"
                       : (cur_act.kind == 6) ? "mdi:stop"
                       : (cur_act.is_active ? "mdi:pause" : "mdi:play");
  render_mdi_icon(it, act_slug, act_bx, row_y, std::max(14, (btn_r * 13) / 10), fg_w, icon_sh);
}

LATTER_NOINLINE void render_home_activity_list_row(
    Rgb565Surface &it, int cx, int pill_y, int card_h, const HomeActivityItem &cur_act,
    UiFontView font_small, UiColor col_silver, UiColor col_white,
    UiColor card_bg, UiColor card_brd, UiColor btn_bg) {
  const int card_w = layout().list_card_w;
  const int div1_x = cx + (card_w / 2) - dp_px(44);
  const int div_h = dp_px(14);
  const UiColor surf_bg = render_card_box(it, cx - card_w / 2, pill_y - card_h / 2, card_w, card_h,
                                          card_bg, card_brd, kRadiusCardPx(), GlassVariant::Clear, col_white, true);
  draw_home_activity_row_contents(it, pill_y, cur_act, false, true, font_small,
                                  surf_bg, btn_bg, col_silver, col_white, 1.0f);
  fast_line(it, div1_x, pill_y - div_h, div1_x, pill_y + div_h, card_brd);
}

LATTER_NOINLINE void draw_activity_card_chrome(
    Rgb565Surface &it, int cx, int card_x0, int card_w, int card_h, int cur_cy,
    int y_top_slot, int y_bot_slot, int rows, bool has_drop, bool show_bot_div,
    float surf_alpha, float row_sep_a, UiColor card_bg, UiColor col_white) {
  (void)cx;
  const UiColor div_col = (surf_alpha >= 0.99f) ? kChromeCardBrdOn : lerp_color(card_bg, kChromeCardBrdOn, surf_alpha);
  const int card_right = card_x0 + card_w;
  const int act_col_w = dp_px(56);
  const int drop_col_w = dp_px(52);
  const int div2_x = card_right - drop_col_w;
  const int div1_x = has_drop ? (card_right - drop_col_w - act_col_w) : (card_right - act_col_w);

  if (row_sep_a > 0.05f) {
    const int sep_x0 = card_x0 + dp_px(18), sep_x1 = (has_drop ? div2_x : card_right) - dp_px(12);
    if (sep_x1 > sep_x0) {
      const UiColor sep_col = (row_sep_a >= 0.99f) ? kChromeCardBrdOn : lerp_color(card_bg, kChromeCardBrdOn, row_sep_a);
      fast_hline(it, sep_x0, cur_cy, sep_x1 - sep_x0 + 1, sep_col);
    }
  }
  if (rows == 2) {
    const int div_h = dp_px(16);
    fast_line(it, div1_x, y_top_slot - div_h, div1_x, y_top_slot + div_h, div_col);
    if (show_bot_div) fast_line(it, div1_x, y_bot_slot - div_h, div1_x, y_bot_slot + div_h, div_col);
  } else {
    const int div_h = dp_px(18);
    fast_line(it, div1_x, cur_cy - div_h, div1_x, cur_cy + div_h, div_col);
  }
  if (has_drop) {
    const int col_h = std::max(dp_px(12), card_h / 2 - dp_px(10));
    fast_line(it, div2_x, cur_cy - col_h, div2_x, cur_cy + col_h, div_col);
    const UiColor chev_col = (surf_alpha >= 0.99f) ? col_white : lerp_color(card_bg, col_white, surf_alpha);
    const int d_bx = card_right - drop_col_w / 2, ch_w = dp_px(8), ch_h = dp_px(4);
    for (int w = -1; w <= 1; w++) {
      fast_line(it, d_bx - ch_w, cur_cy - ch_h + w, d_bx, cur_cy + ch_h + w, chev_col);
      fast_line(it, d_bx + ch_w, cur_cy - ch_h + w, d_bx, cur_cy + ch_h + w, chev_col);
    }
  }
}

LATTER_NOINLINE bool draw_glass_activity_surface(
    Rgb565Surface &it, int card_x0, int card_y0, int card_w, int box_h, float surf_alpha,
    bool sample_bd, UiColor col_bg, UiColor col_white, UiColor &out_card_bg) {
  if (box_h <= 4 || surf_alpha <= 0.01f) return false;
  if ((card_y0 + box_h) <= clip_y0() || card_y0 > clip_y1()) return false;
  const UiColor tint = kChromeGlassTint;
  const int card_r = std::min(box_h / 2, std::max(14, dp_px(16)));
  const bool full_opaque = (surf_alpha >= 0.995f);

  const int prev_clip_y0 = clip_y0(), prev_clip_y1 = clip_y1();
  if (!full_opaque) {
    const int sc_y0 = std::max(prev_clip_y0, card_y0), sc_y1 = std::min(prev_clip_y1, card_y0 + box_h - 1);
    if (sc_y0 > sc_y1) return false;
    set_clip_y_band(sc_y0, sc_y1);
  }

  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int raw_a_top = 0, raw_a_bot = 0, raw_rim_top = 0, raw_rim_bot = 0;
  const bool want_sample = full_opaque ? sample_bd : true;
  resolve_styled_glass(card_x0, card_y0, card_w, box_h, tint, kChromeCardBorder,
                       GlassVariant::Clear, col_white, -1, want_sample,
                       bd, eff_tint, rim_col, raw_a_top, raw_a_bot, raw_rim_top, raw_rim_bot);
  const int a_top = full_opaque ? raw_a_top : static_cast<int>(std::lround(static_cast<float>(raw_a_top) * surf_alpha));
  const int a_bot = full_opaque ? raw_a_bot : static_cast<int>(std::lround(static_cast<float>(raw_a_bot) * surf_alpha));
  const int rim_top = full_opaque ? raw_rim_top : static_cast<int>(std::lround(static_cast<float>(raw_rim_top) * surf_alpha));
  const int rim_bot = full_opaque ? raw_rim_bot : static_cast<int>(std::lround(static_cast<float>(raw_rim_bot) * surf_alpha));
  if (full_opaque || rim_top > 0 || rim_bot > 0 || a_top > 0 || a_bot > 0) {
    fill_round_rect_glass_rimmed(it, card_x0, card_y0, card_w, box_h, static_cast<float>(card_r),
                                 rim_col, rim_top, rim_bot, eff_tint, a_top, a_bot,
                                 std::max(0.5f, static_cast<float>(card_r) - 1.0f));
  }
  if (full_opaque) {
    out_card_bg = (sample_bd && bd.valid) ? mix_color_q8(bd.mean, eff_tint, (a_top + a_bot) / 2) : eff_tint;
  } else {
    out_card_bg = mix_color_q8(bd.valid ? bd.mean : col_bg, eff_tint, (a_top + a_bot) / 2);
    set_clip_y_band(prev_clip_y0, prev_clip_y1);
  }
  return true;
}

LATTER_NOINLINE void render_home_active_items_subpage(
    Rgb565Surface &it, const UiFrameContext &ctx,
    const HomeActivityItem *act_items, int act_count, bool is_24h_format) {
  const int cx = ctx.cx, cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  char hdr_buf[36] = "ACTIVE ITEMS";
  if (ctx.now.is_valid()) {
    char t_sub[16];
    format_time_hhmm(ctx.now.hour, ctx.now.minute, is_24h_format, t_sub, sizeof(t_sub));
    std::snprintf(hdr_buf, sizeof(hdr_buf), "ACTIVE  •  %s", t_sub);
  }
  render_page_header(it, cx, hdr_buf, ctx.font_small);

  if (act_count <= 0) {
    render_empty_state(it, cx, cy, "No active activities", ctx.font_small, ctx.col_slate);
  } else {
    const int per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
    const int total_pages = std::max(1, (act_count + per_pg - 1) / per_pg);
    if (home_activity_overlay_page() >= total_pages || home_activity_overlay_page() < 0) home_activity_overlay_page() = 0;
    const int start_i = home_activity_overlay_page() * per_pg;
    const int vis_cnt = std::min(per_pg, act_count - start_i);
    const int act_bounce_y = edge_bounce().offset_px(PageId::HOME, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);
    const int card_w = layout().list_card_w;
    const int card_h = layout().list_h;
    const int card_left = cx - card_w / 2;
    const int act_col_w = std::min(card_w / 2, std::max(dp_px(44), layout().min_hit_px()));
    const int open_w = std::max(24, card_w - act_col_w);
    for (int row = 0; row < vis_cnt; row++) {
      const int y_mid = layout().list_row_y(row) + act_bounce_y;
      render_home_activity_list_row(it, cx, y_mid, card_h, act_items[start_i + row], ctx.font_small,
                                    ctx.col_silver, ctx.col_white,
                                    kChromeGlassTint, kChromeCardBorder, kChromeGlassTint);
      const int16_t item_idx = static_cast<int16_t>(start_i + row);
      frame_hits().add_rect(card_left, y_mid - card_h / 2, open_w, card_h,
                            WidgetId::LIST_SLOT_BASE + static_cast<uint16_t>(row),
                            kHitTap, item_idx);
      frame_hits().add_rect(card_left + open_w, y_mid - card_h / 2, act_col_w, card_h,
                            WidgetId::HOME_ACT_OVERLAY_ACTION_BASE + static_cast<uint16_t>(row),
                            kHitTap, item_idx);
    }
    if (total_pages > 1) {
      render_vertical_page_pips(it, home_activity_overlay_page() > 0, home_activity_overlay_page() + 1 < total_pages,
                                ctx.col_bg, ctx.col_silver);
    }
  }
  render_back_button(it, cx, ctx.font_small, layout().back_y, "< Back");
}

LATTER_NOINLINE void render_home_dock(
    Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const bool draw_dock = (clip_y1() >= dock_dirty_band_y0() && clip_y0() < SCREEN_H);
  ShortcutItem *dock_items = draw_dock ? dock_items_scratch() : nullptr;
  const int dock_count = draw_dock
                             ? collect_effective_dock_items(dock_items, kMaxEffectiveDockItems)
                             : count_effective_dock_items(kMaxEffectiveDockItems);
  if (dock_count <= 0) return;

  const int dock_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
  const int total_dock_pages = (dock_count + dock_cap - 1) / dock_cap;
  if (home_dock_page() < 0 || home_dock_page() >= total_dock_pages) home_dock_page() = 0;
  int win_xs[kMaxDockSlots] = {};
  get_home_dock_window_xs(dock_count, home_dock_page(), win_xs);
  const int start_idx = get_home_dock_start_index(dock_count, home_dock_page());
  const int vis_count = std::min(dock_cap, dock_count - start_idx);
  const int dock_y = ly.dock_y, dock_r = ly.dock_r, dock_pad = std::max(0, ly.dock_hit_r() - dock_r);
  const int dock_gutter_w = std::max(12, dp_px(26));
  if (total_dock_pages > 1 && home_dock_page() > 0 && vis_count > 0) {
    const int lx1 = win_xs[0] - dock_r - 6;
    const int lx0 = std::max(0, lx1 - dock_gutter_w);
    if (lx1 - lx0 >= 8) {
      frame_hits().add_rect(lx0, dock_y - dock_r, lx1 - lx0, 2 * dock_r,
                            WidgetId::MODE_BAR_LEFT, kHitTap);
    }
  }
  for (int v = 0; v < vis_count; v++) {
    frame_hits().add_circle(win_xs[v], dock_y, dock_r, WidgetId::DOCK_SLOT_BASE + static_cast<uint16_t>(v),
                            kHitTap | kHitCircle, static_cast<int16_t>(start_idx + v), dock_pad);
  }
  if (total_dock_pages > 1 && home_dock_page() + 1 < total_dock_pages && vis_count > 0) {
    const int rx0 = win_xs[vis_count - 1] + dock_r + 6;
    const int rx1 = std::min(SCREEN_W - 1, rx0 + dock_gutter_w);
    if (rx1 - rx0 >= 8) {
      frame_hits().add_rect(rx0, dock_y - dock_r, rx1 - rx0, 2 * dock_r,
                            WidgetId::MODE_BAR_RIGHT, kHitTap);
    }
  }

  const float anim_start = home_dock_anim().step_window(start_idx, now_ms);
  // Keep Dock hit-region registration above unconditional (DirtyBandTracker clears frame_hits()
  // every frame), and skip the Dock pixel-draw pass (and ShortcutItem string copies) above it.
  if (draw_dock) {
    const int dock_bounce_x = edge_bounce().offset_px(PageId::HOME, GestureAxisLock::Horizontal, now_ms, LATTER_PANEL_PPI);
    const int stride = get_dock_slot_stride(win_xs, vis_count);
    const int left_cx = win_xs[0], right_cx = win_xs[vis_count - 1], clip_pad = stride / 2 + dock_r, icon_r = ui::dock_icon_r(dock_r);

    for (int g_idx = 0; g_idx < dock_count; g_idx++) {
      const float rel_slot = static_cast<float>(g_idx) - anim_start;
      if (rel_slot < -0.85f || rel_slot > static_cast<float>(vis_count - 1) + 0.85f) continue;
      const int bx = left_cx + static_cast<int>(std::roundf(rel_slot * static_cast<float>(stride))) + dock_bounce_x;
      if (bx < left_cx - clip_pad || bx > right_cx + clip_pad) continue;

      float alpha = 1.0f;
      if (rel_slot < 0.0f) alpha = std::max(0.15f, 1.0f + rel_slot * 1.15f);
      else if (rel_slot > static_cast<float>(vis_count - 1)) alpha = std::max(0.15f, 1.0f - (rel_slot - static_cast<float>(vis_count - 1)) * 1.15f);

      const ShortcutItem &item = dock_items[g_idx];
      const bool is_entity = (item.kind == ShortcutKind::ENTITY);
      const bool item_active = is_entity && (item.state == 1);
      const bool item_off = is_entity && (item.state == 0);
      const bool item_unavail = is_entity && (item.state == 2);
      const bool is_inverted = (item.badge_style == ShortcutBadgeStyle::INVERTED);
      const bool has_accent = (item.accent != ShortcutAccent::DEFAULT);
      const UiColor accent_col = ui::resolve_shortcut_accent_color(
          item.accent, ctx, ctx.theme_primary, item.custom_accent_rgb);
      const int d = 2 * dock_r + 1;

      UiColor slot_fg_c = ctx.col_white;
      bool icon_shadow = (alpha > 0.55f);

      if (is_inverted) {
        const UiColor base_orb = item_unavail ? ctx.col_gray : (has_accent ? accent_col : ctx.col_white);
        const int rim_top = static_cast<int>(std::roundf(88.0f * alpha));
        const int rim_bot = static_cast<int>(std::roundf(24.0f * alpha));
        if (alpha >= 0.99f) {
          fill_round_rect_aa(it, bx - dock_r, dock_y - dock_r, d, d,
                             static_cast<float>(dock_r) + 0.5f, base_orb, base_orb, 0);
        } else {
          const int orb_a = std::clamp(static_cast<int>(std::roundf(256.0f * alpha)), 0, 256);
          fill_round_rect_glass(it, bx - dock_r, dock_y - dock_r, d, d,
                                static_cast<float>(dock_r) + 0.5f, base_orb, orb_a, orb_a);
        }
        if (rim_top > 0 || rim_bot > 0) {
          fill_round_rect_glass(it, bx - dock_r, dock_y - dock_r, d, d,
                                static_cast<float>(dock_r) + 0.5f, kChromeGlassSheen, rim_top, rim_bot, 1);
        }
        const UiColor inv_glyph = inverted_badge_glyph_color(base_orb);
        slot_fg_c = (alpha >= 0.99f) ? inv_glyph : lerp_color(base_orb, inv_glyph, alpha);
        icon_shadow = false;
      } else {
        const bool show_tint = !item_unavail && (item_active || (has_accent && !item_off));
        const UiColor raw_bg = item_active ? ui::chrome_card_bg_on() : kChromeGlassTint;
        const UiColor raw_brd = show_tint ? accent_col : kChromeCardBorder;
        GlassBackdrop dock_bd{};
        UiColor eff_tint{}, rim_col{};
        int raw_a_top = 0, raw_a_bot = 0, raw_rim_top = 0, raw_rim_bot = 0;
        resolve_styled_glass(bx - dock_r, dock_y - dock_r, d, d, raw_bg, raw_brd,
                             GlassVariant::Clear, kChromeGlassSheen, -1, false,
                             dock_bd, eff_tint, rim_col, raw_a_top, raw_a_bot, raw_rim_top, raw_rim_bot);
        const int a_top = static_cast<int>(std::roundf(static_cast<float>(raw_a_top) * alpha));
        const int a_bot = static_cast<int>(std::roundf(static_cast<float>(raw_a_bot) * alpha));
        const int rim_boost_top = item_active ? 48 : (show_tint ? 32 : 0);
        const int rim_boost_bot = item_active ? 36 : (show_tint ? 24 : 0);
        const int sheen_top = static_cast<int>(std::roundf(static_cast<float>(std::min(255, raw_rim_top + rim_boost_top)) * alpha));
        const int sheen_bot = static_cast<int>(std::roundf(static_cast<float>(std::min(255, raw_rim_bot + rim_boost_bot)) * alpha));
        fill_round_rect_glass_rimmed(it, bx - dock_r, dock_y - dock_r, d, d, static_cast<float>(dock_r) + 0.5f,
                                     rim_col, sheen_top, sheen_bot, eff_tint, a_top, a_bot,
                                     static_cast<float>(dock_r) - 0.5f);

        const UiColor base_fg = item_unavail
                                    ? ctx.col_gray
                                    : (item_off
                                           ? (has_accent ? ctx.col_slate : ctx.col_white)
                                           : (has_accent ? accent_col : ctx.col_white));
        slot_fg_c = scale_color(base_fg, alpha);
      }

      if (item.kind == ShortcutKind::ROUTE && item.icon.empty()) {
        ui::draw_route_icon(it, item.route_id, bx, dock_y, icon_r, slot_fg_c, icon_shadow);
      } else {
        char state_slug_buf[96];
        const std::string_view eff_slug =
            is_entity ? resolve_state_mdi_slug(item.icon, item.state, state_slug_buf, sizeof(state_slug_buf))
                      : std::string_view(item.icon);
        render_mdi_icon(it, eff_slug, bx, dock_y, std::max(16, 2 * icon_r), slot_fg_c, icon_shadow,
                        (item.kind == ShortcutKind::ROUTE) ? "mdi:apps" : "mdi:gesture-tap-button");
      }
    }
    render_viewport_scrollbar(it, cx, ly.dock_pips_y, dock_count, anim_start, ctx.theme_primary, false);
  }
}

}  // namespace

void render_home_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  sync_home_activity_away_sentinel();

  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ws = weather_state();
  const auto &ms = media_state();

  const int cx = ctx.cx, cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  const int home_subpage = rs.nav.home_subpage;
  const bool is_24h_format = prefs.is_24h();
  const bool show_weather_bg = ctx.home_weather_bg;
  const bool show_wake_greeting = ctx.home_wake_greeting;

  const bool is_rem_media = !ms.is_local;
  const bool music_playing = is_music_playing_effective(is_rem_media, ctx.local_media_playing, ms.state, now_ms);
  const std::string music_title = (is_rem_media || ctx.track_title.empty()) ? ms.title : ctx.track_title.str();
  const std::string music_artist = (is_rem_media || ctx.track_artist.empty()) ? ms.artist : ctx.track_artist.str();

  const bool sim_override_on = (!ctx.weather_sim_opt.empty() && ctx.weather_sim_opt != "live");
  const bool has_day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const bool has_custom_wallpaper = (!ac.wallpaper_url.empty() && !has_day_night_sky &&
                                     ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                                     ctx.home_wallpaper_art.get_width() > 0);
  const bool dns_known = has_known_day_night_phase(ws.sun_state, ctx.now.is_valid(), ctx.now.hour);
  const bool dns_night = dns_known && resolve_day_night_sky_is_night(ws.sun_state, ctx.now.is_valid(), ctx.now.hour);
  const BackdropMode bd_mode = resolve_backdrop_mode(
      PageId::HOME, home_subpage, show_weather_bg, prefs.weather_app_background,
      sim_override_on, has_custom_wallpaper, has_day_night_sky);

  int act_count = 0;
  const HomeActivityItem *act_items = collect_home_activities_cached(ctx, music_playing, music_title, music_artist, act_count);

  std::string cond = ws.condition;
  bool is_night = resolve_weather_is_night(cond, ws.sun_state);
  apply_weather_sim_override(ctx.weather_sim_opt, cond, is_night);

  static std::string s_memo_cond_in;
  static bool s_memo_is_night = false;
  static bool s_memo_init = false;
  static std::string s_memo_cond_title = "Unavailable";
  if (!s_memo_init || cond != s_memo_cond_in || is_night != s_memo_is_night) {
    s_memo_init = true;
    s_memo_cond_in = cond;
    s_memo_is_night = is_night;
    s_memo_cond_title = format_weather_title(cond, is_night);
  }
  const std::string &cond_title = s_memo_cond_title;
  const bool sun_ready = (!ws.sun_state.empty() && ws.sun_state != "unknown" && ws.sun_state != "unavailable");
  const bool weather_ready = ((!std::isnan(ws.temperature) && sun_ready) || sim_override_on) && (cond_title != "Unavailable");
  const bool live_sky_drawn = (bd_mode == BackdropMode::LiveWeatherSky && weather_ready);
  const int cel_x = layout().celestial_x, cel_y = layout().celestial_y;
  const bool show_celestial = is_night ? ctx.home_moon_phase : ctx.home_sun_arc;
  double moon_cycle = 0.5;
  bool moon_known = true;
  if (weather_ready && is_night) {
    moon_known = compute_synodic_moon_phase(
        ctx.now.is_valid(), ctx.now.is_valid() ? ctx.now.timestamp : 0LL,
        ws.moon_phase, moon_cycle, nullptr, nullptr);
  }
  const bool celestial_visible =
      weather_ready && show_celestial &&
      weather_condition_shows_celestial(cond, is_night) &&
      (!is_night || moon_known);

  if (home_subpage == 2) {
    set_home_activity_deck_rotates(false);
    home_activity_card_shown() = false;
    home_activity_rendered_rows() = 0;
    reset_home_activity_anim_state(false);
    if (bd_mode == BackdropMode::DayNightSky) {
      if (dns_known) render_static_day_night_sky_base(it, cx, cy, dns_night);
      else frame_base(it, ctx.col_bg);
    } else if (bd_mode == BackdropMode::CustomWallpaper) {
      render_album_art_canvas(it, ctx.home_wallpaper_art, cx, false, false, true, false, 2);
    } else if ((show_weather_bg || sim_override_on) && (weather_ready || dns_known)) {
      backdrop_active() = true;
      backdrop_max_lum_q8() = celestial_visible ? 44 : 24;
      const bool eff_night = weather_ready ? is_night : dns_night;
#if LATTER_ROUND_DISPLAY
      frame_base(it, ctx.col_bg);
      if (!eff_night) {
        fast_filled_circle(it, cx, cy, SCREEN_MIN_R - 5, UiColor(7, 13, 22));
      }
#else
      frame_base(it, eff_night ? ctx.col_bg : UiColor(7, 13, 22));
#endif
      if (celestial_visible) {
        fast_filled_circle(it, cel_x, cel_y, layout().celestial_inner_r,
                           is_night ? UiColor(22, 26, 34) : UiColor(42, 36, 12));
      }
    } else {
      frame_base(it, ctx.col_bg);
    }
  } else if (live_sky_drawn) {
    backdrop_active() = true;
    render_weather_motion_wallpaper(it, cx, cy, now_ms, cond, is_night, moon_cycle, cel_x, cel_y,
                                    rs.hw_accel_x, rs.hw_accel_y, celestial_visible);
  } else if (bd_mode == BackdropMode::LiveWeatherSky) {
    if (dns_known) {
      render_neutral_day_night_sky_base(it, cx, cy, dns_night);
    } else {
      frame_base(it, ctx.col_bg);
    }
  } else if (bd_mode == BackdropMode::DayNightSky) {
    if (dns_known) {
      render_static_day_night_sky_base(it, cx, cy, dns_night);
    } else {
      frame_base(it, ctx.col_bg);
    }
  } else if (bd_mode == BackdropMode::CustomWallpaper) {
    int scrim_dim = 0;
    const auto scrim = prefs.wallpaper_scrim_enum();
    if (scrim == WallpaperScrim::Light) scrim_dim = kArtDimWallLight;
    else if (scrim == WallpaperScrim::Dark) scrim_dim = kArtDimWallDark;
    render_album_art_canvas(it, ctx.home_wallpaper_art, cx, false, false, true, false, scrim_dim);
  } else {
    frame_base(it, ctx.col_bg);
  }
  frame_base(it, ctx.col_bg);

  if (home_subpage == 2) {
    render_home_active_items_subpage(it, ctx, act_items, act_count, is_24h_format);
    return;
  }

  const auto &ly_hero = layout();
  const UiColor fg_home_cond = is_night ? kChromeNightBlue : kChromeDayGold;
  const int z_date_y = ly_hero.home_date_y, z_clock_y = ly_hero.home_clock_y, z_weath_y = ly_hero.home_weather_y;

  const int clk_hit_h = std::max(dp_px(64), (kAutoFonts.time * 82) / 100);
  const int clk_hit_top = z_clock_y - clk_hit_h / 2;
  const int clk_hit_bot = z_clock_y + clk_hit_h / 2;
  const int hero_hit_buf = dp_px(10);

  auto measure_hero_w = [](const UiFontView &font, const char *txt, int fallback_w) -> int {
    if (font != nullptr && txt != nullptr && txt[0] != '\0') {
      int tw = 0, xo = 0, bl = 0, th = 0;
      font->measure(txt, &tw, &xo, &bl, &th);
      if (tw > 0) return tw;
    }
    return fallback_w;
  };
  auto add_hero_text_hit = [&](int hy, int hit_w, int hit_h, uint16_t wid) {
    int x0 = cx - hit_w / 2;
    int x1 = cx + hit_w / 2;
    const int y0 = hy - hit_h / 2;
    const int y1 = hy + hit_h / 2;
    if (live_sky_drawn && celestial_visible) {
      const int eff_r = ly_hero.celestial_r + dp_px(4);
      if (y0 <= cel_y + eff_r && y1 >= cel_y - eff_r) {
        if (cel_x < cx) x0 = std::max(x0, cel_x + eff_r + 1);
        else if (cel_x > cx) x1 = std::min(x1, cel_x - eff_r - 1);
      }
    }
    if (x1 - x0 >= 16) {
      frame_hits().add_rect(x0, y0, x1 - x0, hit_h, wid, kHitTap);
    }
  };

  struct HomeHeroTextMemo {
    const void *date_font = nullptr;
    char date_str[32]{};
    int date_tw = 0;

    const void *time_font = nullptr;
    char time_str[16]{};
    int time_tw = 0;

    const void *wx_font = nullptr;
    int wx_max_w = 0;
    char wx_raw[64]{};
    char wx_fit[64]{};
    int wx_tw = 0;
  };
  static HomeHeroTextMemo s_hero_memo{};

  ProfLap home_lap;
  if (prefs.home_show_date && ctx.now.is_valid()) {
    char date_bar[32];
    ctx.now.strftime(date_bar, sizeof(date_bar), "%a, %b %d");
    ui::shadow_print(it, cx, z_date_y, ctx.font_date, ctx.col_white, UiTextAlign::CENTER, date_bar);
    if (prefs.home_date_tap_action != 2U) {
      if (s_hero_memo.date_font != ctx.font_date.handle || std::strcmp(s_hero_memo.date_str, date_bar) != 0) {
        s_hero_memo.date_font = ctx.font_date.handle;
        copy_bounded_cstr(s_hero_memo.date_str, date_bar);
        s_hero_memo.date_tw = measure_hero_w(ctx.font_date, date_bar, (kAutoFonts.date * 56) / 10);
      }
      const int date_tw = s_hero_memo.date_tw;
      const int date_hit_w = std::min(std::max(dp_px(88), date_tw + dp_px(24)), safe_span(z_date_y, 16));
      const int max_date_h = std::max(24, (clk_hit_top - hero_hit_buf - z_date_y) * 2);
      const int date_hit_h = std::min(std::max(dp_px(38), kAutoFonts.date + dp_px(12)), max_date_h);
      add_hero_text_hit(z_date_y, date_hit_w, date_hit_h, WidgetId::HOME_DATE_HERO);
    }
  }

  if (prefs.home_show_time) {
    char time_str[16];
    std::snprintf(time_str, sizeof(time_str), "%s", kUnknownGlyph);
    if (ctx.now.is_valid()) format_time_hhmm(ctx.now.hour, ctx.now.minute, is_24h_format, time_str, sizeof(time_str));
    ui::shadow_print(it, cx, z_clock_y, ctx.font_time, ctx.col_white, UiTextAlign::CENTER, time_str);
    if (prefs.home_clock_tap_action != 2U) {
      if (s_hero_memo.time_font != ctx.font_time.handle || std::strcmp(s_hero_memo.time_str, time_str) != 0) {
        s_hero_memo.time_font = ctx.font_time.handle;
        copy_bounded_cstr(s_hero_memo.time_str, time_str);
        s_hero_memo.time_tw = measure_hero_w(ctx.font_time, time_str, (kAutoFonts.time * 220) / 100);
      }
      const int time_tw = s_hero_memo.time_tw;
      const int clk_hit_w = std::min(std::max(dp_px(120), time_tw + dp_px(28)), safe_span(z_clock_y, 16));
      add_hero_text_hit(z_clock_y, clk_hit_w, clk_hit_h, WidgetId::HOME_TIME_READOUT);
    }
  }

  const UiFontView wx_font = (ctx.font_home_weather != nullptr) ? ctx.font_home_weather : ctx.font_date;
  if (prefs.home_show_weather && weather_ready) {
    char w_line[64];
    if (!std::isnan(ws.temperature)) std::snprintf(w_line, sizeof(w_line), "%.0f° • %s", ws.temperature, cond_title.c_str());
    else std::snprintf(w_line, sizeof(w_line), "%s", cond_title.c_str());
    const int max_w_span = std::min(std::max(dp_px(340), ly_hero.max_content_w(420)), safe_span(z_weath_y));
    if (s_hero_memo.wx_font != wx_font.handle || s_hero_memo.wx_max_w != max_w_span ||
        std::strcmp(s_hero_memo.wx_raw, w_line) != 0) {
      s_hero_memo.wx_font = wx_font.handle;
      s_hero_memo.wx_max_w = max_w_span;
      copy_bounded_cstr(s_hero_memo.wx_raw, w_line);
      const std::string fit_tmp = fit_text_to_width_font(std::string(w_line), max_w_span, wx_font);
      copy_bounded_cstr(s_hero_memo.wx_fit, fit_tmp);
      s_hero_memo.wx_tw = measure_hero_w(wx_font, s_hero_memo.wx_fit, (kAutoFonts.home_weather * 65) / 10);
    }
    const char *const fit_w_cstr = s_hero_memo.wx_fit;
    if (is_night) {
      ui::glow_print(it, cx, z_weath_y, wx_font, fg_home_cond,
                     kChromeNightGlow, 48, UiTextAlign::CENTER, fit_w_cstr,
                     /*backdrop_shadow=*/backdrop_active());
    } else {
      ui::shadow_print(it, cx, z_weath_y, wx_font, fg_home_cond, UiTextAlign::CENTER, fit_w_cstr,
                       /*double_shadow=*/backdrop_active());
    }
    if (prefs.home_weather_tap_action != 2U) {
      const int weath_tw = s_hero_memo.wx_tw;
      const int weath_hit_w = std::min(std::max(dp_px(110), weath_tw + dp_px(28)), max_w_span);
      const int dock_top_lim = ly_hero.dock_y - ly_hero.dock_r - dp_px(4);
      const int max_weath_half = std::max(12, std::min(z_weath_y - clk_hit_bot - hero_hit_buf, dock_top_lim - z_weath_y));
      const int weath_hit_h = std::min(std::max(dp_px(38), kAutoFonts.home_weather + dp_px(12)), max_weath_half * 2);
      add_hero_text_hit(z_weath_y, weath_hit_w, weath_hit_h, WidgetId::HOME_WEATHER_HERO);
    }
  }

  // Register celestial orb AFTER Date/Time/Weather so visible Sun/Moon always wins Pass 1 z-order.
  if (live_sky_drawn && celestial_visible) {
    const int cel_pad = std::max(dp_px(10), ly_hero.celestial_hit_r - ly_hero.celestial_r);
    frame_hits().add_circle(cel_x, cel_y, ly_hero.celestial_r,
                            WidgetId::HOME_QUICK_BTN, kHitTap | kHitCircle,
                            static_cast<int16_t>(is_night ? 1 : 0), cel_pad);
  }

  const auto &ly = layout();
  const HomeActivityView view = resolve_home_activity_view(act_items, act_count, now_ms, ly.home_activity_two_line());

  if (rs.nav.wake_greeting_pending) {
    if (!show_wake_greeting || view.pinned) {
      rs.nav.wake_greeting_pending = false;
    } else if (ctx.now.is_valid()) {
      rs.nav.wake_greeting_pending = false;
      wake_greeting_latched() = true;
      wake_greeting_start_ms() = (now_ms == 0U) ? 1U : now_ms;
      const std::string greet_cond = weather_ready ? cond : std::string{};
      const float greet_temp_f = weather_ready ? weather_temp_to_fahrenheit(ws.temperature, ws.temp_unit) : NAN;
      const uint32_t seq = ++wake_greeting_seq();
      wake_greeting_latched_text() =
          resolve_wake_greeting(ctx.now.hour, ctx.now.minute, ctx.now.day_of_year,
                                static_cast<int>(ctx.now.day_of_week), greet_cond, greet_temp_f, seq);
    } else if (now_ms >= 15000U) {
      // Non-RTC cold-boot grace expired without valid time; avoid firing a late greeting.
      rs.nav.wake_greeting_pending = false;
    }
  }
  if (wake_greeting_latched()) {
    const uint32_t el_chk = (now_ms >= wake_greeting_start_ms()) ? (now_ms - wake_greeting_start_ms()) : 0U;
    if (!show_wake_greeting || view.pinned || !ctx.now.is_valid() || el_chk >= kWakeGreetingTotalMs) {
      wake_greeting_latched() = false;
      wake_greeting_latched_text() = nullptr;
    }
  }
  const uint32_t greet_el = (wake_greeting_latched() && now_ms >= wake_greeting_start_ms())
                                ? (now_ms - wake_greeting_start_ms()) : 999999U;
  const bool greeting_active = wake_greeting_latched() && (greet_el < kWakeGreetingTotalMs);

  if (wx_font != nullptr) {
    static bool weather_h_measured = false;
    if (!weather_h_measured) {
      int m_w = 0, m_xo = 0, m_bl = 0, m_h = 0;
      wx_font->measure("Ag", &m_w, &m_xo, &m_bl, &m_h);
      if (m_h > 0) home_weather_text_h() = m_h;
      weather_h_measured = true;
    }
  }
  const int weather_h = home_weather_text_h();
  const int act_card_cy = ly.home_activity_cy(weather_h);
  const int h1 = ly.home_activity_h_for_rows(1), card_w = ly.home_activity_w(), pitch = ly.home_activity_pitch();

  const HomeActivityStepResult step = step_home_activity_card(
      now_ms, home_subpage, greeting_active, weather_h, view, act_items, act_count);
  const auto &st = home_act_state();

  if (step.draw_active) {
    const int card_h = step.card_h;
    const int card_y1 = ly.is_round ? (ly.home_activity_cy_for_h(weather_h, card_h) + card_h / 2) : ly.home_activity_bottom();
    const int card_y0 = card_y1 - card_h, cur_cy = card_y0 + card_h / 2, card_x0 = cx - card_w / 2;
    const float e = step.e, surf_alpha = step.surf_alpha;

    UiColor card_bg = kChromeGlassTint;
    if (draw_glass_activity_surface(it, card_x0, card_y0, card_w, card_h, surf_alpha,
                                    step.animating, ctx.col_bg, ctx.col_white, card_bg)) {
      const int prev_clip_y0 = clip_y0(), prev_clip_y1 = clip_y1();
      const int inner_y0 = std::max(prev_clip_y0, card_y0 + 1), inner_y1 = std::min(prev_clip_y1, card_y0 + card_h - 2);
      const int y_top_slot = card_y0 + h1 / 2, y_bot_slot = card_y1 - h1 / 2;
      const float shrink_out_a = std::clamp(1.0f - e * 1.65f, 0.0f, 1.0f);

      if (inner_y0 <= inner_y1) {
        set_clip_y_band(inner_y0, inner_y1);
        const int rise = dp_px(16);
        auto draw_item = [&](const HomeActivityItem &it_act, int y, float alpha, bool two_row_style) {
          if (it_act.kind == 0 || alpha <= 0.04f) return;
          draw_home_activity_row_contents(it, y, it_act, step.has_drop, false, ctx.font_small,
                                          card_bg, kChromeGlassTint, ctx.col_silver, ctx.col_white,
                                          std::min(1.0f, alpha), two_row_style);
        };
        auto change_in_place = [&](const HomeActivityItem &from_it, const HomeActivityItem &to_it, int y, bool two_row_style) {
          if (!step.animating || from_it.kind == 0 || same_activity_id(from_it, to_it)) {
            draw_item(to_it, y, surf_alpha, two_row_style);
            return;
          }
          draw_item(from_it, y - static_cast<int>(static_cast<float>(rise) * e), (1.0f - e) * surf_alpha, two_row_style);
          draw_item(to_it, y + static_cast<int>(static_cast<float>(rise) * (1.0f - e)), e * surf_alpha, two_row_style);
        };

        if (step.animating && st.from_rows == 0) {
          const int rise_in = static_cast<int>(static_cast<float>(dp_px(10)) * (1.0f - e));
          if (step.target_rows == 1) {
            draw_item(st.cur_top_item, cur_cy + rise_in, surf_alpha, false);
          } else {
            draw_item(st.cur_top_item, y_top_slot + rise_in, surf_alpha, true);
            draw_item(st.cur_bot_item, y_bot_slot + rise_in, surf_alpha, true);
          }
        } else if (step.animating && st.from_rows == 1 && step.target_rows == 2) {
          if (same_activity_id(st.cur_top_item, st.from_top_item)) {
            draw_item(st.cur_top_item, y_top_slot, 1.0f, true);
            draw_item(st.cur_bot_item, y_bot_slot + static_cast<int>(static_cast<float>(rise) * (1.0f - e)), e, true);
          } else if (same_activity_id(st.cur_bot_item, st.from_top_item)) {
            draw_item(st.cur_top_item, y_top_slot - static_cast<int>(static_cast<float>(dp_px(10)) * (1.0f - e)), e, true);
            draw_item(st.cur_bot_item, y_bot_slot, 1.0f, true);
          } else {
            draw_item(st.from_top_item, y_bot_slot - static_cast<int>(static_cast<float>(rise) * e), 1.0f - e, true);
            draw_item(st.cur_top_item, y_top_slot, e, true);
            draw_item(st.cur_bot_item, y_bot_slot, e, true);
          }
        } else if (step.animating && st.from_rows == 2 && step.target_rows == 1) {
          if (same_activity_id(st.cur_top_item, st.from_bot_item)) {
            draw_item(st.from_top_item, y_top_slot, shrink_out_a, true);
            draw_item(st.cur_top_item, y_bot_slot, 1.0f, false);
          } else if (same_activity_id(st.cur_top_item, st.from_top_item)) {
            draw_item(st.from_bot_item, y_bot_slot, shrink_out_a, true);
            draw_item(st.cur_top_item, y_top_slot, 1.0f, false);
          } else {
            draw_item(st.from_top_item, y_top_slot, shrink_out_a, true);
            draw_item(st.cur_top_item, y_bot_slot, e, false);
          }
        } else if (step.target_rows == 1) {
          change_in_place(st.from_top_item, st.cur_top_item, cur_cy, false);
        } else if (step.animating && st.from_rows == 2 && !view.pinned && same_activity_id(st.cur_top_item, st.from_bot_item)) {
          draw_item(st.from_top_item, y_top_slot - static_cast<int>(static_cast<float>(rise) * e), 1.0f - e, true);
          draw_item(st.cur_top_item, y_bot_slot - static_cast<int>(static_cast<float>(pitch) * e), 1.0f, true);
          draw_item(st.cur_bot_item, y_bot_slot + static_cast<int>(static_cast<float>(rise) * (1.0f - e)), e, true);
        } else if (step.animating) {
          change_in_place(st.from_top_item, st.cur_top_item, y_top_slot, true);
          change_in_place(st.from_bot_item, st.cur_bot_item, y_bot_slot, true);
        } else {
          draw_item(st.cur_top_item, y_top_slot, 1.0f, true);
          draw_item(st.cur_bot_item, y_bot_slot, 1.0f, true);
        }

        float row_sep_a = 0.0f;
        if (step.target_rows == 2 && (st.from_rows == 2 || st.from_rows == 0)) row_sep_a = surf_alpha;
        else if (step.target_rows == 2 && st.from_rows == 1) row_sep_a = step.animating ? e : 1.0f;
        else if (step.target_rows == 1 && st.from_rows == 2 && step.animating) row_sep_a = shrink_out_a;

        draw_activity_card_chrome(it, cx, card_x0, card_w, card_h, cur_cy, y_top_slot, y_bot_slot,
                                  step.target_rows, step.has_drop, (!step.animating || st.from_rows != 1 || e > 0.25f),
                                  surf_alpha, row_sep_a, card_bg, ctx.col_white);
        set_clip_y_band(prev_clip_y0, prev_clip_y1);
      }
    }
    register_home_activity_hit_regions(frame_hits(), cx, step.target_cy, card_w, step.target_h,
                                       (step.target_rows >= 2) && (view.bottom >= 0), step.has_drop,
                                       view.top, view.bottom, dp_px(56), dp_px(52));
  } else if (step.draw_fade_out) {
    const int fade_h = step.card_h;
    const float fade_alpha = step.surf_alpha;
    const int card_y1 = ly.is_round ? (ly.home_activity_cy_for_h(weather_h, fade_h) + fade_h / 2) : ly.home_activity_bottom();
    const int card_y0 = card_y1 - fade_h, cur_cy = card_y0 + fade_h / 2, card_x0 = cx - card_w / 2;

    UiColor card_bg = kChromeGlassTint;
    if (draw_glass_activity_surface(it, card_x0, card_y0, card_w, fade_h, fade_alpha, true, ctx.col_bg, ctx.col_white, card_bg)) {
      const int prev_clip_y0 = clip_y0(), prev_clip_y1 = clip_y1();
      const int inner_y0 = std::max(prev_clip_y0, card_y0 + 1), inner_y1 = std::min(prev_clip_y1, card_y1 - 2);
      if (inner_y0 <= inner_y1) {
        set_clip_y_band(inner_y0, inner_y1);
        const int y_top_slot = card_y0 + h1 / 2, y_bot_slot = card_y1 - h1 / 2;
        if (st.fade_out_rows >= 2) {
          if (st.fade_out_top_item.kind != 0) {
            draw_home_activity_row_contents(it, y_top_slot, st.fade_out_top_item, st.fade_out_has_drop, false, ctx.font_small,
                                            card_bg, kChromeGlassTint, ctx.col_silver, ctx.col_white, fade_alpha, true);
          }
          if (st.fade_out_bot_item.kind != 0) {
            draw_home_activity_row_contents(it, y_bot_slot, st.fade_out_bot_item, st.fade_out_has_drop, false, ctx.font_small,
                                            card_bg, kChromeGlassTint, ctx.col_silver, ctx.col_white, fade_alpha, true);
          }
        } else if (st.fade_out_top_item.kind != 0) {
          draw_home_activity_row_contents(it, cur_cy, st.fade_out_top_item, st.fade_out_has_drop, false, ctx.font_small,
                                          card_bg, kChromeGlassTint, ctx.col_silver, ctx.col_white, fade_alpha, false);
        }
        draw_activity_card_chrome(it, cx, card_x0, card_w, fade_h, cur_cy, y_top_slot, y_bot_slot,
                                  st.fade_out_rows >= 2 ? 2 : 1, st.fade_out_has_drop, true,
                                  fade_alpha, st.fade_out_rows >= 2 ? fade_alpha : 0.0f, card_bg, ctx.col_white);
        set_clip_y_band(prev_clip_y0, prev_clip_y1);
      }
    }
  }

  if (greeting_active) {
    const char *raw_greet = wake_greeting_latched_text();
    if (raw_greet == nullptr) {
      const std::string greet_cond = weather_ready ? cond : std::string{};
      const float greet_temp_f = weather_ready ? weather_temp_to_fahrenheit(ws.temperature, ws.temp_unit) : NAN;
      const int dow = ctx.now.is_valid() ? static_cast<int>(ctx.now.day_of_week) : -1;
      raw_greet = resolve_wake_greeting(ctx.now.hour, ctx.now.minute, ctx.now.day_of_year, dow,
                                        greet_cond, greet_temp_f, wake_greeting_seq());
      wake_greeting_latched_text() = raw_greet;
    }
    const int greet_y = act_card_cy - 2;
    const int max_greet_w = std::min(ly.max_content_w(480), safe_span(greet_y, dp_px(16)));
    UiFontView greet_font = ctx.font_date;
    if (greet_font != nullptr && ctx.font_small != nullptr) {
      int tw = 0, xo = 0, bl = 0, th = 0;
      greet_font->measure(raw_greet, &tw, &xo, &bl, &th);
      if (tw > max_greet_w) greet_font = ctx.font_small;
    }
    const std::string fit_greet = fit_text_to_width_font(std::string(raw_greet), max_greet_w, greet_font);
    float alpha = 1.0f;
    if (greet_el > kWakeGreetingHoldMs) {
      const float u = std::clamp(
          1.0f - static_cast<float>(greet_el - kWakeGreetingHoldMs) / static_cast<float>(kWakeGreetingFadeMs), 0.0f, 1.0f);
      alpha = u * u * (3.0f - 2.0f * u);
    }
    const int alpha_q8 = std::clamp(static_cast<int>(std::lround(alpha * 256.0f)), 0, 256);
    if (alpha_q8 > 0) {
      const int shadow_q8 = (alpha_q8 * 192) >> 8;
      if (shadow_q8 > 8) fast_print_alpha(it, cx + 1, greet_y + 1, greet_font, kChromeShadow, UiTextAlign::CENTER, fit_greet.c_str(), shadow_q8);
      fast_print_alpha(it, cx, greet_y, greet_font, ctx.col_white, UiTextAlign::CENTER, fit_greet.c_str(), alpha_q8);
    }
  }

  home_lap.mark(ProfSect::HOME_TEXT);

  render_home_dock(it, ctx);

#if LATTER_HAS_BATTERY
  if (prefs.home_show_battery) {
    const bool batt_right = !LATTER_ROUND_DISPLAY && (ly.battery_right_x > 0);
    render_battery_indicator(it, batt_right ? ly.battery_right_x : ly.battery_cx, ly.battery_y,
                             rs.hw_batt_level, rs.hw_batt_charging,
                             (!LATTER_ROUND_DISPLAY && ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small,
                             ctx.col_silver, ctx.col_gold, ctx.col_green, batt_right);
  }
#endif
  home_lap.mark(ProfSect::HOME_DOCK);
}

namespace {

class HomeAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::HOME; }
  const char *route() const noexcept override { return "app:home"; }
  bool compositor_paints_backdrop() const noexcept override { return false; }
  bool shows_hhmm(int subpage) const noexcept override {
    return (subpage & 0xFF) == HomeSubpage::ACTIVITY_OVERLAY;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    uint32_t sig = (static_cast<uint32_t>(rs.nav.home_subpage + 1) * 0x517CC1B7U);
    const uint32_t home_prefs_bits =
        (prefs.home_show_date ? (1U << 0) : 0U) |
        (prefs.home_show_time ? (1U << 1) : 0U) |
        (prefs.home_show_weather ? (1U << 2) : 0U) |
        (prefs.home_show_battery ? (1U << 3) : 0U) |
        (prefs.weather_background ? (1U << 4) : 0U) |
        (prefs.weather_app_background ? (1U << 5) : 0U) |
        (prefs.home_sun ? (1U << 6) : 0U) |
        (prefs.home_moon ? (1U << 7) : 0U) |
        (prefs.wake_greeting ? (1U << 8) : 0U) |
        ((static_cast<uint32_t>(prefs.home_clock_tap_action) & 0x03U) << 9) |
        ((static_cast<uint32_t>(prefs.home_date_tap_action) & 0x03U) << 11) |
        ((static_cast<uint32_t>(prefs.home_weather_tap_action) & 0x03U) << 13);
    sig ^= (home_prefs_bits * 0x9E3779B1U);
    if ((rs.nav.wake_greeting_pending && ctx.now.is_valid()) ||
        is_wake_greeting_visible(ctx.now_ms, ctx.home_wake_greeting)) {
      sig ^= 0x5A17C3E9U ^ (ctx.now_ms << 3);
    }
    {
      const auto &ac = area_ctx_state();
      Fnv1a32 ah{2166136261U ^ ac.telemetry_rev};
      ah.add_bytes(ac.area_id);
      ah.add_bytes(ac.area_icon);
      sig ^= ah.finish_non_zero();
    }
    uint32_t act_mask = 0U;
    if (is_doorbell_or_intercom_active()) act_mask |= (1U << 0);
    const auto &ms = media_state();
    const bool is_playing_eff =
        is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
    const bool is_paused_st = is_music_paused_effective(is_playing_eff, ms.is_local, ms.state);
    const bool has_track_title = !ms.title.empty() || !ctx.track_title.empty();
    if ((is_playing_eff || !music_queue_cleared()) &&
        audio_session().is_music_visible_on_home_activity(
            is_playing_eff, is_paused_st, has_track_title, ctx.now_ms)) {
      act_mask |= (1U << 1);
    }
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    bool any_t_paused = rs.timers.paused;
    bool any_t_running = rs.timers.running;
    for (int i = 0; i < t_cnt; ++i) {
      if (rs.timers.slots[i].paused) any_t_paused = true;
      if (rs.timers.slots[i].running) any_t_running = true;
    }
    if (any_t_paused) act_mask |= (1U << 2);
    if (any_t_running) act_mask |= (1U << 13);
    if (!rs.stopwatch.running && rs.stopwatch.elapsed_ms > 0U) act_mask |= (1U << 12);
    if (rs.stopwatch.running) act_mask |= (1U << 14);
    const int snoozed_slot = (rs.alarms.snooze_until > 0) ? snoozed_alarm_slot() : -1;
    if (rs.alarms.snooze_until > 0) act_mask |= (1U << 3);
    uint32_t alarm_act_bits = 0U;
    if (rs.alarms.snooze_until == 0 || snoozed_slot >= 1) {
      const int cur_h = ctx.now.is_valid() ? ctx.now.hour : -1;
      const int cur_m = ctx.now.is_valid() ? ctx.now.minute : -1;
      const int cur_dow = ctx.now.is_valid() ? ctx.now.day_of_week : -1;
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      for (int ai = 0; ai < a_cnt; ++ai) {
        if (rs.alarms.snooze_until > 0 && (ai + 1) == snoozed_slot) continue;
        const auto &ap = prefs.alarms[ai];
        const int mins_u = next_alarm_minutes_until(
            ap.hour, ap.minute, ap.enabled, ap.recurrence, cur_h, cur_m, cur_dow);
        if (mins_u > 0 && mins_u <= kUpcomingAlarmDeckMinutes) alarm_act_bits |= (1U << (ai * 2));
        if (mins_u > 0 && mins_u <= kUpcomingAlarmPinMinutes) alarm_act_bits |= (1U << (ai * 2 + 1));
      }
    }
    if (calendar_state().count > 0 && !calendar_state().summary.empty()) act_mask |= (1U << 4);
    if (is_home_activity_fading_out(ctx.now_ms) ||
        home_activity_slide_active(ctx.now_ms) ||
        has_pending_home_activity_fade_settle(ctx.now_ms)) {
      act_mask |= (1U << 5);
    }
    if (is_playing_eff) act_mask |= (1U << 6);
    if (is_paused_st) act_mask |= (1U << 7);
    sig ^= (act_mask * 0x27D4EB2FU);
    sig ^= (alarm_act_bits * 0x9E3779B9U);
    sig ^= (calendar_state().rev * 0x6C8E9CF5U);
    sig ^= (weather_state().rev * 0x3C6EF372U);
    sig ^= (ms.rev * 0x94D049BBU);
    {
      Fnv1a32 mh;
      const std::string_view eff_t =
          !ms.title.empty() ? std::string_view(ms.title)
                            : std::string_view(ctx.track_title.data(), ctx.track_title.size());
      const std::string_view eff_a =
          !ms.artist.empty() ? std::string_view(ms.artist)
                             : std::string_view(ctx.track_artist.data(), ctx.track_artist.size());
      mh.add_str(eff_t);
      mh.add_bytes(eff_a);
      sig ^= mh.finish_non_zero();
    }
    sig ^= (shortcuts_state().rev * 0xBF58476DU);
    sig ^= (compute_shortcuts_ui_sig() | 1U);
    const uint32_t dock_vis_bits =
        (has_effective_remote_available() ? 1U : 0U) |
        (has_effective_cameras_available() ? 2U : 0U);
    sig ^= (dock_vis_bits * 0x85EBCA6BU);
    return sig | 1U;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.home_subpage;
    out_drill = 0;
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    if (dirty_band().last_page != PageId::HOME || rs.nav.home_subpage != HomeSubpage::MAIN) {
      last_home_live_sec_sig_ = 0xFFFFFFFFU;
    }
    if (ctx.home_wake_greeting &&
        ((rs.nav.wake_greeting_pending && ctx.now.is_valid()) || is_wake_greeting_visible(ctx.now_ms, true))) {
      return true;
    }
    if (is_doorbell_or_intercom_active()) return true;
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    bool has_live_timer_or_sw = rs.stopwatch.running || rs.timers.running;
    for (int i = 0; !has_live_timer_or_sw && i < t_cnt; ++i) {
      if (rs.timers.slots[i].running) has_live_timer_or_sw = true;
    }
    if (!has_live_timer_or_sw) {
      last_home_live_sec_sig_ = 0xFFFFFFFFU;
      return false;
    }
    if (rs.nav.home_subpage == HomeSubpage::ACTIVITY_OVERLAY) return true;
    if (rs.nav.home_subpage != HomeSubpage::MAIN) return false;
    uint32_t cur_sig = 2166136261U;
    auto mix_u32 = [&](uint32_t v) {
      cur_sig ^= v;
      cur_sig *= 16777619U;
    };
    if (rs.timers.running) {
      mix_u32(0x10U);
      mix_u32(static_cast<uint32_t>(rs.timers.remaining_sec));
    }
    for (int i = 0; i < t_cnt; ++i) {
      if (rs.timers.slots[i].running) {
        mix_u32(static_cast<uint32_t>(0x20 + i));
        mix_u32(static_cast<uint32_t>(rs.timers.slots[i].remaining_sec));
      }
    }
    if (rs.stopwatch.running) {
      const uint32_t sw_el_ms = monotonic_elapsed_ms(ctx.now_ms, rs.stopwatch.start_time_ms);
      mix_u32(0x40U);
      mix_u32(sw_el_ms / 1000U);
    }
    if (cur_sig == 0xFFFFFFFFU) cur_sig = 0xFFFFFFFEU;
    if (cur_sig != last_home_live_sec_sig_) {
      last_home_live_sec_sig_ = cur_sig;
      int act_y0 = 0, act_y1 = 0;
      if (home_activity_band(act_y0, act_y1)) {
        mark_dirty_band(act_y0, act_y1);
      }
    }
    return false;
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_home_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    const auto &rs = runtime_state();
    const auto &ly = layout();
    if (rs.nav.home_subpage == 0) {
      if (ev.h_dir != 0) {
        touch_detail::commit_swipe_gesture(ev.now_ms);
        ShortcutItem *dock_items = dock_items_scratch();
        const int dock_cnt = collect_effective_dock_items(dock_items, kMaxEffectiveDockItems);
        const int dock_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
        const int dock_pages = std::max(1, (dock_cnt + dock_cap - 1) / dock_cap);
        bool changed = false;
        home_dock_page() = step_pager_index(
            home_dock_page(), 0, dock_pages - 1, ev.h_dir, false,
            GestureAxisLock::Horizontal, PageId::HOME, ev.now_ms, changed);
        if (ev.rt != nullptr) {
          if (changed) ev.rt->schedule_disp();
          else ev.rt->schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
        }
        return true;
      }
      return false;
    }
    if (rs.nav.home_subpage == 2 && ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      int act_cnt = 0;
      (void)home_activity_rendered_items(act_cnt);
      const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);
      bool changed = false;
      home_activity_overlay_page() = touch_detail::step_v_pager_swipe(
          home_activity_overlay_page(), 0, std::max(0, (act_cnt - 1) / per_pg),
          ev.v_dir, false, PageId::HOME, ev.now_ms, changed);
      if (ev.rt != nullptr) ev.rt->schedule_disp();
      return true;
    }
    return false;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    if (wake_greeting_latched() || rs.nav.wake_greeting_pending) {
      dismiss_wake_greeting();
      rt.schedule_disp();
    }
    if (rs.nav.home_subpage == 2) {
      int act_count = 0;
      std::vector<HomeActivityItem> act_fallback;
      (void)resolve_home_activities(ev.now_ms, rs, prefs, rt, act_count, act_fallback);
      const uint32_t tkey = make_tap_target_key(PageId::HOME, ev.widget_id, ev.param);
      if (ev.widget_id == WidgetId::BACK_BUTTON) {
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          rs.nav.home_subpage = 0;
          home_activity_overlay_page() = 0;
          mark_dirty_full();
          rt.schedule_disp();
        }
        return true;
      }
      if (ev.widget_id == WidgetId::CHEVRON_UP &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_SCROLL, tkey)) {
        touch_gesture().active = false;
        home_activity_overlay_page() = std::max(0, home_activity_overlay_page() - 1);
        rt.schedule_disp();
        return true;
      }
      if (ev.widget_id == WidgetId::CHEVRON_DOWN &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_SCROLL, tkey)) {
        touch_gesture().active = false;
        const int per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
        const int max_pg = std::max(0, (act_count - 1) / per_pg);
        home_activity_overlay_page() = std::min(max_pg, home_activity_overlay_page() + 1);
        rt.schedule_disp();
        return true;
      }
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t tkey = make_tap_target_key(PageId::HOME, wid, ev.param);

    if (rs.nav.home_subpage == 0) {
      int act_count = 0;
      std::vector<HomeActivityItem> act_fallback;
      const HomeActivityItem *act_items =
          resolve_home_activities(ev.now_ms, rs, prefs, rt, act_count, act_fallback);
      if (wid == WidgetId::HOME_QUICK_BTN && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::leave_active_app(rs, rt, ev.now_ms, PageId::WEATHER);
        rs.nav.gui_page = PageId::WEATHER;
        const bool tapped_moon = (ev.hit != nullptr) ? (ev.param != 0)
                                                     : (weather_state().sun_state == "below_horizon");
        rs.nav.sky_weather_subpage = tapped_moon ? 3 : 2;
        touch_detail::snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::HOME_DATE_HERO && prefs.home_show_date && prefs.home_date_tap_action != 2U &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        ev.engine->launch_dock_app(PageId::CALENDAR, ev.now_ms);
        rs.cal.subpage = (prefs.home_date_tap_action == 0U) ? CalendarSubpage::DAY : CalendarSubpage::OVERVIEW;
        touch_detail::snap_mode_bar_entry(0, rs.cal.subpage);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::HOME_TIME_READOUT && prefs.home_show_time && prefs.home_clock_tap_action != 2U &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (prefs.home_clock_tap_action == 0U) {
          ev.engine->launch_dock_app(PageId::TIME, ev.now_ms);
        } else {
          touch_detail::leave_active_app(rs, rt, ev.now_ms, PageId::CLOCK);
          rs.nav.gui_page = PageId::CLOCK;
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (wid == WidgetId::HOME_WEATHER_HERO && prefs.home_show_weather && prefs.home_weather_tap_action != 2U &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::leave_active_app(rs, rt, ev.now_ms, PageId::WEATHER);
        rs.nav.gui_page = PageId::WEATHER;
        rs.nav.sky_weather_subpage = (prefs.home_weather_tap_action == 1U) ? 1 : 0;
        touch_detail::snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::HOME_ACT_EXPAND && act_count > 0 &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        home_activity_overlay_page() = 0;
        rs.nav.home_subpage = 2;
        mark_dirty_full();
        rt.schedule_disp();
      } else if ((wid == WidgetId::HOME_ACT_ROW_0 || wid == WidgetId::HOME_ACT_ROW_1 ||
                  wid == WidgetId::HOME_ACT_ACTION_0 || wid == WidgetId::HOME_ACT_ACTION_1) &&
                 act_count > 0 && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const bool quick_tap = (wid == WidgetId::HOME_ACT_ACTION_0 || wid == WidgetId::HOME_ACT_ACTION_1);
        handle_home_activity_action(*ev.engine, act_items, act_count, static_cast<int>(ev.param),
                                    quick_tap, ev.now_ms, rs, prefs, rt);
      }
      return true;
    }

    if (rs.nav.home_subpage == 2) {
      int act_count = 0;
      const HomeActivityItem *act_items = home_activity_rendered_items(act_count);
      const bool is_open_slot = (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots);
      const bool is_quick_slot = (wid >= WidgetId::HOME_ACT_OVERLAY_ACTION_BASE &&
                                  wid < WidgetId::HOME_ACT_OVERLAY_ACTION_BASE + kMaxListSlots);
      if ((is_open_slot || is_quick_slot) && act_count > 0) {
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          handle_home_activity_action(*ev.engine, act_items, act_count, static_cast<int>(ev.param),
                                      is_quick_slot, ev.now_ms, rs, prefs, rt);
        }
      } else if (wid == WidgetId::NONE &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        rs.nav.home_subpage = 0;
        home_activity_overlay_page() = 0;
        mark_dirty_full();
        rt.schedule_disp();
      }
    }
    return true;
  }

 private:
  static const HomeActivityItem *resolve_home_activities(
      uint32_t now_ms, const DeviceRuntimeState &rs,
      const PersistedDevicePrefs &prefs, const UiTouchRuntime &rt,
      int &out_count, std::vector<HomeActivityItem> &fallback_buf) {
    out_count = 0;
    const HomeActivityItem *act_items = home_activity_rendered_items(out_count);
    if (out_count > 0) return act_items;
    fallback_buf.resize(static_cast<size_t>(kMaxHomeActivity));
    HomeActivityItem *fallback_items = fallback_buf.data();
    const auto &ms_hm = media_state();
    const bool m_play = is_music_playing_effective(
        !ms_hm.is_local, rt.local_mp_playing, ms_hm.state, now_ms);
    const std::string &m_t = (!ms_hm.is_local || rt.track_title.empty()) ? ms_hm.title : rt.track_title;
    const std::string &m_a = (!ms_hm.is_local || rt.track_artist.empty()) ? ms_hm.artist : rt.track_artist;
    out_count = collect_home_activities(
        now_ms, prefs.is_24h(),
        rs.stopwatch.running, rs.stopwatch.start_time_ms, rs.stopwatch.elapsed_ms,
        m_play, m_t, m_a, rs.alarms.snooze_until,
        fallback_items, rt.time_hour, rt.time_minute, calendar_state().summary,
        rt.time_day_of_week);
    return fallback_items;
  }

  static void handle_home_activity_action(
      TouchGestureEngine &eng, const HomeActivityItem *items, int count, int item_idx,
      bool quick_btn_tap, uint32_t now_ms,
      DeviceRuntimeState &rs, PersistedDevicePrefs &prefs, const UiTouchRuntime &rt) {
    if (item_idx < 0 || item_idx >= count) return;
    const HomeActivityItem &act = items[item_idx];
    const int kind = act.kind;
    const int s_idx = act.slot_idx;

    if (quick_btn_tap) {
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      if (kind == 1 && s_idx >= 0 && s_idx < t_cnt) {
        timer_alarm_controller().toggle_slot_run(s_idx, now_ms);
        rt.apply_power_policy();
      } else if (kind == 2) {
        if (rs.stopwatch.running) {
          rs.stopwatch.running = false;
          rs.stopwatch.elapsed_ms = now_ms - rs.stopwatch.start_time_ms;
        } else {
          rs.stopwatch.running = true;
          rs.stopwatch.start_time_ms = now_ms - rs.stopwatch.elapsed_ms;
        }
        latter_core::check_and_emit_timer_alarm_state(now_ms);
      } else if (kind == 3) {
        const uint32_t intent_ts = touch_detail::now_or_hal_ms(now_ms);
        audio_session().set_play_intent(MusicPlayIntent::HomeQuickToggle, intent_ts);
        latter_runtime().toggle_ha_music(now_ms);
      } else if (kind == 4) {
        const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
        if (s_idx == 0) {
          rs.alarms.snooze_until = 0;
          snoozed_alarm_slot() = 0;
        } else if (s_idx >= 1 && s_idx <= a_cnt) {
          prefs.alarms[s_idx - 1].enabled = false;
          if (rs.alarms.ringing_idx == s_idx || snoozed_alarm_slot() == s_idx) {
            rs.alarms.snooze_until = 0;
            snoozed_alarm_slot() = 0;
          }
          latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        }
      } else if (kind == 6) {
        if (intercom_call_busy()) {
          latter_runtime().intercom_hangup_call(now_ms);
        }
      }
      rt.schedule_disp();
      return;
    }

    rs.nav.home_subpage = 0;
    home_dock_page() = 0;
    if (kind == 1) {
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::TIMERS;
      rs.alarms.edit_idx = 0;
      timer_view_slot() = (s_idx >= 0 && s_idx < t_cnt) ? (s_idx + 1) : 0;
      touch_detail::snap_mode_bar_entry(0, rs.nav.time_subpage);
    } else if (kind == 2) {
#if LATTER_ROUND_DISPLAY
      if (rs.stopwatch.started_in_analog) {
        touch_detail::leave_active_app(rs, rt, now_ms, PageId::TOOLS);
        rs.nav.shortcut_origin = ShortcutOrigin::HOME_DOCK;
        rs.nav.gui_page = PageId::TOOLS;
        rs.nav.tools_subpage = ToolsSubpage::STOPWATCH;
      } else
#endif
      {
        touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
        rs.nav.shortcut_origin = ShortcutOrigin::NONE;
        rs.nav.gui_page = PageId::TIME;
        rs.nav.time_subpage = TimeSubpage::STOPWATCH;
        timer_view_slot() = 0;
        rs.alarms.edit_idx = 0;
        touch_detail::snap_mode_bar_entry(0, rs.nav.time_subpage);
      }
    } else if (kind == 3) {
      touch_detail::leave_active_app(rs, rt, now_ms, PageId::MUSIC);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::MUSIC;
      touch_detail::reset_music_to_now_playing(rs, now_ms, true);
      touch_detail::snap_mode_bar_entry(0, 0);
      const auto &ms = media_state();
      if (rt.select_opt(PrefKey::ALBUM_ART_STYLE) != "none" &&
          (!ms.is_local || rt.album_art_w == 0) && ms.art_url != rs.music.loaded_art_url) {
        latter_runtime().fetch_remote_art_debounced();
      }
    } else if (kind == 4) {
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::ALARMS;
      timer_view_slot() = 0;
      rs.alarms.edit_idx = (s_idx >= 1 && s_idx <= a_cnt) ? s_idx : 0;
      rs.nav.alarm_edit_field = 1;
      touch_detail::snap_mode_bar_entry(0, rs.nav.time_subpage);
    } else if (kind == 5) {
      eng.launch_dock_app(PageId::CALENDAR, now_ms);
      rs.cal.subpage = CalendarSubpage::DAY;
      mode_bar_anim().snap(0, rs.cal.subpage);
      return;
    } else if (kind == 6) {
      const auto &ic = intercom_call_state();
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      if (ic.is_doorbell() || cam_call_active() || cam_listen_active()) {
        const std::string focus_ent =
            !ic.camera_entity.empty() ? ic.camera_entity
            : (!rs.intercom.active_audio_cam_entity.empty() ? rs.intercom.active_audio_cam_entity
                                                            : rs.alert.camera_entity);
        touch_detail::enter_cameras_app(CamerasTab::SINGLE, focus_ent, false, rs, rt, now_ms);
      } else {
        touch_detail::enter_home_hub_tab(HomeHubTab::INTERCOM, rs, rt, now_ms);
      }
    }
    mark_dirty_full();
    rt.schedule_disp();
  }

  mutable uint32_t last_home_live_sec_sig_{0xFFFFFFFFU};
};

}  // namespace

IApp &home_app_module() noexcept {
  static HomeAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
