#include "ui_pages.h"
#include "ui_app_module.h"
#include "hal_video_stream.h"
#include "touch_dispatch_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

namespace {

// Draws a solid black backdrop for rows outside `inner` (strictly honoring active clip band).
void fill_black_around_rect(Rgb565Surface &it, const CameraRect &inner, UiColor col_black) {
  const int cy0 = std::max(0, clip_y0());
  const int cy1 = std::min(SCREEN_H - 1, clip_y1());
  if (cy0 > cy1) return;

  if (inner.w <= 0 || inner.h <= 0) {
    fill_rect_row_major(it, 0, cy0, SCREEN_W, cy1 - cy0 + 1, col_black);
    return;
  }
  const int iy0 = std::clamp(inner.y0, 0, SCREEN_H);
  const int iy1 = std::clamp(inner.y0 + inner.h - 1, -1, SCREEN_H - 1);
  if (cy0 < iy0) {
    const int top_end = std::min(cy1, iy0 - 1);
    if (top_end >= cy0) {
      fill_rect_row_major(it, 0, cy0, SCREEN_W, top_end - cy0 + 1, col_black);
    }
  }
  if (cy1 > iy1) {
    const int bot_start = std::max(cy0, iy1 + 1);
    if (cy1 >= bot_start) {
      fill_rect_row_major(it, 0, bot_start, SCREEN_W, cy1 - bot_start + 1, col_black);
    }
  }
  const int mid_y0 = std::max(cy0, iy0);
  const int mid_y1 = std::min(cy1, iy1);
  if (mid_y1 >= mid_y0) {
    const int mh = mid_y1 - mid_y0 + 1;
    if (inner.x0 > 0) {
      fill_rect_row_major(it, 0, mid_y0, std::min(inner.x0, SCREEN_W), mh, col_black);
    }
    const int rx0 = inner.x0 + inner.w;
    if (rx0 < SCREEN_W) {
      fill_rect_row_major(it, std::max(0, rx0), mid_y0, SCREEN_W - std::max(0, rx0), mh, col_black);
    }
  }
}

void draw_cameras_mode_icon(Rgb565Surface &it, int global_idx,
                            int bx, int by, int icon_r,
                            UiColor fg_col, bool shadow, void *) {
  if (global_idx == CamerasTab::GRID) {
    ui::draw_icon_grid_2x2(it, bx, by, icon_r, fg_col, shadow);
  } else if (global_idx == CamerasTab::SINGLE) {
    ui::draw_icon_camera(it, bx, by, icon_r, fg_col, shadow);
  } else if (global_idx == CamerasTab::PINNED) {
    render_mdi_icon(it, "mdi:pin", bx, by, std::max(14, 2 * icon_r), fg_col, shadow, "mdi:pin");
  } else {
    ui::draw_icon_carousel(it, bx, by, icon_r, fg_col, shadow);
  }
}

void draw_cam_chev_left(Rgb565Surface &it, int cx, int cy, int r,
                        UiColor col, bool shadow, void *) {
  ui::draw_icon_chevron(it, cx, cy, r, false, col, shadow);
}

void draw_cam_chev_right(Rgb565Surface &it, int cx, int cy, int r,
                         UiColor col, bool shadow, void *) {
  ui::draw_icon_chevron(it, cx, cy, r, true, col, shadow);
}

void render_cameras_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                             int active_tab, int cam_count, bool has_pinned) {
  if (cam_count <= 1) return;
  const int slot_cnt = has_pinned ? 4 : 3;
  ui::mode_bar(it, ctx.cx, slot_cnt, std::clamp(active_tab, 0, slot_cnt - 1), 0,
               ctx.theme_primary, ctx.col_white, draw_cameras_mode_icon);
}

bool can_draw_camera_snapshot(const UiFrameContext &ctx, const CamerasRuntimeState &cams_rt,
                              const CameraRecord *cam, bool snapshot_mode, bool want_fill,
                              bool want_rot90) noexcept {
  if (!snapshot_mode || !ctx.camera_snapshot_art.valid() || cams_rt.loaded_snapshot_is_grid) {
    return false;
  }
  if (!cams_rt.loaded_snapshot_entity.empty()) {
    if (cam != nullptr && cams_rt.loaded_snapshot_entity != cam->entity_id) return false;
    if (cams_rt.loaded_snapshot_fill != want_fill ||
        cams_rt.loaded_snapshot_rot90 != want_rot90) {
      return false;
    }
  }
  return true;
}

void render_camera_quick_reply_sheet(Rgb565Surface &it, const UiFrameContext &ctx,
                                     const CameraRecord *cam) {
  const auto &ly = layout();
  auto &rs = runtime_state();

  render_page_header(it, ctx.cx, "QUICK REPLY", ctx.font_small);
  if (!rs.intercom.cam_intercom_status.empty() &&
      (ctx.now_ms - rs.intercom.cam_status_ms < 3200U)) {
    render_sub_header(it, ctx.cx, rs.intercom.cam_intercom_status, ctx.font_small, ctx.col_silver);
  }

  static std::vector<std::string> replies;
  replies.clear();
  const int reply_cnt = resolved_doorbell_reply_phrases(cameras_state(), replies);
  const bool can_unlock = (cam != nullptr) && cam->has_unlock();
  const int total_rows = reply_cnt + (can_unlock ? 1 : 0);
  const int per_pg = camera_quick_reply_per_page();
  const int total_pages = std::max(1, (total_rows + per_pg - 1) / per_pg);
  rs.cameras.quick_reply_page = std::clamp(rs.cameras.quick_reply_page, 0, total_pages - 1);
  const int start_i = rs.cameras.quick_reply_page * per_pg;
  const int vis_cnt = std::min(per_pg, std::max(0, total_rows - start_i));
  const int bounce_y = edge_bounce().offset_px(PageId::CAMERAS, GestureAxisLock::Vertical,
                                               ctx.now_ms, LATTER_PANEL_PPI);

  // Adaptive list geometry (4 rows on 360x360R, 5 rows on Pocket/Mobile/Desk+)
  const int row_h = (per_pg < 5) ? ly.list_h : ly.slot5_h;
  for (int slot = 0; slot < vis_cnt; ++slot) {
    const int idx = start_i + slot;
    const int y = ly.list_row_y(slot) + bounce_y;
    if (idx < reply_cnt) {
      const uint16_t reply_wid = (slot < kMaxCamReplyHitSlots)
                                     ? static_cast<uint16_t>(WidgetId::CAM_REPLY_BASE + slot)
                                     : WidgetId::NONE;
      ui::list_row(it, ctx.cx, y, ly.list_card_w, row_h, replies[static_cast<size_t>(idx)].c_str(), nullptr,
                   ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                   ctx.col_white, ctx.col_slate, ctx.font_small,
                   reply_wid, kHitTap, static_cast<int16_t>(idx));
    } else if (can_unlock) {
      const char *lbl = cam->unlock_is_lock() ? "Unlock Door" : "Open Garage";
      ui::list_row(it, ctx.cx, y, ly.list_card_w, row_h, lbl, nullptr,
                   ui::chrome_card_bg_on(), ctx.col_gold,
                   ctx.col_white, ctx.col_slate, ctx.font_small,
                   WidgetId::CAM_UNLOCK_BTN, kHitTap, 0);
    }
  }
  if (total_pages > 1) {
    render_vertical_page_pips(it, rs.cameras.quick_reply_page > 0,
                              rs.cameras.quick_reply_page + 1 < total_pages,
                              ctx.col_bg, ctx.col_silver);
  }

  render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
}

