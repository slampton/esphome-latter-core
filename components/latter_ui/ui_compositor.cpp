#include "ui_cadence.h"
#include "ui_compositor.h"
#include "ui_layout.h"
#include "ui_pages.h"
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "hal_video_stream.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace latter_ui {
using namespace latter_core;

namespace {

DirtyBandTracker g_dirty_band{};

}  // namespace


bool parse_iso_timestamp_components(
    std::string_view raw, ParsedIsoTimestamp &out) noexcept {
  while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) raw.remove_prefix(1);
  while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t')) raw.remove_suffix(1);
  if (raw.size() < 16U || raw == "unknown" || raw == "unavailable") return false;

  auto parse_digits = [&](size_t pos, size_t n, int &val) noexcept -> bool {
    if (pos + n > raw.size()) return false;
    int acc = 0;
    for (size_t i = 0; i < n; ++i) {
      const char ch = raw[pos + i];
      if (ch < '0' || ch > '9') return false;
      acc = acc * 10 + (ch - '0');
    }
    val = acc;
    return true;
  };

  int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
  if (!parse_digits(0, 4, yr) || raw[4] != '-' ||
      !parse_digits(5, 2, mo) || raw[7] != '-' ||
      !parse_digits(8, 2, dy)) {
    return false;
  }
  const char sep = raw[10];
  if (sep != 'T' && sep != 't' && sep != ' ') return false;
  if (!parse_digits(11, 2, hr) || raw[13] != ':' || !parse_digits(14, 2, mn)) {
    return false;
  }
  size_t idx = 16U;
  if (idx < raw.size() && raw[idx] == ':') {
    if (!parse_digits(idx + 1U, 2U, sc)) return false;
    idx += 3U;
  }
  if (idx < raw.size() && (raw[idx] == '.' || raw[idx] == ',')) {
    ++idx;
    if (idx >= raw.size() || raw[idx] < '0' || raw[idx] > '9') return false;
    while (idx < raw.size() && raw[idx] >= '0' && raw[idx] <= '9') ++idx;
  }

  bool has_tz = false;
  int tz_off_sec = 0;
  if (idx < raw.size()) {
    const char zc = raw[idx];
    if (zc == 'Z' || zc == 'z') {
      if (idx + 1U != raw.size()) return false;
      has_tz = true;
    } else if (zc == '+' || zc == '-') {
      const int sign = (zc == '-') ? -1 : 1;
      ++idx;
      int oh = 0, om = 0;
      if (!parse_digits(idx, 2U, oh)) return false;
      idx += 2U;
      if (idx < raw.size() && raw[idx] == ':') ++idx;
      if (idx < raw.size()) {
        if (!parse_digits(idx, 2U, om)) return false;
        idx += 2U;
      }
      if (idx != raw.size() || oh > 23 || om > 59) return false;
      has_tz = true;
      tz_off_sec = sign * (oh * 3600 + om * 60);
    } else {
      return false;
    }
  }

  if (mo < 1 || mo > 12 || dy < 1 || dy > 31 || hr < 0 || hr > 23 ||
      mn < 0 || mn > 59 || sc < 0 || sc > 60) {
    return false;
  }

  const int y = yr - (mo <= 2 ? 1 : 0);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (mo > 2 ? mo - 3 : mo + 9) + 2) / 5 + dy - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = static_cast<int64_t>(era) * 146097LL + static_cast<int64_t>(doe) - 719468LL;
  const int64_t wall_sec = days * 86400LL + static_cast<int64_t>(hr) * 3600LL +
                           static_cast<int64_t>(mn) * 60LL + static_cast<int64_t>(sc);

  out.year = yr;
  out.month = mo;
  out.day = dy;
  out.hour = hr;
  out.minute = mn;
  out.second = sc;
  out.has_tz = has_tz;
  out.utc_epoch_sec = wall_sec - static_cast<int64_t>(tz_off_sec);
  return true;
}

void format_hhmm_clock_to(int hr, int mn, bool is_24h, char *out, size_t out_sz) noexcept {
  if (out == nullptr || out_sz == 0U) return;
  const int h = ((hr % 24) + 24) % 24;
  const int m = std::clamp(mn, 0, 59);
  if (is_24h) {
    std::snprintf(out, out_sz, "%02d:%02d", h, m);
  } else {
    int h12 = h % 12;
    if (h12 == 0) h12 = 12;
    std::snprintf(out, out_sz, "%d:%02d %s", h12, m, (h >= 12) ? "PM" : "AM");
  }
}

bool format_iso_time_with_offset(
    std::string_view iso_str, bool is_24h, int local_utc_offset_min,
    char *out, size_t out_sz) noexcept {
  if (out == nullptr || out_sz == 0U) return false;
  ParsedIsoTimestamp ts{};
  if (!parse_iso_timestamp_components(iso_str, ts)) {
    std::snprintf(out, out_sz, "%s", kUnknownGlyph);
    return false;
  }
  if (!ts.has_tz) {
    format_hhmm_clock_to(ts.hour, ts.minute, is_24h, out, out_sz);
    return true;
  }
  const int64_t local_sec = ts.utc_epoch_sec + static_cast<int64_t>(local_utc_offset_min) * 60LL;
  const int rem = static_cast<int>(((local_sec % 86400LL) + 86400LL) % 86400LL);
  format_hhmm_clock_to(rem / 3600, (rem % 3600) / 60, is_24h, out, out_sz);
  return true;
}

