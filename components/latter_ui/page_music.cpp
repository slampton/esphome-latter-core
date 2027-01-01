#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_touch_engine.h"
#include "touch_dispatch_internal.h"
#include "audio_router.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace latter_ui {
using namespace latter_core;

void step_music_lyrics_auto_scroll(
    MusicLyricsState &lyr, uint32_t pos_ms, uint32_t now_ms,
    int anchor_y_in_viewport, const int *line_doc_cys, int line_count, int max_scroll_px) noexcept {
  const int max_sc = std::max(0, max_scroll_px);
  if (line_doc_cys == nullptr || line_count <= 0) {
    lyr.active_line_idx = -1;
    lyr.scroll_px = 0;
    lyr.target_scroll_px = 0;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }
  if (!lyr.synced) {
    lyr.active_line_idx = -1;
    lyr.scroll_px = std::clamp(lyr.scroll_px, 0, max_sc);
    lyr.target_scroll_px = lyr.scroll_px;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }

  const int next_idx = lyr.find_active_line(pos_ms);
  const bool snap_now = (lyr.active_line_idx < 0) || (lyr.target_scroll_px < 0);
  lyr.active_line_idx = next_idx;

  if (is_deadline_active(now_ms, lyr.manual_override_until_ms)) {
    lyr.scroll_px = std::clamp(lyr.scroll_px, 0, max_sc);
    return;
  }

  const int desired = (next_idx >= 0)
                          ? std::clamp(line_doc_cys[std::clamp(next_idx, 0, line_count - 1)] - anchor_y_in_viewport,
                                       0, max_sc)
                          : 0;
  if (snap_now) {
    lyr.scroll_px = desired;
    lyr.from_scroll_px = desired;
    lyr.target_scroll_px = desired;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }

  static constexpr uint32_t kLyricScrollMs = 260U;
  if (desired != lyr.target_scroll_px) {
    lyr.from_scroll_px = std::clamp(lyr.scroll_px, 0, max_sc);
    lyr.target_scroll_px = desired;
    lyr.scroll_anim_start_ms = (now_ms == 0U) ? 1U : now_ms;
  }
  if (lyr.scroll_anim_start_ms != 0U) {
    const uint32_t el = (now_ms >= lyr.scroll_anim_start_ms) ? (now_ms - lyr.scroll_anim_start_ms) : 0U;
    if (el >= kLyricScrollMs) {
      lyr.scroll_px = lyr.target_scroll_px;
      lyr.scroll_anim_start_ms = 0U;
    } else {
      const float e = ease_out_cubic(static_cast<float>(el) / static_cast<float>(kLyricScrollMs));
      lyr.scroll_px = lyr.from_scroll_px +
                      static_cast<int>(std::lround(static_cast<float>(lyr.target_scroll_px - lyr.from_scroll_px) * e));
    }
  } else {
    lyr.scroll_px = lyr.target_scroll_px;
  }
}

namespace {

inline constexpr bool is_music_playable_container_type(std::string_view t) noexcept {
  return t == "playlist" || t == "artist" || t == "album";
}

inline int music_browse_page_size_for(MusicView view, MusicDrilldown drill, std::string_view mode) noexcept {
  if (view == MusicView::SPEAKERS || mode == "speakers") {
    return std::min(kMaxListSlots, control_tile_grid_per_page());
  }
  if (drill == MusicDrilldown::TRACK_QUEUE || mode == "active_queue") {
    return std::clamp(layout().queue_list_rows, 3, kMaxListSlots);
  }
  if (drill == MusicDrilldown::TRACK_INFO || mode == "bio") {
    return LATTER_SLOT_COUNT;
  }
  return std::clamp(layout().list_rows, 4, kMaxListSlots);
}

inline void format_mmss(int total_sec, char *out, size_t cap) noexcept {
  if (total_sec < 0) {
    std::snprintf(out, cap, "%s", kUnknownGlyph);
    return;
  }
  const int hrs = total_sec / 3600;
  const int mins = (total_sec % 3600) / 60;
  const int secs = total_sec % 60;
  if (hrs > 0) {
    std::snprintf(out, cap, "%d:%02d:%02d", hrs, mins, secs);
  } else {
    std::snprintf(out, cap, "%d:%02d", mins, secs);
  }
}

struct ResolvedTrackStrings {
  std::string title{};
  std::string artist{};
  std::string album{};
  std::string speaker_name{};
  std::string speaker_entity{};
  bool is_playing{false};
  bool is_speech{false};
};

inline ResolvedTrackStrings resolve_track_strings(const UiFrameContext &ctx) {
  const auto &ms = media_state();
  ResolvedTrackStrings out{};
  out.is_playing = is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
  if (!ms.is_local) {
    out.title = ms.title;
    out.artist = ms.artist;
    out.album = ms.album;
  } else {
    out.title = !ctx.track_title.empty() ? ctx.track_title.str() : ms.title;
    out.artist = !ctx.track_artist.empty() ? ctx.track_artist.str() : ms.artist;
    out.album = !ctx.track_album.empty() ? ctx.track_album.str() : ms.album;
  }
  out.speaker_entity = ms.active_speaker;
  if (!ms.speaker_name.empty()) {
    out.speaker_name = ms.speaker_name;
  } else if (ms.is_local && ctx.friendly_name != nullptr && ctx.friendly_name[0] != '\0') {
    out.speaker_name = ctx.friendly_name;
  } else {
    out.speaker_name = "This Device";
  }
  const std::string_view mt = !ms.media_type.empty() ? std::string_view(ms.media_type) : std::string_view("music");
  out.is_speech = is_speech_media_type(mt);
  return out;
}

inline ArtImageView select_music_art(const UiFrameContext &ctx) {
  const auto &ms = media_state();
  const ArtImageView remote =
      runtime_state().music.inflight_art_url.empty() ? ctx.remote_album_art : ArtImageView{};
  if (!ms.is_local && remote.valid()) return remote;
  if (ms.is_local && ctx.album_art.valid()) return ctx.album_art;
  return remote.valid() ? remote : ctx.album_art;
}

inline void render_music_art_or_wallpaper_base(Rgb565Surface &it, const UiFrameContext &ctx,
                                               bool has_controls_scrim, bool has_metadata_scrim,
                                               int dim_level) {
  const UiStrView art_mode = ctx.music_fullscreen_art_opt;
  if (art_mode == "none") {
    ui::render_non_art_backdrop(it, ctx, dim_level);
  } else {
    const bool is_standard = (art_mode == "standard") && (dim_level < kArtDimMenu);
    const bool is_letterbox = (art_mode == "letterbox") && (dim_level < kArtDimMenu);
    render_album_art_canvas(it, select_music_art(ctx), ctx.cx, is_standard, is_letterbox,
                            has_controls_scrim, has_metadata_scrim, dim_level);
    frame_base(it, ctx.col_bg);
  }
}

struct MusicTransportLayout {
  int spk_caption_y{0};
  int spk_vis_h{0};
  int transport_cy{0};
  int dx{0};
  int play_r{0};
  int side_r{0};
  int play_hit_r{0};
  int side_hit_r{0};
  int vp_bot{0};
  int menu_cx{0};
  int menu_cy{0};
  int menu_vis_r{0};
  int menu_hit_r{0};
};

inline MusicTransportLayout compute_music_transport_layout() noexcept {
  const auto &ly = layout();
  const int min_hit = ly.min_hit_px();
  const int min_r = (min_hit + 1) / 2;
  const int mode_bar_top = std::min(ly.app_dock_y - ly.dock_hit_r(), ly.mode_bar_zone_top());

  MusicTransportLayout t{};
  t.spk_vis_h = std::max(std::max(dp_px(20), kAutoFonts.small + dp_px(6)),
                         ui::inline_icon_px(kAutoFonts.small));
  t.spk_caption_y = compute_context_switcher_y(
      mode_bar_top, SCREEN_H, LATTER_ROUND_DISPLAY != 0, kAutoFonts.small, kUiScaleMilli);
  t.play_r = std::clamp(dp_px(28), 22, 42);
  t.side_r = std::clamp(dp_px(22), 17, 34);
  t.play_hit_r = std::max(t.play_r, min_r);
  t.side_hit_r = std::max(t.side_r, min_r);

  const int spk_top = t.spk_caption_y - (t.spk_vis_h + 1) / 2;
  t.transport_cy = spk_top - std::max(4, dp_px(6)) - t.play_hit_r;
  t.vp_bot = t.transport_cy - t.play_hit_r - std::max(4, dp_px(6));

  const int max_span = std::min(dp_px(460), ly.band_safe_span(t.transport_cy, 2 * t.side_r, 8));
  const int min_dx = t.play_hit_r + t.side_hit_r + std::max(4, dp_px(6));
  const int max_dx = std::max(min_dx, max_span / 2 - t.side_r);
  t.dx = std::clamp(t.play_hit_r + t.side_hit_r + dp_px(16), min_dx, max_dx);

  t.menu_vis_r = std::clamp(dp_px(19), 15, 26);
  t.menu_hit_r = std::max(t.menu_vis_r + std::max(4, dp_px(6)), min_r);
  if (ly.is_round) {
    const int orb_dist = std::max(24, (SCREEN_MIN_R - 10) - t.menu_vis_r);
    t.menu_cx = ly.cx + (orb_dist * 707) / 1000;
    t.menu_cy = std::max(t.transport_cy + dp_px(8), ly.cy + (orb_dist * 707) / 1000);
  } else {
    const int inset_y = std::max(dp_px(14), LATTER_CORNER_R / 3 + 8);
    t.menu_cy = std::max(t.transport_cy + dp_px(8), SCREEN_H - inset_y - t.menu_vis_r);
    const int span_m = ly.band_safe_span(t.menu_cy, 2 * t.menu_vis_r + 8, 12);
    t.menu_cx = ly.cx + span_m / 2 - t.menu_vis_r;
  }
  return t;
}

struct ScrubBand {
  int y0{0};
  int y1{0};
  int h{0};
  constexpr int cy() const noexcept { return y0 + h / 2; }
};

struct ScrubStackLayout {
  int title_y{0};
  int time_y{0};
  ScrubBand slider{};
  ScrubBand steps{};
  ScrubBand modes{};
};

inline ScrubStackLayout compute_scrub_stack_layout() noexcept {
  const auto &ly = layout();
  const int min_hit = ly.min_hit_px();
  ScrubStackLayout sc{};
  sc.title_y = ly.hdr_y;
  sc.time_y = sc.title_y + kAutoFonts.small + dp_px(8);
  const int top = sc.time_y + kAutoFonts.small / 2 + dp_px(8);
  const int bot = SCREEN_H - (ly.is_round ? dp_px(32) : dp_px(24));
  const int sl_h = std::max(min_hit, dp_px(42));
  const int pill_hit_h = std::max(min_hit, std::clamp(dp_px(40), 34, 52));
  const int gap_pref = std::clamp(dp_px(10), 6, 18);
  const int gap_min = std::max(4, dp_px(5));
  const VStackItem specs[3] = {
      {sl_h, 0, 0},
      {pill_hit_h, gap_pref, gap_min},
      {pill_hit_h, gap_pref, gap_min},
  };
  const VStackLayout vs = solve_vstack(top, bot, specs, 3, true);
  sc.slider = {vs.top[0], vs.bot[0] - 1, sl_h};
  sc.steps = {vs.top[1], vs.bot[1] - 1, pill_hit_h};
  sc.modes = {vs.top[2], vs.bot[2] - 1, pill_hit_h};
  return sc;
}

struct MusicModeBarIconCtx {
  bool muted{false};
};

inline VolumePopoverGeom compute_music_volume_popover_geom(const MediaState &ms) noexcept {
  const bool has_hdr = ms.is_local || ms.has_volume || music_has_mute_cap(ms);
  return compute_volume_popover_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      kMusicPeerTabCount, /*has_step=*/true, music_has_mute_cap(ms), has_hdr,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
}

inline void draw_music_mode_icon(Rgb565Surface &it, int g_idx, int bx, int by, int ir,
                                 UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const MusicModeBarIconCtx *>(user_ctx);
  const bool muted = (mc != nullptr) && mc->muted;
  const int mdi_sz = std::max(16, 2 * ir);
  if (g_idx == kMusicVolumeModeSlot) {
    render_mdi_icon(it, muted ? "mdi:volume-off" : "mdi:volume-high", bx, by, mdi_sz, fg_c, sh);
    return;
  }
  switch (music_view_for_mode_bar_slot(g_idx, 4)) {
    case MusicView::NOW_PLAYING:
      render_mdi_icon(it, "mdi:play-pause", bx, by, mdi_sz, fg_c, sh);
      break;
    case MusicView::LIBRARY:
      render_mdi_icon(it, "mdi:menu", bx, by, mdi_sz, fg_c, sh);
      break;
    case MusicView::TRACK:
    default:
      render_mdi_icon(it, "mdi:playlist-play", bx, by, mdi_sz, fg_c, sh);
      break;
  }
}

inline void render_music_stadium_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &m = runtime_state().music;
  const auto &ms = media_state();
  const int slots = layout().dock_slot_count;
  m.mode_bar_win_start = get_mode_bar_start_index(kMusicPeerTabCount, m.mode_bar_win_start, slots);
  const int active_global = (m.takeover == MusicTakeover::VOLUME)
                                ? kMusicVolumeModeSlot
                                : mode_bar_slot_for_music_view(m.view, slots);
  if (active_global < 0 && mode_bar_anim().target_active != -1) {
    mode_bar_anim().snap(m.mode_bar_win_start, -1);
  }
  const uint32_t lp_mask = music_has_mute_cap(ms) ? (1U << kMusicVolumeModeSlot) : 0U;
  MusicModeBarIconCtx ic{music_has_mute_cap(ms) && ms.muted};
  ui::mode_bar(it, ctx.cx, kMusicPeerTabCount, active_global, m.mode_bar_win_start,
               ctx.theme_primary, ctx.col_white, draw_music_mode_icon, &ic,
               lp_mask, ctx.now_ms);
}

void draw_lyrics_alpha_print(Rgb565Surface &it, int x, int y,
                             UiFontView font, UiColor col,
                             UiTextAlign align, const char *txt,
                             int alpha_q8) {
  if (font == nullptr || txt == nullptr || txt[0] == '\0' || alpha_q8 <= 0) return;
  if (alpha_q8 >= 256) {
    ui::shadow_print(it, x, y, font, col, align, txt, true);
  } else {
    const int sh_a = (alpha_q8 * 210) >> 8;
    fast_print_alpha(it, x + 1, y + 1, font, kChromeShadow, align, txt, sh_a);
    fast_print_alpha(it, x, y, font, col, align, txt, alpha_q8);
  }
}

struct LyricSlice {
  uint16_t off{0};
  uint16_t len{0};
};

struct LyricWrapEntry {
  uint8_t body_cnt{1};
  uint8_t act_cnt{1};
  LyricSlice body_sub[4]{};
  LyricSlice act_sub[4]{};
};

struct LyricWrapCache {
  static constexpr size_t kTrackKeyCap = 384U;
  static constexpr size_t kTextPoolCap = 57344U;
  static_assert(kTrackKeyCap >=
                    static_cast<size_t>(kLimitLyricsTrackTitleMaxBytes) +
                        static_cast<size_t>(kLimitLyricsTrackArtistMaxBytes) + 16U,
                "LyricWrapCache::track_key must fit full JSON wire track_key + NUL");
  static_assert(kTextPoolCap >=
                    static_cast<size_t>(kLimitLyricsMaxLines) *
                        static_cast<size_t>(kLimitLyricsLineMaxBytes) * 2U,
                "LyricWrapCache::text_pool must fit dual-wrapped worst-case lyrics without silent drops");
  char track_key[kTrackKeyCap]{};
  uint16_t track_key_len{0};
  uint32_t rev{0xFFFFFFFFU};
  int line_count{-1};
  int wrap_w{-1};
  const void *active_font{nullptr};
  const void *body_font{nullptr};
  int16_t active_h{0};
  int16_t body_h{0};
  uint32_t pool_used{0};
  LyricWrapEntry entries[kMaxMusicLyricLines]{};
  int doc_y0[kMaxMusicLyricLines]{};
  int doc_y1[kMaxMusicLyricLines]{};
  int doc_cy[kMaxMusicLyricLines]{};
  char text_pool[kTextPoolCap]{};
};

LyricWrapCache *&lyrics_wrap_cache_slot() noexcept {
  static LyricWrapCache *s_ptr = nullptr;
  return s_ptr;
}

void lyrics_wrap_cache_drop() noexcept {
  LyricWrapCache *&ptr = lyrics_wrap_cache_slot();
  if (ptr != nullptr) {
    ui_psram_free(ptr);
    ptr = nullptr;
  }
}