void render_cameras_grid_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                             const CameraRecord *cams, int cam_count, int pinned_idx) {
  auto &rs = runtime_state();
  const auto &ly = layout();
  const int total_pages = std::max(1, (cam_count + 3) / 4);
  rs.cameras.grid_page = std::clamp(rs.cameras.grid_page, 0, total_pages - 1);
  const int page_start = rs.cameras.grid_page * 4;
  const int vis_cnt = std::min(4, std::max(0, cam_count - page_start));

  CameraGridGeom g = compute_camera_grid_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0, total_pages > 1);
  const int bounce_x = edge_bounce().offset_px(PageId::CAMERAS, GestureAxisLock::Horizontal,
                                               ctx.now_ms, LATTER_PANEL_PPI);
  if (bounce_x != 0) {
    g.frame.x0 = std::clamp(g.frame.x0 + bounce_x, 0, std::max(0, SCREEN_W - g.frame.w));
    for (int q = 0; q < 4; ++q) {
      g.tiles[q].x0 = g.frame.x0 + (q % 2) * g.tiles[q].w;
    }
  }

  rs.cameras.video_y0 = g.frame.y0;
  rs.cameras.video_y1 = g.frame.y1();

  fill_black_around_rect(it, g.frame, ctx.col_black);

  // Blit live 2x2 server-composited MJPEG grid frame (or single-frame grid snapshot in Snapshots mode)
  // D-115: Always fill edge-to-edge in 2x2 Grid (clip to bezel on round panels); Single preserves native aspect.
  const auto &prefs = persisted_prefs();
  const auto &cs = cameras_state();
  const bool snapshot_mode = (prefs.camera_stream_mode == 2U) || cs.camera_stream_url.empty();
  const bool clip_round = (LATTER_ROUND_DISPLAY != 0);
  bool drew_live = false;
  if (!snapshot_mode) {
    ScopedVideoFrame frame;
    if (frame.valid()) {
      drew_live = blit_rgb565_fitted_frame(it, frame.data(), frame.width(), frame.height(),
                                           g.frame, /*fill=*/true, clip_round);
    }
  }
  if (!drew_live && snapshot_mode && ctx.camera_snapshot_art.valid() &&
      rs.cameras.loaded_snapshot_is_grid &&
      rs.cameras.loaded_snapshot_grid_page == rs.cameras.grid_page) {
    drew_live = blit_rgb565_fitted_frame(
        it, ctx.camera_snapshot_art.data, ctx.camera_snapshot_art.width,
        ctx.camera_snapshot_art.height, g.frame, /*fill=*/true, clip_round);
  }

  const int mid_x = g.frame.x0 + g.frame.w / 2;
  const int mid_y = g.frame.y0 + g.frame.h / 2;
  if (!drew_live) {
    fill_rect_row_major(it, g.frame.x0, g.frame.y0, g.frame.w, g.frame.h, ctx.col_black);
    const char *st_lbl =
        snapshot_mode
            ? (cs.camera_stream_url.empty() ? "Stream unavailable" : "Loading...")
            : ((video_client().state() == VideoStreamState::ERROR) ? "Unavailable" : "Connecting...");
    for (int q = 0; q < vis_cnt; ++q) {
      const auto &tr = g.tiles[q];
      int pcx = tr.cx();
      int pcy = tr.cy();
      if (LATTER_ROUND_DISPLAY != 0) {
        pcx = (q % 2 == 0) ? (tr.x0 + (tr.w * 60) / 100) : (tr.x0 + (tr.w * 40) / 100);
        pcy = (q < 2) ? (tr.y0 + (tr.h * 56) / 100) : tr.cy();
      }
      ui::draw_icon_camera(it, pcx, pcy - dp_px(8), dp_px(14), ctx.col_slate, false);
      fast_print(it, pcx, pcy + dp_px(14), ctx.font_micro, ctx.col_slate, TextAlign::CENTER, st_lbl);
    }
  }

  // Zero-frame 2 px hairline center crosshair only (no outer border lines)
  fill_rect_row_major(it, std::max(0, mid_x - 1), g.frame.y0, 2, g.frame.h, ctx.col_black);
  fill_rect_row_major(it, g.frame.x0, std::max(0, mid_y - 1), g.frame.w, 2, ctx.col_black);

  // Floating compact single-row pager [‹] 1 / N [›] ONLY when > 4 cameras (no "CAMERAS" title)
  int pager_hit_bot = 0;
  if (total_pages > 1) {
    const int btn_r = std::max(14, dp_px(16));
    const int min_r = (ly.min_hit_px() + 1) / 2;
    const int hit_pad = std::max(dp_px(4), min_r - btn_r);
    const int span_w = std::min(ly.band_safe_span(ly.hdr_y, 2 * btn_r, dp_px(14)), dp_px(164));
    const int lx = ctx.cx - span_w / 2 + btn_r;
    const int rx = ctx.cx + span_w / 2 - btn_r;
    const int ir = dock_icon_r_for(btn_r);

    render_glass_circle(it, lx, ly.hdr_y, btn_r, ui::chrome_card_bg_off(), ui::chrome_card_brd_on());
    ui::draw_icon_chevron(it, lx, ly.hdr_y, ir, false, ctx.col_white, true);
    frame_hits().add_circle(lx, ly.hdr_y, btn_r, WidgetId::CAM_GRID_PREV_BTN,
                            kHitTap | kHitCircle, -1, hit_pad);

    render_glass_circle(it, rx, ly.hdr_y, btn_r, ui::chrome_card_bg_off(), ui::chrome_card_brd_on());
    ui::draw_icon_chevron(it, rx, ly.hdr_y, ir, true, ctx.col_white, true);
    frame_hits().add_circle(rx, ly.hdr_y, btn_r, WidgetId::CAM_GRID_NEXT_BTN,
                            kHitTap | kHitCircle, 1, hit_pad);

    char badge[32];
    std::snprintf(badge, sizeof(badge), "%d / %d", rs.cameras.grid_page + 1, total_pages);
    ui::shadow_print(it, ctx.cx, ly.hdr_y, ctx.font_small, ctx.col_white, TextAlign::CENTER, badge);
    pager_hit_bot = ly.hdr_y + btn_r + hit_pad;
  }

  // Minimal bare shadowed overlay labels (zero dark caption bar; equator-tucked on round/curved panels)
  const bool curved_panel = (LATTER_ROUND_DISPLAY != 0) || (LATTER_CORNER_R >= dp_px(48));
  for (int q = 0; q < vis_cnt; ++q) {
    const int cam_idx = page_start + q;
    const auto &tr = g.tiles[q];
    if (curved_panel) {
      const bool left_col = (q % 2 == 0);
      const bool top_row = (q < 2);
      const int lx = left_col ? (tr.x0 + dp_px(14)) : (mid_x + dp_px(8));
      const int max_lw = std::max(32, (left_col ? (mid_x - lx - dp_px(8)) : (tr.x1() - lx - dp_px(14))));
      const int ly_lbl = top_row ? (mid_y - dp_px(5)) : (mid_y + dp_px(6));
      const TextAlign al = top_row ? TextAlign::BOTTOM_LEFT : TextAlign::TOP_LEFT;
      const std::string fit_name = fit_text_to_width_font(cams[cam_idx].name, max_lw, ctx.font_micro);
      ui::shadow_print(it, lx, ly_lbl, ctx.font_micro, ctx.col_white, al, fit_name.c_str());
    } else {
      const int lx = tr.x0 + dp_px(8);
      const int ly_lbl = tr.y1() - dp_px(5);
      const int max_lw = std::max(32, tr.w - dp_px(16));
      const std::string fit_name = fit_text_to_width_font(cams[cam_idx].name, max_lw, ctx.font_micro);
      ui::shadow_print(it, lx, ly_lbl, ctx.font_micro, ctx.col_white, TextAlign::BOTTOM_LEFT, fit_name.c_str());
    }

    const int hit_y0 = (q < 2 && total_pages > 1) ? std::max(tr.y0, pager_hit_bot + 2) : tr.y0;
    const int hit_y1 = (q >= 2 && LATTER_ROUND_DISPLAY != 0)
                           ? std::min(tr.y1(), ly.app_dock_y - ly.dock_r - 2)
                           : tr.y1();
    frame_hits().add_rect(tr.x0, hit_y0, tr.w, std::max(1, hit_y1 - hit_y0 + 1),
                          static_cast<uint16_t>(WidgetId::CAM_GRID_TILE_BASE + q),
                          kHitTap, static_cast<int16_t>(cam_idx));
  }

  render_cameras_mode_bar(it, ctx, CamerasTab::GRID, cam_count, pinned_idx >= 0);
}

