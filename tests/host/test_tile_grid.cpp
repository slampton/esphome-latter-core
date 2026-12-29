#include "test_harness.h"

namespace latter_test {

namespace {

void test_tile_grid_traits_and_6geom_bezel_invariants() {
  using namespace latter_core;
  using namespace latter_ui;

  struct BoardGeomSpec {
    const char *name;
    int w;
    int h;
    bool round;
    bool wearable;
    int corner_r;
    int ppi;
    int view_scale_pct;
    bool stationary;
    int expected_cols;
    int expected_rows;
  };
  static constexpr BoardGeomSpec kBoards[9] = {
      {"320x480_rect",      320, 480, false, false,   0, 165, 145, false, 2, 3},
      {"410x502_wearable",  410, 502, false, true,  116, 315, 100, false, 2, 3},
      {"466x466_round",     466, 466, true,  false, 233, 266, 100, false, 2, 3},
      {"480x480_square",    480, 480, false, false,  76, 313, 100, false, 2, 3},
      {"720x720_square",    720, 720, false, false,   0, 254, 145, true,  3, 3},
      {"360x360_mini",      360, 360, true,  false, 180, 255, 100, false, 2, 2},
      {"800x480_wide",      800, 480, false, false,   0, 187, 135, true,  4, 2},
      {"1024x600_wide",    1024, 600, false, false,   0, 170, 145, true,  4, 3},
      {"1280x800_tablet",  1280, 800, false, false,   0, 149, 150, true,  4, 3},
  };

  // Extra edge-case trait checks
  static_assert(tile_grid_cols_for(800, 480, false, 266, 0, false) == 4);
  static_assert(tile_grid_rows_for(800, 480, false, 266, 0, false) == 2);
  static_assert(tile_grid_cols_for(360, 360, true, 266, 0, false) == 2);
  static_assert(tile_grid_rows_for(360, 360, true, 266, 0, false) == 2);
  static_assert(tile_grid_cols_for(1280, 800, false, 266, 0, false) == 4);
  static_assert(tile_grid_cols_for(800, 800, true, 266, 0, false) == 2);
  static_assert(tile_grid_rows_for(1024, 600, false, 266, 0, false) == 3);

  for (const auto &b : kBoards) {
    const int cols = tile_grid_cols_for(b.w, b.h, b.round, b.ppi, b.view_scale_pct, b.stationary);
    const int rows = tile_grid_rows_for(b.w, b.h, b.round, b.ppi, b.view_scale_pct, b.stationary);
    LATTER_CHECK(cols == b.expected_cols);
    LATTER_CHECK(rows == b.expected_rows);

    const auto geom = compute_tile_grid_geom(b.w, b.h, b.corner_r, b.round, cols, rows,
                                             b.ppi, b.view_scale_pct, b.stationary);
    const auto ly = compute_panel_layout(b.w, b.h, b.round, b.wearable, b.ppi, b.corner_r, b.view_scale_pct, b.stationary);
    const int min_hit = mm_to_px_for(7.0f, b.ppi);

    LATTER_CHECK(geom.cols == cols && geom.rows == rows);
    LATTER_CHECK(geom.cell_w >= min_hit);
    LATTER_CHECK(geom.cell_h >= min_hit);
    LATTER_CHECK(geom.grid_y > ly.sub_hdr_y);
    LATTER_CHECK(geom.grid_y + geom.grid_h < ly.home_bar_y);

    // Every single valid (col, row, col_span, row_span) tile must stay strictly inside
    // the bezel (inset >= 5 px) on all 4 corners and never overlap distinct cells.
    for (int r = 0; r < rows; ++r) {
      for (int c = 0; c < cols; ++c) {
        for (int rh = 1; rh <= rows - r; ++rh) {
          for (int cw = 1; cw <= cols - c; ++cw) {
            const TileRect tr = tile_grid_cell_rect(geom, c, r, cw, rh);
            LATTER_CHECK(tr.w >= min_hit && tr.h >= min_hit);
            LATTER_CHECK(is_inside_bezel_for(tr.x, tr.y, b.w, b.h, b.round, b.wearable, 5, b.corner_r));
            LATTER_CHECK(is_inside_bezel_for(tr.x + tr.w - 1, tr.y, b.w, b.h, b.round, b.wearable, 5, b.corner_r));
            LATTER_CHECK(is_inside_bezel_for(tr.x, tr.y + tr.h - 1, b.w, b.h, b.round, b.wearable, 5, b.corner_r));
            LATTER_CHECK(is_inside_bezel_for(tr.x + tr.w - 1, tr.y + tr.h - 1, b.w, b.h, b.round, b.wearable, 5, b.corner_r));
          }
        }
      }
    }
  }
}

void test_tile_grid_solver_reflow_and_compaction() {
  using namespace latter_core;

  // 1. Empty input -> 0 placements, 1 page, source page 0
  {
    int8_t src_pages[kTileGridMaxLogicalPages]{};
    const auto res = resolve_tile_grid_layout(nullptr, 0, 3, 3, nullptr, 0, src_pages, kTileGridMaxLogicalPages);
    LATTER_CHECK(res.placement_count == 0 && res.total_pages == 1 && src_pages[0] == 0);
  }

  // 2. Explicit multi-span + collision fallback + auto-flow on 3x3
  {
    TileGridInputItem in[6] = {
        {0, 0, 0, 2, 2, 10},  // Hero 2x2 at (0,0)
        {0, 1, 1, 1, 1, 11},  // Collides with Hero -> defers to first open slot (2,0)
        {0, 2, 1, 1, 2, 12},  // Tall 1x2 at (2,1)
        {-1, -1, -1, 2, 1, 13},  // Auto-flow wide 2x1 -> fits at (0,2)
        {0, 0, 0, 4, 1, 14},  // Oversized span 4x1 collides -> clamped to 3x1, overflows to page 1 (0,0)
        {-1, -1, -1, 1, 1, 15},  // Auto-flow 1x1 -> fits page 1 (0,1) since page 0 is full
    };
    TileGridPlacement out[16]{};
    int8_t src_pages[kTileGridMaxLogicalPages]{};
    const auto res = resolve_tile_grid_layout(in, 6, 3, 3, out, 16, src_pages, kTileGridMaxLogicalPages);
    LATTER_CHECK(res.placement_count == 6 && res.total_pages == 2);
    LATTER_CHECK(src_pages[0] == 0 && src_pages[1] == 0);  // Page 1 spawned by overflow from logical page 0

    auto find_pl = [&](int idx) -> const TileGridPlacement * {
      for (int i = 0; i < res.placement_count; ++i) {
        if (out[i].item_index == idx) return &out[i];
      }
      return nullptr;
    };
    const auto *p10 = find_pl(10);
    const auto *p11 = find_pl(11);
    const auto *p12 = find_pl(12);
    const auto *p13 = find_pl(13);
    const auto *p14 = find_pl(14);
    const auto *p15 = find_pl(15);
    LATTER_CHECK(p10 != nullptr && p10->visual_page == 0 && p10->col == 0 && p10->row == 0 && p10->col_span == 2 && p10->row_span == 2);
    LATTER_CHECK(p11 != nullptr && p11->visual_page == 0 && p11->col == 2 && p11->row == 0 && p11->col_span == 1 && p11->row_span == 1);
    LATTER_CHECK(p12 != nullptr && p12->visual_page == 0 && p12->col == 2 && p12->row == 1 && p12->col_span == 1 && p12->row_span == 2);
    LATTER_CHECK(p13 != nullptr && p13->visual_page == 0 && p13->col == 0 && p13->row == 2 && p13->col_span == 2 && p13->row_span == 1);
    LATTER_CHECK(p14 != nullptr && p14->visual_page == 1 && p14->col == 0 && p14->row == 0 && p14->col_span == 3 && p14->row_span == 1 && p14->source_page == 0);
    LATTER_CHECK(p15 != nullptr && p15->visual_page == 1 && p15->col == 0 && p15->row == 1 && p15->col_span == 1 && p15->row_span == 1);
  }

  // 3. Cross-device 3x3 -> 2x3 reflow + empty logical page compaction + custom title inheritance
  {
    TileGridInputItem in[11]{};
    int k = 0;
    // 9 items on logical page 0 (full 3x3)
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        in[k] = TileGridInputItem{0, static_cast<int8_t>(c), static_cast<int8_t>(r), 1, 1, static_cast<int16_t>(k)};
        ++k;
      }
    }
    // Logical pages 1 and 2 empty; logical page 3 has 2 items
    in[9] = TileGridInputItem{3, 0, 0, 2, 1, 9};
    in[10] = TileGridInputItem{3, 0, 1, 1, 1, 10};