LyricWrapCache *acquire_lyrics_wrap_cache() noexcept {
  static const bool s_reg = register_psram_cache_evictor(&lyrics_wrap_cache_drop);
  (void)s_reg;
  LyricWrapCache *&ptr = lyrics_wrap_cache_slot();
  if (ptr == nullptr) {
    ptr = static_cast<LyricWrapCache *>(ui_psram_calloc(1U, sizeof(LyricWrapCache)));
    if (ptr != nullptr) {
      ptr->rev = 0xFFFFFFFFU;
      ptr->line_count = -1;
      ptr->wrap_w = -1;
    }
  }
  return ptr;
}

inline LyricSlice append_lyric_slice(LyricWrapCache &wc, std::string_view sv) noexcept {
  if (wc.pool_used >= LyricWrapCache::kTextPoolCap - 1U) {
    return LyricSlice{static_cast<uint16_t>(LyricWrapCache::kTextPoolCap - 1U), 0U};
  }
  const size_t avail = (LyricWrapCache::kTextPoolCap - 1U) - wc.pool_used;
  const size_t copy_len = std::min(sv.size(), avail);
  const uint16_t off = static_cast<uint16_t>(wc.pool_used);
  if (copy_len > 0U) {
    std::memcpy(wc.text_pool + off, sv.data(), copy_len);
  }
  wc.text_pool[off + copy_len] = '\0';
  wc.pool_used += static_cast<uint32_t>(copy_len + 1U);
  return LyricSlice{off, static_cast<uint16_t>(copy_len)};
}

void draw_menu_orb_icon(Rgb565Surface &it, int cx, int cy, int ir, UiColor col, bool sh, void *) {
  render_mdi_icon(it, "mdi:menu", cx, cy, std::max(18, 2 * ir), col, sh);
}

inline void render_lyrics_or_non_art_backdrop(Rgb565Surface &it, const UiFrameContext &ctx, int dim) {
  if (ctx.music_fullscreen_art_opt == "none") {
    ui::render_non_art_backdrop(it, ctx, dim);
  } else {
    render_lyrics_art_backdrop(it, select_music_art(ctx), ctx.cx, ctx.theme_primary, ctx.col_bg, dim);
  }
}

inline void reset_lyrics_track_state(MusicLyricsState &lyr, const std::string &key, bool loading) {
  lyr.track_key = key;
  lyr.loading = loading;
  lyr.lines.clear();
  lyr.active_line_idx = -1;
  lyr.scroll_px = 0;
  lyr.target_scroll_px = 0;
  lyr.scroll_anim_start_ms = 0U;
  lyr.manual_override_until_ms = 0U;
}

void render_music_lyrics_view(Rgb565Surface &it, const UiFrameContext &ctx,
                              bool draw_mode_bar = true, bool force_hud = false) {
  auto &rs = runtime_state();
  auto &lyr = rs.music.lyrics;
  const auto &ms = media_state();
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);
  const bool show_hud = force_hud || rs.music.hud_active;
  render_lyrics_or_non_art_backdrop(it, ctx, show_hud ? kArtDimLyricsHud : kArtDimLyrics);

  const std::string cur_key = build_music_track_key(trk.title, trk.artist);
  static uint32_t s_last_auto_lyrics_ms = 0U;
  if (!cur_key.empty() && lyr.track_key != cur_key) {
    if (trk.is_speech) {
      reset_lyrics_track_state(lyr, cur_key, false);
    } else if (!lyr.loading &&
               (s_last_auto_lyrics_ms == 0U || (ctx.now_ms - s_last_auto_lyrics_ms) > 1500U)) {
      s_last_auto_lyrics_ms = (ctx.now_ms == 0U) ? 1U : ctx.now_ms;
      reset_lyrics_track_state(lyr, cur_key, true);
      request_music_lyrics_refresh(cur_key, trk.speaker_entity, ctx.now_ms);
    }
  }

  const MusicTransportLayout tg = compute_music_transport_layout();
  const int min_hit = ly.min_hit_px();
  int vp_top = LATTER_ROUND_DISPLAY ? dp_px(28) : dp_px(20);
  int vp_bot = SCREEN_H - (LATTER_ROUND_DISPLAY ? dp_px(28) : dp_px(20));

  const bool manual_override =
      lyr.synced && !lyr.lines.empty() && is_deadline_active(ctx.now_ms, lyr.manual_override_until_ms);
  int sync_hit_bottom = 0;
  if (show_hud) {
    std::string hdr_txt = trk.title.empty() ? std::string("Lyrics") : trk.title;
    if (!trk.artist.empty()) hdr_txt += " • " + trk.artist;
    const std::string fit_hdr = fit_text_to_width_font(hdr_txt, safe_span(ly.hdr_y, 24), ctx.font_small);
    ui::shadow_print(it, ctx.cx, ly.hdr_y, ctx.font_small, ctx.col_white,
                     TextAlign::CENTER, fit_hdr.c_str(), true);
  }
  if (manual_override) {
    const int sync_vis_h = std::clamp(dp_px(32), 28, 46);
    const int sync_hit_h = std::max(sync_vis_h, std::min(min_hit, dp_px(54)));
    const int sync_cy = show_hud ? (ly.hdr_y + dp_px(30))
                                 : std::max(ly.hdr_y + dp_px(12), vp_top + sync_vis_h / 2 + dp_px(2));
    const int span_w = std::min(ly.max_content_w(), ly.band_safe_span(sync_cy, sync_vis_h, 16));
    const int sync_vis_w = std::clamp(dp_px(86), 72, 132);
    ui::action_pill(it, ctx.cx + span_w / 2 - sync_vis_w, sync_vis_w, sync_cy, sync_vis_h,
                    ctx.theme_primary, ui::chrome_card_bg_on(), "Sync",
                    ctx.col_white, ctx.font_small,
                    WidgetId::MUSIC_LYRIC_SYNC_BTN, kHitTap, 0, sync_hit_h);
    sync_hit_bottom = sync_cy + sync_hit_h / 2 + 2;
  }
  if (show_hud) {
    vp_top = std::max(ly.hdr_y + dp_px(24), sync_hit_bottom);
    vp_bot = std::max(vp_top + 60, tg.vp_bot);
  }

  const int vp_h = std::max(60, vp_bot - vp_top);

  auto finish_lyrics_chrome = [&]() {
    if (show_hud) {
      ui::mini_transport(it, ctx.cx, tg.transport_cy, tg.dx, tg.play_r, tg.side_r,
                         trk.is_playing, trk.is_speech, ctx.theme_primary, ctx.col_white, true);
      if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
    } else {
      ui::icon_circle_button(it, tg.menu_cx, tg.menu_cy, tg.menu_vis_r,
                             ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                             ctx.col_white, draw_menu_orb_icon, nullptr,
                             WidgetId::MUSIC_LYRICS_HUD_BTN, kHitTap | kHitCircle, 0,
                             std::max(0, tg.menu_hit_r - tg.menu_vis_r));
    }
  };

  if (cur_key.empty()) {
    render_empty_state(it, ctx.cx, (vp_top + vp_bot) / 2, "Play a track to view lyrics", ctx.font_small, ctx.col_slate);
    finish_lyrics_chrome();
    return;
  }
  if (lyr.loading) {
    render_empty_state(it, ctx.cx, (vp_top + vp_bot) / 2, "Loading lyrics...", ctx.font_small, ctx.col_slate);
    finish_lyrics_chrome();
    return;
  }
  if (lyr.lines.empty()) {
    render_empty_state(it, ctx.cx, (vp_top + vp_bot) / 2, "No lyrics available for this track", ctx.font_small, ctx.col_slate);
    finish_lyrics_chrome();
    return;
  }

  const UiFontView active_font =
      (ly.size_class == SizeClass::Expanded || kAutoFonts.date >= 36)
          ? ctx.font_date
          : ((ly.frame.w_dp >= 400) ? ctx.font_btn_bold : ctx.font_small);
  const UiFontView body_font = ctx.font_small;
  auto measure_font_lh = [](UiFontView f, int fallback_px) -> int {
    int mw = 0, mxo = 0, mbl = 0, mh = 0;
    if (f != nullptr) f->measure("Ag", &mw, &mxo, &mbl, &mh);
    return (mh > 0) ? mh : fallback_px;
  };
  const int active_lh = measure_font_lh(active_font, kAutoFonts.btn_bold) + dp_px(6);
  const int body_lh = measure_font_lh(body_font, kAutoFonts.small) + dp_px(5);
  const int line_gap = dp_px(12);

  const int base_vp_top = LATTER_ROUND_DISPLAY ? dp_px(28) : dp_px(20);
  const int hud_vp_top = std::max(ly.hdr_y + dp_px(24), base_vp_top);
  const int anchor_screen_y = std::clamp((SCREEN_H * 38) / 100, vp_top + 28, vp_bot - 28);
  const int wrap_anchor_y = std::clamp((SCREEN_H * 38) / 100, hud_vp_top + 28, std::max(hud_vp_top + 32, tg.vp_bot - 28));
  const int stable_top_span = std::min(safe_span(base_vp_top + dp_px(28), 26),
                                       safe_span(hud_vp_top + dp_px(28), 26));
  const int wrap_w = std::max(120, std::min({ly.max_content_w(),
                                             safe_span(wrap_anchor_y, 26),
                                             stable_top_span}));

  const uint32_t pos_ms = ms.interpolated_position_ms(ctx.now_ms);
  const int live_act_idx = lyr.synced ? lyr.find_active_line(pos_ms) : -1;
  const int n_lines = static_cast<int>(std::min<size_t>(lyr.lines.size(), kMaxMusicLyricLines));
  LyricWrapCache *const wc = acquire_lyrics_wrap_cache();
  if (wc == nullptr) {
    render_empty_state(it, ctx.cx, (vp_top + vp_bot) / 2, "Lyrics unavailable", ctx.font_small, ctx.col_slate);
    finish_lyrics_chrome();
    return;
  }

  const bool same_fonts = (active_font.handle == body_font.handle && active_font.height == body_font.height);
  const size_t key_len = std::min(cur_key.size(), LyricWrapCache::kTrackKeyCap - 1U);
  const bool key_match = (wc->track_key_len == key_len) &&
                         (std::memcmp(wc->track_key, cur_key.data(), key_len) == 0);
  if (!key_match || wc->rev != lyr.rev || wc->line_count != n_lines || wc->wrap_w != wrap_w ||
      wc->active_font != active_font.handle || wc->body_font != body_font.handle ||
      wc->active_h != active_font.height || wc->body_h != body_font.height) {
    if (key_len > 0U) std::memcpy(wc->track_key, cur_key.data(), key_len);
    wc->track_key[key_len] = '\0';
    wc->track_key_len = static_cast<uint16_t>(key_len);
    wc->rev = lyr.rev;
    wc->line_count = n_lines;
    wc->wrap_w = wrap_w;
    wc->active_font = active_font.handle;
    wc->body_font = body_font.handle;
    wc->active_h = active_font.height;
    wc->body_h = body_font.height;
    wc->pool_used = 0U;
    std::string tmp_sub[4]{};
    for (int i = 0; i < n_lines; ++i) {
      auto &ent = wc->entries[static_cast<size_t>(i)];
      const std::string &raw_line = lyr.lines[static_cast<size_t>(i)].text;
      const std::string txt = raw_line.empty() ? std::string("♪") : raw_line;
      ent.body_cnt = static_cast<uint8_t>(std::max(1, ui::wrap_text_lines(txt, wrap_w, body_font, tmp_sub, 4)));
      for (int s = 0; s < static_cast<int>(ent.body_cnt); ++s) {
        ent.body_sub[s] = append_lyric_slice(*wc, tmp_sub[s]);
      }
      if (!same_fonts) {
        ent.act_cnt = static_cast<uint8_t>(std::max(1, ui::wrap_text_lines(txt, wrap_w, active_font, tmp_sub, 4)));
        for (int s = 0; s < static_cast<int>(ent.act_cnt); ++s) {
          ent.act_sub[s] = append_lyric_slice(*wc, tmp_sub[s]);
        }
      } else {
        ent.act_cnt = ent.body_cnt;
        for (int s = 0; s < static_cast<int>(ent.body_cnt); ++s) {
          ent.act_sub[s] = ent.body_sub[s];
        }
      }
    }
  }

  int *const doc_y0 = wc->doc_y0;
  int *const doc_y1 = wc->doc_y1;
  int *const doc_cy = wc->doc_cy;
  int cur_doc_y = dp_px(16);
  for (int i = 0; i < n_lines; ++i) {
    const bool is_act = lyr.synced && (i == live_act_idx);
    const int lh = is_act ? active_lh : body_lh;
    const auto &ent = wc->entries[static_cast<size_t>(i)];
    const int sc = static_cast<int>(is_act ? ent.act_cnt : ent.body_cnt);
    doc_y0[i] = cur_doc_y;
    doc_y1[i] = cur_doc_y + sc * lh;
    doc_cy[i] = (doc_y0[i] + doc_y1[i]) / 2;
    cur_doc_y = doc_y1[i] + line_gap;
  }

  const int total_doc_h = cur_doc_y + dp_px(24);
  const int max_scroll = std::max(0, total_doc_h - vp_h / 2);
  step_music_lyrics_auto_scroll(lyr, pos_ms, ctx.now_ms, anchor_screen_y - vp_top, doc_cy, n_lines, max_scroll);

  const int fade_band = std::max(16, dp_px(28));
  int hit_slot = 0;
  int last_hit_y1 = vp_top - 1;

  for (int i = 0; i < n_lines; ++i) {
    const int scr_y0 = vp_top + doc_y0[i] - lyr.scroll_px;
    const int scr_y1 = vp_top + doc_y1[i] - lyr.scroll_px;
    if (scr_y1 < vp_top + 4 || scr_y0 > vp_bot - 4) continue;

    const bool is_act = lyr.synced && (i == lyr.active_line_idx);
    const UiFontView f = is_act ? active_font : body_font;
    const int lh = is_act ? active_lh : body_lh;
    UiColor fg_c = ctx.col_white;
    if (lyr.synced && !is_act) {
      fg_c = (i < lyr.active_line_idx) ? mix_color_q8(ctx.col_white, ctx.col_slate, 108)
                                       : mix_color_q8(ctx.col_white, ctx.col_slate, 72);
    }

    const auto &ent = wc->entries[static_cast<size_t>(i)];
    const int sc = static_cast<int>(is_act ? ent.act_cnt : ent.body_cnt);
    const LyricSlice *sub = is_act ? ent.act_sub : ent.body_sub;

    for (int s = 0; s < sc; ++s) {
      const int draw_cy = scr_y0 + s * lh + lh / 2;
      if (draw_cy < vp_top + 4 || draw_cy > vp_bot - 4) continue;
      int alpha_q8 = 256;
      if (!is_act) {
        if (draw_cy - vp_top < fade_band) {
          alpha_q8 = std::clamp(((draw_cy - vp_top) * 256) / fade_band, 56, 256);
        } else if (vp_bot - draw_cy < fade_band) {
          alpha_q8 = std::clamp(((vp_bot - draw_cy) * 256) / fade_band, 56, 256);
        }
      }
      if (show_hud) alpha_q8 = (alpha_q8 * 176) >> 8;
      const int row_span = std::min(ly.max_content_w(), safe_span(draw_cy, 20));
      const LyricSlice sl = sub[s];
      const char *raw_ptr = (sl.off + sl.len < LyricWrapCache::kTextPoolCap) ? (wc->text_pool + sl.off) : "";
      char slice_buf[static_cast<size_t>(kLimitLyricsLineMaxBytes) + 1U];
      const size_t copy_n = std::min<size_t>(sl.len, sizeof(slice_buf) - 1U);
      if (copy_n > 0U) std::memcpy(slice_buf, raw_ptr, copy_n);
      slice_buf[copy_n] = '\0';
      if (row_span >= wrap_w) {
        draw_lyrics_alpha_print(it, ctx.cx, draw_cy, f, fg_c, TextAlign::CENTER, slice_buf, alpha_q8);
      } else {
        const std::string clamped_line = fit_text_to_width_font(slice_buf, row_span, f);
        draw_lyrics_alpha_print(it, ctx.cx, draw_cy, f, fg_c, TextAlign::CENTER, clamped_line.c_str(), alpha_q8);
      }
    }

    if (!show_hud && lyr.synced && lyr.lines[static_cast<size_t>(i)].t_ms >= 0 &&
        hit_slot < kMaxMusicLyricHitSlots) {
      const int hy0 = std::max({scr_y0 - 2, last_hit_y1 + 1, sync_hit_bottom});
      const int hy1 = std::min(scr_y1 + 2, vp_bot - 2);
      if (hy1 - hy0 >= 16) {
        const int hw = std::max(80, ly.band_safe_span((hy0 + hy1) / 2, hy1 - hy0, 20));
        const int hx0 = ctx.cx - hw / 2;
        int hx1 = hx0 + hw - 1;
        if (hy1 >= (tg.menu_cy - tg.menu_hit_r - 2) && hy0 <= (tg.menu_cy + tg.menu_hit_r + 2)) {
          hx1 = std::min(hx1, tg.menu_cx - tg.menu_hit_r - 2);
        }
        const int eff_w = hx1 - hx0 + 1;
        if (eff_w >= 40) {
          frame_hits().add_rect(hx0, hy0, eff_w, hy1 - hy0,
                                WidgetId::MUSIC_LYRIC_LINE, kHitTap | kHitRapid,
                                static_cast<int16_t>(i), 0, static_cast<int8_t>(hit_slot));
          last_hit_y1 = hy1;
          ++hit_slot;
        }
      }
    }
  }

  finish_lyrics_chrome();
}