void render_cameras_single_or_pinned_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                                         const CameraRecord *cams, int cam_count,
                                         int pinned_idx, bool is_pinned_tab) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ly = layout();
  const auto &cs = cameras_state();

  const CameraRecord *cam = nullptr;
  if (is_pinned_tab && pinned_idx >= 0 && pinned_idx < cam_count) {
    cam = &cams[pinned_idx];
  } else {
    if (cam_count > 0) {
      rs.cameras.selected_idx = std::clamp(rs.cameras.selected_idx, 0, cam_count - 1);
      cam = &cams[rs.cameras.selected_idx];
    } else {
      rs.cameras.selected_idx = 0;
    }
  }

  if (rs.cameras.quick_reply_open) {
    render_camera_quick_reply_sheet(it, ctx, cam);
    return;
  }

  const bool want_fill = rs.cameras.effective_fill(prefs);
  const CameraRect vp = compute_uncropped_video_viewport(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, want_fill);
  rs.cameras.video_y0 = vp.y0;
  rs.cameras.video_y1 = vp.y1();

  fill_black_around_rect(it, vp, ctx.col_black);

  bool drew_frame = false;
  const bool snapshot_mode = (prefs.camera_stream_mode == 2U) || cs.camera_stream_url.empty();
  if (!snapshot_mode) {
    ScopedVideoFrame frame;
    if (frame.valid()) {
      drew_frame = blit_rgb565_fitted_frame(it, frame.data(), frame.width(), frame.height(),
                                            vp, want_fill, want_fill);
    }
  }
  if (!drew_frame &&
      can_draw_camera_snapshot(ctx, rs.cameras, cam, snapshot_mode, want_fill, rs.cameras.landscape_mode)) {
    drew_frame = blit_rgb565_fitted_frame(
        it, ctx.camera_snapshot_art.data, ctx.camera_snapshot_art.width,
        ctx.camera_snapshot_art.height, vp, want_fill, want_fill);
  }
  if (!drew_frame) {
    const char *cam_title = (cam != nullptr) ? cam->name.c_str() : "Camera";
    const char *sub = (video_client().state() == VideoStreamState::ERROR)
                          ? "Reconnecting..."
                          : "Connecting to live feed...";
    render_camera_video_placeholder(it, ctx, vp, cam_title, sub, ctx.col_slate);
  }

  // Live Doorbell PTT Banner (D-066): NEVER hide live video during talk!
  if (rs.voice.intercom_turn) {
    const int banner_y = SCREEN_H - dp_px(LATTER_ROUND_DISPLAY ? 76 : 60);
    const int tap_h = std::max(1, banner_y - ly.min_hit_px() / 2 - dp_px(8));
    frame_hits().add_rect(0, 0, SCREEN_W, tap_h, WidgetId::CAM_VIDEO_TAP, kHitTap);
    render_doorbell_ptt_banner(it, ctx, banner_y);
    return;
  }

  // Configurable auto-hiding HUD (0 = Always On; keep HUD visible while talking/listening)
  const bool show_hud = is_camera_hud_visible(rs, prefs);
  if (!show_hud) {
    frame_hits().add_rect(0, 0, SCREEN_W, SCREEN_H, WidgetId::CAM_VIDEO_TAP, kHitTap);
    return;
  }

  // D-048 / D-070 / D-097: Bare shadowed camera title + [‹]/[›] on Single when > 1 camera (locked on Pinned).
  const bool show_pager = !is_pinned_tab && (cam_count > 1);
  const std::string title_raw = (cam != nullptr) ? cam->name : std::string("Camera");
  const int pager_bot = ui::header_pager_bar(it, ctx.cx, ly.hdr_y, title_raw, ctx.font_small, ctx.col_white,
                                             show_pager, WidgetId::CAM_PREV_BTN, WidgetId::CAM_NEXT_BTN);

  // Portrait-only 90° rotate pill (cleared strictly below header_pager_bar 7mm hit halo)
  int top_hud_bot = show_pager ? (pager_bot + 1) : 0;
  if (SCREEN_H > SCREEN_W) {
    const int rot_h = std::max(34, dp_px(36));
    const int rot_w = std::max(68, dp_px(76));
    const int rot_pad = std::max(0, (ly.min_hit_px() - rot_h + 1) / 2);
    const int sub_y = std::max(ly.sub_hdr_y + dp_px(10), pager_bot + rot_h / 2 + rot_pad + dp_px(4));
    top_hud_bot = std::max(top_hud_bot, sub_y + rot_h / 2 + rot_pad + 1);
    ui::action_pill_centered(it, ctx.cx, rot_w, sub_y, rot_h,
                             rs.cameras.landscape_mode ? ctx.theme_primary : ui::chrome_card_brd_on(),
                             rs.cameras.landscape_mode ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                             "90\xC2\xB0", ctx.col_white, ctx.font_small,
                             WidgetId::CAM_ORIENT_BTN, kHitTap);
  }

  // Per-camera configured action pills row above the mode bar (or at dock slot when 1 camera hides mode bar)
  const bool can_listen = (cam != nullptr) && cam->has_audio();
  const bool can_talk = (cam != nullptr) && cam->has_talkback();
  const bool can_reply = (cam != nullptr) && cam->show_reply();
  const bool can_unlock = (cam != nullptr) && cam->has_unlock();

  ui::ActionPillSpec btns[4]{};
  int btn_cnt = 0;
  if (can_listen) {
    const bool act = cam_listen_active() || cam_call_active();
    btns[btn_cnt++] = {
        act ? "Mute" : "Listen", WidgetId::CAM_LISTEN_BTN,
        act ? ctx.theme_primary : ui::chrome_card_brd_on(),
        act ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
        ctx.col_white, 0, act ? "mdi:volume-off" : "mdi:volume-high"};
  }
  if (can_talk) {
    const bool act = cam_intercom_ptt_active();
    btns[btn_cnt++] = {
        act ? "Stop" : "Talk", WidgetId::CAM_PTT_BTN,
        act ? ctx.col_red : ctx.theme_primary,
        act ? ui::chrome_danger_bg() : ui::chrome_card_bg_on(),
        ctx.col_white, 0, act ? "mdi:microphone-off" : "mdi:microphone"};
  }
  if (can_reply && btn_cnt < 4) {
    btns[btn_cnt++] = {"Reply", WidgetId::CAM_REPLY_MENU_BTN,
                       ui::chrome_card_brd_on(), ui::chrome_card_bg_off(),
                       ctx.col_white, 0, "mdi:message-reply-text"};
  }
  if (can_unlock && btn_cnt < 4) {
    btns[btn_cnt++] = {
        cam->unlock_is_lock() ? "Unlock" : "Open", WidgetId::CAM_UNLOCK_BTN,
        ctx.theme_primary, ui::chrome_card_bg_on(), ctx.col_white, 0,
        cam->unlock_is_lock() ? "mdi:lock-open" : "mdi:garage-open"};
  }

  const bool show_mode_bar = (cam_count > 1);
  const int act_h = std::max(38, dp_px(40));
  const int mode_bar_top = ly.app_dock_y - ly.dock_r - std::max(2, dp_px(3));
  const int act_y = show_mode_bar
      ? (mode_bar_top - dp_px(14) - act_h / 2)
      : ((LATTER_ROUND_DISPLAY || LATTER_CORNER_R >= 64) ? (ly.app_dock_y - dp_px(24)) : ly.app_dock_y);
  const int act_pad = std::max(0, (ly.min_hit_px() - act_h + 1) / 2);
  const int bot_hud_top = (btn_cnt > 0)
      ? (act_y - act_h / 2 - act_pad - 1)
      : (show_mode_bar ? (ly.app_dock_y - ly.dock_hit_r() - 1) : SCREEN_H);
  if (bot_hud_top > top_hud_bot) {
    frame_hits().add_rect(0, top_hud_bot, SCREEN_W, bot_hud_top - top_hud_bot,
                          WidgetId::CAM_VIDEO_TAP, kHitTap);
  }
  if (btn_cnt > 0) {
    const int row_max_w = std::min({ly.max_content_w(380), dp_px(376),
                                    ly.safe_span(act_y, dp_px(14))});
    if (btn_cnt == 4 && row_max_w < btn_cnt * dp_px(76)) {
      // Narrow-screen icon-only 4-pill fallback so labels never crush to ellipsis
      const int gap = std::max(4, dp_px(6));
      const int pw = std::max(ly.min_hit_px(), (row_max_w - 3 * gap) / 4);
      const int tot_w = 4 * pw + 3 * gap;
      const int rx0 = ctx.cx - tot_w / 2;
      for (int b = 0; b < 4; ++b) {
        const int bx = rx0 + b * (pw + gap);
        ui::action_pill(it, bx, pw, act_y, act_h, btns[b].border_c, btns[b].bg_c,
                        nullptr, btns[b].text_c, nullptr, WidgetId::NONE,
                        0, 0, -1, btns[b].leading_mdi);
        frame_hits().add_rect(bx, act_y - act_h / 2, pw, act_h, btns[b].widget_id,
                              kHitTap, btns[b].param, act_pad);
      }
    } else {
      for (int b = 0; b < btn_cnt; ++b) btns[b].leading_mdi = nullptr;
      ui::action_pill_row(it, act_y, act_h, row_max_w,
                          dp_px(104), dp_px(8), btns, btn_cnt, ctx.font_small, dp_px(12));
    }
  }

  if (!rs.intercom.cam_intercom_status.empty() &&
      (ctx.now_ms - rs.intercom.cam_status_ms < 3200U)) {
    ui::shadow_print(it, ctx.cx, act_y - act_h / 2 - dp_px(14), ctx.font_small,
                     ctx.col_silver, TextAlign::CENTER,
                     rs.intercom.cam_intercom_status.c_str());
  }

  render_cameras_mode_bar(it, ctx, is_pinned_tab ? CamerasTab::PINNED : CamerasTab::SINGLE,
                          cam_count, pinned_idx >= 0);
}

