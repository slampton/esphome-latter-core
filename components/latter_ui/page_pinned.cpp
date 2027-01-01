#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_tile_grid.h"
#include "touch_dispatch_internal.h"

#include <algorithm>
#include <string>

namespace latter_ui {
using namespace latter_core;

namespace {

void draw_pinned_tile_icon(Rgb565Surface &it, int ix, int iy, int ir,
                           UiColor icon_c, bool shadow, void *user_ctx) {
  const auto *item = static_cast<const ShortcutItem *>(user_ctx);
  if (item == nullptr) return;
  const int mdi_px = std::max(14, 2 * ir);
  if (item->kind == ShortcutKind::ROUTE) {
    if (!item->icon.empty()) {
      render_mdi_icon(it, item->icon, ix, iy, mdi_px, icon_c, shadow, "mdi:apps");
    } else {
      ui::draw_route_icon(it, item->route_id, ix, iy, ir, icon_c, shadow);
    }
  } else if (item->kind == ShortcutKind::PAGE) {
    const std::string_view slug =
        !item->icon.empty() ? std::string_view(item->icon) : std::string_view("mdi:folder-open");
    render_mdi_icon(it, slug, ix, iy, mdi_px, icon_c, shadow, "mdi:folder-open");
  } else {
    char state_slug_buf[96];
    const std::string_view eff_slug =
        resolve_state_mdi_slug(item->icon, item->state, state_slug_buf, sizeof(state_slug_buf));
    render_mdi_icon(it, eff_slug, ix, iy, mdi_px, icon_c, shadow, "mdi:gesture-tap-button");
  }
}

}  // namespace

void render_pinned_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &sc = shortcuts_state();

  if (sc.pinned_items.empty()) {
    ui::TileGridPageSpec empty_spec{};
    empty_spec.page_id = PageId::PINNED;
    empty_spec.card_widget_base = WidgetId::PINNED_CARD_BASE;
    empty_spec.page_title_upper = "PINNED";
    empty_spec.empty_message = "Add pinned items in Latter Studio";
    empty_spec.has_back_btn = (rs.nav.pinned_return_page >= 0);
    ui::render_tile_grid_page(it, ctx, empty_spec);
    return;
  }

  const int cols = effective_tile_grid_cols();
  const int rows = effective_tile_grid_rows();
  TileGridPlacement *placements = pinned_grid_placements_scratch();
  int8_t page_sources[kTileGridMaxLogicalPages]{};
  const auto layout_res = resolve_pinned_grid_layout(
      sc, cols, rows, placements, static_cast<int>(ShortcutsState::kMaxPinnedItems),
      page_sources, kTileGridMaxLogicalPages);
  const int total_pages = std::max(1, layout_res.total_pages);
  const int cur_pg = std::clamp(rs.nav.pinned_menu_page, 0, total_pages - 1);
  const int active_pg = (rs.nav.menu_scroll_active && total_pages > 1)
                            ? std::clamp(rs.nav.menu_scroll_target_page, 0, total_pages - 1)
                            : cur_pg;