SystemTakeoverState SystemTakeoverState::from_context(const UiFrameContext &ctx) {
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  SystemTakeoverState st{};
  st.cx = ctx.cx;
  st.cy = ctx.cy;
  st.now_ms = ctx.now_ms;
  st.is_24h_format = prefs.is_24h();
  st.ota_in_progress = rs.nav.ota_in_progress;
  st.ota_progress_pct = rs.nav.ota_progress_pct;
  st.is_hibernating = rs.nav.is_hibernating;
  st.hibernate_countdown_val = rs.nav.hibernate_countdown_val;
  st.panel_is_on = ctx.panel_is_on;
  st.display_power_state = rs.nav.display_power_state;
  const bool sc_on = rs.showcase.is_active(ctx.now_ms);
  st.alarm_ringing = rs.alarms.ringing || (sc_on && rs.showcase.silent_alarm);
  {
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    st.alarm_ringing_recurrence =
        (rs.alarms.ringing_idx >= 1 && rs.alarms.ringing_idx <= a_cnt)
            ? prefs.alarms[rs.alarms.ringing_idx - 1].recurrence
            : 0U;
  }
  st.timer_ringing = rs.timers.ringing;
  st.find_my_active = rs.alarms.find_my_active || (sc_on && rs.showcase.silent_find_my);
  st.va_timer_name = rs.timers.va_timer_name;
  st.va_active = rs.voice.active;
  st.va_status_text = rs.voice.status_text;
  st.va_tts_received = rs.voice.tts_received;
  st.va_vad_active = rs.voice.vad_active;
  st.inline_dictation_active = cal_dictation_active(rs) || broadcast_dictation_active(rs) ||
                               remote_dictation_active(rs);
  st.intercom_call_active = intercom_call_takeover_active();
  if (!rs.voice.active && rs.voice.status_text.empty()) {
    const uint8_t sc_va = rs.showcase.effective_va_phase(ctx.now_ms);
    if (sc_va != 0U) {
      st.va_active = true;
      st.va_vad_active = (sc_va == static_cast<uint8_t>(ShowcaseVaStage::VAD));
      st.va_tts_received = (sc_va == static_cast<uint8_t>(ShowcaseVaStage::SPEAKING));
      if (sc_va == static_cast<uint8_t>(ShowcaseVaStage::THINKING)) {
        st.va_status_text = UiStrView("Thinking...");
      } else if (sc_va == static_cast<uint8_t>(ShowcaseVaStage::SPEAKING)) {
        st.va_status_text = UiStrView("Responding...");
      } else {
        st.va_status_text = UiStrView("Listening...");
      }
    }
  }
  st.va_visual_profile_opt =
      (sc_on && rs.showcase.va_profile_override >= 0 &&
       rs.showcase.va_profile_override < static_cast<int>(kPrefOptsVaVisualProfile.size()))
          ? UiStrView(pref_opt_cstr(
                kPrefOptsVaVisualProfile,
                static_cast<uint8_t>(rs.showcase.va_profile_override)))
          : ctx.va_visual_profile_opt;
  st.notif_active = rs.alert.active;
  st.notif_queue_total = rs.alert.total_count();
  st.notif_title = rs.alert.title;
  st.notif_message = rs.alert.message;
  st.notif_priority = rs.alert.priority;
  st.notif_camera_url = rs.alert.camera_url;
  st.notif_camera_entity = rs.alert.camera_entity;
  st.current_loaded_camera_url = rs.alert.loaded_camera_url;
  const bool sc_ss_override = has_showcase_screensaver_override(rs, ctx.now_ms);
  const bool bt_ss = is_bedtime_standby_screensaver(prefs, rs, ctx.now_ms);
  st.screensaver_style_opt =
      sc_ss_override
          ? UiStrView(pref_opt_cstr(
                kPrefOptsScreensaverStyle,
                static_cast<uint8_t>(rs.showcase.screensaver_style_override)))
          : (bt_ss ? UiStrView("Clock Face") : ctx.screensaver_style_opt);
  st.screensaver_photo_clock = !bt_ss && prefs.screensaver_photo_clock;
  st.screensaver_camera_clock = !bt_ss && prefs.screensaver_camera_clock;
  st.screensaver_camera_layout = prefs.screensaver_camera_layout;
  st.quick_actions_open = rs.nav.quick_actions_open;
  st.theme_primary = ctx.theme_primary;
  st.col_silver = ctx.col_silver;
  st.col_bg = ctx.col_bg;
  st.col_black = ctx.col_black;
  st.col_white = ctx.col_white;
  st.col_slate = ctx.col_slate;
  st.col_dark_gray = ctx.col_dark_gray;
  st.col_gold = ctx.col_gold;
  st.col_red = ctx.col_red;
  st.col_solaris_gold = ctx.col_solaris_gold;
  return st;
}

DirtyBandTracker &dirty_band() { return g_dirty_band; }

void DirtyBandTracker::align_band(int raw_y0, int raw_y1, int screen_h, int &out_y0, int &out_y1) {
  if (screen_h <= 1) {
    out_y0 = 0;
    out_y1 = 0;
    return;
  }
  const int max_y = screen_h - 1;
  const int lo = std::max(0, std::min(max_y, std::min(raw_y0, raw_y1)));
  const int hi = std::max(0, std::min(max_y, std::max(raw_y0, raw_y1)));
  out_y0 = lo & ~1;
  out_y1 = std::min(max_y, hi | 1);
  if (out_y1 < out_y0) out_y1 = out_y0;
}

void DirtyBandTracker::mark_rect(int x0, int y0, int x1, int y1) {
  const DirtyRect r = DirtyRect::aligned(x0, y0, x1, y1, SCREEN_W, SCREEN_H);
  pending_rects.add(r);
  const DirtyRect u = pending_rects.bounding_union();
  pending_y0 = u.y0;
  pending_y1 = u.y1;
  has_pending_band = true;
}

void DirtyBandTracker::mark_band(int y0, int y1) {
  mark_rect(0, y0, SCREEN_W - 1, y1);
}

void DirtyBandTracker::mark_full() {
  force_full = true;
  pending_rects.clear();
  pending_rects.add(DirtyRect::aligned(0, 0, SCREEN_W - 1, SCREEN_H - 1, SCREEN_W, SCREEN_H));
  pending_y0 = 0;
  pending_y1 = SCREEN_H - 1;
  has_pending_band = true;
}

bool DirtyBandTracker::begin_frame(int page, int subpage, uint32_t overlay_sig, bool anim_or_scroll_active,
                                   int hhmm_key, uint32_t idle_state_sig, int home_clock_band_y1,
                                   bool live_sec_active) {
  if (runtime_state().nav.ui_dirty_full) {
    runtime_state().nav.ui_dirty_full = false;
    force_full = true;
  }
  const bool nav_changed = (page != last_page) || (subpage != last_subpage) || (overlay_sig != last_overlay_sig);
  const bool hhmm_changed = (hhmm_key != last_hhmm);
  const bool state_changed = (idle_state_sig != last_idle_state_sig);
  const uint16_t cur_subfloor_q8 = runtime_state().nav.subfloor_gain_q8;
  const bool gain_changed = (cur_subfloor_q8 != last_subfloor_gain_q8);

  last_page = page;
  last_subpage = subpage;
  last_overlay_sig = overlay_sig;
  last_hhmm = hhmm_key;
  last_idle_state_sig = idle_state_sig;
  last_subfloor_gain_q8 = cur_subfloor_q8;

  auto commit_full = [&]() noexcept {
    active_rects.clear();
    active_rects.add(DirtyRect::aligned(0, 0, SCREEN_W - 1, SCREEN_H - 1, SCREEN_W, SCREEN_H));
    active_y0 = 0;
    active_y1 = SCREEN_H - 1;
    active_full = true;
    active_idle_skip = false;
    pending_rects.clear();
    has_pending_band = false;
    force_full = false;
    frame_hits().clear_for_new_frame();
  };

  if (nav_changed || force_full || anim_or_scroll_active || live_sec_active || state_changed || gain_changed) {
    commit_full();
    return true;
  }

  const bool is_home_clock_sub =
      (overlay_sig == 0U) && (page == PageId::HOME) && ((subpage & 0xFF) == HomeSubpage::MAIN);
  if (has_pending_band) {
    active_rects = pending_rects;
    if (active_rects.empty()) {
      active_rects.add_raw(0, pending_y0, SCREEN_W - 1, pending_y1, SCREEN_W, SCREEN_H);
    }
    if (hhmm_changed) {
      if (is_home_clock_sub) {
        active_rects.add_raw(0, 0, SCREEN_W - 1, home_clock_band_y1, SCREEN_W, SCREEN_H);
      } else if (overlay_sig != 0U || page != PageId::MUSIC) {
        commit_full();
        return true;
      }
    }
    const DirtyRect u = active_rects.bounding_union();
    active_y0 = u.y0;
    active_y1 = u.y1;
    active_full = (active_rects.count == 1U &&
                   u.x0 == 0 && u.y0 == 0 &&
                   u.x1 == (SCREEN_W - 1) && u.y1 == (SCREEN_H - 1));
    active_idle_skip = false;
    pending_rects.clear();
    has_pending_band = false;
    force_full = false;
    frame_hits().clear_for_new_frame();
    return true;
  }

  if (hhmm_changed) {
    if (is_home_clock_sub) {
      active_rects.clear();
      active_rects.add_raw(0, 0, SCREEN_W - 1, home_clock_band_y1, SCREEN_W, SCREEN_H);
      const DirtyRect u = active_rects.bounding_union();
      active_y0 = u.y0;
      active_y1 = u.y1;
      active_full = (u.x0 == 0 && u.y0 == 0 && u.x1 == (SCREEN_W - 1) && u.y1 == (SCREEN_H - 1));
      active_idle_skip = false;
      frame_hits().clear_for_new_frame();
      return true;
    }
    const bool page_shows_hhmm =
        (overlay_sig == 0U) && is_valid_page_id(page) && app_module(page).shows_hhmm(subpage);
    if (overlay_sig == (1U << 3) || overlay_sig == (1U << 11) || page_shows_hhmm) {
      commit_full();
      return true;
    }
  }

  active_idle_skip = true;
  active_rects.clear();
  active_y0 = 0;
  active_y1 = 0;
  active_full = false;
  return false;
}

