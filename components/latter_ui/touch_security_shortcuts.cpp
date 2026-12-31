// ==============================================================================
// Latter Touch Engine — Security PIN Pad, Alarm/Lock Gating & Shortcut Launch
// (components/latter_ui/touch_security_shortcuts.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_touch_engine.h"
#include "ui_pages.h"
#include "ui_control_grid.h"
#include "hal_panel_power.h"
#include "latter_actions.h"
#include "latter_prof.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

namespace {

void do_execute_alarm_action() {
  auto &ar = runtime_state().area;
  const AlarmPanelItem *panel = home_hub_state().active_alarm();
  const std::string_view ent =
      (panel != nullptr && !panel->entity_id.empty()) ? std::string_view(panel->entity_id)
                                                      : std::string_view("home_hub.alarm");
  latter_core::emit_alarm_action(ar.alarm_service, ar.target_code, ent);
  latter_rpc::secure_zero_string(ar.target_code);
  ar.target_code.clear();
}

void apply_optimistic_area_entity_dispatch(
    const std::string &entity_id, const std::string &action, DeviceRuntimeState &rs) {
  if (entity_id.empty()) return;
  auto &hub = home_hub_state();
  for (auto &item : hub.entries) {
    if (item.entity_id != entity_id) continue;
    if (item.is_lock) {
      if (action == "lock") {
        item.lock_state = LockState::LOCKED;
        ++hub.local_mutation_seq;
      } else if (action == "unlock") {
        item.lock_state = LockState::UNLOCKED;
        ++hub.local_mutation_seq;
      }
    } else {
      if (action == "open_cover") {
        item.garage_state = GarageState::OPEN;
        ++hub.local_mutation_seq;
      } else if (action == "close_cover") {
        item.garage_state = GarageState::CLOSED;
        ++hub.local_mutation_seq;
      }
    }
  }
  auto *slots = rs.area_entity_slots();
  for (size_t i = 0; i < DeviceRuntimeState::kCardSlotsPerPage; ++i) {
    if (slots[i].id != entity_id) continue;
    if (action == "turn_on" || action == "open_cover" || action == "unlock") {
      slots[i].active = true;
    } else if (action == "turn_off" || action == "close_cover" || action == "lock") {
      slots[i].active = false;
    }
  }
}

}  // namespace

void TouchGestureEngine::do_execute_area_action_() {
  auto &ar = runtime_state().area;
  latter_core::emit_area_action(
      ar.target_entity_id, ar.target_action, ar.target_level, ar.active_area_id, ar.target_code);
  latter_rpc::secure_zero_string(ar.target_code);
  ar.target_code.clear();
}

void TouchGestureEngine::apply_optimistic_shortcut_feedback_(const std::string &entity_id,
                                        const std::string &action,
                                        const std::string &label,
                                        DeviceRuntimeState &rs,
                                        uint32_t now_ms) {
  rs.nav.pinned_feedback = label.empty() ? entity_id : label;
  rs.nav.pinned_feedback_ms = (now_ms == 0U) ? 1U : now_ms;
  auto flip_list = [&](std::vector<ShortcutItem> &vec) {
    for (auto &it : vec) {
      if (it.kind != ShortcutKind::ENTITY || it.target != entity_id) continue;
      if (it.state == 0 || it.state == 1) {
        if (action == "toggle" || action == "media_play_pause") {
          it.state = (it.state == 1) ? 0 : 1;
        } else if (action == "turn_on" || action == "open_cover" || action == "open_valve" ||
                   action == "unlock" || action == "open" || action == "start") {
          it.state = 1;
        } else if (action == "turn_off" || action == "close_cover" || action == "close_valve" ||
                   action == "lock" || action == "stop" || action == "return_to_base") {
          it.state = 0;
        }
      }
    }
  };
  flip_list(shortcuts_state().dock_items);
  flip_list(shortcuts_state().pinned_items);
}