void render_cameras_carousel_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                                 const CameraRecord *cams, int cam_count, int pinned_idx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ly = layout();
  const auto &cs = cameras_state();

  std::vector<int> car_indices;
  const int car_cnt = collect_carousel_camera_indices(cams, cam_count, car_indices);
  const CameraRecord *cam = nullptr;
  if (car_cnt > 0) {
    rs.cameras.carousel_idx = std::clamp(rs.cameras.carousel_idx, 0, car_cnt - 1);
    cam = &cams[car_indices[static_cast<size_t>(rs.cameras.carousel_idx)]];
  }

  const bool want_fill = rs.cameras.effective_fill(prefs);
  const CameraRect vp = compute_uncropped_video_viewport(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, want_fill);
  rs.cameras.video_y0 = vp.y0;
  rs.cameras.video_y1 = vp.y1();

  fill_black_around_rect(it, vp, ctx.col_black);

  bool drew_frame = false;
  const bool snapshot_mode = (prefs.camera_stream_mode == 2U) || cs.camera_stream_url.empty();
  if (!snapshot_mode) {
    ScopedVideoFrame frame;
    if (frame.valid()) {
      drew_frame = blit_rgb565_fitted_frame(it, frame.data(), frame.width(), frame.height(),
                                            vp, want_fill, want_fill);
    }
  }
  if (!drew_frame && can_draw_camera_snapshot(ctx, rs.cameras, cam, snapshot_mode, want_fill, false)) {
    drew_frame = blit_rgb565_fitted_frame(
        it, ctx.camera_snapshot_art.data, ctx.camera_snapshot_art.width,
        ctx.camera_snapshot_art.height, vp, want_fill, want_fill);
  }
  if (!drew_frame) {
    render_camera_video_placeholder(it, ctx, vp,
                                    (cam != nullptr) ? cam->name.c_str() : "Carousel",
                                    "Connecting to live feed...", ctx.col_slate);
  }

  const bool show_hud = is_camera_hud_visible(rs, prefs);
  const bool paused_hidden = rs.cameras.carousel_paused && !show_hud;

  // Bare shadowed camera name + thin dwell progress bar (when paused + HUD hidden, append "• Paused" and hide track)
  const int cap_y = ly.hdr_y;
  std::string cap_txt = (cam != nullptr) ? cam->name : std::string("Cameras");
  if (car_cnt > 1) {
    char idx_buf[32];
    std::snprintf(idx_buf, sizeof(idx_buf), " (%d/%d)", rs.cameras.carousel_idx + 1, car_cnt);
    cap_txt += idx_buf;
  }
  if (paused_hidden) {
    cap_txt += " \xE2\x80\xA2 Paused";
  }
  const int cap_w = std::min(ly.max_content_w(), ly.safe_span(cap_y, dp_px(24)));
  const std::string fit_cap = fit_text_to_width_font(cap_txt, cap_w - 18, ctx.font_small);
  ui::shadow_print(it, ctx.cx, cap_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER, fit_cap.c_str());

  if (car_cnt > 1 && !paused_hidden) {
    const uint32_t dwell_ms = prefs.camera_carousel_interval_ms();
    const uint32_t elapsed = (rs.cameras.carousel_last_advance_ms > 0U &&
                              ctx.now_ms >= rs.cameras.carousel_last_advance_ms)
                                 ? (ctx.now_ms - rs.cameras.carousel_last_advance_ms)
                                 : 0U;
    const float frac = rs.cameras.carousel_paused
                           ? 0.0f
                           : std::clamp(static_cast<float>(elapsed) / static_cast<float>(std::max<uint32_t>(1000U, dwell_ms)),
                                        0.0f, 1.0f);
    const int bar_y = cap_y + dp_px(16);
    const int bar_w = std::min(dp_px(180), ly.safe_span(bar_y, dp_px(28)));
    const int bar_x = ctx.cx - bar_w / 2;
    fill_rect_row_major(it, bar_x, bar_y, bar_w, 3, kChromeDwellTrack);
    const int fill_w = static_cast<int>(std::lround(static_cast<float>(bar_w) * frac));
    if (fill_w > 0) {
      fill_rect_row_major(it, bar_x, bar_y, fill_w, 3, ctx.theme_primary);
    }
  }

  if (!show_hud) {
    frame_hits().add_rect(0, 0, SCREEN_W, SCREEN_H, WidgetId::CAM_VIDEO_TAP, kHitTap);
    return;
  }

  // HUD controls: [‹] | Pause/Resume | [›] above mode bar
  const int ctrl_h = std::max(38, dp_px(40));
  const int mode_bar_top = ly.app_dock_y - ly.dock_r - std::max(2, dp_px(3));
  const int ctrl_y = mode_bar_top - dp_px(14) - ctrl_h / 2;
  const int ctrl_pad = std::max(0, (ly.min_hit_px() - ctrl_h + 1) / 2);
  const int bot_hud_top = std::max(1, ctrl_y - ctrl_h / 2 - ctrl_pad - 1);
  frame_hits().add_rect(0, 0, SCREEN_W, bot_hud_top, WidgetId::CAM_VIDEO_TAP, kHitTap);
  const int pause_w = std::max(96, dp_px(118));
  ui::action_pill_centered(it, ctx.cx, pause_w, ctrl_y, ctrl_h,
                           rs.cameras.carousel_paused ? ctx.theme_primary : ui::chrome_card_brd_on(),
                           rs.cameras.carousel_paused ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                           rs.cameras.carousel_paused ? "Resume" : "Pause",
                           ctx.col_white, ctx.font_small,
                           WidgetId::CAM_CAROUSEL_PAUSE_BTN, kHitTap);
  if (car_cnt > 1) {
    const int btn_r = ctrl_h / 2;
    const int btn_hit_r = std::max(btn_r, (ly.min_hit_px() + 1) / 2);
    const int gap = std::max(dp_px(12), (btn_hit_r - btn_r) + dp_px(6));
    ui::icon_circle_button(it, ctx.cx - pause_w / 2 - gap - btn_r, ctrl_y, btn_r,
                           ui::chrome_card_bg_off(), ui::chrome_card_brd_on(), ctx.col_white,
                           draw_cam_chev_left, nullptr, WidgetId::CAM_PREV_BTN);
    ui::icon_circle_button(it, ctx.cx + pause_w / 2 + gap + btn_r, ctrl_y, btn_r,
                           ui::chrome_card_bg_off(), ui::chrome_card_brd_on(), ctx.col_white,
                           draw_cam_chev_right, nullptr, WidgetId::CAM_NEXT_BTN);
  }

  render_cameras_mode_bar(it, ctx, CamerasTab::CAROUSEL, cam_count, pinned_idx >= 0);
}

}  // namespace