void mark_dirty_rect(int x0, int y0, int x1, int y1) { dirty_band().mark_rect(x0, y0, x1, y1); }
void mark_dirty_band(int y0, int y1) { dirty_band().mark_band(y0, y1); }
void mark_dirty_full() { dirty_band().mark_full(); }

void quick_actions_row_dirty_band(int row_idx, int &out_y0, int &out_y1, uint32_t now_ms) noexcept {
  const uint32_t t_ms = (now_ms != 0U) ? now_ms : hal_millis_now();
  const bool show_sw = quick_actions_remote_vol_eligible(runtime_state(), media_state(), t_ms);
  const auto g = compute_quick_actions_geom(show_sw);
  const int idx = std::clamp(row_idx, 0, 3);
  const int eff_h = std::max(28, g.row_h[idx]);
  const int pad = std::max(4, dp_px(4));
  const int y0 = g.row_cy[idx] - eff_h / 2 - pad;
  const int y1 = g.row_cy[idx] + eff_h / 2 + pad;
  out_y0 = std::max(0, y0);
  out_y1 = std::min(SCREEN_H - 1, y1);
}

void light_detail_slider_dirty_band(int &out_y0, int &out_y1) noexcept {
  const auto &ly = layout();
  const int y0 = std::clamp(ly.hdr_y + ((SCREEN_H < 400) ? dp_px(6) : dp_px(10)), 2, std::max(2, SCREEN_H - 4));
  const int y1 = std::clamp(ly.back_y - dp_px(14), y0 + 2, SCREEN_H - 3);
  out_y0 = y0 & ~1;
  out_y1 = std::min(SCREEN_H - 3, y1 | 1);
}

bool is_music_lyrics_anim_active(uint32_t now_ms, bool local_media_playing) {
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.view != MusicView::LYRICS ||
      rs.music.drilldown != MusicDrilldown::NONE) {
    return false;
  }
  const auto &lyr = rs.music.lyrics;
  if (lyr.scroll_px != lyr.target_scroll_px) return true;
  if (lyr.scroll_anim_start_ms > 0U && (now_ms - lyr.scroll_anim_start_ms) < 260U) return true;
  if (lyr.synced && !lyr.lines.empty() && !is_deadline_active(now_ms, lyr.manual_override_until_ms)) {
    const auto &ms = media_state();
    if (is_music_playing_effective(!ms.is_local, local_media_playing, ms.state, now_ms)) {
      const uint32_t pos_ms = ms.interpolated_position_ms(now_ms);
      if (lyr.find_active_line(pos_ms) != lyr.active_line_idx) return true;
    }
  }
  return false;
}