  // Static BSS scratch keeps TileGridEntry[32] off ESPHome's 8 KB loopTask stack.
  static ui::TileGridEntry entries[2 * kTileGridMaxSlotsPerPage]{};
  int entry_count = 0;
  for (int i = 0; i < layout_res.placement_count && entry_count < 2 * kTileGridMaxSlotsPerPage; ++i) {
    const auto &pl = placements[i];
    if (pl.visual_page != cur_pg && (!rs.nav.menu_scroll_active || pl.visual_page != active_pg)) {
      continue;
    }
    if (pl.item_index < 0 || static_cast<size_t>(pl.item_index) >= sc.pinned_items.size()) continue;
    const auto &item = sc.pinned_items[static_cast<size_t>(pl.item_index)];
    const bool is_active = (item.kind == ShortcutKind::ENTITY && item.state == 1);
    const bool is_unavail = (item.kind == ShortcutKind::ENTITY && item.state == 2);
    ui::TileGridEntry e{};
    e.label = item.label.c_str();
    if (item.kind == ShortcutKind::ENTITY) {
      e.subtitle = !item.value_text.empty() ? item.value_text.c_str() : nullptr;
    } else if (item.kind == ShortcutKind::PAGE) {
      if (!item.value_text.empty()) {
        e.subtitle = item.value_text.c_str();
      } else {
        const char *pt_cstr = sc.find_pinned_page_title_cstr(item.page_target);
        e.subtitle = (pt_cstr != nullptr && item.label != pt_cstr) ? pt_cstr : nullptr;
      }
    }
    e.active = is_active;
    e.disabled = is_unavail;
    e.enable_long_press =
        (item.kind == ShortcutKind::ENTITY && !is_unavail && is_inspectable_shortcut_entity(item.target));
    e.state = (item.kind == ShortcutKind::ENTITY) ? item.state : static_cast<int8_t>(-1);
    e.inverted_badge = (item.badge_style == ShortcutBadgeStyle::INVERTED);
    e.has_accent = (item.accent != ShortcutAccent::DEFAULT);
    e.accent_c = ui::resolve_shortcut_accent_color(
        item.accent, ctx, ctx.theme_primary, item.custom_accent_rgb);
    e.text_c = is_unavail ? ctx.col_gray : ctx.col_white;
    e.draw_icon_fn = draw_pinned_tile_icon;
    e.icon_ctx = const_cast<ShortcutItem *>(&item);
    e.widget_param = static_cast<int16_t>(pl.item_index);
    e.col_span = pl.col_span;
    e.row_span = pl.row_span;
    e.col = pl.col;
    e.row = pl.row;
    e.visual_page = pl.visual_page;
    entries[entry_count++] = e;
  }

  const int src_pg = static_cast<int>(page_sources[active_pg]);
  const std::string_view custom_title = resolve_pinned_page_title(sc, src_pg);
  const std::string title_upper =
      custom_title.empty() ? std::string("PINNED") : to_ascii_upper(custom_title);

  const bool show_fb = rs.nav.pinned_feedback_ms > 0U &&
                       is_feedback_active(ctx.now_ms, rs.nav.pinned_feedback_ms,
                                          kPinnedFeedbackDurationMs, rs.nav.pinned_feedback);

  ui::TileGridPageSpec spec{};
  spec.page_id = PageId::PINNED;
  spec.card_widget_base = WidgetId::PINNED_CARD_BASE;
  spec.cur_page = cur_pg;
  spec.total_pages = total_pages;
  spec.page_title_upper = title_upper.c_str();
  spec.empty_message = "Add pinned items in Latter Studio";
  spec.feedback_text = show_fb ? rs.nav.pinned_feedback.c_str() : nullptr;
  spec.has_back_btn = (rs.nav.pinned_return_page >= 0);
  spec.entries = entries;
  spec.entry_count = entry_count;
  ui::render_tile_grid_page(it, ctx, spec);
}