    TileGridPlacement out[16]{};
    int8_t src_pages[kTileGridMaxLogicalPages]{};
    const auto res = resolve_tile_grid_layout(in, 11, 2, 3, out, 16, src_pages, kTileGridMaxLogicalPages);
    // Page 0 keeps cols 0..1 (6 items), col 2 (3 items) overflows to logical page 1 (inheriting source_page=0),
    // logical page 2 stays empty and is compacted away, logical page 3 becomes visual_page 2 (source_page=3).
    LATTER_CHECK(res.placement_count == 11);
    LATTER_CHECK(res.total_pages == 3);
    LATTER_CHECK(src_pages[0] == 0);
    LATTER_CHECK(src_pages[1] == 0);
    LATTER_CHECK(src_pages[2] == 3);

    int vis0_cnt = 0, vis1_cnt = 0, vis2_cnt = 0;
    for (int i = 0; i < res.placement_count; ++i) {
      if (out[i].visual_page == 0) ++vis0_cnt;
      else if (out[i].visual_page == 1) ++vis1_cnt;
      else if (out[i].visual_page == 2) ++vis2_cnt;
    }
    LATTER_CHECK(vis0_cnt == 6 && vis1_cnt == 3 && vis2_cnt == 2);
  }
}

void test_protocol_v1_15col_titles_and_hibernate_v3() {
  using namespace latter_core;

  // 1. JSON shortcut record parsing + partial coordinate auto-flow fallback + span clamping + value_text
  {
    ShortcutItem it{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.kitchen","a":"toggle","l":"Kitchen","i":"mdi:lightbulb","cf":0,"s":1,"bs":"glass","ac":"gold","p":2,"c":1,"r":0,"cs":2,"rs":2,"v":"75%"})",
        it));
    LATTER_CHECK(it.page == 2 && it.col == 1 && it.row == 0 && it.col_span == 2 && it.row_span == 2);
    LATTER_CHECK(it.value_text == "75%");

    // Missing row -> auto-flow (-1,-1,-1) while still honoring explicit span
    ShortcutItem partial{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"switch.coffee","a":"toggle","l":"Coffee","i":"mdi:coffee","cf":0,"s":0,"bs":"inverted","ac":"green","p":1,"c":0,"cs":2,"rs":1})",
        partial));
    LATTER_CHECK(partial.page == -1 && partial.col == -1 && partial.row == -1);
    LATTER_CHECK(partial.col_span == 2 && partial.row_span == 1);
    LATTER_CHECK(partial.value_text.empty());

    // Malformed / missing required keys rejected; minimal JSON object auto-flows 1x1 cleanly
    ShortcutItem minimal{};
    LATTER_CHECK(!parse_shortcut_record("route|app:music||Music||0|-1|glass|primary", minimal));
    LATTER_CHECK(!parse_shortcut_record(R"({"k":"entity","t":""})", minimal));
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:music","l":"Music","bs":"glass","ac":"primary"})", minimal));
    LATTER_CHECK(minimal.page == -1 && minimal.col == -1 && minimal.row == -1 &&
                 minimal.col_span == 1 && minimal.row_span == 1 && minimal.value_text.empty());
  }

  // 2. Multi-chunk shortcuts commit with pinned_page_titles + UTF-8 clamp
  {
    shortcuts_state().clear();
    const std::string p0 =
        R"([{"k":"entity","t":"light.a","a":"toggle","l":"Lamp A","i":"mdi:lamp","s":1,"bs":"glass","ac":"gold","p":0,"c":0,"r":0,"cs":2,"rs":1,"v":"80%"},)"
        R"({"k":"entity","t":"light.b","a":"toggle","l":"Lamp B","i":"mdi:lamp","s":0,"bs":"glass","ac":"default","p":0,"c":0,"r":1,"cs":1,"rs":2}])";
    const std::string p1 =
        R"([{"k":"entity","t":"scene.movie","a":"turn_on","l":"Movie","i":"mdi:movie","s":-1,"bs":"inverted","ac":"primary","p":3,"c":0,"r":0,"cs":2,"rs":2}])";
    const std::string titles =
        R"({"0":"Living Area","3":"Cinema Night Super Long Title Exceeding 24 Bytes","99":"InvalidPage","1":"   "})";

    auto make_chunk = [&](int idx, int cnt, const std::string &pin_json, const std::string &titles_json) {
      std::string d;
      JsonWriter jw(d);
      jw.begin_object();
      jw.kv_int("chunk_index", idx);
      jw.kv_int("chunk_count", cnt);
      jw.key("dock_items");
      jw.val_raw(idx == 0 ? R"([{"k":"route","t":"app:pinned","l":"Pinned"}])" : "[]");
      jw.kv_int("pinned_total", 3);
      jw.key("pinned_items");
      jw.val_raw(pin_json.empty() ? "[]" : pin_json);
      jw.key("pinned_page_titles");
      jw.val_raw(titles_json.empty() ? "{}" : titles_json);
      jw.end_object();
      return build_proto_json_packet(10, 1, d);
    };

    // Chunk 0 stages titles without committing yet
    LATTER_CHECK(!parse_proto_shortcuts_payload(make_chunk(0, 2, p0, titles)));
    LATTER_CHECK(shortcuts_state().pinned_page_titles.empty());
    LATTER_CHECK(shortcuts_state().staged_pinned_page_titles.size() == 2U);

    // Chunk 1 commits atomically
    LATTER_CHECK(parse_proto_shortcuts_payload(make_chunk(1, 2, p1, "")));
    LATTER_CHECK(shortcuts_state().pinned_items.size() == 3U);
    LATTER_CHECK(shortcuts_state().pinned_page_titles.size() == 2U);
    LATTER_CHECK(resolve_pinned_page_title(shortcuts_state(), 0) == "Living Area");
    LATTER_CHECK(resolve_pinned_page_title(shortcuts_state(), 1).empty());
    const std::string_view t3 = resolve_pinned_page_title(shortcuts_state(), 3);
    LATTER_CHECK(!t3.empty() && t3.size() <= 24U && is_valid_utf8(t3));

    // Hardware manifest reports matching grid_cols / grid_rows
    const std::string manifest = build_hardware_manifest_json();
    const int exp_cols = tile_grid_cols_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                            LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int exp_rows = tile_grid_rows_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                            LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    LATTER_CHECK(manifest.find("\"grid_cols\":" + std::to_string(exp_cols)) != std::string::npos);
    LATTER_CHECK(manifest.find("\"grid_rows\":" + std::to_string(exp_rows)) != std::string::npos);
  }

  // 3. HibernateSnapshot v3 round-trip: up to 12 page-0 slots + spans + page-0 title
  {
    reset_hibernate_snapshot_for_test();
    auto &sc = shortcuts_state();
    sc.clear();
    sc.epoch = 20U;
    sc.rev = 2U;
    sc.dock_configured = true;
    sc.live_received = true;
    sc.pinned_page_titles.push_back(PinnedPageTitle{0U, "Desk Controls"});
    // Populate 12 auto-flow items so 4x3 boards store all 12 slots, 3x3 store 9, 2x3 store 6.
    // Give item 0 a 2x1 span on explicit (0,0) when testing spans.
    ShortcutItem wide{};
    wide.kind = ShortcutKind::ENTITY;
    wide.target = "light.main_desk";
    wide.action = "toggle";
    wide.label = "Main Desk";
    wide.icon = "mdi:desk-lamp";
    wide.state = 1;
    wide.page = 0;
    wide.col = 0;
    wide.row = 0;
    wide.col_span = 2;
    wide.row_span = 1;
    sc.pinned_items.push_back(wide);
    for (int i = 1; i < 12; ++i) {
      ShortcutItem it{};
      it.kind = ShortcutKind::ENTITY;
      it.target = "switch.slot_" + std::to_string(i);
      it.action = "toggle";
      it.label = "Slot " + std::to_string(i);
      it.icon = "mdi:toggle-switch";
      it.state = 1;
      sc.pinned_items.push_back(it);
    }

    const SnapshotTimezoneInfo kPstTz{
        28800, 25200, {7200, 0, 1U, 3U, 2U, 0U}, {7200, 0, 1U, 11U, 1U, 0U}, "PST8PDT,M3.2.0,M11.1.0"};
    LATTER_CHECK(save_hibernate_snapshot(&kPstTz));
    sc.clear();
    LATTER_CHECK(load_hibernate_snapshot_if_cold());

    const int cols = effective_tile_grid_cols();
    const int rows = effective_tile_grid_rows();
    // Page 0 holds 1 wide (2 cells) + (cols*rows - 2) 1x1 items = cols*rows - 1 items!
    const size_t expected_pg0 = static_cast<size_t>(cols * rows - 1);
    LATTER_CHECK(sc.pinned_items.size() == expected_pg0);
    LATTER_CHECK(sc.pinned_items[0].target == "light.main_desk");
    LATTER_CHECK(sc.pinned_items[0].page == 0 && sc.pinned_items[0].col == 0 && sc.pinned_items[0].row == 0);
    LATTER_CHECK(sc.pinned_items[0].col_span == 2 && sc.pinned_items[0].row_span == 1);
    LATTER_CHECK(sc.pinned_items[0].state == -1);  // D-085 neutral cold-boot state preserved
    LATTER_CHECK(resolve_pinned_page_title(sc, 0) == "Desk Controls");
  }
}