uint32_t compute_idle_state_signature(const UiFrameContext &ctx) {
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  if (rs.nav.display_power_state == 1) {
    const std::string_view ss_style(effective_screensaver_style_cstr(prefs, rs, ctx.now_ms));
    if (ss_style == "Photo Frame" || ss_style == "Clock Face" || ss_style == "Camera View") {
      uint32_t ss_sig = (ss_style == "Camera View") ? 3U : ((ss_style == "Photo Frame") ? 2U : 1U);
      const bool bt_ss = is_bedtime_standby_screensaver(prefs, rs, ctx.now_ms);
      if (!bt_ss && prefs.screensaver_photo_clock) ss_sig |= (1U << 2);
      if (ctx.screensaver_photo_art.valid()) ss_sig |= (1U << 3);
      if (prefs.is_24h()) ss_sig |= (1U << 4);
      const uint8_t ss_face = effective_screensaver_clock_face(prefs, rs, ctx.now_ms);
      const auto &ac = area_ctx_state();
      uint32_t uh = 2166136261U;
      for (unsigned char c : ac.screensaver_photo_url) uh = (uh ^ c) * 16777619U;
      const uint32_t theme_rgb = (static_cast<uint32_t>(ctx.theme_primary.r) << 16) |
                                 (static_cast<uint32_t>(ctx.theme_primary.g) << 8) |
                                 static_cast<uint32_t>(ctx.theme_primary.b);
      uh = (uh ^ theme_rgb) * 16777619U;
      uh = (uh ^ static_cast<uint32_t>(ss_face)) * 16777619U;
      uh = (uh ^ ((bt_ss ? 1U : 0U) |
                  (prefs.clock_show_weather ? 2U : 0U) |
                  (prefs.clock_show_alarm ? 4U : 0U) |
                  (prefs.show_clock_seconds ? 8U : 0U))) * 16777619U;
      if (ss_style == "Camera View") {
        const auto &cs = cameras_state();
        const bool cam_ss_ready = is_screensaver_camera_active(rs, prefs, cs, ctx.now_ms);
        uh = (uh ^ (cam_ss_ready ? 0xA5U : 0x5AU)) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(prefs.screensaver_camera_layout & 3U)) * 16777619U;
        uh = (uh ^ ((!bt_ss && prefs.screensaver_camera_clock) ? 1U : 0U)) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(prefs.camera_framing & 1U)) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(prefs.camera_stream_mode & 3U)) * 16777619U;
        uh = (uh ^ (rs.hw_usb_connected ? 1U : 0U)) * 16777619U;
        uh = (uh ^ (cs.catalog_rev ^ cs.live_rev)) * 16777619U;
        for (unsigned char c : cs.screensaver_cameras) uh = (uh ^ c) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(video_client().state())) * 16777619U;
        uh = (uh ^ (video_client().has_frame() ? 1U : 0U)) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(ctx.camera_snapshot_art.width)) * 16777619U;
        uh = (uh ^ static_cast<uint32_t>(ctx.camera_snapshot_art.height)) * 16777619U;
        uh = (uh ^ (rs.cameras.loaded_snapshot_is_grid ? 1U : 0U)) * 16777619U;
        for (unsigned char c : rs.cameras.loaded_snapshot_entity) uh = (uh ^ c) * 16777619U;
      }
      if ((ss_style == "Clock Face" ||
           (ss_style == "Camera View" && !is_screensaver_camera_active(rs, prefs, cameras_state(), ctx.now_ms))) &&
          !prefs.bedtime_active) {
        if (prefs.clock_show_weather || ss_face == static_cast<uint8_t>(ClockFaceStyle::LiveWeather)) {
          const auto &ws_ss = weather_state();
          const int t_int = std::isnan(ws_ss.temperature) ? -999 : static_cast<int>(std::lround(ws_ss.temperature));
          uh = (uh ^ static_cast<uint32_t>(t_int + 1000)) * 16777619U;
          for (unsigned char c : ws_ss.condition) uh = (uh ^ c) * 16777619U;
          for (unsigned char c : ws_ss.sun_state) uh = (uh ^ c) * 16777619U;
        }
        if (prefs.clock_show_alarm) {
          const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
          uh = (uh ^ static_cast<uint32_t>(a_cnt)) * 16777619U;
          for (int ai = 0; ai < a_cnt; ++ai) {
            uh = (uh ^ (prefs.alarms[ai].enabled ? 1U : 0U) ^
                  (static_cast<uint32_t>(prefs.alarms[ai].hour) << 1) ^
                  (static_cast<uint32_t>(prefs.alarms[ai].minute) << 6)) * 16777619U;
          }
        }
      }
      return ss_sig ^ (uh << 5);
    }
  }
  if (intercom_call_takeover_active() && rs.nav.display_power_state == 0 &&
      !rs.nav.ota_in_progress && !rs.nav.is_hibernating &&
      !rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active) {
    const auto &ic = intercom_call_state();
    uint32_t ic_sig = 2166136261U;
    ic_sig = (ic_sig ^ (ic.state_rev + 1U)) * 16777619U;
    ic_sig = (ic_sig ^ ((ic.muted ? 1U : 0U) | (ic.talking ? 2U : 0U))) * 16777619U;
    for (unsigned char c : ic.state) ic_sig = (ic_sig ^ c) * 16777619U;
    for (unsigned char c : ic.duplex) ic_sig = (ic_sig ^ c) * 16777619U;
    for (unsigned char c : ic.peer_name) ic_sig = (ic_sig ^ c) * 16777619U;
    for (unsigned char c : ic.peer_area) ic_sig = (ic_sig ^ c) * 16777619U;
    const uint32_t theme_rgb = (static_cast<uint32_t>(ctx.theme_primary.r) << 16) |
                               (static_cast<uint32_t>(ctx.theme_primary.g) << 8) |
                               static_cast<uint32_t>(ctx.theme_primary.b);
    ic_sig = (ic_sig ^ theme_rgb) * 16777619U;
    ic_sig = (ic_sig ^ static_cast<uint32_t>(prefs.glass_style & 0x03U)) * 16777619U;
    return ic_sig;
  }
  const uint32_t batt_u8 = std::isnan(rs.hw_batt_level)
                               ? 255U
                               : static_cast<uint32_t>(std::clamp<int>(static_cast<int>(std::round(rs.hw_batt_level)), 0, 100));
  if (rs.nav.quick_actions_open) {
    const auto &ac_qa = area_ctx_state();
    const auto bri = resolve_active_brightness_target(
        prefs, weather_state().sun_state, ctx.now.is_valid(),
        ctx.now.is_valid() ? ctx.now.hour : 12,
        ac_qa.area_ambient_pct, rs.nav.ambient_bri_override_pct);
    uint32_t qa_sig = 2166136261U;
    qa_sig = (qa_sig ^ batt_u8) * 16777619U;
    qa_sig = (qa_sig ^ (rs.hw_batt_charging ? 1U : 0U) ^ (rs.hw_usb_connected ? 2U : 0U)) * 16777619U;
    // Volume & brightness percentages are tracked via single-row dirty bands in compute_live_sec_active()
    // so slider drags never force full-screen invalidation; bri.kind stays here because sub-header changes.
    qa_sig = (qa_sig ^ static_cast<uint32_t>(bri.kind)) * 16777619U;
    for (unsigned char c : ac_qa.area_ambient_light) qa_sig = (qa_sig ^ c) * 16777619U;
    for (unsigned char c : ac_qa.area_name) qa_sig = (qa_sig ^ c) * 16777619U;
    qa_sig = (qa_sig ^ (prefs.is_24h() ? 1U : 0U)) * 16777619U;
    qa_sig = (qa_sig ^ (prefs.bedtime_active ? 1U : 0U)) * 16777619U;
    qa_sig = (qa_sig ^ (prefs.do_not_disturb ? 1U : 0U)) * 16777619U;
    qa_sig = (qa_sig ^ (ctx.ha_connected ? 1U : 0U)) * 16777619U;
    qa_sig = (qa_sig ^ static_cast<uint32_t>(prefs.screensaver_mode)) * 16777619U;
    qa_sig = (qa_sig ^ static_cast<uint32_t>(prefs.screensaver_style)) * 16777619U;
    {
      const auto &ms_qa = media_state();
      const bool sw_vis = quick_actions_remote_vol_eligible(rs, ms_qa, ctx.now_ms);
      const bool rem_vol = quick_actions_controls_remote_volume(rs, ms_qa, ctx.now_ms);
      qa_sig = (qa_sig ^ (sw_vis ? 1U : 0U) ^ (rem_vol ? 2U : 0U) ^ (ms_qa.has_volume ? 4U : 0U)) * 16777619U;
      if (sw_vis) {
        qa_sig = (qa_sig ^ static_cast<uint32_t>(ms_qa.media_caps)) * 16777619U;
        const std::string &spk_lbl = !ms_qa.speaker_name.empty()
                                         ? ms_qa.speaker_name
                                         : rs.music.active_speaker_name;
        for (unsigned char c : spk_lbl) qa_sig = (qa_sig ^ c) * 16777619U;
      }
    }
    if (is_day_night_sky_wallpaper_url(area_ctx_state().wallpaper_url)) {
      const auto &ws_qa = weather_state();
      if (has_known_day_night_phase(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
        qa_sig = (qa_sig ^ (resolve_day_night_sky_is_night(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour) ? 0x5AU : 0x3CU)) * 16777619U;
      }
    } else if (ctx.home_wallpaper_art.valid()) {
      qa_sig = (qa_sig ^ 0xA5U) * 16777619U;
    }
    qa_sig = (qa_sig ^ static_cast<uint32_t>(prefs.glass_style & 0x03U)) * 16777619U;
    return qa_sig;
  }
  uint32_t sig = batt_u8 | (static_cast<uint32_t>(prefs.glass_style & 0x03U) << 29);
  {
    const bool sky_backdrop_candidate =
        is_day_night_sky_wallpaper_url(area_ctx_state().wallpaper_url) ||
        prefs.weather_background || prefs.weather_app_background;
    if (sky_backdrop_candidate) {
      const auto &ws_sig = weather_state();
      if (has_known_day_night_phase(ws_sig.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
        sig |= (1U << 31);
        if (resolve_day_night_sky_is_night(ws_sig.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
          sig |= (1U << 28);
        }
      }
    }
  }
  if (rs.hw_batt_charging) sig |= (1U << 8);
  if (rs.hw_usb_connected) sig |= (1U << 9);
  if (offline_pill_due(ctx)) sig |= (1U << 10);
  sig |= (static_cast<uint32_t>(rs.nav.update_check_state & 0x03) << 12);
  const bool music_shows_action_fb =
      (rs.nav.gui_page == PageId::MUSIC) && (rs.music.view == MusicView::NOW_PLAYING) &&
      (rs.music.drilldown == MusicDrilldown::NONE) && (rs.music.takeover == MusicTakeover::NONE);
  if (music_shows_action_fb &&
      is_feedback_active(ctx.now_ms, rs.music.feedback_timer, kMusicFeedbackDurationMs, rs.music.action_feedback)) {
    sig |= (1U << 14);
  }
  if (is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback)) {
    sig |= (1U << 15);
  }
  if (rs.nav.gui_page == PageId::REMOTE &&
      (rs.remote.dictation_active ||
       (rs.nav.remote_subpage != RemoteSubpage::DPAD &&
        is_feedback_active(ctx.now_ms, rs.remote.feedback_timer, kRemoteFeedbackDurationMs, rs.remote.action_feedback)))) {
    sig |= (1U << 16);
  }
  if (is_feedback_active(ctx.now_ms, rs.intercom.broadcast_feedback_ms, kBroadcastFeedbackDurationMs, rs.intercom.broadcast_feedback)) {
    sig |= (1U << 17);
  }
  if (rs.music.hud_active) sig |= (1U << 18);
  if (ctx.ble_active) sig |= (1U << 19);
  if (rs.nav.pinned_feedback_ms > 0U &&
      is_feedback_active(ctx.now_ms, rs.nav.pinned_feedback_ms, kPinnedFeedbackDurationMs, rs.nav.pinned_feedback)) {
    sig |= (1U << 27);
  }
  sig ^= (mdi_dynamic_cache_rev() * 0x9E3779B1U);
  sig ^= ((intercom_call_state().state_rev + 1U) * 0x85EBCA6BU);
  sig ^= ((intercom_peers_state().state_rev + 1U) * 0xC2B2AE35U);

  // Per-app monotonic state revision owned by each page's IApp singleton (D-101)
  sig ^= (app_module(rs.nav.gui_page).state_rev(ctx) | 1U);
  return sig;
}

bool compute_live_sec_active(const UiFrameContext &ctx) {
  const auto &rs = ctx.state();
  static uint32_t s_last_ic_elapsed_sec = 0xFFFFFFFFU;
  const bool ic_active_overlay =
      (rs.nav.display_power_state == 0) && !rs.nav.ota_in_progress && !rs.nav.is_hibernating &&
      !rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active &&
      intercom_call_takeover_active() && intercom_call_state().is_active();
  if (!ic_active_overlay) {
    s_last_ic_elapsed_sec = 0xFFFFFFFFU;
  } else {
    const auto &ic = intercom_call_state();
    const uint32_t elapsed_s =
        (ic.local_active_since_ms > 0U)
            ? (monotonic_elapsed_ms(ctx.now_ms, ic.local_active_since_ms) / 1000U)
            : 0U;
    if (dirty_band().last_overlay_sig != (1U << 12) || s_last_ic_elapsed_sec == 0xFFFFFFFFU) {
      s_last_ic_elapsed_sec = elapsed_s;
      return false;
    }
    if (elapsed_s != s_last_ic_elapsed_sec) {
      s_last_ic_elapsed_sec = elapsed_s;
      int iy0 = 0, iy1 = SCREEN_H - 1;
      intercom_call_duration_dirty_band(iy0, iy1);
      mark_dirty_band(iy0, iy1);
    }
    return false;
  }
  static int s_last_qa_vol_pct = -1;
  static int s_last_qa_bri_pct = -1;
  if (!rs.nav.quick_actions_open) {
    s_last_qa_vol_pct = -1;
    s_last_qa_bri_pct = -1;
  } else {
    const auto &prefs = ctx.prefs();
    const auto &ac_qa = area_ctx_state();
    const auto bri = resolve_active_brightness_target(
        prefs, weather_state().sun_state, ctx.now.is_valid(),
        ctx.now.is_valid() ? ctx.now.hour : 12,
        ac_qa.area_ambient_pct, rs.nav.ambient_bri_override_pct);
    const auto &ms_qa = media_state();
    const bool rem_vol = quick_actions_controls_remote_volume(rs, ms_qa, ctx.now_ms);
    int cur_vol = 0;
    if (rem_vol) {
      const bool rem_muted = music_has_mute_cap(ms_qa) && ms_qa.muted;
      const int rem_hp = ((ms_qa.media_caps & kMediaCapVolumeHalfStep) != 0U)
                             ? std::clamp(rs.music.remote_vol_half_pct, 0, 200)
                             : (std::clamp(rs.music.remote_vol_pct, 0, 100) * 2);
      cur_vol = (1 << 12) | ((ms_qa.has_volume ? rem_hp : 255) << 1) | (rem_muted ? 1 : 0);
    } else {
      const int loc_pct = std::clamp(ctx.spk_vol_pct, 0, 100);
      cur_vol = (loc_pct << 1) | ((loc_pct == 0) ? 1 : 0);
    }
    const int cur_bri = std::clamp(static_cast<int>(bri.pct), 1, 100);
    if (dirty_band().last_overlay_sig != (1U << 11) || s_last_qa_vol_pct < 0 || s_last_qa_bri_pct < 0) {
      s_last_qa_vol_pct = cur_vol;
      s_last_qa_bri_pct = cur_bri;
      return false;
    }
    if (cur_vol != s_last_qa_vol_pct) {
      s_last_qa_vol_pct = cur_vol;
      int qy0 = 0, qy1 = SCREEN_H - 1;
      quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, ctx.now_ms);
      mark_dirty_band(qy0, qy1);
    }
    if (cur_bri != s_last_qa_bri_pct) {
      s_last_qa_bri_pct = cur_bri;
      int qy0 = 0, qy1 = SCREEN_H - 1;
      quick_actions_row_dirty_band(kQuickActionsBriRowIdx, qy0, qy1, ctx.now_ms);
      mark_dirty_band(qy0, qy1);
    }
    return false;
  }
  if (rs.nav.display_power_state != 0) {
    return false;
  }
  return app_module(rs.nav.gui_page).live_sec_active(ctx);
}