void render_music_info_view(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &ms = media_state();
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);
  render_lyrics_or_non_art_backdrop(it, ctx, kArtDimLyrics);

  render_page_header(it, ctx.cx, "TRACK INFO", ctx.font_small);
  const int vp_top = ly.hdr_y + dp_px(22);
  const int vp_bot = ly.back_y - dp_px(24);
  const int wrap_w = std::max(120, std::min({ly.max_content_w(), safe_span(ctx.cy, 24), safe_span(vp_top + 24, 24)}));

  std::string body;
  body += "Track: " + (trk.title.empty() ? std::string(kUnknownGlyph) : trk.title) + "\n";
  body += "Artist: " + (trk.artist.empty() ? std::string(kUnknownGlyph) : trk.artist) + "\n";
  body += "Album: " + (trk.album.empty() ? std::string(kUnknownGlyph) : trk.album) + "\n";
  body += "Speaker: " + trk.speaker_name;
  if (!ms.media_type.empty()) body += " (" + ms.media_type + ")";
  const BrowseSlotItem *slots = rs.music_slots();
  if (rs.music.selected_category_mode == "bio") {
    for (int i = 0; i < LATTER_SLOT_COUNT; ++i) {
      if (!slots[i].name.empty() && slots[i].name != "Loading...") {
        body += "\n" + slots[i].name;
      }
    }
  }

  std::string lines[24];
  const int lc = ui::wrap_text_lines(body, wrap_w, ctx.font_small, lines, 24);
  int imw = 0, imxo = 0, imbl = 0, imh = 0;
  if (ctx.font_small != nullptr) ctx.font_small->measure("Ag", &imw, &imxo, &imbl, &imh);
  const int lh = ((imh > 0) ? imh : kAutoFonts.small) + dp_px(6);
  const int max_scroll = std::max(0, lc * lh - std::max(40, vp_bot - vp_top));
  rs.music.info_scroll_px = std::clamp(rs.music.info_scroll_px, 0, max_scroll);

  for (int i = 0; i < lc; ++i) {
    const int dy = vp_top + 14 + i * lh - rs.music.info_scroll_px;
    if (dy < vp_top + 6 || dy > vp_bot - 6) continue;
    const std::string fit_l = fit_text_to_width_font(lines[i], std::min(ly.max_content_w(), safe_span(dy, 20)), ctx.font_small);
    const UiColor c = (i == 0) ? ctx.col_white
                               : ((i <= 2) ? ctx.col_silver : mix_color_q8(ctx.col_white, ctx.col_slate, 72));
    ui::shadow_print(it, ctx.cx, dy, ctx.font_small, c, TextAlign::CENTER, fit_l.c_str(), true);
  }

  if (max_scroll > 0) {
    const int sb_h = std::max(36, vp_bot - vp_top - dp_px(16));
    const int sb_y0 = vp_top + dp_px(8);
    const int sb_x = ctx.cx + std::min(ly.max_content_w(), safe_span((vp_top + vp_bot) / 2, 12)) / 2 - dp_px(4);
    const int thumb_h = std::max(dp_px(18), (sb_h * std::max(40, vp_bot - vp_top)) / std::max(1, lc * lh));
    const int thumb_y = sb_y0 + ((sb_h - thumb_h) * rs.music.info_scroll_px) / max_scroll;
    fill_round_rect_aa(it, sb_x, sb_y0, std::max(3, dp_px(3)), sb_h, 1.5f, kChromeTrack);
    fill_round_rect_aa(it, sb_x, thumb_y, std::max(3, dp_px(3)), thumb_h, 1.5f, ctx.col_silver);
  }

  render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
}

void render_music_packed_slot_row(Rgb565Surface &it, const UiFrameContext &ctx,
                                  int row_idx, int visible_rows, int content_top, int content_bot,
                                  const char *primary_txt, const char *badge_txt,
                                  bool is_highlighted, bool has_leading_play,
                                  bool actionable) {
  const auto &ly = layout();
  int hit_pad = 0;
  const int base_cy = ui::compute_packed_list_row_y(
      row_idx, visible_rows, ly.list_h, content_top, content_bot, &hit_pad);
  const int bounce_y = edge_bounce().offset_px(
      PageId::MUSIC, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);
  const int cy = base_cy + bounce_y;
  const int row_w = std::min(ly.list_card_w, ly.band_safe_span(base_cy, ly.list_h, 12));

  if (!actionable) {
    ui::list_row(it, ctx.cx, cy, row_w, ly.list_h,
                 primary_txt, nullptr,
                 ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                 ctx.col_slate, ctx.col_slate, ctx.font_small,
                 WidgetId::NONE);
    return;
  }

  ui::ListRowSplitSpec split{};
  split.action_mdi = has_leading_play ? "mdi:play" : nullptr;
  split.action_fallback = "mdi:play";
  split.action_c = ctx.theme_primary;
  split.leading = true;
  split.row_hit_pad = hit_pad;

  ui::list_row(it, ctx.cx, cy, row_w, ly.list_h,
               primary_txt, nullptr,
               is_highlighted ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
               is_highlighted ? ctx.theme_primary : ui::chrome_card_brd_off(),
               is_highlighted ? ctx.theme_primary : ctx.col_white,
               ctx.col_slate, ctx.font_small,
               WidgetId::LIST_ROW, kHitTap | kHitLongPress,
               static_cast<int16_t>(row_idx), nullptr,
               (badge_txt != nullptr && badge_txt[0] != '\0') ? badge_txt : nullptr,
               is_highlighted ? ctx.theme_primary : ctx.col_slate,
               static_cast<int8_t>(row_idx), &split);
}

void render_music_action_sheet_takeover(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &m = runtime_state().music;
  const auto &ly = layout();

  struct ActionSheetRowSpec {
    int16_t code;
    const char *label;
    const char *icon;
  };
  static constexpr ActionSheetRowSpec kContainerRows[5] = {
      {kMusicActPlayNow, "Play Now", "mdi:play"},
      {kMusicActPlayShuffled, "Play Shuffled", "mdi:shuffle-variant"},
      {kMusicActPlayNext, "Play Next", "mdi:playlist-play"},
      {kMusicActAddQueue, "Add to Queue", "mdi:playlist-plus"},
      {kMusicActStartRadio, "Start Radio", "mdi:radio-tower"},
  };
  static constexpr ActionSheetRowSpec kLibRows[5] = {
      {kMusicActPlayNow, "Play Now", "mdi:play"},
      {kMusicActPlayNext, "Play Next", "mdi:playlist-play"},
      {kMusicActAddQueue, "Add to Queue", "mdi:playlist-plus"},
      {kMusicActReplaceQueue, "Replace Queue", "mdi:playlist-edit"},
      {kMusicActStartRadio, "Start Radio", "mdi:radio-tower"},
  };
  static constexpr ActionSheetRowSpec kQueueRows[5] = {
      {kMusicActPlayNow, "Play Now", "mdi:play"},
      {kMusicActPlayNext, "Play Next", "mdi:skip-next-circle"},
      {kMusicActMoveUp, "Move Up", "mdi:arrow-up"},
      {kMusicActMoveDown, "Move Down", "mdi:arrow-down"},
      {kMusicActRemoveQueue, "Remove", "mdi:playlist-remove"},
  };

  const bool is_q = m.action_sheet_is_queue;
  const bool is_shuffleable = !is_q && is_music_playable_container_type(m.action_sheet_type);
  const ActionSheetRowSpec *rows = is_q ? kQueueRows : (is_shuffleable ? kContainerRows : kLibRows);

  const std::string hdr_raw = m.action_sheet_name.empty()
                                  ? std::string(is_q ? "Queue Item" : "Enqueue Options")
                                  : m.action_sheet_name;
  render_page_header(it, ctx.cx, fit_text_to_width_font(hdr_raw, safe_span(ly.hdr_y, 24), ctx.font_small),
                     ctx.font_small);

  const int row_w = ui::compute_uniform_stack_w(
      ly.slot5_y(0), ly.slot5_y(4), ly.slot5_h, ly.list_card_w, 14);
  const int need_pad = std::max(0, (ly.min_hit_px() - ly.slot5_h + 1) / 2);
  ui::ListRowSplitSpec pad_spec{};
  pad_spec.row_hit_pad = need_pad;

  for (int i = 0; i < 5; ++i) {
    const bool is_danger = (rows[i].code == kMusicActRemoveQueue);
    const bool is_primary = (i == 0);
    ui::list_row(it, ctx.cx, ly.slot5_y(i), row_w, ly.slot5_h,
                 rows[i].label, nullptr,
                 is_danger ? ui::chrome_danger_bg()
                           : (is_primary ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off()),
                 is_danger ? ctx.col_red
                           : (is_primary ? ctx.theme_primary : ui::chrome_card_brd_off()),
                 ctx.col_white, ctx.col_slate, ctx.font_small,
                 WidgetId::MUSIC_ACTION_ITEM, kHitTap, rows[i].code,
                 rows[i].icon, nullptr, ctx.col_slate,
                 static_cast<int8_t>(i), &pad_spec);
  }

  render_back_button(it, ctx.cx, ctx.font_small, ly.back_y, "< Cancel");
}

void render_music_track_root_view(Rgb565Surface &it, const UiFrameContext &ctx,
                                  bool draw_mode_bar = true) {
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);

  render_music_art_or_wallpaper_base(it, ctx, /*has_controls_scrim=*/true,
                                     /*has_metadata_scrim=*/true, kArtDimMenu);
  render_page_header(it, ctx.cx, "TRACK", ctx.font_small);

  const char *labels[4] = {
      "Playback Queue",
      trk.is_speech ? "Episodes" : "Album Tracks",
      "Track Info",
      "Lyrics",
  };
  const char *icons[4] = {
      "mdi:playlist-play",
      trk.is_speech ? "mdi:podcast" : "mdi:album",
      "mdi:information",
      "mdi:script-text",
  };
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/true, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int row_gap = std::clamp(dp_px(6), 4, 10);
  const int row_h = std::clamp((cb.height() - 3 * row_gap) / 4, std::max(36, dp_px(38)), ly.list_h);
  const int block_h = 4 * row_h + 3 * row_gap;
  const int y0 = cb.top + std::max(0, (cb.height() - block_h) / 2);
  const int row_w = ui::compute_uniform_stack_w(
      y0 + row_h / 2, y0 + 3 * (row_h + row_gap) + row_h / 2, row_h, ly.list_card_w, 14);
  for (int i = 0; i < 4; ++i) {
    ui::list_row(it, ctx.cx, y0 + i * (row_h + row_gap) + row_h / 2, row_w, row_h,
                 labels[i], nullptr,
                 ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                 ctx.col_white, ctx.col_slate, ctx.font_small,
                 WidgetId::LIST_ROW, kHitTap, static_cast<int16_t>(i),
                 icons[i], ">", ctx.col_slate, static_cast<int8_t>(i));
  }

  if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
}