void test_tile_grid_render_and_horizontal_touch() {
  using namespace latter_core;
  using namespace latter_ui;

  HostSurfaceFixture fix{};
  reset_runtime_state();
  reset_all_proto_rev_guards();
  touch_router() = TouchRouter{};
  edge_bounce().clear();

  auto &eng = touch_engine();
  static std::vector<UiHostCmd> s_cmds;
  s_cmds.clear();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;
  eng.runtime().exec_cmd = +[](UiHostCmd cmd, int, int) { s_cmds.push_back(cmd); };

  auto &rs = runtime_state();
  auto &sc = shortcuts_state();
  sc.clear();
  sc.epoch = 5U;
  sc.rev = 1U;
  sc.dock_configured = true;
  sc.live_received = true;
  sc.pinned_page_titles.push_back(PinnedPageTitle{0U, "Studio Grid"});
  sc.pinned_page_titles.push_back(PinnedPageTitle{1U, "Second Page"});

  // Page 0: mix of 1x1, 2x1 wide, 1x2 tall, plus extra items to verify >6 slot taps on 3x3/4x3
  // and multi-page horizontal navigation across all 6 boards.
  const int cols = effective_tile_grid_cols();
  const int rows = effective_tile_grid_rows();
  const int per_pg = cols * rows;
  for (int i = 0; i < per_pg + 4; ++i) {
    ShortcutItem it{};
    it.kind = ShortcutKind::ENTITY;
    it.target = "light.pin_" + std::to_string(i);
    it.action = "toggle";
    it.label = "Tile " + std::to_string(i);
    it.icon = "mdi:lightbulb";
    it.state = (i % 3 == 0) ? 1 : ((i % 3 == 1) ? 0 : 2);
    it.accent = (i % 2 == 0) ? ShortcutAccent::GOLD : ShortcutAccent::PRIMARY;
    it.badge_style = (i == 0) ? ShortcutBadgeStyle::INVERTED : ShortcutBadgeStyle::GLASS;
    sc.pinned_items.push_back(it);
  }
  LATTER_CHECK(pinned_total_pages() >= 2);

  // 1. Render PageId::PINNED page 0 and verify tiles + CHEVRON_RIGHT (CHEVRON_LEFT disabled on page 0)
  rs.nav.gui_page = PageId::PINNED;
  rs.nav.pinned_menu_page = 0;
  rs.nav.menu_scroll_active = false;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_LEFT) == nullptr);
  const HitRegion *chev_r = frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT);
  LATTER_CHECK(chev_r != nullptr);
  const int min_7mm = mm_to_px(7.0f);
  LATTER_CHECK(chev_r->width() + 2 * static_cast<int>(chev_r->hit_pad) >= min_7mm);
  LATTER_CHECK(chev_r->height() + 2 * static_cast<int>(chev_r->hit_pad) >= min_7mm);

  // On 3x3 (9 slots) / 4x3 (12 slots), verify slots >= 6 exist and dispatch cleanly!
  MockRpcOutbox rpc_box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&rpc_box);
  link_state().ha_connected = true;

  if (per_pg > 6) {
    // Slot 7 has state = 7 % 3 == 1 (off, tappable!)
    const HitRegion *slot7 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::PINNED_CARD_BASE + 7));
    LATTER_CHECK(slot7 != nullptr && slot7->param == 7);
    eng.on_touch_down(slot7->cx(), slot7->cy(), 10000U);
    eng.on_touch_up(10035U);
    std::string wire;
    for (const auto &f : rpc_box.published) wire += f;
    LATTER_CHECK(wire.find("light.pin_7") != std::string::npos);
  }
  reset_test_rpc_outbox();

  // 2. Horizontal swipe RIGHT on page 0 -> boundary edge bounce (Horizontal) & full-frame bounce flag!
  const int swipe_dx = KinematicMetrics::for_ppi(LATTER_PANEL_PPI).swipe_live_px + 14;
  edge_bounce().clear();
  s_cmds.clear();
  eng.on_touch_down(SCREEN_CX - swipe_dx / 2, SCREEN_CY, 12000U);
  eng.on_touch_move(SCREEN_CX + swipe_dx / 2 + 4, SCREEN_CY, 12040U);
  eng.on_touch_up(12060U);
  LATTER_CHECK(!rs.nav.menu_scroll_active);
  LATTER_CHECK(edge_bounce().is_active(PageId::PINNED, GestureAxisLock::Horizontal, 12080U));
  LATTER_CHECK(any_page_horiz_bounce_active(PageId::PINNED, 0, 12080U));
  LATTER_CHECK(!any_dock_anim_active(PageId::PINNED, 0, 12080U));

  // 3. Horizontal swipe LEFT on page 0 -> advances to page 1 via MENU_SCROLL_TRANSITION!
  s_cmds.clear();
  eng.on_touch_down(SCREEN_CX + swipe_dx / 2, SCREEN_CY, 13000U);
  eng.on_touch_move(SCREEN_CX - swipe_dx / 2 - 4, SCREEN_CY, 13040U);
  eng.on_touch_up(13060U);
  LATTER_CHECK(rs.nav.menu_scroll_active);
  LATTER_CHECK(rs.nav.menu_scroll_dir == 1);
  LATTER_CHECK(rs.nav.menu_scroll_target_page == 1);
  LATTER_CHECK(!s_cmds.empty() && s_cmds.back() == UiHostCmd::MENU_SCROLL_TRANSITION);

  // Render mid-scroll horizontal transition cleanly without crashes
  rs.nav.menu_scroll_start_ms = 13060U;
  fix.ctx.now_ms = 13140U;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  // Complete scroll to page 1 and tap CHEVRON_LEFT -> navigates back to page 0!
  rs.nav.menu_scroll_active = false;
  rs.nav.pinned_menu_page = 1;
  fix.ctx.now_ms = 14000U;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const HitRegion *chev_l = frame_hits().find_by_id(WidgetId::CHEVRON_LEFT);
  LATTER_CHECK(chev_l != nullptr);
  s_cmds.clear();
  eng.on_touch_down(chev_l->cx(), chev_l->cy(), 14100U);
  eng.on_touch_up(14135U);
  LATTER_CHECK(rs.nav.menu_scroll_active);
  LATTER_CHECK(rs.nav.menu_scroll_dir == -1);
  LATTER_CHECK(rs.nav.menu_scroll_target_page == 0);

  // 4. Multi-span aspect modes (Hero 2x2, Wide 2x1, Tall 1x2, 1x1) render cleanly with zero hit overlap
  rs.nav.menu_scroll_active = false;
  rs.nav.pinned_menu_page = 0;
  sc.pinned_items.clear();
  auto push_span = [&](const char *lbl, int8_t c, int8_t r, uint8_t cs, uint8_t rs_span, int8_t st) {
    ShortcutItem it{};
    it.kind = ShortcutKind::ENTITY;
    it.target = "light.span_test";
    it.action = "toggle";
    it.label = lbl;
    it.icon = "mdi:home-automation";
    it.state = st;
    it.page = 0;
    it.col = c;
    it.row = r;
    it.col_span = cs;
    it.row_span = rs_span;
    sc.pinned_items.push_back(it);
  };
  if (rows >= 3) {
    push_span("Hero Scene", 0, 0, 2, 2, 1);
    push_span("Wide Bar", 0, 2, 2, 1, 0);
    if (cols >= 3) {
      push_span("Tall Lamp", 2, 0, 1, 2, 1);
      push_span("Unit", 2, 2, 1, 1, 0);
    }
  } else if (cols >= 4) {
    push_span("Hero Scene", 0, 0, 2, 2, 1);
    push_span("Wide Bar", 2, 0, 2, 1, 0);
    push_span("Unit", 2, 1, 1, 1, 1);
  } else {
    push_span("Wide Bar", 0, 0, 2, 1, 1);
    push_span("Unit", 0, 1, 1, 1, 0);
  }
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 0) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 1) != nullptr);

  // 5. Tools Launcher shares the tile-grid renderer, horizontal edge bounce, and >= 16 slot range
  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::LAUNCHER;
  rs.nav.tools_menu_page = 0;
  rs.nav.menu_scroll_active = false;
  persisted_prefs() = PersistedDevicePrefs{};
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::TOOLS, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const HitRegion *tool0 = frame_hits().find_by_id(WidgetId::TOOLS_CARD_BASE + 0);
  LATTER_CHECK(tool0 != nullptr && tool0->param > 0);
  edge_bounce().clear();
  eng.on_touch_down(SCREEN_CX - swipe_dx / 2, SCREEN_CY, 16000U);
  eng.on_touch_move(SCREEN_CX + swipe_dx / 2 + 4, SCREEN_CY, 16040U);
  eng.on_touch_up(16060U);
  LATTER_CHECK(edge_bounce().is_active(PageId::TOOLS, GestureAxisLock::Horizontal, 16080U));
  LATTER_CHECK(any_page_horiz_bounce_active(PageId::TOOLS, 0, 16080U));

  // Tapping a Tools launcher tile launches its subpage
  eng.on_touch_down(tool0->cx(), tool0->cy(), 17000U);
  eng.on_touch_up(17035U);
  LATTER_CHECK(rs.nav.tools_subpage == tool0->param);

  // 6. System Root Menu (system_menu_mode == 0) shares the adaptive tile-grid renderer & horizontal paging
  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
  rs.nav.system_dashboard_page = 0;
  rs.nav.menu_scroll_active = false;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::SYSTEM, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const HitRegion *sys0 = frame_hits().find_by_id(WidgetId::SYSTEM_CARD_BASE + 0);
  LATTER_CHECK(sys0 != nullptr && sys0->param == static_cast<int16_t>(RouteId::SETTINGS_DISPLAY));
  const int sys_total_pages = system_dashboard_page_count();
  if (cols * rows >= system_dashboard_item_count()) {
    LATTER_CHECK(sys_total_pages == 1);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) == nullptr);
  } else {
    LATTER_CHECK(sys_total_pages >= 2);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) != nullptr);
  }

  // Horizontal swipe RIGHT on page 0 -> boundary edge bounce (Horizontal) & full-frame bounce flag
  edge_bounce().clear();
  s_cmds.clear();
  eng.on_touch_down(SCREEN_CX - swipe_dx / 2, SCREEN_CY, 18000U);
  eng.on_touch_move(SCREEN_CX + swipe_dx / 2 + 4, SCREEN_CY, 18040U);
  eng.on_touch_up(18060U);
  LATTER_CHECK(!rs.nav.menu_scroll_active);
  LATTER_CHECK(edge_bounce().is_active(PageId::SYSTEM, GestureAxisLock::Horizontal, 18080U));
  LATTER_CHECK(any_page_horiz_bounce_active(PageId::SYSTEM, 0, 18080U));

  if (sys_total_pages > 1) {
    // Horizontal swipe LEFT on page 0 -> advances to page 1 via MENU_SCROLL_TRANSITION
    s_cmds.clear();
    eng.on_touch_down(SCREEN_CX + swipe_dx / 2, SCREEN_CY, 19000U);
    eng.on_touch_move(SCREEN_CX - swipe_dx / 2 - 4, SCREEN_CY, 19040U);
    eng.on_touch_up(19060U);
    LATTER_CHECK(rs.nav.menu_scroll_active);
    LATTER_CHECK(rs.nav.menu_scroll_dir == 1);
    LATTER_CHECK(rs.nav.menu_scroll_target_page == 1);

    rs.nav.menu_scroll_active = false;
    rs.nav.system_dashboard_page = 1;
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::SYSTEM, 0, 0U, true);
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
    const HitRegion *sys_chev_l = frame_hits().find_by_id(WidgetId::CHEVRON_LEFT);
    LATTER_CHECK(sys_chev_l != nullptr);
    eng.on_touch_down(sys_chev_l->cx(), sys_chev_l->cy(), 19500U);
    eng.on_touch_up(19535U);
    LATTER_CHECK(rs.nav.menu_scroll_active && rs.nav.menu_scroll_dir == -1 && rs.nav.menu_scroll_target_page == 0);

    rs.nav.menu_scroll_active = false;
    rs.nav.system_dashboard_page = 0;
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::SYSTEM, 0, 0U, true);
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
    sys0 = frame_hits().find_by_id(WidgetId::SYSTEM_CARD_BASE + 0);
    LATTER_CHECK(sys0 != nullptr && sys0->param == static_cast<int16_t>(RouteId::SETTINGS_DISPLAY));
  }

  // Tapping Display tile launches SystemMenuMode::DISPLAY
  eng.on_touch_down(sys0->cx(), sys0->cy(), 20000U);
  eng.on_touch_up(20035U);
  LATTER_CHECK(rs.nav.system_menu_mode == SystemMenuMode::DISPLAY);
}