void populate_frame_context_state(UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  ctx.rs_ptr = &rs;
  ctx.prefs_ptr = &prefs;

  const float mp_vol = latter_runtime().local_mp_volume();
  ctx.local_media_playing = latter_runtime().is_local_mp_playing();
  ctx.spk_vol_pct = static_cast<int>(std::round((std::isnan(mp_vol) ? 0.0f : mp_vol) * 100.0f));
  ctx.alert_vol_pct = (prefs.alert_volume < 20) ? kPrefDefaultAlertVolume
                                                : static_cast<int>(prefs.alert_volume);

  ctx.track_title = rs.music.last_sendspin_title;
  ctx.track_artist = rs.music.last_sendspin_artist;
  ctx.track_album = rs.music.last_sendspin_album;

  ctx.clock_face_style_opt = effective_clock_face_cstr(prefs, rs, ctx.now_ms);
  ctx.weather_sim_opt = effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms);
  ctx.music_overlay_style_opt = pref_music_overlay_style_cstr(prefs);
  ctx.music_auto_open_opt = pref_music_auto_open_cstr(prefs);
  ctx.music_fullscreen_art_opt = pref_album_art_style_cstr(prefs);
  ctx.accent_color_opt = pref_accent_color_cstr(prefs);
  ctx.glass_style_opt = pref_glass_style_cstr(prefs);
  ctx.tap_wake_opt = pref_tap_to_wake_cstr(prefs);
  ctx.pickup_wake_opt = pref_pickup_to_wake_cstr(prefs);
  ctx.display_off_timeout_opt = pref_battery_screen_timeout_cstr(prefs);
  ctx.screensaver_mode_opt = pref_screensaver_mode_cstr(prefs);
  ctx.screensaver_style_opt = effective_screensaver_style_cstr(prefs, rs, ctx.now_ms);
  ctx.screensaver_docked_timeout_opt = pref_docked_idle_timeout_cstr(prefs);
  ctx.hibernate_timeout_opt = pref_battery_hibernate_timeout_cstr(prefs);
  ctx.bedtime_display_opt = pref_bedtime_display_cstr(prefs);
  ctx.auto_brightness_opt = pref_auto_brightness_mode_cstr(prefs);
  ctx.va_wake_word_mode_opt = pref_wake_word_mode_cstr(prefs);
  ctx.va_visual_profile_opt = effective_va_visual_profile_cstr(prefs, rs, ctx.now_ms);

  ctx.home_weather_bg = prefs.weather_background;
  ctx.weather_app_bg = prefs.weather_app_background;
  ctx.home_wake_greeting = prefs.wake_greeting;
  ctx.home_sun_arc = prefs.home_sun;
  ctx.home_moon_phase = prefs.home_moon;
  ctx.game_sound_enabled = prefs.game_sound_effects;
  ctx.va_wake_screen = prefs.wake_screen_on_assist;
  ctx.screensaver_photo_clock = prefs.screensaver_photo_clock;
  ctx.clock_show_weather = prefs.clock_show_weather;
  ctx.clock_show_alarm = prefs.clock_show_alarm;
  ctx.bedtime_active = prefs.bedtime_active;
  ctx.do_not_disturb = prefs.do_not_disturb;
}