void render_music_browse_views(Rgb565Surface &it, const UiFrameContext &ctx,
                               bool draw_mode_bar = true) {
  auto &rs = runtime_state();
  auto &m = rs.music;
  const auto &ms = media_state();
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);
  const int min_hit = ly.min_hit_px();
  const int full_list_bot_limit = ly.back_y - dp_px(24);

  render_music_art_or_wallpaper_base(it, ctx, /*has_controls_scrim=*/true,
                                     /*has_metadata_scrim=*/true, kArtDimMenu);

  if (m.view == MusicView::SPEAKERS) {
    if (m.drilldown == MusicDrilldown::SPEAKER_ACTIONS && !m.target_speaker_id.empty()) {
      render_page_header(it, ctx.cx, m.target_speaker_name.empty() ? "SPEAKER" : m.target_speaker_name,
                         ctx.font_small);
      const bool is_active_spk =
          !trk.speaker_entity.empty() && (m.target_speaker_id == trk.speaker_entity);
      const bool can_grp =
          m.target_speaker_can_group && ((ms.media_caps & kMediaCapGrouping) != 0U);
      const char *labels[3] = {};
      const char *icons[3] = {};
      uint16_t wids[3] = {};
      int row_cnt = 0;
      labels[row_cnt] = "Control Speaker";
      icons[row_cnt] = "mdi:speaker-wireless";
      wids[row_cnt] = WidgetId::MUSIC_SPK_CONTROL_BTN;
      ++row_cnt;
      if (!is_active_spk) {
        labels[row_cnt] = "Transfer Queue Here";
        icons[row_cnt] = "mdi:swap-horizontal";
        wids[row_cnt] = WidgetId::MUSIC_SPK_TRANSFER_BTN;
        ++row_cnt;
      }
      if (m.target_speaker_grouped) {
        labels[row_cnt] = "Leave Speaker Group";
        icons[row_cnt] = "mdi:speaker-multiple";
        wids[row_cnt] = WidgetId::MUSIC_SPK_GROUP_BTN;
        ++row_cnt;
      } else if (!is_active_spk && can_grp) {
        labels[row_cnt] = "Join Active Group";
        icons[row_cnt] = "mdi:speaker-multiple";
        wids[row_cnt] = WidgetId::MUSIC_SPK_GROUP_BTN;
        ++row_cnt;
      }
      for (int i = 0; i < row_cnt; ++i) {
        ui::list_row(it, ctx.cx, ly.slot5_y(i), ly.list_card_w, ly.slot5_h, labels[i], nullptr,
                     (i == 0) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                     (i == 0) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                     ctx.col_white, ctx.col_slate, ctx.font_small,
                     wids[i], kHitTap, 0, icons[i], nullptr, ctx.col_slate,
                     static_cast<int8_t>(i));
      }
      render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
      return;
    }

    const int pg = std::max(1, rs.slot_page_for(latter_rpc::SlotChannel::MUSIC));
    const int tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
    const int grid_top = ui::render_control_grid_header(
        it, ctx, "SPEAKERS", pg - 1, tot, /*show_pips=*/true);
    const int grid_bot = ly.mode_bar_zone_top() - dp_px(10);
    const int per_pg = std::min(kMaxListSlots, control_tile_grid_per_page());
    const BrowseSlotItem *slots = rs.music_slots();

    ui::ControlTileItem tiles[9]{};
    char sub_bufs[9][20]{};
    int tile_cnt = 0;
    for (int r = 0; r < per_pg && tile_cnt < 9; ++r) {
      if (slots[r].name.empty()) continue;
      const bool is_text = slots[r].id.empty() || (slots[r].type == "text");
      const bool is_cur = !is_text && (slots[r].active || slots[r].id == trk.speaker_entity);
      const bool is_grouped = (slots[r].type == "speaker_grouped");
      sub_bufs[tile_cnt][0] = '\0';
      if (!is_text) {
        if (slots[r].level >= 0) {
          std::snprintf(sub_bufs[tile_cnt], 20, is_cur ? "Active • %d%%" : "%d%%",
                        std::clamp(slots[r].level, 0, 100));
        } else if (is_cur) {
          std::snprintf(sub_bufs[tile_cnt], 20, "Active");
        } else if (is_grouped) {
          std::snprintf(sub_bufs[tile_cnt], 20, "Grouped");
        }
      }

      ui::ControlTileItem &t = tiles[tile_cnt];
      t.title = slots[r].name.c_str();
      t.subtitle = (sub_bufs[tile_cnt][0] != '\0') ? sub_bufs[tile_cnt] : nullptr;
      t.is_text_only = is_text;
      t.active = is_cur;
      t.medallion_lit = is_cur || is_grouped;
      t.is_two_zone = false;
      t.show_chevron = !is_text;
      t.has_rail = !is_text && (slots[r].level >= 0);
      t.rail_pct = std::clamp(slots[r].level, 0, 100);
      t.accent_c = is_cur ? ctx.theme_primary : (is_grouped ? ctx.col_silver : ui::chrome_card_brd_off());
      t.title_c = is_text ? ctx.col_slate : ctx.col_white;
      t.subtitle_c = is_cur ? ctx.col_silver : ctx.col_slate;
      t.mdi_icon = is_grouped ? "mdi:speaker-multiple" : "mdi:speaker";
      t.widget_id = is_text ? WidgetId::NONE : WidgetId::CONTROL_TILE;
      t.param = static_cast<int16_t>(r);
      ++tile_cnt;
    }

    ui::ControlTileGridSpec gspec{};
    gspec.page_id = PageId::MUSIC;
    gspec.cur_page = pg - 1;
    gspec.total_pages = tot;
    gspec.grid_top = grid_top;
    gspec.grid_bot = grid_bot;
    gspec.items = tiles;
    gspec.item_count = tile_cnt;
    gspec.empty_message = "No speakers found";
    ui::render_control_tile_grid(it, ctx, gspec);
    render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
    return;
  }

  if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_QUEUE) {
    render_page_header(it, ctx.cx, "PLAYBACK QUEUE", ctx.font_small);

    const int strip_h = std::clamp(dp_px(32), 28, 46);
    const int sy0 = ly.hdr_y + dp_px(22);
    const int strip_cy = sy0 + strip_h / 2;
    const int strip_span = ly.band_safe_span(strip_cy, strip_h, dp_px(12));
    const int gap = std::max(4, dp_px(5));
    const int strip_w = std::min(std::max(ly.list_card_w, 3 * min_hit + 2 * gap),
                                 std::min(ly.max_content_w(), std::max(160, strip_span)));
    const int pw = (strip_w - 2 * gap) / 3;
    const int sx0 = ctx.cx - strip_w / 2;

    const bool can_shuf = (ms.media_caps & kMediaCapShuffleSet) != 0U;
    const bool can_rep = (ms.media_caps & kMediaCapRepeatSet) != 0U;
    const bool shuf_on = ms.shuffle;
    const bool rep_on = (ms.repeat_mode != static_cast<uint8_t>(MusicRepeatMode::OFF));
    const bool compact_q = (pw < 118);
    char rep_txt[20];
    if (compact_q) std::snprintf(rep_txt, sizeof(rep_txt), "%s", music_repeat_mode_label(ms.repeat_mode));
    else std::snprintf(rep_txt, sizeof(rep_txt), "Rep: %s", music_repeat_mode_label(ms.repeat_mode));

    const int q_hit_h = std::max(strip_h, std::min(min_hit, ly.slot5_h));
    ui::action_pill(it, sx0, pw, strip_cy, strip_h,
                    (can_shuf && shuf_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                    (can_shuf && shuf_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    compact_q ? (shuf_on ? "On" : "Shuf") : (shuf_on ? "Shuf On" : "Shuffle"),
                    !can_shuf ? ctx.col_gray : ctx.col_white, ctx.font_small,
                    can_shuf ? WidgetId::MUSIC_SHUFFLE_BTN : WidgetId::NONE,
                    can_shuf ? kHitTap : 0, 0, q_hit_h);
    ui::action_pill(it, sx0 + pw + gap, pw, strip_cy, strip_h,
                    (can_rep && rep_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                    (can_rep && rep_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    rep_txt, !can_rep ? ctx.col_gray : ctx.col_white, ctx.font_small,
                    can_rep ? WidgetId::MUSIC_REPEAT_BTN : WidgetId::NONE,
                    can_rep ? kHitTap : 0, 0, q_hit_h);
    ui::action_pill(it, sx0 + 2 * (pw + gap), pw, strip_cy, strip_h,
                    ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                    "Clear", ctx.col_slate, ctx.font_small,
                    WidgetId::MUSIC_QUEUE_CLEAR, kHitTap, 0, q_hit_h);

    const int content_top = sy0 + strip_h + dp_px(6);
    const int vis_rows = std::clamp(ly.queue_list_rows, 3, kMaxListSlots);
    const int pg = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    const int tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC);
    const BrowseSlotItem *slots = rs.music_slots();
    int drawn = 0;
    for (int r = 0; r < vis_rows; ++r) {
      if (slots[r].name.empty()) continue;
      const bool is_now = slots[r].is_current || slots[r].active;
      const bool actionable = (!slots[r].id.empty() || !slots[r].queue_item_id.empty()) &&
                              slots[r].type != "text";
      render_music_packed_slot_row(it, ctx, r, vis_rows, content_top, full_list_bot_limit,
                                   slots[r].name.c_str(), is_now ? "NOW" : "",
                                   is_now, /*has_leading_play=*/false, actionable);
      ++drawn;
    }
    if (drawn == 0) {
      render_empty_state(it, ctx.cx, (content_top + full_list_bot_limit) / 2, "Queue is empty",
                         ctx.font_small, ctx.col_slate);
    }
    render_vertical_page_pips(it, pg > 1, pg < tot, ctx.col_bg, ctx.theme_primary);
    render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
    return;
  }

  if (m.view == MusicView::LIBRARY && m.drilldown == MusicDrilldown::NONE) {
    static constexpr int kLibCatCount = 8;
    static constexpr const char *kCatLabels[kLibCatCount] = {
        "Favorites", "Recently Played", "Playlists", "Artists",
        "Albums", "Podcasts", "Radio", "Audiobooks"};
    static constexpr const char *kCatIcons[kLibCatCount] = {
        "mdi:heart", "mdi:history", "mdi:playlist-music", "mdi:account-music",
        "mdi:album", "mdi:podcast", "mdi:radio-tower", "mdi:book-open-variant"};

    const int per_pg = control_tile_grid_per_page();
    const int total_pages = std::max(1, (kLibCatCount + per_pg - 1) / per_pg);
    const int cat_pg = std::clamp(m.category_page, 1, total_pages);
    m.category_page = cat_pg;
    const int start_i = (cat_pg - 1) * per_pg;
    const int page_cnt = std::min(per_pg, kLibCatCount - start_i);

    const int grid_top = ui::render_control_grid_header(
        it, ctx, "LIBRARY", cat_pg - 1, total_pages, /*show_pips=*/true);
    const int grid_bot = ly.mode_bar_zone_top() - dp_px(10);

    ui::ControlTileItem tiles[9]{};
    for (int local_i = 0; local_i < page_cnt && local_i < 9; ++local_i) {
      const int cat_idx = start_i + local_i;
      ui::ControlTileItem &t = tiles[local_i];
      t.title = kCatLabels[cat_idx];
      t.is_two_zone = false;
      t.show_chevron = true;
      t.accent_c = ctx.theme_primary;
      t.title_c = ctx.col_white;
      t.subtitle_c = ctx.col_slate;
      t.mdi_icon = kCatIcons[cat_idx];
      t.widget_id = WidgetId::CONTROL_TILE;
      t.param = static_cast<int16_t>(cat_idx);
    }

    ui::ControlTileGridSpec gspec{};
    gspec.page_id = PageId::MUSIC;
    gspec.cur_page = cat_pg - 1;
    gspec.total_pages = total_pages;
    gspec.grid_top = grid_top;
    gspec.grid_bot = grid_bot;
    gspec.items = tiles;
    gspec.item_count = page_cnt;
    gspec.empty_message = "Library unavailable";
    ui::render_control_tile_grid(it, ctx, gspec);

    if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
    return;
  }

  const int vis_rows = std::clamp(ly.list_rows, 4, kMaxListSlots);
  std::string hdr_title = m.selected_category_title;
  if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_ALBUM) {
    hdr_title = trk.is_speech ? "EPISODES" : "ALBUM TRACKS";
  } else if (hdr_title.empty()) {
    hdr_title = "LIBRARY";
  }
  render_page_header(it, ctx.cx, hdr_title, ctx.font_small);

  const int content_top = ly.hdr_y + dp_px(24);
  const int pg = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
  const int tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC);
  const BrowseSlotItem *slots = rs.music_slots();
  int drawn = 0;
  for (int r = 0; r < vis_rows; ++r) {
    if (slots[r].name.empty()) continue;
    const bool actionable = !slots[r].id.empty() && slots[r].type != "text";
    const bool has_leading_play = actionable && is_music_playable_container_type(slots[r].type);
    render_music_packed_slot_row(it, ctx, r, vis_rows, content_top, full_list_bot_limit,
                                 slots[r].name.c_str(), (slots[r].type == "podcast") ? ">" : "",
                                 slots[r].active || slots[r].is_current,
                                 has_leading_play, actionable);
    ++drawn;
  }
  if (drawn == 0) {
    render_empty_state(it, ctx.cx, (content_top + full_list_bot_limit) / 2, "No items available",
                       ctx.font_small, ctx.col_slate);
  }

  render_vertical_page_pips(it, pg > 1, pg < tot, ctx.col_bg, ctx.theme_primary);
  render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
}