void render_camera_video_placeholder(Rgb565Surface &it, const UiFrameContext &ctx,
                                     const CameraRect &vp, const char *title, const char *subtitle,
                                     UiColor icon_col) {
  fill_rect_row_major(it, vp.x0, vp.y0, vp.w, vp.h, kChromeGridBg);
  const bool has_title = (title != nullptr && title[0] != '\0');
  const bool has_sub = (subtitle != nullptr && subtitle[0] != '\0');
  const int icon_r = std::min(dp_px(22), std::max(12, vp.h / 6));
  const int line_h = std::max(dp_px(18), kAutoFonts.small);
  const int pad_y = std::min(dp_px(8), std::max(2, vp.h / 8));
  VStackItem items[3]{};
  int n = 0;
  items[n++] = {2 * icon_r, 0, -1};
  int title_idx = -1;
  int sub_idx = -1;
  if (has_title) {
    title_idx = n;
    items[n++] = {line_h, dp_px(kGapRelatedDp), dp_px(4)};
  }
  if (has_sub) {
    sub_idx = n;
    items[n++] = {line_h, has_title ? dp_px(kGapTightDp) : dp_px(kGapRelatedDp), dp_px(4)};
  }
  const VStackLayout vs = solve_vstack(
      vp.y0 + pad_y, vp.y0 + vp.h - pad_y, items, n, true, kVStackOpticalTopPct);

  ui::draw_icon_camera(it, vp.cx(), vs.cy[0], icon_r, icon_col, true);
  if (title_idx >= 0) {
    const std::string fit = fit_text_to_width_font(std::string(title), std::max(60, vp.w - dp_px(24)), ctx.font_small);
    ui::shadow_print(it, vp.cx(), vs.cy[title_idx], ctx.font_small, ctx.col_white,
                     TextAlign::CENTER, fit.c_str());
  }
  if (sub_idx >= 0) {
    const std::string fit = fit_text_to_width_font(std::string(subtitle), std::max(60, vp.w - dp_px(24)), ctx.font_small);
    ui::shadow_print(it, vp.cx(), vs.cy[sub_idx], ctx.font_small, ctx.col_slate,
                     TextAlign::CENTER, fit.c_str());
  }
}