bool TouchGestureEngine::open_entity_inspector_from_shortcut_(
    const ShortcutItem &item, ShortcutOrigin origin,
    DeviceRuntimeState &rs, const UiTouchRuntime &rt, uint32_t now_ms) {
  const std::string_view dom = shortcut_entity_domain(item.target);
  if (!is_inspectable_shortcut_entity(item.target)) return false;

  const int saved_pinned_pg = rs.nav.pinned_menu_page;
  const int saved_pinned_ret_pg = rs.nav.pinned_return_page;
  leave_active_app(rs, rt, now_ms, PageId::AREA);
  rs.nav.shortcut_origin = origin;
  if (origin == ShortcutOrigin::PINNED_APP) {
    rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
    rs.nav.shortcut_origin_pinned_return_page = saved_pinned_ret_pg;
  }
  rs.nav.gui_page = PageId::AREA;
  rs.nav.home_subpage = 0;
  rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
  rs.area.browse_mode = "entities";

  light_insp_entity_id() = item.target;
  light_insp_name() = item.label.empty() ? fallback_entity_label_sv(item.target) : item.label;
  light_insp_domain() = std::string(dom);
  light_insp_slot() = -1;
  light_insp_active() = (item.state == 1);
  rs.area.light_insp_caps = 0U;
  rs.area.light_insp_min_kelvin = 2000U;
  rs.area.light_insp_max_kelvin = 6500U;
  rs.area.light_insp_mode = 0;
  rs.area.light_insp_local_edit_ms = 0U;
  if (dom == "switch" || dom == "input_boolean") {
    light_insp_bri_pct() = -1;
  } else if (dom == "climate") {
    const ThermostatZoneItem *ci = find_climate_item_by_id_const(item.target);
    light_insp_bri_pct() = (ci != nullptr && ci->target_temp > 0) ? ci->target_temp : 70;
  } else {
    light_insp_bri_pct() = (item.state == 1) ? 100 : 0;
  }

  (void)latter_core::emit_area_browse_entity(item.target);
  mark_dirty_full();
  rt.schedule_disp();
  return true;
}

void TouchGestureEngine::activate_shortcut_item_(const ShortcutItem &item, ShortcutOrigin origin,
                            DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                            uint32_t now_ms) {
  if (item.kind == ShortcutKind::ROUTE) {
    TouchGestureEngine::launch_shortcut_route_(item.route_id, origin, rs, rt, now_ms);
    return;
  }

  if (item.kind == ShortcutKind::PAGE) {
    if (item.page_target < 0 || item.page_target >= kTileGridMaxLogicalPages) return;
    const auto &sc = shortcuts_state();
    const int cols = effective_tile_grid_cols();
    const int rows = effective_tile_grid_rows();
    int8_t page_sources[kTileGridMaxLogicalPages]{};
    const auto res = resolve_pinned_grid_layout(
        sc, cols, rows, nullptr, 0, page_sources, kTileGridMaxLogicalPages);
    const int total_pages = std::max(1, res.total_pages);
    int target_vp = -1;
    for (int vp = 0; vp < total_pages && vp < kTileGridMaxLogicalPages; ++vp) {
      if (static_cast<int>(page_sources[vp]) == static_cast<int>(item.page_target)) {
        target_vp = vp;
        break;
      }
    }
    if (target_vp < 0) return;
    const int cur_pg = std::clamp(rs.nav.pinned_menu_page, 0, total_pages - 1);
    if (rs.nav.gui_page == PageId::PINNED && target_vp == cur_pg) return;
    if (origin == ShortcutOrigin::PINNED_APP && rs.nav.gui_page == PageId::PINNED) {
      rs.nav.pinned_return_page = cur_pg;
    } else {
      leave_active_app(rs, rt, now_ms, PageId::PINNED);
      rs.nav.pinned_return_page = -1;
    }
    rs.nav.gui_page = PageId::PINNED;
    rs.nav.home_subpage = 0;
    rs.nav.pinned_menu_page = target_vp;
    rs.nav.menu_scroll_active = false;
    mark_dirty_full();
    rt.schedule_disp();
    return;
  }

  if (item.target.empty() || item.action.empty()) return;
  if (item.action == "none") return;
  if (item.state == 2) {
    rs.nav.pinned_feedback = "Unavailable: " + item.label;
    rs.nav.pinned_feedback_ms = (now_ms == 0U) ? 1U : now_ms;
    rt.schedule_disp();
    return;
  }
  if (item.action == "inspect") {
    (void)TouchGestureEngine::open_entity_inspector_from_shortcut_(item, origin, rs, rt, now_ms);
    return;
  }

  const std::string &pol = area_ctx_state().security_pin_policy;
  if (ui::is_perimeter_action_blocked(pol, item.target, item.action, 100)) {
    rs.nav.pinned_feedback = "Blocked by Security Policy";
    rs.nav.pinned_feedback_ms = (now_ms == 0U) ? 1U : now_ms;
    rt.schedule_disp();
    return;
  }
  if (ui::requires_perimeter_pin_prompt(pol, item.target, item.action, 100,
                                        effective_alarm_caps(home_hub_state(), item.target))) {
    rs.nav.pending_shortcut_entity_id = item.target;
    rs.nav.pending_shortcut_action = item.action;
    rs.nav.pending_shortcut_label = item.label;
    ui::pin_pad_open(ui::PinPadTargetKind::SHORTCUT_ACTION, "SECURITY PIN");
    ui::pin_pad_state().last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return;
  }

  if (item.confirm) {
    auto &sc = shortcut_confirm_state();
    sc.open = true;
    sc.opened_ms = (now_ms == 0U) ? 1U : now_ms;
    sc.entity_id = item.target;
    sc.action = item.action;
    build_shortcut_confirm_copy(item, sc.title, sc.line1, sc.line2, sc.verb_btn, sc.is_danger);
    mark_dirty_full();
    rt.schedule_disp();
    return;
  }

  latter_core::emit_shortcut_action(item.target, item.action);
  TouchGestureEngine::apply_optimistic_shortcut_feedback_(item.target, item.action, item.label, rs, now_ms);
  rt.schedule_disp();
}

