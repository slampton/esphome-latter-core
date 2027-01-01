#include "test_harness.h"

namespace latter_test {

void run_page_music_tests() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  reset_all_proto_rev_guards();

  auto check_zero_aabb_overlaps = [](const FrameHitTable &ht, int w, int h, const char *tag = "") {
    for (uint8_t i = 0; i < ht.count; ++i) {
      const auto &a = ht.regions[i];
      LATTER_CHECK(a.x0 >= 0 && a.y0 >= 0 && a.x1 < w && a.y1 < h && a.x0 <= a.x1 && a.y0 <= a.y1);
      for (uint8_t j = static_cast<uint8_t>(i + 1U); j < ht.count; ++j) {
        const auto &b = ht.regions[j];
        const bool overlap = (a.x0 <= b.x1) && (b.x0 <= a.x1) && (a.y0 <= b.y1) && (b.y0 <= a.y1);
        LATTER_CHECKF(!overlap, "[AABB OVERLAP %s %dx%d] wid_a=%u vs wid_b=%u",
                      tag, w, h, a.widget_id, b.widget_id);
      }
    }
  };

  static constexpr int16_t kLibSheetCodes[5] = {
      kMusicActPlayNow,
      kMusicActPlayNext,
      kMusicActAddQueue,
      kMusicActReplaceQueue,
      kMusicActStartRadio,
  };
  static constexpr int16_t kQueueSheetCodes[5] = {
      kMusicActPlayNow,
      kMusicActPlayNext,
      kMusicActMoveUp,
      kMusicActMoveDown,
      kMusicActRemoveQueue,
  };

  auto pad_w = [](const HitRegion *r) { return r->width() + 2 * static_cast<int>(r->hit_pad); };
  auto pad_h = [](const HitRegion *r) { return r->height() + 2 * static_cast<int>(r->hit_pad); };

  const int pw = SCREEN_W;
  const int ph = SCREEN_H;
  const bool pround = (LATTER_ROUND_DISPLAY != 0);
  const bool pwear = (LATTER_IS_WEARABLE != 0);
  const int pppi = LATTER_PANEL_PPI;
  const int pcr = LATTER_CORNER_R;
  const int pvs = LATTER_VIEW_SCALE_PCT;
  const int pstat = (LATTER_IS_STATIONARY != 0) ? 1 : 0;

  const int min_hit = mm_to_px_for(7.0f, pppi);
  const auto ly = compute_panel_layout(pw, ph, pround, pwear, pppi, pcr, pvs, pstat);

  // 1. Co-located Now Playing HUD hits & zero AABB overlap
  auto &fix = shared_ui_fixture();
  int np_transport_cy = 0;
  int np_spk_cy = 0;
  {
    auto &rs = runtime_state();
    auto &ms = media_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.hud_active = true;
    ms.title = "Track";
    ms.artist = "Artist";
    ms.duration = 210.0f;
    ms.position = 42.0f;
    ms.media_caps = kMediaCapDefault | kMediaCapShuffleSet | kMediaCapRepeatSet | kMediaCapFavorite;

    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "now_playing");