void render_scrub_takeover(Rgb565Surface &it, const UiFrameContext &ctx,
                           const ResolvedTrackStrings &trk, float live_pos_sec, float dur_sec) {
  const auto &ms = media_state();
  const auto &ly = layout();
  const ScrubStackLayout sc = compute_scrub_stack_layout();

  const std::string title_lbl = trk.title.empty() ? std::string("Track Scrubber") : trk.title;
  const std::string fit_t = fit_text_to_width_font(title_lbl, safe_span(sc.title_y, 24), ctx.font_small);
  ui::shadow_print(it, ctx.cx, sc.title_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER, fit_t.c_str(), true);

  char el_buf[16], du_buf[16], time_lbl[40];
  format_mmss((live_pos_sec >= 0.0f) ? static_cast<int>(live_pos_sec) : 0, el_buf, sizeof(el_buf));
  format_mmss((dur_sec > 0.5f) ? static_cast<int>(dur_sec + 0.5f) : -1, du_buf, sizeof(du_buf));
  std::snprintf(time_lbl, sizeof(time_lbl), "%s  /  %s", el_buf, du_buf);
  ui::shadow_print(it, ctx.cx, sc.time_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER, time_lbl, true);

  const int sl_span = std::min(ly.max_content_w(500), ly.band_safe_span(sc.slider.cy(), sc.slider.h, 18));
  const int sl_w = std::max(ly.min_hit_px(), sl_span);
  const float prog = (dur_sec > 0.5f) ? std::clamp(live_pos_sec / dur_sec, 0.0f, 1.0f) : 0.0f;
  ui::inline_slider(it, ctx.cx - sl_w / 2, sl_w, sc.slider.cy(),
                    std::max(8, dp_px(8)), sc.slider.y0, sc.slider.h,
                    prog, ctx.theme_primary, WidgetId::MUSIC_SCRUB_BAR);

  const int pill_vis_h = std::clamp(dp_px(38), 30, sc.steps.h);
  const int gap = std::max(6, dp_px(8));
  const ui::ActionPillSpec step_specs[2] = {
      {"-15s", WidgetId::MUSIC_SCRUB_STEP_BACK, ui::chrome_card_brd_off(),
       ui::chrome_card_bg_off(), ctx.col_white, -15, "mdi:rewind-15"},
      {"+30s", WidgetId::MUSIC_SCRUB_STEP_FWD, ui::chrome_card_brd_off(),
       ui::chrome_card_bg_off(), ctx.col_white, 30, "mdi:fast-forward-30"},
  };
  ui::action_pill_row(it, sc.steps.cy(), pill_vis_h,
                      std::min(ly.max_content_w(440), ly.band_safe_span(sc.steps.cy(), sc.steps.h, 14)),
                      dp_px(180), gap, step_specs, 2, ctx.font_small, 14);

  const bool can_shuf = (ms.media_caps == 0U) || ((ms.media_caps & kMediaCapShuffleSet) != 0U);
  const bool can_rep = (ms.media_caps == 0U) || ((ms.media_caps & kMediaCapRepeatSet) != 0U);
  const bool shuf_on = ms.shuffle;
  const bool rep_on = (ms.repeat_mode != static_cast<uint8_t>(MusicRepeatMode::OFF));
  const bool fav_on = ms.favorite;
  // Keep 3 x 7 mm mode targets whenever the pill band's chord allows (compact round panels).
  const int mode_row_w = std::max(
      std::min(ly.max_content_w(480), ly.band_safe_span(sc.modes.cy(), sc.modes.h, 12)),
      std::min(3 * ly.min_hit_px() + 2 * gap, ly.band_safe_span(sc.modes.cy(), pill_vis_h, 12)));
  const int approx_mode_btn_w = (mode_row_w - 2 * gap) / 3;
  const char *rep_icon =
      (ms.repeat_mode == static_cast<uint8_t>(MusicRepeatMode::ONE)) ? "mdi:repeat-once" : "mdi:repeat";

  const ui::ActionPillSpec mode_specs[3] = {
      {(approx_mode_btn_w < 132) ? (shuf_on ? "On" : "Shuf") : "Shuffle",
       WidgetId::MUSIC_SHUFFLE_BTN,
       (can_shuf && shuf_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
       (can_shuf && shuf_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
       can_shuf ? ctx.col_white : ctx.col_gray, 0, "mdi:shuffle-variant"},
      {music_repeat_mode_label(ms.repeat_mode),
       WidgetId::MUSIC_REPEAT_BTN,
       (can_rep && rep_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
       (can_rep && rep_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
       can_rep ? ctx.col_white : ctx.col_gray, 0, rep_icon},
      {(approx_mode_btn_w < 112) ? "Like" : (fav_on ? "Saved" : "Like"),
       WidgetId::MUSIC_FAVORITE_BTN,
       fav_on ? ctx.theme_primary : ui::chrome_card_brd_off(),
       fav_on ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
       ctx.col_white, 0, fav_on ? "mdi:heart" : "mdi:heart-outline"},
  };
  ui::action_pill_row(it, sc.modes.cy(), pill_vis_h, mode_row_w, dp_px(160), gap,
                      mode_specs, 3, ctx.font_small, 12);
}

void render_now_playing_view(Rgb565Surface &it, const UiFrameContext &ctx,
                             bool draw_mode_bar = true, bool force_hud = false) {
  auto &rs = runtime_state();
  const auto &ms = media_state();
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);
  const std::string_view ov_opt(pref_music_overlay_style_cstr(ctx.prefs()));

  const bool always_vis = (ov_opt == "always_visible");
  const bool scrub_open = (rs.music.takeover == MusicTakeover::SCRUB);
  const bool show_controls = force_hud || always_vis || rs.music.hud_active;
  const bool show_metadata = force_hud || always_vis || (ov_opt == "art_and_metadata") || rs.music.hud_active;
  const bool has_overlay = show_controls || show_metadata || scrub_open;

  render_music_art_or_wallpaper_base(it, ctx, show_controls || scrub_open,
                                     show_metadata || scrub_open,
                                     has_overlay ? kArtDimMusicHud : 0);

  const float dur_sec = (!std::isnan(ms.duration) && ms.duration > 0.0f) ? ms.duration : 0.0f;
  float live_pos_sec = static_cast<float>(ms.interpolated_position_ms(ctx.now_ms)) * 0.001f;
  if (scrub_open && rs.music.pos_sync_time != 0U) {
    live_pos_sec = rs.music.pos_base;
    const uint32_t sync_el = monotonic_elapsed_ms(ctx.now_ms, rs.music.pos_sync_time);
    if (trk.is_playing && sync_el < 0x80000000U) {
      live_pos_sec += static_cast<float>(sync_el) * 0.001f;
    }
    if (dur_sec > 0.0f && live_pos_sec > dur_sec) live_pos_sec = dur_sec;
  }

  if (scrub_open) {
    render_scrub_takeover(it, ctx, trk, live_pos_sec, dur_sec);
    return;
  }

  const MusicTransportLayout tg = compute_music_transport_layout();
  const int min_hit = ly.min_hit_px();

  if (show_metadata) {
    const int title_y = ly.hdr_y;
    const int sub_y = title_y + kAutoFonts.small + dp_px(5);
    const int prog_h = std::max(4, dp_px(4));
    const int prog_y = sub_y + kAutoFonts.small / 2 + dp_px(10);
    const int time_y = prog_y + prog_h + dp_px(11);
    const int raw_prog_span = ly.band_safe_span(prog_y + prog_h / 2, prog_h + dp_px(16), ly.is_round ? 22 : 12);
    const int target_prog_w = ly.is_round
                                  ? std::min(dp_px(360), raw_prog_span)
                                  : std::min(dp_px(520), std::max((SCREEN_W * 88) / 100, dp_px(240)));
    const int prog_w = std::max(min_hit, std::min(target_prog_w, raw_prog_span));
    const int prog_x0 = ctx.cx - prog_w / 2;

    const std::string raw_title = !trk.title.empty()
                                      ? trk.title
                                      : (trk.speaker_entity.empty() ? std::string("Select Speaker")
                                                                    : std::string("Ready to Play"));
    ui::shadow_print(it, ctx.cx, title_y, ctx.font_small, ctx.col_white,
                     TextAlign::CENTER,
                     fit_text_to_width_font(raw_title, safe_span(title_y, 20), ctx.font_small).c_str());

    std::string sub_line;
    if (!trk.artist.empty() && !trk.album.empty()) sub_line = trk.artist + " • " + trk.album;
    else if (!trk.artist.empty()) sub_line = trk.artist;
    else if (!trk.album.empty()) sub_line = trk.album;
    else sub_line = kUnknownGlyph;
    const UiColor sub_col = (!trk.title.empty() && trk.is_playing) ? ctx.col_silver : ctx.col_slate;
    ui::shadow_print(it, ctx.cx, sub_y, ctx.font_small, sub_col,
                     TextAlign::CENTER,
                     fit_text_to_width_font(sub_line, safe_span(sub_y, 20), ctx.font_small).c_str());

    const float prog = (dur_sec > 0.5f) ? std::clamp(live_pos_sec / dur_sec, 0.0f, 1.0f) : 0.0f;
    const float cap_r = static_cast<float>(prog_h) * 0.5f;
    fill_round_rect_aa(it, prog_x0, prog_y, prog_w, prog_h, cap_r, kChromeBarTrack, kChromeTrack);
    const int fill_w = static_cast<int>(std::lround(prog * static_cast<float>(prog_w)));
    if (fill_w > 1) {
      fill_round_rect_aa(it, prog_x0, prog_y, fill_w, prog_h, cap_r, ctx.theme_primary);
    }
    if (dur_sec > 0.5f) {
      const float dot_r = std::max(3.2f, static_cast<float>(prog_h) * 0.95f);
      const float dot_x = static_cast<float>(std::clamp(prog_x0 + fill_w, prog_x0 + 2, prog_x0 + prog_w - 2));
      ui::draw_aa_disc(it, dot_x, static_cast<float>(prog_y) + cap_r, dot_r, ctx.col_white, 245);
    }

    char el_buf[16], du_buf[16];
    format_mmss((!trk.title.empty() || live_pos_sec > 0.5f) ? static_cast<int>(live_pos_sec) : 0,
                el_buf, sizeof(el_buf));
    format_mmss((dur_sec > 0.5f) ? static_cast<int>(dur_sec + 0.5f) : -1, du_buf, sizeof(du_buf));
    ui::shadow_print(it, prog_x0, time_y, ctx.font_small, ctx.col_slate, TextAlign::CENTER_LEFT, el_buf);
    ui::shadow_print(it, prog_x0 + prog_w, time_y, ctx.font_small, ctx.col_slate, TextAlign::CENTER_RIGHT, du_buf);

    const char *st_icons[3]{};
    UiColor st_cols[3]{};
    int st_cnt = 0;
    if (ms.shuffle) {
      st_icons[st_cnt] = "mdi:shuffle-variant";
      st_cols[st_cnt] = ctx.theme_primary;
      ++st_cnt;
    }
    if (ms.repeat_mode != static_cast<uint8_t>(MusicRepeatMode::OFF)) {
      st_icons[st_cnt] = (ms.repeat_mode == static_cast<uint8_t>(MusicRepeatMode::ONE))
                             ? "mdi:repeat-once"
                             : "mdi:repeat";
      st_cols[st_cnt] = ctx.theme_primary;
      ++st_cnt;
    }
    if (ms.favorite) {
      st_icons[st_cnt] = "mdi:heart";
      st_cols[st_cnt] = ctx.col_red;
      ++st_cnt;
    }
    if (st_cnt > 0 && prog_w >= dp_px(160)) {
      const int st_sz = std::clamp(dp_px(13), 12, 20);
      const int st_sp = st_sz + dp_px(6);
      const int st_x0 = ctx.cx - ((st_cnt - 1) * st_sp) / 2;
      for (int si = 0; si < st_cnt; ++si) {
        render_mdi_icon(it, st_icons[si], st_x0 + si * st_sp, time_y, st_sz, st_cols[si], true);
      }
    }

    const int scrub_y0 = std::max(0, prog_y - dp_px(8));
    const int max_scrub_y1 = tg.transport_cy - tg.play_r - 4;
    const int scrub_h = std::max(16, std::min(time_y + kAutoFonts.small / 2 + dp_px(4), max_scrub_y1) - scrub_y0);
    const int scrub_pad = std::max(0, (min_hit - scrub_h + 1) / 2);
    frame_hits().add_rect(prog_x0, scrub_y0, prog_w, scrub_h,
                          WidgetId::MUSIC_SCRUB_OPEN_BTN, kHitTap, 0, scrub_pad);
  }

  if (show_controls) {
    ui::mini_transport(it, ctx.cx, tg.transport_cy, tg.dx, tg.play_r, tg.side_r,
                       trk.is_playing, trk.is_speech, ctx.theme_primary, ctx.col_white, true);

    const bool show_toast = is_feedback_active(
        ctx.now_ms, rs.music.feedback_timer, kMusicFeedbackDurationMs, rs.music.action_feedback);
    const int cap_span = safe_span(tg.spk_caption_y, 24);
    if (show_toast) {
      const std::string fit_fb = fit_text_to_width_font(rs.music.action_feedback, cap_span, ctx.font_small);
      ui::shadow_print(it, ctx.cx, tg.spk_caption_y, ctx.font_small, ctx.col_gold,
                       TextAlign::CENTER, fit_fb.c_str());
    } else {
      const int vis_w = ui::context_switcher_row(
          it, ctx.cx, tg.spk_caption_y, cap_span,
          ms.is_local ? "mdi:speaker" : "mdi:speaker-wireless",
          trk.speaker_name, ctx.font_small, kAutoFonts.small,
          ctx.col_silver, ctx.col_slate, "mdi:speaker");
      const int spk_w = std::max(min_hit, std::min(cap_span, vis_w + dp_px(18)));
      const int spk_hit_h = tg.spk_vis_h | 1;
      const int spk_pad = std::max(0, (min_hit - spk_hit_h + 1) / 2);
      frame_hits().add_centered_rect(ctx.cx, tg.spk_caption_y, spk_w, spk_hit_h,
                                     WidgetId::MUSIC_SPEAKER_PICKER_BTN, kHitTap, 0, spk_pad);
    }

    if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
  }
}

}  // namespace

void music_volume_dirty_band(int &out_y0, int &out_y1) noexcept {
  const VolumePopoverGeom g = compute_music_volume_popover_geom(media_state());
  compute_volume_popover_dirty_band(g, out_y0, out_y1);
}

void render_music_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &m = rs.music;

  if (m.takeover == MusicTakeover::ACTION_SHEET) {
    render_music_art_or_wallpaper_base(it, ctx, /*has_controls_scrim=*/true,
                                       /*has_metadata_scrim=*/true, kArtDimMenu);
    render_music_action_sheet_takeover(it, ctx);
    return;
  }

  if (m.takeover == MusicTakeover::VOLUME) {
    if (m.view == MusicView::LIBRARY && m.drilldown == MusicDrilldown::NONE) {
      render_music_browse_views(it, ctx, /*draw_mode_bar=*/false);
    } else if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::NONE) {
      render_music_track_root_view(it, ctx, /*draw_mode_bar=*/false);
    } else if (m.view == MusicView::LYRICS && m.drilldown == MusicDrilldown::NONE) {
      render_music_lyrics_view(it, ctx, /*draw_mode_bar=*/false, /*force_hud=*/true);
    } else {
      render_now_playing_view(it, ctx, /*draw_mode_bar=*/false, /*force_hud=*/true);
    }
    frame_hits().clear();

    const auto &ms = media_state();
    const VolumePopoverGeom g = compute_music_volume_popover_geom(ms);
    const auto &gest = touch_gesture();
    const int cur_ctx = compute_touch_context(rs);
    uint16_t pressed_wid = WidgetId::NONE;
    if (gest.active && !gest.swipe_committed && !gest.tap_cancelled &&
        gest.start_page == PageId::MUSIC && gest.start_context == cur_ctx &&
        (gest.pressed_wid == WidgetId::MUSIC_VOL_UP_STEP ||
         gest.pressed_wid == WidgetId::MUSIC_VOL_DOWN_STEP ||
         gest.pressed_wid == WidgetId::MUSIC_VOL_MUTE_BTN)) {
      pressed_wid = gest.pressed_wid;
    }
    ui::VolumePopoverViewSpec vspec{};
    vspec.vol_pct = std::clamp(ms.is_local ? ctx.spk_vol_pct : rs.music.remote_vol_pct, 0, 100);
    vspec.half_step = !ms.is_local && ((ms.media_caps & kMediaCapVolumeHalfStep) != 0U);
    vspec.vol_half_pct = ms.is_local ? (vspec.vol_pct * 2) : std::clamp(rs.music.remote_vol_half_pct, 0, 200);
    vspec.has_pct = ms.is_local || ms.has_volume;
    vspec.muted = music_has_mute_cap(ms) && ms.muted;
    vspec.pressed_wid = pressed_wid;
    vspec.wids = VolumePopoverWidgetIds{
        WidgetId::MUSIC_TAKEOVER_BACKDROP,
        WidgetId::MUSIC_VOL_MUTE_BTN,
        WidgetId::MUSIC_VOL_UP_STEP,
        WidgetId::MUSIC_VOL_DOWN_STEP,
    };
    ui::render_volume_popover(it, ctx, g, vspec);
    render_music_stadium_mode_bar(it, ctx);
    return;
  }

  switch (m.view) {
    case MusicView::NOW_PLAYING:
      render_now_playing_view(it, ctx);
      return;
    case MusicView::LYRICS:
      render_music_lyrics_view(it, ctx);
      return;
    case MusicView::SPEAKERS:
      render_music_browse_views(it, ctx);
      return;
    case MusicView::TRACK:
      if (m.drilldown == MusicDrilldown::NONE) render_music_track_root_view(it, ctx);
      else if (m.drilldown == MusicDrilldown::TRACK_INFO) render_music_info_view(it, ctx);
      else render_music_browse_views(it, ctx);
      return;
    case MusicView::LIBRARY:
    default:
      render_music_browse_views(it, ctx);
      return;
  }
}

namespace {

inline std::string resolve_browse_item_media_type(const DeviceRuntimeState &rs,
                                                  const BrowseSlotItem &item) {
  if (rs.music.selected_category_mode == "artist") return "artist";
  if (rs.music.selected_category_mode == "album" ||
      rs.music.selected_category_mode == "artist_albums") return "album";
  if (rs.music.selected_category_mode == "podcast") return "podcast";
  if (rs.music.selected_category_mode == "podcast_episodes") return "podcast_episode";
  if (rs.music.selected_category_mode == "playlist") return "playlist";
  if (rs.music.selected_category_mode == "radio") return "radio";
  if (rs.music.selected_category_mode == "audiobook") return "audiobook";
  if (!item.type.empty() && item.type != "player" && item.type != "text") return item.type;
  return "track";
}

void resolve_music_track_strings(const UiTouchRuntime &rt,
                                 std::string &out_title, std::string &out_artist,
                                 std::string &out_album, bool &out_speech) {
  const auto &ms = media_state();
  if (!ms.is_local) {
    out_title = ms.title;
    out_artist = ms.artist;
    out_album = ms.album;
  } else {
    out_title = !rt.track_title.empty() ? rt.track_title : ms.title;
    out_artist = !rt.track_artist.empty() ? rt.track_artist : ms.artist;
    out_album = !rt.track_album.empty() ? rt.track_album : ms.album;
  }
  const std::string_view mt = !ms.media_type.empty() ? std::string_view(ms.media_type) : std::string_view("music");
  out_speech = is_speech_media_type(mt);
}

}  // namespace

namespace touch_detail {

void reset_music_loading_slots(DeviceRuntimeState &rs, const char *msg) {
  auto *slots = rs.music_slots();
  slots[0] = BrowseSlotItem{};
  slots[0].name = msg;
  slots[0].type = "text";
  for (size_t i = 1; i < DeviceRuntimeState::kSlotsPerPage; ++i) {
    slots[i] = BrowseSlotItem{};
    slots[i].type = "player";
  }
}

void reset_music_to_now_playing(DeviceRuntimeState &rs, uint32_t now_ms, bool show_hud) {
  cancel_core_timeout(kTimeoutMusicPeerBrowseId);
  rs.music.reset_overlays();
  rs.music.clear_lyrics_auto_state();
  rs.music.return_to_lyrics = false;
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.sync_carousel_for_view(layout().dock_slot_count);
  mode_bar_anim().snap(0, 0);
  rs.music.hud_active = show_hud;
  rs.music.hud_timer = now_ms;
}

std::string resolve_music_speaker_entity(const DeviceRuntimeState &) {
  const auto &ms = media_state();
  return !ms.active_speaker.empty() ? ms.active_speaker : ms.local_speaker;
}

int fetch_music_browse_for_current_view(const DeviceRuntimeState &rs, uint32_t now_ms) {
  cancel_core_timeout(kTimeoutMusicPeerBrowseId);
  const std::string &mode_s = rs.music.selected_category_mode;
  const int page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
  std::string_view search_sv{};
  if (mode_s == "artist_albums") {
    search_sv = rs.music.drilldown_artist_name;
  } else if (mode_s == "current_album_tracks" || mode_s == "album_tracks" ||
             mode_s == "podcast_episodes" || mode_s == "bio") {
    search_sv = rs.music.drilldown_album_id;
  }
  const std::string_view alb_opt(pref_album_sort_order_cstr());
  const char *alb_sort =
      (alb_opt == "newest_on_top") ? "year_desc" : ((alb_opt == "oldest_on_top") ? "year" : "name");
  const std::string_view art_opt(pref_artist_album_sort_order_cstr());
  const char *art_sort =
      (art_opt == "alphabetical") ? "name" : ((art_opt == "newest_on_top") ? "year_desc" : "year");
  const std::string_view pod_opt(pref_podcast_sort_order_cstr());
  const char *pod_sort = (pod_opt == "oldest_on_top") ? "oldest" : "newest";
  const int psize = music_browse_page_size_for(rs.music.view, rs.music.drilldown, mode_s);
  return latter_core::emit_music_browse(
      mode_s, page, search_sv, media_state().active_speaker,
      media_state().last_speaker, alb_sort, art_sort, pod_sort, psize, now_ms);
}

void step_music_volume(int dir, const UiTouchRuntime &rt,
                       uint32_t now_ms, bool from_render_frame) {
  auto &rs = runtime_state();
  auto &m = rs.music;
  auto &ms = media_state();
  m.takeover_interacted_ms = (now_ms == 0U) ? 1U : now_ms;
  m.hud_timer = now_ms;
  bool unmuted = false;
  if (ms.muted && dir > 0) {
    m.note_opt_muted(ms, false, now_ms);
    unmuted = true;
  }
  const float new_vol = latter_core::media_step_volume(dir, rt.local_mp_volume, now_ms);
  if (new_vol >= 0.0f) {
    rt.local_mp_volume = new_vol;
    latter_runtime().music_op(
        latter_core::MusicRuntimeOp::StepLocalVolPct,
        std::clamp(static_cast<int>(std::lround(new_vol * 100.0f)), 0, 100));
  }
  if (unmuted) {
    mark_dirty_full();
    if (!from_render_frame) rt.schedule_disp();
  } else {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    music_volume_dirty_band(vy0, vy1);
    if (from_render_frame) mark_dirty_band(vy0, vy1);
    else rt.schedule_band_disp(vy0, vy1);
  }
}

}  // namespace touch_detail

void request_music_lyrics_refresh(const std::string &track_key, const std::string &speaker_entity,
                                  uint32_t now_ms) {
  cancel_core_timeout(kTimeoutMusicPeerBrowseId);
  latter_core::emit_music_lyrics_fetch(track_key, speaker_entity, now_ms);
}

void enter_music_drilldown(MusicView tab, MusicDrilldown drill, uint32_t now_ms) {
  cancel_core_timeout(kTimeoutMusicPeerBrowseId);
  auto &rs = runtime_state();
  const auto &rt = touch_engine().runtime();
  auto &m = rs.music;

  m.reset_overlays();
  m.clear_lyrics_auto_state();
  m.hud_active = true;
  m.hud_timer = now_ms;
  rs.nav.menu_scroll_active = false;
  m.view = tab;
  m.drilldown = drill;
  m.sync_carousel_for_view(layout().dock_slot_count);

  std::string t_title, t_artist, t_album;
  bool is_speech = false;
  resolve_music_track_strings(rt, t_title, t_artist, t_album, is_speech);

  auto fetch_now = [&](const char *mode, std::string title, const char *loading_msg) {
    m.selected_category_mode = mode;
    m.selected_category_title = std::move(title);
    rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
    touch_detail::reset_music_loading_slots(rs, loading_msg);
    touch_detail::fetch_music_browse_for_current_view(rs, now_ms);
  };

  switch (drill) {
    case MusicDrilldown::TRACK_QUEUE:
      fetch_now("active_queue", "PLAYBACK QUEUE", "Loading queue...");
      break;
    case MusicDrilldown::TRACK_ALBUM:
      m.drilldown_album_id = !t_album.empty() ? t_album : t_artist;
      fetch_now(
          is_speech ? "podcast_episodes" : "current_album_tracks",
          t_album.empty() ? std::string(is_speech ? "EPISODES" : "ALBUM TRACKS") : t_album,
          is_speech ? "Loading episodes..." : "Loading album tracks...");
      break;
    case MusicDrilldown::TRACK_INFO:
      m.info_scroll_px = 0;
      m.drilldown_album_id.clear();
      {
        JsonWriter w(m.drilldown_album_id);
        w.begin_array();
        w.val_str(t_title);
        w.val_str(t_artist);
        w.val_str(t_album);
        w.end_array();
      }
      fetch_now("bio", "TRACK INFO", "Loading...");
      break;
    default:
      break;
  }
}