void test_pinned_phase1_subtitles_subpages_and_inspector() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. 15-col value_text parsing (UTF-8 24B clamp), kind="page" parsing, App Dock filtering, & UI sig changes
  {
    ShortcutItem sens{};
    LATTER_CHECK(parse_shortcut_record(
        "{\"k\":\"entity\",\"t\":\"sensor.living_temp\",\"a\":\"none\",\"l\":\"Living Temp\",\"i\":\"mdi:thermometer\",\"s\":-1,\"bs\":\"glass\",\"ac\":\"gold\",\"p\":0,\"c\":0,\"r\":0,\"cs\":1,\"rs\":1,\"v\":\"  72.5\xC2\xB0""F  \"}",
        sens));
    LATTER_CHECK(sens.kind == ShortcutKind::ENTITY && sens.action == "none");
    LATTER_CHECK(sens.value_text == "72.5\xC2\xB0""F");

    // Overlong value_text clamped cleanly on UTF-8 boundary (<= 24 bytes)
    ShortcutItem long_val{};
    LATTER_CHECK(parse_shortcut_record(
        "{\"k\":\"entity\",\"t\":\"sensor.status\",\"a\":\"none\",\"l\":\"Status\",\"s\":-1,\"bs\":\"glass\",\"ac\":\"default\",\"v\":\"1234567890123456789012\xC2\xB0""F_extra\"}",
        long_val));
    LATTER_CHECK(long_val.value_text.size() <= 24U && is_valid_utf8(long_val.value_text));

    // action="inspect" accepted
    ShortcutItem insp{};
    LATTER_CHECK(parse_shortcut_record(
        "{\"k\":\"entity\",\"t\":\"climate.master\",\"a\":\"inspect\",\"l\":\"Master HVAC\",\"i\":\"mdi:thermostat\",\"s\":1,\"bs\":\"glass\",\"ac\":\"primary\",\"p\":0,\"c\":1,\"r\":0,\"cs\":1,\"rs\":1,\"v\":\"71\xC2\xB0""F\"}",
        insp));
    LATTER_CHECK(insp.kind == ShortcutKind::ENTITY && insp.action == "inspect" && insp.value_text == "71\xC2\xB0""F");

    // kind="page": default label ("Page N"), custom label, invalid targets rejected, skipped on App Dock
    ShortcutItem pg_def{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"page","t":"2","i":"mdi:silverware-fork-knife","cf":1,"s":1,"bs":"inverted","ac":"gold","p":0,"c":0,"r":1,"cs":2,"rs":1,"v":"4 lights"})",
        pg_def));
    LATTER_CHECK(pg_def.kind == ShortcutKind::PAGE && pg_def.page_target == 2);
    LATTER_CHECK(pg_def.label == "Page 3" && pg_def.icon == "mdi:silverware-fork-knife");
    LATTER_CHECK(!pg_def.confirm && pg_def.state == -1 && pg_def.value_text == "4 lights");

    ShortcutItem pg_bad{};
    LATTER_CHECK(!parse_shortcut_record(R"({"k":"page","t":"-1","l":"Bad"})", pg_bad));
    LATTER_CHECK(!parse_shortcut_record(R"({"k":"page","t":"32","l":"Bad"})", pg_bad));
    LATTER_CHECK(!parse_shortcut_record(R"({"k":"page","t":"abc","l":"Bad"})", pg_bad));

    std::vector<ShortcutItem> dock_dst{};
    std::vector<ShortcutItem> pin_dst{};
    const std::string mix_blob =
        R"([{"k":"page","t":"1","l":"Kitchen"},{"k":"route","t":"app:music","l":"Music"}])";
    append_shortcut_records_blob(mix_blob, dock_dst, 24U, /*is_pinned_list=*/false);
    append_shortcut_records_blob(mix_blob, pin_dst, 256U, /*is_pinned_list=*/true);
    LATTER_CHECK(dock_dst.size() == 1U && dock_dst[0].kind == ShortcutKind::ROUTE);
    LATTER_CHECK(pin_dst.size() == 2U && pin_dst[0].kind == ShortcutKind::PAGE && pin_dst[0].page_target == 1);

    // compute_shortcuts_ui_sig() reacts to value_text and page_target mutations
    ShortcutsState sig_st{};
    sig_st.epoch = 3U;
    sig_st.rev = 1U;
    sig_st.pinned_items.push_back(sens);
    sig_st.pinned_items.push_back(pg_def);
    const uint32_t s0 = compute_shortcuts_ui_sig(sig_st);
    sig_st.pinned_items[0].value_text = "73.0\xC2\xB0""F";
    const uint32_t s1 = compute_shortcuts_ui_sig(sig_st);
    LATTER_CHECK(s1 != s0);
    sig_st.pinned_items[1].page_target = 3;
    const uint32_t s2 = compute_shortcuts_ui_sig(sig_st);
    LATTER_CHECK(s2 != s1 && s2 != s0);
  }

  // 2. NVS HibernateSnapshot roundtrip for ShortcutKind::PAGE (never persists volatile value_text)
  {
    ShortcutItem src_pg{};
    src_pg.kind = ShortcutKind::PAGE;
    src_pg.page_target = 4;
    src_pg.target = "4";
    src_pg.label = "Upstairs";
    src_pg.icon = "mdi:stairs-up";
    src_pg.badge_style = ShortcutBadgeStyle::INVERTED;
    src_pg.accent = ShortcutAccent::GOLD;
    src_pg.value_text = "3 On";
    src_pg.page = 0;
    src_pg.col = 0;
    src_pg.row = 0;
    src_pg.col_span = 2;
    src_pg.row_span = 1;

    reset_hibernate_snapshot_for_test();
    auto &sc = shortcuts_state();
    sc.clear();
    sc.epoch = 60U;
    sc.rev = 1U;
    sc.dock_configured = true;
    sc.live_received = true;
    sc.pinned_items.push_back(src_pg);
    LATTER_CHECK(save_hibernate_snapshot());

    sc.clear();
    LATTER_CHECK(load_hibernate_snapshot_if_cold());
    LATTER_CHECK(sc.pinned_items.size() == 1U);
    const auto &unpacked = sc.pinned_items[0];
    LATTER_CHECK(unpacked.kind == ShortcutKind::PAGE && unpacked.page_target == 4);
    LATTER_CHECK(unpacked.label == "Upstairs" && unpacked.icon == "mdi:stairs-up");
    LATTER_CHECK(unpacked.badge_style == ShortcutBadgeStyle::INVERTED && unpacked.accent == ShortcutAccent::GOLD);
    LATTER_CHECK(unpacked.col == 0 && unpacked.row == 0 && unpacked.col_span == 2 && unpacked.row_span == 1);
    LATTER_CHECK(unpacked.value_text.empty());

    // Invalid page_target >= kTileGridMaxLogicalPages is skipped safely on encode
    sc.clear();
    sc.epoch = 61U;
    sc.rev = 1U;
    sc.live_received = true;
    ShortcutItem bad_pg = src_pg;
    bad_pg.page_target = static_cast<int8_t>(kTileGridMaxLogicalPages);
    sc.pinned_items.push_back(bad_pg);
    LATTER_CHECK(save_hibernate_snapshot());
    sc.clear();
    LATTER_CHECK(load_hibernate_snapshot_if_cold());
    LATTER_CHECK(sc.pinned_items.empty());
    reset_hibernate_snapshot_for_test();
  }

  // 3. ui::grid_tile subtitle rendering across all 4 aspect layouts (1x1, 2x1, 1x2, 2x2)
  {
    HostSurfaceFixture fix{};
    auto draw_dummy_icon = +[](Rgb565Surface &surf, int ix, int iy, int ir,
                               UiColor col, bool sh, void *) {
      render_mdi_icon(surf, "mdi:lightbulb", ix, iy, std::max(14, 2 * ir), col, sh);
    };
    struct TileCase {
      int w;
      int h;
      uint8_t cs;
      uint8_t rs;
    };
    const int cols = effective_tile_grid_cols();
    const int rows = effective_tile_grid_rows();
    const auto geom = compute_tile_grid_geom(SCREEN_W, SCREEN_H, LATTER_CORNER_R,
                                             LATTER_ROUND_DISPLAY != 0, cols, rows);
    const TileRect r11 = tile_grid_cell_rect(geom, 0, 0, 1, 1);
    const TileRect r21 = tile_grid_cell_rect(geom, 0, 0, std::min(2, cols), 1);
    const TileRect r12 = tile_grid_cell_rect(geom, 0, 0, 1, std::min(2, rows));
    const TileRect r22 = tile_grid_cell_rect(geom, 0, 0, std::min(2, cols), std::min(2, rows));
    const TileCase cases[4] = {
        {r11.w, r11.h, 1, 1},
        {r21.w, r21.h, 2, 1},
        {r12.w, r12.h, 1, 2},
        {r22.w, r22.h, 2, 2},
    };
    for (const auto &tc : cases) {
      fix.fill(0U);
      frame_hits().clear();
      ui::grid_tile(fix.surf, SCREEN_CX, SCREEN_CY, tc.w, tc.h,
                    "Desk Lamp", true, false, fix.ctx.col_gold, fix.ctx.col_white,
                    fix.ctx.font_small, draw_dummy_icon, nullptr,
                    WidgetId::PINNED_CARD_BASE, 0, false, true, tc.cs, tc.rs,
                    /*entity_state=*/1, fix.ctx.font_date, /*subtitle=*/nullptr, false);
      const std::vector<uint16_t> px_no_sub = fix.pixels;
      const HitRegion *h_no_lp = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE);
      LATTER_CHECK(h_no_lp != nullptr && (h_no_lp->flags & kHitLongPress) == 0U);

      fix.fill(0U);
      frame_hits().clear();
      ui::grid_tile(fix.surf, SCREEN_CX, SCREEN_CY, tc.w, tc.h,
                    "Desk Lamp", true, false, fix.ctx.col_gold, fix.ctx.col_white,
                    fix.ctx.font_small, draw_dummy_icon, nullptr,
                    WidgetId::PINNED_CARD_BASE, 0, false, true, tc.cs, tc.rs,
                    /*entity_state=*/1, fix.ctx.font_date, /*subtitle=*/"75%", true);
      LATTER_CHECK(fix.pixels != px_no_sub);
      const HitRegion *h_lp = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE);
      LATTER_CHECK(h_lp != nullptr && (h_lp->flags & kHitLongPress) != 0U);
    }
  }

  // 4. End-to-end touch flow: subpage jump + < Back, action="none", action="inspect" & long-press ->
  //    latter_set_slots hydration (light + climate) -> < Back return to exact Pinned page!
  {
    HostSurfaceFixture fix{};
    reset_runtime_state();
    reset_all_proto_rev_guards();
    home_hub_state() = HomeHubState{};
    touch_router() = TouchRouter{};
    edge_bounce().clear();

    auto &eng = touch_engine();
    eng.runtime() = UiTouchRuntime{};
    eng.runtime().panel_is_on = true;

    MockRpcOutbox rpc_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&rpc_box);
    link_state().ha_connected = true;

    auto &rs = runtime_state();
    auto &sc = shortcuts_state();
    sc.clear();
    sc.epoch = 9U;
    sc.rev = 1U;
    sc.dock_configured = true;
    sc.live_received = true;
    sc.pinned_page_titles.push_back(PinnedPageTitle{0U, "Main"});
    sc.pinned_page_titles.push_back(PinnedPageTitle{3U, "Kitchen"});

    // Page 0: [0] page jump -> logical page 3 ("Kitchen"), [1] read-only sensor (action="none"),
    //         [2] toggleable light (supports long-press inspector), [3] inspectable climate (action="inspect")
    ShortcutItem p_jump{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"page","t":"3","l":"Kitchen","bs":"glass","ac":"gold","p":0,"c":0,"r":0,"cs":1,"rs":1})", p_jump));
    ShortcutItem p_sensor{};
    LATTER_CHECK(parse_shortcut_record(
        "{\"k\":\"entity\",\"t\":\"sensor.temp\",\"a\":\"none\",\"l\":\"Temp\",\"i\":\"mdi:thermometer\",\"s\":-1,\"bs\":\"glass\",\"ac\":\"default\",\"p\":0,\"c\":1,\"r\":0,\"cs\":1,\"rs\":1,\"v\":\"72\xC2\xB0""F\"}",
        p_sensor));
    ShortcutItem p_light{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.office","a":"toggle","l":"Office","i":"mdi:lightbulb","s":1,"bs":"glass","ac":"gold","p":0,"c":0,"r":1,"cs":1,"rs":1,"v":"60%"})",
        p_light));
    ShortcutItem p_clim{};
    LATTER_CHECK(parse_shortcut_record(
        "{\"k\":\"entity\",\"t\":\"climate.office\",\"a\":\"inspect\",\"l\":\"HVAC\",\"i\":\"mdi:thermostat\",\"s\":1,\"bs\":\"glass\",\"ac\":\"primary\",\"p\":0,\"c\":1,\"r\":1,\"cs\":1,\"rs\":1,\"v\":\"71\xC2\xB0""F\"}",
        p_clim));
    // Logical page 3 (compacted to visual page 1): [4] a kitchen light
    ShortcutItem p_kit{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.kitchen","a":"toggle","l":"Island","i":"mdi:lightbulb","s":0,"bs":"glass","ac":"default","p":3,"c":0,"r":0,"cs":1,"rs":1})",
        p_kit));
    sc.pinned_items = {p_jump, p_sensor, p_light, p_clim, p_kit};

    auto render_now = [&](uint32_t ts) {
      fix.ctx.now_ms = ts;
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(rs.nav.gui_page, 0, 0U, true);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
    };

    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;
    rs.nav.pinned_return_page = -1;
    render_now(1000U);

    LATTER_CHECK(can_go_home(rs));
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) == nullptr);

    // Check long-press hit flags: page jump (0) and sensor (1) have NO kHitLongPress; light (2) & climate (3) DO!
    const HitRegion *h_jump = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 0);
    const HitRegion *h_sens = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 1);
    const HitRegion *h_lgt = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 2);
    const HitRegion *h_clim = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 3);
    LATTER_CHECK(h_jump != nullptr && (h_jump->flags & kHitLongPress) == 0U);
    LATTER_CHECK(h_sens != nullptr && (h_sens->flags & kHitLongPress) == 0U);
    LATTER_CHECK(h_lgt != nullptr && (h_lgt->flags & kHitLongPress) != 0U);
    LATTER_CHECK(h_clim != nullptr && (h_clim->flags & kHitLongPress) != 0U);

    // 4a. Tap action="none" sensor -> silent no-op (no RPC, no feedback)
    rpc_box.published.clear();
    rs.nav.pinned_feedback.clear();
    eng.on_touch_down(h_sens->cx(), h_sens->cy(), 2000U);
    eng.on_touch_up(2030U);
    LATTER_CHECK(rpc_box.published.empty());
    LATTER_CHECK(rs.nav.pinned_feedback.empty());
    LATTER_CHECK(rs.nav.gui_page == PageId::PINNED && rs.nav.pinned_menu_page == 0);

    // 4b. Tap ShortcutKind::PAGE tile -> jumps to visual page 1 (logical page 3), shows < Back, hides home pill
    eng.on_touch_down(h_jump->cx(), h_jump->cy(), 3000U);
    eng.on_touch_up(3030U);
    LATTER_CHECK(rs.nav.gui_page == PageId::PINNED);
    LATTER_CHECK(rs.nav.pinned_menu_page == 1);
    LATTER_CHECK(rs.nav.pinned_return_page == 0);
    LATTER_CHECK(!can_go_home(rs));

    render_now(3100U);
    const HitRegion *h_pin_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(h_pin_back != nullptr);

    // Tap < Back on Pinned subpage -> returns to page 0 and restores can_go_home()
    eng.on_touch_down(h_pin_back->cx(), h_pin_back->cy(), 3500U);
    eng.on_touch_up(3530U);
    LATTER_CHECK(rs.nav.gui_page == PageId::PINNED);
    LATTER_CHECK(rs.nav.pinned_menu_page == 0);
    LATTER_CHECK(rs.nav.pinned_return_page == -1);
    LATTER_CHECK(can_go_home(rs));

    // Jump again, then long-press light on subpage 1 -> opens Light Inspector -> hydrate -> < Back returns to page 1!
    render_now(4000U);
    h_jump = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 0);
    LATTER_CHECK(h_jump != nullptr);
    eng.on_touch_down(h_jump->cx(), h_jump->cy(), 4100U);
    eng.on_touch_up(4130U);
    LATTER_CHECK(rs.nav.pinned_menu_page == 1 && rs.nav.pinned_return_page == 0);

    render_now(4200U);
    const HitRegion *h_kit = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 0);
    LATTER_CHECK(h_kit != nullptr && (h_kit->flags & kHitLongPress) != 0U);
    rpc_box.published.clear();
    eng.on_touch_down(h_kit->cx(), h_kit->cy(), 5000U);
    eng.tick(5000U + kinematics::kLongPressHoldMs + 10U);
    eng.on_touch_up(5000U + kinematics::kLongPressHoldMs + 40U);

    LATTER_CHECK(rs.nav.gui_page == PageId::AREA);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    LATTER_CHECK(rs.area.light_insp_entity_id == "light.kitchen");
    LATTER_CHECK(rs.area.light_insp_domain == "light");
    LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::PINNED_APP);
    LATTER_CHECK(rs.nav.shortcut_origin_pinned_page == 1);
    LATTER_CHECK(rs.nav.pinned_return_page == -1);
    std::string rpc_wire;
    for (const auto &f : rpc_box.published) rpc_wire += f;
    LATTER_CHECK(rpc_wire.find("\"s\":\"area_browse\"") != std::string::npos);
    LATTER_CHECK(rpc_wire.find("\"mode\":\"entity\"") != std::string::npos);
    LATTER_CHECK(rpc_wire.find("\"domain_filter\":\"light.kitchen\"") != std::string::npos);

    // Hydrate light via apply_slots_action(mode="area_entity")
    const std::string light_slot =
        R"([{"n":"Island","id":"light.kitchen","t":"light","a":1,"lv":65,"col":"#FF8800","k":3200,"caps":15,"mk":2200,"xk":6500}])";
    bool changed = false;
    LATTER_CHECK(apply_slots_action(0, 1, "kitchen", "area_entity", 1, 1, light_slot, 5700U, false, rs, &changed));
    LATTER_CHECK(changed);
    LATTER_CHECK(rs.area.light_insp_active);
    LATTER_CHECK(rs.area.light_insp_bri_pct == 65);
    LATTER_CHECK(rs.area.light_insp_kelvin == 3200);
    LATTER_CHECK(rs.area.light_insp_caps == 15U);

    // Render Light Inspector and press < Back -> returns straight to Pinned page 1!
    render_now(5800U);
    const HitRegion *h_insp_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(h_insp_back != nullptr);
    eng.on_touch_down(h_insp_back->cx(), h_insp_back->cy(), 6000U);
    eng.on_touch_up(6030U);
    LATTER_CHECK(rs.nav.gui_page == PageId::PINNED);
    LATTER_CHECK(rs.nav.pinned_menu_page == 1);

    // 4c. Tap action="inspect" climate tile on page 0 -> opens Climate Inspector -> hydrates area_climates -> < Back to page 0!
    rs.nav.pinned_menu_page = 0;
    render_now(7000U);
    h_clim = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 3);
    LATTER_CHECK(h_clim != nullptr);
    rpc_box.published.clear();
    eng.on_touch_down(h_clim->cx(), h_clim->cy(), 7100U);
    eng.on_touch_up(7130U);

    LATTER_CHECK(rs.nav.gui_page == PageId::AREA);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    LATTER_CHECK(rs.area.light_insp_entity_id == "climate.office");
    LATTER_CHECK(rs.area.light_insp_domain == "climate");
    LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::PINNED_APP);
    LATTER_CHECK(rs.nav.shortcut_origin_pinned_page == 0);
    rpc_wire.clear();
    for (const auto &f : rpc_box.published) rpc_wire += f;
    LATTER_CHECK(rpc_wire.find("\"domain_filter\":\"climate.office\"") != std::string::npos);

    // Hydrate climate via apply_slots_action(mode="area_entity"):
    // lv=target_temp, k=current_temp, caps=caps, sub=hvac_mode
    const std::string clim_slot =
        R"([{"n":"Office HVAC","id":"climate.office","t":"climate","a":1,"lv":72,"k":74,"caps":79,"sub":"cool"}])";
    changed = false;
    LATTER_CHECK(apply_slots_action(0, 2, "office", "area_entity", 1, 1, clim_slot, 7200U, false, rs, &changed));
    LATTER_CHECK(changed);
    LATTER_CHECK(rs.area.light_insp_active && rs.area.light_insp_bri_pct == 72 && rs.area.light_insp_caps == 79U);
    const ThermostatZoneItem *clim_item = find_climate_item_by_id_const("climate.office");
    LATTER_CHECK(clim_item != nullptr);
    LATTER_CHECK(clim_item->target_temp == 72);
    LATTER_CHECK(clim_item->mode == "cool");
    LATTER_CHECK(std::fabs(clim_item->current_temp - 74.0f) < 0.1f);
    LATTER_CHECK(clim_item->caps == 79U);

    render_now(7300U);
    h_insp_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(h_insp_back != nullptr);
    eng.on_touch_down(h_insp_back->cx(), h_insp_back->cy(), 7500U);
    eng.on_touch_up(7530U);
    LATTER_CHECK(rs.nav.gui_page == PageId::PINNED);
    LATTER_CHECK(rs.nav.pinned_menu_page == 0);

    // FW-23: Jump Page 0 -> Page 1 (visual), open entity inspector from Page 1, tap < Back ->
    // returns to Page 1 with pinned_return_page == 0 preserved (second < Back returns to Page 0).
    rs.nav.pinned_menu_page = 0;
    rs.nav.pinned_return_page = 0;
    rs.nav.pinned_menu_page = 1;
    ShortcutItem insp_tile{};
    insp_tile.kind = ShortcutKind::ENTITY;
    insp_tile.target = "light.desk";
    insp_tile.action = "inspect";
    insp_tile.label = "Desk";
    insp_tile.state = 1;
    sc.pinned_items.push_back(insp_tile);
    render_now(7600U);
    const HitRegion *jump_slot = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE);
    if (jump_slot != nullptr) {
      eng.on_touch_down(jump_slot->cx(), jump_slot->cy(), 7700U);
      eng.on_touch_up(7730U);
      if (rs.nav.gui_page == PageId::AREA) {
        render_now(7800U);
        const HitRegion *ret1 = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
        LATTER_CHECK(ret1 != nullptr);
        eng.on_touch_down(ret1->cx(), ret1->cy(), 7900U);
        eng.on_touch_up(7930U);
        LATTER_CHECK(rs.nav.gui_page == PageId::PINNED);
        LATTER_CHECK(rs.nav.pinned_menu_page == 1);
        LATTER_CHECK(rs.nav.pinned_return_page == 0);
      }
    }

    reset_test_rpc_outbox();
  }
}

