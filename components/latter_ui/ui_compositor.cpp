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

void remote_dpad_feedback_dirty_band(int &y0, int &y1) noexcept;
void remote_volume_dirty_band(int &y0, int &y1) noexcept;
bool step_remote_volume_auto_return(uint32_t now_ms, bool touch_active) noexcept;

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
  st.va_intercom_turn = rs.voice.intercom_turn;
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

void DirtyBandTracker::mark_band(int y0, int y1) {
  int ay0 = 0;
  int ay1 = SCREEN_H - 1;
  align_band(y0, y1, SCREEN_H, ay0, ay1);
  if (!has_pending_band) {
    pending_y0 = ay0;
    pending_y1 = ay1;
    has_pending_band = true;
  } else {
    pending_y0 = std::min(pending_y0, ay0);
    pending_y1 = std::max(pending_y1, ay1);
  }
}

void DirtyBandTracker::mark_full() {
  force_full = true;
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

  if (nav_changed || force_full || anim_or_scroll_active || live_sec_active || state_changed || gain_changed) {
    active_y0 = 0;
    active_y1 = SCREEN_H - 1;
    active_full = true;
    active_idle_skip = false;
    has_pending_band = false;
    force_full = false;
    frame_hits().clear();
    return true;
  }

  const bool is_home_clock_sub =
      (overlay_sig == 0U) && (page == PageId::HOME) && ((subpage & 0xFF) == HomeSubpage::MAIN);
  if (has_pending_band) {
    int py0 = pending_y0;
    int py1 = pending_y1;
    if (hhmm_changed) {
      if (is_home_clock_sub) {
        py0 = 0;
        py1 = std::max(py1, home_clock_band_y1);
      } else if (overlay_sig != 0U || page != PageId::MUSIC) {
        py0 = 0;
        py1 = SCREEN_H - 1;
      }
    }
    align_band(py0, py1, SCREEN_H, active_y0, active_y1);
    active_full = (active_y0 == 0 && active_y1 == (SCREEN_H - 1));
    active_idle_skip = false;
    has_pending_band = false;
    force_full = false;
    frame_hits().clear();
    return true;
  }

  if (hhmm_changed) {
    if (is_home_clock_sub) {
      align_band(0, home_clock_band_y1, SCREEN_H, active_y0, active_y1);
      active_full = (active_y0 == 0 && active_y1 == (SCREEN_H - 1));
      active_idle_skip = false;
      frame_hits().clear();
      return true;
    }
    const bool page_shows_hhmm =
        (overlay_sig == 0U) && is_valid_page_id(page) && app_descriptor(page).shows_hhmm(subpage);
    if (overlay_sig == (1U << 3) || overlay_sig == (1U << 11) || page_shows_hhmm) {
      active_y0 = 0;
      active_y1 = SCREEN_H - 1;
      active_full = true;
      active_idle_skip = false;
      frame_hits().clear();
      return true;
    }
  }

  active_idle_skip = true;
  active_y0 = 0;
  active_y1 = 0;
  active_full = false;
  return false;
}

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

  if (rs.nav.gui_page == PageId::HOME) {
    sig ^= (static_cast<uint32_t>(rs.nav.home_subpage + 1) * 0x517CC1B7U);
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
      uint32_t ah = 2166136261U;
      for (unsigned char c : ac.area_id) ah = (ah ^ c) * 16777619U;
      for (unsigned char c : ac.area_icon) ah = (ah ^ c) * 16777619U;
      sig ^= (ah | 1U);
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
    if (any_t_paused) {
      act_mask |= (1U << 2);
    }
    if (any_t_running) {
      act_mask |= (1U << 13);
    }
    if (!rs.stopwatch.running && rs.stopwatch.elapsed_ms > 0U) {
      act_mask |= (1U << 12);
    }
    if (rs.stopwatch.running) {
      act_mask |= (1U << 14);
    }
    const int snoozed_slot = (rs.alarms.snooze_until > 0) ? snoozed_alarm_slot() : -1;
    if (rs.alarms.snooze_until > 0) {
      act_mask |= (1U << 3);
    }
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
    {
      uint32_t mh = 2166136261U;
      const std::string_view eff_t =
          !ms.title.empty() ? std::string_view(ms.title)
                            : std::string_view(ctx.track_title.data(), ctx.track_title.size());
      const std::string_view eff_a =
          !ms.artist.empty() ? std::string_view(ms.artist)
                             : std::string_view(ctx.track_artist.data(), ctx.track_artist.size());
      for (char c : eff_t) mh = (mh ^ static_cast<unsigned char>(c)) * 16777619U;
      mh = (mh ^ 0xFFU) * 16777619U;
      for (char c : eff_a) mh = (mh ^ static_cast<unsigned char>(c)) * 16777619U;
      sig ^= (mh | 1U);
    }
    sig ^= (compute_shortcuts_ui_sig() | 1U);
    const uint32_t dock_vis_bits =
        (has_effective_remote_available() ? 1U : 0U) |
        (has_effective_cameras_available() ? 2U : 0U);
    sig ^= (dock_vis_bits * 0x85EBCA6BU);
  } else if (rs.nav.gui_page == PageId::CLOCK) {
    uint32_t ch = 2166136261U;
    ch = (ch ^ weather_state().rev) * 16777619U;
    ch = (ch ^ static_cast<uint32_t>(effective_clock_face(prefs, rs, ctx.now_ms) + 1U)) * 16777619U;
    ch = (ch ^ ((prefs.show_clock_seconds ? 1U : 0U) |
                (prefs.clock_show_weather ? 2U : 0U) |
                (prefs.clock_show_alarm ? 4U : 0U))) * 16777619U;
    ch = (ch ^ rs.alarms.snooze_until) * 16777619U;
    ch = (ch ^ static_cast<uint32_t>(prefs.alarm_count)) * 16777619U;
    const std::string_view sim_sv = effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms);
    for (char c : sim_sv) ch = (ch ^ static_cast<unsigned char>(c)) * 16777619U;
    sig ^= (ch | 1U);
  } else if (rs.nav.gui_page == PageId::WEATHER) {
    uint32_t wh = 2166136261U;
    wh = (wh ^ weather_state().rev) * 16777619U;
    wh = (wh ^ static_cast<uint32_t>(rs.nav.sky_weather_subpage + 1)) * 16777619U;
    const std::string_view sim_sv = effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms);
    for (char c : sim_sv) wh = (wh ^ static_cast<unsigned char>(c)) * 16777619U;
    sig ^= (wh | 1U);
  } else if (rs.nav.gui_page == PageId::PINNED) {
    sig ^= (compute_shortcuts_ui_sig() | 1U);
    sig ^= (static_cast<uint32_t>(rs.nav.pinned_menu_page + 1) * 2654435761U);
    sig ^= (static_cast<uint32_t>(rs.nav.pinned_return_page + 2) * 2246822519U);
  } else if (rs.nav.gui_page == PageId::TIME) {
    uint32_t th = 2166136261U;
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    th = (th ^ static_cast<uint32_t>(a_cnt)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(t_cnt)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(rs.nav.world_clock_page + 1)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(rs.nav.timer_page + 1)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(rs.nav.alarm_page + 1)) * 16777619U;
    for (int i = 0; i < a_cnt; ++i) {
      th = (th ^ prefs.alarms[i].hour) * 16777619U;
      th = (th ^ prefs.alarms[i].minute) * 16777619U;
      th = (th ^ (prefs.alarms[i].enabled ? 1U : 0U)) * 16777619U;
      th = (th ^ prefs.alarms[i].recurrence) * 16777619U;
    }
    th = (th ^ static_cast<uint32_t>(rs.nav.alarm_edit_field)) * 16777619U;
    th = (th ^ rs.alarms.snooze_until) * 16777619U;
    th = (th ^ (prefs.show_utc_clock ? 1U : 0U)) * 16777619U;
    for (const char *p = prefs.local_clock_label; *p != '\0'; ++p) th = (th ^ static_cast<unsigned char>(*p)) * 16777619U;
    th = (th ^ 0xFFU) * 16777619U;
    for (const char *p = prefs.world_clocks_spec; *p != '\0'; ++p) th = (th ^ static_cast<unsigned char>(*p)) * 16777619U;
    if (rs.nav.time_subpage == TimeSubpage::CLOCK) {
      for (const char *p = area_ctx_state().local_tz_info.c_str(); *p != '\0'; ++p) {
        th = (th ^ static_cast<unsigned char>(*p)) * 16777619U;
      }
    }
    th = (th ^ rs.stopwatch.elapsed_ms ^ (static_cast<uint32_t>(rs.stopwatch.lap_count) << 24)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(timer_view_slot() + 1)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(rs.timers.duration_sec)) * 16777619U;
    th = (th ^ static_cast<uint32_t>(rs.timers.remaining_sec)) * 16777619U;
    th = (th ^ ((rs.timers.running ? 1U : 0U) | (rs.timers.paused ? 2U : 0U))) * 16777619U;
    for (int i = 0; i < t_cnt; ++i) {
      const auto &ts = rs.timers.slots[i];
      th = (th ^ static_cast<uint32_t>(ts.duration_sec)) * 16777619U;
      th = (th ^ static_cast<uint32_t>(ts.remaining_sec)) * 16777619U;
      th = (th ^ ((ts.running ? 1U : 0U) | (ts.paused ? 2U : 0U))) * 16777619U;
    }
    sig ^= (th | 1U);
  } else if (is_camera_view_active(rs) || rs.nav.gui_page == PageId::HOME_HUB) {
    const auto &hh = home_hub_state();
    const auto &cs = cameras_state();
    uint32_t hh_sig = 2166136261U;
    hh_sig = (hh_sig ^ (hh.catalog_rev ^ hh.live_rev)) * 16777619U;
    hh_sig = (hh_sig ^ (cs.catalog_rev ^ cs.live_rev)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(effective_alarm_caps(hh))) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.alarm_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.thermostat_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.entry_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.broadcast_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.vacuum_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ hh.local_mutation_seq) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.cameras.tab + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.cameras.selected_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.cameras.carousel_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.cameras.grid_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.cameras.quick_reply_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(video_client().state())) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(ctx.camera_snapshot_art.width)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(ctx.camera_snapshot_art.height)) * 16777619U;
    const uint32_t flags =
        (rs.intercom.cam_call_active ? 1U : 0U) |
        (rs.intercom.cam_listen_active ? 2U : 0U) |
        (rs.intercom.cam_intercom_ptt_active ? 4U : 0U) |
        (rs.cameras.landscape_mode ? 8U : 0U) |
        (!rs.intercom.cam_intercom_status.empty() ? 16U : 0U) |
        (rs.cameras.hud_active ? 32U : 0U) |
        (rs.cameras.carousel_paused ? 64U : 0U) |
        (rs.voice.intercom_turn ? 128U : 0U) |
        (rs.voice.vad_active ? 256U : 0U) |
        (static_cast<uint32_t>(prefs.camera_default_view & 3U) << 9) |
        (static_cast<uint32_t>(prefs.camera_carousel_interval & 3U) << 11) |
        (static_cast<uint32_t>(prefs.camera_framing & 1U) << 13) |
        (static_cast<uint32_t>(prefs.camera_stream_mode & 3U) << 14) |
        (static_cast<uint32_t>(prefs.camera_doorbell_popup & 1U) << 16) |
        (rs.intercom.broadcast_dictation_active ? (1U << 17) : 0U) |
        (static_cast<uint32_t>(prefs.camera_hud_timeout & 3U) << 18) |
        (hh.more_open ? (1U << 20) : 0U) |
        (static_cast<uint32_t>(prefs.nav_bar_overflow & 1U) << 21);
    hh_sig = (hh_sig ^ flags) * 16777619U;
    sig ^= (hh_sig | 1U);
  } else if (rs.nav.gui_page == PageId::AREA) {
    const auto &ac = area_ctx_state();
    uint32_t ar_sig = 2166136261U;
    auto hash_ar = [&](std::string_view sv) {
      for (unsigned char c : sv) ar_sig = (ar_sig ^ c) * 16777619U;
      ar_sig = (ar_sig ^ 0xFFU) * 16777619U;
    };
    hash_ar(rs.area.active_area_id);
    hash_ar(rs.area.active_area_name);
    hash_ar(rs.area.domain_filter);
    hash_ar(rs.area.browse_mode);
    hash_ar(area_available_domains_csv());
    ar_sig = (ar_sig ^ static_cast<uint32_t>(ac.area_climates_hash & 0xFFFFFFFFULL)) * 16777619U;
    ar_sig = (ar_sig ^ static_cast<uint32_t>(ac.area_climates_hash >> 32)) * 16777619U;
    for (const auto &cl : home_hub_state().area_climates) {
      hash_ar(cl.entity_id);
      hash_ar(cl.mode);
      ar_sig = (ar_sig ^ static_cast<uint32_t>(cl.target_temp)) * 16777619U;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(std::lround(cl.current_temp * 10.0f))) * 16777619U;
    }
    const int qt = std::isnan(ac.area_temp) ? 0x7FFF : static_cast<int>(std::lround(ac.area_temp * 10.0f));
    const int qh = std::isnan(ac.area_humidity) ? 0x7FFF : static_cast<int>(std::lround(ac.area_humidity * 10.0f));
    ar_sig = (ar_sig ^ static_cast<uint32_t>(qt)) * 16777619U;
    ar_sig = (ar_sig ^ static_cast<uint32_t>(qh)) * 16777619U;
    ar_sig = (ar_sig ^ home_hub_state().local_mutation_seq) * 16777619U;
    const bool on_light_detail =
        (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    const bool is_light_sliders =
        on_light_detail && (rs.area.light_insp_domain == "light");
    ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.area.light_insp_mode + 1)) * 16777619U;
    ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.area.light_insp_active ? 1 : 0)) * 16777619U;
    if (!is_light_sliders) {
      ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.area.light_insp_kelvin)) * 16777619U;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.area.light_insp_bri_pct + 10)) * 16777619U;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(std::lround(rs.area.light_insp_hue_deg * 10.0f))) * 16777619U;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(std::lround(rs.area.light_insp_sat * 100.0f))) * 16777619U;
    }
    hash_ar(rs.area.light_insp_entity_id);
    ar_sig = (ar_sig ^ static_cast<uint32_t>(prefs.nav_bar_overflow & 1U)) * 16777619U;
    ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.area.more_cat_page + 1)) * 16777619U;
    if (!mode_bar_anim().is_animating()) {
      ar_sig = (ar_sig ^ static_cast<uint32_t>(area_cat_dock_page() + 1)) * 16777619U;
    }
    if (is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback)) {
      hash_ar(rs.area.action_feedback);
    }
    if (!on_light_detail) {
      const bool show_areas = (rs.nav.area_subpage == AreaSubpage::PICKER) || (rs.area.browse_mode == "areas");
      const auto ch = show_areas ? latter_rpc::SlotChannel::AREA_LIST : latter_rpc::SlotChannel::AREA_ENTITIES;
      const size_t max_slots =
          show_areas ? DeviceRuntimeState::kListSlotsPerPage : DeviceRuntimeState::kCardSlotsPerPage;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.slot_page_for(ch) + 1)) * 16777619U;
      ar_sig = (ar_sig ^ static_cast<uint32_t>(rs.slot_total_pages_for(ch) + 1)) * 16777619U;
      const BrowseSlotItem *slots = rs.slots_for(ch);
      for (size_t si = 0; si < max_slots; ++si) {
        hash_ar(slots[si].id);
        hash_ar(slots[si].name);
        hash_ar(slots[si].type);
        hash_ar(slots[si].icon);
        hash_ar(slots[si].subtitle);
        ar_sig = (ar_sig ^ static_cast<uint32_t>((slots[si].active ? 1 : 0) | ((slots[si].level + 2) << 1))) *
                 16777619U;
        ar_sig = (ar_sig ^ (slots[si].has_color ? (slots[si].color_rgb | (1U << 24)) : 0U)) * 16777619U;
        ar_sig = (ar_sig ^ static_cast<uint32_t>(slots[si].kelvin)) * 16777619U;
        ar_sig = (ar_sig ^ static_cast<uint32_t>(slots[si].caps)) * 16777619U;
      }
    }
    sig ^= (ar_sig | 1U);
  } else if (rs.nav.gui_page == PageId::TOOLS) {
    uint32_t tl_sig = 2166136261U;
    for (unsigned char c : effective_tools_items_sv(prefs)) tl_sig = (tl_sig ^ c) * 16777619U;
    tl_sig = (tl_sig ^ static_cast<uint32_t>(rs.nav.tools_subpage + 1)) * 16777619U;
    tl_sig = (tl_sig ^ static_cast<uint32_t>(rs.nav.tools_menu_page + 1)) * 16777619U;
    tl_sig = (tl_sig ^ rs.stopwatch.elapsed_ms ^ (static_cast<uint32_t>(rs.stopwatch.lap_count) << 24)) * 16777619U;
    if (rs.nav.tools_subpage == ToolsSubpage::CALCULATOR) {
      tl_sig = (tl_sig ^ calculator_state_sig()) * 16777619U;
    } else if (rs.nav.tools_subpage == ToolsSubpage::DICE) {
      const auto &ds = dice_state();
      tl_sig = (tl_sig ^ static_cast<uint32_t>((ds.val_1 & 0x0F) | ((ds.val_2 & 0x0F) << 4) |
                                               (ds.anim_active ? 0x100 : 0))) * 16777619U;
    } else if (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP) {
      const auto &cs = coin_state();
      tl_sig = (tl_sig ^ static_cast<uint32_t>((cs.side & 0x03) | (cs.anim_active ? 0x04 : 0))) * 16777619U;
    }
    sig ^= (tl_sig | 1U);
  } else if (rs.nav.gui_page == PageId::GAMES) {
    uint32_t gm_sig = 2166136261U;
    for (unsigned char c : effective_games_items_sv(prefs)) gm_sig = (gm_sig ^ c) * 16777619U;
    gm_sig = (gm_sig ^ static_cast<uint32_t>(rs.nav.game_carousel_idx)) * 16777619U;
    gm_sig = (gm_sig ^ active_game_idle_sig()) * 16777619U;
    sig ^= (gm_sig | 1U);
  } else if (rs.nav.gui_page == PageId::CALENDAR) {
    uint32_t cl_sig = 2166136261U;
    cl_sig = (cl_sig ^ calendar_state().rev) * 16777619U;
    cl_sig = (cl_sig ^ calendar_window_store().rev) * 16777619U;
    cl_sig = (cl_sig ^ (is_calendar_window_loading_active(calendar_window_store(), ctx.now_ms) ? 1U : 0U)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.selected_ymd)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.selected_event_idx + 2)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.dictation_field)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_ymd)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_start_min + 2)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_end_min + 2)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_all_day ? 1 : 0)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_time_field)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_cal_idx)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.cal.draft_rrule_idx)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(prefs.calendar_lookahead_days)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(rs.nav.session_calendar_lookahead_days)) * 16777619U;
    cl_sig = (cl_sig ^ static_cast<uint32_t>(prefs.calendar_week_start)) * 16777619U;
    cl_sig = (cl_sig ^ (prefs.is_24h() ? 1U : 0U)) * 16777619U;
    const bool fb_vis = is_feedback_active(ctx.now_ms, rs.cal.feedback_ms, kCalFeedbackDurationMs, rs.cal.feedback_text);
    cl_sig = (cl_sig ^ (fb_vis ? 1U : 0U)) * 16777619U;
    if (fb_vis) {
      for (unsigned char c : rs.cal.feedback_text) cl_sig = (cl_sig ^ c) * 16777619U;
    }
    for (unsigned char c : rs.cal.draft_title) cl_sig = (cl_sig ^ c) * 16777619U;
    for (unsigned char c : rs.cal.draft_location) cl_sig = (cl_sig ^ c) * 16777619U;
    sig ^= (cl_sig | 1U);
  } else if (rs.nav.gui_page == PageId::MUSIC) {
    const auto &ms = media_state();
    const bool is_playing_eff =
        is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
    uint32_t mu_sig = 2166136261U;
    auto hash_sv = [&](std::string_view sv) {
      for (unsigned char c : sv) mu_sig = (mu_sig ^ c) * 16777619U;
      mu_sig = (mu_sig ^ 0xFFU) * 16777619U;
    };
    const uint32_t mu_flags =
        (is_playing_eff ? 1U : 0U) |
        (ms.is_local ? 2U : 0U) |
        (ms.shuffle ? 4U : 0U) |
        (ms.muted ? 8U : 0U) |
        (ms.favorite ? 16U : 0U) |
        (static_cast<uint32_t>(ms.repeat_mode & 0x03U) << 5) |
        (static_cast<uint32_t>(prefs.album_art_style & 0x07U) << 7) |
        (static_cast<uint32_t>(prefs.music_overlay_style & 0x07U) << 10) |
        (static_cast<uint32_t>(prefs.album_sort_order & 0x03U) << 13) |
        (static_cast<uint32_t>(prefs.artist_album_sort_order & 0x03U) << 15) |
        (static_cast<uint32_t>(prefs.podcast_sort_order & 0x03U) << 17) |
        (static_cast<uint32_t>(prefs.music_auto_open & 0x03U) << 19);
    mu_sig = (mu_sig ^ mu_flags) * 16777619U;
    if (!mode_bar_anim().is_animating()) {
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.mode_bar_win_start + 1)) * 16777619U;
    }
    mu_sig = (mu_sig ^ static_cast<uint32_t>(ms.queue_count)) * 16777619U;
    mu_sig = (mu_sig ^ static_cast<uint32_t>(ms.media_caps)) * 16777619U;
    hash_sv(ms.title);
    hash_sv(ms.artist);
    hash_sv(ms.album);
    hash_sv(ctx.track_title.sv());
    hash_sv(ctx.track_artist.sv());
    hash_sv(ctx.track_album.sv());
    hash_sv(ms.active_speaker);
    hash_sv(ms.speaker_name);
    hash_sv(rs.music.active_speaker_name);
    hash_sv(ms.art_url);
    hash_sv(rs.music.loaded_art_url);
    hash_sv(ctx.music_overlay_style_opt.sv());
    hash_sv(ctx.music_auto_open_opt.sv());
    hash_sv(ctx.music_fullscreen_art_opt.sv());
    auto hash_art = [&](ArtImageView art) {
      mu_sig = (mu_sig ^ static_cast<uint32_t>(art.width)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(art.height)) * 16777619U;
      if (art.valid()) {
        const size_t n = static_cast<size_t>(art.width) * static_cast<size_t>(art.height);
        mu_sig = (mu_sig ^ art.data[0]) * 16777619U;
        mu_sig = (mu_sig ^ art.data[n / 2]) * 16777619U;
        mu_sig = (mu_sig ^ art.data[n - 1]) * 16777619U;
      }
    };
    hash_art(ctx.album_art);
    hash_art(ctx.remote_album_art);
    if (music_shows_action_fb &&
        is_feedback_active(ctx.now_ms, rs.music.feedback_timer, kMusicFeedbackDurationMs, rs.music.action_feedback)) {
      hash_sv(rs.music.action_feedback);
    }
    if (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE) {
      const auto &lyr = rs.music.lyrics;
      mu_sig = (mu_sig ^ lyr.rev) * 16777619U;
      mu_sig = (mu_sig ^ (lyr.loading ? 1U : 0U)) * 16777619U;
      mu_sig = (mu_sig ^ (lyr.synced ? 2U : 0U)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(lyr.active_line_idx + 2)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(lyr.scroll_px)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(lyr.target_scroll_px)) * 16777619U;
      mu_sig = (mu_sig ^ (is_deadline_active(ctx.now_ms, lyr.manual_override_until_ms) ? 1U : 0U)) * 16777619U;
    } else if (rs.music.view != MusicView::NOW_PLAYING ||
               rs.music.drilldown != MusicDrilldown::NONE ||
               rs.music.takeover != MusicTakeover::NONE) {
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.drilldown)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.category_page)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.drilldown_artist_page)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.drilldown_album_page)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.info_scroll_px)) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.music.action_sheet_slot + 2)) * 16777619U;
      hash_sv(rs.music.target_speaker_id);
      hash_sv(rs.music.target_speaker_name);
      mu_sig = (mu_sig ^ ((rs.music.target_speaker_grouped ? 1U : 0U) |
                          (rs.music.target_speaker_can_group ? 2U : 0U))) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.slot_page_for(latter_rpc::SlotChannel::MUSIC))) * 16777619U;
      mu_sig = (mu_sig ^ static_cast<uint32_t>(rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC))) * 16777619U;
      const BrowseSlotItem *slots = rs.music_slots();
      for (size_t si = 0; si < DeviceRuntimeState::kSlotsPerPage; ++si) {
        hash_sv(slots[si].name);
        hash_sv(slots[si].id);
        hash_sv(slots[si].type);
        hash_sv(slots[si].queue_item_id);
        mu_sig = (mu_sig ^ static_cast<uint32_t>(slots[si].level + 2)) * 16777619U;
        mu_sig = (mu_sig ^ ((slots[si].active ? 1U : 0U) | (slots[si].is_current ? 2U : 0U))) * 16777619U;
      }
    }
    sig ^= (mu_sig | 1U);
  } else if (rs.nav.gui_page == PageId::SYSTEM) {
    const auto &tg_sys = touch_gesture();
    const bool sys_slider_drag =
        tg_sys.active && (tg_sys.axis_lock == GestureAxisLock::Slider) &&
        (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY ||
         rs.nav.system_menu_mode == SystemMenuMode::AUDIO);
    uint32_t sy_sig = 2166136261U;
    sy_sig = (sy_sig ^ (prefs.bedtime_active ? 1U : 0U)) * 16777619U;
    sy_sig = (sy_sig ^ (prefs.do_not_disturb ? 2U : 0U)) * 16777619U;
    sy_sig = (sy_sig ^ static_cast<uint32_t>(prefs.nav_bar_overflow & 1U)) * 16777619U;
    sy_sig = (sy_sig ^ static_cast<uint32_t>(rs.nav.interface_menu_page + 1)) * 16777619U;
    sy_sig = (sy_sig ^ device_prefs_state().rev) * 16777619U;
    if (!sys_slider_drag) {
      sy_sig = (sy_sig ^ prefs.prefs_seq) * 16777619U;
    }
    if (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY) {
      const auto &ac_sys = area_ctx_state();
      const auto bri = resolve_active_brightness_target(
          prefs, weather_state().sun_state, ctx.now.is_valid(),
          ctx.now.is_valid() ? ctx.now.hour : 12,
          ac_sys.area_ambient_pct, rs.nav.ambient_bri_override_pct);
      sy_sig = (sy_sig ^ static_cast<uint32_t>(ac_sys.area_ambient_pct + 2)) * 16777619U;
      if (!sys_slider_drag) {
        sy_sig = (sy_sig ^ static_cast<uint32_t>(rs.nav.ambient_bri_override_pct + 2)) * 16777619U;
        sy_sig = (sy_sig ^ static_cast<uint32_t>(bri.pct)) * 16777619U;
      }
      sy_sig = (sy_sig ^ static_cast<uint32_t>(bri.kind)) * 16777619U;
    } else if (rs.nav.system_menu_mode == SystemMenuMode::SYSTEM_INFO) {
      const int rssi_i = std::isnan(ctx.wifi_rssi) ? 0 : static_cast<int>(std::round(ctx.wifi_rssi));
      const int mv_c = std::isnan(rs.hw_batt_voltage) ? 0 : static_cast<int>(std::round(rs.hw_batt_voltage * 100.0f));
      const int imu_t = std::isnan(rs.hw_imu_temp) ? 0 : static_cast<int>(std::round(rs.hw_imu_temp * 10.0f));
      sy_sig = (sy_sig ^ static_cast<uint32_t>((ctx.free_heap_kb << 16) ^ (rssi_i & 0xFFFF))) * 16777619U;
      sy_sig = (sy_sig ^ static_cast<uint32_t>((mv_c & 0xFFFF) ^ ((imu_t & 0xFFF) << 16) ^
                                               (static_cast<int>(ctx.ip_addr.size() & 0x0FU) << 28))) * 16777619U;
    }
    sig ^= (sy_sig | 1U);
  } else if (rs.nav.gui_page == PageId::REMOTE) {
    const auto &rem = remote_state();
    const auto &tg = touch_gesture();
    uint32_t rm_sig = 2166136261U;
    auto hash_rm_sv = [&](std::string_view sv) {
      for (unsigned char c : sv) rm_sig = (rm_sig ^ c) * 16777619U;
      rm_sig = (rm_sig ^ 0xFFU) * 16777619U;
    };
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.nav.remote_subpage)) * 16777619U;
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.active_slot)) * 16777619U;
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.control_page)) * 16777619U;
    if (!mode_bar_anim().is_animating()) {
      rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.mode_bar_win_start)) * 16777619U;
    }
    rm_sig = (rm_sig ^ (rem.catalog_rev ^ rem.live_rev) ^ static_cast<uint32_t>(rem.configured_count)) * 16777619U;
    const int rem_vol_sig_src = ((rs.remote.vol_caps & kRemVolHalfStep) != 0U)
                                    ? remote_target_vol_half_pct()
                                    : remote_target_vol_pct();
    const uint32_t vol_sig_val = (rs.nav.remote_subpage == RemoteSubpage::VOLUME)
                                     ? ((remote_target_vol_pct() >= 0) ? 1U : 0U)
                                     : static_cast<uint32_t>(rem_vol_sig_src);
    rm_sig = (rm_sig ^ vol_sig_val) * 16777619U;
    rm_sig = (rm_sig ^ (rs.remote.vol_muted ? 1U : 0U)) * 16777619U;
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.vol_caps)) * 16777619U;
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.remote_caps)) * 16777619U;
    rm_sig = (rm_sig ^ (rs.remote.dictation_active ? 1U : 0U)) * 16777619U;
    if (rs.nav.remote_subpage == RemoteSubpage::DEVICES || rs.remote.dictation_active) {
      rm_sig = (rm_sig ^ static_cast<uint32_t>(tg.pressed_wid)) * 16777619U;
      rm_sig = (rm_sig ^ static_cast<uint32_t>(tg.long_press_wid)) * 16777619U;
      const bool fb_vis = !rs.remote.action_feedback.empty() &&
                          (rs.remote.dictation_active ||
                           is_feedback_active(ctx.now_ms, rs.remote.feedback_timer, kRemoteFeedbackDurationMs, rs.remote.action_feedback));
      rm_sig = (rm_sig ^ (fb_vis ? 1U : 0U)) * 16777619U;
      if (fb_vis) hash_rm_sv(rs.remote.action_feedback);
    }
    hash_rm_sv(rs.remote.vol_target_name);
    rm_sig = (rm_sig ^ static_cast<uint32_t>(rs.remote.slots.size())) * 16777619U;
    for (const auto &slot : rs.remote.slots) {
      hash_rm_sv(slot.entity_id);
      hash_rm_sv(slot.name);
      rm_sig = (rm_sig ^ (slot.is_on ? 1U : 0U)) * 16777619U;
    }
    sig ^= (rm_sig | 1U);
  }
  return sig;
}