void TouchGestureEngine::scrub_pin_and_pending_(TouchGestureEngine &eng, DeviceRuntimeState &rs,
                                              bool clear_feedback_and_shortcut) {
  ui::pin_pad_scrub();
  latter_rpc::secure_zero_string(rs.area.target_code);
  rs.area.target_code.clear();
  eng.pending_pin_feedback_.clear();
  eng.pending_doorbell_unlock_ = false;
  if (clear_feedback_and_shortcut) {
    rs.area.action_feedback.clear();
    rs.nav.pending_shortcut_entity_id.clear();
    rs.nav.pending_shortcut_action.clear();
    rs.nav.pending_shortcut_label.clear();
    rs.nav.pending_settings_route = RouteId::NONE;
    rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
  }
}

void TouchGestureEngine::scrub_security_modals(bool schedule_redraw) {
  auto &rs = runtime_state();
  const bool had_modal = ui::pin_pad_state().open || shortcut_confirm_state().open ||
                         pending_doorbell_unlock_ || rs.nav.settings_pin_unlocked;
  TouchGestureEngine::scrub_pin_and_pending_(*this, rs, true);
  shortcut_confirm_state().clear();
  rs.nav.settings_pin_unlocked = false;
  clear_game_drag_state();
  cancel_core_timeout(kTimeoutTouchLongPressId);
  cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
  touch_gesture() = TouchGestureState{};
  if (had_modal) {
    mark_dirty_full();
    if (schedule_redraw) rt_.schedule_disp();
  }
}