// ==============================================================================
// Shared RGB565 Fitted Scanline Blitter & Live Doorbell PTT Overlay Banner
// ==============================================================================

bool blit_rgb565_fitted_frame(Rgb565Surface &it, const uint16_t *src,
                              int src_w, int src_h, const CameraRect &dst_rect,
                              bool fill, bool clip_round_bezel) {
  if (src == nullptr || src_w <= 0 || src_h <= 0 || dst_rect.w <= 0 || dst_rect.h <= 0) {
    return false;
  }
  backdrop_active() = true;

  const CameraRect fit_r = compute_video_display_rect(dst_rect, src_w, src_h, fill);
  // Paint black letterbox strips inside dst_rect outside fit_r
  if (!fill && (fit_r.x0 > dst_rect.x0 || fit_r.y0 > dst_rect.y0 ||
                fit_r.w < dst_rect.w || fit_r.h < dst_rect.h)) {
    const UiColor black = kChromeShadow;
    if (fit_r.y0 > dst_rect.y0) {
      fill_rect_row_major(it, dst_rect.x0, dst_rect.y0, dst_rect.w, fit_r.y0 - dst_rect.y0, black);
    }
    const int fit_y_end = fit_r.y0 + fit_r.h;
    const int dst_y_end = dst_rect.y0 + dst_rect.h;
    if (dst_y_end > fit_y_end) {
      fill_rect_row_major(it, dst_rect.x0, fit_y_end, dst_rect.w, dst_y_end - fit_y_end, black);
    }
    if (fit_r.x0 > dst_rect.x0) {
      fill_rect_row_major(it, dst_rect.x0, fit_r.y0, fit_r.x0 - dst_rect.x0, fit_r.h, black);
    }
    const int fit_x_end = fit_r.x0 + fit_r.w;
    const int dst_x_end = dst_rect.x0 + dst_rect.w;
    if (dst_x_end > fit_x_end) {
      fill_rect_row_major(it, fit_x_end, fit_r.y0, dst_x_end - fit_x_end, fit_r.h, black);
    }
  }

  // Compute source crop region for `fill == true` (center-crop preserving aspect)
  int crop_x0 = 0;
  int crop_y0 = 0;
  int crop_w = src_w;
  int crop_h = src_h;
  if (fill) {
    const int64_t lhs = static_cast<int64_t>(src_w) * static_cast<int64_t>(fit_r.h);
    const int64_t rhs = static_cast<int64_t>(src_h) * static_cast<int64_t>(fit_r.w);
    if (lhs > rhs) {
      crop_w = std::max(1, static_cast<int>((rhs + fit_r.h / 2) / fit_r.h));
      crop_x0 = (src_w - crop_w) / 2;
    } else if (rhs > lhs) {
      crop_h = std::max(1, static_cast<int>((lhs + fit_r.w / 2) / fit_r.w));
      crop_y0 = (src_h - crop_h) / 2;
    }
  }

  const int y_start = std::max(fit_r.y0, std::max(0, clip_y0()));
  const int y_end = std::min(fit_r.y0 + fit_r.h - 1, std::min(SCREEN_H - 1, clip_y1()));
  if (y_start > y_end) return true;

  const bool one_to_one = (crop_w == fit_r.w && crop_h == fit_r.h && crop_x0 == 0 && crop_y0 == 0);

  // ESP32-P4 hardware bilinear PPA SRM scaling fast path when unclipped and rectangular.
  const bool need_round_clip = (LATTER_ROUND_DISPLAY != 0) && clip_round_bezel;
  uint16_t *const fb_direct = active_frame_buf16();
  if (!one_to_one && !need_round_clip && fb_direct != nullptr &&
      y_start == fit_r.y0 && y_end == (fit_r.y0 + fit_r.h - 1) &&
      fit_r.x0 >= 0 && (fit_r.x0 + fit_r.w) <= SCREEN_W &&
      ppa_srm_scale_rgb565(fb_direct, SCREEN_W, fit_r.x0, fit_r.y0, fit_r.w, fit_r.h,
                           src, src_w, src_h, crop_x0, crop_y0, crop_w, crop_h)) {
    return true;
  }
  if (one_to_one && !need_round_clip && fb_direct != nullptr &&
      fit_r.x0 == 0 && fit_r.w == SCREEN_W && src_w == SCREEN_W &&
      active_frame_endian_mode() == 1) {
    const uint16_t *const src_band =
        src + static_cast<size_t>(y_start - fit_r.y0) * static_cast<size_t>(src_w);
    blit_psram_rows_fast(fb_direct, y_start, src_band, y_end - y_start + 1);
    return true;
  }
  // Dynamically sized PSRAM scanline buffer (evictable via global PSRAM cache evictor;
  // zero internal SRAM .bss and no 1024 px ceiling so 1280x800+ never clips).
  static uint16_t *s_dyn_row_buf = nullptr;
  static int s_dyn_row_cap = 0;
  static const bool s_cam_row_evictor_reg = register_psram_cache_evictor([]() noexcept {
    if (s_dyn_row_buf != nullptr) {
      ui_psram_free(s_dyn_row_buf);
      s_dyn_row_buf = nullptr;
      s_dyn_row_cap = 0;
    }
  });
  (void)s_cam_row_evictor_reg;

  uint16_t *row_buf = nullptr;
  int span_w = fit_r.w;
  if (!one_to_one) {
    if (s_dyn_row_cap < fit_r.w) {
      uint16_t *nb = static_cast<uint16_t *>(
          ui_psram_malloc(static_cast<size_t>(fit_r.w) * sizeof(uint16_t)));
      if (nb != nullptr) {
        if (s_dyn_row_buf != nullptr) ui_psram_free(s_dyn_row_buf);
        s_dyn_row_buf = nb;
        s_dyn_row_cap = fit_r.w;
      }
    }
    if (s_dyn_row_buf == nullptr || s_dyn_row_cap <= 0) {
      return false;
    }
    row_buf = s_dyn_row_buf;
    if (s_dyn_row_cap < fit_r.w) {
      span_w = s_dyn_row_cap;
    }
  }

  const int cx = SCREEN_W / 2;
  const int cy = SCREEN_H / 2;
  const int r_lim = std::min(cx, cy) - 2;
  const int r2_lim = r_lim * r_lim;

  for (int y = y_start; y <= y_end; ++y) {
    int row_x0 = fit_r.x0;
    int row_w = span_w;
    int src_x_skip = 0;
#if LATTER_ROUND_DISPLAY
    if (clip_round_bezel) {
      const int dy = y - cy;
      const int rem = r2_lim - dy * dy;
      if (rem <= 0) continue;
      const int half_c = static_cast<int>(std::sqrt(static_cast<float>(rem)));
      const int cx0 = std::max(fit_r.x0, cx - half_c);
      const int cx1 = std::min(fit_r.x0 + span_w - 1, cx + half_c);
      if (cx0 > cx1) continue;
      src_x_skip = cx0 - fit_r.x0;
      row_x0 = cx0;
      row_w = cx1 - cx0 + 1;
    }
#else
    (void)clip_round_bezel;
    (void)cx;
    (void)cy;
    (void)r2_lim;
#endif
    const int sy = crop_y0 + ((y - fit_r.y0) * crop_h) / fit_r.h;
    const uint16_t *src_row = src + std::clamp(sy, 0, src_h - 1) * src_w;
    if (one_to_one) {
      blit_rgb565_scanline(it, row_x0, y, row_w, src_row + src_x_skip);
    } else {
      const uint32_t step_fp = (static_cast<uint32_t>(crop_w) << 16) / static_cast<uint32_t>(fit_r.w);
      uint32_t sx_fp = (static_cast<uint32_t>(crop_x0) << 16) + static_cast<uint32_t>(src_x_skip) * step_fp;
      for (int i = 0; i < row_w; ++i) {
        const int sx = std::min(src_w - 1, static_cast<int>(sx_fp >> 16));
        row_buf[i] = src_row[sx];
        sx_fp += step_fp;
      }
      blit_rgb565_scanline(it, row_x0, y, row_w, row_buf);
    }
  }
  return true;
}