    for (uint16_t wid : {WidgetId::MUSIC_SCRUB_OPEN_BTN, WidgetId::MUSIC_PREV_BTN,
                         WidgetId::MUSIC_PLAY_PAUSE, WidgetId::MUSIC_NEXT_BTN,
                         WidgetId::MUSIC_SPEAKER_PICKER_BTN}) {
      const HitRegion *r = frame_hits().find_by_id(wid);
      LATTER_CHECK(r != nullptr && pad_w(r) >= min_hit && pad_h(r) >= min_hit);
    }
    const HitRegion *scrub_open = frame_hits().find_by_id(WidgetId::MUSIC_SCRUB_OPEN_BTN);
    if (!pround && pw >= 480) {
      LATTER_CHECK(scrub_open->width() >= std::min((pw * 88) / 100, dp_px_for(520, ly.scale_milli)));
    }
    np_transport_cy = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE)->cy();
    np_spk_cy = frame_hits().find_by_id(WidgetId::MUSIC_SPEAKER_PICKER_BTN)->cy();
  }

  // 2. Co-located Lyrics HUD & Ambient Menu Orb (D-126)
  {
    fix.reset();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::LYRICS;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.hud_active = true;
    rs.music.lyrics.track_key = build_music_track_key("Track", "Artist");
    rs.music.lyrics.loading = false;
    rs.music.lyrics.synced = true;
    rs.music.lyrics.lines = {MusicLyricLine{0, "Line 1"}, MusicLyricLine{5000, "Line 2"}};

    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "lyrics_hud");

    const HitRegion *prev_r = frame_hits().find_by_id(WidgetId::MUSIC_PREV_BTN);
    const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
    const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
    const HitRegion *mb0 = frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 0);
    LATTER_CHECK(prev_r != nullptr && play_r != nullptr && next_r != nullptr && mb0 != nullptr);
    LATTER_CHECK(play_r->cy() == np_transport_cy);
    for (const HitRegion *r : {prev_r, play_r, next_r}) {
      LATTER_CHECK(pad_w(r) >= min_hit && pad_h(r) >= min_hit);
      LATTER_CHECK(is_inside_bezel_for(r->cx(), r->cy(), pw, ph, pround, pwear, 1, ly.corner_r));
      LATTER_CHECK((r->y1 + static_cast<int>(r->hit_pad)) < (mb0->y0 - static_cast<int>(mb0->hit_pad)));
    }
    LATTER_CHECK((prev_r->x1 + static_cast<int>(prev_r->hit_pad)) <
                 (play_r->x0 - static_cast<int>(play_r->hit_pad)));
    LATTER_CHECK((play_r->x1 + static_cast<int>(play_r->hit_pad)) <
                 (next_r->x0 - static_cast<int>(next_r->hit_pad)));
    if (pw > 520) {
      LATTER_CHECK((next_r->x1 - prev_r->x0 + 1) <= dp_px_for(460, ly.scale_milli) + 2);
    }

    // Lyrics ambient state: bottom-right circular menu orb with >= 7.0 mm touch halo
    rs.music.hud_active = false;
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    const HitRegion *mb = frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN);
    LATTER_CHECK(mb != nullptr && pad_w(mb) >= min_hit && pad_h(mb) >= min_hit);
    LATTER_CHECK(mb->cx() > pw / 2 && mb->cy() > ph / 2);
    LATTER_CHECK(mb->cy() > np_transport_cy);
    const int vis_r = mb->radius();
    const int diag = (vis_r * 707) / 1000;
    const int rim_pts[9][2] = {
        {mb->cx(), mb->cy()},
        {mb->cx() - vis_r, mb->cy()},
        {mb->cx() + vis_r, mb->cy()},
        {mb->cx(), mb->cy() - vis_r},
        {mb->cx(), mb->cy() + vis_r},
        {mb->cx() - diag, mb->cy() - diag},
        {mb->cx() + diag, mb->cy() - diag},
        {mb->cx() - diag, mb->cy() + diag},
        {mb->cx() + diag, mb->cy() + diag},
    };
    for (int k = 0; k < 9; ++k) {
      LATTER_CHECK(is_inside_bezel_for(
          rim_pts[k][0], rim_pts[k][1], pw, ph, pround, pwear, 4, ly.corner_r));
    }
  }

  // 3. Volume Popover & Remote D-Pad context switcher Y parity
  {
    FrameHitTable ht{};
    const auto vg = compute_volume_popover_geom(
        pw, ph, pround, pwear, pppi, kMusicPeerTabCount, true, true, true, pcr, pvs, pstat != 0);
    register_volume_popover_hits(
        ht, vg,
        VolumePopoverWidgetIds{
            WidgetId::MUSIC_TAKEOVER_BACKDROP,
            WidgetId::MUSIC_VOL_MUTE_BTN,
            WidgetId::MUSIC_VOL_UP_STEP,
            WidgetId::MUSIC_VOL_DOWN_STEP,
        });
    check_zero_aabb_overlaps(ht, pw, ph, "vol_popover");
    for (uint16_t wid : {WidgetId::MUSIC_VOL_UP_STEP, WidgetId::MUSIC_VOL_DOWN_STEP,
                         WidgetId::MUSIC_VOL_MUTE_BTN}) {
      const HitRegion *r = ht.find_by_id(wid);
      LATTER_CHECK(r != nullptr && pad_w(r) >= min_hit && pad_h(r) >= min_hit);
    }
    const auto dp = compute_remote_dpad_geom(pw, ph, pround, pppi, ly.corner_r, pvs, pstat != 0);
    LATTER_CHECK(np_spk_cy == dp.hdr_y);
  }

  // 4. Co-located Scrub Takeover hits & zero AABB overlap
  {
    fix.reset();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::SCRUB;
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "scrub");
    for (uint16_t wid : {WidgetId::MUSIC_SCRUB_BAR, WidgetId::MUSIC_SCRUB_STEP_BACK,
                         WidgetId::MUSIC_SCRUB_STEP_FWD, WidgetId::MUSIC_SHUFFLE_BTN,
                         WidgetId::MUSIC_REPEAT_BTN, WidgetId::MUSIC_FAVORITE_BTN}) {
      const HitRegion *r = frame_hits().find_by_id(wid);
      LATTER_CHECK(r != nullptr && r->width() >= min_hit && r->height() >= min_hit);
    }
  }

  // 5. Co-located MA Action Sheet Takeover (Library & Queue modes)
  for (bool is_queue : {false, true}) {
    fix.reset();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.takeover = MusicTakeover::ACTION_SHEET;
    rs.music.action_sheet_is_queue = is_queue;
    rs.music.action_sheet_type = "track";
    rs.music.action_sheet_name = "Test Track";
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "action_sheet");
    const int16_t *codes = is_queue ? kQueueSheetCodes : kLibSheetCodes;
    for (int i = 0; i < 5; ++i) {
      const HitRegion *r = frame_hits().find_by_slot_part(
          WidgetId::MUSIC_ACTION_ITEM, static_cast<int8_t>(i));
      LATTER_CHECK(r != nullptr && r->param == codes[i]);
      LATTER_CHECK(pad_w(r) >= min_hit && pad_h(r) >= min_hit);
    }
  }

  // 6. Co-located dual-zone Library list rows (Medallion play + Primary drilldown)
  {
    fix.reset();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.view = MusicView::LIBRARY;
    rs.music.drilldown = MusicDrilldown::LIB_LIST;
    rs.music.selected_category_mode = "album";
    rs.music.selected_category_title = "ALBUMS";
    const int dyn_rows = std::clamp(ly.list_rows, 4, kMaxListSlots);
    for (int r = 0; r < dyn_rows; ++r) {
      auto &sl = rs.music_slots()[r];
      sl = BrowseSlotItem{};
      sl.name = "Album " + std::to_string(r + 1);
      sl.id = "library://album/" + std::to_string(r + 1);
      sl.type = "album";
    }
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "lib_list");
    for (int r = 0; r < dyn_rows; ++r) {
      const HitRegion *med = frame_hits().find_by_slot_part(
          WidgetId::LIST_ROW, static_cast<int8_t>(r), WidgetPart::Medallion);
      const HitRegion *pri = frame_hits().find_by_slot_part(
          WidgetId::LIST_ROW, static_cast<int8_t>(r), WidgetPart::Primary);
      LATTER_CHECK(med != nullptr && pri != nullptr && med->x1 < pri->x0);
    }
  }

  // 7. Mode Bar slot & overflow arrow invariants
  {
    fix.reset();
    const int vis_slots_self = std::min(std::clamp(ly.dock_slot_count, 1, kMaxDockSlots), kMusicPeerTabCount);
    const int max_ws_self = std::max(0, kMusicPeerTabCount - vis_slots_self);
    for (int win_start = 0; win_start <= max_ws_self; ++win_start) {
      fix.fill(0U);
      frame_hits().clear();
      ui::mode_bar(fix.surf, SCREEN_CX, kMusicPeerTabCount, win_start, win_start,
                   UiColor::WHITE, UiColor::WHITE,
                   [](Rgb565Surface &, int, int, int, int, UiColor, bool, void *) {});
      check_zero_aabb_overlaps(frame_hits(), SCREEN_W, SCREEN_H, "mode_bar");
      for (int i = 0; i < vis_slots_self; ++i) {
        const HitRegion *slot_r =
            frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, static_cast<int8_t>(i));
        LATTER_CHECK(slot_r != nullptr && slot_r->param == win_start + i);
        LATTER_CHECK(pad_w(slot_r) >= min_hit && pad_h(slot_r) >= min_hit);
      }
    }
  }

  {
    static_assert(kMusicPeerTabCount == 4);
    static_assert(kMusicVolumeModeSlot == 3);
    static_assert(static_cast<int>(MusicView::LYRICS) == 4);
    static_assert(static_cast<int>(MusicTakeover::VOLUME) == 3);
    LATTER_CHECK(music_view_for_mode_bar_slot(0, 4) == MusicView::NOW_PLAYING);
    LATTER_CHECK(music_view_for_mode_bar_slot(1, 4) == MusicView::LIBRARY);
    LATTER_CHECK(music_view_for_mode_bar_slot(2, 4) == MusicView::TRACK);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::NOW_PLAYING, 4) == 0);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::LIBRARY, 4) == 1);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::TRACK, 4) == 2);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::SPEAKERS, 4) == -1);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::LYRICS, 4) == -1);
    LATTER_CHECK(mode_bar_slot_for_music_view(MusicView::SPEAKERS, 5) == -1);

    int mb_win = 0;
    LATTER_CHECK(!step_mode_bar_window_page(mb_win, +1, kMusicPeerTabCount, 4));
    LATTER_CHECK(mb_win == 0);
    LATTER_CHECK(!step_mode_bar_window_page(mb_win, +1, kMusicPeerTabCount, 5));

    MusicRuntimeState m{};
    m.view = MusicView::NOW_PLAYING;
    m.takeover = MusicTakeover::VOLUME;
    m.takeover_interacted_ms = 1000U;
    m.hud_active = true;
    m.hud_timer = 1000U;
    LATTER_CHECK(!step_music_hud_auto_fade(m, 5999U, "art_only").changed);
    LATTER_CHECK(m.takeover == MusicTakeover::VOLUME);
    LATTER_CHECK(step_music_hud_auto_fade(m, 6000U, "art_only").changed);
    LATTER_CHECK(m.takeover == MusicTakeover::NONE);

    for (MusicView v : {MusicView::NOW_PLAYING, MusicView::LYRICS}) {
      m = MusicRuntimeState{};
      m.view = v;
      m.hud_active = true;
      m.hud_timer = 1000U;
      LATTER_CHECK(!step_music_hud_auto_fade(m, 60000U, "art_only", false, /*is_playing=*/false).changed);
      LATTER_CHECK(m.hud_active);
      LATTER_CHECK(!step_music_hud_auto_fade(m, 6999U, "art_only", false, /*is_playing=*/true).changed);
      LATTER_CHECK(step_music_hud_auto_fade(m, 7000U, "art_only", false, /*is_playing=*/true).changed);
      LATTER_CHECK(!m.hud_active);
    }
    for (bool ret_lyr : {false, true}) {
      m = MusicRuntimeState{};
      m.view = MusicView::LIBRARY;
      m.return_to_lyrics = ret_lyr;
      m.hud_active = true;
      m.hud_timer = 1000U;
      const auto sp = step_music_hud_auto_fade(m, 11000U, "art_only", false, /*is_playing=*/false);
      LATTER_CHECK(sp.changed && sp.sprung_back_to_now_playing);
      LATTER_CHECK(m.view == (ret_lyr ? MusicView::LYRICS : MusicView::NOW_PLAYING));
      LATTER_CHECK(m.hud_active);
    }
  }

  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &ms = media_state();
    auto &lyr = rs.music.lyrics;
    ms.title = "Midnight City";
    ms.artist = "M83";
    ms.playing = true;
    ms.state = "playing";
    ms.duration = 240.0f;
    ms.position = 10.0f;
    ms.position_updated_ms = 5000U;
    const std::string tkey = build_music_track_key(ms.title, ms.artist);
    const std::string c0 = R"([[0,"Waiting in a car"],[10000,"Waiting for a ride"]])";
    const std::string c1 = R"([[20000,"The night city grows"]])";
    LATTER_CHECK(!apply_music_lyrics_action(4, 1, 0, 2, tkey, true, c0, lyr));
    LATTER_CHECK(apply_music_lyrics_action(4, 1, 1, 2, tkey, true, c1, lyr));
    LATTER_CHECK(lyr.synced && lyr.lines.size() == 3U);

    const int doc_cys[3] = {40, 180, 320};
    step_music_lyrics_auto_scroll(lyr, 11500U, 6500U, 110, doc_cys, 3, 500);
    LATTER_CHECK(lyr.active_line_idx == 1 && lyr.scroll_px == 70);
  }

  {
    {
      ScopedRpcOutbox mbox{};
      (void)latter_core::emit_music_lyrics_fetch("Midnight City|M83", "media_player.office", 1000U);
      latter_core::emit_media_play_item("media_player.office", "library://track/42", "track", "next", false);
      latter_core::emit_media_queue_play("q_item_7", "media_player.office");
      latter_core::emit_media_seek(20);

      for (const char *needle : {"\"mode\":\"lyrics_fetch\"", "\"enqueue\":\"next\"",
                                 "\"command\":\"queue_play\"", "\"seek_position\":20"}) {
        LATTER_CHECK(mbox.contains(needle));
      }
    }

    auto check_single_chunk = [](auto fn, const char *must_have, const char *must_omit) {
      ScopedRpcOutbox box{};
      fn();
      LATTER_CHECK(box.size() == 1U);
      LATTER_CHECK(box.contains("|{\"s\":"));
      if (must_have != nullptr) LATTER_CHECK(box.contains(must_have));
      if (must_omit != nullptr) LATTER_CHECK(!box.contains(must_omit));
    };

    struct BrowseCase {
      const char *mode;
      const char *search;
      const char *last_spk;
      const char *album_sort;
      const char *artist_sort;
      const char *pod_sort;
      int page_size;
      const char *must_have;
      const char *must_omit;
    };
    static constexpr BrowseCase kBrowseCases[] = {
        {"speakers", "", "media_player.garage_hifi", "name", "year", "newest", 4,
         "\"last_speaker\":\"media_player.garage_hifi\"", "\"album_sort\""},
        {"active_queue", "", "media_player.garage_hifi", "name", "year", "newest", 4,
         "\"mode\":\"active_queue\"", "\"last_speaker\""},
        {"album", "", "media_player.garage_hifi", "year_desc", "year", "newest", 5,
         "\"album_sort\":\"year_desc\"", "\"podcast_sort\""},
        {"artist_albums", "Fugazi", "", "name", "name", "newest", 5,
         "\"artist_album_sort\":\"name\"", "\"album_sort\""},
        {"podcast_episodes", "library://podcast/9", "", "name", "year", "oldest", 5,
         "\"podcast_sort\":\"oldest\"", "\"artist_album_sort\""},
    };
    for (const auto &c : kBrowseCases) {
      check_single_chunk(
          [&]() {
            (void)latter_core::emit_music_browse(
                c.mode, 1, c.search, "media_player.pocket_assistant_music", c.last_spk,
                c.album_sort, c.artist_sort, c.pod_sort, c.page_size, 2000U);
          },
          c.must_have, c.must_omit);
    }
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_lyrics_fetch(
              "Waiting Room|Fugazi", "media_player.pocket_assistant_music", 2000U);
        },
        "\"search\":\"Waiting Room|Fugazi\"", "\"album_sort\"");
  }
}

}  // namespace latter_test
