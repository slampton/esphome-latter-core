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
  st.va_visual_profile_opt = effective_va_visual_profile_cstr(prefs, rs, ctx.now_ms);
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
          : (bt_ss ? UiStrView("clock_face")
                   : UiStrView(effective_screensaver_style_cstr(prefs, rs, ctx.now_ms)));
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
  pending_bands.add_raw(y0, y1, SCREEN_H);
  const DirtyYBand u = pending_bands.bounding_union();
  pending_y0 = u.y0;
  pending_y1 = u.y1;
  has_pending_band = true;
}

void DirtyBandTracker::mark_full() {
  force_full = true;
  pending_bands.clear();
  pending_bands.add_raw(0, SCREEN_H - 1, SCREEN_H);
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
    active_bands.clear();
    active_bands.add_raw(0, SCREEN_H - 1, SCREEN_H);
    active_y0 = 0;
    active_y1 = SCREEN_H - 1;
    active_full = true;
    active_idle_skip = false;
    pending_bands.clear();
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
    active_bands = pending_bands;
    if (active_bands.empty()) {
      active_bands.add_raw(pending_y0, pending_y1, SCREEN_H);
    }
    if (hhmm_changed) {
      if (is_home_clock_sub) {
        active_bands.add_raw(0, home_clock_band_y1, SCREEN_H);
      } else if (overlay_sig != 0U || page != PageId::MUSIC) {
        commit_full();
        return true;
      }
    }
    const DirtyYBand u = active_bands.bounding_union();
    active_y0 = u.y0;
    active_y1 = u.y1;
    active_full = (active_bands.count == 1U && u.y0 == 0 && u.y1 == (SCREEN_H - 1));
    active_idle_skip = false;
    pending_bands.clear();
    has_pending_band = false;
    force_full = false;
    frame_hits().clear_for_new_frame();
    return true;
  }

  if (hhmm_changed) {
    if (is_home_clock_sub) {
      active_bands.clear();
      active_bands.add_raw(0, home_clock_band_y1, SCREEN_H);
      const DirtyYBand u = active_bands.bounding_union();
      active_y0 = u.y0;
      active_y1 = u.y1;
      active_full = (u.y0 == 0 && u.y1 == (SCREEN_H - 1));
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
  active_bands.clear();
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
    if (ss_style == "photo_frame" || ss_style == "clock_face" || ss_style == "camera_view") {
      uint32_t ss_sig = (ss_style == "camera_view") ? 3U : ((ss_style == "photo_frame") ? 2U : 1U);
      const bool bt_ss = is_bedtime_standby_screensaver(prefs, rs, ctx.now_ms);
      if (!bt_ss && prefs.screensaver_photo_clock) ss_sig |= (1U << 2);
      if (ctx.screensaver_photo_art.valid()) ss_sig |= (1U << 3);
      if (prefs.is_24h()) ss_sig |= (1U << 4);
      const uint8_t ss_face = effective_screensaver_clock_face(prefs, rs, ctx.now_ms);
      const auto &ac = area_ctx_state();
      Fnv1a32 uh{};
      uh.add_str(ac.screensaver_photo_url);
      const uint32_t theme_rgb = (static_cast<uint32_t>(ctx.theme_primary.r) << 16) |
                                 (static_cast<uint32_t>(ctx.theme_primary.g) << 8) |
                                 static_cast<uint32_t>(ctx.theme_primary.b);
      uh.add_u32(theme_rgb);
      uh.add_u32(ss_face);
      uh.add_u32((bt_ss ? 1U : 0U) |
                 (prefs.clock_show_weather ? 2U : 0U) |
                 (prefs.clock_show_alarm ? 4U : 0U) |
                 (prefs.show_clock_seconds ? 8U : 0U));
      if (ss_style == "camera_view") {
        const auto &cs = cameras_state();
        const bool cam_ss_ready = is_screensaver_camera_active(rs, prefs, cs, ctx.now_ms);
        uh.add_u32(cam_ss_ready ? 0xA5U : 0x5AU);
        uh.add_u32(prefs.screensaver_camera_layout & 3U);
        uh.add_bool(!bt_ss && prefs.screensaver_camera_clock);
        uh.add_u32(prefs.camera_framing & 1U);
        uh.add_u32(prefs.camera_stream_mode & 3U);
        uh.add_bool(rs.hw_usb_connected);
        uh.add_u32(cs.catalog_rev ^ cs.live_rev);
        uh.add_str(cs.screensaver_cameras);
        uh.add_u32(static_cast<uint32_t>(video_client().state()));
        uh.add_bool(video_client().has_frame());
        uh.add_i32(ctx.camera_snapshot_art.width);
        uh.add_i32(ctx.camera_snapshot_art.height);
        uh.add_bool(rs.cameras.loaded_snapshot_is_grid);
        uh.add_str(rs.cameras.loaded_snapshot_entity);
      }
      if ((ss_style == "clock_face" ||
           (ss_style == "camera_view" && !is_screensaver_camera_active(rs, prefs, cameras_state(), ctx.now_ms))) &&
          !prefs.bedtime_active) {
        if (prefs.clock_show_weather || ss_face == static_cast<uint8_t>(ClockFaceStyle::LiveWeather)) {
          const auto &ws_ss = weather_state();
          const int t_int = std::isnan(ws_ss.temperature) ? -999 : static_cast<int>(std::lround(ws_ss.temperature));
          uh.add_u32(static_cast<uint32_t>(t_int + 1000));
          uh.add_str(ws_ss.condition);
          uh.add_str(ws_ss.sun_state);
        }
        if (prefs.clock_show_alarm) {
          const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
          uh.add_i32(a_cnt);
          for (int ai = 0; ai < a_cnt; ++ai) {
            uh.add_u32((prefs.alarms[ai].enabled ? 1U : 0U) ^
                       (static_cast<uint32_t>(prefs.alarms[ai].hour) << 1) ^
                       (static_cast<uint32_t>(prefs.alarms[ai].minute) << 6));
          }
        }
      }
      return ss_sig ^ (uh.h << 5);
    }
  }
  if (intercom_call_takeover_active() && rs.nav.display_power_state == 0 &&
      !rs.nav.ota_in_progress && !rs.nav.is_hibernating &&
      !rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active) {
    const auto &ic = intercom_call_state();
    Fnv1a32 ic_sig{};
    ic_sig.add_u32(ic.state_rev + 1U);
    ic_sig.add_u32((ic.muted ? 1U : 0U) | (ic.talking ? 2U : 0U));
    ic_sig.add_str(ic.state);
    ic_sig.add_str(ic.duplex);
    ic_sig.add_str(ic.peer_name);
    ic_sig.add_str(ic.peer_area);
    const uint32_t theme_rgb = (static_cast<uint32_t>(ctx.theme_primary.r) << 16) |
                               (static_cast<uint32_t>(ctx.theme_primary.g) << 8) |
                               static_cast<uint32_t>(ctx.theme_primary.b);
    ic_sig.add_u32(theme_rgb);
    ic_sig.add_u32(prefs.glass_style & 0x03U);
    return ic_sig.h;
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
    Fnv1a32 qa_sig{};
    qa_sig.add_u32(batt_u8);
    qa_sig.add_u32((rs.hw_batt_charging ? 1U : 0U) ^ (rs.hw_usb_connected ? 2U : 0U));
    // Volume & brightness percentages are tracked via single-row dirty bands in compute_live_sec_active()
    // so slider drags never force full-screen invalidation; bri.kind stays here because sub-header changes.
    qa_sig.add_u32(static_cast<uint32_t>(bri.kind));
    qa_sig.add_str(ac_qa.area_ambient_light);
    qa_sig.add_str(ac_qa.area_name);
    qa_sig.add_bool(prefs.is_24h());
    qa_sig.add_bool(prefs.bedtime_active);
    qa_sig.add_bool(prefs.do_not_disturb);
    qa_sig.add_bool(ctx.ha_connected);
    qa_sig.add_u32(prefs.screensaver_mode);
    qa_sig.add_u32(prefs.screensaver_style);
    {
      const auto &ms_qa = media_state();
      const bool sw_vis = quick_actions_remote_vol_eligible(rs, ms_qa, ctx.now_ms);
      const bool rem_vol = quick_actions_controls_remote_volume(rs, ms_qa, ctx.now_ms);
      qa_sig.add_u32((sw_vis ? 1U : 0U) ^ (rem_vol ? 2U : 0U) ^ (ms_qa.has_volume ? 4U : 0U));
      if (sw_vis) {
        qa_sig.add_u32(ms_qa.media_caps);
        const std::string &spk_lbl = !ms_qa.speaker_name.empty()
                                         ? ms_qa.speaker_name
                                         : rs.music.active_speaker_name;
        qa_sig.add_str(spk_lbl);
      }
    }
    if (is_day_night_sky_wallpaper_url(area_ctx_state().wallpaper_url)) {
      const auto &ws_qa = weather_state();
      if (has_known_day_night_phase(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
        qa_sig.add_u32(resolve_day_night_sky_is_night(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour) ? 0x5AU : 0x3CU);
      }
    } else if (ctx.home_wallpaper_art.valid()) {
      qa_sig.add_u32(0xA5U);
    }
    qa_sig.add_u32(prefs.glass_style & 0x03U);
    return qa_sig.h;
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

  ctx.track_title = rs.music.last_sendspin_title;
  ctx.track_artist = rs.music.last_sendspin_artist;
  ctx.track_album = rs.music.last_sendspin_album;

  ctx.clock_face_style_opt = effective_clock_face_cstr(prefs, rs, ctx.now_ms);
  ctx.weather_sim_opt = effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms);
  ctx.music_fullscreen_art_opt = pref_album_art_style_cstr(prefs);

  ctx.home_weather_bg = prefs.weather_background;
  ctx.home_wake_greeting = prefs.wake_greeting;
  ctx.home_sun_arc = prefs.home_sun;
  ctx.home_moon_phase = prefs.home_moon;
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
      (!ctx.weather_sim_opt.empty() && ctx.weather_sim_opt != "live");
  out.bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, ctx.home_weather_bg, prefs.weather_app_background,
      weather_sim_active, has_wallpaper, has_day_night_sky,
      tools_full_bleed, ctx.music_fullscreen_art_opt == "none");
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
        (rs.nav.display_power_state == 1 && out.takeover_st.screensaver_style_opt == "clock_face");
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
      (out.takeover_st.screensaver_style_opt == "camera_view") &&
      is_screensaver_camera_active(rs, prefs, cameras_state(), ctx.now_ms);
  const bool static_screensaver_only =
      (out.takeover_sig == (1U << 3)) &&
      (out.takeover_st.screensaver_style_opt == "photo_frame" ||
       cam_ss_ready ||
       ((out.takeover_st.screensaver_style_opt == "clock_face" ||
         (out.takeover_st.screensaver_style_opt == "camera_view" && !cam_ss_ready)) &&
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
      (out.takeover_st.screensaver_style_opt == "photo_frame") &&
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
  out.dirty_bands = dirty_band().bands();
  return true;
}

void render_composed_frame(Rgb565Surface &it, const UiFrameContext &ctx, const FrameRenderPlan &plan) {
  ScopedClipRect frame_clip_guard;
  frame_base_begin();
  if (plan.dirty_bands.count == 2U) {
    set_frame_clip_y_bands(plan.dirty_bands.bands[0].y0, plan.dirty_bands.bands[0].y1,
                           plan.dirty_bands.bands[1].y0, plan.dirty_bands.bands[1].y1, 2U);
  } else if (plan.dirty_bands.count == 1U && plan.dirty_bands.bands[0].valid()) {
    set_frame_clip_y_bands(plan.dirty_bands.bands[0].y0, plan.dirty_bands.bands[0].y1);
  } else {
    set_frame_clip_y_bands(plan.band_y0, plan.band_y1);
  }
  frame_hits().clear_for_new_frame();

  auto apply_subfloor_if_needed = [&]() noexcept {
#if (LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT > 0) || !defined(USE_ESP32)
    if (plan.takeover_st.display_power_state == 2 || !plan.takeover_st.panel_is_on) return;
    const uint16_t gain_q8 = ctx.state().nav.subfloor_gain_q8;
    uint16_t *const fb = active_frame_buf16();
    if (gain_q8 < 256U && fb != nullptr) {
      const int endian_mode = active_frame_endian_mode();
      for_each_clip_y_band(0, SCREEN_H - 1, [&](int by0, int by1) {
        apply_subfloor_gain_rgb565_band(fb, by0, by1, gain_q8, endian_mode);
      });
    }
#endif
  };

  if (render_system_takeovers(it, ctx, plan.takeover_st)) {
    apply_subfloor_if_needed();
    return;
  }

  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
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
       (!rs.cameras.hud_active && prefs.camera_hud_timeout_ms() != 0U) &&
       !intercom_call_busy());
  const bool music_ov_always =
      (std::string_view(pref_music_overlay_style_cstr(prefs)) == "always_visible");
  const bool show_home_pill =
      !rs.nav.is_hibernating && !rs.nav.ota_in_progress && !plan.va_visible &&
      !cam_hud_hidden &&
      rs.nav.display_power_state == 0 &&
      can_go_home(rs, prefs, plan.alert_ringing) &&
      !music_art_only(rs.nav.gui_page, music_ov_always, rs.music.hud_active);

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
          (ss_style == "camera_view") &&
          is_screensaver_camera_active(rs_ss, prefs_ss, cameras_state(), ctx.now_ms);
      const bool is_clock_ss =
          (ss_style == "clock_face") || (ss_style == "camera_view" && !cam_ss_ready);
      const bool ss_live_wx =
          is_clock_ss &&
          (effective_screensaver_clock_face(prefs_ss, rs_ss, ctx.now_ms) ==
           static_cast<uint8_t>(ClockFaceStyle::LiveWeather));
      const bool needs_ss_anim =
          !ss_style.empty() &&
          (ss_style != "photo_frame") &&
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
        const uint32_t ss_gap = screensaver_frame_gap_for(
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

// ==============================================================================
// Unified Live Cadence Engine (20 ms / 250 ms / Screensaver 20 ms)
// ==============================================================================
bool step_remote_volume_auto_return(uint32_t now_ms, bool touch_active) noexcept;

namespace {

struct LiveCadenceState {
  int prev_audio_game = 0;
  uint32_t last_va_anim_ms = 0U;
  bool prev_tts_active = false;
  bool prev_pause_exp_pending_20ms = false;
  uint32_t last_cond_eval_ms = 0U;
  bool last_sky_enabled = false;
  bool cached_has_motion = false;
  bool cached_has_fast_motion = false;
  bool cached_sky_is_fog = false;
  uint8_t idle_anim_ticks = 0U;

  uint32_t prev_home_slot = 0U;
  bool prev_pause_exp_pending_250ms = false;
  bool prev_music_playing_250ms = false;
  int prev_disp_pwr = -1;
  std::string prev_fw_ver{};
};

LiveCadenceState &live_cadence_state() noexcept {
  static LiveCadenceState s_st{};
  return s_st;
}

bool is_music_lyrics_sync_imminent(uint32_t now_ms, bool local_media_playing) {
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.view != MusicView::LYRICS ||
      rs.music.drilldown != MusicDrilldown::NONE) {
    return false;
  }
  const auto &lyr = rs.music.lyrics;
  if (!lyr.synced || lyr.lines.empty() || is_deadline_active(now_ms, lyr.manual_override_until_ms)) {
    return false;
  }
  const auto &ms = media_state();
  if (!is_music_playing_effective(!ms.is_local, local_media_playing, ms.state, now_ms)) return false;
  const uint32_t pos_ms = ms.interpolated_position_ms(now_ms);
  return lyr.find_active_line(pos_ms + 280U) != lyr.active_line_idx;
}

}  // namespace

void reset_ui_cadence() noexcept {
  auto &st = live_cadence_state();
  st.prev_audio_game = 0;
  st.last_va_anim_ms = 0U;
  st.prev_tts_active = false;
  st.prev_pause_exp_pending_20ms = false;
  st.last_cond_eval_ms = 0U;
  st.last_sky_enabled = false;
  st.cached_has_motion = false;
  st.cached_has_fast_motion = false;
  st.cached_sky_is_fog = false;
  st.idle_anim_ticks = 0U;
  st.prev_home_slot = 0U;
  st.prev_pause_exp_pending_250ms = false;
  st.prev_music_playing_250ms = false;
  st.prev_disp_pwr = -1;
  st.prev_fw_ver.clear();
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
  const bool always_vis = (music_overlay_style_opt == "always_visible");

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
  if (elapsed_ms >= 10000U) {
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

Cadence20msActions step_ui_cadence_20ms(
    uint32_t now_ms, bool panel_on, bool wallpaper_loaded,
    bool mww_running, bool va_running, bool tts_audio_active,
    bool speaker_audio_busy, uint32_t rotate_period_ms) {
  auto &st = live_cadence_state();
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  Cadence20msActions out{};

  constexpr bool kIsChipP4 = (LATTER_CHIP_P4 != 0);
  constexpr bool kIsDsiPanel = (LATTER_DSI_IRAM_SAFE != 0);
  const bool sc_on = rs.showcase.is_active(now_ms);
  const uint8_t sc_va_phase = rs.showcase.effective_va_phase(now_ms);
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || (sc_va_phase != 0U);
  const bool motion_power = rs.hw_usb_connected || sc_on;
  const bool render_in_flight = disp_render_in_flight(now_ms);
  const bool weather_step_pending = is_weather_step_pending(now_ms);
  const uint32_t last_amb_ms = last_ambient_anim_ms();
  const uint32_t last_end_ms = last_disp_update_end_ms();
  const uint32_t interactive_gap = interactive_frame_gap_for(kIsChipP4, mww_running);

  const bool qa_static_occluding =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  const bool overlay_occludes_page =
      qa_static_occluding || intercom_call_takeover_active() ||
      rs.alert.active || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;
  const bool page_occluded = va_visible || overlay_occludes_page;

  const bool intercom_ringing_overlay =
      intercom_call_takeover_active() && !intercom_call_state().is_active();
  const bool find_my_active = rs.alarms.find_my_active || (sc_on && rs.showcase.silent_find_my);
  const bool ringing_or_critical =
      find_my_active || rs.alarms.ringing || rs.timers.ringing ||
      intercom_ringing_overlay ||
      (sc_on && rs.showcase.silent_alarm) ||
      (rs.alert.active && rs.alert.is_critical());

  // 1. Games audio & IMU keep-awake + unified IApp::needs_anim() interactive pacing (Tools, Time, Games)
  const int cur_audio_game = (rs.nav.gui_page == PageId::GAMES) ? rs.nav.active_game : 0;
  if (cur_audio_game != st.prev_audio_game) {
    st.prev_audio_game = cur_audio_game;
    if (cur_audio_game > 0 && prefs.game_sound_effects) {
      out.enable_game_audio_path = true;
    }
  }
  const int sfx_id = pending_game_sfx();
  if (cur_audio_game > 0 && sfx_id > 0) {
    out.clear_pending_game_sfx = true;
    pending_game_sfx() = 0;
    if (prefs.game_sound_effects) {
      out.play_game_sfx_id = sfx_id;
    }
  }
  if (panel_on && rs.nav.display_power_state == 0 && !page_occluded) {
    if (cur_audio_game > 0 && game_uses_imu_tilt(cur_audio_game) && rs.hw_motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    if (active_app_module(rs).needs_anim(rs, now_ms)) {
      out.anim_driving_disp = true;
      if (!render_in_flight && (now_ms - last_amb_ms >= interactive_gap)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }

  // 2. Standalone Clock Face smooth mechanical second-hand sweep & Live Weather
  if (panel_on && rs.nav.display_power_state == 0 && rs.nav.gui_page == PageId::CLOCK && !page_occluded) {
    const uint32_t latest_in =
        latest_monotonic_ts(touch_gesture().last_touch_ms, last_screen_wake_ms(), now_ms);
    const uint8_t clk_face = effective_clock_face(prefs, rs, now_ms);
    const bool clk_anim =
        clock_smooth_sweep_active(motion_power, now_ms, latest_in, clk_face, prefs.show_clock_seconds) ||
        clock_face_needs_live_anim(clk_face, prefs, rs, now_ms, false);
    if (clk_anim) {
      out.anim_driving_disp = true;
      if (!weather_step_pending &&
          ambient_step_ready(now_ms, last_amb_ms, last_end_ms, render_in_flight,
                             kIsChipP4, speaker_audio_busy, va_visible, ringing_or_critical,
                             !speaker_audio_busy && !kIsChipP4 && mww_running, kIsDsiPanel)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }

  // 3. Dock slide (localized band), menu scroll, bounce, lyrics scroll, Find My & critical alert pulse
  const bool interactive_slide =
      rs.nav.menu_scroll_active ||
      any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
      any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
      is_music_lyrics_anim_active(now_ms, speaker_audio_busy);
  const bool dock_anim_active = any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms);
  const int dock_y0 = dock_dirty_band_y0();
  const bool page_slide_active = !page_occluded && (interactive_slide || dock_anim_active);
  const bool urgent_alert_pulse = !va_visible && ringing_or_critical;
  if (panel_on && rs.nav.display_power_state == 0 && (page_slide_active || urgent_alert_pulse)) {
    out.anim_driving_disp = true;
    const uint32_t gap = (page_slide_active || find_my_active) ? interactive_gap : 120U;
    if (!render_in_flight && (now_ms - last_amb_ms >= gap)) {
      out.record_ambient_ms = true;
      if (dock_anim_active && !page_occluded && !interactive_slide && !ringing_or_critical &&
          (SCREEN_H - 1) > dock_y0) {
        out.band_y0 = dock_y0;
        out.band_y1 = SCREEN_H - 1;
        out.schedule_anim_band = true;
      } else {
        out.schedule_anim_full = true;
      }
    }
  }

  // 4. Audio-aware Voice Assistant loop (reserves 1 quiet tick on TTS start so DAC unmutes cleanly)
  const bool tts_received =
      rs.voice.tts_received || (sc_va_phase == static_cast<uint8_t>(ShowcaseVaStage::SPEAKING));
  if (va_visible) {
    out.anim_driving_disp = true;
    if (tts_received != st.prev_tts_active) {
      st.prev_tts_active = tts_received;
      st.last_va_anim_ms = now_ms;
      out.va_transition_holdoff = true;
      out.sync_disp_poller = true;
      out.sync_disp_poller_val = true;
      st.idle_anim_ticks = 0U;
      if (out.bump_user_touch_ms) last_user_touch_ms() = now_ms;
      return out;
    }
    const uint32_t va_min_gap = va_frame_gap_for(kIsChipP4, tts_received || tts_audio_active);
    if (!render_in_flight && (now_ms - st.last_va_anim_ms >= va_min_gap)) {
      st.last_va_anim_ms = now_ms;
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 5. Home paused-music expiry & Atmospheric Motion Wallpaper (Home & Sky/Weather)
  const bool on_home_main = (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  const uint32_t pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  const bool pause_exp_imminent = (pause_exp_due_ms > 0U && pause_exp_due_ms <= 120U);
  const bool pause_exp_crossed =
      (on_home_main && st.prev_pause_exp_pending_20ms && pause_exp_due_ms == 0U);
  st.prev_pause_exp_pending_20ms = (on_home_main && pause_exp_due_ms > 0U);

  int act_y0 = 0, act_y1 = 0;
  const bool has_act_band = home_activity_band(act_y0, act_y1);
  if (panel_on && rs.nav.display_power_state == 0 && !page_occluded &&
      ((pause_exp_due_ms > 0U && pause_exp_due_ms <= 25U) || pause_exp_crossed)) {
    if (has_act_band) {
      out.band_y0 = act_y0;
      out.band_y1 = act_y1;
      if (pause_exp_due_ms > 0U) {
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = pause_exp_due_ms;
      } else {
        out.schedule_band_now = true;
      }
    } else if (pause_exp_crossed) {
      out.schedule_disp_now = true;
    }
  }

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "live");
  const auto &ac = area_ctx_state();
  const bool custom_wall = !ac.wallpaper_url.empty() &&
                           !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           wallpaper_loaded;
  const bool day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const bool sky_enabled =
      (resolve_backdrop_mode(rs.nav.gui_page, rs.nav.home_subpage, prefs.weather_background,
                             prefs.weather_app_background, weather_sim_active, custom_wall,
                             day_night_sky) == BackdropMode::LiveWeatherSky);

  bool sim_just_changed = false;
  bool sky_stepping = false;
  const bool home_or_weather_page =
      on_home_main || (rs.nav.gui_page == PageId::WEATHER && sky_enabled);
  if (panel_on && rs.nav.display_power_state == 0 && home_or_weather_page && !page_occluded) {
    sim_just_changed = weather_sim_dirty() || (sky_enabled != st.last_sky_enabled) || (last_amb_ms == 0U);
    if (sim_just_changed || (now_ms - st.last_cond_eval_ms >= 250U)) {
      weather_sim_dirty() = false;
      st.last_sky_enabled = sky_enabled;
      st.last_cond_eval_ms = now_ms;
      st.cached_has_motion =
          sky_enabled &&
          evaluate_sky_has_motion(sim_opt, weather_state().condition, weather_state().sun_state, now_ms);
      st.cached_has_fast_motion =
          st.cached_has_motion &&
          evaluate_sky_has_fast_motion(sim_opt, weather_state().condition, weather_state().sun_state, now_ms);
      st.cached_sky_is_fog =
          st.cached_has_motion &&
          evaluate_sky_is_fog(sim_opt, weather_state().condition, weather_state().sun_state);
    }
    sky_stepping =
        sky_enabled &&
        weather_sky_motion_stepping(motion_power, now_ms, touch_gesture().last_touch_ms, st.cached_has_motion);
  }

  const uint32_t home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  const bool home_card_rotate_window =
      (on_home_main && home_rotate_due_ms > 0U &&
       (home_rotate_due_ms <= 120U ||
        (rotate_period_ms > 0U && (now_ms % rotate_period_ms) <= 220U)));
  const bool greet_fading = is_wake_greeting_fading(now_ms, prefs.wake_greeting);
  const bool act_sliding = home_activity_slide_active(now_ms);
  const bool act_fade_settle = has_pending_home_activity_fade_settle(now_ms);
  const bool ui_overlay_animating =
      greet_fading || act_sliding || act_fade_settle || home_card_rotate_window ||
      pause_exp_imminent || pause_exp_crossed;
  const bool home_weather_active = on_home_main && (sky_enabled || ui_overlay_animating);
  const bool app_weather_active = (rs.nav.gui_page == PageId::WEATHER && sky_enabled);
  const bool touch_active = touch_gesture().active;

  if (panel_on && rs.nav.display_power_state == 0 &&
      (home_weather_active || app_weather_active) && !page_occluded) {
    if (rs.hw_motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    const bool touch_busy = touch_active || rs.nav.menu_scroll_active || dock_anim_active;
    if (!touch_busy && (sim_just_changed || ui_overlay_animating || sky_stepping)) {
      out.anim_driving_disp = true;
      if (greet_fading || act_sliding || act_fade_settle) {
        if (!greet_fading && !sky_stepping && has_act_band) {
          out.band_y0 = act_y0;
          out.band_y1 = act_y1;
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      } else if (sim_just_changed ||
                 (!weather_step_pending &&
                  ambient_step_ready(now_ms, last_amb_ms, last_end_ms, render_in_flight,
                                     kIsChipP4, speaker_audio_busy, va_visible, ringing_or_critical,
                                     !speaker_audio_busy && !kIsChipP4 && mww_running, kIsDsiPanel) &&
                  (st.cached_has_fast_motion || !sky_stepping ||
                   (now_ms - last_amb_ms >= kCalmSkyFrameGapMs)))) {
        out.record_ambient_ms = true;
        if (on_home_main && !sim_just_changed && sky_stepping && !st.cached_has_fast_motion && dock_y0 > 1) {
          calm_home_sky_band(
              dock_y0, act_y0,
              has_act_band && !act_sliding && !act_fade_settle,
              st.cached_sky_is_fog, SCREEN_H,
              out.band_y0, out.band_y1);
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      }
    }
  }

  // 6. Live MJPEG video streaming: keep 20 ms anim poller alive
  const bool video_stream_active = video_client().is_active();
  if (panel_on && (rs.nav.display_power_state == 0 || rs.nav.display_power_state == 1) && video_stream_active) {
    out.anim_driving_disp = true;
  }

  if (rs.nav.display_power_state == 0 || va_visible ||
      (rs.nav.display_power_state == 1 && video_stream_active)) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = out.anim_driving_disp;
  }

  const bool va_running_eff = va_running && !rs.voice.wake_word_verifying;
  const bool keep_anim_warm =
      out.anim_driving_disp || va_running_eff || tts_received ||
      (rs.nav.display_power_state == 0 && touch_active) ||
      is_music_lyrics_sync_imminent(now_ms, speaker_audio_busy);
  if (keep_anim_warm) {
    st.idle_anim_ticks = 0U;
  } else if (++st.idle_anim_ticks >= 2U) {
    st.idle_anim_ticks = 0U;
    out.stop_anim_poller = true;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  return out;
}

Cadence250msActions step_ui_cadence_250ms(
    uint32_t now_ms, bool wallpaper_loaded, bool va_running,
    std::string_view latest_fw_version, uint32_t rotate_period_ms) {
  auto &st = live_cadence_state();
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  Cadence250msActions out{};

  const bool on_home_main =
      (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  const uint32_t home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  const uint32_t pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  int act_y0 = 0, act_y1 = 0;
  const bool has_act_band = home_activity_band(act_y0, act_y1);

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "live");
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
  const bool vol_holdoff_reconciled =
      rs.music.expire_optimistic_holdoffs(media_state(), now_ms) ||
      rs.remote.expire_vol_holdoff(remote_state(), now_ms);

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
      if (st.prev_music_playing_250ms && !music_playing &&
          on_ambient_music && !rs.music.hud_active &&
          is_music_paused_effective(false, ms.is_local, ms.state)) {
        rs.music.hud_active = true;
        rs.music.hud_timer = now_ms;
        music_hud_changed = true;
      } else if (!st.prev_music_playing_250ms && music_playing &&
                 on_ambient_music && rs.music.hud_active) {
        rs.music.hud_timer = now_ms;
      }
      st.prev_music_playing_250ms = music_playing;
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
    st.prev_music_playing_250ms = false;
  }

  const bool sky_canvas_active = !va_visible && (bd_mode == BackdropMode::LiveWeatherSky);
  const bool anim_poller_running = ui_anim_poller_running();
  const bool qa_static_occluding =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  const bool overlay_occludes_page =
      qa_static_occluding || intercom_call_takeover_active() ||
      rs.alert.active || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;
  const bool va_busy = va_visible || (va_running && !rs.voice.wake_word_verifying) || rs.voice.tts_received;
  const bool intercom_ringing =
      intercom_call_takeover_active() && !intercom_call_state().is_active();
  const bool alert_or_critical_busy =
      rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
      intercom_ringing ||
      (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) ||
      (rs.alert.active && rs.alert.is_critical());
  const bool video_stream_active = video_client().is_active();

  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    const uint32_t period = (rotate_period_ms > 0U) ? rotate_period_ms : 8000U;
    const uint32_t cur_home_slot = now_ms / period;
    const bool home_slot_rotated = (on_home_main && cur_home_slot != st.prev_home_slot);
    const bool deck_rotates = (activity_source_mask() != 0U) && (home_rotate_due_ms > 0U);
    const bool home_rotate_imminent =
        !overlay_occludes_page && on_home_main && deck_rotates && (home_rotate_due_ms <= 300U);
    st.prev_home_slot = cur_home_slot;
    if (home_rotate_imminent) {
      out.ensure_anim_poller = true;
    }
    if (!overlay_occludes_page && home_slot_rotated && deck_rotates) {
      out.ensure_anim_poller = true;
      if (has_act_band) {
        out.band_y0 = act_y0;
        out.band_y1 = act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    const uint32_t pause_exp_due = on_home_main ? pause_exp_due_ms : 0U;
    const bool pause_exp_imminent =
        !overlay_occludes_page && (pause_exp_due > 0U && pause_exp_due <= 350U);
    const bool pause_exp_crossed =
        (on_home_main && st.prev_pause_exp_pending_250ms && pause_exp_due == 0U);
    st.prev_pause_exp_pending_250ms = on_home_main && (pause_exp_due > 0U);

    if (pause_exp_imminent) {
      out.ensure_anim_poller = true;
      if ((home_rotate_due_ms == 0U || pause_exp_due < home_rotate_due_ms) && has_act_band) {
        out.band_y0 = act_y0;
        out.band_y1 = act_y1;
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = pause_exp_due;
      }
    } else if (!overlay_occludes_page && pause_exp_crossed) {
      out.ensure_anim_poller = true;
      if (has_act_band) {
        out.band_y0 = act_y0;
        out.band_y1 = act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    if (!overlay_occludes_page &&
        (sky_canvas_active ||
         (rs.nav.gui_page == PageId::GAMES && game_uses_imu_tilt(rs.nav.active_game))) &&
        rs.hw_motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }

    if (!anim_poller_running) {
      bool page_anim_wake = false;
      if (!overlay_occludes_page) {
        const bool sky_motion_due =
            sky_canvas_active &&
            weather_sky_motion_stepping(
                motion_power, now_ms, touch_gesture().last_touch_ms,
                evaluate_sky_has_motion(sim_opt, weather_state().condition, weather_state().sun_state, now_ms));
        const uint32_t greet_age_ms = now_ms - wake_greeting_start_ms();
        const bool greet_fade_due =
            prefs.wake_greeting && wake_greeting_latched() && on_home_main &&
            (greet_age_ms >= (kWakeGreetingHoldMs - 260U) &&
             greet_age_ms <= (kWakeGreetingTotalMs + 250U));
        const uint32_t latest_in_clock =
            latest_monotonic_ts(touch_gesture().last_touch_ms, last_screen_wake_ms(), now_ms);
        const uint8_t cur_clock_face = effective_clock_face(prefs, rs, now_ms);
        const bool clock_sweep_due =
            (rs.nav.gui_page == PageId::CLOCK) &&
            (clock_smooth_sweep_active(motion_power, now_ms, latest_in_clock,
                                       cur_clock_face, prefs.show_clock_seconds) ||
             clock_face_needs_live_anim(cur_clock_face, prefs, rs, now_ms, false));
        const bool home_overlay_motion_due =
            home_activity_slide_active(now_ms) ||
            has_pending_home_activity_fade_settle(now_ms) ||
            is_home_activity_carousel_animating(now_ms);
        const bool nav_scroll_or_sim_dirty =
            any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
            any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
            any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
            is_music_lyrics_anim_active(now_ms, latter_runtime().is_local_mp_playing()) ||
            is_music_lyrics_sync_imminent(now_ms, latter_runtime().is_local_mp_playing()) ||
            rs.nav.menu_scroll_active || weather_sim_dirty();
        page_anim_wake =
            active_app_module(rs).needs_anim(rs, now_ms) ||
            clock_sweep_due || greet_fade_due || home_rotate_imminent || sky_motion_due ||
            pause_exp_imminent || pause_exp_crossed || home_overlay_motion_due ||
            nav_scroll_or_sim_dirty;
      }
      if (va_busy || alert_or_critical_busy || video_stream_active || page_anim_wake) {
        out.ensure_anim_poller = true;
      }
    }
  } else if ((va_busy || (rs.nav.display_power_state == 1 && video_stream_active)) &&
             !anim_poller_running) {
    out.ensure_anim_poller = true;
  }

  if (rs.nav.display_power_state != st.prev_disp_pwr) {
    const int prev_pwr = st.prev_disp_pwr;
    st.prev_disp_pwr = rs.nav.display_power_state;
    const bool pending_wallpaper_fetch =
        !ac.wallpaper_url.empty() &&
        !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
        ac.wallpaper_url != rs.music.loaded_wallpaper_url;
    if (prev_pwr != 0 && st.prev_disp_pwr == 0 && pending_wallpaper_fetch) {
      out.fetch_wallpaper = true;
    }
  }

  if (rs.nav.gui_page == PageId::SYSTEM &&
      (rs.nav.system_menu_mode == SystemMenuMode::UPDATE ||
       rs.nav.system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) &&
      rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    if (latest_fw_version != st.prev_fw_ver) {
      st.prev_fw_ver.assign(latest_fw_version.data(), latest_fw_version.size());
      out.fw_version_changed = true;
    }
  }

  const bool holdoff_visible_dirty =
      vol_holdoff_reconciled && rs.nav.display_power_state == 0 && !rs.nav.is_hibernating;
  if (music_hud_changed || remote_vol_auto_returned || holdoff_visible_dirty) {
    mark_dirty_full();
    out.schedule_disp_now = true;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  if (rs.nav.update_check_state == static_cast<int>(UpdateCheckState::Checking)) {
    if (out.fw_version_changed || (now_ms - rs.nav.update_check_timer >= 4000U)) {
      rs.nav.update_check_state = static_cast<int>(UpdateCheckState::Checked);
      rs.nav.update_check_timer = now_ms;
      mark_dirty_full();
      out.schedule_disp_now = true;
    }
  } else if (rs.nav.update_check_state == static_cast<int>(UpdateCheckState::Checked)) {
    if (out.fw_version_changed || (now_ms - rs.nav.update_check_timer >= 3500U)) {
      rs.nav.update_check_state = static_cast<int>(UpdateCheckState::Idle);
      mark_dirty_full();
      out.schedule_disp_now = true;
    }
  }
  return out;
}

CadenceScreensaverActions step_ui_cadence_screensaver_20ms(
    uint32_t now_ms, bool speaker_audio_busy, bool mww_running) noexcept {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool sc_on = rs.showcase.is_active(now_ms);
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
  CadenceScreensaverActions out{};
  bool driving = false;
  if (rs.nav.display_power_state == 1 && !va_visible && !rs.voice.wake_word_verifying && !rs.nav.is_hibernating) {
    const std::string_view ss_style(effective_screensaver_style_cstr(prefs, rs, now_ms));
    const bool is_clock_ss = (ss_style == "clock_face");
    if (!ss_style.empty() &&
        ss_style != "photo_frame" &&
        ss_style != "camera_view" &&
        (!is_clock_ss || screensaver_clock_needs_anim_tick(prefs, rs, now_ms))) {
      driving = true;
      constexpr bool kIsChipP4 = (LATTER_CHIP_P4 != 0);
      const bool usb_or_stationary =
          (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY || rs.hw_usb_connected || sc_on;
      const bool alert_ringing =
          rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
          (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm));
      if (!is_weather_step_pending(now_ms) &&
          screensaver_step_ready(now_ms, last_ambient_anim_ms(), last_disp_update_end_ms(),
                                 disp_render_in_flight(now_ms), kIsChipP4, usb_or_stationary,
                                 speaker_audio_busy, va_visible, alert_ringing,
                                 !speaker_audio_busy && !kIsChipP4 && mww_running)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }
  if (rs.nav.display_power_state == 1 && !va_visible) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = driving;
  }
  return out;
}

}  // namespace latter_ui