void activate_music_peer_tab(MusicView target, uint32_t now_ms, bool immediate_fetch) {
  static constexpr uint32_t kMusicPeerBrowseDebounceMs = 380U;
  cancel_core_timeout(kTimeoutMusicPeerBrowseId);
  auto &rs = runtime_state();
  const auto &rt = touch_engine().runtime();
  auto &m = rs.music;

  const bool from_lyrics = (m.view == MusicView::LYRICS);
  const bool prev_ret = m.return_to_lyrics;
  m.reset_overlays();
  m.clear_lyrics_auto_state();
  m.return_to_lyrics =
      (target == MusicView::NOW_PLAYING || target == MusicView::LYRICS) ? false : (from_lyrics || prev_ret);
  m.hud_active = (target != MusicView::LYRICS);
  m.hud_timer = m.hud_active ? now_ms : 0U;
  rs.nav.menu_scroll_active = false;
  m.view = target;
  m.sync_carousel_for_view(layout().dock_slot_count);

  std::string t_title, t_artist, t_album;
  bool is_speech = false;
  resolve_music_track_strings(rt, t_title, t_artist, t_album, is_speech);

  switch (target) {
    case MusicView::NOW_PLAYING:
      break;
    case MusicView::LYRICS: {
      mode_bar_anim().snap(0, -1);
      auto &lyr = m.lyrics;
      lyr.manual_override_until_ms = 0U;
      const std::string key = build_music_track_key(t_title, t_artist);
      if (!key.empty() && lyr.track_key != key) {
        reset_lyrics_track_state(lyr, key, !is_speech);
        if (!is_speech) {
          request_music_lyrics_refresh(key, touch_detail::resolve_music_speaker_entity(rs), now_ms);
        }
      }
      break;
    }
    case MusicView::LIBRARY:
      m.selected_category_mode = "categories";
      m.selected_category_title = "LIBRARY";
      m.category_page = 1;
      m.drilldown_parent_mode.clear();
      break;
    case MusicView::SPEAKERS:
      m.selected_category_mode = "speakers";
      m.selected_category_title = "SPEAKERS";
      rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = 1;
      rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
      touch_detail::reset_music_loading_slots(rs, "Loading...");
      if (immediate_fetch || core_timeout_bridge().schedule_fn == nullptr) {
        touch_detail::fetch_music_browse_for_current_view(rs, now_ms);
      } else {
        schedule_core_timeout(kTimeoutMusicPeerBrowseId, kMusicPeerBrowseDebounceMs, []() {
          auto &rs_now = runtime_state();
          if (rs_now.nav.gui_page != PageId::MUSIC ||
              rs_now.music.view != MusicView::SPEAKERS ||
              rs_now.music.drilldown != MusicDrilldown::NONE ||
              rs_now.music.takeover != MusicTakeover::NONE) {
            return;
          }
          touch_detail::fetch_music_browse_for_current_view(
              rs_now, touch_detail::now_or_hal_ms(last_user_touch_ms()));
        });
      }
      break;
    case MusicView::TRACK:
    default:
      m.selected_category_mode = "track_menu";
      m.selected_category_title = "TRACK";
      break;
  }
}

namespace {

inline void dispatch_music_play_item(const std::string &media_id, const std::string &media_type,
                                     const std::string &item_name, std::string_view enqueue,
                                     bool radio_mode, DeviceRuntimeState &rs, uint32_t now_ms) {
  if (media_id.empty()) return;
  auto &m = rs.music;
  auto &ms = media_state();
  if (ms.active_speaker.empty()) {
    ms.active_speaker = ms.local_speaker;
    ms.is_local = !ms.local_speaker.empty();
  }
  const std::string spk = touch_detail::resolve_music_speaker_entity(rs);
  if (enqueue == "play" || enqueue == "replace" || enqueue == "shuffle" || radio_mode) {
    audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_ms);
    music_queue_cleared() = false;
    if (media_type == "podcast" || media_type == "podcast_episode") ms.media_type = "podcast";
    else if (media_type == "audiobook") ms.media_type = "audiobook";
    else ms.media_type = "music";
  }
  if (radio_mode) m.action_feedback = "Radio: " + item_name;
  else if (enqueue == "shuffle") m.action_feedback = "Shuffling: " + item_name;
  else if (enqueue == "next") m.action_feedback = "Play Next: " + item_name;
  else if (enqueue == "add") m.action_feedback = "Added to Queue";
  else m.action_feedback = "Playing: " + item_name;
  m.feedback_timer = now_ms;
  m.hud_active = true;
  m.hud_timer = now_ms;
  latter_core::emit_media_play_item(spk, media_id, media_type, enqueue, radio_mode);
}

inline bool open_music_row_action_sheet(int slot_idx, DeviceRuntimeState &rs, uint32_t now_ms) {
  if (slot_idx < 0 || slot_idx >= LATTER_SLOT_COUNT) return false;
  const auto &sl = rs.music_slots()[slot_idx];
  const bool is_queue = (rs.music.view == MusicView::TRACK &&
                         rs.music.drilldown == MusicDrilldown::TRACK_QUEUE);
  if (sl.name.empty() || sl.type == "text") return false;
  if (!is_queue && sl.id.empty()) return false;
  if (is_queue && sl.id.empty() && sl.queue_item_id.empty()) return false;

  rs.music.action_sheet_slot = static_cast<int8_t>(slot_idx);
  rs.music.action_sheet_is_queue = is_queue;
  rs.music.action_sheet_id = sl.id;
  rs.music.action_sheet_name = sl.name;
  rs.music.action_sheet_type = resolve_browse_item_media_type(rs, sl);
  rs.music.action_sheet_is_container =
      is_music_playable_container_type(rs.music.action_sheet_type) ||
      (rs.music.action_sheet_type == "podcast");
  rs.music.action_sheet_queue_item_id = sl.queue_item_id;
  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  rs.music.takeover_interacted_ms = (now_ms == 0U) ? 1U : now_ms;
  return true;
}

inline void toggle_music_mute(const UiTouchRuntime &rt, uint32_t now_ms, bool from_popover) {
  auto &rs = runtime_state();
  auto &m = rs.music;
  auto &ms = media_state();
  const bool next_m = !ms.muted;
  m.note_opt_muted(ms, next_m, now_ms);
  latter_core::emit_media_mute_toggle(touch_detail::resolve_music_speaker_entity(rs));
  if (from_popover) {
    m.takeover_interacted_ms = (now_ms == 0U) ? 1U : now_ms;
    m.hud_timer = now_ms;
  } else {
    m.action_feedback = next_m ? "Muted" : "Unmuted";
    m.feedback_timer = now_ms;
    m.hud_timer = now_ms;
  }
  mark_dirty_full();
  rt.schedule_disp();
}

inline bool handle_music_back_step(TouchGestureEngine &eng, DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt, uint32_t now_ms) {
  auto &m = rs.music;
  auto finish_back = [&]() -> bool {
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  };
  auto finish_hud_back = [&]() -> bool {
    m.hud_active = true;
    m.hud_timer = now_ms;
    return finish_back();
  };
  auto clear_target_speaker = [&]() {
    m.target_speaker_id.clear();
    m.target_speaker_name.clear();
    m.target_speaker_grouped = false;
    m.target_speaker_can_group = true;
  };
  auto try_exit_direct_nav = [&]() -> bool {
    if (!m.direct_nav) return false;
    m.direct_nav = false;
    touch_detail::reset_music_to_now_playing(rs, now_ms, true);
    if (eng.return_from_shortcut_origin(now_ms)) return true;
    return finish_back();
  };

  if (m.takeover != MusicTakeover::NONE) {
    m.takeover = MusicTakeover::NONE;
    return finish_hud_back();
  }
  if (m.view == MusicView::LYRICS && m.drilldown == MusicDrilldown::NONE && m.hud_active) {
    m.hud_active = false;
    m.hud_timer = 0U;
    return finish_back();
  }
  if (m.drilldown == MusicDrilldown::SPEAKER_ACTIONS) {
    m.drilldown = MusicDrilldown::NONE;
    clear_target_speaker();
    return finish_hud_back();
  }
  if (m.view == MusicView::SPEAKERS && m.drilldown == MusicDrilldown::NONE) {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    if (try_exit_direct_nav()) return true;
    m.view = MusicView::NOW_PLAYING;
    m.sync_carousel_for_view(layout().dock_slot_count);
    return finish_hud_back();
  }
  if (m.drilldown == MusicDrilldown::TRACK_QUEUE ||
      m.drilldown == MusicDrilldown::TRACK_ALBUM ||
      m.drilldown == MusicDrilldown::TRACK_INFO) {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    if (try_exit_direct_nav()) return true;
    m.drilldown = MusicDrilldown::NONE;
    clear_target_speaker();
    m.selected_category_mode = "track_menu";
    m.selected_category_title = "TRACK";
    return finish_hud_back();
  }
  if (m.drilldown == MusicDrilldown::LIB_LIST) {
    int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    auto reload_lib_parent = [&](int saved_pg) -> bool {
      b_page = std::max(1, saved_pg);
      touch_detail::reset_music_loading_slots(rs, "Loading...");
      touch_detail::fetch_music_browse_for_current_view(rs, now_ms);
      return finish_back();
    };
    if (m.selected_category_mode == "album_tracks" || m.selected_category_mode == "podcast_episodes") {
      m.selected_category_mode = m.drilldown_parent_mode.empty() ? "album" : m.drilldown_parent_mode;
      if (m.selected_category_mode == "podcast") m.selected_category_title = "PODCASTS";
      else if (m.selected_category_mode == "playlist") m.selected_category_title = "PLAYLISTS";
      else if (m.selected_category_mode == "favorites") m.selected_category_title = "FAVORITES";
      else if (m.selected_category_mode == "recently_played") m.selected_category_title = "RECENTLY PLAYED";
      else if (m.selected_category_mode == "artist_albums") m.selected_category_title = m.drilldown_artist_name;
      else m.selected_category_title = "ALBUMS";
      return reload_lib_parent(m.drilldown_album_page);
    }
    if (m.selected_category_mode == "artist_albums") {
      if (m.drilldown_parent_mode == "favorites") {
        m.selected_category_mode = "favorites";
        m.selected_category_title = "FAVORITES";
      } else if (m.drilldown_parent_mode == "recently_played") {
        m.selected_category_mode = "recently_played";
        m.selected_category_title = "RECENTLY PLAYED";
      } else {
        m.selected_category_mode = "artist";
        m.selected_category_title = "ARTISTS";
      }
      return reload_lib_parent(m.drilldown_artist_page);
    }
    if (try_exit_direct_nav()) return true;
    m.drilldown = MusicDrilldown::NONE;
    m.selected_category_mode = "categories";
    m.selected_category_title = "LIBRARY";
    m.drilldown_artist_page = 1;
    m.drilldown_album_page = 1;
    return finish_hud_back();
  }
  return try_exit_direct_nav();
}