bool compute_live_sec_active(const UiFrameContext &ctx) {
  const auto &rs = ctx.state();
  static int s_last_qa_vol_pct = -1;
  static int s_last_qa_bri_pct = -1;
  static int s_last_light_kelvin = -1;
  static int s_last_light_bri_pct = -1;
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
  static uint32_t s_last_music_np_pos_sec = 0xFFFFFFFFU;
  static int s_last_music_np_dur_sec = -1;
  static int s_last_music_audio_vol_pct = -1;
  static int s_last_remote_vol_pct = -1;
  static bool s_has_remote_vol_pct = false;
  static bool s_last_remote_fb_vis = false;
  static bool s_last_cal_fb_vis = false;
  static bool s_last_cal_loading = false;
  static uint32_t s_last_home_live_sec_sig = 0xFFFFFFFFU;
  if (rs.nav.display_power_state != 0) {
    s_last_light_kelvin = -1;
    s_last_light_bri_pct = -1;
    s_last_music_np_pos_sec = 0xFFFFFFFFU;
    s_last_music_np_dur_sec = -1;
    s_last_music_audio_vol_pct = -1;
    s_last_remote_vol_pct = -1;
    s_has_remote_vol_pct = false;
    s_last_remote_fb_vis = false;
    s_last_cal_fb_vis = false;
    s_last_cal_loading = false;
    s_last_home_live_sec_sig = 0xFFFFFFFFU;
    return false;
  }
  if (rs.nav.gui_page != PageId::CALENDAR) {
    s_last_cal_fb_vis = false;
    s_last_cal_loading = false;
  }
  if (rs.nav.gui_page != PageId::REMOTE) {
    s_last_remote_vol_pct = -1;
    s_has_remote_vol_pct = false;
    s_last_remote_fb_vis = false;
  } else {
    if (rs.nav.remote_subpage != RemoteSubpage::VOLUME) {
      s_last_remote_vol_pct = -1;
      s_has_remote_vol_pct = false;
    }
    if (rs.nav.remote_subpage != RemoteSubpage::DPAD) {
      s_last_remote_fb_vis = false;
    }
  }
  const bool on_light_sliders =
      (rs.nav.gui_page == PageId::AREA &&
       rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL &&
       rs.area.light_insp_domain == "light" &&
       rs.area.light_insp_mode == 1);
  if (!on_light_sliders) {
    s_last_light_kelvin = -1;
    s_last_light_bri_pct = -1;
  }
  if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != HomeSubpage::MAIN) {
    s_last_home_live_sec_sig = 0xFFFFFFFFU;
  }
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.view != MusicView::NOW_PLAYING ||
      rs.music.drilldown != MusicDrilldown::NONE ||
      rs.music.takeover != MusicTakeover::NONE) {
    s_last_music_np_pos_sec = 0xFFFFFFFFU;
    s_last_music_np_dur_sec = -1;
  }
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.takeover != MusicTakeover::VOLUME) {
    s_last_music_audio_vol_pct = -1;
  }
  if (rs.nav.gui_page == PageId::CLOCK) return ctx.prefs().show_clock_seconds;
  if (rs.nav.gui_page == PageId::TIME) {
    if (rs.nav.time_subpage == TimeSubpage::CLOCK) return true;
    if (rs.nav.time_subpage == TimeSubpage::ALARMS) {
      const uint32_t now_ep = ctx.now.is_valid()
                                  ? static_cast<uint32_t>(ctx.now.timestamp)
                                  : (ctx.now_ms / 1000U);
      return rs.alarms.snooze_until > now_ep &&
             (rs.alarms.snooze_until - now_ep) <= 86400U;
    }
    if (rs.nav.time_subpage == TimeSubpage::TIMERS) {
      if (rs.timers.running) return true;
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      for (int i = 0; i < t_cnt; ++i) {
        if (rs.timers.slots[i].running) return true;
      }
      return false;
    }
    if (rs.nav.time_subpage == TimeSubpage::STOPWATCH) return rs.stopwatch.running;
    return false;
  }
  if (rs.nav.gui_page == PageId::HOME) {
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
      s_last_home_live_sec_sig = 0xFFFFFFFFU;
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
      const uint32_t sw_el_ms = static_cast<uint32_t>(ctx.now_ms - rs.stopwatch.start_time_ms);
      mix_u32(0x40U);
      mix_u32(sw_el_ms / 1000U);
    }
    if (cur_sig == 0xFFFFFFFFU) cur_sig = 0xFFFFFFFEU;
    if (cur_sig != s_last_home_live_sec_sig) {
      s_last_home_live_sec_sig = cur_sig;
      int act_y0 = 0, act_y1 = 0;
      if (home_activity_band(act_y0, act_y1)) {
        mark_dirty_band(act_y0, act_y1);
      }
    }
    return false;
  }
  if (rs.nav.gui_page == PageId::MUSIC) {
    const auto &ms = media_state();
    const auto &prefs = ctx.prefs();
    const bool is_playing_eff = is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
    if (rs.music.takeover == MusicTakeover::VOLUME) {
      if (rs.music.takeover_interacted_ms > 0U &&
          (ctx.now_ms - rs.music.takeover_interacted_ms) >= 4800U) {
        return true;
      }
      const int cur_vol =
          ms.is_local
              ? (std::clamp(ctx.spk_vol_pct, 0, 100) * 2)
              : (((ms.media_caps & kMediaCapVolumeHalfStep) != 0U)
                     ? std::clamp(rs.music.remote_vol_half_pct, 0, 200)
                     : (std::clamp(rs.music.remote_vol_pct, 0, 100) * 2));
      const int cur_sub = compute_active_subpage_id(rs);
      if (dirty_band().last_page != PageId::MUSIC || dirty_band().last_subpage != cur_sub ||
          s_last_music_audio_vol_pct < 0) {
        s_last_music_audio_vol_pct = cur_vol;
        return false;
      }
      if (cur_vol != s_last_music_audio_vol_pct) {
        s_last_music_audio_vol_pct = cur_vol;
        const bool dock_or_scroll =
            rs.nav.menu_scroll_active ||
            any_dock_anim_active(PageId::MUSIC, 0, ctx.now_ms) ||
            any_vert_bounce_active(PageId::MUSIC, ctx.now_ms);
        if (dock_or_scroll) return true;
        int vy0 = 0, vy1 = SCREEN_H - 1;
        music_volume_dirty_band(vy0, vy1);
        mark_dirty_band(vy0, vy1);
      }
      return false;
    }
    if (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE) {
      return is_music_lyrics_anim_active(ctx.now_ms, ctx.local_media_playing);
    }
    if (rs.music.view == MusicView::NOW_PLAYING && rs.music.drilldown == MusicDrilldown::NONE) {
      if (rs.music.takeover == MusicTakeover::SCRUB) {
        if (rs.music.takeover_interacted_ms > 0U &&
            (ctx.now_ms - rs.music.takeover_interacted_ms) >= 4800U) {
          return true;
        }
        if (is_playing_eff) {
          const uint32_t cur_pos_sec = ms.interpolated_position_ms(ctx.now_ms) / 1000U;
          if (cur_pos_sec != s_last_music_np_pos_sec) {
            s_last_music_np_pos_sec = cur_pos_sec;
            const auto sg = compute_music_scrub_geom(
                SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
                LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
            mark_dirty_band(std::max(0, sg.hdr_time_y - dp_px(16)),
                            std::min(SCREEN_H - 1, sg.slider_y0 + sg.slider_h + dp_px(6)));
          }
        }
        return false;
      }
      if (rs.music.takeover != MusicTakeover::NONE) {
        return false;
      }
      const UiStrView ov_opt = ctx.music_overlay_style_opt.empty()
                                   ? UiStrView(pref_music_overlay_style_cstr(prefs))
                                   : ctx.music_overlay_style_opt;
      const bool always_vis = (ov_opt == "Always Visible");
      const bool show_controls = always_vis || rs.music.hud_active;
      const bool show_metadata = always_vis || (ov_opt == "Art + Metadata") || rs.music.hud_active;
      if (!show_metadata && !show_controls) {
        s_last_music_np_pos_sec = 0xFFFFFFFFU;
        s_last_music_np_dur_sec = -1;
        return false;
      }
      const uint32_t cur_pos_sec = ms.interpolated_position_ms(ctx.now_ms) / 1000U;
      const int cur_dur_sec = (ms.duration > 0.0f && !std::isnan(ms.duration))
                                  ? static_cast<int>(ms.duration + 0.5f)
                                  : 0;
      const int cur_sub = compute_active_subpage_id(rs);
      if (dirty_band().last_page != PageId::MUSIC || dirty_band().last_subpage != cur_sub ||
          s_last_music_np_pos_sec == 0xFFFFFFFFU) {
        s_last_music_np_pos_sec = cur_pos_sec;
        s_last_music_np_dur_sec = cur_dur_sec;
        return false;
      }
      if (cur_pos_sec != s_last_music_np_pos_sec || cur_dur_sec != s_last_music_np_dur_sec) {
        s_last_music_np_pos_sec = cur_pos_sec;
        s_last_music_np_dur_sec = cur_dur_sec;
        const bool dock_or_scroll =
            rs.nav.menu_scroll_active ||
            any_dock_anim_active(PageId::MUSIC, 0, ctx.now_ms) ||
            any_vert_bounce_active(PageId::MUSIC, ctx.now_ms);
        if (dock_or_scroll) return true;
        mark_dirty_band(music_metadata_band_y0(), music_metadata_band_y1());
      }
      return false;
    }
    return false;
  }
  if (on_light_sliders) {
    const int cur_k = std::clamp(rs.area.light_insp_kelvin, kLightKelvinMin, kLightKelvinMax);
    const int cur_b = std::clamp(rs.area.light_insp_bri_pct, 0, 100);
    const int cur_sub = compute_active_subpage_id(rs);
    if (dirty_band().last_page != PageId::AREA || dirty_band().last_subpage != cur_sub ||
        s_last_light_kelvin < 0 || s_last_light_bri_pct < 0) {
      s_last_light_kelvin = cur_k;
      s_last_light_bri_pct = cur_b;
      return false;
    }
    if (cur_k != s_last_light_kelvin) {
      s_last_light_kelvin = cur_k;
      int ly0 = 0, ly1 = SCREEN_H - 1;
      light_detail_slider_dirty_band(ly0, ly1);
      mark_dirty_band(ly0, ly1);
    }
    if (cur_b != s_last_light_bri_pct) {
      s_last_light_bri_pct = cur_b;
      int ly0 = 0, ly1 = SCREEN_H - 1;
      light_detail_slider_dirty_band(ly0, ly1);
      mark_dirty_band(ly0, ly1);
    }
    return false;
  }
  if (rs.nav.gui_page == PageId::SYSTEM &&
      rs.nav.system_menu_mode == SystemMenuMode::UPDATE &&
      rs.nav.update_check_state != static_cast<int>(UpdateCheckState::Idle)) {
    return true;
  }
  if (is_camera_view_active(rs)) {
    return rs.voice.intercom_turn ||
           (rs.cameras.tab == CamerasTab::CAROUSEL && !rs.cameras.carousel_paused);
  }
  if (rs.nav.gui_page == PageId::HOME_HUB) {
    const auto &hub = home_hub_state();
    const auto *active_al = hub.active_alarm();
    const std::string_view hub_al_state =
        (active_al != nullptr) ? std::string_view(active_al->state) : std::string_view{};
    if (home_hub_tab() == HomeHubTab::ALARM &&
        (rs.area.alarm_state == "arming" || rs.area.alarm_state == "pending" ||
         rs.area.alarm_state == "triggered" || hub_al_state == "arming" ||
         hub_al_state == "pending" || hub_al_state == "triggered")) {
      return true;
    }
    if (home_hub_tab() == HomeHubTab::INTERCOM &&
        rs.intercom.broadcast_dictation_active) {
      return true;
    }
  }
  if (rs.nav.gui_page == PageId::CALENDAR) {
    if (cal_dictation_active(rs)) return true;
    const int cur_sub = compute_active_subpage_id(rs);
    const bool fb_vis = is_feedback_active(ctx.now_ms, rs.cal.feedback_ms, kCalFeedbackDurationMs, rs.cal.feedback_text);
    const bool loading_vis = is_calendar_window_loading_active(calendar_window_store(), ctx.now_ms);
    if (dirty_band().last_page != PageId::CALENDAR || dirty_band().last_subpage != cur_sub) {
      s_last_cal_fb_vis = fb_vis;
      s_last_cal_loading = loading_vis;
    } else {
      if (fb_vis != s_last_cal_fb_vis) {
        s_last_cal_fb_vis = fb_vis;
        if (!fb_vis) mark_dirty_full();
      }
      if (loading_vis != s_last_cal_loading) {
        s_last_cal_loading = loading_vis;
        if (!loading_vis) mark_dirty_full();
      }
    }
    return false;
  }
  if (rs.nav.gui_page == PageId::REMOTE) {
    if (rs.remote.dictation_active) return true;
    const int cur_sub = compute_active_subpage_id(rs);
    if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      const bool fb_vis = !rs.remote.action_feedback.empty() &&
                          (rs.remote.dictation_active ||
                           is_feedback_active(ctx.now_ms, rs.remote.feedback_timer, kRemoteFeedbackDurationMs, rs.remote.action_feedback));
      if (dirty_band().last_page != PageId::REMOTE || dirty_band().last_subpage != cur_sub) {
        s_last_remote_fb_vis = fb_vis;
      } else if (fb_vis != s_last_remote_fb_vis) {
        s_last_remote_fb_vis = fb_vis;
        if (!fb_vis) {
          int fy0 = 0, fy1 = SCREEN_H - 1;
          remote_dpad_feedback_dirty_band(fy0, fy1);
          mark_dirty_band(fy0, fy1);
        }
      }
      return false;
    }
    if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
      const int cur_vol = ((remote_vol_caps() & kRemVolHalfStep) != 0U)
                              ? std::clamp(remote_target_vol_half_pct(), -1, 200)
                              : ((remote_target_vol_pct() >= 0)
                                     ? (std::clamp(remote_target_vol_pct(), 0, 100) * 2)
                                     : -1);
      if (dirty_band().last_page != PageId::REMOTE || dirty_band().last_subpage != cur_sub ||
          !s_has_remote_vol_pct) {
        s_last_remote_vol_pct = cur_vol;
        s_has_remote_vol_pct = true;
        return false;
      }
      if (cur_vol != s_last_remote_vol_pct) {
        s_last_remote_vol_pct = cur_vol;
        const bool dock_or_scroll =
            rs.nav.menu_scroll_active ||
            any_dock_anim_active(PageId::REMOTE, 0, ctx.now_ms) ||
            any_vert_bounce_active(PageId::REMOTE, ctx.now_ms);
        if (dock_or_scroll) return true;
        int vy0 = 0, vy1 = SCREEN_H - 1;
        remote_volume_dirty_band(vy0, vy1);
        mark_dirty_band(vy0, vy1);
      }
      return false;
    }
    return false;
  }
  if (rs.nav.gui_page == PageId::TOOLS) {
    const int ts = rs.nav.tools_subpage;
    return (ts == ToolsSubpage::STOPWATCH ||
            ts == ToolsSubpage::DICE || ts == ToolsSubpage::LEVEL ||
            ts == ToolsSubpage::COIN_FLIP);
  }
  return false;
}