bool prepare_frame_plan(const UiFrameContext &ctx, FrameRenderPlan &out) {
  out = FrameRenderPlan{};
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  const int prof_sub = compute_active_subpage_id(rs);

  const auto &ac_wall = area_ctx_state();
  const bool has_day_night_sky = is_day_night_sky_wallpaper_url(ac_wall.wallpaper_url);
  const bool has_wallpaper = (!ac_wall.wallpaper_url.empty() &&
                              !has_day_night_sky &&
                              ac_wall.wallpaper_url == rs.music.loaded_wallpaper_url &&
                              ctx.home_wallpaper_art.width > 0);
  out.cam_live_canvas =
      (rs.nav.gui_page == PageId::CAMERAS &&
       !rs.cameras.quick_reply_open);
  const bool tools_full_bleed =
      (rs.nav.gui_page == PageId::TOOLS &&
       rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT) ||
      out.cam_live_canvas;
  const bool weather_sim_active =
      (!ctx.weather_sim_opt.empty() && ctx.weather_sim_opt != "Live (Home Assistant)");
  out.bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, ctx.home_weather_bg, ctx.weather_app_bg,
      weather_sim_active, has_wallpaper, has_day_night_sky,
      tools_full_bleed, ctx.music_fullscreen_art_opt == "None");
  out.weather_sky_active = (out.bd_mode == BackdropMode::LiveWeatherSky);
  const auto &ws_cad = weather_state();
  const bool weather_ready_cad =
      weather_sim_active ||
      (!std::isnan(ws_cad.temperature) && !ws_cad.condition.empty() &&
       !ws_cad.sun_state.empty() && ws_cad.sun_state != "unknown" &&
       ws_cad.sun_state != "unavailable");
  const uint32_t latest_input_ms =
      latest_monotonic_ts(touch_gesture().last_touch_ms, last_screen_wake_ms(), ctx.now_ms);
  const bool motion_power_gui = rs.hw_usb_connected || rs.showcase.is_active(ctx.now_ms);
  out.on_home_main =
      (rs.nav.gui_page == PageId::HOME &&
       rs.nav.home_subpage == HomeSubpage::MAIN);
  const bool w_has_motion =
      out.weather_sky_active &&
      evaluate_sky_has_motion(ctx.weather_sim_opt, ws_cad.condition, ws_cad.sun_state, ctx.now_ms);
  out.w_has_fast_motion =
      w_has_motion &&
      evaluate_sky_has_fast_motion(ctx.weather_sim_opt, ws_cad.condition, ws_cad.sun_state, ctx.now_ms);
  out.w_is_fog =
      w_has_motion &&
      evaluate_sky_is_fog(ctx.weather_sim_opt, ws_cad.condition, ws_cad.sun_state);
  const bool cloud_bake_pending_plan = weather_cloud_bake_pending();
  out.weather_sky_stepping =
      out.weather_sky_active && weather_ready_cad && !rs.voice.wake_word_verifying &&
      (cloud_bake_pending_plan ||
       weather_sky_motion_stepping(motion_power_gui, ctx.now_ms, latest_input_ms, w_has_motion));
  const bool weather_sky_full_hint =
      out.weather_sky_stepping && (out.w_has_fast_motion || !out.on_home_main);

  const uint8_t cur_clock_face_plan = effective_clock_face(prefs, rs, ctx.now_ms);
  const bool clock_sweep_hint =
      (rs.nav.gui_page == PageId::CLOCK) &&
      (clock_smooth_sweep_active(
           motion_power_gui, ctx.now_ms, latest_input_ms,
           cur_clock_face_plan, prefs.show_clock_seconds) ||
       clock_face_needs_live_anim(cur_clock_face_plan, prefs, rs, ctx.now_ms, false) ||
       (cur_clock_face_plan == static_cast<uint8_t>(ClockFaceStyle::LiveWeather) &&
        cloud_bake_pending_plan));
  const bool time_sw_hint =
      ((rs.nav.gui_page == PageId::TIME &&
        rs.nav.time_subpage == TimeSubpage::STOPWATCH) ||
       (rs.nav.gui_page == PageId::TOOLS &&
        rs.nav.tools_subpage == ToolsSubpage::STOPWATCH)) &&
      rs.stopwatch.running;

  out.takeover_st = acquire_takeover_state(ctx);
  out.takeover_sig = compute_takeover_signature(out.takeover_st, rs);
  set_fb_speculative_clear_allowed(ui_anim_poller_running());
  {
    static bool s_prev_va_active = false;
    const bool va_now = out.takeover_st.va_active || !out.takeover_st.va_status_text.empty();
    if (s_prev_va_active && !va_now) {
      release_va_overlay_buffers();
    }
    s_prev_va_active = va_now;

    static bool s_prev_on_clock_face = false;
    static uint8_t s_prev_clock_face = 0xFFU;
    const bool on_clock_face =
        (rs.nav.display_power_state == 0 && rs.nav.gui_page == PageId::CLOCK) ||
        (rs.nav.display_power_state == 1 && out.takeover_st.screensaver_style_opt == "Clock Face");
    const uint8_t eff_clock_face =
        (rs.nav.display_power_state == 1)
            ? effective_screensaver_clock_face(prefs, rs, ctx.now_ms)
            : cur_clock_face_plan;
    if ((s_prev_on_clock_face && !on_clock_face) ||
        (on_clock_face && s_prev_clock_face != 0xFFU && s_prev_clock_face != eff_clock_face)) {
      split_flap_cache_drop();
      nixie_cache_drop();
    }
    s_prev_on_clock_face = on_clock_face;
    s_prev_clock_face = on_clock_face ? eff_clock_face : 0xFFU;
  }
  const bool photo_frame_art_ready =
      resolve_photo_frame_art(
          ctx.screensaver_photo_art, ctx.home_wallpaper_art,
          ac_wall.screensaver_photo_url, rs.music.loaded_wallpaper_url).valid();
  if (is_photo_frame_initial_load_pending(
          out.takeover_sig, out.takeover_st.screensaver_style_opt,
          ac_wall.screensaver_photo_url, photo_frame_art_ready,
          rs.music.screensaver_photo_failed,
          rs.nav.standby_entered_ms, ctx.now_ms)) {
    return false;
  }

  out.dock_anim_now =
      any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, ctx.now_ms);
  out.page_horiz_bounce_now =
      any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, ctx.now_ms);
  out.vert_bounce_now =
      any_vert_bounce_active(rs.nav.gui_page, ctx.now_ms);
  out.lyrics_anim_now =
      is_music_lyrics_anim_active(ctx.now_ms, ctx.local_media_playing);
  out.greet_fading_now =
      is_wake_greeting_fading(ctx.now_ms, ctx.home_wake_greeting);
  out.has_act_band = home_activity_band(out.act_y0, out.act_y1);

  out.alert_ringing = rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
                      rs.showcase.has_silent_alert(ctx.now_ms);
  const bool inline_dict = cal_dictation_active(rs) || broadcast_dictation_active(rs) ||
                           remote_dictation_active(rs);
  out.va_visible = should_va_takeover_preempt(
      rs.voice.active, !rs.voice.status_text.empty(), inline_dict, rs.nav.gui_page) ||
      rs.showcase.has_va_preview(ctx.now_ms);

  const bool cam_ss_ready =
      (out.takeover_st.screensaver_style_opt == "Camera View") &&
      is_screensaver_camera_active(rs, prefs, cameras_state(), ctx.now_ms);
  const bool static_screensaver_only =
      (out.takeover_sig == (1U << 3)) &&
      (out.takeover_st.screensaver_style_opt == "Photo Frame" ||
       cam_ss_ready ||
       ((out.takeover_st.screensaver_style_opt == "Clock Face" ||
         (out.takeover_st.screensaver_style_opt == "Camera View" && !cam_ss_ready)) &&
        !screensaver_clock_needs_anim_tick(prefs, rs, ctx.now_ms)));
  const bool qa_hib_anim = is_qa_hib_snapback_active(rs, ctx.now_ms);
  const bool quick_actions_only = (out.takeover_sig == (1U << 11)) && !qa_hib_anim;
  const bool intercom_call_steady =
      (out.takeover_sig == (1U << 12)) && intercom_call_state().is_active();
  const bool anim_or_scroll =
      ((out.takeover_sig != 0U) && !static_screensaver_only && !quick_actions_only && !intercom_call_steady) ||
      (!static_screensaver_only && !quick_actions_only && !intercom_call_steady &&
       (weather_sky_full_hint ||
        clock_sweep_hint ||
        time_sw_hint ||
        out.lyrics_anim_now ||
        out.greet_fading_now ||
        out.vert_bounce_now ||
        out.page_horiz_bounce_now ||
        rs.nav.menu_scroll_active ||
        app_module(rs.nav.gui_page).needs_anim(rs, ctx.now_ms)));
  const bool photo_frame_no_clock =
      static_screensaver_only &&
      (out.takeover_st.screensaver_style_opt == "Photo Frame") &&
      !out.takeover_st.screensaver_photo_clock &&
      photo_frame_art_ready;
  const bool cam_ss_no_clock =
      static_screensaver_only &&
      cam_ss_ready &&
      !out.takeover_st.screensaver_camera_clock;
  const bool home_no_clock_or_date =
      (out.takeover_sig == 0U) &&
      (rs.nav.gui_page == PageId::HOME) &&
      (rs.nav.home_subpage == HomeSubpage::MAIN) &&
      !prefs.home_show_date && !prefs.home_show_time;
  const int hhmm_key = (photo_frame_no_clock || cam_ss_no_clock || home_no_clock_or_date || intercom_call_steady)
                           ? -1
                           : compute_hhmm_key(ctx.now);
  const uint32_t idle_state_sig = compute_idle_state_signature(ctx);
  const bool live_sec_active = compute_live_sec_active(ctx);
  const auto &ly_band = layout();
  const int clk_ink_bot = ly_band.home_clock_y + (kAutoFonts.time * 38) / 100 + 4;
  const int weather_ink_top = ly_band.home_weather_y - (kAutoFonts.date * 42) / 100 - 2;
  const int home_clock_band_y1 =
      (clk_ink_bot < weather_ink_top) ? clk_ink_bot : std::max(ly_band.home_clock_y, weather_ink_top);
  if (!dirty_band().begin_frame(
          rs.nav.gui_page, prof_sub, out.takeover_sig, anim_or_scroll,
          hhmm_key, idle_state_sig, home_clock_band_y1, live_sec_active)) {
    return false;
  }

  out.band_y0 = dirty_band().band_y0();
  out.band_y1 = dirty_band().band_y1();
  out.dirty_rects = dirty_band().rects();
  return true;
}