class MusicAppModule final : public IApp {
 public:
  bool has_mode_bar() const noexcept override { return true; }
  bool compositor_paints_backdrop() const noexcept override { return false; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.music.drilldown == MusicDrilldown::NONE &&
           (rs.music.takeover == MusicTakeover::NONE ||
            rs.music.takeover == MusicTakeover::VOLUME) &&
           rs.music.view != MusicView::SPEAKERS;
  }
  void on_enter(uint32_t now_ms) noexcept override {
    auto &rs = runtime_state();
    const auto &rt = touch_engine().runtime();
    touch_detail::reset_music_to_now_playing(rs, now_ms, true);
    const auto def_tab = persisted_prefs().music_default_tab_enum();
    if (def_tab == MusicDefaultTab::Library) {
      activate_music_peer_tab(MusicView::LIBRARY, now_ms, /*immediate_fetch=*/true);
    } else if (def_tab == MusicDefaultTab::Queue) {
      enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_QUEUE, now_ms);
    }
    touch_detail::snap_mode_bar_entry(
        rs.music.mode_bar_win_start,
        (def_tab == MusicDefaultTab::Library || def_tab == MusicDefaultTab::Queue)
            ? mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count)
            : 0);
    const auto &ms = media_state();
    if (rt.select_opt(PrefKey::ALBUM_ART_STYLE) != "none" &&
        (!ms.is_local || rt.album_art_w == 0) && ms.art_url != rs.music.loaded_art_url) {
      latter_runtime().media_fetch_op(latter_core::MediaFetchOp::FetchRemoteArtDebounced);
    }
  }
  void on_exit(uint32_t) noexcept override {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    runtime_state().music.clear_lyrics_auto_state();
  }
  void evict_psram() noexcept override { art_canvas_drop_all(); }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &ms = media_state();
    const bool is_playing_eff =
        is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
    Fnv1a32 h;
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
        (static_cast<uint32_t>(prefs.music_auto_open & 0x03U) << 19) |
        (ms.has_volume ? (1U << 21) : 0U) |
        (!rs.music.inflight_art_url.empty() ? (1U << 22) : 0U);
    h.add_u32(mu_flags);
    if (!mode_bar_anim().is_animating()) h.add_i32(rs.music.mode_bar_win_start + 1);
    h.add_i32(ms.queue_count);
    h.add_u32(ms.media_caps);
    h.add_str(ms.title);
    h.add_str(ms.artist);
    h.add_str(ms.album);
    h.add_str(ctx.track_title.sv());
    h.add_str(ctx.track_artist.sv());
    h.add_str(ctx.track_album.sv());
    h.add_str(ms.active_speaker);
    h.add_str(ms.speaker_name);
    h.add_str(ms.art_url);
    h.add_str(rs.music.loaded_art_url);
    h.add_str(pref_music_overlay_style_cstr(prefs));
    h.add_str(pref_music_auto_open_cstr(prefs));
    h.add_str(ctx.music_fullscreen_art_opt.sv());
    auto hash_art = [&](ArtImageView art) {
      h.add_u32(art.width);
      h.add_u32(art.height);
      if (art.valid()) {
        const size_t n = static_cast<size_t>(art.width) * static_cast<size_t>(art.height);
        h.add_u32(art.data[0]);
        h.add_u32(art.data[n / 2]);
        h.add_u32(art.data[n - 1]);
      }
    };
    hash_art(ctx.album_art);
    hash_art(ctx.remote_album_art);
    if (rs.music.view == MusicView::NOW_PLAYING && rs.music.drilldown == MusicDrilldown::NONE &&
        rs.music.takeover == MusicTakeover::NONE &&
        is_feedback_active(ctx.now_ms, rs.music.feedback_timer, kMusicFeedbackDurationMs, rs.music.action_feedback)) {
      h.add_str(rs.music.action_feedback);
    }
    if (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE) {
      const auto &lyr = rs.music.lyrics;
      h.add_u32(lyr.rev);
      h.add_u32((lyr.loading ? 1U : 0U) | (lyr.synced ? 2U : 0U));
      h.add_i32(lyr.active_line_idx + 2);
      h.add_i32(lyr.scroll_px);
      h.add_i32(lyr.target_scroll_px);
      h.add_bool(is_deadline_active(ctx.now_ms, lyr.manual_override_until_ms));
    } else if (rs.music.view != MusicView::NOW_PLAYING ||
               rs.music.drilldown != MusicDrilldown::NONE ||
               rs.music.takeover != MusicTakeover::NONE) {
      h.add_u32(rs.slot_rev_for(latter_rpc::SlotChannel::MUSIC));
      h.add_u32(static_cast<uint32_t>(rs.music.drilldown));
      h.add_i32(rs.music.category_page);
      h.add_i32(rs.music.drilldown_artist_page);
      h.add_i32(rs.music.drilldown_album_page);
      h.add_i32(rs.music.info_scroll_px);
      h.add_i32(rs.music.action_sheet_slot + 2);
      h.add_str(rs.music.target_speaker_id);
      h.add_str(rs.music.target_speaker_name);
      h.add_u32((rs.music.target_speaker_grouped ? 1U : 0U) |
                (rs.music.target_speaker_can_group ? 2U : 0U));
      h.add_i32(rs.slot_page_for(latter_rpc::SlotChannel::MUSIC));
      h.add_i32(rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
      const BrowseSlotItem *slots = rs.music_slots();
      for (size_t si = 0; si < DeviceRuntimeState::kSlotsPerPage; ++si) {
        h.add_str(slots[si].name);
        h.add_str(slots[si].id);
        h.add_str(slots[si].type);
        h.add_str(slots[si].queue_item_id);
        h.add_i32(slots[si].level + 2);
        h.add_u32((slots[si].active ? 1U : 0U) | (slots[si].is_current ? 2U : 0U));
      }
    }
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_music_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &ly = layout();
    if (rs.music.takeover != MusicTakeover::NONE || ev.rt == nullptr) return false;
    auto step_music_slots = [&](bool wrap) {
      music_scroll_tap_lockout_until_ms() = ev.now_ms + 160U;
      int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
      const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
      bool changed = false;
      const int next_pg = touch_detail::step_v_pager_swipe(
          b_page, 1, b_tot, ev.v_dir, wrap, PageId::MUSIC, ev.now_ms, changed);
      if (changed) {
        b_page = next_pg;
        last_music_page_req_ms() = ev.now_ms;
        touch_detail::fetch_music_browse_for_current_view(rs, ev.now_ms);
      }
      ev.rt->schedule_disp();
      return true;
    };
    if (rs.music.drilldown == MusicDrilldown::NONE) {
      if (ev.h_dir != 0) {
        const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
        const bool always_vis = (ev.rt->select_opt(PrefKey::MUSIC_OVERLAY_STYLE) == "always_visible");
        const bool mode_bar_visible =
            (rs.music.view != MusicView::NOW_PLAYING && rs.music.view != MusicView::LYRICS &&
             rs.music.view != MusicView::SPEAKERS) ||
            rs.music.hud_active ||
            (rs.music.view == MusicView::NOW_PLAYING && always_vis);
        if (mode_bar_visible && kMusicPeerTabCount > vis_cap && ev.start_y >= ly.mode_bar_zone_top()) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          step_mode_bar_window_page(rs.music.mode_bar_win_start, ev.h_dir, kMusicPeerTabCount, vis_cap);
          rs.music.hud_timer = ev.now_ms;
          ev.rt->schedule_disp();
          return true;
        }
        if ((rs.music.view == MusicView::LIBRARY && ev.start_y < ly.mode_bar_zone_top()) ||
            (rs.music.view == MusicView::SPEAKERS && ev.start_y < ly.back_y - dp_px(20))) {
          const bool is_lib = (rs.music.view == MusicView::LIBRARY);
          music_scroll_tap_lockout_until_ms() = ev.now_ms + 160U;
          int &pg = is_lib ? rs.music.category_page : rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
          const int per_pg = control_tile_grid_per_page();
          const int max_pg = is_lib ? std::max(1, (8 + per_pg - 1) / per_pg)
                                    : std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
          bool changed = false;
          pg = touch_detail::step_h_pager_swipe(
              std::clamp(pg, 1, max_pg), 1, max_pg, ev.h_dir, false, PageId::MUSIC, ev.now_ms, changed);
          rs.music.hud_timer = ev.now_ms;
          if (changed) {
            if (!is_lib) {
              last_music_page_req_ms() = ev.now_ms;
              touch_detail::fetch_music_browse_for_current_view(rs, ev.now_ms);
            }
            mark_dirty_full();
          }
          ev.rt->schedule_disp();
          return true;
        }
      }
      return false;
    }
    if ((rs.music.drilldown == MusicDrilldown::TRACK_QUEUE ||
         rs.music.drilldown == MusicDrilldown::TRACK_ALBUM) &&
        ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      return step_music_slots(false);
    }
    if (rs.music.drilldown == MusicDrilldown::LIB_LIST &&
        ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      return step_music_slots(
          rs.music.selected_category_mode == "artist" || rs.music.selected_category_mode == "album");
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = ((static_cast<int>(rs.music.view) & 0x07) << 5) |
              ((static_cast<int>(rs.music.drilldown) & 0x07) << 2) |
              (static_cast<int>(rs.music.takeover) & 0x03);
    out_drill = 0;
    if ((rs.music.view == MusicView::LIBRARY && rs.music.drilldown == MusicDrilldown::LIB_LIST) ||
        (rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::TRACK_ALBUM)) {
      for (char ch : rs.music.selected_category_mode) {
        out_drill = ((out_drill * 31) + static_cast<unsigned char>(ch)) & 0x7F;
      }
    } else {
      out_drill = rs.music.mode_bar_win_start & 0x7F;
    }
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &ms = media_state();
    const auto &prefs = ctx.prefs();
    const auto nav_or_dock_anim = [&]() {
      return rs.nav.menu_scroll_active ||
             any_dock_anim_active(PageId::MUSIC, 0, ctx.now_ms) ||
             any_vert_bounce_active(PageId::MUSIC, ctx.now_ms);
    };
    if (dirty_band().last_page != PageId::MUSIC) {
      last_np_pos_sec_ = 0xFFFFFFFFU;
      last_np_dur_sec_ = -1;
      last_audio_vol_pct_ = -1;
    }
    const bool is_playing_eff =
        is_music_playing_effective(!ms.is_local, ctx.local_media_playing, ms.state, ctx.now_ms);
    if (rs.music.takeover == MusicTakeover::VOLUME) {
      last_np_pos_sec_ = 0xFFFFFFFFU;
      last_np_dur_sec_ = -1;
      if (rs.music.takeover_interacted_ms > 0U &&
          monotonic_elapsed_ms(ctx.now_ms, rs.music.takeover_interacted_ms) >= 4800U) {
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
          last_audio_vol_pct_ < 0) {
        last_audio_vol_pct_ = cur_vol;
        return false;
      }
      if (cur_vol != last_audio_vol_pct_) {
        last_audio_vol_pct_ = cur_vol;
        if (nav_or_dock_anim()) return true;
        int vy0 = 0, vy1 = SCREEN_H - 1;
        music_volume_dirty_band(vy0, vy1);
        mark_dirty_band(vy0, vy1);
      }
      return false;
    }
    last_audio_vol_pct_ = -1;
    if (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE) {
      last_np_pos_sec_ = 0xFFFFFFFFU;
      last_np_dur_sec_ = -1;
      return is_music_lyrics_anim_active(ctx.now_ms, ctx.local_media_playing);
    }
    if (rs.music.view == MusicView::NOW_PLAYING && rs.music.drilldown == MusicDrilldown::NONE) {
      if (rs.music.takeover == MusicTakeover::SCRUB) {
        if (rs.music.takeover_interacted_ms > 0U &&
            monotonic_elapsed_ms(ctx.now_ms, rs.music.takeover_interacted_ms) >= 4800U) {
          return true;
        }
        if (is_playing_eff) {
          const uint32_t cur_pos_sec = ms.interpolated_position_ms(ctx.now_ms) / 1000U;
          if (cur_pos_sec != last_np_pos_sec_) {
            last_np_pos_sec_ = cur_pos_sec;
            const ScrubStackLayout sc = compute_scrub_stack_layout();
            mark_dirty_band(std::max(0, sc.time_y - dp_px(16)),
                            std::min(SCREEN_H - 1, sc.slider.y1 + dp_px(6)));
          }
        }
        return false;
      }
      if (rs.music.takeover != MusicTakeover::NONE) {
        last_np_pos_sec_ = 0xFFFFFFFFU;
        last_np_dur_sec_ = -1;
        return false;
      }
      const std::string_view ov_opt(pref_music_overlay_style_cstr(prefs));
      const bool always_vis = (ov_opt == "always_visible");
      const bool show_controls = always_vis || rs.music.hud_active;
      const bool show_metadata = always_vis || (ov_opt == "art_and_metadata") || rs.music.hud_active;
      if (!show_metadata && !show_controls) {
        last_np_pos_sec_ = 0xFFFFFFFFU;
        last_np_dur_sec_ = -1;
        return false;
      }
      const uint32_t cur_pos_sec = ms.interpolated_position_ms(ctx.now_ms) / 1000U;
      const int cur_dur_sec = (ms.duration > 0.0f && !std::isnan(ms.duration))
                                  ? static_cast<int>(ms.duration + 0.5f)
                                  : 0;
      const int cur_sub = compute_active_subpage_id(rs);
      if (dirty_band().last_page != PageId::MUSIC || dirty_band().last_subpage != cur_sub ||
          last_np_pos_sec_ == 0xFFFFFFFFU) {
        last_np_pos_sec_ = cur_pos_sec;
        last_np_dur_sec_ = cur_dur_sec;
        return false;
      }
      if (cur_pos_sec != last_np_pos_sec_ || cur_dur_sec != last_np_dur_sec_) {
        last_np_pos_sec_ = cur_pos_sec;
        last_np_dur_sec_ = cur_dur_sec;
        if (nav_or_dock_anim()) return true;
        mark_dirty_band(music_metadata_band_y0(), music_metadata_band_y1());
      }
      return false;
    }
    last_np_pos_sec_ = 0xFFFFFFFFU;
    last_np_dur_sec_ = -1;
    return false;
  }
  HitOutcome on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const uint16_t wid = ev.widget_id;

    if (rs.music.takeover == MusicTakeover::VOLUME) {
      rs.music.takeover_interacted_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
      rs.music.hud_timer = ev.now_ms;
      if (wid == WidgetId::MUSIC_VOL_UP_STEP || wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
        gest.pressed_wid = wid;
        gest.arm_repeat(wid);
        touch_detail::arm_remote_dpad_repeat_timeout();
        if (ev.allow(TOUCH_DEBOUNCE_RAPID)) {
          touch_detail::step_music_volume(
              (wid == WidgetId::MUSIC_VOL_UP_STEP) ? 1 : -1, rt, ev.now_ms);
        } else {
          int vy0 = 0, vy1 = SCREEN_H - 1;
          music_volume_dirty_band(vy0, vy1);
          rt.schedule_band_disp(vy0, vy1);
        }
        return HitOutcome::KeepGesture;
      }
      return HitOutcome::Ignored;
    }
    if (rs.music.takeover != MusicTakeover::NONE) {
      rs.music.takeover_interacted_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
    }
    if (rs.music.takeover != MusicTakeover::VOLUME && wid == WidgetId::BACK_BUTTON && ev.allow()) {
      (void)handle_music_back_step(*ev.engine, rs, rt, ev.now_ms);
      return HitOutcome::NoRedraw;
    }
    return HitOutcome::Ignored;
  }
  HitOutcome on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &m = rs.music;
    auto &ms = media_state();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const std::string spk = touch_detail::resolve_music_speaker_entity(rs);
    const bool always_vis = (rt.select_opt(PrefKey::MUSIC_OVERLAY_STYLE) == "always_visible");

    auto return_now_playing_dirty = [&]() -> HitOutcome {
      touch_detail::reset_music_to_now_playing(rs, now_rel, true);
      return HitOutcome::DirtyFull;
    };

    if (m.takeover != MusicTakeover::NONE) {
      m.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
      if (wid == WidgetId::MUSIC_TAKEOVER_BACKDROP ||
          (wid == WidgetId::NONE && ev.allow(TOUCH_DEBOUNCE_DISMISS))) {
        m.takeover = MusicTakeover::NONE;
        m.hud_active = true;
        m.hud_timer = now_rel;
        return HitOutcome::DirtyFull;
      }
      if (m.takeover == MusicTakeover::VOLUME) {
        if (wid == WidgetId::MUSIC_VOL_MUTE_BTN && music_has_mute_cap(ms)) {
          toggle_music_mute(rt, now_rel, /*from_popover=*/true);
          return HitOutcome::NoRedraw;
        }
        if (wid == WidgetId::MUSIC_VOL_UP_STEP || wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
          return HitOutcome::Ignored;
        }
        if (wid == WidgetId::MODE_BAR_SLOT) {
          const int g_slot = std::clamp(static_cast<int>(ev.param), 0, kMusicPeerTabCount - 1);
          m.takeover = MusicTakeover::NONE;
          m.direct_nav = false;
          if (g_slot == kMusicVolumeModeSlot) {
            m.hud_active = true;
            m.hud_timer = now_rel;
          } else {
            const MusicView target = music_view_for_mode_bar_slot(g_slot, layout().dock_slot_count);
            if (target == m.view) {
              m.hud_active = true;
              m.hud_timer = now_rel;
            } else {
              activate_music_peer_tab(target, now_rel, /*immediate_fetch=*/true);
            }
          }
          return HitOutcome::DirtyFull;
        }
        return HitOutcome::Ignored;
      }
      if (m.takeover == MusicTakeover::SCRUB) {
        if (wid == WidgetId::MUSIC_SCRUB_STEP_BACK || wid == WidgetId::MUSIC_SCRUB_STEP_FWD) {
          const float cur_s = static_cast<float>(ms.interpolated_position_ms(now_rel)) * 0.001f;
          float next_s = std::max(0.0f, cur_s + ((wid == WidgetId::MUSIC_SCRUB_STEP_FWD) ? 30.0f : -15.0f));
          if (!std::isnan(ms.duration) && ms.duration > 0.0f) next_s = std::min(ms.duration, next_s);
          m.note_opt_position(ms, next_s, now_rel);
          media_seek_absolute(now_rel);
          return HitOutcome::Schedule;
        }
        if (wid == WidgetId::MUSIC_SHUFFLE_BTN && (ms.media_caps & kMediaCapShuffleSet) != 0U) {
          m.note_opt_shuffle(ms, !ms.shuffle, now_rel);
          latter_core::emit_media_shuffle_toggle(spk);
          return HitOutcome::Schedule;
        }
        if (wid == WidgetId::MUSIC_REPEAT_BTN && (ms.media_caps & kMediaCapRepeatSet) != 0U) {
          m.note_opt_repeat(ms, static_cast<uint8_t>((ms.repeat_mode + 1U) % 3U), now_rel);
          latter_core::emit_media_repeat_cycle(spk);
          return HitOutcome::Schedule;
        }
        if (wid == WidgetId::MUSIC_FAVORITE_BTN) {
          m.note_opt_favorite(ms, !ms.favorite, now_rel);
          latter_core::emit_media_favorite_toggle("", spk);
          m.action_feedback = ms.favorite ? "Saved to Favorites" : "Removed Favorite";
          m.feedback_timer = now_rel;
          return HitOutcome::Schedule;
        }
        return HitOutcome::Ignored;
      }
      if (m.takeover == MusicTakeover::ACTION_SHEET && wid == WidgetId::MUSIC_ACTION_ITEM) {
        const auto act = static_cast<MusicActionCode>(ev.param);
        if (m.action_sheet_is_queue) {
          const std::string qid = m.action_sheet_queue_item_id;
          if (act == kMusicActPlayNow) {
            if (!qid.empty()) {
              audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_rel);
              music_queue_cleared() = false;
              m.action_feedback = "Playing: " + m.action_sheet_name;
              m.feedback_timer = now_rel;
              latter_core::emit_media_queue_play(qid, spk);
            } else if (m.action_sheet_slot >= 0) {
              latter_runtime().music_op(latter_core::MusicRuntimeOp::PlaySlot, m.action_sheet_slot + 1, now_rel);
            }
            return return_now_playing_dirty();
          }
          if (!qid.empty()) {
            if (act == kMusicActPlayNext) {
              latter_core::emit_media_queue_move(qid, "next", spk);
              m.action_feedback = "Moved Next";
            } else if (act == kMusicActMoveUp || act == kMusicActMoveDown) {
              const bool up = (act == kMusicActMoveUp);
              latter_core::emit_media_queue_move(qid, up ? -1 : 1, spk);
              m.action_feedback = up ? "Moved Up" : "Moved Down";
            } else if (act == kMusicActRemoveQueue) {
              latter_core::emit_media_queue_delete(qid, spk);
              m.action_feedback = "Removed from Queue";
            } else {
              return HitOutcome::Ignored;
            }
            m.feedback_timer = now_rel;
            m.takeover = MusicTakeover::NONE;
            m.hud_timer = now_rel;
            touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
            return HitOutcome::DirtyFull;
          }
          return HitOutcome::Ignored;
        }

        const bool is_play_now = (act == kMusicActPlayNow);
        const bool is_shuf = (act == kMusicActPlayShuffled);
        const bool is_next = (act == kMusicActPlayNext);
        const bool is_add = (act == kMusicActAddQueue);
        const bool is_rep = (act == kMusicActReplaceQueue);
        const bool is_rad = (act == kMusicActStartRadio);
        if (is_play_now || is_shuf || is_next || is_add || is_rep || is_rad) {
          const bool is_container = is_music_playable_container_type(m.action_sheet_type);
          const char *enq = is_shuf ? "shuffle"
                                    : (is_next ? "next"
                                               : (is_add ? "add"
                                                         : ((is_rep || (is_play_now && is_container)) ? "replace" : "play")));
          dispatch_music_play_item(m.action_sheet_id, m.action_sheet_type,
                                   m.action_sheet_name, enq, is_rad, rs, now_rel);
          if (is_play_now || is_shuf || is_rep || is_rad) return return_now_playing_dirty();
          m.takeover = MusicTakeover::NONE;
          return HitOutcome::DirtyFull;
        }
      }
      return HitOutcome::Ignored;
    }

    if (m.drilldown == MusicDrilldown::NONE) {
      const HitOutcome wout = touch_detail::handle_mode_bar_window_tap(
          ev, kMusicPeerTabCount, m.mode_bar_win_start, [&]() { m.hud_timer = now_rel; });
      if (wout != HitOutcome::Ignored) return wout;

      if (wid == WidgetId::MODE_BAR_SLOT) {
        const int g_slot = std::clamp(static_cast<int>(ev.param), 0, kMusicPeerTabCount - 1);
        m.direct_nav = false;
        if (g_slot == kMusicVolumeModeSlot) {
          m.takeover = MusicTakeover::VOLUME;
          m.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
          m.hud_active = true;
          m.hud_timer = now_rel;
        } else {
          const MusicView target = music_view_for_mode_bar_slot(g_slot, layout().dock_slot_count);
          if (target == m.view && m.view != MusicView::NOW_PLAYING) {
            cancel_core_timeout(kTimeoutMusicPeerBrowseId);
            m.reset_overlays();
            m.clear_lyrics_auto_state();
            if (m.return_to_lyrics) {
              m.view = MusicView::LYRICS;
              m.return_to_lyrics = false;
              m.hud_active = false;
              m.hud_timer = 0U;
              m.mode_bar_win_start = 0;
              mode_bar_anim().snap(0, -1);
            } else {
              m.view = MusicView::NOW_PLAYING;
              m.hud_active = always_vis;
              m.hud_timer = always_vis ? now_rel : 0U;
              m.mode_bar_win_start = 0;
              mode_bar_anim().snap(0, 0);
            }
          } else if (target == MusicView::NOW_PLAYING && m.view == MusicView::NOW_PLAYING &&
                     !always_vis && m.hud_active) {
            cancel_core_timeout(kTimeoutMusicPeerBrowseId);
            m.hud_active = false;
            m.hud_timer = 0U;
          } else {
            activate_music_peer_tab(target, now_rel, /*immediate_fetch=*/true);
          }
        }
        return HitOutcome::DirtyFull;
      }
    }

    auto handle_transport_tap = [&]() -> HitOutcome {
      if (wid == WidgetId::MUSIC_PLAY_PAUSE) {
        const bool was_playing = is_music_playing_effective(!ms.is_local, rt.local_mp_playing, ms.state, now_rel);
        m.action_feedback = was_playing ? "Paused" : "Playing";
        m.feedback_timer = now_rel;
        m.hud_timer = now_rel;
        latter_runtime().music_op(latter_core::MusicRuntimeOp::ToggleHaMusic, 0, now_rel);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::MUSIC_PREV_BTN || wid == WidgetId::MUSIC_NEXT_BTN) {
        const bool is_next = (wid == WidgetId::MUSIC_NEXT_BTN);
        std::string t_title, t_artist, t_album;
        bool is_speech = false;
        resolve_music_track_strings(rt, t_title, t_artist, t_album, is_speech);
        if (is_speech) media_seek_relative(is_next ? 1 : -1, now_rel);
        else if (is_next) media_next_track(now_rel);
        else media_prev_track(now_rel);
        m.hud_timer = now_rel;
        return HitOutcome::Schedule;
      }
      return HitOutcome::Ignored;
    };

    auto can_dismiss_music_hud = [&]() -> bool {
      return (now_rel - m.hud_timer >= TOUCH_GUARD_DISMISS) &&
             (now_rel - hud_just_woken_ms_ >= TOUCH_GUARD_DISMISS) &&
             ev.allow(TOUCH_DEBOUNCE_DISMISS);
    };

    if (m.view == MusicView::NOW_PLAYING) {
      const bool controls_shown = always_vis || m.hud_active;
      if (!controls_shown && wid != WidgetId::MUSIC_SCRUB_OPEN_BTN) {
        m.hud_active = true;
        m.hud_timer = now_rel;
        hud_just_woken_ms_ = now_rel;
        return HitOutcome::WakeNoDebounce;
      }
      if (wid == WidgetId::MUSIC_SCRUB_OPEN_BTN) {
        m.pos_base = static_cast<float>(ms.interpolated_position_ms(now_rel)) * 0.001f;
        m.pos_sync_time = now_rel;
        m.takeover = MusicTakeover::SCRUB;
        m.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
        m.hud_active = true;
        m.hud_timer = now_rel;
        return HitOutcome::DirtyFull;
      }
      if (controls_shown && wid == WidgetId::MUSIC_SPEAKER_PICKER_BTN) {
        m.direct_nav = false;
        activate_music_peer_tab(MusicView::SPEAKERS, now_rel, /*immediate_fetch=*/true);
        return HitOutcome::DirtyFull;
      }
      if (controls_shown) {
        const HitOutcome tout = handle_transport_tap();
        if (tout != HitOutcome::Ignored) return tout;
      }
      if (wid == WidgetId::NONE && !always_vis && m.hud_active && can_dismiss_music_hud()) {
        m.hud_active = false;
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::Ignored;
    }

    if (m.view == MusicView::LYRICS) {
      if (wid == WidgetId::MUSIC_LYRIC_SYNC_BTN) {
        m.lyrics.manual_override_until_ms = 0U;
        m.lyrics.target_scroll_px = -1;
        if (m.hud_active) m.hud_timer = now_rel;
        return HitOutcome::Schedule;
      }
      if (!m.hud_active) {
        if (wid == WidgetId::MUSIC_LYRICS_HUD_BTN) {
          m.hud_active = true;
          m.hud_timer = now_rel;
          hud_just_woken_ms_ = now_rel;
          m.mode_bar_win_start = 0;
          mode_bar_anim().snap(0, -1);
          return HitOutcome::DirtyFull;
        }
        if (wid == WidgetId::MUSIC_LYRIC_LINE) {
          const int li = static_cast<int>(ev.param);
          if (li >= 0 && static_cast<size_t>(li) < m.lyrics.lines.size() &&
              m.lyrics.lines[static_cast<size_t>(li)].t_ms >= 0) {
            const int32_t t_ms = m.lyrics.lines[static_cast<size_t>(li)].t_ms;
            m.note_opt_position(ms, static_cast<float>(t_ms) * 0.001f, now_rel);
            m.lyrics.manual_override_until_ms = 0U;
            m.lyrics.target_scroll_px = -1;
            audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_rel);
            latter_core::emit_media_seek(static_cast<int>(t_ms / 1000));
            return HitOutcome::Schedule;
          }
          return HitOutcome::NoRedraw;
        }
        return HitOutcome::Ignored;
      }

      const HitOutcome tout = handle_transport_tap();
      if (tout != HitOutcome::Ignored) return tout;
      if (can_dismiss_music_hud()) {
        m.hud_active = false;
        m.hud_timer = 0U;
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::Ignored;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::NONE) {
      if (wid != WidgetId::LIST_ROW) return HitOutcome::Ignored;
      const int idx = static_cast<int>(ev.param);
      if (idx < 0 || idx > 3) return HitOutcome::Ignored;
      m.direct_nav = false;
      static constexpr MusicDrilldown kTrackDrills[3] = {
          MusicDrilldown::TRACK_QUEUE, MusicDrilldown::TRACK_ALBUM, MusicDrilldown::TRACK_INFO};
      if (idx < 3) enter_music_drilldown(MusicView::TRACK, kTrackDrills[idx], now_rel);
      else activate_music_peer_tab(MusicView::LYRICS, now_rel, /*immediate_fetch=*/true);
      return HitOutcome::DirtyFull;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_INFO) {
      return HitOutcome::Ignored;
    }

    int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
    auto step_browse_chevron = [&](bool wrap) -> HitOutcome {
      m.hud_timer = now_rel;
      if (b_tot > 1) {
        const int step_d = (wid == WidgetId::CHEVRON_UP) ? -1 : 1;
        const int next_pg = wrap ? step_wrap_1based(b_page, step_d, b_tot)
                                 : std::clamp(b_page + step_d, 1, b_tot);
        if (next_pg != b_page) {
          b_page = next_pg;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          return HitOutcome::Schedule;
        }
      }
      return HitOutcome::NoRedraw;
    };

    if (m.view == MusicView::SPEAKERS) {
      if (m.drilldown == MusicDrilldown::SPEAKER_ACTIONS && !m.target_speaker_id.empty()) {
        if (wid == WidgetId::MUSIC_SPK_CONTROL_BTN || wid == WidgetId::MUSIC_SPK_TRANSFER_BTN) {
          latter_runtime().music_op(
              latter_core::MusicRuntimeOp::SpeakerActivate,
              (wid == WidgetId::MUSIC_SPK_TRANSFER_BTN) ? 1 : 0, now_rel);
          return return_now_playing_dirty();
        }
        if (wid == WidgetId::MUSIC_SPK_GROUP_BTN) {
          latter_runtime().music_op(
              m.target_speaker_grouped ? latter_core::MusicRuntimeOp::SpeakerUnjoin
                                       : latter_core::MusicRuntimeOp::SpeakerJoin,
              0, now_rel);
          return return_now_playing_dirty();
        }
        return HitOutcome::Ignored;
      }
      if (wid == WidgetId::PAGER_CHEVRON) {
        const int dir = (ev.part == WidgetPart::Increment || ev.param > 0) ? 1 : -1;
        const int next_pg = std::clamp(b_page + dir, 1, b_tot);
        m.hud_timer = now_rel;
        if (next_pg != b_page) {
          b_page = next_pg;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          return HitOutcome::DirtyFull;
        }
        return HitOutcome::NoRedraw;
      }
      if (wid == WidgetId::CONTROL_TILE && now_rel >= music_scroll_tap_lockout_until_ms()) {
        const int spk_cap = std::min(kMaxListSlots, control_tile_grid_per_page());
        const int si = std::clamp(static_cast<int>(ev.param), 0, spk_cap - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.name.empty() && !sl.id.empty() && sl.type != "text") {
          m.target_speaker_id = sl.id;
          m.target_speaker_name = sl.name;
          m.target_speaker_grouped = (sl.type == "speaker_grouped");
          m.target_speaker_can_group = (sl.type != "speaker_nogroup");
          m.drilldown = MusicDrilldown::SPEAKER_ACTIONS;
          return HitOutcome::DirtyFull;
        }
      }
      return HitOutcome::Ignored;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_QUEUE) {
      if (wid == WidgetId::MUSIC_SHUFFLE_BTN && (ms.media_caps & kMediaCapShuffleSet) != 0U) {
        m.note_opt_shuffle(ms, !ms.shuffle, now_rel);
        m.hud_timer = now_rel;
        latter_core::emit_media_shuffle_toggle(spk);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::MUSIC_REPEAT_BTN && (ms.media_caps & kMediaCapRepeatSet) != 0U) {
        m.note_opt_repeat(ms, static_cast<uint8_t>((ms.repeat_mode + 1U) % 3U), now_rel);
        m.hud_timer = now_rel;
        latter_core::emit_media_repeat_cycle(spk);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::MUSIC_QUEUE_CLEAR) {
        latter_runtime().music_op(latter_core::MusicRuntimeOp::ClearHaQueue, 0, now_rel);
        touch_detail::reset_music_loading_slots(rs, "Queue Cleared");
        rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
        music_queue_cleared() = true;
        m.hud_timer = now_rel;
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) {
        return step_browse_chevron(false);
      }
      if (wid == WidgetId::LIST_ROW && now_rel >= music_scroll_tap_lockout_until_ms()) {
        const int q_cap = std::clamp(layout().queue_list_rows, 3, kMaxListSlots);
        const int si = std::clamp(static_cast<int>(ev.param), 0, q_cap - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.queue_item_id.empty()) {
          audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_rel);
          music_queue_cleared() = false;
          m.action_feedback = "Playing: " + sl.name;
          m.feedback_timer = now_rel;
          latter_core::emit_media_queue_play(sl.queue_item_id, spk);
          return return_now_playing_dirty();
        }
        if (!sl.id.empty() && sl.type != "text") {
          latter_runtime().music_op(latter_core::MusicRuntimeOp::PlaySlot, si + 1, now_rel);
          return return_now_playing_dirty();
        }
      }
      return HitOutcome::Ignored;
    }

    if (m.view == MusicView::LIBRARY ||
        (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_ALBUM)) {
      const bool on_cat_root = (m.view == MusicView::LIBRARY) && (m.drilldown == MusicDrilldown::NONE);
      if (on_cat_root && wid == WidgetId::PAGER_CHEVRON) {
        m.hud_timer = now_rel;
        const int cat_per_pg = control_tile_grid_per_page();
        const int cat_max_pg = std::max(1, (8 + cat_per_pg - 1) / cat_per_pg);
        const int dir = (ev.part == WidgetPart::Increment || ev.param > 0) ? 1 : -1;
        m.category_page = std::clamp(m.category_page + dir, 1, cat_max_pg);
        return HitOutcome::DirtyFull;
      }
      if (!on_cat_root && (wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN)) {
        const bool wrap_l = (m.drilldown == MusicDrilldown::LIB_LIST) &&
                            (m.selected_category_mode == "artist" || m.selected_category_mode == "album");
        return step_browse_chevron(wrap_l);
      }
      if (on_cat_root && wid == WidgetId::CONTROL_TILE && now_rel >= music_scroll_tap_lockout_until_ms()) {
        static constexpr const char *kModes[8] = {
            "favorites", "recently_played", "playlist", "artist",
            "album", "podcast", "radio", "audiobook"};
        static constexpr const char *kTitles[8] = {
            "FAVORITES", "RECENTLY PLAYED", "PLAYLISTS", "ARTISTS",
            "ALBUMS", "PODCASTS", "RADIO", "AUDIOBOOKS"};
        const int idx = static_cast<int>(ev.param);
        if (idx >= 0 && idx < 8) {
          m.drilldown_parent_mode.clear();
          m.selected_category_mode = kModes[idx];
          m.selected_category_title = kTitles[idx];
          if (idx == 3) m.drilldown_artist_page = 1;
          if (idx == 4) m.drilldown_album_page = 1;
          m.drilldown = MusicDrilldown::LIB_LIST;
          touch_detail::reset_music_loading_slots(rs, "Loading...");
          b_page = 1;
          rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          return HitOutcome::DirtyFull;
        }
        return HitOutcome::Ignored;
      }
      if (!on_cat_root && wid == WidgetId::LIST_ROW && now_rel >= music_scroll_tap_lockout_until_ms()) {
        const int si = std::clamp(static_cast<int>(ev.param), 0, kMaxListSlots - 1);
        const auto &sl = rs.music_slots()[si];
        if (sl.id.empty() || sl.type == "text") return HitOutcome::Ignored;
        const std::string mtype = resolve_browse_item_media_type(rs, sl);
        if (ev.part == WidgetPart::Medallion) {
          dispatch_music_play_item(sl.id, mtype, sl.name, "replace", false, rs, now_rel);
          return return_now_playing_dirty();
        }
        auto enter_lib_sub = [&](const char *next_mode, const char *loading_msg) -> HitOutcome {
          m.drilldown_parent_mode = m.selected_category_mode;
          m.drilldown = MusicDrilldown::LIB_LIST;
          m.selected_category_mode = next_mode;
          m.selected_category_title = sl.name;
          touch_detail::reset_music_loading_slots(rs, loading_msg);
          b_page = 1;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          return HitOutcome::DirtyFull;
        };
        if (m.selected_category_mode == "podcast" || mtype == "podcast") {
          m.drilldown_album_id = sl.id;
          m.drilldown_album_page = b_page;
          return enter_lib_sub("podcast_episodes", "Loading episodes...");
        }
        if (m.selected_category_mode == "artist" || mtype == "artist") {
          m.drilldown_artist_name = sl.name;
          m.drilldown_artist_page = b_page;
          return enter_lib_sub("artist_albums", "Loading albums...");
        }
        if (m.selected_category_mode == "album" || m.selected_category_mode == "artist_albums" ||
            m.selected_category_mode == "playlist" || mtype == "album" || mtype == "playlist") {
          m.drilldown_album_id = sl.id;
          m.drilldown_album_page = b_page;
          return enter_lib_sub("album_tracks", "Loading tracks...");
        }
        dispatch_music_play_item(sl.id, mtype, sl.name, "replace", false, rs, now_rel);
        return return_now_playing_dirty();
      }
    }
    return HitOutcome::Ignored;
  }
  bool on_long_press(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    if (ev.widget_id == WidgetId::MODE_BAR_SLOT &&
        static_cast<int>(ev.param) == kMusicVolumeModeSlot) {
      if (music_has_mute_cap(media_state())) {
        if (ev.allow()) {
          toggle_music_mute(rt, ev.now_ms, rs.music.takeover == MusicTakeover::VOLUME);
          return true;
        }
      }
      rt.schedule_disp();
      return true;
    }
    if (ev.widget_id == WidgetId::LIST_ROW) {
      if (open_music_row_action_sheet(ev.param, rs, ev.now_ms)) {
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
    }
    return false;
  }

 private:
  mutable uint32_t last_np_pos_sec_{0xFFFFFFFFU};
  mutable int last_np_dur_sec_{-1};
  mutable int last_audio_vol_pct_{-1};
  uint32_t hud_just_woken_ms_{0U};
};

}  // namespace

IApp &music_app_module() noexcept {
  static MusicAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