namespace {

class PinnedAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::PINNED; }
  const char *route() const noexcept override { return "app:pinned"; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.nav.pinned_return_page < 0;
  }
  void on_enter(uint32_t) noexcept override {
    auto &rs = runtime_state();
    rs.nav.pinned_menu_page = 0;
    rs.nav.pinned_return_page = -1;
    rs.nav.menu_scroll_active = false;
  }
  void on_exit(uint32_t) noexcept override {
    runtime_state().nav.pinned_return_page = -1;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    uint32_t sig = (shortcuts_state().rev * 0xBF58476DU) ^ (compute_shortcuts_ui_sig() | 1U);
    sig ^= (static_cast<uint32_t>(rs.nav.pinned_menu_page + 1) * 2654435761U);
    sig ^= (static_cast<uint32_t>(rs.nav.pinned_return_page + 2) * 2246822519U);
    return sig | 1U;
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_pinned_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    if (!rs.nav.menu_scroll_active && ev.h_dir != 0 && ev.rt != nullptr) {
      const int total_pages = pinned_total_pages();
      rs.nav.pinned_menu_page = std::clamp(rs.nav.pinned_menu_page, 0, total_pages - 1);
      if (total_pages > 1) {
        const int next_pg = std::clamp(rs.nav.pinned_menu_page + ev.h_dir, 0, total_pages - 1);
        if (next_pg != rs.nav.pinned_menu_page) {
          rs.nav.pinned_return_page = -1;
        }
      }
      return touch_detail::step_anim_h_pager_swipe(
          rs.nav.pinned_menu_page, 0, total_pages - 1, ev.h_dir, PageId::PINNED, ev.now_ms, *ev.rt);
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.pinned_menu_page;
    out_drill = (rs.nav.pinned_return_page >= 0) ? 1 : 0;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    const uint32_t tkey = make_tap_target_key(PageId::PINNED, ev.widget_id, ev.param);
    if (rs.nav.pinned_return_page >= 0 && ev.widget_id == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int total_pages = pinned_total_pages();
        rs.nav.pinned_menu_page = std::clamp(rs.nav.pinned_return_page, 0, std::max(0, total_pages - 1));
        rs.nav.pinned_return_page = -1;
        rs.nav.menu_scroll_active = false;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (!rs.nav.menu_scroll_active && ev.hit != nullptr &&
        (ev.hit->flags & kHitLongPress) != 0U &&
        ev.widget_id >= WidgetId::PINNED_CARD_BASE &&
        ev.widget_id < WidgetId::PINNED_CARD_BASE + 16) {
      touch_gesture().arm_long_press(ev.widget_id, ev.param);
      schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
        touch_engine().tick(touch_detail::now_or_hal_ms(last_user_touch_ms()));
      });
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    if (!rs.nav.menu_scroll_active) {
      const int total_pages = pinned_total_pages();
      if (touch_detail::handle_tile_grid_chevron_tap(
              ev.widget_id, ev.hit, ev.now_ms, PageId::PINNED,
              rs.nav.pinned_menu_page, total_pages, rs, rt)) {
        if (rs.nav.menu_scroll_active) {
          rs.nav.pinned_return_page = -1;
        }
        return true;
      }
      const uint32_t tkey = make_tap_target_key(PageId::PINNED, ev.widget_id, ev.param);
      if (ev.widget_id >= WidgetId::PINNED_CARD_BASE &&
          ev.widget_id < WidgetId::PINNED_CARD_BASE + 16 &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto &sc = shortcuts_state();
        const int idx = static_cast<int>(ev.param);
        if (idx >= 0 && static_cast<size_t>(idx) < sc.pinned_items.size()) {
          const ShortcutItem item_copy = sc.pinned_items[static_cast<size_t>(idx)];
          ev.engine->activate_shortcut_item(item_copy, ShortcutOrigin::PINNED_APP, ev.now_ms);
        }
      }
    }
    return true;
  }
  bool on_long_press(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    if (ev.widget_id >= WidgetId::PINNED_CARD_BASE &&
        ev.widget_id < WidgetId::PINNED_CARD_BASE + 16) {
      const auto &sc = shortcuts_state();
      const int idx = static_cast<int>(ev.param);
      if (idx >= 0 && static_cast<size_t>(idx) < sc.pinned_items.size()) {
        const ShortcutItem item_copy = sc.pinned_items[static_cast<size_t>(idx)];
        if (item_copy.kind == ShortcutKind::ENTITY && item_copy.state != 2) {
          return TouchGestureEngine::open_entity_inspector_from_shortcut_(
              item_copy, ShortcutOrigin::PINNED_APP, runtime_state(), ev.engine->runtime(), ev.now_ms);
        }
      }
    }
    return false;
  }
};

}  // namespace

IApp &pinned_app_module() noexcept {
  static PinnedAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