void render_doorbell_ptt_banner(Rgb565Surface &it, const UiFrameContext &ctx,
                                int center_y) {
  const auto &rs = runtime_state();
  const auto &ly = layout();
  const int bh = std::max(dp_px(44), ly.min_hit_px());
  const int bw = ui::compute_uniform_stack_w(center_y, center_y, bh, std::min(ly.max_content_w(340), dp_px(340)), dp_px(16));
  const int bx0 = ctx.cx - bw / 2;
  const int by0 = center_y - bh / 2;
  const UiColor brd = rs.voice.vad_active ? ctx.col_green : ctx.col_gold;

  render_card_box(it, bx0, by0, bw, bh, ui::chrome_card_bg_on(), brd, bh / 2, GlassVariant::Clear);

  // Live VAD pulse indicator on left
  const int dot_x = bx0 + dp_px(20);
  const bool pulse_hi = ((ctx.now_ms / 240U) % 2U) == 0U;
  const int dot_r = std::max(4, dp_px(rs.voice.vad_active && pulse_hi ? 7 : 5));
  fast_filled_circle_aa(it, dot_x, center_y, dot_r, brd);

  const char *msg = (ly.frame.w_dp < 380) ? "Listening... Tap"
                                          : "Listening... (Tap to send)";
  const std::string fit_msg = fit_text_to_width_font(msg, std::max(40, bw - dp_px(46)), ctx.font_small);
  ui::shadow_print(it, bx0 + dp_px(34), center_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER_LEFT, fit_msg.c_str());

  frame_hits().add_rect(bx0, by0, bw, bh, WidgetId::CAM_PTT_BANNER_STOP, kHitTap);
}

// ==============================================================================
// Page 13: Dedicated Cameras App (Grid / Single / Carousel / Optional Pinned)
// ==============================================================================

void render_cameras_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &cs = cameras_state();

  if constexpr (LATTER_PSRAM_MB < 16) {
    if (psram_headroom_below(768U * 1024U, 256U * 1024U)) {
      art_canvas_trim_to_one();
    }
  }

  const auto &cams_vec = resolved_camera_records(cs);
  const CameraRecord *cams = cams_vec.data();
  const int cam_count = static_cast<int>(cams_vec.size());
  const int pinned_idx = find_pinned_camera_index(cams, cam_count);
  const bool has_fallback_src = !cs.camera_stream_url.empty() || !cs.camera_snapshot_url.empty();

  // Empty state (0 cameras configured)
  if (cam_count == 0 && !has_fallback_src) {
    fill_rect_row_major(it, 0, 0, SCREEN_W, SCREEN_H, ctx.col_black);
    render_page_header(it, ctx.cx, "CAMERAS", ctx.font_small);
    render_empty_state(it, ctx.cx, ctx.cy, "No cameras configured. Add cameras in Latter Studio.",
                       ctx.font_small, ctx.col_slate);
    return;
  }

  // Effective view: 1 camera always renders Single (mode bar hidden); Pinned requires pinned_idx >= 0
  int tab = std::clamp(rs.cameras.tab, CamerasTab::GRID, CamerasTab::PINNED);
  if (cam_count <= 1) {
    tab = CamerasTab::SINGLE;
  } else if (tab == CamerasTab::PINNED && pinned_idx < 0) {
    tab = CamerasTab::SINGLE;
  }
  if (tab == CamerasTab::CAROUSEL) {
    render_cameras_carousel_tab(it, ctx, cams, cam_count, pinned_idx);
  } else if (tab == CamerasTab::GRID) {
    render_cameras_grid_tab(it, ctx, cams, cam_count, pinned_idx);
  } else if (tab == CamerasTab::PINNED) {
    render_cameras_single_or_pinned_tab(it, ctx, cams, cam_count, pinned_idx, true);
  } else {
    render_cameras_single_or_pinned_tab(it, ctx, cams, cam_count, pinned_idx, false);
  }
}