bool TouchGestureEngine::handle_pin_pad_tap(int tx, int ty, uint32_t now_ms) {
  auto &st = ui::pin_pad_state();
  if (!st.open) return false;

  auto &rs = runtime_state();
  const HitRegion *hit = frame_hits().hit_test(tx, ty, kHitTap);
  const uint16_t wid = (hit != nullptr) ? hit->widget_id : WidgetId::NONE;
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);
  if (hit != nullptr && (wid == WidgetId::PIN_PAD_CANCEL ||
                         wid == WidgetId::BACK_BUTTON)) {
    if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      TouchGestureEngine::scrub_pin_and_pending_(*this, rs, true);
      if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
        latter_runtime().sync_camera_stream();
      }
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return true;
  }
  if (hit == nullptr) {
    return true;
  }
  if (wid >= WidgetId::PIN_PAD_KEY_BASE &&
      wid <= WidgetId::PIN_PAD_KEY_BASE + 9) {
    if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      ui::pin_pad_press_digit(static_cast<uint8_t>(wid - WidgetId::PIN_PAD_KEY_BASE));
      st.last_activity_ms = now_ms;
      rt_.schedule_disp();
    }
    return true;
  }
  if (wid == WidgetId::PIN_PAD_BACKSPACE) {
    if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      ui::pin_pad_backspace();
      st.last_activity_ms = now_ms;
      rt_.schedule_disp();
    }
    return true;
  }
  if (wid == WidgetId::PIN_PAD_SUBMIT) {
    if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (st.len < ui::PinPadModalState::kMinDigits || st.len > ui::PinPadModalState::kMaxDigits) {
        std::snprintf(st.error_msg, sizeof(st.error_msg), "Enter 4-12 digits");
        st.error_ms = now_ms;
        st.last_activity_ms = now_ms;
        rt_.schedule_disp();
        return true;
      }
      std::string pin_str(st.digits, st.len);
      const auto target = st.target;
      const std::string ok_fb = std::move(pending_pin_feedback_);
      const bool db_unlock = pending_doorbell_unlock_;
      pending_pin_feedback_.clear();
      pending_doorbell_unlock_ = false;
      if (target == ui::PinPadTargetKind::SETTINGS_UNLOCK) {
        const bool sent = latter_core::emit_verify_settings_pin(pin_str);
        latter_rpc::secure_zero_string(pin_str);
        pin_str.clear();
        std::memset(st.digits, 0, sizeof(st.digits));
        st.len = 0;
        st.last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
        if (!sent) {
          const char *err = link_state().ha_connected ? "PIN unavailable" : "HA offline";
          std::snprintf(st.error_msg, sizeof(st.error_msg), "%s", err);
          st.error_ms = (now_ms == 0U) ? 1U : now_ms;
        } else {
          std::snprintf(st.error_msg, sizeof(st.error_msg), "Verifying...");
          st.error_ms = (now_ms == 0U) ? 1U : now_ms;
        }
        mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
      ui::pin_pad_scrub();
      if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
        latter_runtime().sync_camera_stream();
      }
      if (target == ui::PinPadTargetKind::AREA_ACTION) {
        rs.area.target_code = pin_str;
        if (!ok_fb.empty()) rs.area.action_feedback = ok_fb;
        if (db_unlock) {
          cam_intercom_status() =
              (rs.area.target_action == "open_cover") ? "OPENING GARAGE..." : "UNLOCKING...";
          rs.intercom.cam_status_ms = now_ms;
        }
        apply_optimistic_area_entity_dispatch(
            rs.area.target_entity_id, rs.area.target_action, rs);
        rs.area.feedback_timer = now_ms;
        TouchGestureEngine::do_execute_area_action_();
      } else if (target == ui::PinPadTargetKind::ALARM_ACTION) {
        rs.area.target_code = pin_str;
        if (!ok_fb.empty()) rs.area.action_feedback = ok_fb;
        rs.area.feedback_timer = now_ms;
        do_execute_alarm_action();
      } else if (target == ui::PinPadTargetKind::SHORTCUT_ACTION) {
        if (!rs.nav.pending_shortcut_entity_id.empty() && !rs.nav.pending_shortcut_action.empty()) {
          latter_core::emit_shortcut_action(
              rs.nav.pending_shortcut_entity_id, rs.nav.pending_shortcut_action, pin_str);
          TouchGestureEngine::apply_optimistic_shortcut_feedback_(
              rs.nav.pending_shortcut_entity_id, rs.nav.pending_shortcut_action,
              rs.nav.pending_shortcut_label, rs, now_ms);
        }
        rs.nav.pending_shortcut_entity_id.clear();
        rs.nav.pending_shortcut_action.clear();
        rs.nav.pending_shortcut_label.clear();
      }
      latter_rpc::secure_zero_string(pin_str);
      pin_str.clear();
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return true;
  }
  return true;
}

