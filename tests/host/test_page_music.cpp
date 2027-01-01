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
        const bool x_overlap = (a.x0 <= b.x1) && (b.x0 <= a.x1);
        const bool y_overlap = (a.y0 <= b.y1) && (b.y0 <= a.y1);
        if (x_overlap && y_overlap) {
          std::fprintf(stderr,
                       "[AABB OVERLAP %s %dx%d] wid_a=%u [%d..%d, %d..%d] vs wid_b=%u [%d..%d, %d..%d]\n",
                       tag, w, h, a.widget_id, a.x0, a.x1, a.y0, a.y1, b.widget_id, b.x0, b.x1, b.y0, b.y1);
        }
        LATTER_CHECK(!(x_overlap && y_overlap));
      }
    }
  };

  static constexpr uint16_t kLibSheetWids[5] = {
      WidgetId::MUSIC_ACTION_PLAY_NOW,
      WidgetId::MUSIC_ACTION_PLAY_NEXT,
      WidgetId::MUSIC_ACTION_ADD_QUEUE,
      WidgetId::MUSIC_ACTION_REPLACE_QUEUE,
      WidgetId::MUSIC_ACTION_START_RADIO,
  };
  static constexpr uint16_t kQueueSheetWids[5] = {
      WidgetId::MUSIC_ACTION_PLAY_NOW,
      WidgetId::MUSIC_ACTION_PLAY_NEXT,
      WidgetId::MUSIC_ACTION_MOVE_UP,
      WidgetId::MUSIC_ACTION_MOVE_DOWN,
      WidgetId::MUSIC_ACTION_REMOVE_QUEUE,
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
  const auto np = compute_music_now_playing_geom(pw, ph, pround, pwear, pppi, pcr, pvs, pstat);
  LATTER_CHECK(np.prog_h == std::max(4, dp_px_for(4, ly.scale_milli)));
  if (!pround && pw >= 480) {
    LATTER_CHECK(np.prog_w >= std::min((pw * 88) / 100, dp_px_for(520, ly.scale_milli)));
  }

  {
    FrameHitTable ht{};
    register_music_now_playing_hits(ht, np, true, true, MusicTakeover::NONE);
    check_zero_aabb_overlaps(ht, pw, ph);

    for (uint16_t wid : {WidgetId::MUSIC_SCRUB_OPEN_BTN, WidgetId::MUSIC_PREV_BTN,
                         WidgetId::MUSIC_PLAY_PAUSE, WidgetId::MUSIC_NEXT_BTN,
                         WidgetId::MUSIC_SPEAKER_PICKER_BTN}) {
      const HitRegion *r = ht.find_by_id(wid);
      LATTER_CHECK(r != nullptr && pad_w(r) >= min_hit && pad_h(r) >= min_hit);
    }
  }

  {
    // Lyrics HUD-open state (D-126): transport + mode bar only (ambient menu orb hidden)
    FrameHitTable ht{};
    const auto lg = compute_music_lyrics_transport_geom(pw, ph, pround, pwear, pppi, pcr, pvs, pstat);
    register_music_lyrics_transport_hits(ht, lg);
    for (int i = 0; i < np.mode_slot_count; ++i) {
      ht.add_circle(np.mode_slot_xs[i], np.mode_bar_cy, np.mode_bar_r,
                    static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + i),
                    kHitTap | kHitCircle,
                    static_cast<int16_t>(i), np.mode_bar_pad);
    }
    check_zero_aabb_overlaps(ht, pw, ph);
    LATTER_CHECK(lg.transport_cy == np.transport_cy);
    LATTER_CHECK(lg.prev_cx == np.prev_cx);
    LATTER_CHECK(lg.play_cx == np.play_cx);
    LATTER_CHECK(lg.next_cx == np.next_cx);
    LATTER_CHECK(lg.play_r == np.play_r);
    LATTER_CHECK(lg.side_r == np.side_r);
    LATTER_CHECK(lg.play_hit_r == np.play_hit_r);
    LATTER_CHECK(lg.side_hit_r == np.side_hit_r);
    for (uint16_t wid : {WidgetId::MUSIC_PREV_BTN, WidgetId::MUSIC_PLAY_PAUSE,
                         WidgetId::MUSIC_NEXT_BTN}) {
      const HitRegion *r = ht.find_by_id(wid);
      LATTER_CHECK(r != nullptr && pad_w(r) >= min_hit && pad_h(r) >= min_hit);
      LATTER_CHECK(is_inside_bezel_for(r->cx(), r->cy(), pw, ph, pround, pwear, 1, ly.corner_r));
      LATTER_CHECK((r->y1 + static_cast<int>(r->hit_pad)) < (np.mode_bar_cy - np.mode_bar_r - np.mode_bar_pad));
    }
    LATTER_CHECK((lg.prev_cx + lg.side_hit_r) < (lg.play_cx - lg.play_hit_r));
    LATTER_CHECK((lg.play_cx + lg.play_hit_r) < (lg.next_cx - lg.side_hit_r));
    LATTER_CHECK(lg.vp_bot <= (np.mode_bar_cy - np.mode_bar_r - np.mode_bar_pad));
    const int anchor_y = (ph * 38) / 100;
    LATTER_CHECK(anchor_y <= lg.vp_bot - 28);
    if (pw > 520) {
      LATTER_CHECK((lg.next_cx + lg.side_r) - (lg.prev_cx - lg.side_r) <= dp_px_for(460, ly.scale_milli));
    }

    // Lyrics ambient state (D-126): bottom-right circular menu orb with generous touch halo
    FrameHitTable ht_amb{};
    register_music_lyrics_menu_btn_hit(ht_amb, lg);
    const HitRegion *mb = ht_amb.find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN);
    LATTER_CHECK(mb != nullptr && pad_w(mb) >= min_hit && pad_h(mb) >= min_hit);
    LATTER_CHECK(lg.menu_hit_r > lg.menu_vis_r);
    LATTER_CHECK(lg.menu_cx > pw / 2 && lg.menu_cy > ph / 2);
    LATTER_CHECK(lg.menu_cy > np.transport_cy);
    const int diag = (lg.menu_vis_r * 707) / 1000;
    const int rim_pts[9][2] = {
        {lg.menu_cx, lg.menu_cy},
        {lg.menu_cx - lg.menu_vis_r, lg.menu_cy},
        {lg.menu_cx + lg.menu_vis_r, lg.menu_cy},
        {lg.menu_cx, lg.menu_cy - lg.menu_vis_r},
        {lg.menu_cx, lg.menu_cy + lg.menu_vis_r},
        {lg.menu_cx - diag, lg.menu_cy - diag},
        {lg.menu_cx + diag, lg.menu_cy - diag},
        {lg.menu_cx - diag, lg.menu_cy + diag},
        {lg.menu_cx + diag, lg.menu_cy + diag},
    };
    for (int k = 0; k < 9; ++k) {
      LATTER_CHECK(is_inside_bezel_for(
          rim_pts[k][0], rim_pts[k][1], pw, ph, pround, pwear, 4, ly.corner_r));
    }
  }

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
    check_zero_aabb_overlaps(ht, pw, ph);
    for (uint16_t wid : {WidgetId::MUSIC_VOL_UP_STEP, WidgetId::MUSIC_VOL_DOWN_STEP,
                         WidgetId::MUSIC_VOL_MUTE_BTN}) {
      const HitRegion *r = ht.find_by_id(wid);
      LATTER_CHECK(r != nullptr);
      LATTER_CHECK(r->width() + 2 * static_cast<int>(r->hit_pad) >= min_hit);
      LATTER_CHECK(r->height() + 2 * static_cast<int>(r->hit_pad) >= min_hit);
    }
    const auto dp = compute_remote_dpad_geom(pw, ph, pround, pppi, ly.corner_r, pvs, pstat != 0);
    LATTER_CHECK(np.spk_caption_y == dp.hdr_y);
  }

  {
    FrameHitTable ht{};
    const auto sg = compute_music_scrub_geom(pw, ph, pround, pwear, pppi, pcr, pvs, pstat);
    register_music_scrub_hits(ht, sg);
    check_zero_aabb_overlaps(ht, pw, ph);
    for (uint16_t wid : {WidgetId::MUSIC_SCRUB_BAR, WidgetId::MUSIC_SCRUB_STEP_BACK,
                         WidgetId::MUSIC_SCRUB_STEP_FWD, WidgetId::MUSIC_SHUFFLE_BTN,
                         WidgetId::MUSIC_REPEAT_BTN, WidgetId::MUSIC_FAVORITE_BTN}) {
      const HitRegion *r = ht.find_by_id(wid);
      LATTER_CHECK(r != nullptr && r->width() >= min_hit && r->height() >= min_hit);
    }
  }

  for (const uint16_t *wids : {kLibSheetWids, kQueueSheetWids}) {
    HostSurfaceFixture fix_as{};
    frame_hits().clear();
    const auto ag = compute_music_action_sheet_geom(pw, ph, pround, pwear, pppi, 5, pcr, pvs, pstat);
    register_music_action_sheet_hits(frame_hits(), ag, wids);
    render_back_button(fix_as.surf, fix_as.ctx.cx, fix_as.ctx.font_small, ly.back_y, "< Cancel");
    check_zero_aabb_overlaps(frame_hits(), pw, ph, "action_sheet");
    const int max_gap_pad = std::max(0, (ly.slot5_stride - ly.slot5_h - 1) / 2);
    const int expected_row_hit_h =
        (ph <= 520 && pppi >= 255) ? (ly.slot5_h + 2 * max_gap_pad) : min_hit;
    for (int i = 0; i < 5; ++i) {
      const HitRegion *r = frame_hits().find_by_id(wids[i]);
      LATTER_CHECK(r != nullptr && pad_w(r) >= min_hit && pad_h(r) >= expected_row_hit_h);
    }
  }

  {
    FrameHitTable ht{};
    const int c_top = ly.hdr_y + dp_px_for(24, ly.scale_milli);
    const int c_bot = ly.back_y - dp_px_for(26, ly.scale_milli);
    const int dyn_rows = std::clamp(ly.list_rows, 4, kMaxListSlots);
    for (int r = 0; r < dyn_rows; ++r) {
      const auto rg = compute_music_list_row_geom(
          r, dyn_rows, c_top, c_bot, true,
          pw, ph, pround, pwear, pppi);
      LATTER_CHECK(rg.card_w == ly.list_card_w && rg.card_h == ly.list_h);
      register_music_list_row_hits(ht, rg, r, true);
    }
    check_zero_aabb_overlaps(ht, pw, ph);
  }

  {
    HostSurfaceFixture fix{};
    const int vis_slots_self = std::min(np.mode_slot_count, kMusicPeerTabCount);
    const int max_ws_self = std::max(0, kMusicPeerTabCount - vis_slots_self);
    for (int win_start = 0; win_start <= max_ws_self; ++win_start) {
      fix.fill(0U);
      frame_hits().clear();
      register_music_now_playing_hits(frame_hits(), np, true, true, MusicTakeover::NONE);
      ui::mode_bar(fix.surf, SCREEN_CX, kMusicPeerTabCount, win_start, win_start,
                   UiColor::WHITE, UiColor::WHITE,
                   [](Rgb565Surface &, int, int, int, int, UiColor, bool, void *) {});
      check_zero_aabb_overlaps(frame_hits(), SCREEN_W, SCREEN_H);
      for (int i = 0; i < vis_slots_self; ++i) {
        const HitRegion *slot_r =
            frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + i));
        LATTER_CHECK(slot_r != nullptr && slot_r->param == win_start + i);
        LATTER_CHECK(pad_w(slot_r) >= min_hit && pad_h(slot_r) >= min_hit);
      }
      if (win_start > 0 && (np.mode_slot_xs[0] - np.mode_bar_r) >= 8) {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_LEFT) != nullptr);
      }
      if (win_start + vis_slots_self < kMusicPeerTabCount &&
          (SCREEN_W - (np.mode_slot_xs[vis_slots_self - 1] + np.mode_bar_r + 1)) >= 8) {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) != nullptr);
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
    LATTER_CHECK(!step_music_hud_auto_fade(m, 5999U, "Art Only").changed);
    LATTER_CHECK(m.takeover == MusicTakeover::VOLUME);
    LATTER_CHECK(step_music_hud_auto_fade(m, 6000U, "Art Only").changed);
    LATTER_CHECK(m.takeover == MusicTakeover::NONE);

    for (MusicView v : {MusicView::NOW_PLAYING, MusicView::LYRICS}) {
      m = MusicRuntimeState{};
      m.view = v;
      m.hud_active = true;
      m.hud_timer = 1000U;
      LATTER_CHECK(!step_music_hud_auto_fade(m, 60000U, "Art Only", false, /*is_playing=*/false).changed);
      LATTER_CHECK(m.hud_active);
      LATTER_CHECK(!step_music_hud_auto_fade(m, 6999U, "Art Only", false, /*is_playing=*/true).changed);
      LATTER_CHECK(step_music_hud_auto_fade(m, 7000U, "Art Only", false, /*is_playing=*/true).changed);
      LATTER_CHECK(!m.hud_active);
    }
    for (bool ret_lyr : {false, true}) {
      m = MusicRuntimeState{};
      m.view = MusicView::LIBRARY;
      m.return_to_lyrics = ret_lyr;
      m.hud_active = true;
      m.hud_timer = 1000U;
      const auto sp = step_music_hud_auto_fade(m, 11000U, "Art Only", false, /*is_playing=*/false);
      LATTER_CHECK(sp.changed && sp.sprung_back_to_now_playing);
      LATTER_CHECK(m.view == (ret_lyr ? MusicView::LYRICS : MusicView::NOW_PLAYING));
      LATTER_CHECK(m.hud_active);
    }
  }

  {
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
    MockRpcOutbox mbox{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&mbox);
    link_state().ha_connected = true;
    (void)latter_core::emit_music_lyrics_fetch("Midnight City|M83", "media_player.office", 1000U);
    latter_core::emit_media_play_item("media_player.office", "library://track/42", "track", "next", false);
    latter_core::emit_media_queue_play("q_item_7", "media_player.office");
    latter_core::emit_media_seek(20);

    std::string all_rpc;
    for (const auto &f : mbox.published) all_rpc += f;
    LATTER_CHECK(all_rpc.find("\"mode\":\"lyrics_fetch\"") != std::string::npos);
    LATTER_CHECK(all_rpc.find("\"enqueue\":\"next\"") != std::string::npos);
    LATTER_CHECK(all_rpc.find("\"command\":\"queue_play\"") != std::string::npos);
    LATTER_CHECK(all_rpc.find("\"seek_position\":\"20\"") != std::string::npos);

    auto check_single_chunk = [](auto fn, const char *must_have, const char *must_omit) {
      MockRpcOutbox box{};
      latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
      bind_test_rpc_outbox(&box);
      fn();
      reset_test_rpc_outbox();
      LATTER_CHECK(box.published.size() == 1U);
      LATTER_CHECK(box.published[0].find("|{\"s\":") != std::string::npos);
      if (must_have != nullptr) LATTER_CHECK(box.published[0].find(must_have) != std::string::npos);
      if (must_omit != nullptr) LATTER_CHECK(box.published[0].find(must_omit) == std::string::npos);
    };
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_browse(
              "speakers", 1, "", "media_player.pocket_assistant_music", "media_player.garage_hifi",
              "name", "year", "newest", 4, 2000U);
        },
        "\"last_speaker\":\"media_player.garage_hifi\"", "\"album_sort\"");
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_browse(
              "active_queue", 1, "", "media_player.pocket_assistant_music", "media_player.garage_hifi",
              "name", "year", "newest", 4, 2000U);
        },
        "\"mode\":\"active_queue\"", "\"last_speaker\"");
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_browse(
              "album", 1, "", "media_player.pocket_assistant_music", "media_player.garage_hifi",
              "year_desc", "year", "newest", 5, 2000U);
        },
        "\"album_sort\":\"year_desc\"", "\"podcast_sort\"");
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_browse(
              "artist_albums", 1, "Fugazi", "media_player.pocket_assistant_music", "",
              "name", "name", "newest", 5, 2000U);
        },
        "\"artist_album_sort\":\"name\"", "\"album_sort\"");
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_browse(
              "podcast_episodes", 1, "library://podcast/9", "media_player.pocket_assistant_music", "",
              "name", "year", "oldest", 5, 2000U);
        },
        "\"podcast_sort\":\"oldest\"", "\"artist_album_sort\"");
    check_single_chunk(
        []() {
          (void)latter_core::emit_music_lyrics_fetch(
              "Waiting Room|Fugazi", "media_player.pocket_assistant_music", 2000U);
        },
        "\"search\":\"Waiting Room|Fugazi\"", "\"album_sort\"");
    reset_test_rpc_outbox();
  }
}

}  // namespace latter_test