void test_pinned_phase2_custom_accent_and_inverted_contrast() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. JSON shortcut wire parsing for valid/invalid #RRGGBB custom accents
  {
    ShortcutItem sky{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.sky","a":"toggle","l":"Sky","i":"mdi:lightbulb","s":1,"bs":"glass","ac":"#38BDF8","p":0,"c":0,"r":0,"cs":1,"rs":1,"v":"90%"})",
        sky));
    LATTER_CHECK(sky.accent == ShortcutAccent::CUSTOM);
    LATTER_CHECK(sky.custom_accent_rgb == 0x38BDF8U);

    ShortcutItem amber{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"route","t":"app:music","l":"Music","bs":"inverted","ac":"#ff6600"})", amber));
    LATTER_CHECK(amber.accent == ShortcutAccent::CUSTOM);
    LATTER_CHECK(amber.custom_accent_rgb == 0xFF6600U);

    ShortcutItem pg_dark{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"page","t":"2","l":"Cinema","i":"mdi:movie","bs":"inverted","ac":"#1E1B4B","p":0,"c":1,"r":0,"cs":1,"rs":1})",
        pg_dark));
    LATTER_CHECK(pg_dark.kind == ShortcutKind::PAGE);
    LATTER_CHECK(pg_dark.accent == ShortcutAccent::CUSTOM);
    LATTER_CHECK(pg_dark.custom_accent_rgb == 0x1E1B4BU);

    // Invalid hex accents fall back cleanly to DEFAULT with custom_accent_rgb == 0U
    const char *const kBadAccents[] = {"#123", "#GGGGGG", "38BDF8", "#1234567", "#"};
    for (const char *bad : kBadAccents) {
      ShortcutItem fb{};
      const std::string rec =
          std::string(R"({"k":"entity","t":"light.test","a":"toggle","l":"Test","i":"mdi:lightbulb","s":1,"bs":"glass","ac":")") +
          bad + "\"}";
      LATTER_CHECK(parse_shortcut_record(rec, fb));
      LATTER_CHECK(fb.accent == ShortcutAccent::DEFAULT);
      LATTER_CHECK(fb.custom_accent_rgb == 0U);
    }
  }

  // 2. compute_shortcuts_ui_sig() reacts to custom_accent_rgb changes on dock & pinned items
  {
    ShortcutsState st{};
    st.epoch = 4U;
    st.rev = 1U;
    ShortcutItem d0{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:music","l":"Music","bs":"glass","ac":"#38BDF8"})", d0));
    ShortcutItem p0{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.desk","a":"toggle","l":"Desk","i":"mdi:lightbulb","s":1,"bs":"inverted","ac":"#1E1B4B","p":0,"c":0,"r":0,"cs":1,"rs":1})",
        p0));
    st.dock_items.push_back(d0);
    st.pinned_items.push_back(p0);

    const uint32_t sig0 = compute_shortcuts_ui_sig(st);
    st.dock_items[0].custom_accent_rgb = 0xFF6600U;
    const uint32_t sig1 = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig1 != sig0);
    st.pinned_items[0].custom_accent_rgb = 0x10B981U;
    const uint32_t sig2 = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig2 != sig1 && sig2 != sig0);
  }

  // 3. HibernateSnapshot TLV roundtrip preserves ShortcutAccent::CUSTOM + exact RGB
  {
    static_assert(kHibernateSnapshotVersion == 2U);

    auto check_roundtrip = [](const ShortcutItem &src) {
      reset_hibernate_snapshot_for_test();
      auto &sc = shortcuts_state();
      sc.clear();
      sc.epoch = 40U;
      sc.rev = 1U;
      sc.dock_configured = true;
      sc.live_received = true;
      sc.pinned_items.push_back(src);
      LATTER_CHECK(save_hibernate_snapshot());
      sc.clear();
      LATTER_CHECK(load_hibernate_snapshot_if_cold());
      LATTER_CHECK(sc.pinned_items.size() == 1U);
      const auto &out = sc.pinned_items[0];
      LATTER_CHECK(out.accent == ShortcutAccent::CUSTOM);
      LATTER_CHECK(out.custom_accent_rgb == src.custom_accent_rgb);
      LATTER_CHECK(out.badge_style == src.badge_style);
      reset_hibernate_snapshot_for_test();
    };

    ShortcutItem r_src{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"weather:moon","l":"Moon","bs":"inverted","ac":"#38BDF8"})", r_src));
    check_roundtrip(r_src);

    ShortcutItem e_src{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.office","a":"toggle","l":"Office","i":"mdi:lightbulb","cf":1,"s":1,"bs":"glass","ac":"#FF6600","p":0,"c":0,"r":0,"cs":1,"rs":1})",
        e_src));
    check_roundtrip(e_src);

    ShortcutItem p_src{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"page","t":"3","l":"Suite","i":"mdi:bed","bs":"inverted","ac":"#2E1065","p":0,"c":0,"r":0,"cs":1,"rs":1})",
        p_src));
    check_roundtrip(p_src);
  }

  // 4. resolve_shortcut_accent_color() & inverted_badge_glyph_color() contrast polarity
  {
    static_assert(inverted_badge_glyph_color(UiColor{0x1E1B4BU}) == kPalWhite);
    static_assert(inverted_badge_glyph_color(UiColor{0x3B0764U}) == kPalWhite);
    static_assert(inverted_badge_glyph_color(UiColor{0x000000U}) == kPalWhite);
    static_assert(inverted_badge_glyph_color(UiColor{0x38BDF8U}) == kChromeShadow);
    static_assert(inverted_badge_glyph_color(UiColor{0xFDE047U}) == kChromeShadow);
    static_assert(inverted_badge_glyph_color(UiColor{0xFFFFFFU}) == kChromeShadow);

    HostSurfaceFixture fix{};
    const UiColor c_sky = ui::resolve_shortcut_accent_color(
        ShortcutAccent::CUSTOM, fix.ctx, fix.ctx.theme_primary, 0x38BDF8U);
    LATTER_CHECK(c_sky == UiColor(0x38, 0xBD, 0xF8));
    const UiColor c_def = ui::resolve_shortcut_accent_color(
        ShortcutAccent::DEFAULT, fix.ctx, fix.ctx.theme_primary);
    LATTER_CHECK(c_def == fix.ctx.theme_primary);
  }

  // 5. Render PageId::PINNED with custom-colored glass tile + custom dark-colored inverted tile
  {
    HostSurfaceFixture fix{};
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &sc = shortcuts_state();
    sc.clear();
    sc.epoch = 12U;
    sc.rev = 1U;
    sc.dock_configured = true;
    sc.live_received = true;

    ShortcutItem t_glass{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.sky","a":"toggle","l":"Sky Lamp","i":"mdi:lightbulb","s":1,"bs":"glass","ac":"#38BDF8","p":0,"c":0,"r":0,"cs":1,"rs":1,"v":"85%"})",
        t_glass));
    ShortcutItem t_dark_inv{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"scene.night","a":"turn_on","l":"Night","i":"mdi:weather-night","s":1,"bs":"inverted","ac":"#1E1B4B","p":0,"c":1,"r":0,"cs":1,"rs":1})",
        t_dark_inv));
    sc.pinned_items = {t_glass, t_dark_inv};

    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;
    rs.nav.menu_scroll_active = false;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> custom_px = fix.pixels;
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 0) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE + 1) != nullptr);

    // Change custom dark inverted tile to a light custom color and confirm pixels differ
    sc.pinned_items[1].custom_accent_rgb = 0xFDE047U;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::PINNED, 0, 0U, true);
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
    LATTER_CHECK(fix.pixels != custom_px);

    // Also render Home Dock with a custom dark inverted orb cleanly
    ShortcutItem d_inv{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"route","t":"app:pinned","l":"Pinned","bs":"inverted","ac":"#1E1B4B"})", d_inv));
    sc.dock_items = {d_inv};
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = 0;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::DOCK_SLOT_BASE + 0) != nullptr);
  }
}

}  // namespace

void run_tile_grid_tests() {
  test_tile_grid_traits_and_6geom_bezel_invariants();
  test_tile_grid_solver_reflow_and_compaction();
  test_protocol_v1_15col_titles_and_hibernate_v3();
  test_tile_grid_render_and_horizontal_touch();
  test_pinned_phase1_subtitles_subpages_and_inspector();
  test_pinned_phase2_custom_accent_and_inverted_contrast();
}

}  // namespace latter_test