namespace {

class CamerasAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::CAMERAS; }
  const char *route() const noexcept override { return "app:cameras"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return !rs.cameras.quick_reply_open;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &cs = cameras_state();
    uint32_t cm_sig = 2166136261U;
    cm_sig = (cm_sig ^ (cs.catalog_rev ^ cs.live_rev)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(rs.cameras.tab + 1)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(rs.cameras.selected_idx + 1)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(rs.cameras.carousel_idx + 1)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(rs.cameras.grid_page + 1)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(rs.cameras.quick_reply_page + 1)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(video_client().state())) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(ctx.camera_snapshot_art.width)) * 16777619U;
    cm_sig = (cm_sig ^ static_cast<uint32_t>(ctx.camera_snapshot_art.height)) * 16777619U;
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
        (static_cast<uint32_t>(prefs.camera_hud_timeout & 3U) << 18) |
        (static_cast<uint32_t>(prefs.nav_bar_overflow & 1U) << 21);
    cm_sig = (cm_sig ^ flags) * 16777619U;
    return cm_sig | 1U;
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_cameras_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &ly = layout();
    if (rs.voice.intercom_turn || ev.rt == nullptr) return false;
    const auto &cs = cameras_state();
    const auto &cams = resolved_camera_records(cs);
    const int c_total = static_cast<int>(cams.size());
    const int pinned_idx = find_pinned_camera_index(cams.data(), c_total);
    if (rs.cameras.quick_reply_open) {
      if (ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
        std::vector<std::string> replies;
        const int reply_cnt = resolved_doorbell_reply_phrases(cs, replies);
        const int active_cam_idx =
            (rs.cameras.tab == CamerasTab::PINNED && pinned_idx >= 0)
                ? pinned_idx
                : std::clamp(rs.cameras.selected_idx, 0, std::max(0, c_total - 1));
        const CameraRecord *cur_cam = (c_total > 0) ? &cams[static_cast<size_t>(active_cam_idx)] : nullptr;
        const int total_rows = reply_cnt + ((cur_cam != nullptr && cur_cam->has_unlock()) ? 1 : 0);
        const int per_pg = camera_quick_reply_per_page();
        const int max_pg = std::max(0, (total_rows - 1) / per_pg);
        bool changed = false;
        rs.cameras.quick_reply_page = touch_detail::step_v_pager_swipe(
            rs.cameras.quick_reply_page, 0, max_pg, ev.v_dir, false, PageId::CAMERAS, ev.now_ms, changed);
        if (changed) mark_dirty_full();
        ev.rt->schedule_disp();
        return true;
      }
      return false;
    }
    if (ev.h_dir != 0) {
      const bool hud_vis = is_camera_hud_visible(rs, persisted_prefs());
      if (c_total <= 1 || ev.start_y >= home_swipe_start_y(rs, ly)) {
        return false;
      }
      auto trigger_swipe_snap_refresh = [&]() {
        if (persisted_prefs().camera_stream_mode == 2U || cs.camera_stream_url.empty()) {
          ui_bridge().release_camera_snapshot_art();
          rs.alert.loaded_camera_url.clear();
          rs.cameras.loaded_snapshot_entity.clear();
          cam_error_backoff_until_ms() = 0;
          last_cam_live_fetch_ms() = ev.now_ms;
          latter_runtime().fetch_on_demand_camera();
        }
      };
      if (rs.cameras.tab == CamerasTab::GRID) {
        const int total_pg = std::max(1, (c_total + 3) / 4);
        if (total_pg > 1) {
          bool changed = false;
          rs.cameras.grid_page = touch_detail::step_h_pager_swipe(
              rs.cameras.grid_page, 0, total_pg - 1, ev.h_dir, false, PageId::CAMERAS, ev.now_ms, changed);
          if (changed) {
            latter_runtime().sync_camera_stream();
            trigger_swipe_snap_refresh();
            mark_dirty_full();
          }
          ev.rt->schedule_disp();
          return true;
        }
        return false;
      }
      if (rs.cameras.tab == CamerasTab::PINNED) {
        return false;
      }
      if (rs.cameras.tab == CamerasTab::SINGLE) {
        touch_detail::commit_swipe_gesture(ev.now_ms);
        if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
          intercom_session().stop_call_with_hw(ev.now_ms);
        }
        rs.cameras.selected_idx = step_wrap(rs.cameras.selected_idx, ev.h_dir, c_total);
        if (hud_vis) rs.cameras.hud_timer = ev.now_ms;
        latter_runtime().sync_camera_stream();
        trigger_swipe_snap_refresh();
        mark_dirty_full();
        ev.rt->schedule_disp();
        return true;
      }
      if (rs.cameras.tab == CamerasTab::CAROUSEL) {
        std::vector<int> car;
        const int car_cnt = collect_carousel_camera_indices(cams.data(), c_total, car);
        if (car_cnt > 1) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
            intercom_session().stop_call_with_hw(ev.now_ms);
          }
          rs.cameras.carousel_idx = step_wrap(rs.cameras.carousel_idx, ev.h_dir, car_cnt);
          rs.cameras.carousel_last_advance_ms = ev.now_ms;
          if (hud_vis) rs.cameras.hud_timer = ev.now_ms;
          latter_runtime().sync_camera_stream();
          trigger_swipe_snap_refresh();
          mark_dirty_full();
          ev.rt->schedule_disp();
          return true;
        }
      }
    }
    return false;
  }
  bool on_pinch(const PinchEvent &ev) override {
    if (ev.ended) {
      pinch_latched_ = false;
      return false;
    }
    auto &rs = runtime_state();
    if (pinch_latched_ || ev.rt == nullptr ||
        rs.cameras.quick_reply_open || rs.voice.intercom_turn ||
        rs.cameras.tab == CamerasTab::GRID) {
      return false;
    }
    const auto &prefs = persisted_prefs();
    const char *next_opt = nullptr;
    if (ev.scale >= 1.25f && prefs.camera_framing == 0U) {
      next_opt = "Fill";
    } else if (ev.scale <= 0.78f && prefs.camera_framing == 1U) {
      next_opt = "Uncropped";
    }
    if (next_opt == nullptr) {
      return false;
    }
    pinch_latched_ = true;
    ev.rt->set_select_opt(PrefKey::CAMERA_FRAMING, next_opt);
    latter_runtime().sync_camera_stream();
    if (persisted_prefs().camera_stream_mode == 2U || cameras_state().camera_stream_url.empty()) {
      ui_bridge().release_camera_snapshot_art();
      rs.alert.loaded_camera_url.clear();
      rs.cameras.loaded_snapshot_entity.clear();
      cam_error_backoff_until_ms() = 0U;
      last_cam_live_fetch_ms() = ev.now_ms;
      latter_runtime().fetch_on_demand_camera();
    }
    mark_dirty_full();
    ev.rt->schedule_disp();
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    return ev.engine != nullptr &&
           ev.engine->handle_tap_cameras_games_(ev.tx, ev.ty, ev.now_ms, ev.hit, ev.widget_id);
  }

 private:
  bool pinch_latched_{false};
};

}  // namespace

IApp &cameras_app_module() noexcept {
  static CamerasAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