void render_composed_frame(Rgb565Surface &it, const UiFrameContext &ctx, const FrameRenderPlan &plan) {
  auto render_single_pass = [&](int sub_y0, int sub_y1) {
    auto apply_subfloor_if_needed = [&]() noexcept {
#if (LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT > 0) || !defined(USE_ESP32)
      if (plan.takeover_st.display_power_state == 2 || !plan.takeover_st.panel_is_on) return;
      const uint16_t gain_q8 = ctx.state().nav.subfloor_gain_q8;
      uint16_t *const fb = active_frame_buf16();
      if (gain_q8 < 256U && fb != nullptr) {
        apply_subfloor_gain_rgb565_band(fb, sub_y0, sub_y1, gain_q8,
                                        active_frame_endian_mode());
      }
#else
      (void)sub_y0;
      (void)sub_y1;
#endif
    };
    if (render_system_takeovers(it, ctx, plan.takeover_st)) {
      apply_subfloor_if_needed();
      return;
    }

    const auto &rs = ctx.state();
    const IApp &app_mod = app_module(rs.nav.gui_page);
    if (app_mod.compositor_paints_backdrop()) {
      // Unified BackdropMode across all compositor-backed pages via kAppModules (D-101)
      // Skip P4 between-frames PPA clear while full-screen live video is active so DPI scanout keeps full PSRAM bandwidth!
      if (plan.cam_live_canvas) {
        frame_base_skip();
      } else if (plan.bd_mode == BackdropMode::DayNightSky) {
        const auto &ws_bd = weather_state();
        if (has_known_day_night_phase(ws_bd.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
          const bool dns_night = resolve_day_night_sky_is_night(
              ws_bd.sun_state, ctx.now.is_valid(), ctx.now.hour);
          render_static_day_night_sky_base(it, ctx.cx, ctx.cy, dns_night);
        } else {
          frame_base(it, ctx.col_bg);
        }
      } else {
        const bool use_page_wallpaper = (plan.bd_mode == BackdropMode::CustomWallpaper);
        if (!app_mod.owns_live_backdrop() || use_page_wallpaper) {
          render_page_wallpaper_base(it, ctx.home_wallpaper_art, use_page_wallpaper, ctx.cx, ctx.col_bg);
        }
      }
    }

    render_active_page(it, ctx);

    const bool cam_hud_hidden =
        (rs.nav.gui_page == PageId::CAMERAS &&
         (rs.cameras.tab == CamerasTab::SINGLE ||
          rs.cameras.tab == CamerasTab::CAROUSEL ||
          rs.cameras.tab == CamerasTab::PINNED) &&
         (!rs.cameras.hud_active && persisted_prefs().camera_hud_timeout_ms() != 0U) &&
         !intercom_call_busy());
    const bool show_home_pill =
        !rs.nav.is_hibernating && !rs.nav.ota_in_progress && !plan.va_visible &&
        !cam_hud_hidden &&
        rs.nav.display_power_state == 0 &&
        can_go_home(rs, persisted_prefs(), plan.alert_ringing) &&
        !music_art_only(rs.nav.gui_page, ctx.music_overlay_style_opt == "Always Visible",
                        rs.music.hud_active);

    if (show_home_pill) {
      render_home_indicator_bar(it, ctx.cx, layout().home_bar_y);
    }

    if (!rs.nav.is_hibernating && !rs.nav.ota_in_progress && rs.nav.display_power_state == 0) {
      render_offline_pill(it, ctx);
    }
    apply_subfloor_if_needed();
  };

  if (plan.dirty_rects.count > 1U) {
    for (uint8_t ri = 0U; ri < plan.dirty_rects.count; ++ri) {
      const DirtyRect &r = plan.dirty_rects.rects[ri];
      if (!r.valid()) continue;
      frame_hits().set_frozen(ri > 0U);
      frame_base_begin();
      set_clip_rect(r.x0, r.y0, r.x1, r.y1);
      render_single_pass(r.y0, r.y1);
    }
    frame_hits().set_frozen(false);
    reset_clip_rect();
    return;
  }

  render_single_pass(plan.band_y0, plan.band_y1);
}

PostFrameSchedule compute_post_frame_schedule(const UiFrameContext &ctx, const FrameRenderPlan &plan) {
  PostFrameSchedule out{};
  const bool cloud_bake_pending = weather_cloud_bake_pending();
  if (plan.takeover_sig != 0U) {
    if (plan.takeover_sig == (1U << 11) &&
        is_qa_hib_snapback_active(ctx.state(), ctx.now_ms)) {
      out.anim_full = true;
    } else if (plan.takeover_sig == (1U << 3)) {
      const auto &rs_ss = ctx.state();
      const auto &prefs_ss = ctx.prefs();
      const std::string_view ss_style = plan.takeover_st.screensaver_style_opt;
      const bool cam_ss_ready =
          (ss_style == "Camera View") &&
          is_screensaver_camera_active(rs_ss, prefs_ss, cameras_state(), ctx.now_ms);
      const bool is_clock_ss =
          (ss_style == "Clock Face") || (ss_style == "Camera View" && !cam_ss_ready);
      const bool ss_live_wx =
          is_clock_ss &&
          (effective_screensaver_clock_face(prefs_ss, rs_ss, ctx.now_ms) ==
           static_cast<uint8_t>(ClockFaceStyle::LiveWeather));
      const bool needs_ss_anim =
          !ss_style.empty() &&
          (ss_style != "Photo Frame") &&
          !cam_ss_ready &&
          (!is_clock_ss || screensaver_clock_needs_anim_tick(prefs_ss, rs_ss, ctx.now_ms) ||
           (ss_live_wx && cloud_bake_pending));
      if (needs_ss_anim && !rs_ss.voice.wake_word_verifying) {
        if (is_clock_ss) {
          const uint8_t ss_face = effective_screensaver_clock_face(prefs_ss, rs_ss, ctx.now_ms);
          if (ss_face == static_cast<uint8_t>(ClockFaceStyle::SplitFlap) ||
              ss_face == static_cast<uint8_t>(ClockFaceStyle::NixieTube)) {
            out.anim_full = true;
            return out;
          }
        }
        const bool usb_or_stat = (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY ||
                                 rs_ss.hw_usb_connected || rs_ss.showcase.is_active(ctx.now_ms);
        const bool spk_busy = latter_runtime().is_speaker_busy();
        const uint32_t ss_gap = FrameCadenceController::screensaver_frame_gap_for(
            LATTER_CHIP_P4 != 0, usb_or_stat, spk_busy, plan.alert_ringing);
        if (ss_live_wx) {
          const auto &ws_ss = weather_state();
          const bool ss_fast = evaluate_sky_has_fast_motion(
              ctx.weather_sim_opt, ws_ss.condition, ws_ss.sun_state, ctx.now_ms);
          out.weather_gap_ms = weather_sky_frame_gap_ms(ss_gap, ss_fast);
          if (cloud_bake_pending) {
            out.weather_gap_ms = std::min<uint32_t>(out.weather_gap_ms, 40U);
          }
        } else {
          out.weather_gap_ms = ss_gap;
        }
        out.record_ambient_ms = true;
        out.weather_full = true;
      }
    }
    return out;
  }
  const auto &rs = ctx.state();
  const bool act_sliding_now = home_activity_slide_active(ctx.now_ms);

  if (rs.nav.menu_scroll_active || plan.vert_bounce_now || plan.page_horiz_bounce_now ||
      plan.greet_fading_now || plan.lyrics_anim_now ||
      app_module(rs.nav.gui_page).needs_anim(rs, ctx.now_ms) ||
      (rs.nav.gui_page == PageId::CLOCK &&
       (is_split_flap_animating(ctx.now_ms) || is_nixie_animating(ctx.now_ms)))) {
    out.anim_full = true;
  } else if (plan.dock_anim_now || any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, ctx.now_ms)) {
    out.anim_band = true;
    out.anim_band_y0 = dock_dirty_band_y0();
    out.anim_band_y1 = SCREEN_H - 1;
  } else if (plan.weather_sky_active && !plan.va_visible && !plan.alert_ringing &&
             !rs.voice.wake_word_verifying) {
    if (act_sliding_now) {
      out.anim_full = true;
    } else if (plan.weather_sky_stepping || cloud_bake_pending) {
      const bool spk_busy = latter_runtime().is_speaker_busy();
      const bool mww_busy = !spk_busy && !LATTER_CHIP_P4 && latter_runtime().is_mww_running();
      const uint32_t target_gap_ms = min_ambient_frame_gap_ms(spk_busy, false, false, mww_busy);
      out.weather_gap_ms = weather_sky_frame_gap_ms(target_gap_ms, plan.w_has_fast_motion);
      if (cloud_bake_pending) {
        out.weather_gap_ms = std::min<uint32_t>(out.weather_gap_ms, 40U);
      }
      out.record_ambient_ms = true;
      if (plan.on_home_main && !plan.w_has_fast_motion) {
        out.weather_band = true;
        calm_home_sky_band(
            dock_dirty_band_y0(), plan.act_y0,
            plan.has_act_band && !act_sliding_now,
            plan.w_is_fog, SCREEN_H,
            out.weather_band_y0, out.weather_band_y1);
      } else {
        out.weather_full = true;
      }
    }
  } else if (rs.nav.gui_page == PageId::CLOCK && !plan.va_visible && !plan.alert_ringing &&
             !rs.voice.wake_word_verifying) {
    const uint8_t clk_face = effective_clock_face(ctx.prefs(), rs, ctx.now_ms);
    const bool clk_live_wx = (clk_face == static_cast<uint8_t>(ClockFaceStyle::LiveWeather));
    if (clock_face_needs_live_anim(clk_face, ctx.prefs(), rs, ctx.now_ms, false) ||
        (clk_live_wx && cloud_bake_pending)) {
      const bool spk_busy = latter_runtime().is_speaker_busy();
      const bool mww_busy = !spk_busy && !LATTER_CHIP_P4 && latter_runtime().is_mww_running();
      const uint32_t target_gap_ms = min_ambient_frame_gap_ms(spk_busy, false, false, mww_busy);
      if (clk_live_wx) {
        const auto &ws_clk = weather_state();
        const bool clk_fast = evaluate_sky_has_fast_motion(
            ctx.weather_sim_opt, ws_clk.condition, ws_clk.sun_state, ctx.now_ms);
        out.weather_gap_ms = weather_sky_frame_gap_ms(target_gap_ms, clk_fast);
        if (cloud_bake_pending) {
          out.weather_gap_ms = std::min<uint32_t>(out.weather_gap_ms, 40U);
        }
      } else {
        out.weather_gap_ms = target_gap_ms;
      }
      out.record_ambient_ms = true;
      out.weather_full = true;
    }
  } else if (act_sliding_now && plan.has_act_band) {
    out.anim_band = true;
    out.anim_band_y0 = plan.act_y0;
    out.anim_band_y1 = plan.act_y1;
  }

  if (plan.on_home_main && !plan.va_visible && !plan.alert_ringing) {
    if (is_wake_greeting_visible(ctx.now_ms, ctx.home_wake_greeting) &&
        !plan.greet_fading_now &&
        !out.weather_band && !out.weather_full &&
        !is_weather_step_pending(ctx.now_ms)) {
      const uint32_t g_el = (ctx.now_ms >= wake_greeting_start_ms())
                                ? (ctx.now_ms - wake_greeting_start_ms())
                                : 0U;
      if (g_el < kWakeGreetingHoldMs) {
        out.wake_greeting_hold_ms = kWakeGreetingHoldMs - g_el;
      }
    }
    const uint32_t rot_due_ms = home_activity_next_rotate_due_ms(ctx.now_ms);
    if (rot_due_ms > 0U && plan.has_act_band) {
      out.activity_rotate_ms = rot_due_ms;
      out.activity_rotate_y0 = plan.act_y0;
      out.activity_rotate_y1 = plan.act_y1;
    }
  }
  return out;
}

}  // namespace latter_ui