namespace {

bool is_music_lyrics_sync_imminent(uint32_t now_ms, bool local_media_playing) {
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.view != MusicView::LYRICS ||
      rs.music.drilldown != MusicDrilldown::NONE) {
    return false;
  }
  const auto &lyr = rs.music.lyrics;
  if (!lyr.synced || lyr.lines.empty() || is_deadline_active(now_ms, lyr.manual_override_until_ms)) return false;
  const auto &ms = media_state();
  if (!is_music_playing_effective(!ms.is_local, local_media_playing, ms.state, now_ms)) return false;
  const uint32_t pos_ms = ms.interpolated_position_ms(now_ms);
  return lyr.find_active_line(pos_ms + 280U) != lyr.active_line_idx;
}

}  // namespace

FrameCadenceController &frame_cadence() {
  static FrameCadenceController s_ctrl{};
  return s_ctrl;
}

void FrameCadenceController::reset() {
  prev_audio_game_ = 0;
  last_va_anim_ms_ = 0U;
  prev_tts_active_ = false;
  prev_pause_exp_pending_20ms_ = false;
  last_cond_eval_ms_ = 0U;
  last_sky_enabled_ = false;
  cached_has_motion_ = false;
  cached_has_fast_motion_ = false;
  cached_sky_is_fog_ = false;
  idle_anim_ticks_ = 0U;
  prev_home_slot_ = 0U;
  prev_pause_exp_pending_250ms_ = false;
  prev_music_playing_250ms_ = false;
  prev_disp_pwr_ = -1;
  prev_fw_ver_.clear();
}