bool TouchGestureEngine::gate_or_dispatch_area_action(const std::string &domain_or_entity,
                                                      const std::string &action, int level,
                                                      const char *pin_prompt, uint32_t now_ms,
                                                      std::string_view success_feedback) {
  auto &rs = runtime_state();
  const std::string &pol = area_ctx_state().security_pin_policy;
  if (ui::is_perimeter_action_blocked(pol, domain_or_entity, action, level)) {
    pending_pin_feedback_.clear();
    const bool was_cam_unlock = pending_doorbell_unlock_ || is_camera_view_active(rs) || rs.alert.active;
    pending_doorbell_unlock_ = false;
    rs.area.action_feedback = "Blocked by Security Policy";
    rs.area.feedback_timer = now_ms;
    if (was_cam_unlock) {
      cam_intercom_status() = "Blocked by Security Policy";
      rs.intercom.cam_status_ms = now_ms;
    }
    rt_.schedule_disp();
    return false;
  }
  rs.area.target_action = action;
  rs.area.target_level = level;
  if (ui::requires_perimeter_pin_prompt(pol, domain_or_entity, action, level)) {
    pending_pin_feedback_ = std::string(success_feedback);
    rs.area.action_feedback.clear();
    ui::pin_pad_open(ui::PinPadTargetKind::AREA_ACTION, pin_prompt);
    ui::pin_pad_state().last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
    if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
      latter_runtime().sync_camera_stream();
    }
    mark_dirty_full();
    rt_.schedule_disp();
    return false;
  }
  pending_pin_feedback_.clear();
  if (!success_feedback.empty()) {
    rs.area.action_feedback = std::string(success_feedback);
  }
  if (pending_doorbell_unlock_) {
    cam_intercom_status() = (action == "open_cover") ? "OPENING GARAGE..." : "UNLOCKING...";
    rs.intercom.cam_status_ms = now_ms;
    pending_doorbell_unlock_ = false;
  }
  apply_optimistic_area_entity_dispatch(rs.area.target_entity_id, action, rs);
  rs.area.feedback_timer = now_ms;
  TouchGestureEngine::do_execute_area_action_();
  rt_.schedule_disp();
  return true;
}

bool TouchGestureEngine::gate_or_dispatch_alarm_action(const std::string &action, uint32_t now_ms,
                                                       std::string_view success_feedback) {
  auto &rs = runtime_state();
  const auto &hub = home_hub_state();
  const AlarmPanelItem *panel = hub.active_alarm();
  const std::string target_ent =
      (panel != nullptr && !panel->entity_id.empty()) ? panel->entity_id : std::string("home_hub.alarm");
  const std::string &pol = area_ctx_state().security_pin_policy;
  if (ui::is_perimeter_action_blocked(pol, target_ent, action, 100)) {
    pending_pin_feedback_.clear();
    rs.area.action_feedback = "Blocked by Security Policy";
    rs.area.feedback_timer = now_ms;
    rt_.schedule_disp();
    return false;
  }
  rs.area.alarm_service = action;
  if (ui::requires_perimeter_pin_prompt(pol, target_ent, action, 100,
                                        effective_alarm_caps(hub, target_ent))) {
    pending_pin_feedback_ = std::string(success_feedback);
    rs.area.action_feedback.clear();
    ui::pin_pad_open(ui::PinPadTargetKind::ALARM_ACTION,
                     (action == "disarm") ? "PIN TO DISARM" : "PIN TO ARM");
    ui::pin_pad_state().last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
    mark_dirty_full();
    rt_.schedule_disp();
    return false;
  }
  pending_pin_feedback_.clear();
  if (!success_feedback.empty()) {
    rs.area.action_feedback = std::string(success_feedback);
  }
  rs.area.feedback_timer = now_ms;
  mark_dirty_full();
  do_execute_alarm_action();
  rt_.schedule_disp();
  return true;
}

bool TouchGestureEngine::gate_or_dispatch_doorbell_unlock(uint32_t now_ms) {
  auto &rs = runtime_state();
  const auto &cs = cameras_state();
  const auto &cams = resolved_camera_records(cs);
  const int cam_cnt = static_cast<int>(cams.size());
  const std::string active_ent =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url);
  const int cam_idx = find_camera_index_by_entity(cams.data(), cam_cnt, active_ent);
  const CameraRecord *cam = (cam_idx >= 0) ? &cams[static_cast<size_t>(cam_idx)] : nullptr;
  if (cam == nullptr || !cam->has_unlock()) {
    return false;
  }
  rs.area.target_entity_id = cam->unlock_entity;
  pending_doorbell_unlock_ = true;
  if (!cam->unlock_is_lock()) {
    return gate_or_dispatch_area_action(
        cam->unlock_entity, "open_cover", 100, "GARAGE DOOR PIN", now_ms, "Opening Garage...");
  }
  return gate_or_dispatch_area_action(
      cam->unlock_entity, "unlock", 100, "UNLOCK DOOR PIN", now_ms, "Unlocking...");
}




}  // namespace latter_ui
