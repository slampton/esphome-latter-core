#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_touch_engine.h"
#include "touch_dispatch_internal.h"
#include "audio_router.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace latter_ui {
using namespace latter_core;

namespace {

inline constexpr bool is_speech_media_type(std::string_view mt) noexcept {
  return mt == "podcast" || mt == "podcast_episode" || mt == "audiobook";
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
  const auto &rs = runtime_state();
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

  out.speaker_entity = !ms.active_speaker.empty() ? ms.active_speaker : rs.music.active_speaker_entity;
  if (!ms.speaker_name.empty()) {
    out.speaker_name = ms.speaker_name;
  } else if (!rs.music.active_speaker_name.empty()) {
    out.speaker_name = rs.music.active_speaker_name;
  } else if (ms.is_local && ctx.friendly_name != nullptr && ctx.friendly_name[0] != '\0') {
    out.speaker_name = ctx.friendly_name;
  } else {
    out.speaker_name = "This Device";
  }

  const std::string_view mt = !ms.media_type.empty()
                                  ? std::string_view(ms.media_type)
                                  : std::string_view(rs.music.active_playback_media_type);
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

struct MusicModeBarIconCtx {
  bool wide{false};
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
  MusicModeBarIconCtx ic{slots >= 5, music_has_mute_cap(ms) && ms.muted};
  ui::mode_bar(it, ctx.cx, kMusicPeerTabCount, active_global, m.mode_bar_win_start,
               ctx.theme_primary, ctx.col_white, draw_music_mode_icon, &ic,
               lp_mask, ctx.now_ms);
}

inline void render_music_transport_row(Rgb565Surface &it, const UiFrameContext &ctx,
                                       const ResolvedTrackStrings &trk,
                                       int prev_cx, int play_cx, int next_cx,
                                       int transport_cy, int side_r, int play_r) {
  render_glass_circle(it, prev_cx, transport_cy, side_r,
                      ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                      GlassVariant::Clear, ctx.col_white);
  render_glass_circle(it, play_cx, transport_cy, play_r,
                      trk.is_playing ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                      trk.is_playing ? ctx.theme_primary : ctx.col_white,
                      GlassVariant::Clear, ctx.col_white);
  render_glass_circle(it, next_cx, transport_cy, side_r,
                      ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                      GlassVariant::Clear, ctx.col_white);

  const int side_ic_sz = std::max(18, (side_r * 11) / 10);
  const int hero_ic_sz = std::max(22, (play_r * 12) / 10);
  render_mdi_icon(it, trk.is_speech ? "mdi:rewind-10" : "mdi:skip-previous",
                  prev_cx, transport_cy, side_ic_sz, ctx.col_white, true);
  render_mdi_icon(it, trk.is_playing ? "mdi:pause" : "mdi:play",
                  play_cx, transport_cy, hero_ic_sz, ctx.col_white, true);
  render_mdi_icon(it, trk.is_speech ? "mdi:fast-forward-30" : "mdi:skip-next",
                  next_cx, transport_cy, side_ic_sz, ctx.col_white, true);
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


void render_music_lyrics_view(Rgb565Surface &it, const UiFrameContext &ctx,
                              bool draw_mode_bar = true, bool force_hud = false) {
  auto &rs = runtime_state();
  auto &lyr = rs.music.lyrics;
  const auto &ms = media_state();
  const auto &ly = layout();
  const ResolvedTrackStrings trk = resolve_track_strings(ctx);
  const bool show_hud = force_hud || rs.music.hud_active;
  const int lyrics_dim = show_hud ? kArtDimLyricsHud : kArtDimLyrics;

  if (ctx.music_fullscreen_art_opt == "none") {
    ui::render_non_art_backdrop(it, ctx, lyrics_dim);
  } else {
    render_lyrics_art_backdrop(it, select_music_art(ctx), ctx.cx, ctx.theme_primary, ctx.col_bg, lyrics_dim);
  }

  const std::string cur_key = build_music_track_key(trk.title, trk.artist);
  static uint32_t s_last_auto_lyrics_ms = 0U;
  if (!cur_key.empty() && lyr.track_key != cur_key) {
    if (trk.is_speech) {
      lyr.track_key = cur_key;
      lyr.loading = false;
      lyr.lines.clear();
      lyr.active_line_idx = -1;
      lyr.scroll_px = 0;
      lyr.target_scroll_px = 0;
      lyr.scroll_anim_start_ms = 0U;
      lyr.manual_override_until_ms = 0U;
    } else if (!lyr.loading &&
               (s_last_auto_lyrics_ms == 0U || (ctx.now_ms - s_last_auto_lyrics_ms) > 1500U)) {
      s_last_auto_lyrics_ms = (ctx.now_ms == 0U) ? 1U : ctx.now_ms;
      lyr.track_key = cur_key;
      lyr.loading = true;
      lyr.lines.clear();
      lyr.active_line_idx = -1;
      lyr.scroll_px = 0;
      lyr.target_scroll_px = 0;
      lyr.scroll_anim_start_ms = 0U;
      lyr.manual_override_until_ms = 0U;
      request_music_lyrics_refresh(cur_key, trk.speaker_entity, ctx.now_ms);
    }
  }

  const MusicLyricsTransportGeom tg = compute_music_lyrics_transport_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int min_hit = mm_to_px(7.0f);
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
    const int right_edge = ctx.cx + span_w / 2;
    const int sync_x0 = right_edge - sync_vis_w;
    ui::action_pill(it, sync_x0, sync_vis_w, sync_cy, sync_vis_h,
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
      render_music_transport_row(it, ctx, trk, tg.prev_cx, tg.play_cx, tg.next_cx,
                                 tg.transport_cy, tg.side_r, tg.play_r);
      register_music_lyrics_transport_hits(frame_hits(), tg);
      if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
    } else {
      render_glass_circle(it, tg.menu_cx, tg.menu_cy, tg.menu_vis_r,
                          ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                          GlassVariant::Clear, ctx.col_white);
      const int menu_ic_sz = std::max(18, (tg.menu_vis_r * 11) / 10);
      render_mdi_icon(it, "mdi:menu", tg.menu_cx, tg.menu_cy, menu_ic_sz, ctx.col_white, true);
      register_music_lyrics_menu_btn_hit(frame_hits(), tg);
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

  const int hud_vp_top = std::max(ly.hdr_y + dp_px(24), LATTER_ROUND_DISPLAY ? dp_px(28) : dp_px(20));
  const int base_vp_top = LATTER_ROUND_DISPLAY ? dp_px(28) : dp_px(20);
  const int anchor_screen_y = std::clamp((SCREEN_H * 38) / 100, vp_top + 28, vp_bot - 28);
  const int wrap_anchor_y = std::clamp((SCREEN_H * 38) / 100, hud_vp_top + 28, tg.vp_bot - 28);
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
  if (!key_match ||
      wc->rev != lyr.rev ||
      wc->line_count != n_lines ||
      wc->wrap_w != wrap_w ||
      wc->active_font != active_font.handle ||
      wc->body_font != body_font.handle ||
      wc->active_h != active_font.height ||
      wc->body_h != body_font.height) {
    if (key_len > 0U) {
      std::memcpy(wc->track_key, cur_key.data(), key_len);
    }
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
      ent.body_cnt = static_cast<uint8_t>(
          std::max(1, ui::wrap_text_lines(txt, wrap_w, body_font, tmp_sub, 4)));
      for (int s = 0; s < static_cast<int>(ent.body_cnt); ++s) {
        ent.body_sub[s] = append_lyric_slice(*wc, tmp_sub[s]);
      }
      if (!same_fonts) {
        ent.act_cnt = static_cast<uint8_t>(
            std::max(1, ui::wrap_text_lines(txt, wrap_w, active_font, tmp_sub, 4)));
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
  const int anchor_in_vp = anchor_screen_y - vp_top;
  const int max_scroll = std::max(0, total_doc_h - vp_h / 2);
  step_music_lyrics_auto_scroll(lyr, pos_ms, ctx.now_ms, anchor_in_vp, doc_cy, n_lines, max_scroll);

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
      if (show_hud) {
        alpha_q8 = (alpha_q8 * 176) >> 8;
      }
      const int row_span = std::min(ly.max_content_w(), safe_span(draw_cy, 20));
      const LyricSlice sl = sub[s];
      const char *raw_ptr = (sl.off + sl.len < LyricWrapCache::kTextPoolCap)
                                ? (wc->text_pool + sl.off)
                                : "";
      char slice_buf[static_cast<size_t>(kLimitLyricsLineMaxBytes) + 1U];
      const size_t copy_n = std::min<size_t>(sl.len, sizeof(slice_buf) - 1U);
      if (copy_n > 0U) {
        std::memcpy(slice_buf, raw_ptr, copy_n);
      }
      slice_buf[copy_n] = '\0';
      if (row_span >= wrap_w) {
        draw_lyrics_alpha_print(it, ctx.cx, draw_cy, f, fg_c, TextAlign::CENTER,
                                slice_buf, alpha_q8);
      } else {
        const std::string clamped_line = fit_text_to_width_font(slice_buf, row_span, f);
        draw_lyrics_alpha_print(it, ctx.cx, draw_cy, f, fg_c, TextAlign::CENTER,
                                clamped_line.c_str(), alpha_q8);
      }
    }

    if (!show_hud && lyr.synced && lyr.lines[static_cast<size_t>(i)].t_ms >= 0 && hit_slot < kMaxMusicLyricHitSlots) {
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
                                static_cast<uint16_t>(WidgetId::MUSIC_LYRIC_LINE_BASE + hit_slot),
                                kHitTap, static_cast<int16_t>(i));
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

  if (ctx.music_fullscreen_art_opt == "none") {
    ui::render_non_art_backdrop(it, ctx, kArtDimLyrics);
  } else {
    render_lyrics_art_backdrop(it, select_music_art(ctx), ctx.cx, ctx.theme_primary, ctx.col_bg);
  }

  const MusicInfoGeom g = compute_music_info_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  render_page_header(it, ctx.cx, "TRACK INFO", ctx.font_small);
  const int vp_top = g.vp_top;
  const int vp_bot = ly.back_y - dp_px(24);

  const int wrap_w = std::max(120, std::min({ly.max_content_w(), safe_span(ctx.cy, 24), safe_span(vp_top + 24, 24)}));

  std::string body;
  body += "Track: " + (trk.title.empty() ? std::string(kUnknownGlyph) : trk.title) + "\n";
  body += "Artist: " + (trk.artist.empty() ? std::string(kUnknownGlyph) : trk.artist) + "\n";
  body += "Album: " + (trk.album.empty() ? std::string(kUnknownGlyph) : trk.album) + "\n";
  body += "Speaker: " + trk.speaker_name;
  if (!ms.media_type.empty()) {
    body += " (" + ms.media_type + ")";
  }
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
                               : ((i <= 2) ? ctx.col_silver
                                           : mix_color_q8(ctx.col_white, ctx.col_slate, 72));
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



int compute_two_line_half_gap(UiFontView font, int card_h) {
  int fw = 0, fxo = 0, fb = 0, fh = 0;
  if (font != nullptr) font->measure("Ag", &fw, &fxo, &fb, &fh);
  const int line_h = (fh > 0) ? fh : 18;
  const int desired = std::max(dp_px(11), (line_h / 2) + 2);
  const int max_safe = std::max(desired, (card_h - line_h) / 2 - 2);
  return std::min(desired, std::max(line_h / 2 + 1, max_safe));
}

void render_slot_list_row(Rgb565Surface &it, const UiFrameContext &ctx,
                          int row_idx, int visible_rows, int content_top, int content_bot,
                          const char *primary_txt, const char *badge_txt,
                          bool is_highlighted, bool has_leading_play,
                          bool enable_long_press, bool register_hits) {
  MusicListRowGeom g = compute_music_list_row_geom(
      row_idx, visible_rows, content_top, content_bot, has_leading_play,
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI);
  const int bounce_y = edge_bounce().offset_px(PageId::MUSIC, GestureAxisLock::Vertical,
                                               ctx.now_ms, LATTER_PANEL_PPI);
  g.card_y0 += bounce_y;
  g.cy_row += bounce_y;

  const char *safe_primary = (primary_txt != nullptr) ? primary_txt : "";

  if (!register_hits) {
    const std::string fit_p = fit_text_to_width_font(std::string(safe_primary), std::max(40, g.card_w - dp_px(24)), ctx.font_small);
    ui::shadow_print(it, g.card_x0 + g.card_w / 2, g.cy_row, ctx.font_small, ctx.col_slate,
                     TextAlign::CENTER, fit_p.c_str());
    return;
  }

  const UiColor bg = is_highlighted ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off();
  const UiColor brd = is_highlighted ? ctx.theme_primary : ui::chrome_card_brd_off();
  const UiColor fg = is_highlighted ? ctx.theme_primary : ctx.col_white;
  render_card_box(it, g.card_x0, g.card_y0, g.card_w, g.card_h,
                  bg, brd, kRadiusCardPx(), GlassVariant::Clear, fg);

  int text_x0 = g.card_x0 + dp_px(14);
  if (g.play_vis_w > 0) {
    const int play_cx = g.card_x0 + g.play_vis_w / 2;
    render_mdi_icon(it, "mdi:play", play_cx, g.cy_row,
                    std::clamp(dp_px(18), 15, g.card_h - 14), ctx.theme_primary, true);
    fast_vline(it, g.card_x0 + g.play_vis_w, g.card_y0 + 8, std::max(8, g.card_h - 16), kChromeCardBorder);
    text_x0 = g.card_x0 + g.play_vis_w + dp_px(12);
  }

  int badge_reserve_w = 0;
  const bool has_badge = (badge_txt != nullptr && badge_txt[0] != '\0');
  if (has_badge) {
    int bw = 0, xo = 0, b = 0, bh = 0;
    if (ctx.font_small != nullptr) ctx.font_small->measure(badge_txt, &bw, &xo, &b, &bh);
    badge_reserve_w = std::max(bw, dp_px(28)) + dp_px(16);
    const int bx = g.card_x0 + g.card_w - dp_px(12);
    ui::shadow_print(it, bx, g.cy_row, ctx.font_small,
                     is_highlighted ? ctx.theme_primary : ctx.col_slate,
                     TextAlign::CENTER_RIGHT, badge_txt);
  }

  const int text_right = g.card_x0 + g.card_w - dp_px(12) - badge_reserve_w;
  const int text_max_w = std::max(40, text_right - text_x0);

  if (g.card_h < dp_px(56)) {
    const std::string fit_p = fit_text_to_width_font(std::string(safe_primary), text_max_w, ctx.font_small);
    ui::shadow_print(it, text_x0, g.cy_row, ctx.font_small, fg,
                     TextAlign::CENTER_LEFT, fit_p.c_str());
  } else {
    const std::string clean_primary = sanitize_utf8_for_font(std::string(safe_primary), ctx.font_small);
    int sw = 0, xo = 0, b = 0, sh = 0;
    if (ctx.font_small != nullptr && !clean_primary.empty()) {
      ctx.font_small->measure(clean_primary.c_str(), &sw, &xo, &b, &sh);
    }
    if (sw <= text_max_w) {
      ui::shadow_print(it, text_x0, g.cy_row, ctx.font_small, fg,
                       TextAlign::CENTER_LEFT, clean_primary.c_str());
    } else {
      std::string two_lines[2];
      const int lc = ui::wrap_text_lines(clean_primary, text_max_w, ctx.font_small, two_lines, 2);
      if (lc <= 1) {
        ui::shadow_print(it, text_x0, g.cy_row, ctx.font_small, fg,
                         TextAlign::CENTER_LEFT, two_lines[0].c_str());
      } else {
        const int off_y = compute_two_line_half_gap(ctx.font_small, g.card_h);
        ui::shadow_print(it, text_x0, g.cy_row - off_y, ctx.font_small, fg,
                         TextAlign::CENTER_LEFT, two_lines[0].c_str());
        ui::shadow_print(it, text_x0, g.cy_row + off_y, ctx.font_small,
                         mix_color_q8(fg, ctx.col_slate, 56),
                         TextAlign::CENTER_LEFT, two_lines[1].c_str());
      }
    }
  }

  register_music_list_row_hits(frame_hits(), g, row_idx, enable_long_press);
}


void render_music_action_sheet_takeover(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &m = runtime_state().music;
  const auto &ly = layout();

  static constexpr uint16_t kContainerWids[5] = {
      WidgetId::MUSIC_ACTION_PLAY_NOW,
      WidgetId::MUSIC_ACTION_PLAY_SHUFFLED,
      WidgetId::MUSIC_ACTION_PLAY_NEXT,
      WidgetId::MUSIC_ACTION_ADD_QUEUE,
      WidgetId::MUSIC_ACTION_START_RADIO,
  };
  static constexpr const char *kContainerLabels[5] = {
      "Play Now", "Play Shuffled", "Play Next", "Add to Queue", "Start Radio"};
  static constexpr const char *kContainerIcons[5] = {
      "mdi:play", "mdi:shuffle-variant", "mdi:playlist-play", "mdi:playlist-plus", "mdi:radio-tower"};

  static constexpr uint16_t kLibWids[5] = {
      WidgetId::MUSIC_ACTION_PLAY_NOW,
      WidgetId::MUSIC_ACTION_PLAY_NEXT,
      WidgetId::MUSIC_ACTION_ADD_QUEUE,
      WidgetId::MUSIC_ACTION_REPLACE_QUEUE,
      WidgetId::MUSIC_ACTION_START_RADIO,
  };
  static constexpr const char *kLibLabels[5] = {
      "Play Now", "Play Next", "Add to Queue", "Replace Queue", "Start Radio"};
  static constexpr const char *kLibIcons[5] = {
      "mdi:play", "mdi:playlist-play", "mdi:playlist-plus", "mdi:playlist-edit", "mdi:radio-tower"};

  static constexpr uint16_t kQueueWids[5] = {
      WidgetId::MUSIC_ACTION_PLAY_NOW,
      WidgetId::MUSIC_ACTION_PLAY_NEXT,
      WidgetId::MUSIC_ACTION_MOVE_UP,
      WidgetId::MUSIC_ACTION_MOVE_DOWN,
      WidgetId::MUSIC_ACTION_REMOVE_QUEUE,
  };
  static constexpr const char *kQueueLabels[5] = {
      "Play Now", "Play Next", "Move Up", "Move Down", "Remove"};
  static constexpr const char *kQueueIcons[5] = {
      "mdi:play", "mdi:skip-next-circle", "mdi:arrow-up", "mdi:arrow-down", "mdi:playlist-remove"};

  const bool is_q = m.action_sheet_is_queue;
  const bool is_shuffleable =
      !is_q && (m.action_sheet_type == "playlist" || m.action_sheet_type == "artist" ||
                m.action_sheet_type == "album");
  const uint16_t *wids = is_q ? kQueueWids : (is_shuffleable ? kContainerWids : kLibWids);
  const char *const *labels = is_q ? kQueueLabels : (is_shuffleable ? kContainerLabels : kLibLabels);
  const char *const *icons = is_q ? kQueueIcons : (is_shuffleable ? kContainerIcons : kLibIcons);

  const MusicActionSheetGeom g = compute_music_action_sheet_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI, 5);
  register_music_action_sheet_hits(frame_hits(), g, wids);

  const std::string hdr_raw = m.action_sheet_name.empty()
                                  ? std::string(is_q ? "Queue Item" : "Enqueue Options")
                                  : m.action_sheet_name;
  const std::string fit_hdr = fit_text_to_width_font(hdr_raw, g.hdr_max_w, ctx.font_small);
  ui::shadow_print(it, g.cx, g.hdr_title_y, ctx.font_small,
                   ctx.col_white, TextAlign::CENTER, fit_hdr.c_str(), true);

  for (int i = 0; i < g.item_count; ++i) {
    const bool is_danger = (wids[i] == WidgetId::MUSIC_ACTION_REMOVE_QUEUE);
    const bool is_primary = (i == 0);
    const UiColor bg = is_danger ? ui::chrome_danger_bg()
                                 : (is_primary ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off());
    const UiColor brd = is_danger ? ctx.col_red
                                  : (is_primary ? ctx.theme_primary : ui::chrome_card_brd_off());
    const int eh = std::clamp(g.item_vis_h, 28, g.item_h[i]);
    const int row_cy = g.item_y0[i] + g.item_h[i] / 2;
    const int row_cx = g.item_x0[i] + g.item_w[i] / 2;
    render_card_box(it, g.item_x0[i], row_cy - eh / 2, g.item_w[i], eh,
                    bg, brd, kRadiusCardPx(), GlassVariant::Clear, ctx.col_white);
    const int icon_px = std::min(ui::inline_icon_px(kAutoFonts.small), std::max(14, eh - dp_px(10)));
    const int icon_gap = dp_px(6);
    const int max_txt_w = std::max(24, g.item_w[i] - icon_px - dp_px(20));
    const std::string fit_l = fit_text_to_width_font(std::string(labels[i]), max_txt_w, ctx.font_small);
    int tw = 0, xo = 0, b = 0, th = 0;
    if (ctx.font_small != nullptr) ctx.font_small->measure(fit_l.c_str(), &tw, &xo, &b, &th);
    const int tot_w = icon_px + icon_gap + tw;
    const int start_x = row_cx - tot_w / 2;
    render_mdi_icon(it, icons[i], start_x + icon_px / 2, row_cy, icon_px, ctx.col_white, true);
    ui::shadow_print(it, start_x + icon_px + icon_gap, row_cy, ctx.font_small, ctx.col_white,
                     TextAlign::CENTER_LEFT, fit_l.c_str());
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
  const int top_cy = y0 + row_h / 2;
  const int bot_cy = y0 + 3 * (row_h + row_gap) + row_h / 2;
  const int row_w = ui::compute_uniform_stack_w(top_cy, bot_cy, row_h, ly.list_card_w, 14);
  for (int i = 0; i < 4; ++i) {
    ui::list_row(it, ctx.cx, y0 + i * (row_h + row_gap) + row_h / 2, row_w, row_h,
                 labels[i], nullptr,
                 ui::chrome_card_bg_off(), ui::chrome_card_brd_off(),
                 ctx.col_white, ctx.col_slate, ctx.font_small,
                 static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + i),
                 kHitTap, static_cast<int16_t>(i),
                 icons[i], ">", ctx.col_slate);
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
  const int min_hit = mm_to_px(7.0f);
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
        const int ym = ly.slot5_y(i);
        ui::list_row(it, ctx.cx, ym, ly.list_card_w, ly.slot5_h, labels[i], nullptr,
                     (i == 0) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                     (i == 0) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                     ctx.col_white, ctx.col_slate, ctx.font_small,
                     wids[i], kHitTap, 0, icons[i]);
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
      t.primary_wid = is_text ? WidgetId::NONE
                              : static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + r);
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
    const int min_strip_w = 3 * min_hit + 2 * gap;
    const int strip_w = std::min(std::max(ly.list_card_w, min_strip_w),
                                 std::min(ly.max_content_w(), std::max(160, strip_span)));
    const int pw = (strip_w - 2 * gap) / 3;
    const int sx0 = ctx.cx - strip_w / 2;

    const bool can_shuf = (ms.media_caps & kMediaCapShuffleSet) != 0U;
    const bool can_rep = (ms.media_caps & kMediaCapRepeatSet) != 0U;
    const bool shuf_on = ms.shuffle;
    const bool rep_on = (ms.repeat_mode != static_cast<uint8_t>(MusicRepeatMode::OFF));
    const bool compact_q = (pw < 118);
    char rep_txt[20];
    if (compact_q) {
      std::snprintf(rep_txt, sizeof(rep_txt), "%s", music_repeat_mode_label(ms.repeat_mode));
    } else {
      std::snprintf(rep_txt, sizeof(rep_txt), "Rep: %s", music_repeat_mode_label(ms.repeat_mode));
    }

    const int q_hit_h = std::max(strip_h, std::min(min_hit, ly.slot5_h));
    ui::action_pill(it, sx0, pw, strip_cy, strip_h,
                    (can_shuf && shuf_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                    (can_shuf && shuf_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    compact_q ? (shuf_on ? "On" : "Shuf") : (shuf_on ? "Shuf On" : "Shuffle"),
                    !can_shuf ? ctx.col_gray : ctx.col_white,
                    ctx.font_small,
                    can_shuf ? WidgetId::MUSIC_SHUFFLE_BTN : WidgetId::NONE,
                    can_shuf ? (kHitTap) : 0, 0, q_hit_h);
    ui::action_pill(it, sx0 + pw + gap, pw, strip_cy, strip_h,
                    (can_rep && rep_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                    (can_rep && rep_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    rep_txt,
                    !can_rep ? ctx.col_gray : ctx.col_white,
                    ctx.font_small,
                    can_rep ? WidgetId::MUSIC_REPEAT_BTN : WidgetId::NONE,
                    can_rep ? (kHitTap) : 0, 0, q_hit_h);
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
      const bool actionable = !slots[r].id.empty() || !slots[r].queue_item_id.empty();
      render_slot_list_row(it, ctx, r, vis_rows, content_top, full_list_bot_limit,
                           slots[r].name.c_str(), is_now ? "NOW" : "",
                           is_now, /*has_leading_play=*/false, actionable, actionable);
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
      t.subtitle = nullptr;
      t.active = false;
      t.medallion_lit = false;
      t.is_two_zone = false;
      t.show_chevron = true;
      t.accent_c = ctx.theme_primary;
      t.title_c = ctx.col_white;
      t.subtitle_c = ctx.col_slate;
      t.mdi_icon = kCatIcons[cat_idx];
      t.primary_wid = static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + local_i);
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
  const int content_bot = full_list_bot_limit;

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
    const bool is_drilldown_only_podcast = (slots[r].type == "podcast");
    render_slot_list_row(it, ctx, r, vis_rows, content_top, content_bot,
                         slots[r].name.c_str(), is_drilldown_only_podcast ? ">" : "",
                         slots[r].active || slots[r].is_current,
                         has_leading_play, actionable, actionable);
    ++drawn;
  }
  if (drawn == 0) {
    render_empty_state(it, ctx.cx, (content_top + content_bot) / 2, "No items available",
                       ctx.font_small, ctx.col_slate);
  }

  render_vertical_page_pips(it, pg > 1, pg < tot, ctx.col_bg, ctx.theme_primary);
  render_back_button(it, ctx.cx, ctx.font_small, ly.back_y);
}



void render_scrub_takeover(Rgb565Surface &it, const UiFrameContext &ctx,
                           const ResolvedTrackStrings &trk, float live_pos_sec, float dur_sec) {
  const auto &ms = media_state();
  const bool can_shuf = (ms.media_caps & kMediaCapShuffleSet) != 0U;
  const bool can_rep = (ms.media_caps & kMediaCapRepeatSet) != 0U;
  const MusicScrubGeom g = compute_music_scrub_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI);
  register_music_scrub_hits(frame_hits(), g, can_shuf, can_rep);

  const std::string title_lbl = trk.title.empty() ? std::string("Track Scrubber") : trk.title;
  const std::string fit_t = fit_text_to_width_font(title_lbl, g.hdr_max_w, ctx.font_small);
  ui::shadow_print(it, g.cx, g.hdr_title_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER, fit_t.c_str(), true);

  char el_buf[16], du_buf[16], time_lbl[40];
  format_mmss((live_pos_sec >= 0.0f) ? static_cast<int>(live_pos_sec) : 0, el_buf, sizeof(el_buf));
  format_mmss((dur_sec > 0.5f) ? static_cast<int>(dur_sec + 0.5f) : -1, du_buf, sizeof(du_buf));
  std::snprintf(time_lbl, sizeof(time_lbl), "%s  /  %s", el_buf, du_buf);
  ui::shadow_print(it, g.cx, g.hdr_time_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER, time_lbl, true);

  const int track_h = std::max(8, dp_px(8));
  const int sl_cy = g.slider_y0 + g.slider_h / 2;
  const float prog = (dur_sec > 0.5f) ? std::clamp(live_pos_sec / dur_sec, 0.0f, 1.0f) : 0.0f;
  fill_round_rect_aa(it, g.slider_x0, sl_cy - track_h / 2, g.slider_w, track_h,
                     static_cast<float>(track_h / 2), kChromeTrack, kChromeTrack);
  const int fill_w = static_cast<int>(std::lround(prog * static_cast<float>(g.slider_w)));
  if (fill_w > 2) {
    fill_round_rect_aa(it, g.slider_x0, sl_cy - track_h / 2, fill_w, track_h,
                       static_cast<float>(track_h / 2), ctx.theme_primary);
  }
  const int thumb_r = std::clamp(dp_px(11), 9, 16);
  const int thumb_cx = std::clamp(g.slider_x0 + fill_w, g.slider_x0 + thumb_r, g.slider_x0 + g.slider_w - thumb_r);
  ui::draw_aa_disc(it, static_cast<float>(thumb_cx), static_cast<float>(sl_cy),
                   static_cast<float>(thumb_r + 2), kChromeShadow, 155);
  ui::draw_aa_disc(it, static_cast<float>(thumb_cx), static_cast<float>(sl_cy),
                   static_cast<float>(thumb_r), ctx.col_white, 255);
  ui::draw_aa_disc(it, static_cast<float>(thumb_cx), static_cast<float>(sl_cy),
                   static_cast<float>(std::max(3, thumb_r - 4)), ctx.theme_primary, 255);

  const int step_cy = g.step_y0 + g.step_h / 2;
  const int step_eh = std::clamp(g.step_vis_h, 26, g.step_h);
  ui::action_pill(it, g.step_back_x0, g.step_btn_w, step_cy, step_eh,
                  ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                  "-15s", ctx.col_white, ctx.font_small, WidgetId::NONE, 0, 0, -1, "mdi:rewind-15");
  ui::action_pill(it, g.step_fwd_x0, g.step_btn_w, step_cy, step_eh,
                  ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                  "+30s", ctx.col_white, ctx.font_small, WidgetId::NONE, 0, 0, -1, "mdi:fast-forward-30");

  const bool shuf_on = ms.shuffle;
  const bool rep_on = (ms.repeat_mode != static_cast<uint8_t>(MusicRepeatMode::OFF));
  const bool fav_on = ms.favorite;
  const char *rep_lbl = music_repeat_mode_label(ms.repeat_mode);
  const char *rep_icon =
      (ms.repeat_mode == static_cast<uint8_t>(MusicRepeatMode::ONE)) ? "mdi:repeat-once" : "mdi:repeat";

  const bool compact_pills = (g.mode_btn_w < 132);
  const int mode_cy = g.mode_y0 + g.mode_h / 2;
  const int mode_eh = std::clamp(g.mode_vis_h, 26, g.mode_h);
  ui::action_pill(it, g.shuf_x0, g.mode_btn_w, mode_cy, mode_eh,
                  (can_shuf && shuf_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                  (can_shuf && shuf_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                  compact_pills ? (shuf_on ? "On" : "Shuf") : "Shuffle",
                  !can_shuf ? ctx.col_gray : ctx.col_white,
                  ctx.font_small, WidgetId::NONE, 0, 0, -1, "mdi:shuffle-variant");
  ui::action_pill(it, g.rep_x0, g.mode_btn_w, mode_cy, mode_eh,
                  (can_rep && rep_on) ? ctx.theme_primary : ui::chrome_card_brd_off(),
                  (can_rep && rep_on) ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                  rep_lbl,
                  !can_rep ? ctx.col_gray : ctx.col_white,
                  ctx.font_small, WidgetId::NONE, 0, 0, -1, rep_icon);
  ui::action_pill(it, g.fav_x0, g.mode_btn_w, mode_cy, mode_eh,
                  fav_on ? ctx.theme_primary : ui::chrome_card_brd_off(),
                  fav_on ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                  (g.mode_btn_w < 112) ? "Like" : (fav_on ? "Saved" : "Like"),
                  ctx.col_white, ctx.font_small,
                  WidgetId::NONE, 0, 0, -1, fav_on ? "mdi:heart" : "mdi:heart-outline");
}

void render_now_playing_view(Rgb565Surface &it, const UiFrameContext &ctx,
                             bool draw_mode_bar = true, bool force_hud = false) {
  auto &rs = runtime_state();
  const auto &ms = media_state();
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

  const MusicNowPlayingGeom g = compute_music_now_playing_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  if (show_metadata) {
    const int title_span = safe_span(g.title_y, 20);
    const std::string raw_title = !trk.title.empty()
                                      ? trk.title
                                      : (trk.speaker_entity.empty() ? std::string("Select Speaker")
                                                                    : std::string("Ready to Play"));
    const std::string fit_title = fit_text_to_width_font(raw_title, title_span, ctx.font_small);
    ui::shadow_print(it, ctx.cx, g.title_y, ctx.font_small, ctx.col_white,
                     TextAlign::CENTER, fit_title.c_str());

    std::string sub_line;
    if (!trk.artist.empty() && !trk.album.empty()) {
      sub_line = trk.artist + " • " + trk.album;
    } else if (!trk.artist.empty()) {
      sub_line = trk.artist;
    } else if (!trk.album.empty()) {
      sub_line = trk.album;
    } else {
      sub_line = kUnknownGlyph;
    }
    const int sub_span = safe_span(g.sub_y, 20);
    const std::string fit_sub = fit_text_to_width_font(sub_line, sub_span, ctx.font_small);
    const UiColor sub_col = (!trk.title.empty() && trk.is_playing) ? ctx.col_silver : ctx.col_slate;
    ui::shadow_print(it, ctx.cx, g.sub_y, ctx.font_small, sub_col,
                     TextAlign::CENTER, fit_sub.c_str());

    const float prog = (dur_sec > 0.5f) ? std::clamp(live_pos_sec / dur_sec, 0.0f, 1.0f) : 0.0f;
    const float cap_r = static_cast<float>(g.prog_h) * 0.5f;
    fill_round_rect_aa(it, g.prog_x0, g.prog_y, g.prog_w, g.prog_h, cap_r,
                       kChromeBarTrack, kChromeTrack);
    const int fill_w = static_cast<int>(std::lround(prog * static_cast<float>(g.prog_w)));
    if (fill_w > 1) {
      fill_round_rect_aa(it, g.prog_x0, g.prog_y, fill_w, g.prog_h, cap_r,
                         ctx.theme_primary);
    }
    if (dur_sec > 0.5f) {
      const float dot_r = std::max(3.2f, static_cast<float>(g.prog_h) * 0.95f);
      const float dot_x = static_cast<float>(std::clamp(g.prog_x0 + fill_w, g.prog_x0 + 2, g.prog_x0 + g.prog_w - 2));
      ui::draw_aa_disc(it, dot_x, static_cast<float>(g.prog_y) + cap_r, dot_r, ctx.col_white, 245);
    }

    char el_buf[16], du_buf[16];
    format_mmss((!trk.title.empty() || live_pos_sec > 0.5f) ? static_cast<int>(live_pos_sec) : 0,
                el_buf, sizeof(el_buf));
    format_mmss((dur_sec > 0.5f) ? static_cast<int>(dur_sec + 0.5f) : -1, du_buf, sizeof(du_buf));
    ui::shadow_print(it, g.prog_x0, g.time_y, ctx.font_small, ctx.col_slate,
                     TextAlign::CENTER_LEFT, el_buf);
    ui::shadow_print(it, g.prog_x0 + g.prog_w, g.time_y, ctx.font_small, ctx.col_slate,
                     TextAlign::CENTER_RIGHT, du_buf);

    // Subtle status indicators centered between elapsed and duration when Shuffle/Repeat/Favorite are active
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
    if (st_cnt > 0 && g.prog_w >= dp_px(160)) {
      const int st_sz = std::clamp(dp_px(13), 12, 20);
      const int st_sp = st_sz + dp_px(6);
      const int st_x0 = ctx.cx - ((st_cnt - 1) * st_sp) / 2;
      for (int si = 0; si < st_cnt; ++si) {
        render_mdi_icon(it, st_icons[si], st_x0 + si * st_sp, g.time_y, st_sz, st_cols[si], true);
      }
    }
  }

  if (show_controls) {
    render_music_transport_row(it, ctx, trk, g.prev_cx, g.play_cx, g.next_cx,
                               g.transport_cy, g.side_r, g.play_r);

    const bool show_toast = is_feedback_active(ctx.now_ms, rs.music.feedback_timer,
                                               kMusicFeedbackDurationMs, rs.music.action_feedback);
    const int cap_span = safe_span(g.spk_caption_y, 24);
    if (show_toast) {
      const std::string fit_fb = fit_text_to_width_font(rs.music.action_feedback, cap_span, ctx.font_small);
      ui::shadow_print(it, ctx.cx, g.spk_caption_y, ctx.font_small, ctx.col_gold,
                       TextAlign::CENTER, fit_fb.c_str());
    } else {
      ui::context_switcher_row(it, ctx.cx, g.spk_caption_y, cap_span,
                               ms.is_local ? "mdi:speaker" : "mdi:speaker-wireless",
                               trk.speaker_name, ctx.font_small, kAutoFonts.small,
                               ctx.col_silver, ctx.col_slate, "mdi:speaker");
    }

    register_music_now_playing_hits(frame_hits(), g, show_metadata, show_controls,
                                    rs.music.takeover, !show_toast);
    if (draw_mode_bar) render_music_stadium_mode_bar(it, ctx);
    return;
  }

  register_music_now_playing_hits(frame_hits(), g, show_metadata, false, rs.music.takeover, false);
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
        gest.start_page == PageId::MUSIC && gest.start_context == cur_ctx) {
      if (gest.pressed_wid == WidgetId::MUSIC_VOL_UP_STEP ||
          gest.pressed_wid == WidgetId::MUSIC_VOL_DOWN_STEP ||
          gest.pressed_wid == WidgetId::MUSIC_VOL_MUTE_BTN) {
        pressed_wid = gest.pressed_wid;
      }
    }
    ui::VolumePopoverViewSpec vspec{};
    vspec.vol_pct = std::clamp(ms.is_local ? ctx.spk_vol_pct : rs.music.remote_vol_pct, 0, 100);
    vspec.half_step = !ms.is_local && ((ms.media_caps & kMediaCapVolumeHalfStep) != 0U);
    vspec.vol_half_pct = ms.is_local
                             ? (vspec.vol_pct * 2)
                             : std::clamp(rs.music.remote_vol_half_pct, 0, 200);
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
      if (m.drilldown == MusicDrilldown::NONE) {
        render_music_track_root_view(it, ctx);
      } else if (m.drilldown == MusicDrilldown::TRACK_INFO) {
        render_music_info_view(it, ctx);
      } else {
        render_music_browse_views(it, ctx);
      }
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

void resolve_music_track_strings(const DeviceRuntimeState &rs, const UiTouchRuntime &rt,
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
  const std::string_view mt = !ms.media_type.empty()
                                  ? std::string_view(ms.media_type)
                                  : std::string_view(rs.music.active_playback_media_type);
  out_speech = is_speech_media_type(mt);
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

std::string resolve_music_speaker_entity(const DeviceRuntimeState &rs) {
  const auto &ms = media_state();
  if (!ms.active_speaker.empty()) return ms.active_speaker;
  if (!rs.music.active_speaker_entity.empty()) return rs.music.active_speaker_entity;
  return ms.local_speaker;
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
      mode_s, page, search_sv, rs.music.active_speaker_entity,
      media_state().last_speaker, alb_sort, art_sort, pod_sort, psize, now_ms);
}

void step_music_volume(int dir, const UiTouchRuntime &rt,
                       uint32_t now_ms, bool from_render_frame) {
  auto &rs = runtime_state();
  auto &m = rs.music;
  auto &ms = media_state();
  m.takeover_interacted_ms = (now_ms == 0U) ? 1U : now_ms;
  m.hud_timer = now_ms;
  const bool was_muted = ms.muted;
  bool unmuted = false;
  if (was_muted && dir > 0) {
    m.note_opt_muted(ms, false, now_ms);
    unmuted = true;
  }
  const float new_vol = latter_core::media_step_volume(dir, rt.local_mp_volume, now_ms);
  int sync_pct = -1;
  if (new_vol >= 0.0f) {
    rt.local_mp_volume = new_vol;
    sync_pct = std::clamp(static_cast<int>(std::lround(new_vol * 100.0f)), 0, 100);
  }
  if (sync_pct >= 0) {
    latter_runtime().step_music_local_volume_pct(sync_pct);
  }
  if (unmuted) {
    mark_dirty_full();
    if (!from_render_frame) rt.schedule_disp();
  } else {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    music_volume_dirty_band(vy0, vy1);
    if (from_render_frame) {
      mark_dirty_band(vy0, vy1);
    } else {
      rt.schedule_band_disp(vy0, vy1);
    }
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
  touch_detail::resolve_music_track_strings(rs, rt, t_title, t_artist, t_album, is_speech);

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
  if (target == MusicView::NOW_PLAYING || target == MusicView::LYRICS) {
    m.return_to_lyrics = false;
  } else {
    m.return_to_lyrics = from_lyrics || prev_ret;
  }
  m.hud_active = (target != MusicView::LYRICS);
  m.hud_timer = m.hud_active ? now_ms : 0U;
  rs.nav.menu_scroll_active = false;
  m.view = target;
  m.sync_carousel_for_view(layout().dock_slot_count);

  std::string t_title, t_artist, t_album;
  bool is_speech = false;
  touch_detail::resolve_music_track_strings(rs, rt, t_title, t_artist, t_album, is_speech);

  switch (target) {
    case MusicView::NOW_PLAYING:
      break;
    case MusicView::LYRICS: {
      mode_bar_anim().snap(0, -1);
      auto &lyr = m.lyrics;
      lyr.manual_override_until_ms = 0U;
      const std::string key = build_music_track_key(t_title, t_artist);
      if (!key.empty() && lyr.track_key != key) {
        if (is_speech) {
          lyr.track_key = key;
          lyr.loading = false;
          lyr.lines.clear();
          lyr.active_line_idx = -1;
          lyr.scroll_px = 0;
          lyr.target_scroll_px = 0;
          lyr.scroll_anim_start_ms = 0U;
        } else {
          lyr.track_key = key;
          lyr.loading = true;
          lyr.lines.clear();
          lyr.active_line_idx = -1;
          lyr.scroll_px = 0;
          lyr.target_scroll_px = 0;
          lyr.scroll_anim_start_ms = 0U;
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
  if (m.active_speaker_entity.empty()) {
    m.active_speaker_entity = !ms.active_speaker.empty() ? ms.active_speaker : ms.local_speaker;
    ms.is_local = !ms.local_speaker.empty() && (m.active_speaker_entity == ms.local_speaker);
  }
  const std::string spk = touch_detail::resolve_music_speaker_entity(rs);
  const bool immediate =
      (enqueue == "play" || enqueue == "replace" || enqueue == "shuffle" || radio_mode);
  if (immediate) {
    audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_ms);
    music_queue_cleared() = false;
    if (media_type == "podcast" || media_type == "podcast_episode") {
      m.active_playback_media_type = "podcast";
    } else if (media_type == "audiobook") {
      m.active_playback_media_type = "audiobook";
    } else {
      m.active_playback_media_type = "music";
    }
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
  if (m.takeover != MusicTakeover::NONE) {
    m.takeover = MusicTakeover::NONE;
    m.hud_active = true;
    m.hud_timer = now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.view == MusicView::LYRICS && m.drilldown == MusicDrilldown::NONE && m.hud_active) {
    m.hud_active = false;
    m.hud_timer = 0U;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.drilldown == MusicDrilldown::SPEAKER_ACTIONS) {
    m.drilldown = MusicDrilldown::NONE;
    m.target_speaker_id.clear();
    m.target_speaker_name.clear();
    m.target_speaker_grouped = false;
    m.target_speaker_can_group = true;
    m.hud_active = true;
    m.hud_timer = now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.view == MusicView::SPEAKERS && m.drilldown == MusicDrilldown::NONE) {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    if (m.direct_nav) {
      m.direct_nav = false;
      touch_detail::reset_music_to_now_playing(rs, now_ms, true);
      if (eng.return_from_shortcut_origin(now_ms)) return true;
    } else {
      m.view = MusicView::NOW_PLAYING;
      m.sync_carousel_for_view(layout().dock_slot_count);
      m.hud_active = true;
      m.hud_timer = now_ms;
    }
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.drilldown == MusicDrilldown::TRACK_QUEUE ||
      m.drilldown == MusicDrilldown::TRACK_ALBUM ||
      m.drilldown == MusicDrilldown::TRACK_INFO) {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    if (m.direct_nav) {
      m.direct_nav = false;
      touch_detail::reset_music_to_now_playing(rs, now_ms, true);
      if (eng.return_from_shortcut_origin(now_ms)) return true;
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    m.drilldown = MusicDrilldown::NONE;
    m.target_speaker_id.clear();
    m.target_speaker_name.clear();
    m.target_speaker_grouped = false;
    m.target_speaker_can_group = true;
    m.selected_category_mode = "track_menu";
    m.selected_category_title = "TRACK";
    m.hud_active = true;
    m.hud_timer = now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.drilldown == MusicDrilldown::LIB_LIST) {
    int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    if (m.selected_category_mode == "album_tracks" || m.selected_category_mode == "podcast_episodes") {
      m.selected_category_mode = m.drilldown_parent_mode.empty() ? "album" : m.drilldown_parent_mode;
      if (m.selected_category_mode == "podcast") m.selected_category_title = "PODCASTS";
      else if (m.selected_category_mode == "playlist") m.selected_category_title = "PLAYLISTS";
      else if (m.selected_category_mode == "favorites") m.selected_category_title = "FAVORITES";
      else if (m.selected_category_mode == "recently_played") m.selected_category_title = "RECENTLY PLAYED";
      else if (m.selected_category_mode == "artist_albums") m.selected_category_title = m.drilldown_artist_name;
      else m.selected_category_title = "ALBUMS";
      b_page = std::max(1, m.drilldown_album_page);
      touch_detail::reset_music_loading_slots(rs, "Loading...");
      touch_detail::fetch_music_browse_for_current_view(rs, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return true;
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
      b_page = std::max(1, m.drilldown_artist_page);
      touch_detail::reset_music_loading_slots(rs, "Loading...");
      touch_detail::fetch_music_browse_for_current_view(rs, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    if (m.direct_nav) {
      m.direct_nav = false;
      touch_detail::reset_music_to_now_playing(rs, now_ms, true);
      if (eng.return_from_shortcut_origin(now_ms)) return true;
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    m.drilldown = MusicDrilldown::NONE;
    m.selected_category_mode = "categories";
    m.selected_category_title = "LIBRARY";
    m.drilldown_artist_page = 1;
    m.drilldown_album_page = 1;
    m.hud_active = true;
    m.hud_timer = now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  if (m.direct_nav) {
    m.direct_nav = false;
    touch_detail::reset_music_to_now_playing(rs, now_ms, true);
    if (eng.return_from_shortcut_origin(now_ms)) return true;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  return false;
}

class MusicAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::MUSIC; }
  const char *route() const noexcept override { return "app:music"; }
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
    touch_detail::snap_mode_bar_entry(0, 0);
    const auto &prefs = persisted_prefs();
    if (prefs.music_default_tab_enum() == MusicDefaultTab::Library) {
      activate_music_peer_tab(MusicView::LIBRARY, now_ms, /*immediate_fetch=*/true);
      touch_detail::snap_mode_bar_entry(
          rs.music.mode_bar_win_start,
          mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
    } else if (prefs.music_default_tab_enum() == MusicDefaultTab::Queue) {
      enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_QUEUE, now_ms);
      touch_detail::snap_mode_bar_entry(
          rs.music.mode_bar_win_start,
          mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
    }
    const auto &ms = media_state();
    if (rt.select_opt(PrefKey::ALBUM_ART_STYLE) != "none" &&
        (!ms.is_local || rt.album_art_w == 0) && ms.art_url != rs.music.loaded_art_url) {
      latter_runtime().fetch_remote_art_debounced();
    }
  }
  void on_exit(uint32_t) noexcept override {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    runtime_state().music.clear_lyrics_auto_state();
  }
  void evict_psram() noexcept override {
    art_canvas_drop_all();
  }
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
    if (!mode_bar_anim().is_animating()) {
      h.add_i32(rs.music.mode_bar_win_start + 1);
    }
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
    h.add_str(rs.music.active_speaker_name);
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
    const bool shows_action_fb =
        (rs.music.view == MusicView::NOW_PLAYING) &&
        (rs.music.drilldown == MusicDrilldown::NONE) &&
        (rs.music.takeover == MusicTakeover::NONE);
    if (shows_action_fb &&
        is_feedback_active(ctx.now_ms, rs.music.feedback_timer, kMusicFeedbackDurationMs, rs.music.action_feedback)) {
      h.add_str(rs.music.action_feedback);
    }
    if (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE) {
      const auto &lyr = rs.music.lyrics;
      h.add_u32(lyr.rev);
      h.add_u32(lyr.loading ? 1U : 0U);
      h.add_u32(lyr.synced ? 2U : 0U);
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
    auto step_music_slots = [&](bool wrap, bool touch_hud) {
      music_scroll_tap_lockout_until_ms() = ev.now_ms + 160U;
      int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
      const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
      bool changed = false;
      const int next_pg = touch_detail::step_v_pager_swipe(
          b_page, 1, b_tot, ev.v_dir, wrap, PageId::MUSIC, ev.now_ms, changed);
      if (touch_hud) rs.music.hud_timer = ev.now_ms;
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
        if (rs.music.view == MusicView::LIBRARY && ev.start_y < ly.mode_bar_zone_top()) {
          music_scroll_tap_lockout_until_ms() = ev.now_ms + 160U;
          const int per_pg = control_tile_grid_per_page();
          const int max_pg = std::max(1, (8 + per_pg - 1) / per_pg);
          bool changed = false;
          rs.music.category_page = touch_detail::step_h_pager_swipe(
              std::clamp(rs.music.category_page, 1, max_pg), 1, max_pg,
              ev.h_dir, false, PageId::MUSIC, ev.now_ms, changed);
          rs.music.hud_timer = ev.now_ms;
          if (changed) mark_dirty_full();
          ev.rt->schedule_disp();
          return true;
        }
        if (rs.music.view == MusicView::SPEAKERS && ev.start_y < ly.back_y - dp_px(20)) {
          music_scroll_tap_lockout_until_ms() = ev.now_ms + 160U;
          int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
          const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
          bool changed = false;
          const int next_pg = touch_detail::step_h_pager_swipe(
              b_page, 1, b_tot, ev.h_dir, false, PageId::MUSIC, ev.now_ms, changed);
          rs.music.hud_timer = ev.now_ms;
          if (changed) {
            b_page = next_pg;
            last_music_page_req_ms() = ev.now_ms;
            touch_detail::fetch_music_browse_for_current_view(rs, ev.now_ms);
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
      return step_music_slots(false, false);
    }
    if (rs.music.drilldown == MusicDrilldown::LIB_LIST &&
        ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      return step_music_slots(
          rs.music.selected_category_mode == "artist" || rs.music.selected_category_mode == "album", false);
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = ((static_cast<int>(rs.music.view) & 0x07) << 5) |
              ((static_cast<int>(rs.music.drilldown) & 0x07) << 2) |
              (static_cast<int>(rs.music.takeover) & 0x03);
    out_drill = 0;
    if ((rs.music.view == MusicView::LIBRARY &&
         rs.music.drilldown == MusicDrilldown::LIB_LIST) ||
        (rs.music.view == MusicView::TRACK &&
         rs.music.drilldown == MusicDrilldown::TRACK_ALBUM)) {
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
        const bool dock_or_scroll =
            rs.nav.menu_scroll_active ||
            any_dock_anim_active(PageId::MUSIC, 0, ctx.now_ms) ||
            any_vert_bounce_active(PageId::MUSIC, ctx.now_ms);
        if (dock_or_scroll) return true;
        mark_dirty_band(music_metadata_band_y0(), music_metadata_band_y1());
      }
      return false;
    }
    last_np_pos_sec_ = 0xFFFFFFFFU;
    last_np_dur_sec_ = -1;
    return false;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const uint16_t wid = ev.widget_id;
    const uint32_t tkey = make_tap_target_key(PageId::MUSIC, wid, ev.param);

    auto arm_music_lp_if_needed = [&]() {
      if (ev.hit != nullptr && (ev.hit->flags & kHitLongPress) != 0U) {
        gest.arm_long_press(wid, ev.param);
        schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
          touch_engine().tick(touch_detail::now_or_hal_ms(last_user_touch_ms()));
        });
        if (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
          rt.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
        }
      }
    };

    if (rs.music.takeover == MusicTakeover::VOLUME) {
      rs.music.takeover_interacted_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
      rs.music.hud_timer = ev.now_ms;
      if (wid == WidgetId::MUSIC_VOL_UP_STEP || wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
        gest.pressed_wid = wid;
        gest.arm_repeat(wid);
        touch_detail::arm_remote_dpad_repeat_timeout();
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          touch_detail::step_music_volume(
              (wid == WidgetId::MUSIC_VOL_UP_STEP) ? 1 : -1, rt, ev.now_ms);
        } else {
          int vy0 = 0, vy1 = SCREEN_H - 1;
          music_volume_dirty_band(vy0, vy1);
          rt.schedule_band_disp(vy0, vy1);
        }
        return true;
      }
      arm_music_lp_if_needed();
      return true;
    }
    if (rs.music.takeover != MusicTakeover::NONE) {
      rs.music.takeover_interacted_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        (void)handle_music_back_step(*ev.engine, rs, rt, ev.now_ms);
      }
      return true;
    }
    if (wid == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        (void)handle_music_back_step(*ev.engine, rs, rt, ev.now_ms);
      }
      return true;
    }
    arm_music_lp_if_needed();
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &m = rs.music;
    auto &ms = media_state();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const std::string spk = touch_detail::resolve_music_speaker_entity(rs);
    const bool always_vis = (rt.select_opt(PrefKey::MUSIC_OVERLAY_STYLE) == "always_visible");
    const uint32_t tkey = make_tap_target_key(PageId::MUSIC, wid, ev.param);

    auto return_now_playing_dirty = [&]() {
      touch_detail::reset_music_to_now_playing(rs, now_rel, true);
      mark_dirty_full();
      rt.schedule_disp();
    };

    if (m.takeover != MusicTakeover::NONE) {
      m.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
      if (wid == WidgetId::MUSIC_TAKEOVER_BACKDROP &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        m.takeover = MusicTakeover::NONE;
        m.hud_active = true;
        m.hud_timer = now_rel;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (m.takeover == MusicTakeover::VOLUME) {
        if (wid == WidgetId::MUSIC_VOL_MUTE_BTN && music_has_mute_cap(ms) &&
            touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          toggle_music_mute(rt, now_rel, /*from_popover=*/true);
        } else if (wid == WidgetId::MUSIC_VOL_UP_STEP || wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
          // Handled at 0 ms in on_touch_down() + 320/140 ms press-and-hold repeat.
        } else if (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
                   touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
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
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (m.takeover == MusicTakeover::SCRUB) {
        if ((wid == WidgetId::MUSIC_SCRUB_STEP_BACK || wid == WidgetId::MUSIC_SCRUB_STEP_FWD) &&
            touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
          const float cur_s = static_cast<float>(ms.interpolated_position_ms(now_rel)) * 0.001f;
          const float delta_s = (wid == WidgetId::MUSIC_SCRUB_STEP_FWD) ? 30.0f : -15.0f;
          float next_s = std::max(0.0f, cur_s + delta_s);
          if (!std::isnan(ms.duration) && ms.duration > 0.0f) {
            next_s = std::min(ms.duration, next_s);
          }
          m.note_opt_position(ms, next_s, now_rel);
          media_seek_absolute(now_rel);
          rt.schedule_disp();
        } else if (wid == WidgetId::MUSIC_SHUFFLE_BTN &&
                   (ms.media_caps & kMediaCapShuffleSet) != 0U &&
                   touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          m.note_opt_shuffle(ms, !ms.shuffle, now_rel);
          latter_core::emit_media_shuffle_toggle(spk);
          rt.schedule_disp();
        } else if (wid == WidgetId::MUSIC_REPEAT_BTN &&
                   (ms.media_caps & kMediaCapRepeatSet) != 0U &&
                   touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          m.note_opt_repeat(ms, static_cast<uint8_t>((ms.repeat_mode + 1U) % 3U), now_rel);
          latter_core::emit_media_repeat_cycle(spk);
          rt.schedule_disp();
        } else if (wid == WidgetId::MUSIC_FAVORITE_BTN &&
                   touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          m.note_opt_favorite(ms, !ms.favorite, now_rel);
          latter_core::emit_media_favorite_toggle("", spk);
          m.action_feedback = ms.favorite ? "Saved to Favorites" : "Removed Favorite";
          m.feedback_timer = now_rel;
          rt.schedule_disp();
        }
      } else if (m.takeover == MusicTakeover::ACTION_SHEET &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (m.action_sheet_is_queue) {
          const std::string qid = m.action_sheet_queue_item_id;
          if (wid == WidgetId::MUSIC_ACTION_PLAY_NOW) {
            if (!qid.empty()) {
              audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_rel);
              music_queue_cleared() = false;
              m.action_feedback = "Playing: " + m.action_sheet_name;
              m.feedback_timer = now_rel;
              latter_core::emit_media_queue_play(qid, spk);
            } else if (m.action_sheet_slot >= 0) {
              latter_runtime().play_music_slot(m.action_sheet_slot + 1, now_rel);
            }
            return_now_playing_dirty();
          } else if ((wid == WidgetId::MUSIC_ACTION_PLAY_NEXT ||
                      wid == WidgetId::MUSIC_ACTION_MOVE_UP ||
                      wid == WidgetId::MUSIC_ACTION_MOVE_DOWN ||
                      wid == WidgetId::MUSIC_ACTION_REMOVE_QUEUE) && !qid.empty()) {
            if (wid == WidgetId::MUSIC_ACTION_PLAY_NEXT) {
              latter_core::emit_media_queue_move(qid, "next", spk);
              m.action_feedback = "Moved Next";
            } else if (wid == WidgetId::MUSIC_ACTION_MOVE_UP) {
              latter_core::emit_media_queue_move(qid, -1, spk);
              m.action_feedback = "Moved Up";
            } else if (wid == WidgetId::MUSIC_ACTION_MOVE_DOWN) {
              latter_core::emit_media_queue_move(qid, 1, spk);
              m.action_feedback = "Moved Down";
            } else {
              latter_core::emit_media_queue_delete(qid, spk);
              m.action_feedback = "Removed from Queue";
            }
            m.feedback_timer = now_rel;
            m.takeover = MusicTakeover::NONE;
            m.hud_timer = now_rel;
            touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
            mark_dirty_full();
            rt.schedule_disp();
          }
        } else {
          const bool is_play_now = (wid == WidgetId::MUSIC_ACTION_PLAY_NOW);
          const bool is_shuf = (wid == WidgetId::MUSIC_ACTION_PLAY_SHUFFLED);
          const bool is_next = (wid == WidgetId::MUSIC_ACTION_PLAY_NEXT);
          const bool is_add = (wid == WidgetId::MUSIC_ACTION_ADD_QUEUE);
          const bool is_rep = (wid == WidgetId::MUSIC_ACTION_REPLACE_QUEUE);
          const bool is_rad = (wid == WidgetId::MUSIC_ACTION_START_RADIO);
          if (is_play_now || is_shuf || is_next || is_add || is_rep || is_rad) {
            const bool is_container =
                (m.action_sheet_type == "playlist" || m.action_sheet_type == "artist" ||
                 m.action_sheet_type == "album");
            const char *enq = is_shuf ? "shuffle"
                                      : (is_next ? "next"
                                                 : (is_add ? "add"
                                                           : ((is_rep || (is_play_now && is_container)) ? "replace" : "play")));
            dispatch_music_play_item(m.action_sheet_id, m.action_sheet_type,
                                     m.action_sheet_name, enq, is_rad, rs, now_rel);
            if (is_play_now || is_shuf || is_rep || is_rad) {
              return_now_playing_dirty();
            } else {
              m.takeover = MusicTakeover::NONE;
              mark_dirty_full();
              rt.schedule_disp();
            }
          }
        }
      }
      return true;
    }

    if (m.drilldown == MusicDrilldown::NONE &&
        touch_detail::handle_mode_bar_window_tap(
            wid, ev.hit, now_rel, PageId::MUSIC, kMusicPeerTabCount,
            m.mode_bar_win_start, rt,
            [&]() { m.hud_timer = now_rel; })) {
      return true;
    }
    if (m.drilldown == MusicDrilldown::NONE &&
        wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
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
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }

    auto handle_transport_tap = [&]() -> bool {
      if (wid == WidgetId::MUSIC_PLAY_PAUSE) {
        if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          const bool was_playing = is_music_playing_effective(!ms.is_local, rt.local_mp_playing, ms.state, now_rel);
          m.action_feedback = was_playing ? "Paused" : "Playing";
          m.feedback_timer = now_rel;
          m.hud_timer = now_rel;
          latter_runtime().toggle_ha_music(now_rel);
          rt.schedule_disp();
        }
        return true;
      }
      if (wid == WidgetId::MUSIC_PREV_BTN || wid == WidgetId::MUSIC_NEXT_BTN) {
        if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
          const bool is_next = (wid == WidgetId::MUSIC_NEXT_BTN);
          std::string t_title, t_artist, t_album;
          bool is_speech = false;
          touch_detail::resolve_music_track_strings(rs, rt, t_title, t_artist, t_album, is_speech);
          if (is_speech) media_seek_relative(is_next ? 1 : -1, now_rel);
          else if (is_next) media_next_track(now_rel);
          else media_prev_track(now_rel);
          m.hud_timer = now_rel;
          rt.schedule_disp();
        }
        return true;
      }
      return false;
    };

    if (m.view == MusicView::NOW_PLAYING) {
      const bool controls_shown = always_vis || m.hud_active;
      if (!controls_shown && wid != WidgetId::MUSIC_SCRUB_OPEN_BTN) {
        m.hud_active = true;
        m.hud_timer = now_rel;
        hud_just_woken_ms_ = now_rel;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::MUSIC_SCRUB_OPEN_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        m.pos_base = static_cast<float>(ms.interpolated_position_ms(now_rel)) * 0.001f;
        m.pos_sync_time = now_rel;
        m.takeover = MusicTakeover::SCRUB;
        m.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
        m.hud_active = true;
        m.hud_timer = now_rel;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (controls_shown && wid == WidgetId::MUSIC_SPEAKER_PICKER_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        m.direct_nav = false;
        activate_music_peer_tab(MusicView::SPEAKERS, now_rel, /*immediate_fetch=*/true);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (controls_shown && handle_transport_tap()) {
        return true;
      } else if (wid == WidgetId::NONE &&
                 !always_vis && m.hud_active &&
                 (now_rel - m.hud_timer >= TOUCH_GUARD_DISMISS) &&
                 (now_rel - hud_just_woken_ms_ >= TOUCH_GUARD_DISMISS) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        m.hud_active = false;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }

    if (m.view == MusicView::LYRICS) {
      if (!m.hud_active) {
        if (wid == WidgetId::MUSIC_LYRICS_HUD_BTN &&
            touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          m.hud_active = true;
          m.hud_timer = now_rel;
          hud_just_woken_ms_ = now_rel;
          m.mode_bar_win_start = 0;
          mode_bar_anim().snap(0, -1);
          mark_dirty_full();
          rt.schedule_disp();
          return true;
        }
        if (wid == WidgetId::MUSIC_LYRIC_SYNC_BTN &&
            touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          m.lyrics.manual_override_until_ms = 0U;
          m.lyrics.target_scroll_px = -1;
          rt.schedule_disp();
          return true;
        }
        if (wid >= WidgetId::MUSIC_LYRIC_LINE_BASE &&
            wid < WidgetId::MUSIC_LYRIC_LINE_BASE + kMaxMusicLyricHitSlots &&
            touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
          const int li = static_cast<int>(ev.param);
          if (li >= 0 && static_cast<size_t>(li) < m.lyrics.lines.size() &&
              m.lyrics.lines[static_cast<size_t>(li)].t_ms >= 0) {
            const int32_t t_ms = m.lyrics.lines[static_cast<size_t>(li)].t_ms;
            const float seek_s = static_cast<float>(t_ms) * 0.001f;
            m.note_opt_position(ms, seek_s, now_rel);
            m.lyrics.manual_override_until_ms = 0U;
            m.lyrics.target_scroll_px = -1;
            audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_rel);
            latter_core::emit_media_seek(static_cast<int>(t_ms / 1000));
            rt.schedule_disp();
          }
          return true;
        }
        return true;
      }

      if (wid == WidgetId::MUSIC_LYRIC_SYNC_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        m.lyrics.manual_override_until_ms = 0U;
        m.lyrics.target_scroll_px = -1;
        m.hud_timer = now_rel;
        rt.schedule_disp();
        return true;
      }
      if (handle_transport_tap()) return true;
      if ((now_rel - m.hud_timer >= TOUCH_GUARD_DISMISS) &&
          (now_rel - hud_just_woken_ms_ >= TOUCH_GUARD_DISMISS) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        m.hud_active = false;
        m.hud_timer = 0U;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::NONE) {
      if (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int idx = static_cast<int>(ev.param);
        if (idx == 0) {
          m.direct_nav = false;
          enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_QUEUE, now_rel);
          mark_dirty_full();
          rt.schedule_disp();
        } else if (idx == 1) {
          m.direct_nav = false;
          enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_ALBUM, now_rel);
          mark_dirty_full();
          rt.schedule_disp();
        } else if (idx == 2) {
          m.direct_nav = false;
          enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_INFO, now_rel);
          mark_dirty_full();
          rt.schedule_disp();
        } else if (idx == 3) {
          m.direct_nav = false;
          activate_music_peer_tab(MusicView::LYRICS, now_rel, /*immediate_fetch=*/true);
          mark_dirty_full();
          rt.schedule_disp();
        }
      }
      return true;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_INFO) {
      return true;
    }

    int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
    auto step_peer_chevron = [&]() {
      const int next_pg = std::clamp(b_page + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 1, b_tot);
      m.hud_timer = now_rel;
      if (next_pg != b_page) {
        b_page = next_pg;
        touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
        rt.schedule_disp();
      }
    };

    if (m.view == MusicView::SPEAKERS) {
      if (m.drilldown == MusicDrilldown::SPEAKER_ACTIONS && !m.target_speaker_id.empty()) {
        if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          if (wid == WidgetId::MUSIC_SPK_CONTROL_BTN) {
            latter_runtime().speaker_activate_target(/*transfer_queue=*/false, now_rel);
            return_now_playing_dirty();
          } else if (wid == WidgetId::MUSIC_SPK_TRANSFER_BTN) {
            latter_runtime().speaker_activate_target(/*transfer_queue=*/true, now_rel);
            return_now_playing_dirty();
          } else if (wid == WidgetId::MUSIC_SPK_GROUP_BTN) {
            if (m.target_speaker_grouped) {
              latter_runtime().speaker_unjoin_target(now_rel);
            } else {
              latter_runtime().speaker_join_target(now_rel);
            }
            return_now_playing_dirty();
          }
        }
      } else if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int next_pg = std::clamp(b_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 1, b_tot);
        m.hud_timer = now_rel;
        if (next_pg != b_page) {
          b_page = next_pg;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + 9 &&
                 now_rel >= music_scroll_tap_lockout_until_ms() &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int spk_cap = std::min(kMaxListSlots, control_tile_grid_per_page());
        const int si = std::clamp(static_cast<int>(ev.param), 0, spk_cap - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.name.empty() && !sl.id.empty() && sl.type != "text") {
          m.target_speaker_id = sl.id;
          m.target_speaker_name = sl.name;
          m.target_speaker_grouped = (sl.type == "speaker_grouped");
          m.target_speaker_can_group = (sl.type != "speaker_nogroup");
          m.drilldown = MusicDrilldown::SPEAKER_ACTIONS;
          mark_dirty_full();
          rt.schedule_disp();
        }
      }
      return true;
    }

    if (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_QUEUE) {
      if (wid == WidgetId::MUSIC_SHUFFLE_BTN && (ms.media_caps & kMediaCapShuffleSet) != 0U &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        m.note_opt_shuffle(ms, !ms.shuffle, now_rel);
        m.hud_timer = now_rel;
        latter_core::emit_media_shuffle_toggle(spk);
        rt.schedule_disp();
      } else if (wid == WidgetId::MUSIC_REPEAT_BTN && (ms.media_caps & kMediaCapRepeatSet) != 0U &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        m.note_opt_repeat(ms, static_cast<uint8_t>((ms.repeat_mode + 1U) % 3U), now_rel);
        m.hud_timer = now_rel;
        latter_core::emit_media_repeat_cycle(spk);
        rt.schedule_disp();
      } else if (wid == WidgetId::MUSIC_QUEUE_CLEAR &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        latter_runtime().clear_ha_music_queue(now_rel);
        touch_detail::reset_music_loading_slots(rs, "Queue Cleared");
        rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
        music_queue_cleared() = true;
        m.hud_timer = now_rel;
        rt.schedule_disp();
      } else if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        step_peer_chevron();
      } else if (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots &&
                 now_rel >= music_scroll_tap_lockout_until_ms() &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int q_cap = std::clamp(layout().queue_list_rows, 3, kMaxListSlots);
        const int si = std::clamp(static_cast<int>(ev.param), 0, q_cap - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.queue_item_id.empty()) {
          audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_rel);
          music_queue_cleared() = false;
          m.action_feedback = "Playing: " + sl.name;
          m.feedback_timer = now_rel;
          latter_core::emit_media_queue_play(sl.queue_item_id, spk);
          return_now_playing_dirty();
        } else if (!sl.id.empty() && sl.type != "text") {
          latter_runtime().play_music_slot(si + 1, now_rel);
          return_now_playing_dirty();
        }
      }
      return true;
    }

    if (m.view == MusicView::LIBRARY ||
        (m.view == MusicView::TRACK && m.drilldown == MusicDrilldown::TRACK_ALBUM)) {
      const bool on_cat_root = (m.view == MusicView::LIBRARY) && (m.drilldown == MusicDrilldown::NONE);
      if (on_cat_root && (wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        m.hud_timer = now_rel;
        const int cat_per_pg = control_tile_grid_per_page();
        const int cat_max_pg = std::max(1, (8 + cat_per_pg - 1) / cat_per_pg);
        m.category_page = std::clamp(m.category_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 1, cat_max_pg);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (!on_cat_root && (wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        m.hud_timer = now_rel;
        if (b_tot > 1) {
          const int step_d = (wid == WidgetId::CHEVRON_UP) ? -1 : 1;
          const bool wrap_l = (m.drilldown == MusicDrilldown::LIB_LIST) &&
                              (m.selected_category_mode == "artist" || m.selected_category_mode == "album");
          const int next_pg = wrap_l ? step_wrap_1based(b_page, step_d, b_tot)
                                     : std::clamp(b_page + step_d, 1, b_tot);
          if (next_pg != b_page) {
            b_page = next_pg;
            touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
            rt.schedule_disp();
          }
        }
      } else if (on_cat_root &&
                 wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + 9 &&
                 now_rel >= music_scroll_tap_lockout_until_ms() &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int idx = static_cast<int>(ev.param);
        m.drilldown_parent_mode.clear();
        if (idx == 0) { m.selected_category_mode = "favorites"; m.selected_category_title = "FAVORITES"; }
        else if (idx == 1) { m.selected_category_mode = "recently_played"; m.selected_category_title = "RECENTLY PLAYED"; }
        else if (idx == 2) { m.selected_category_mode = "playlist"; m.selected_category_title = "PLAYLISTS"; }
        else if (idx == 3) { m.selected_category_mode = "artist"; m.selected_category_title = "ARTISTS"; m.drilldown_artist_page = 1; }
        else if (idx == 4) { m.selected_category_mode = "album"; m.selected_category_title = "ALBUMS"; m.drilldown_album_page = 1; }
        else if (idx == 5) { m.selected_category_mode = "podcast"; m.selected_category_title = "PODCASTS"; }
        else if (idx == 6) { m.selected_category_mode = "radio"; m.selected_category_title = "RADIO"; }
        else if (idx == 7) { m.selected_category_mode = "audiobook"; m.selected_category_title = "AUDIOBOOKS"; }
        if (idx >= 0 && idx <= 7) {
          m.drilldown = MusicDrilldown::LIB_LIST;
          touch_detail::reset_music_loading_slots(rs, "Loading...");
          b_page = 1;
          rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
          touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (wid >= WidgetId::MUSIC_ROW_PLAY_BASE && wid < WidgetId::MUSIC_ROW_PLAY_BASE + kMaxListSlots &&
                 now_rel >= music_scroll_tap_lockout_until_ms() &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int si = std::clamp(static_cast<int>(ev.param), 0, kMaxListSlots - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.id.empty() && sl.type != "text") {
          dispatch_music_play_item(sl.id, resolve_browse_item_media_type(rs, sl), sl.name, "replace", false, rs, now_rel);
          return_now_playing_dirty();
        }
      } else if (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots &&
                 now_rel >= music_scroll_tap_lockout_until_ms() &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int si = std::clamp(static_cast<int>(ev.param), 0, kMaxListSlots - 1);
        const auto &sl = rs.music_slots()[si];
        if (!sl.id.empty() && sl.type != "text") {
          const std::string mtype = resolve_browse_item_media_type(rs, sl);
          auto enter_lib_sub = [&](const char *next_mode, const char *loading_msg) {
            m.drilldown = MusicDrilldown::LIB_LIST;
            m.selected_category_mode = next_mode;
            m.selected_category_title = sl.name;
            touch_detail::reset_music_loading_slots(rs, loading_msg);
            b_page = 1;
            touch_detail::fetch_music_browse_for_current_view(rs, now_rel);
            mark_dirty_full();
            rt.schedule_disp();
          };
          if (m.selected_category_mode == "podcast" || mtype == "podcast") {
            m.drilldown_album_id = sl.id;
            m.drilldown_album_page = b_page;
            m.drilldown_parent_mode = m.selected_category_mode;
            enter_lib_sub("podcast_episodes", "Loading episodes...");
          } else if (m.selected_category_mode == "artist" || mtype == "artist") {
            m.drilldown_artist_name = sl.name;
            m.drilldown_artist_page = b_page;
            m.drilldown_parent_mode = m.selected_category_mode;
            enter_lib_sub("artist_albums", "Loading albums...");
          } else if (m.selected_category_mode == "album" ||
                     m.selected_category_mode == "artist_albums" ||
                     m.selected_category_mode == "playlist" ||
                     mtype == "album" || mtype == "playlist") {
            m.drilldown_album_id = sl.id;
            m.drilldown_album_page = b_page;
            m.drilldown_parent_mode = m.selected_category_mode;
            enter_lib_sub("album_tracks", "Loading tracks...");
          } else {
            dispatch_music_play_item(sl.id, mtype, sl.name, "replace", false, rs, now_rel);
            return_now_playing_dirty();
          }
        }
      }
    }
    return true;
  }
  bool on_long_press(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    if (ev.widget_id >= WidgetId::MODE_BAR_SLOT_BASE &&
        ev.widget_id < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
        static_cast<int>(ev.param) == kMusicVolumeModeSlot) {
      if (music_has_mute_cap(media_state())) {
        const uint32_t tkey = make_tap_target_key(PageId::MUSIC, ev.widget_id, ev.param);
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          toggle_music_mute(rt, ev.now_ms, rs.music.takeover == MusicTakeover::VOLUME);
          return true;
        }
      }
      rt.schedule_disp();
      return true;
    }
    if ((ev.widget_id >= WidgetId::LIST_SLOT_BASE &&
         ev.widget_id < WidgetId::LIST_SLOT_BASE + kMaxListSlots) ||
        (ev.widget_id >= WidgetId::MUSIC_ROW_PLAY_BASE &&
         ev.widget_id < WidgetId::MUSIC_ROW_PLAY_BASE + kMaxListSlots)) {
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