Cadence20msActions FrameCadenceController::evaluate_20ms(const Cadence20msInputs &in) {
  Cadence20msActions out{};
  const uint32_t interactive_gap = interactive_gap_for(in.is_chip_p4, in.mww_running);
  const bool page_occluded = in.va_visible || in.overlay_occludes_page;

  // 1. Tools Suite (Stopwatch, Dice, Bubble Level, Coin Flip) & Time App Digital Stopwatch
  if (in.panel_on && in.display_power_state == 0 && !page_occluded &&
      ((in.gui_page == PageId::TOOLS && in.tools_anim_active) ||
       (in.gui_page == PageId::TIME && in.time_anim_active))) {
    out.anim_driving_disp = true;
    if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= interactive_gap)) {
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 1b. Standalone Clock Face smooth mechanical second-hand sweep & Live Weather (power-aware)
  if (in.panel_on && in.display_power_state == 0 && in.gui_page == PageId::CLOCK &&
      in.clock_smooth_sweep && !page_occluded) {
    out.anim_driving_disp = true;
    if (!in.weather_step_pending &&
        ambient_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                           in.render_in_flight, in.is_chip_p4, in.speaker_audio_busy,
                           in.va_visible, in.ringing_or_critical,
                           !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running,
                           in.is_dsi_panel)) {
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 2. Games audio & physics loop
  const int cur_audio_game = (in.gui_page == PageId::GAMES) ? in.active_game : 0;
  if (cur_audio_game != prev_audio_game_) {
    prev_audio_game_ = cur_audio_game;
    if (cur_audio_game > 0 && in.game_sfx_enabled) {
      out.enable_game_audio_path = true;
    }
  }
  if (cur_audio_game > 0 && in.pending_game_sfx > 0) {
    out.clear_pending_game_sfx = true;
    if (in.game_sfx_enabled) {
      out.play_game_sfx_id = in.pending_game_sfx;
    }
  }
  if (in.panel_on && in.display_power_state == 0 && cur_audio_game > 0 && !page_occluded) {
    if (game_uses_imu_tilt(cur_audio_game) && in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    if (in.game_anim_active) {
      out.anim_driving_disp = true;
      if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= interactive_gap)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }

  // 3. Dock slide (localized band), menu scroll, Find My radar, and ringing/critical alert pulse
  const bool page_slide_active = !page_occluded && (in.interactive_slide || in.dock_anim_active);
  const bool urgent_alert_pulse = !in.va_visible && in.ringing_or_critical;
  if (in.panel_on && in.display_power_state == 0 && (page_slide_active || urgent_alert_pulse)) {
    out.anim_driving_disp = true;
    const uint32_t gap =
        (page_slide_active || in.find_my_active) ? interactive_gap : 120U;
    if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= gap)) {
      out.record_ambient_ms = true;
      if (in.dock_anim_active && !page_occluded && !in.interactive_slide && !in.ringing_or_critical &&
          in.dock_y1 > in.dock_y0) {
        out.band_y0 = in.dock_y0;
        out.band_y1 = in.dock_y1;
        out.schedule_anim_band = true;
      } else {
        out.schedule_anim_full = true;
      }
    }
  }

  // 4. Audio-aware Voice Assistant loop (reserves 1 quiet tick on TTS start so DAC unmutes cleanly)
  if (in.va_visible) {
    out.anim_driving_disp = true;
    if (in.tts_received != prev_tts_active_) {
      prev_tts_active_ = in.tts_received;
      last_va_anim_ms_ = in.now_ms;
      out.va_transition_holdoff = true;
      out.sync_disp_poller = true;
      out.sync_disp_poller_val = true;
      idle_anim_ticks_ = 0U;
      return out;
    }
    const uint32_t va_min_gap = FrameCadenceController::va_frame_gap_for(
        in.is_chip_p4, in.tts_received || in.tts_audio_active);
    if (!in.render_in_flight && (in.now_ms - last_va_anim_ms_ >= va_min_gap)) {
      last_va_anim_ms_ = in.now_ms;
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 5. Home paused-music expiry & Atmospheric Motion Wallpaper (Home & Sky/Weather)
  const bool on_home_main = (in.gui_page == PageId::HOME && in.home_subpage == HomeSubpage::MAIN);
  const bool pause_exp_imminent = (in.pause_exp_due_ms > 0U && in.pause_exp_due_ms <= 120U);
  const bool pause_exp_crossed =
      (on_home_main && prev_pause_exp_pending_20ms_ && in.pause_exp_due_ms == 0U);
  prev_pause_exp_pending_20ms_ = (on_home_main && in.pause_exp_due_ms > 0U);

  if (in.panel_on && in.display_power_state == 0 && !page_occluded &&
      ((in.pause_exp_due_ms > 0U && in.pause_exp_due_ms <= 25U) || pause_exp_crossed)) {
    if (in.has_act_band) {
      out.band_y0 = in.act_y0;
      out.band_y1 = in.act_y1;
      if (in.pause_exp_due_ms > 0U) {
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = in.pause_exp_due_ms;
      } else {
        out.schedule_band_now = true;
      }
    } else if (pause_exp_crossed) {
      out.schedule_disp_now = true;
    }
  }

  const bool home_card_rotate_window =
      (on_home_main && in.home_rotate_due_ms > 0U &&
       (in.home_rotate_due_ms <= 120U ||
        (in.rotate_period_ms > 0U && (in.now_ms % in.rotate_period_ms) <= 220U)));
  const bool ui_overlay_animating =
      in.greet_fading || in.act_sliding || in.act_fade_settle || home_card_rotate_window ||
      pause_exp_imminent || pause_exp_crossed;
  const bool home_weather_active = on_home_main && (in.sky_enabled || ui_overlay_animating);
  const bool app_weather_active = (in.gui_page == PageId::WEATHER && in.sky_enabled);

  if (in.panel_on && in.display_power_state == 0 &&
      (home_weather_active || app_weather_active) && !page_occluded) {
    if (in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    const bool touch_busy = in.touch_active || in.menu_scroll_active || in.dock_anim_active;
    if (!touch_busy && (in.sim_just_changed || ui_overlay_animating || in.sky_stepping)) {
      out.anim_driving_disp = true;
      if (in.greet_fading || in.act_sliding || in.act_fade_settle) {
        if (!in.greet_fading && !in.sky_stepping && in.has_act_band) {
          out.band_y0 = in.act_y0;
          out.band_y1 = in.act_y1;
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      } else if (in.sim_just_changed ||
                 (!in.weather_step_pending &&
                  ambient_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                                     in.render_in_flight, in.is_chip_p4, in.speaker_audio_busy,
                                     in.va_visible, in.ringing_or_critical,
                                     !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running,
                                     in.is_dsi_panel) &&
                  (in.sky_fast_motion || !in.sky_stepping ||
                   (in.now_ms - in.last_ambient_ms >= kCalmSkyFrameGapMs)))) {
        out.record_ambient_ms = true;
        if (on_home_main && !in.sim_just_changed && in.sky_stepping && !in.sky_fast_motion && in.dock_y0 > 1) {
          calm_home_sky_band(
              in.dock_y0, in.act_y0,
              in.has_act_band && !in.act_sliding && !in.act_fade_settle,
              in.sky_is_fog, SCREEN_H,
              out.band_y0, out.band_y1);
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      }
    }
  }

  // 6. Live MJPEG video streaming: keep 20 ms anim poller alive (Cameras App, Doorbell popup, or Camera View screensaver)
  if (in.panel_on && (in.display_power_state == 0 || in.display_power_state == 1) && in.video_stream_active) {
    out.anim_driving_disp = true;
  }

  if (in.display_power_state == 0 || in.va_visible ||
      (in.display_power_state == 1 && in.video_stream_active)) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = out.anim_driving_disp;
  }

  const bool keep_anim_warm =
      out.anim_driving_disp || in.va_running || in.tts_received ||
      (in.display_power_state == 0 && in.touch_active);
  if (keep_anim_warm) {
    idle_anim_ticks_ = 0U;
  } else if (++idle_anim_ticks_ >= 2U) {
    idle_anim_ticks_ = 0U;
    out.stop_anim_poller = true;
  }
  return out;
}

Cadence250msActions FrameCadenceController::evaluate_250ms(const Cadence250msInputs &in) {
  Cadence250msActions out{};
  if (in.display_power_state == 0 && !in.is_hibernating) {
    const uint32_t period = (in.rotate_period_ms > 0U) ? in.rotate_period_ms : 8000U;
    const uint32_t cur_home_slot = in.now_ms / period;
    const bool on_home_main = (in.gui_page == PageId::HOME && in.home_subpage == HomeSubpage::MAIN);
    const bool home_slot_rotated = (on_home_main && cur_home_slot != prev_home_slot_);
    const bool deck_rotates = (in.activity_mask != 0U) && (in.home_rotate_due_ms > 0U);
    const bool home_rotate_imminent =
        !in.overlay_occludes_page && on_home_main && deck_rotates && (in.home_rotate_due_ms <= 300U);
    prev_home_slot_ = cur_home_slot;
    if (home_rotate_imminent) {
      out.ensure_anim_poller = true;
    }
    if (!in.overlay_occludes_page && home_slot_rotated && deck_rotates) {
      out.ensure_anim_poller = true;
      if (in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    const uint32_t pause_exp_due = on_home_main ? in.pause_exp_due_ms : 0U;
    const bool pause_exp_imminent =
        !in.overlay_occludes_page && (pause_exp_due > 0U && pause_exp_due <= 350U);
    const bool pause_exp_crossed =
        (on_home_main && prev_pause_exp_pending_250ms_ && pause_exp_due == 0U);
    prev_pause_exp_pending_250ms_ = on_home_main && (pause_exp_due > 0U);

    if (pause_exp_imminent) {
      out.ensure_anim_poller = true;
      if ((in.home_rotate_due_ms == 0U || pause_exp_due < in.home_rotate_due_ms) && in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = pause_exp_due;
      }
    } else if (!in.overlay_occludes_page && pause_exp_crossed) {
      out.ensure_anim_poller = true;
      if (in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    if (!in.overlay_occludes_page &&
        (in.sky_canvas_active ||
         (in.gui_page == PageId::GAMES && game_uses_imu_tilt(in.active_game))) &&
        in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }

    if (!in.anim_poller_running) {
      const bool page_anim_wake =
          !in.overlay_occludes_page &&
          ((in.gui_page == PageId::GAMES && in.active_game > 0 && in.game_anim_due) ||
           in.tool_anim_due || in.time_anim_due || in.clock_sweep_due ||
           in.greet_fade_due || home_rotate_imminent || in.sky_motion_due ||
           pause_exp_imminent || pause_exp_crossed ||
           in.home_overlay_motion_due || in.nav_scroll_or_sim_dirty);
      const bool need_anim_wake =
          in.va_busy || in.alert_or_critical_busy || in.video_stream_active || page_anim_wake;
      if (need_anim_wake) {
        out.ensure_anim_poller = true;
      }
    }
  } else if ((in.va_busy || (in.display_power_state == 1 && in.video_stream_active)) &&
             !in.anim_poller_running) {
    out.ensure_anim_poller = true;
  }

  if (in.display_power_state != prev_disp_pwr_) {
    const int prev_pwr = prev_disp_pwr_;
    prev_disp_pwr_ = in.display_power_state;
    if (prev_pwr != 0 && prev_disp_pwr_ == 0 && in.pending_wallpaper_fetch) {
      out.fetch_wallpaper = true;
    }
  }

  if (in.gui_page == PageId::SYSTEM &&
      (in.system_menu_mode == SystemMenuMode::UPDATE || in.system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) &&
      in.display_power_state == 0 && !in.is_hibernating) {
    if (in.latest_fw_version != prev_fw_ver_) {
      prev_fw_ver_.assign(in.latest_fw_version.data(), in.latest_fw_version.size());
      out.fw_version_changed = true;
    }
  }
  return out;
}

CadenceScreensaverActions FrameCadenceController::evaluate_screensaver_20ms(
    const CadenceScreensaverInputs &in) const {
  CadenceScreensaverActions out{};
  bool driving = false;
  if (in.display_power_state == 1 && !in.va_visible && !in.wake_word_verifying && !in.is_hibernating) {
    const bool is_clock_ss = (in.screensaver_style == "Clock Face");
    if (!in.screensaver_style.empty() &&
        in.screensaver_style != "Photo Frame" &&
        in.screensaver_style != "Camera View" &&
        (!is_clock_ss || in.clock_face_anim)) {
      driving = true;
      if (!in.weather_step_pending &&
          screensaver_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                                 in.render_in_flight, in.is_chip_p4, in.usb_or_stationary,
                                 in.speaker_audio_busy, in.va_visible, in.alert_ringing,
                                 !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }
  if (in.display_power_state == 1 && !in.va_visible) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = driving;
  }
  return out;
}

MusicHudAutoFadeResult step_music_hud_auto_fade(
    MusicRuntimeState &m,
    uint32_t now_ms,
    std::string_view music_overlay_style_opt,
    bool touch_active,
    bool is_playing) noexcept {
  if (touch_active) return {};
  if (m.takeover == MusicTakeover::VOLUME) {
    if (m.takeover_interacted_ms > 0U) {
      const uint32_t idle_ms = (now_ms >= m.takeover_interacted_ms)
                                   ? (now_ms - m.takeover_interacted_ms)
                                   : 0U;
      if (idle_ms >= 5000U) {
        m.takeover = MusicTakeover::NONE;
        m.hud_active = true;
        m.hud_timer = now_ms;
        return {true, false};
      }
    }
    return {};
  }
  if (m.drilldown != MusicDrilldown::NONE ||
      m.takeover != MusicTakeover::NONE ||
      !m.hud_active) {
    return {};
  }
  const uint32_t hud_last_ms = m.hud_timer;
  const uint32_t elapsed_ms = (now_ms >= hud_last_ms) ? (now_ms - hud_last_ms) : 0U;
  const bool always_vis = (music_overlay_style_opt == "Always Visible");

  if (m.view == MusicView::NOW_PLAYING) {
    if (!always_vis && is_playing && elapsed_ms >= 6000U) {
      m.hud_active = false;
      return {true, false};
    }
    return {};
  }

  if (m.view == MusicView::LYRICS) {
    if (is_playing && elapsed_ms >= 6000U) {
      m.hud_active = false;
      return {true, false};
    }
    return {};
  }

  const uint32_t timeout_ms = 10000U;
  if (elapsed_ms >= timeout_ms) {
    m.drilldown = MusicDrilldown::NONE;
    m.mode_bar_win_start = 0;
    if (m.return_to_lyrics) {
      m.view = MusicView::LYRICS;
      m.return_to_lyrics = false;
      m.hud_active = !is_playing;
      m.hud_timer = m.hud_active ? now_ms : 0U;
    } else {
      m.view = MusicView::NOW_PLAYING;
      m.hud_active = always_vis || !is_playing;
      m.hud_timer = m.hud_active ? now_ms : 0U;
    }
    return {true, true};
  }
  return {};
}

Cadence20msActions FrameCadenceController::step_20ms(
    uint32_t now_ms, bool panel_on, bool wallpaper_loaded,
    bool mww_running, bool va_running, bool tts_audio_active,
    bool speaker_audio_busy, uint32_t rotate_period_ms) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool sc_on = rs.showcase.is_active(now_ms);
  const uint8_t sc_va_phase = rs.showcase.effective_va_phase(now_ms);
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || (sc_va_phase != 0U);
  const bool motion_power = rs.hw_usb_connected || sc_on;

  Cadence20msInputs in{};
  in.now_ms = now_ms;
  in.panel_on = panel_on;
  in.display_power_state = rs.nav.display_power_state;
  in.gui_page = rs.nav.gui_page;
  in.home_subpage = rs.nav.home_subpage;
  in.active_game = rs.nav.active_game;
  in.game_anim_active =
      (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) && active_game_needs_anim(now_ms);
  in.game_sfx_enabled = prefs.game_sound_effects;
  in.pending_game_sfx = pending_game_sfx();
  in.tools_anim_active =
      (rs.nav.tools_subpage == ToolsSubpage::STOPWATCH && rs.stopwatch.running) ||
      (rs.nav.tools_subpage == ToolsSubpage::DICE && dice_state().anim_active) ||
      (rs.nav.tools_subpage == ToolsSubpage::LEVEL) ||
      (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP && coin_state().anim_active);
  in.time_anim_active =
      (rs.nav.time_subpage == TimeSubpage::STOPWATCH && rs.stopwatch.running);
  const uint32_t latest_in_20ms =
      std::max(touch_gesture().last_touch_ms, last_screen_wake_ms());
  const uint8_t cur_clock_face_20 = effective_clock_face(prefs, rs, now_ms);
  in.clock_smooth_sweep =
      (rs.nav.gui_page == PageId::CLOCK) &&
      (clock_smooth_sweep_active(motion_power, now_ms, latest_in_20ms,
                                 cur_clock_face_20, prefs.show_clock_seconds) ||
       clock_face_needs_live_anim(cur_clock_face_20, prefs, rs, now_ms, false));
  in.interactive_slide =
      rs.nav.menu_scroll_active ||
      any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
      any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
      is_music_lyrics_anim_active(now_ms, speaker_audio_busy);
  in.dock_anim_active = any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms);
  in.dock_y0 = dock_dirty_band_y0();
  in.dock_y1 = SCREEN_H - 1;
  in.find_my_active = rs.alarms.find_my_active || (sc_on && rs.showcase.silent_find_my);
  in.ringing_or_critical =
      rs.alarms.find_my_active || rs.alarms.ringing || rs.timers.ringing ||
      (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) ||
      (rs.alert.active && rs.alert.is_critical());
  in.va_visible = va_visible;
  in.va_running = va_running && !rs.voice.wake_word_verifying;
  in.tts_received = rs.voice.tts_received || (sc_va_phase == static_cast<uint8_t>(ShowcaseVaStage::SPEAKING));
  in.tts_audio_active = tts_audio_active;
  in.touch_active = touch_gesture().active;
  in.menu_scroll_active = rs.nav.menu_scroll_active;
  in.mww_running = mww_running;
  in.is_chip_p4 = (LATTER_CHIP_P4 != 0);
  in.is_dsi_panel = (LATTER_DSI_IRAM_SAFE != 0);
  in.speaker_audio_busy = speaker_audio_busy;
  in.render_in_flight = disp_render_in_flight(now_ms);
  in.weather_step_pending = is_weather_step_pending(now_ms);
  in.last_ambient_ms = last_ambient_anim_ms();
  in.last_disp_end_ms = last_disp_update_end_ms();

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "Live (Home Assistant)");
  const auto &ac = area_ctx_state();
  const bool custom_wall = !ac.wallpaper_url.empty() &&
                           !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           wallpaper_loaded;
  const bool day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const BackdropMode bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, prefs.weather_background,
      prefs.weather_app_background, weather_sim_active, custom_wall, day_night_sky);
  in.sky_enabled = (bd_mode == BackdropMode::LiveWeatherSky);
  in.motion_mag = rs.hw_motion_mag;
  in.rotate_period_ms = rotate_period_ms;

  const bool on_home_main =
      (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  in.home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  in.pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  in.has_act_band = home_activity_band(in.act_y0, in.act_y1);
  in.greet_fading = is_wake_greeting_fading(now_ms, prefs.wake_greeting);
  in.act_sliding = home_activity_slide_active(now_ms);
  in.act_fade_settle = has_pending_home_activity_fade_settle(now_ms);
  in.video_stream_active = video_client().is_active();
  const bool qa_static_occluding =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  in.overlay_occludes_page =
      qa_static_occluding || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;

  const bool home_or_weather_page =
      on_home_main || (rs.nav.gui_page == PageId::WEATHER && in.sky_enabled);
  if (panel_on && rs.nav.display_power_state == 0 && home_or_weather_page &&
      !va_visible && !in.overlay_occludes_page) {
    in.sim_just_changed = weather_sim_dirty() ||
                          (in.sky_enabled != last_sky_enabled_) ||
                          (in.last_ambient_ms == 0U);
    if (in.sim_just_changed || (now_ms - last_cond_eval_ms_ >= 250U)) {
      weather_sim_dirty() = false;
      last_sky_enabled_ = in.sky_enabled;
      last_cond_eval_ms_ = now_ms;
      cached_has_motion_ =
          in.sky_enabled &&
          evaluate_sky_has_motion(sim_opt, weather_state().condition,
                                  weather_state().sun_state, now_ms);
      cached_has_fast_motion_ =
          cached_has_motion_ &&
          evaluate_sky_has_fast_motion(sim_opt, weather_state().condition,
                                       weather_state().sun_state, now_ms);
      cached_sky_is_fog_ =
          cached_has_motion_ &&
          evaluate_sky_is_fog(sim_opt, weather_state().condition, weather_state().sun_state);
    }
    const uint32_t latest_input_ms = touch_gesture().last_touch_ms;
    in.sky_stepping =
        in.sky_enabled &&
        weather_sky_motion_stepping(motion_power, now_ms, latest_input_ms, cached_has_motion_);
    in.sky_fast_motion = cached_has_fast_motion_;
    in.sky_is_fog = cached_sky_is_fog_;
  }

  const auto out = evaluate_20ms(in);
  if (is_music_lyrics_sync_imminent(now_ms, speaker_audio_busy)) {
    idle_anim_ticks_ = 0U;
  }
  if (out.clear_pending_game_sfx) {
    pending_game_sfx() = 0;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  return out;
}

Cadence250msActions FrameCadenceController::step_250ms(
    uint32_t now_ms, bool wallpaper_loaded, bool va_running,
    std::string_view latest_fw_version, uint32_t rotate_period_ms) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();

  Cadence250msInputs in{};
  in.now_ms = now_ms;
  in.display_power_state = rs.nav.display_power_state;
  in.is_hibernating = rs.nav.is_hibernating;
  in.gui_page = rs.nav.gui_page;
  in.home_subpage = rs.nav.home_subpage;
  in.system_menu_mode = rs.nav.system_menu_mode;
  in.active_game = rs.nav.active_game;
  in.game_anim_due =
      (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) && active_game_needs_anim(now_ms);
  in.activity_mask = activity_source_mask();
  in.rotate_period_ms = rotate_period_ms;

  const bool on_home_main =
      (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  in.home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  in.pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  in.has_act_band = home_activity_band(in.act_y0, in.act_y1);

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "Live (Home Assistant)");
  const auto &ac = area_ctx_state();
  const bool custom_wall = !ac.wallpaper_url.empty() &&
                           !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           wallpaper_loaded;
  const bool day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const BackdropMode bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, prefs.weather_background,
      prefs.weather_app_background, weather_sim_active, custom_wall, day_night_sky);
  const bool sc_on = rs.showcase.is_active(now_ms);
  const bool motion_power = rs.hw_usb_connected || sc_on;
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
  bool music_hud_changed = false;
  bool remote_vol_auto_returned = false;
  const bool music_holdoff_reconciled =
      rs.music.expire_optimistic_holdoffs(media_state(), now_ms);
  const bool remote_holdoff_reconciled =
      rs.remote.expire_vol_holdoff(remote_state(), now_ms);
  const bool vol_holdoff_reconciled =
      music_holdoff_reconciled || remote_holdoff_reconciled;
  if (rs.nav.gui_page != PageId::REMOTE) {
    rs.remote.mode_bar_win_start = 0;
  } else if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !va_visible &&
             rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
    const uint32_t touch_ms = touch_gesture().last_touch_ms;
    const uint32_t touch_age = static_cast<uint32_t>(now_ms - touch_ms);
    const uint32_t since_enter = static_cast<uint32_t>(touch_ms - rs.remote.vol_subpage_enter_ms);
    if (touch_gesture().start_page == PageId::REMOTE &&
        rs.remote.vol_subpage_enter_ms != 0U &&
        touch_age < 0x80000000U &&
        since_enter > 0U &&
        since_enter < 0x80000000U) {
      rs.remote.vol_subpage_enter_ms = (touch_ms == 0U) ? 1U : touch_ms;
    }
    remote_vol_auto_returned = step_remote_volume_auto_return(now_ms, touch_gesture().active);
  }
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !va_visible &&
      rs.nav.gui_page == PageId::MUSIC) {
    const auto &ms = media_state();
    const bool music_playing = is_music_playing_effective(
        !ms.is_local, latter_runtime().is_local_mp_playing(), ms.state, now_ms);
    if (rs.music.hud_active &&
        !touch_gesture().active &&
        touch_gesture().start_page == PageId::MUSIC &&
        touch_gesture().last_touch_ms <= now_ms &&
        touch_gesture().last_touch_ms > rs.music.hud_timer) {
      rs.music.hud_timer = touch_gesture().last_touch_ms;
    }
    const bool on_ambient_music =
        is_music_ambient_tab(rs.music.view) &&
        rs.music.drilldown == MusicDrilldown::NONE &&
        rs.music.takeover == MusicTakeover::NONE;
    if (!touch_gesture().active && !(sc_on && rs.showcase.music_hud_lock)) {
      if (prev_music_playing_250ms_ && !music_playing &&
          on_ambient_music && !rs.music.hud_active &&
          is_music_paused_effective(false, ms.is_local, ms.state)) {
        rs.music.hud_active = true;
        rs.music.hud_timer = now_ms;
        music_hud_changed = true;
      } else if (!prev_music_playing_250ms_ && music_playing &&
                 on_ambient_music && rs.music.hud_active) {
        rs.music.hud_timer = now_ms;
      }
      prev_music_playing_250ms_ = music_playing;
    }
    if (!(sc_on && rs.showcase.music_hud_lock)) {
      const std::string_view ov_opt(pref_music_overlay_style_cstr(prefs));
      const auto fade_res = step_music_hud_auto_fade(
          rs.music, now_ms, ov_opt, touch_gesture().active, music_playing);
      if (fade_res.sprung_back_to_now_playing) {
        mode_bar_anim().snap(
            0, mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      }
      music_hud_changed = music_hud_changed || fade_res.changed;
    }
  } else {
    prev_music_playing_250ms_ = false;
  }
  in.sky_canvas_active = !va_visible && (bd_mode == BackdropMode::LiveWeatherSky);
  in.motion_mag = rs.hw_motion_mag;
  in.anim_poller_running = ui_anim_poller_running();

  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !in.anim_poller_running) {
    if (in.sky_canvas_active) {
      const uint32_t latest_in = touch_gesture().last_touch_ms;
      const bool has_motion =
          evaluate_sky_has_motion(sim_opt, weather_state().condition,
                                  weather_state().sun_state, now_ms);
      in.sky_motion_due =
          weather_sky_motion_stepping(motion_power, now_ms, latest_in, has_motion);
    }
    const uint32_t greet_age_ms = now_ms - wake_greeting_start_ms();
    in.greet_fade_due =
        prefs.wake_greeting && wake_greeting_latched() && on_home_main &&
        (greet_age_ms >= (kWakeGreetingHoldMs - 260U) &&
         greet_age_ms <= (kWakeGreetingTotalMs + 250U));
    in.tool_anim_due =
        (rs.nav.gui_page == PageId::TOOLS) &&
        ((rs.nav.tools_subpage == ToolsSubpage::STOPWATCH && rs.stopwatch.running) ||
         (rs.nav.tools_subpage == ToolsSubpage::DICE && dice_state().anim_active) ||
         (rs.nav.tools_subpage == ToolsSubpage::LEVEL) ||
         (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP && coin_state().anim_active));
    in.time_anim_due =
        (rs.nav.gui_page == PageId::TIME) &&
        (rs.nav.time_subpage == TimeSubpage::STOPWATCH && rs.stopwatch.running);
    const uint32_t latest_in_clock =
        std::max(touch_gesture().last_touch_ms, last_screen_wake_ms());
    const uint8_t cur_clock_face_250 = effective_clock_face(prefs, rs, now_ms);
    in.clock_sweep_due =
        (rs.nav.gui_page == PageId::CLOCK) &&
        (clock_smooth_sweep_active(motion_power, now_ms, latest_in_clock,
                                   cur_clock_face_250, prefs.show_clock_seconds) ||
         clock_face_needs_live_anim(cur_clock_face_250, prefs, rs, now_ms, false));
    in.home_overlay_motion_due =
        home_activity_slide_active(now_ms) ||
        has_pending_home_activity_fade_settle(now_ms) ||
        is_home_activity_carousel_animating(now_ms);
    in.nav_scroll_or_sim_dirty =
        any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
        any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
        any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
        is_music_lyrics_anim_active(now_ms, latter_runtime().is_local_mp_playing()) ||
        is_music_lyrics_sync_imminent(now_ms, latter_runtime().is_local_mp_playing()) ||
        rs.nav.menu_scroll_active || weather_sim_dirty();
  }

  in.va_busy = va_visible || (va_running && !rs.voice.wake_word_verifying) || rs.voice.tts_received;
  in.alert_or_critical_busy =
      rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
      (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) ||
      (rs.alert.active && rs.alert.is_critical());
  in.pending_wallpaper_fetch =
      !ac.wallpaper_url.empty() &&
      !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
      ac.wallpaper_url != rs.music.loaded_wallpaper_url;
  in.video_stream_active = video_client().is_active();
  const bool qa_static_occluding_250 =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  in.overlay_occludes_page =
      qa_static_occluding_250 || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;
  in.latest_fw_version = latest_fw_version;

  auto out = evaluate_250ms(in);
  const bool holdoff_visible_dirty =
      vol_holdoff_reconciled && rs.nav.display_power_state == 0 && !rs.nav.is_hibernating;
  if (music_hud_changed || remote_vol_auto_returned || holdoff_visible_dirty) {
    mark_dirty_full();
    out.schedule_disp_now = true;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  if (out.fw_version_changed && rs.nav.update_check_state == static_cast<int>(UpdateCheckState::Checking)) {
    rs.nav.update_check_state = static_cast<int>(UpdateCheckState::Checked);
  }
  return out;
}

CadenceScreensaverActions FrameCadenceController::step_screensaver_20ms(
    uint32_t now_ms, bool speaker_audio_busy, bool mww_running) const {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool sc_on = rs.showcase.is_active(now_ms);
  CadenceScreensaverInputs in{};
  in.now_ms = now_ms;
  in.display_power_state = rs.nav.display_power_state;
  in.is_hibernating = rs.nav.is_hibernating;
  in.va_visible = rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
  in.wake_word_verifying = rs.voice.wake_word_verifying;
  in.screensaver_style = effective_screensaver_style_cstr(prefs, rs, now_ms);
  in.clock_face_anim = screensaver_clock_needs_anim_tick(prefs, rs, now_ms);
  in.usb_or_stationary = (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY || rs.hw_usb_connected || sc_on;
  in.speaker_audio_busy = speaker_audio_busy;
  in.alert_ringing = rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
                     (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm));
  in.mww_running = mww_running;
  in.is_chip_p4 = (LATTER_CHIP_P4 != 0);
  in.render_in_flight = disp_render_in_flight(now_ms);
  in.weather_step_pending = is_weather_step_pending(now_ms);
  in.last_ambient_ms = last_ambient_anim_ms();
  in.last_disp_end_ms = last_disp_update_end_ms();
  return evaluate_screensaver_20ms(in);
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
      std::max(touch_gesture().last_touch_ms, last_screen_wake_ms());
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
  out.weather_sky_stepping =
      out.weather_sky_active && weather_ready_cad && !rs.voice.wake_word_verifying &&
      weather_sky_motion_stepping(motion_power_gui, ctx.now_ms, latest_input_ms, w_has_motion);
  const bool weather_sky_full_hint =
      out.weather_sky_stepping && (out.w_has_fast_motion || !out.on_home_main);

  const uint8_t cur_clock_face_plan = effective_clock_face(prefs, rs, ctx.now_ms);
  const bool clock_sweep_hint =
      (rs.nav.gui_page == PageId::CLOCK) &&
      (clock_smooth_sweep_active(
           motion_power_gui, ctx.now_ms, latest_input_ms,
           cur_clock_face_plan, prefs.show_clock_seconds) ||
       clock_face_needs_live_anim(cur_clock_face_plan, prefs, rs, ctx.now_ms, false));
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
  out.va_visible = should_va_takeover_preempt(
      rs.voice.active, !rs.voice.status_text.empty(), rs.voice.intercom_turn,
      rs.nav.gui_page, rs.cameras.doorbell_live_popup_active) ||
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
  const bool anim_or_scroll =
      ((out.takeover_sig != 0U) && !static_screensaver_only && !quick_actions_only) ||
      (!static_screensaver_only && !quick_actions_only &&
       (weather_sky_full_hint ||
        clock_sweep_hint ||
        time_sw_hint ||
        out.lyrics_anim_now ||
        out.greet_fading_now ||
        out.vert_bounce_now ||
        out.page_horiz_bounce_now ||
        rs.nav.menu_scroll_active ||
        (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0 && active_game_needs_anim(ctx.now_ms))));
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
  const int hhmm_key = (photo_frame_no_clock || cam_ss_no_clock || home_no_clock_or_date)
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
  return true;
}

void render_composed_frame(Rgb565Surface &it, const UiFrameContext &ctx, const FrameRenderPlan &plan) {
  auto apply_subfloor_if_needed = [&]() noexcept {
#if (LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT > 0) || !defined(USE_ESP32)
    if (plan.takeover_st.display_power_state == 2 || !plan.takeover_st.panel_is_on) return;
    const uint16_t gain_q8 = ctx.state().nav.subfloor_gain_q8;
    uint16_t *const fb = active_frame_buf16();
    if (gain_q8 < 256U && fb != nullptr) {
      apply_subfloor_gain_rgb565_band(fb, plan.band_y0, plan.band_y1, gain_q8,
                                      active_frame_endian_mode());
    }
#endif
  };
  if (render_system_takeovers(it, ctx, plan.takeover_st)) {
    apply_subfloor_if_needed();
    return;
  }

  const auto &rs = ctx.state();
  const auto &app_desc = app_descriptor(rs.nav.gui_page);
  if (app_desc.compositor_paints_backdrop) {
    // Unified BackdropMode across all compositor-backed pages via kAppDescriptors (D-101)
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
      if (!app_desc.owns_live_backdrop || use_page_wallpaper) {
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
       ((!rs.cameras.hud_active && persisted_prefs().camera_hud_timeout_ms() != 0U) ||
        rs.voice.intercom_turn) &&
       !rs.intercom.cam_call_active && !rs.intercom.cam_listen_active);
  const bool show_home_pill =
      !rs.nav.is_hibernating && !rs.nav.ota_in_progress && !plan.va_visible &&
      !cam_hud_hidden && !rs.voice.intercom_turn &&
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
}

PostFrameSchedule compute_post_frame_schedule(const UiFrameContext &ctx, const FrameRenderPlan &plan) {
  PostFrameSchedule out{};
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
      const bool needs_ss_anim =
          !ss_style.empty() &&
          (ss_style != "Photo Frame") &&
          !cam_ss_ready &&
          (!is_clock_ss || screensaver_clock_needs_anim_tick(prefs_ss, rs_ss, ctx.now_ms));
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
        if (is_clock_ss &&
            effective_screensaver_clock_face(prefs_ss, rs_ss, ctx.now_ms) ==
                static_cast<uint8_t>(ClockFaceStyle::LiveWeather)) {
          const auto &ws_ss = weather_state();
          const bool ss_fast = evaluate_sky_has_fast_motion(
              ctx.weather_sim_opt, ws_ss.condition, ws_ss.sun_state, ctx.now_ms);
          out.weather_gap_ms = weather_sky_frame_gap_ms(ss_gap, ss_fast);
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
  const bool coin_toss_active =
      (rs.nav.gui_page == PageId::TOOLS) &&
      (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP) &&
      coin_state().anim_active;
  const bool act_sliding_now = home_activity_slide_active(ctx.now_ms);

  if (rs.nav.menu_scroll_active || plan.vert_bounce_now || plan.page_horiz_bounce_now ||
      coin_toss_active || plan.greet_fading_now || plan.lyrics_anim_now ||
      (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0 && active_game_needs_anim(ctx.now_ms)) ||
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
    } else if (plan.weather_sky_stepping) {
      const bool spk_busy = latter_runtime().is_speaker_busy();
      const bool mww_busy = !spk_busy && !LATTER_CHIP_P4 && latter_runtime().is_mww_running();
      const uint32_t target_gap_ms = min_ambient_frame_gap_ms(spk_busy, false, false, mww_busy);
      out.weather_gap_ms = weather_sky_frame_gap_ms(target_gap_ms, plan.w_has_fast_motion);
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
    if (clock_face_needs_live_anim(clk_face, ctx.prefs(), rs, ctx.now_ms, false)) {
      const bool spk_busy = latter_runtime().is_speaker_busy();
      const bool mww_busy = !spk_busy && !LATTER_CHIP_P4 && latter_runtime().is_mww_running();
      const uint32_t target_gap_ms = min_ambient_frame_gap_ms(spk_busy, false, false, mww_busy);
      if (clk_face == static_cast<uint8_t>(ClockFaceStyle::LiveWeather)) {
        const auto &ws_clk = weather_state();
        const bool clk_fast = evaluate_sky_has_fast_motion(
            ctx.weather_sim_opt, ws_clk.condition, ws_clk.sun_state, ctx.now_ms);
        out.weather_gap_ms = weather_sky_frame_gap_ms(target_gap_ms, clk_fast);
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
