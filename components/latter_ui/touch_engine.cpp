// ==============================================================================
// Latter Compiled On-Device Touch, Gesture, Rotary, PIN & Lifecycle Engine
// (components/latter_ui/touch_engine.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_touch_engine.h"
#include "ui_pages.h"
#include "ui_control_grid.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "hal_sleep_pm.h"
#include "latter_actions.h"
#include "latter_prof.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

void remote_dpad_feedback_dirty_band(int &out_y0, int &out_y1) noexcept;
void remote_dpad_ring_dirty_band(int &out_y0, int &out_y1) noexcept;
void remote_volume_dirty_band(int &out_y0, int &out_y1) noexcept;

namespace {

inline constexpr uint32_t kTimeoutRemoteDpadRepeatId = 0x4C410007U;
inline constexpr uint32_t kRemoteDpadRepeatDelayMs = 320U;
inline constexpr uint32_t kRemoteDpadRepeatIntervalMs = 140U;

inline void update_light_inspector_hex(float hue_deg, float sat) {
  const UiColor rgb = hsv_to_rgb(hue_deg / 360.0f, sat, 1.0f);
  char hex_buf[12];
  std::snprintf(hex_buf, sizeof(hex_buf), "#%02X%02X%02X", rgb.r, rgb.g, rgb.b);
  area_color_hex_param() = hex_buf;
}

BrowseSlotItem *find_area_entity_slot_by_id(DeviceRuntimeState &rs, std::string_view entity_id) {
  if (entity_id.empty()) return nullptr;
  BrowseSlotItem *slots = rs.area_entity_slots();
  for (size_t i = 0; i < DeviceRuntimeState::kCardSlotsPerPage; ++i) {
    if (slots[i].id == entity_id) return &slots[i];
  }
  return nullptr;
}

void do_execute_alarm_action() {
  auto &ar = runtime_state().area;
  latter_core::emit_alarm_action(ar.alarm_service, ar.target_code);
  latter_rpc::secure_zero_string(ar.target_code);
  ar.target_code.clear();
}

void apply_optimistic_area_entity_dispatch(
    const std::string &entity_id, const std::string &action, DeviceRuntimeState &rs) {
  if (entity_id.empty()) return;
  auto &hub = home_hub_state();
  for (int i = 0; i < hub.entry_count; ++i) {
    auto &item = hub.entries[i];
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

bool allow_home_swipe_on_ctx_drift(const DeviceRuntimeState &rs,
                                   const TouchGestureState &gest) noexcept {
  return rs.nav.gui_page == gest.start_page &&
         !rs.nav.ota_in_progress && !rs.nav.is_hibernating &&
         rs.nav.display_power_state == 0 &&
         !rs.alert.active && !ui::pin_pad_state().open &&
         !rs.voice.active && !rs.nav.quick_actions_open &&
         can_go_home(rs);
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

void TouchGestureEngine::activate_shortcut_item_(const ShortcutItem &item, ShortcutOrigin origin,
                            DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                            uint32_t now_ms) {
  if (item.kind == ShortcutKind::ROUTE) {
    TouchGestureEngine::launch_shortcut_route_(item.route_id, origin, rs, rt, now_ms);
    return;
  }

  if (item.target.empty() || item.action.empty()) return;
  if (item.state == 2) {
    rs.nav.pinned_feedback = "Unavailable: " + item.label;
    rs.nav.pinned_feedback_ms = (now_ms == 0U) ? 1U : now_ms;
    rt.schedule_disp();
    return;
  }

  const std::string &pol = area_ctx_state().security_pin_policy;
  if (ui::is_perimeter_action_blocked(pol, item.target, item.action, 100)) {
    rs.nav.pinned_feedback = "Blocked by Security Policy";
    rs.nav.pinned_feedback_ms = (now_ms == 0U) ? 1U : now_ms;
    rt.schedule_disp();
    return;
  }
  if (ui::requires_perimeter_pin_prompt(pol, item.target, item.action, 100, effective_alarm_caps())) {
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
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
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
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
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
      rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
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
  const std::string &pol = area_ctx_state().security_pin_policy;
  if (ui::is_perimeter_action_blocked(pol, "home_hub.alarm", action, 100)) {
    pending_pin_feedback_.clear();
    rs.area.action_feedback = "Blocked by Security Policy";
    rs.area.feedback_timer = now_ms;
    rt_.schedule_disp();
    return false;
  }
  rs.area.alarm_service = action;
  if (ui::requires_perimeter_pin_prompt(pol, "home_hub.alarm", action, 100)) {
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
  const auto &ac = area_ctx_state();
  CameraRecord cams[MAX_CAMERA_SLOTS]{};
  const int cam_cnt = parse_cameras_records(ac.cameras_summary, cams, MAX_CAMERA_SLOTS);
  const std::string active_ent =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(ac.cameras_summary, ac.camera_snapshot_url);
  const int cam_idx = find_camera_index_by_entity(cams, cam_cnt, active_ent);
  const CameraRecord *cam = (cam_idx >= 0) ? &cams[cam_idx] : nullptr;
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



int compute_touch_context(const DeviceRuntimeState &rs) noexcept {
  const int gp = rs.nav.gui_page;
  int sub = 0;
  int drill = 0;
  switch (gp) {
    case PageId::HOME:
      sub = rs.nav.home_subpage;
      break;
    case PageId::MUSIC:
      sub = ((static_cast<int>(rs.music.view) & 0x07) << 5) |
            ((static_cast<int>(rs.music.drilldown) & 0x07) << 2) |
            (static_cast<int>(rs.music.takeover) & 0x03);
      if ((rs.music.view == MusicView::LIBRARY &&
           rs.music.drilldown == MusicDrilldown::LIB_LIST) ||
          (rs.music.view == MusicView::TRACK &&
           rs.music.drilldown == MusicDrilldown::TRACK_ALBUM)) {
        for (char ch : rs.music.selected_category_mode) {
          drill = ((drill * 31) + static_cast<unsigned char>(ch)) & 0x7F;
        }
      } else {
        drill = rs.music.mode_bar_win_start & 0x7F;
      }
      break;
    case PageId::GAMES:
      sub = rs.nav.active_game;
      break;
    case PageId::SYSTEM:
      sub = rs.nav.system_menu_mode;
      break;
    case PageId::WEATHER:
      sub = rs.nav.sky_weather_subpage;
      break;
    case PageId::AREA:
      sub = rs.nav.area_subpage;
      drill = ((rs.area.browse_mode == "areas") ? 1 : 0) |
              ((rs.area.more_cat_page & 0x07) << 1);
      break;
    case PageId::REMOTE:
      sub = rs.nav.remote_subpage;
      break;
    case PageId::TOOLS:
      sub = rs.nav.tools_subpage;
      break;
    case PageId::HOME_HUB:
      sub = home_hub_tab();
      drill = (home_hub_state().more_open ? 1 : 0) |
              (rs.intercom.broadcast_dictation_active ? 4 : 0) |
              (((sub == HomeHubTab::INTERCOM ? home_hub_state().broadcast_page
                                             : home_hub_state().entry_page) & 0x0F) << 3);
      break;
    case PageId::TIME:
      sub = rs.nav.time_subpage;
      if (sub == 1 && rs.timers.view_slot > 0) {
        drill = rs.timers.view_slot;
      } else if (sub == 2 && rs.alarms.edit_idx > 0) {
        drill = rs.alarms.edit_idx;
      }
      break;
    case PageId::PINNED:
      sub = rs.nav.pinned_menu_page;
      break;
    case PageId::CALENDAR:
      sub = rs.cal.subpage;
      drill = (rs.cal.drilldown & 0x1F) | (rs.cal.delete_confirm_open ? 0x40 : 0);
      break;
    case PageId::CAMERAS:
      sub = rs.cameras.tab;
      drill = (rs.cameras.hud_active ? 1 : 0) |
              (rs.cameras.quick_reply_open ? 2 : 0) |
              (((rs.cameras.quick_reply_open ? rs.cameras.quick_reply_page
                                             : rs.cameras.grid_page) & 0x07) << 2);
      break;
    default:
      break;
  }
  if (rs.nav.shortcut_confirm.open) {
    drill = (drill & 0x7F) | 0x80;
  }
  int ctx = ((gp & 0xFF) << 16) | ((sub & 0xFF) << 8) | (drill & 0xFF);
  if (rs.nav.quick_actions_open) ctx |= (1 << 24);
  if (rs.nav.display_power_state != 0) ctx |= (1 << 25);
  if (rs.nav.ota_in_progress || rs.nav.is_hibernating) ctx |= (1 << 26);
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) ctx |= (1 << 27);
  if (rs.voice.active || rs.voice.tts_received || !rs.voice.status_text.empty()) ctx |= (1 << 28);
  if (ui::pin_pad_state().open) ctx |= (1 << 29);
  if (rs.alert.active) ctx |= (1 << 30);
  return ctx;
}

void arm_remote_dpad_repeat_timeout() noexcept {
  schedule_core_timeout(kTimeoutRemoteDpadRepeatId, kRemoteDpadRepeatDelayMs, []() {
    const uint32_t h = hal_millis_now();
    touch_engine().tick((h != 0U) ? h : last_user_touch_ms());
  });
}

bool step_remote_volume_auto_return(uint32_t now_ms, bool touch_active) noexcept {
  auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::REMOTE ||
      rs.nav.remote_subpage != RemoteSubpage::VOLUME ||
      touch_active ||
      rs.remote.vol_subpage_enter_ms == 0U) {
    return false;
  }
  const uint32_t elapsed = static_cast<uint32_t>(now_ms - rs.remote.vol_subpage_enter_ms);
  if (elapsed >= 0x80000000U || elapsed < 5000U) {
    return false;
  }
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  rs.remote.vol_subpage_enter_ms = 0U;
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  const int bar_count = remote_mode_bar_count(rs);
  if (vis_cap < bar_count) {
    rs.remote.mode_bar_win_start = 0;
  } else {
    rs.remote.mode_bar_win_start =
        latter_core::get_mode_bar_start_index(bar_count, rs.remote.mode_bar_win_start, vis_cap);
  }
  mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
  mark_dirty_full();
  return true;
}

TouchGestureEngine &touch_engine() {
  static TouchGestureEngine s_engine;
  return s_engine;
}

void TouchGestureEngine::on_touch_down(int tx, int ty, uint32_t now_touch) {
  cancel_core_timeout(kTimeoutTouchLongPressId);
  cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
  if (!TouchGestureEngine::allow_active_touch_down_(*this, tx, ty, now_touch)) {
    return;
  }

  auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::REMOTE) {
    rs.remote.mode_bar_win_start = 0;
  }
  const auto &prefs = persisted_prefs();
  const TouchPt touch{tx, ty};

  auto &gest = touch_gesture();
  clear_ui_focus();
  gest.begin(touch.x, touch.y, now_touch, rs.nav.gui_page, compute_touch_context(rs));
  wheel_drag_dirty_ = false;
  last_user_touch_ms() = now_touch;

  if (TouchGestureEngine::handle_down_takeovers_(*this, touch.x, touch.y, now_touch)) {
    return;
  }

  const auto &ly = layout();
  const HitRegion *hit = frame_hits().hit_test(touch.x, touch.y, kHitTap);
  const uint16_t wid = (hit != nullptr) ? hit->widget_id : WidgetId::NONE;
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (wid == WidgetId::BACK_BUTTON) {
    gest.active = false;
  }

  music_scroll_last_y_ = touch.y;

  // Universal bottom-edge swipe-up home guard ([HOME PREDICATE]):
  // Empty bezel returns early, while bottom widgets (e.g. ui::mode_bar slots overlapping
  // home_zone_y) still arm kHitLongPress; upward swipe > tap_slop_px cancels it cleanly.
  if (can_go_home(rs) && wid == WidgetId::NONE && touch.y >= ly.home_zone_y()) {
    return;
  }

  if (rs.nav.gui_page == PageId::CLOCK) {
    if (touch.y <= ly.top_edge_zone_y()) return;
    if (prefs.home_screen_enabled && touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.nav.gui_page = PageId::HOME;
      rs.nav.home_subpage = 0;
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return;
  }

  if (rs.nav.gui_page == PageId::HOME) {
    if (wake_greeting_latched() || rs.nav.wake_greeting_pending) {
      dismiss_wake_greeting();
      rt_.schedule_disp();
    }
    if (rs.nav.home_subpage == 2) {
      int act_count = 0;
      std::vector<HomeActivityItem> act_fallback;
      (void)TouchGestureEngine::resolve_home_activities_(now_touch, rs, prefs, rt_, act_count, act_fallback);
      if (wid == WidgetId::BACK_BUTTON) {
        if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          rs.nav.home_subpage = 0;
          home_activity_overlay_page() = 0;
          mark_dirty_full();
          rt_.schedule_disp();
        }
        return;
      }
      if (wid == WidgetId::CHEVRON_UP &&
          touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_SCROLL, tkey)) {
        gest.active = false;
        home_activity_overlay_page() = std::max(0, home_activity_overlay_page() - 1);
        rt_.schedule_disp();
        return;
      }
      if (wid == WidgetId::CHEVRON_DOWN &&
          touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_SCROLL, tkey)) {
        gest.active = false;
        const int per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
        const int max_pg = std::max(0, (act_count - 1) / per_pg);
        home_activity_overlay_page() = std::min(max_pg, home_activity_overlay_page() + 1);
        rt_.schedule_disp();
      }
    }
    return;
  }

  if (rs.nav.gui_page == PageId::MUSIC) {
    if (rs.music.takeover == MusicTakeover::VOLUME) {
      rs.music.takeover_interacted_ms = (now_touch == 0U) ? 1U : now_touch;
      rs.music.hud_timer = now_touch;
      if (wid == WidgetId::MUSIC_VOL_UP_STEP || wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
        gest.pressed_wid = wid;
        gest.arm_repeat(wid);
        arm_remote_dpad_repeat_timeout();
        if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_RAPID, tkey)) {
          TouchGestureEngine::do_music_step_volume_(
              (wid == WidgetId::MUSIC_VOL_UP_STEP) ? 1 : -1, rt_, now_touch);
        } else {
          int vy0 = 0, vy1 = SCREEN_H - 1;
          music_volume_dirty_band(vy0, vy1);
          rt_.schedule_band_disp(vy0, vy1);
        }
        return;
      }
      if (hit != nullptr && (hit->flags & kHitLongPress) != 0U) {
        gest.arm_long_press(wid, hit->param);
        schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
          touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
        });
        if (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
          rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
        }
      }
      return;
    }
    if (rs.music.takeover != MusicTakeover::NONE) {
      rs.music.takeover_interacted_ms = (now_touch == 0U) ? 1U : now_touch;
      if (wid == WidgetId::BACK_BUTTON) {
        if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          (void)TouchGestureEngine::handle_music_back_step_(rs, rt_, now_touch);
        }
        return;
      }
      return;
    }
    if (wid == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        (void)TouchGestureEngine::handle_music_back_step_(rs, rt_, now_touch);
      }
      return;
    }
    if (hit != nullptr && (hit->flags & kHitLongPress) != 0U) {
      gest.arm_long_press(wid, hit->param);
      schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
        touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
      });
      if (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
        rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
      }
    }
    return;
  }

  if (rs.nav.gui_page == PageId::HOME_HUB && home_hub_state().more_open &&
      wid == WidgetId::BACK_BUTTON) {
    if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      home_hub_state().more_open = false;
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return;
  }

  if (rs.nav.gui_page == PageId::AREA) {
    const bool in_area_picker = (rs.nav.area_subpage == AreaSubpage::PICKER ||
                                 rs.area.browse_mode == "areas");
    if ((rs.nav.area_subpage > 0 || in_area_picker) && wid == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (in_area_picker && rs.area.active_area_id.empty()) {
          if (!prefs.home_screen_enabled && is_on_anchor_root(rs, prefs)) return;
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          if (rs.area.browse_mode == "areas") {
            rs.area.browse_mode = "entities";
          }
          navigate_home(now_touch);
          return;
        }
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
        if (rs.area.browse_mode == "areas") {
          rs.area.browse_mode = "entities";
        }
        if (in_area_picker && TouchGestureEngine::return_from_shortcut_origin_(rs, rt_, now_touch)) return;
        mark_dirty_full();
        rt_.schedule_disp();
      }
      return;
    }
    if (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
      const std::string &idom = light_insp_domain();
      if (idom == "climate") return;
      if (idom == "cover" || idom == "fan") {
        if (wid >= WidgetId::ENTITY_PRESET_BASE && wid < WidgetId::ENTITY_PRESET_BASE + 4 &&
            touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_RAPID, tkey)) {
          gest.active = false;
          rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
          const int pct = std::clamp(static_cast<int>(hit->param), 0, 100);
          light_insp_bri_pct() = pct;
          light_insp_active() = (pct > 0);
          const int sl_i = light_insp_slot();
          if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
            rs.area_entity_slots()[sl_i].level = pct;
            rs.area_entity_slots()[sl_i].active = (pct > 0);
          }
          rs.area.target_entity_id = light_insp_entity_id();
          if (pct == 0) {
            rs.area.target_action = (idom == "cover") ? "close_cover" : "turn_off";
            rs.area.target_level = 0;
          } else if (pct >= 100 && idom == "cover") {
            rs.area.target_action = "open_cover";
            rs.area.target_level = 100;
          } else {
            rs.area.target_action = "set_level";
            rs.area.target_level = pct;
          }
          rs.area.feedback_timer = now_touch;
          TouchGestureEngine::do_execute_area_action_();
          rt_.schedule_disp();
          return;
        }
        if (wid == WidgetId::LIGHT_BRI_SLIDER) {
          rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
          const int raw_b = static_cast<int>(hit->norm_x(touch.x) * 100.0f);
          light_insp_bri_pct() = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
          light_insp_active() = (light_insp_bri_pct() > 0);
          rt_.schedule_disp();
        }
        return;
      }
      const int min_k = std::clamp(static_cast<int>(rs.area.light_insp_min_kelvin), 1500, 9000);
      const int max_k = std::max(min_k + 200, std::clamp(static_cast<int>(rs.area.light_insp_max_kelvin), 1700, 10000));
      if (wid == WidgetId::LIGHT_POWER_BTN && touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        const bool is_binary_insp =
            (light_insp_domain() == "switch" || light_insp_domain() == "input_boolean") ||
            (light_insp_domain() == "light" && rs.area.light_insp_caps == 0U && light_insp_bri_pct() < 0);
        const bool next_on = is_binary_insp
                                 ? !light_insp_active()
                                 : !(light_insp_active() && light_insp_bri_pct() > 0);
        rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
        light_insp_active() = next_on;
        if (!is_binary_insp && next_on && light_insp_bri_pct() <= 0) {
          light_insp_bri_pct() = 50;
        }
        if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
          sl->active = next_on;
          if (!is_binary_insp) {
            if (!next_on && sl->level >= 0) sl->level = 0;
            else if (next_on && sl->level == 0) sl->level = light_insp_bri_pct();
          }
        }
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = next_on ? "turn_on" : "turn_off";
        rs.area.target_level = is_binary_insp ? (next_on ? 100 : 0) : (next_on ? light_insp_bri_pct() : 0);
        rs.area.target_code.clear();
        rs.area.feedback_timer = now_touch;
        TouchGestureEngine::do_execute_area_action_();
        mark_dirty_full();
        rt_.schedule_disp();
        return;
      }
      if (wid >= WidgetId::LIGHT_SWATCH_BASE && wid < WidgetId::LIGHT_SWATCH_BASE + 4 &&
          touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        const int sw_i = static_cast<int>(wid - WidgetId::LIGHT_SWATCH_BASE);
        const uint16_t caps = area_light_insp_effective_caps(rs.area.light_insp_caps);
        const bool has_ct = (caps & kLightCapColorTemp) != 0U;
        rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
        light_insp_active() = true;
        if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
        rs.area.target_entity_id = light_insp_entity_id();
        if (has_ct) {
          static constexpr int kTargets[4] = {2200, 2700, 4000, 6000};
          const int span_k = min_k + ((max_k - min_k) * sw_i) / 3;
          const int k_val = std::clamp((kTargets[sw_i] >= min_k && kTargets[sw_i] <= max_k) ? kTargets[sw_i] : span_k,
                                       min_k, max_k);
          light_insp_kelvin() = k_val;
          if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
            sl->active = true;
            sl->kelvin = k_val;
            sl->has_color = false;
          }
          rs.area.target_action = "set_kelvin";
          rs.area.target_level = k_val;
          rs.area.target_code.clear();
        } else {
          static constexpr const char *kColorHexes[4] = {"#FFB347", "#FF6B6B", "#48CAE4", "#9B5DE5"};
          const uint32_t rgb24 = parse_hex_rgb_u24(kColorHexes[sw_i], 0xFFB347U);
          float hue = 35.0f, sat = 0.85f;
          rgb24_to_hsv(rgb24, hue, sat);
          light_insp_hue_deg() = hue;
          light_insp_sat() = sat;
          area_color_hex_param() = kColorHexes[sw_i];
          if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
            sl->active = true;
            sl->has_color = true;
            sl->color_rgb = rgb24;
          }
          rs.area.target_action = "set_color";
          rs.area.target_level = -1;
          rs.area.target_code = kColorHexes[sw_i];
        }
        rs.area.feedback_timer = now_touch;
        TouchGestureEngine::do_execute_area_action_();
        mark_dirty_full();
        rt_.schedule_disp();
        return;
      }
      if (wid == WidgetId::LIGHT_COLOR_BTN && touch_router().allow_tap(now_touch, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        light_insp_mode() = (light_insp_mode() == 0) ? 1 : 0;
        mark_dirty_full();
        rt_.schedule_disp();
        return;
      }
      if (wid == WidgetId::COLOR_WHEEL_RING) {
        const auto wg = area_light_insp_wheel_geom(rs.area.light_insp_caps);
        float hue = 0.0f, sat = 1.0f;
        if (ui::hsv_wheel_pick(touch.x, touch.y, wg, hue, sat)) {
          gest.axis_lock = GestureAxisLock::Slider;
          gest.tap_cancelled = true;
          wheel_drag_dirty_ = true;
          rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
          light_insp_active() = true;
          if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
          light_insp_hue_deg() = hue;
          light_insp_sat() = sat;
          update_light_inspector_hex(hue, sat);
          const int r_out = (wg.max_r_px > 0) ? wg.max_r_px : dp_px(wg.outer_r_466);
          rt_.schedule_band_disp(std::max(0, wg.cy - r_out - 14), std::min(SCREEN_H - 1, wg.cy + r_out + 14));
        }
        return;
      }
      if (wid == WidgetId::LIGHT_TEMP_SLIDER) {
        rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
        const int raw_k = min_k +
            static_cast<int>(hit->norm_x(touch.x) * static_cast<float>(max_k - min_k));
        light_insp_kelvin() = std::clamp(((raw_k + 50) / 100) * 100, min_k, max_k);
        rt_.schedule_slider_band_disp(*hit);
        return;
      }
      if (wid == WidgetId::LIGHT_BRI_SLIDER) {
        rs.area.light_insp_local_edit_ms = (now_touch == 0U) ? 1U : now_touch;
        const int raw_b = static_cast<int>(hit->norm_x(touch.x) * 100.0f);
        light_insp_bri_pct() = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
        light_insp_active() = (light_insp_bri_pct() > 0);
        rt_.schedule_slider_band_disp(*hit);
      }
    }
    return;
  }

  if (TouchGestureEngine::handle_down_cameras_games_(*this, touch.x, touch.y, now_touch, wid) ||
      TouchGestureEngine::handle_down_system_tools_(*this, touch.x, touch.y, now_touch, hit, wid, tkey) ||
      TouchGestureEngine::handle_down_time_cal_(*this, touch.x, touch.y, now_touch, hit, wid, tkey)) {
    return;
  }
}

void TouchGestureEngine::on_touch_up(uint32_t now_rel) {
  game_input().release_held();
  auto &gest = touch_gesture();
  if (!gest.active) {
    snake_drag_active_ = false;
    return;
  }

  const uint64_t rel_t0_us = profiler_enabled() ? prof_now_us() : 0ULL;
  auto &rs = runtime_state();

  const auto &ly = layout();
  const int dx = gest.last_x - gest.start_x;
  const int dy = gest.last_y - gest.start_y;
  const TouchPt tp{gest.last_x, gest.last_y};
  const HitRegion *start_slider = frame_hits().hit_test(gest.start_x, gest.start_y, kHitHorizSlider);
  const int cur_ctx = compute_touch_context(rs);

  if (cur_ctx == gest.start_context && rs.nav.quick_actions_open) {
    TouchGestureEngine::handle_quick_actions_release_(*this, now_rel, start_slider);
  } else if (cur_ctx == gest.start_context) {
    if (!gest.swipe_committed && start_slider != nullptr) {
      if (start_slider->widget_id == WidgetId::MUSIC_SCRUB_BAR &&
          rs.nav.gui_page == PageId::MUSIC && rs.music.takeover == MusicTakeover::SCRUB) {
        rs.music.takeover_interacted_ms = (now_rel == 0U) ? 1U : now_rel;
        auto &ms = media_state();
        const float dur = ms.duration;
        if (!std::isnan(dur) && dur > 0.0f) {
          const float next_pos = start_slider->norm_x(tp.x) * dur;
          rs.music.note_opt_position(ms, next_pos, now_rel);
          media_seek_absolute(now_rel);
          rt_.schedule_disp();
        }
        gest.tap_cancelled = true;
      } else if (start_slider->widget_id == WidgetId::LIGHT_TEMP_SLIDER &&
                 rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
        const int min_k = std::clamp(static_cast<int>(rs.area.light_insp_min_kelvin), 1500, 9000);
        const int max_k = std::max(min_k + 200, std::clamp(static_cast<int>(rs.area.light_insp_max_kelvin), 1700, 10000));
        const int raw_k = min_k +
            static_cast<int>(start_slider->norm_x(tp.x) * static_cast<float>(max_k - min_k));
        light_insp_kelvin() = std::clamp(((raw_k + 50) / 100) * 100, min_k, max_k);
        rs.area.light_insp_local_edit_ms = (now_rel == 0U) ? 1U : now_rel;
        light_insp_active() = true;
        if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
        if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
          sl->kelvin = light_insp_kelvin();
          sl->active = true;
          sl->has_color = false;
        }
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = "set_kelvin";
        rs.area.target_level = light_insp_kelvin();
        rs.area.target_code.clear();
        rs.area.feedback_timer = now_rel;
        TouchGestureEngine::do_execute_area_action_();
        gest.tap_cancelled = true;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (start_slider->widget_id == WidgetId::LIGHT_BRI_SLIDER &&
                 rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
        const std::string &idom = light_insp_domain();
        const int raw_b = static_cast<int>(start_slider->norm_x(tp.x) * 100.0f);
        const int pct = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
        light_insp_bri_pct() = pct;
        if (idom == "light" || idom == "cover" || idom == "fan") {
          light_insp_active() = (pct > 0);
          rs.area.light_insp_local_edit_ms = (now_rel == 0U) ? 1U : now_rel;
        }
        if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
          sl->level = pct;
          sl->active = (pct > 0);
        } else {
          const int sl_i = light_insp_slot();
          if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
            rs.area_entity_slots()[sl_i].level = pct;
            rs.area_entity_slots()[sl_i].active = (pct > 0);
          }
        }
        rs.area.target_entity_id = light_insp_entity_id();
        if (pct == 0 && (idom == "light" || idom == "cover" || idom == "fan")) {
          rs.area.target_action = (idom == "cover") ? "close_cover" : "turn_off";
          rs.area.target_level = 0;
        } else if (pct >= 100 && idom == "cover") {
          rs.area.target_action = "open_cover";
          rs.area.target_level = 100;
        } else {
          rs.area.target_action = "set_level";
          rs.area.target_level = pct;
        }
        rs.area.target_code.clear();
        rs.area.feedback_timer = now_rel;
        TouchGestureEngine::do_execute_area_action_();
        gest.tap_cancelled = true;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (start_slider->widget_id == WidgetId::SYS_BRI_SLIDER &&
                 rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::DISPLAY) {
        if (gest.axis_lock == GestureAxisLock::Slider) {
          const auto &prefs = persisted_prefs();
          const auto bri = resolve_active_brightness_target(
              prefs, weather_state().sun_state, rt_.time_valid,
              rt_.time_valid ? rt_.time_hour : 12,
              area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
          const int next_pct = std::clamp(
              1 + static_cast<int>(std::lround(start_slider->norm_x(tp.x) * 99.0f)), 1, 100);
          if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
              bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
            rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
          } else {
            const UiNumberId nid = TouchGestureEngine::brightness_number_id_for_kind_(bri.kind);
            rt_.set_num_val(nid, static_cast<float>(next_pct));
          }
          rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
          rt_.schedule_disp();
          gest.tap_cancelled = true;
        } else {
          (void)try_commit_kinematic_swipe_(true, now_rel);
        }
      } else if (start_slider->widget_id == WidgetId::SYS_ALERT_VOL_SLIDER &&
                 rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::AUDIO) {
        if (gest.axis_lock == GestureAxisLock::Slider) {
          const int raw = static_cast<int>(std::lround(start_slider->norm_x(tp.x) * 80.0f));
          const int next_pct = std::clamp(20 + ((raw + 2) / 5) * 5, 20, 100);
          rt_.set_num_val(UiNumberId::ALERT_VOLUME, static_cast<float>(next_pct));
          rt_.schedule_slider_band_disp(*start_slider);
          gest.tap_cancelled = true;
        } else {
          (void)try_commit_kinematic_swipe_(true, now_rel);
        }
      }
    } else if (!gest.swipe_committed && rs.nav.gui_page == PageId::AREA &&
               rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL &&
               light_insp_domain() == "light" &&
               area_light_insp_shows_color_wheel(rs.area.light_insp_caps, light_insp_mode())) {
      const auto wg = area_light_insp_wheel_geom(rs.area.light_insp_caps);
      float hue = 0.0f, sat = 1.0f;
      const bool picked = ui::hsv_wheel_pick(tp.x, tp.y, wg, hue, sat);
      if (picked) {
        light_insp_hue_deg() = hue;
        light_insp_sat() = sat;
        update_light_inspector_hex(hue, sat);
      }
      if (picked || wheel_drag_dirty_) {
        wheel_drag_dirty_ = false;
        gest.tap_cancelled = true;
        rs.area.light_insp_local_edit_ms = (now_rel == 0U) ? 1U : now_rel;
        light_insp_active() = true;
        if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
        if (BrowseSlotItem *sl = find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
          sl->active = true;
          const uint32_t parsed_rgb = parse_hex_rgb_u24(area_color_hex_param(), 0xFFFFFFFFU);
          if (parsed_rgb != 0xFFFFFFFFU) {
            sl->has_color = true;
            sl->color_rgb = parsed_rgb;
          }
        }
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = "set_color";
        rs.area.target_level = -1;
        rs.area.target_code = area_color_hex_param();
        rs.area.feedback_timer = now_rel;
        TouchGestureEngine::do_execute_area_action_();
        mark_dirty_full();
        rt_.schedule_disp();
      } else {
        (void)try_commit_kinematic_swipe_(true, now_rel);
      }
    } else {
      (void)try_commit_kinematic_swipe_(true, now_rel);
    }

    const bool was_dpad_arrow_press =
        gest.repeat_armed || gest.repeat_fired ||
        (gest.pressed_wid >= WidgetId::REMOTE_DPAD_UP &&
         gest.pressed_wid <= WidgetId::REMOTE_DPAD_RIGHT);
    if (was_dpad_arrow_press) {
      gest.tap_cancelled = true;
    }
    const bool tap_valid = !gest.swipe_committed && !gest.tap_cancelled && (gest.max_travel <= ly.tap_max());
    if (tap_valid) {
      const HitRegion *hit = frame_hits().hit_test(tp.x, tp.y, kHitTap);
      if (hit == nullptr) {
        hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap);
      }
      const uint16_t wid = (hit != nullptr) ? hit->widget_id : WidgetId::NONE;
      (void)(handle_tap_nav_and_takeovers_(tp.x, tp.y, now_rel, hit, wid) ||
             handle_tap_music_(tp.x, tp.y, now_rel, hit, wid) ||
             handle_tap_home_area_(tp.x, tp.y, now_rel, hit, wid) ||
             handle_tap_time_cal_(tp.x, tp.y, now_rel, hit, wid) ||
             handle_tap_system_tools_(tp.x, tp.y, now_rel, hit, wid) ||
             handle_tap_cameras_games_(tp.x, tp.y, now_rel, hit, wid));
    }
  } else if (allow_home_swipe_on_ctx_drift(rs, gest)) {
    (void)try_commit_home_swipe_only_(true, now_rel);
  }

  if (rel_t0_us > 0ULL && profiler_enabled()) {
    const uint32_t rel_exec_us = static_cast<uint32_t>(prof_now_us() - rel_t0_us);
    const int end_ctx = compute_touch_context(rs);
    const uint32_t dur_p = (now_rel >= gest.start_ms) ? (now_rel - gest.start_ms) : 0U;
    LATTER_PROF_LOGI(
        "[PROF:TOUCH_UP] start=(%d,%d) end=(%d,%d) dx=%d dy=%d travel=%d samples=%d dur=%lums swipe=%d ctx=%d->%d exec=%luus",
        gest.start_x, gest.start_y, gest.last_x, gest.last_y,
        dx, dy, gest.max_travel, gest.sample_count,
        static_cast<unsigned long>(dur_p), static_cast<int>(gest.swipe_committed),
        gest.start_context, end_ctx, static_cast<unsigned long>(rel_exec_us));
  }
  cancel_core_timeout(kTimeoutTouchLongPressId);
  cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
  const uint16_t lp_wid = gest.long_press_wid;
  const uint16_t prev_pressed_wid = gest.pressed_wid;
  snake_drag_active_ = false;
  wheel_drag_dirty_ = false;
  gest.active = false;
  gest.long_press_armed = false;
  gest.pressed_wid = 0U;
  gest.clear_repeat();
  if (prev_pressed_wid >= WidgetId::REMOTE_DPAD_UP &&
      prev_pressed_wid <= WidgetId::REMOTE_DPAD_OK &&
      rs.nav.gui_page == PageId::REMOTE && rs.nav.remote_subpage == RemoteSubpage::DPAD) {
    int ry0 = 0, ry1 = SCREEN_H - 1;
    remote_dpad_ring_dirty_band(ry0, ry1);
    rt_.schedule_band_disp(ry0, ry1);
  } else if ((prev_pressed_wid == WidgetId::REMOTE_VOL_UP ||
              prev_pressed_wid == WidgetId::REMOTE_VOL_DOWN) &&
             rs.nav.gui_page == PageId::REMOTE &&
             rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    remote_volume_dirty_band(vy0, vy1);
    rt_.schedule_band_disp(vy0, vy1);
  } else if ((prev_pressed_wid == WidgetId::MUSIC_VOL_UP_STEP ||
              prev_pressed_wid == WidgetId::MUSIC_VOL_DOWN_STEP) &&
             rs.nav.gui_page == PageId::MUSIC &&
             rs.music.takeover == MusicTakeover::VOLUME) {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    music_volume_dirty_band(vy0, vy1);
    rt_.schedule_band_disp(vy0, vy1);
  } else if (lp_wid != 0U) {
    if (rs.nav.gui_page == PageId::REMOTE) {
      const HitRegion *lp_reg = frame_hits().find_by_id(lp_wid);
      if (lp_reg != nullptr) {
        rt_.schedule_band_disp(std::max(0, static_cast<int>(lp_reg->y0) - 6),
                               std::min(SCREEN_H - 1, static_cast<int>(lp_reg->y1) + 6));
      } else {
        rt_.schedule_disp();
      }
    } else {
      rt_.schedule_disp();
    }
  }
}



bool TouchGestureEngine::try_commit_home_swipe_only_(bool is_release, uint32_t now_ms) {
  auto &gest = touch_gesture();
  if (!gest.active || gest.swipe_committed || gest.axis_lock == GestureAxisLock::Slider) {
    return gest.swipe_committed;
  }
  if (shortcut_confirm_state().open || (!is_release && (now_ms - gest.last_swipe_ms < TOUCH_POST_SWIPE_LOCKOUT))) {
    return false;
  }
  const auto &rs = runtime_state();
  const auto &ly = layout();
  if (!can_go_home(rs)) return false;
  const int start_thresh = home_swipe_start_y(rs, ly);
  if (gest.start_y < start_thresh) return false;

  const int dx = gest.last_x - gest.start_x;
  const int dy = gest.last_y - gest.start_y;
  const uint32_t dur_ms = (now_ms >= gest.start_ms) ? (now_ms - gest.start_ms) : 0U;
  int v_dir = eval_kinematic_vert_swipe(dx, dy, dur_ms, is_release, LATTER_PANEL_PPI, gest.axis_lock);
  if (v_dir <= 0 && gest.axis_lock == GestureAxisLock::Horizontal) {
    const KinematicMetrics km = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
    if (is_release || (-dy >= (km.swipe_live_px * 3) / 2)) {
      v_dir = eval_kinematic_vert_swipe(dx, dy, dur_ms, is_release, LATTER_PANEL_PPI, GestureAxisLock::None);
    }
  }
  if (v_dir > 0) {
    gest.swipe_committed = true;
    gest.tap_cancelled = true;
    gest.last_swipe_ms = now_ms;
    navigate_home(now_ms);
    return true;
  }
  return false;
}

bool TouchGestureEngine::try_commit_kinematic_swipe_(bool is_release, uint32_t now_ms) {
  auto &gest = touch_gesture();
  if (!gest.active || gest.swipe_committed || gest.axis_lock == GestureAxisLock::Slider) {
    return gest.swipe_committed;
  }
  if (shortcut_confirm_state().open || (!is_release && (now_ms - gest.last_swipe_ms < TOUCH_POST_SWIPE_LOCKOUT))) {
    return false;
  }

  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ly = layout();
  const int dx = gest.last_x - gest.start_x;
  const int dy = gest.last_y - gest.start_y;
  const uint32_t dur_ms = (now_ms >= gest.start_ms) ? (now_ms - gest.start_ms) : 0U;
  const int v_dir = eval_kinematic_vert_swipe(dx, dy, dur_ms, is_release, LATTER_PANEL_PPI, gest.axis_lock);
  const int h_dir = eval_kinematic_horiz_swipe(dx, dy, dur_ms, is_release, LATTER_PANEL_PPI, gest.axis_lock);

  auto commit_swipe = [&]() {
    gest.swipe_committed = true;
    gest.tap_cancelled = true;
    gest.last_swipe_ms = now_ms;
  };
  auto step_v_pager = [&](int cur, int lo, int hi, bool wrap, int page_id, bool &changed) {
    commit_swipe();
    return step_pager_index(cur, lo, hi, v_dir, wrap, GestureAxisLock::Vertical, page_id, now_ms, changed);
  };
  auto step_anim_v_pager = [&](int cur, int lo, int hi, int page_id) {
    bool changed = false;
    const int target_pg = step_v_pager(cur, lo, hi, false, page_id, changed);
    if (changed) {
      rs.nav.menu_scroll_active = true;
      rs.nav.menu_scroll_dir = (target_pg > cur) ? 1 : -1;
      rs.nav.menu_scroll_target_page = target_pg;
      rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
    } else {
      rt_.schedule_disp();
    }
    return true;
  };
  auto step_h_pager = [&](int cur, int lo, int hi, bool wrap, int page_id, bool &changed) {
    commit_swipe();
    return step_pager_index(cur, lo, hi, h_dir, wrap, GestureAxisLock::Horizontal, page_id, now_ms, changed);
  };
  auto step_anim_h_pager = [&](int cur, int lo, int hi, int page_id) {
    bool changed = false;
    const int target_pg = step_h_pager(cur, lo, hi, false, page_id, changed);
    if (changed) {
      rs.nav.menu_scroll_active = true;
      rs.nav.menu_scroll_dir = (target_pg > cur) ? 1 : -1;
      rs.nav.menu_scroll_target_page = target_pg;
      rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
    } else {
      rt_.schedule_disp();
    }
    return true;
  };

  // 0. Quick Actions Overlay Takeover: bottom-edge swipe-up dismisses; block all underlying swipes
  if (rs.nav.quick_actions_open) {
    const int qa_start_y = std::min(ly.home_zone_y(), ly.mode_bar_zone_top());
    int qa_v_dir = v_dir;
    if (qa_v_dir <= 0 && gest.start_y >= qa_start_y &&
        gest.axis_lock == GestureAxisLock::Horizontal && is_release) {
      qa_v_dir = eval_kinematic_vert_swipe(dx, dy, dur_ms, true, LATTER_PANEL_PPI, GestureAxisLock::None);
    }
    if (gest.start_y >= qa_start_y && qa_v_dir > 0) {
      commit_swipe();
      rs.nav.quick_actions_open = false;
      if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      }
      mark_dirty_full();
      rt_.schedule_disp();
      return true;
    }
    return false;
  }

  // 1. Universal Bottom-Edge Steep Upward Swipe -> Home ([HOME PREDICATE])
  if (try_commit_home_swipe_only_(is_release, now_ms)) {
    return true;
  }

  // 1b. Universal Top-Edge Swipe-Down -> Quick Actions Overlay (D-074)
  if (!rs.nav.ota_in_progress && !rs.nav.is_hibernating &&
      rs.nav.display_power_state == 0 && rt_.panel_is_on &&
      !rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active &&
      !rs.alert.active && !ui::pin_pad_state().open && !shortcut_confirm_state().open &&
      !should_va_takeover_preempt(rs.voice.active, !rs.voice.status_text.empty(),
                                  rs.voice.intercom_turn, rs.nav.gui_page,
                                  rs.cameras.doorbell_live_popup_active) &&
      rs.nav.active_game == 0 &&
      gest.start_y <= ly.top_edge_zone_y() && v_dir < 0 &&
      frame_hits().hit_test(gest.start_x, gest.start_y, kHitHorizSlider | kHitVertSlider) == nullptr) {
    commit_swipe();
    rs.nav.quick_actions_open = true;
    if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
      rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
    }
    mark_dirty_full();
    rt_.schedule_disp();
    return true;
  }

  // 2. Page 1: Home (Full-Canvas App Dock Horizontal Swipe & Active Items Vertical Paging)
  if (rs.nav.gui_page == PageId::HOME) {
    if (rs.nav.home_subpage == 0) {
      if (h_dir != 0) {
        commit_swipe();
        ShortcutItem *dock_items = dock_items_scratch();
        const int dock_cnt = collect_effective_dock_items(dock_items, kMaxEffectiveDockItems);
        const int dock_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
        const int dock_pages = std::max(1, (dock_cnt + dock_cap - 1) / dock_cap);
        bool changed = false;
        home_dock_page() = step_pager_index(
            home_dock_page(), 0, dock_pages - 1, h_dir, false,
            GestureAxisLock::Horizontal, PageId::HOME, now_ms, changed);
        if (changed) rt_.schedule_disp();
        else rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
        return true;
      }
      return false;
    }
    if (rs.nav.home_subpage == 2 && v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
      int act_cnt = 0;
      (void)home_activity_rendered_items(act_cnt);
      const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);
      bool changed = false;
      home_activity_overlay_page() = step_v_pager(
          home_activity_overlay_page(), 0, std::max(0, (act_cnt - 1) / per_pg), false, PageId::HOME, changed);
      rt_.schedule_disp();
      return true;
    }
    return false;
  }

  // 3. Page 2: Clean-Sheet Music App v3 (Peer Tab Swipe + List Paging — D-059 / D-060)
  if (rs.nav.gui_page == PageId::MUSIC) {
    if (rs.music.takeover != MusicTakeover::NONE) return false;
    auto step_music_slots = [&](bool wrap, bool touch_hud) {
      music_scroll_tap_lockout_until_ms() = now_ms + 160U;
      int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
      const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
      bool changed = false;
      const int next_pg = step_v_pager(b_page, 1, b_tot, wrap, PageId::MUSIC, changed);
      if (touch_hud) rs.music.hud_timer = now_ms;
      if (changed) {
        b_page = next_pg;
        last_music_page_req_ms() = now_ms;
        TouchGestureEngine::fetch_music_browse_for_current_view_(rs, now_ms);
      }
      rt_.schedule_disp();
      return true;
    };
    if (rs.music.drilldown == MusicDrilldown::NONE) {
      if (h_dir != 0) {
        const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
        const bool always_vis = (rt_.select_opt(UiSelectId::MUSIC_OVERLAY_STYLE) == "Always Visible");
        const bool mode_bar_visible =
            (rs.music.view != MusicView::NOW_PLAYING && rs.music.view != MusicView::LYRICS &&
             rs.music.view != MusicView::SPEAKERS) ||
            rs.music.hud_active ||
            (rs.music.view == MusicView::NOW_PLAYING && always_vis);
        if (mode_bar_visible && kMusicPeerTabCount > vis_cap && gest.start_y >= ly.mode_bar_zone_top()) {
          commit_swipe();
          step_mode_bar_window_page(rs.music.mode_bar_win_start, h_dir, kMusicPeerTabCount, vis_cap);
          rs.music.hud_timer = now_ms;
          rt_.schedule_disp();
          return true;
        }
        if (rs.music.view == MusicView::LIBRARY && gest.start_y < ly.mode_bar_zone_top()) {
          music_scroll_tap_lockout_until_ms() = now_ms + 160U;
          const int per_pg = control_tile_grid_per_page();
          const int max_pg = std::max(1, (8 + per_pg - 1) / per_pg);
          bool changed = false;
          rs.music.category_page = step_h_pager(
              std::clamp(rs.music.category_page, 1, max_pg), 1, max_pg, false, PageId::MUSIC, changed);
          rs.music.hud_timer = now_ms;
          if (changed) mark_dirty_full();
          rt_.schedule_disp();
          return true;
        }
        if (rs.music.view == MusicView::SPEAKERS && gest.start_y < ly.back_y - dp_px(20)) {
          music_scroll_tap_lockout_until_ms() = now_ms + 160U;
          int &b_page = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
          const int b_tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC));
          bool changed = false;
          const int next_pg = step_h_pager(b_page, 1, b_tot, false, PageId::MUSIC, changed);
          rs.music.hud_timer = now_ms;
          if (changed) {
            b_page = next_pg;
            last_music_page_req_ms() = now_ms;
            TouchGestureEngine::fetch_music_browse_for_current_view_(rs, now_ms);
            mark_dirty_full();
          }
          rt_.schedule_disp();
          return true;
        }
        return false;
      }
      return false;
    }
    if ((rs.music.drilldown == MusicDrilldown::TRACK_QUEUE ||
         rs.music.drilldown == MusicDrilldown::TRACK_ALBUM) &&
        v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
      return step_music_slots(false, false);
    }
    if (rs.music.drilldown == MusicDrilldown::LIB_LIST && v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
      return step_music_slots(
          rs.music.selected_category_mode == "artist" || rs.music.selected_category_mode == "album", false);
    }
    return false;
  }

  // 4. Page 3: Games Carousel & Blocks Board Swipes
  if (rs.nav.gui_page == PageId::GAMES) {
    if (rs.nav.active_game == 0 && !rs.nav.menu_scroll_active && h_dir != 0) {
      commit_swipe();
      const int game_cnt = active_games_launcher_count(persisted_prefs());
      if (game_cnt > 1) {
        const int cur_slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
        rs.nav.game_carousel_idx = cur_slot;
        rs.nav.menu_scroll_active = true;
        rs.nav.menu_scroll_dir = h_dir;
        rs.nav.menu_scroll_target_page = step_wrap(cur_slot, h_dir, game_cnt);
        rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
      } else {
        bool changed = false;
        (void)step_pager_index(0, 0, 0, h_dir, false, GestureAxisLock::Horizontal, PageId::GAMES, now_ms, changed);
        rt_.schedule_disp();
      }
      return true;
    }
    if (rs.nav.active_game == 5 &&
        game_input().held_cmd == GameInputCmd::NONE) {
      const HitRegion *start_hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap);
      const bool on_board = (start_hit == nullptr || start_hit->widget_id == WidgetId::GAME_BOARD_TAP);
      if (on_board) {
        if (h_dir != 0) {
          commit_swipe();
          game_input().push((h_dir < 0) ? GameInputCmd::RIGHT : GameInputCmd::LEFT);
          rt_.schedule_disp();
          return true;
        }
        if (v_dir < 0) {
          commit_swipe();
          game_input().push(GameInputCmd::HARD_DROP);
          rt_.schedule_disp();
          return true;
        }
      }
    }
    if (rs.nav.active_game == 6 && snake_drag_active_ &&
        snake_drag_x_ == gest.start_x && snake_drag_y_ == gest.start_y) {
      if (h_dir != 0) {
        commit_swipe();
        game_input().push((h_dir < 0) ? GameInputCmd::RIGHT : GameInputCmd::LEFT);
        rt_.schedule_disp();
        return true;
      }
      if (v_dir != 0) {
        commit_swipe();
        game_input().push((v_dir < 0) ? GameInputCmd::DOWN : GameInputCmd::UP);
        rt_.schedule_disp();
        return true;
      }
    }
    return false;
  }

  // 5. Page 4: Settings Root Tile-Grid Horizontal Paging & Animated Vertical Submenus (Display, Power)
  if (rs.nav.gui_page == PageId::SYSTEM && !rs.nav.menu_scroll_active &&
      rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD && h_dir != 0) {
    const int total_pages = std::max(1, system_dashboard_page_count());
    rs.nav.system_dashboard_page = std::clamp(rs.nav.system_dashboard_page, 0, total_pages - 1);
    return step_anim_h_pager(rs.nav.system_dashboard_page, 0, total_pages - 1, PageId::SYSTEM);
  }
  if (rs.nav.gui_page == PageId::SYSTEM && !rs.nav.menu_scroll_active &&
      (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY ||
       rs.nav.system_menu_mode == SystemMenuMode::INTERFACE ||
       rs.nav.system_menu_mode == SystemMenuMode::POWER) &&
      v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
    const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);
    int total_rows = 0;
    if (rs.nav.system_menu_mode == SystemMenuMode::POWER) {
      SysPowerRowId p_rows[6]{};
      total_rows = collect_system_power_rows(p_rows);
    } else if (rs.nav.system_menu_mode == SystemMenuMode::INTERFACE) {
      SysInterfaceRowId i_rows[5]{};
      total_rows = collect_system_interface_rows(i_rows);
    } else {
      SysDisplayRowId d_rows[6]{};
      total_rows = collect_system_display_rows(prefs, d_rows);
    }
    const int cur_pg = (rs.nav.system_menu_mode == SystemMenuMode::POWER)
                           ? rs.nav.power_menu_page
                           : ((rs.nav.system_menu_mode == SystemMenuMode::INTERFACE)
                                  ? rs.nav.interface_menu_page
                                  : rs.nav.display_menu_page);
    const int max_pg = std::max(1, (total_rows + per_pg - 1) / per_pg);
    return step_anim_v_pager(cur_pg, 1, max_pg, PageId::SYSTEM);
  }

  // 6. Page 5: Weather & Sky (4-tab bottom mode bar; canvas swipe never switches tabs — D-112)

  // 7. Page 6: Area Control (Picker Grid, More Categories, Horizontal Entity Paging + Overflow Mode-Bar Scroll)
  if (rs.nav.gui_page == PageId::AREA) {
    if (rs.nav.area_subpage == AreaSubpage::PICKER || rs.area.browse_mode == "areas") {
      if (h_dir != 0 && gest.start_y < ly.chin_guard_y()) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
        const int tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST));
        if (tot > 1) {
          const int next_pg = std::clamp(pg + h_dir, 1, tot);
          commit_swipe();
          if (next_pg != pg) {
            pg = next_pg;
            TouchGestureEngine::do_fetch_area_list_browse_();
            mark_dirty_full();
          } else {
            edge_bounce().trigger(GestureAxisLock::Horizontal, PageId::AREA, h_dir, now_ms);
          }
          rt_.schedule_disp();
          return true;
        }
      }
      return false;
    }
    if (rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES) {
      if (h_dir != 0 && gest.start_y < ly.chin_guard_y()) {
        std::string cats[8];
        const int cat_cnt = collect_area_categories(cats);
        const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
        const bool use_more_menu =
            (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
        const int start_i = (use_more_menu && cat_cnt > max_bar_slots) ? (max_bar_slots - 1) : 0;
        const int over_cnt = std::max(0, cat_cnt - start_i);
        const int cols = tile_grid_cols_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                            LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
        const int rows = tile_grid_rows_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                            LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
        const int tot_pg = std::max(1, (over_cnt + std::max(1, cols * rows) - 1) / std::max(1, cols * rows));
        if (tot_pg > 1) {
          const int next_pg = std::clamp(rs.area.more_cat_page + h_dir, 0, tot_pg - 1);
          commit_swipe();
          if (next_pg != rs.area.more_cat_page) {
            rs.area.more_cat_page = next_pg;
            mark_dirty_full();
          } else {
            edge_bounce().trigger(GestureAxisLock::Horizontal, PageId::AREA, h_dir, now_ms);
          }
          rt_.schedule_disp();
          return true;
        }
      }
      return false;
    }
    if (rs.nav.area_subpage == AreaSubpage::OVERVIEW && h_dir != 0) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu =
          (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      if (cat_cnt > 1 && !has_more_overflow &&
          handle_mode_bar_scroll_swipe(h_dir, gest.start_y, cat_cnt,
                                       &area_cat_dock_page(), rt_, commit_swipe)) {
        return true;
      }
      const int swipe_bot_y = (cat_cnt > 1) ? ly.mode_bar_zone_top() : SCREEN_H;
      if (gest.start_y < swipe_bot_y) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES));
        if (tot > 1) {
          bool changed = false;
          const int next_pg = step_h_pager(pg, 1, tot, false, PageId::AREA, changed);
          if (changed) {
            pg = next_pg;
            TouchGestureEngine::do_fetch_area_browse_();
            mark_dirty_full();
          }
          rt_.schedule_disp();
          return true;
        }
      }
    }
    return false;
  }

  // 8. Page 7: Remote Mode-Bar Horizontal Paging & Devices Vertical List
  if (rs.nav.gui_page == PageId::REMOTE) {
    const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
    const int bar_count = remote_mode_bar_count(rs);
    if (h_dir != 0 && bar_count > vis_cap && gest.start_y >= ly.mode_bar_zone_top()) {
      commit_swipe();
      step_mode_bar_window_page(rs.remote.mode_bar_win_start, h_dir, bar_count, vis_cap);
      if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
        rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
      }
      rt_.schedule_disp();
      return true;
    }
    if (rs.nav.remote_subpage == RemoteSubpage::DEVICES &&
        h_dir != 0 && gest.start_y < ly.back_y - dp_px(20)) {
      int other_slots[MAX_REMOTE_SLOTS] = {0};
      const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
      const int other_count = collect_other_remote_slots(act_slot, other_slots);
      const int per_pg = remote_devices_grid_per_page();
      bool changed = false;
      remote_control_page() = step_h_pager(
          remote_control_page(), 0, std::max(1, (other_count + per_pg - 1) / per_pg) - 1,
          false, PageId::REMOTE, changed);
      if (changed) mark_dirty_full();
      rt_.schedule_disp();
      return true;
    }
    return false;
  }

  // 9. Page 8: Tools Launcher Tile-Grid Horizontal Paging (D-086)
  if (rs.nav.gui_page == PageId::TOOLS) {
    if (rs.nav.tools_subpage == ToolsSubpage::LAUNCHER && !rs.nav.menu_scroll_active && h_dir != 0) {
      const int total_pages = std::max(1, active_tools_launcher_page_count(persisted_prefs()));
      rs.nav.tools_menu_page = std::clamp(rs.nav.tools_menu_page, 0, total_pages - 1);
      return step_anim_h_pager(rs.nav.tools_menu_page, 0, total_pages - 1, PageId::TOOLS);
    }
    return false;
  }

  // 10. Page 9: Home Hub (5-Tab Whole-Home Controls)
  if (rs.nav.gui_page == PageId::HOME_HUB) {
    if (home_hub_state().more_open) {
      return false;
    }
    int hh_tabs[kMaxHomeHubTabs]{};
    const int hh_cnt = collect_home_hub_tabs(hh_tabs);
    const bool hh_has_bar = (hh_cnt > 1);
    const int swipe_bot_y = hh_has_bar ? ly.mode_bar_zone_top() : SCREEN_H;
    if (home_hub_tab() == HomeHubTab::INTERCOM &&
        !broadcast_dictation_active(rs) && v_dir != 0 && gest.start_y < swipe_bot_y) {
      std::vector<std::string> phrases;
      const int total_cnt = parse_broadcast_phrases(area_ctx_state().broadcast_phrases, phrases);
      const int per_pg = home_hub_broadcast_per_page(LATTER_HAS_MIC != 0, hh_has_bar);
      const int tot_pg = std::max(1, (total_cnt + per_pg - 1) / per_pg);
      bool changed = false;
      home_hub_broadcast_page() = step_v_pager(
          home_hub_broadcast_page(), 0, tot_pg - 1, false, PageId::HOME_HUB, changed);
      rt_.schedule_disp();
      return true;
    }
    if (h_dir != 0) {
      const int hh_max_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
      const bool hh_use_more =
          (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool hh_has_more = hh_use_more && (hh_cnt > hh_max_slots);
      if (hh_has_bar && !hh_has_more &&
          handle_mode_bar_scroll_swipe(h_dir, gest.start_y, hh_cnt,
                                       &home_hub_mode_bar_page(), rt_, commit_swipe)) {
        return true;
      }
      if (gest.start_y < swipe_bot_y) {
        auto &hub = home_hub_state();
        if (home_hub_tab() == HomeHubTab::ENTRY && hub.entry_count > 0) {
          const int per_pg = control_tile_grid_per_page();
          bool changed = false;
          home_hub_entry_page() = step_h_pager(
              home_hub_entry_page(), 0, std::max(1, (hub.entry_count + per_pg - 1) / per_pg) - 1,
              false, PageId::HOME_HUB, changed);
          if (changed) {
            ++hub.local_mutation_seq;
            mark_dirty_full();
          }
          rt_.schedule_disp();
          return true;
        }
        if (home_hub_tab() == HomeHubTab::THERMOSTAT && hub.thermostat_count > 1) {
          commit_swipe();
          hub.thermostat_idx = step_wrap(std::clamp(hub.thermostat_idx, 0, hub.thermostat_count - 1),
                                         h_dir, hub.thermostat_count);
          mark_dirty_full();
          rt_.schedule_disp();
          return true;
        }
        if (home_hub_tab() == HomeHubTab::VACUUM && hub.vacuum_count > 1) {
          commit_swipe();
          hub.vacuum_idx = step_wrap(std::clamp(hub.vacuum_idx, 0, hub.vacuum_count - 1),
                                     h_dir, hub.vacuum_count);
          mark_dirty_full();
          rt_.schedule_disp();
          return true;
        }
      }
    }
    return false;
  }

  // 10b. Page 13: Dedicated Cameras App (Grid / Single / Carousel / Optional Pinned)
  if (rs.nav.gui_page == PageId::CAMERAS) {
    if (rs.voice.intercom_turn) return false;
    CameraRecord *cams = camera_records_scratch();
    const int c_total = parse_cameras_records(area_ctx_state().cameras_summary, cams, MAX_CAMERA_SLOTS);
    const int pinned_idx = find_pinned_camera_index(cams, c_total);
    if (rs.cameras.quick_reply_open) {
      if (v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
        std::vector<std::string> replies;
        const int reply_cnt = parse_doorbell_reply_phrases(area_ctx_state().doorbell_reply_phrases, replies);
        const int active_cam_idx =
            (rs.cameras.tab == CamerasTab::PINNED && pinned_idx >= 0)
                ? pinned_idx
                : std::clamp(rs.cameras.selected_idx, 0, std::max(0, c_total - 1));
        const CameraRecord *cur_cam = (c_total > 0) ? &cams[active_cam_idx] : nullptr;
        const int total_rows = reply_cnt + ((cur_cam != nullptr && cur_cam->has_unlock()) ? 1 : 0);
        const int per_pg = camera_quick_reply_per_page();
        const int max_pg = std::max(0, (total_rows - 1) / per_pg);
        bool changed = false;
        rs.cameras.quick_reply_page = step_v_pager(rs.cameras.quick_reply_page, 0, max_pg, false, PageId::CAMERAS, changed);
        if (changed) mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
      return false;
    }
    if (h_dir != 0) {
      const bool hud_vis = is_camera_hud_visible(rs, persisted_prefs());
      if (c_total <= 1 || (hud_vis && gest.start_y >= ly.mode_bar_zone_top())) {
        return false;
      }
      auto trigger_swipe_snap_refresh = [&]() {
        if (persisted_prefs().camera_stream_mode == 2U || area_ctx_state().camera_stream_url.empty()) {
          rt_.cmd(UiHostCmd::RELEASE_CAMERA_ART);
          rs.alert.loaded_camera_url.clear();
          rs.cameras.loaded_snapshot_entity.clear();
          cam_error_backoff_until_ms() = 0;
          last_cam_live_fetch_ms() = now_ms;
          rt_.cmd(UiHostCmd::FETCH_ON_DEMAND_CAMERA);
        }
      };
      if (rs.cameras.tab == CamerasTab::GRID) {
        const int total_pg = std::max(1, (c_total + 3) / 4);
        if (total_pg > 1) {
          bool changed = false;
          rs.cameras.grid_page = step_h_pager(rs.cameras.grid_page, 0, total_pg - 1, false, PageId::CAMERAS, changed);
          if (changed) {
            rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
            trigger_swipe_snap_refresh();
            mark_dirty_full();
          }
          rt_.schedule_disp();
          return true;
        }
        return false;
      }
      if (rs.cameras.tab == CamerasTab::PINNED) {
        commit_swipe();
        return true;
      }
      if (rs.cameras.tab == CamerasTab::SINGLE) {
        commit_swipe();
        if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
          intercom_session().stop_call_with_hw(now_ms);
        }
        rs.cameras.selected_idx = step_wrap(rs.cameras.selected_idx, h_dir, c_total);
        if (hud_vis) rs.cameras.hud_timer = now_ms;
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
        trigger_swipe_snap_refresh();
        mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
      if (rs.cameras.tab == CamerasTab::CAROUSEL) {
        int car[MAX_CAMERA_SLOTS]{};
        const int car_cnt = collect_carousel_camera_indices(cams, c_total, car, MAX_CAMERA_SLOTS);
        if (car_cnt > 1) {
          commit_swipe();
          if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
            intercom_session().stop_call_with_hw(now_ms);
          }
          rs.cameras.carousel_idx = step_wrap(rs.cameras.carousel_idx, h_dir, car_cnt);
          rs.cameras.carousel_last_advance_ms = now_ms;
          if (hud_vis) rs.cameras.hud_timer = now_ms;
          rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
          trigger_swipe_snap_refresh();
          mark_dirty_full();
          rt_.schedule_disp();
          return true;
        }
        return false;
      }
    }
    return false;
  }

  // 11. Page 10: Time App (Unified Horizontal Paging across Clock/Timers/Alarms — D-114)
  if (rs.nav.gui_page == PageId::TIME) {
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);
    const bool in_drilldown =
        (sub == TimeSubpage::TIMERS && timer_view_slot() != 0) ||
        (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx != 0);
    if (!in_drilldown && h_dir != 0 && gest.start_y < ly.mode_bar_zone_top()) {
      if (sub == TimeSubpage::CLOCK) {
        WorldClockEntry *wc_entries = world_clock_entries_scratch();
        const int tot_wc = collect_active_world_clocks(prefs, area_ctx_state(), wc_entries);
        const int wc_per_pg = time_world_clock_per_page();
        bool changed = false;
        rs.nav.world_clock_page = step_h_pager(
            rs.nav.world_clock_page, 0, std::max(1, (tot_wc + wc_per_pg - 1) / wc_per_pg) - 1,
            false, PageId::TIME, changed);
        if (changed) mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
      if (sub == TimeSubpage::TIMERS) {
        const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
        const int total_items = t_cnt + ((t_cnt < kMaxTimers) ? 1 : 0);
        const int per_pg = control_tile_grid_per_page();
        bool changed = false;
        rs.nav.timer_page = step_h_pager(
            rs.nav.timer_page, 0, std::max(1, (total_items + per_pg - 1) / per_pg) - 1,
            false, PageId::TIME, changed);
        if (changed) mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
      if (sub == TimeSubpage::ALARMS) {
        const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
        const int total_items = a_cnt + ((a_cnt < kMaxAlarms) ? 1 : 0);
        const int per_pg = control_tile_grid_per_page();
        bool changed = false;
        rs.nav.alarm_page = step_h_pager(
            rs.nav.alarm_page, 0, std::max(1, (total_items + per_pg - 1) / per_pg) - 1,
            false, PageId::TIME, changed);
        if (changed) mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
    }
    return false;
  }

  // 12. Page 11: Pinned App Tile-Grid Horizontal Paging (D-086)
  if (rs.nav.gui_page == PageId::PINNED) {
    if (!rs.nav.menu_scroll_active && h_dir != 0) {
      const int total_pages = pinned_total_pages();
      rs.nav.pinned_menu_page = std::clamp(rs.nav.pinned_menu_page, 0, total_pages - 1);
      return step_anim_h_pager(rs.nav.pinned_menu_page, 0, total_pages - 1, PageId::PINNED);
    }
    return false;
  }

  // 13. Page 12: Calendar App (4-Tab Swipe & Vertical Event/Picker Paging)
  if (rs.nav.gui_page == PageId::CALENDAR) {
    if (rs.cal.delete_confirm_open) return false;
    if (rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
        rs.cal.drilldown <= CalDrilldown::PICK_REPEAT &&
        v_dir != 0 && gest.start_y < ly.chin_guard_y()) {
      int opt_cnt = 10;
      if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
        std::string locs[kMaxCalendarLocations]{};
        opt_cnt = 1 + parse_calendar_locations_catalog(calendar_state().locations_catalog, locs);
      } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
        opt_cnt = std::max(1, collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr));
      } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
        opt_cnt = 7;
      }
      bool changed = false;
      rs.cal.picker_page = step_v_pager(
          rs.cal.picker_page, 0, std::max(0, (opt_cnt - 1) / 5), false, PageId::CALENDAR, changed);
      rt_.schedule_disp();
      return true;
    }
    if (rs.cal.drilldown != CalDrilldown::NONE) return false;
    if (h_dir != 0 && gest.start_y < ly.mode_bar_zone_top()) {
      const bool touch_time_ok = rt_.time_valid && rt_.time_year >= 2020;
      const int32_t today_ymd = TouchGestureEngine::resolve_touch_today_ymd_(rt_);
      sync_calendar_today_anchor(rs.cal, today_ymd, touch_time_ok);
      if (step_calendar_period(rs, prefs, today_ymd, h_dir, /*include_overview=*/false)) {
        commit_swipe();
        mark_dirty_full();
        rt_.schedule_disp();
        return true;
      }
    }
    if (v_dir != 0 && gest.start_y < ly.mode_bar_zone_top()) {
      const int per_page = ly.cal_events_per_page(
          !ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK);
      const auto &store = calendar_window_store();
      const int32_t today_ymd = TouchGestureEngine::resolve_touch_today_ymd_(rt_);
      const int now_min = (rt_.time_valid && rt_.time_hour >= 0) ? (rt_.time_hour * 60 + rt_.time_minute) : -1;
      int idxs[kMaxCalendarWindowEvents]{};
      auto step_cal_pg = [&](int &pg_ref, int cnt) {
        bool changed = false;
        pg_ref = step_v_pager(pg_ref, 0, std::max(0, (std::max(1, cnt) - 1) / per_page), false, PageId::CALENDAR, changed);
        rt_.schedule_disp();
        return true;
      };
      if (rs.cal.subpage == CalendarSubpage::OVERVIEW) {
        const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                                     ? rs.nav.session_calendar_lookahead_days
                                     : snap_calendar_lookahead_days(prefs.calendar_lookahead_days);
        return step_cal_pg(rs.cal.overview_page, collect_calendar_overview_events(
            today_ymd, now_min, eff_days,
            idxs, kMaxCalendarWindowEvents, store));
      }
      if (rs.cal.subpage == CalendarSubpage::DAY) {
        return step_cal_pg(rs.cal.day_page, collect_calendar_day_events(
            rs.cal.selected_ymd, idxs, kMaxCalendarWindowEvents, store));
      }
      if (!ly.cal_wide_layout()) {
        if (rs.cal.subpage == CalendarSubpage::WEEK) {
          const int32_t ws = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
          const int32_t we = add_days_ymd(ws, 6);
          int wcnt = 0;
          for (int i = 0; i < store.count && wcnt < kMaxCalendarWindowEvents; ++i) {
            if (store.events[i].end_ymd >= ws && store.events[i].start_ymd <= we) wcnt++;
          }
          return step_cal_pg(rs.cal.week_page, wcnt);
        }
      }
    }
  }
  return false;
}

void TouchGestureEngine::on_touch_move(int tx, int ty, uint32_t now_u) {
  auto &gest = touch_gesture();
  if (!gest.active) return;

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  last_user_touch_ms() = now_u;

  if (rs.nav.display_power_state == 0 && !rs.voice.active &&
      (now_u - last_drag_sleep_rst_ms_ >= 2000U)) {
    last_drag_sleep_rst_ms_ = now_u;
    display_lifecycle().note_activity(now_u);
  }

  const uint16_t prev_pressed = gest.pressed_wid;
  const bool prev_lp_armed = gest.long_press_armed;
  const bool prev_rep_armed = gest.repeat_armed;
  gest.record_move(tx, ty, now_u, LATTER_PANEL_PPI);
  if (prev_lp_armed && !gest.long_press_armed) {
    cancel_core_timeout(kTimeoutTouchLongPressId);
    if (rs.nav.gui_page == PageId::REMOTE) {
      if (gest.long_press_wid == WidgetId::REMOTE_DPAD_OK) {
        int ry0 = 0, ry1 = SCREEN_H - 1;
        remote_dpad_ring_dirty_band(ry0, ry1);
        rt_.schedule_band_disp(ry0, ry1);
      } else if (gest.long_press_wid >= WidgetId::MODE_BAR_SLOT_BASE &&
                 gest.long_press_wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
        rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
      }
    } else if (rs.nav.gui_page == PageId::MUSIC &&
               gest.long_press_wid >= WidgetId::MODE_BAR_SLOT_BASE &&
               gest.long_press_wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
    }
  }
  if (prev_rep_armed && !gest.repeat_armed) {
    cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
  }
  if (prev_pressed != 0U && gest.pressed_wid == 0U && rs.nav.gui_page == PageId::REMOTE) {
    if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      int ry0 = 0, ry1 = SCREEN_H - 1;
      remote_dpad_ring_dirty_band(ry0, ry1);
      rt_.schedule_band_disp(ry0, ry1);
    } else if (rs.nav.remote_subpage == RemoteSubpage::VOLUME &&
               (prev_pressed == WidgetId::REMOTE_VOL_UP ||
                prev_pressed == WidgetId::REMOTE_VOL_DOWN)) {
      int vy0 = 0, vy1 = SCREEN_H - 1;
      remote_volume_dirty_band(vy0, vy1);
      rt_.schedule_band_disp(vy0, vy1);
    }
  } else if (prev_pressed != 0U && gest.pressed_wid == 0U &&
             rs.nav.gui_page == PageId::MUSIC && rs.music.takeover == MusicTakeover::VOLUME &&
             (prev_pressed == WidgetId::MUSIC_VOL_UP_STEP ||
              prev_pressed == WidgetId::MUSIC_VOL_DOWN_STEP)) {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    music_volume_dirty_band(vy0, vy1);
    rt_.schedule_band_disp(vy0, vy1);
  }

  if (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) {
    if (rs.nav.active_game >= 1 && rs.nav.active_game <= 4) {
      return;
    }
    if (rs.nav.active_game == 6) {
      if (snake_drag_active_) {
        const int sdx = tx - snake_drag_x_;
        const int sdy = ty - snake_drag_y_;
        const int thr = layout().flick_min();
        if (std::abs(sdx) >= thr && is_axis_dominant(sdx, sdy)) {
          game_input().push((sdx > 0) ? GameInputCmd::RIGHT : GameInputCmd::LEFT);
          snake_drag_x_ = tx;
          snake_drag_y_ = ty;
          gest.tap_cancelled = true;
          rt_.schedule_disp();
        } else if (std::abs(sdy) >= thr && is_axis_dominant(sdy, sdx)) {
          game_input().push((sdy > 0) ? GameInputCmd::DOWN : GameInputCmd::UP);
          snake_drag_x_ = tx;
          snake_drag_y_ = ty;
          gest.tap_cancelled = true;
          rt_.schedule_disp();
        }
      }
      return;
    }
    if (rs.nav.active_game == 7) {
      return;
    }
  }

  if (compute_touch_context(rs) != gest.start_context) {
    if (allow_home_swipe_on_ctx_drift(rs, gest)) {
      (void)try_commit_home_swipe_only_(false, now_u);
    }
    return;
  }

  if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::COLOR_WHEEL) {
    const auto wg = ui::system_color_wheel_geom();
    float hue = 0.0f, sat = 1.0f;
    const bool started_on_wheel =
        (gest.axis_lock == GestureAxisLock::Slider) ||
        ui::hsv_wheel_pick(gest.start_x, gest.start_y, wg, hue, sat);
    if (started_on_wheel && ui::hsv_wheel_pick(tx, ty, wg, hue, sat)) {
      gest.axis_lock = GestureAxisLock::Slider;
      gest.tap_cancelled = true;
      color_wheel_hue_deg() = hue;
      color_wheel_sat() = sat;
      const UiColor c = hsv_to_rgb(hue / 360.0f, sat, 1.0f);
      prefs.custom_theme_rgb = (static_cast<uint32_t>(c.r) << 16) |
                               (static_cast<uint32_t>(c.g) << 8) |
                               static_cast<uint32_t>(c.b);
      if (rt_.theme_primary != nullptr && rt_.theme_secondary != nullptr) {
        apply_custom_rgb_harmony_slots(prefs.custom_theme_rgb, rt_.theme_primary, rt_.theme_secondary);
      }
      if (now_u - last_disp_update_ms() >= 42U) rt_.schedule_disp();
      return;
    }
  }

  if (gest.swipe_committed) return;

  const auto &ly = layout();
  const int dx = tx - gest.start_x;
  const int dy = ty - gest.start_y;

  auto drag_local_spk_vol = [&](const HitRegion *sl) {
    const int next_pct = std::clamp(static_cast<int>(std::lround(sl->norm_x(tx) * 100.0f)), 0, 100);
    const int cur_pct = static_cast<int>(std::lround(rt_.num_val(UiNumberId::SPEAKER_VOLUME)));
    if (next_pct != cur_pct && (now_u - last_disp_update_ms() >= 42U)) {
      rt_.set_num_val(UiNumberId::SPEAKER_VOLUME, static_cast<float>(next_pct));
      if (rs.nav.quick_actions_open) {
        int qy0 = 0, qy1 = SCREEN_H - 1;
        quick_actions_row_dirty_band(0, qy0, qy1);
        rt_.schedule_band_disp(qy0, qy1);
      } else {
        rt_.schedule_slider_band_disp(*sl);
      }
    }
  };

  auto drag_bri_num = [&](UiNumberId nid, const HitRegion *sl) {
    const int next_pct = std::clamp(1 + static_cast<int>(std::lround(sl->norm_x(tx) * 99.0f)), 1, 100);
    const int cur_pct = static_cast<int>(std::lround(rt_.num_val(nid)));
    if (next_pct != cur_pct && (now_u - last_disp_update_ms() >= 42U)) {
      rt_.set_num_val(nid, static_cast<float>(next_pct));
      rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
      rt_.schedule_slider_band_disp(*sl);
    }
  };

  if (rs.nav.quick_actions_open) {
    const HitRegion *qa_sl = frame_hits().hit_test(gest.start_x, gest.start_y, kHitHorizSlider);
    if (qa_sl != nullptr &&
        (gest.axis_lock == GestureAxisLock::Slider ||
         (gest.axis_lock != GestureAxisLock::Vertical &&
          std::abs(dx) >= ly.drag_start() && is_axis_dominant(dx, dy)))) {
      gest.axis_lock = GestureAxisLock::Slider;
      gest.tap_cancelled = true;
      if (qa_sl->widget_id == WidgetId::QUICK_VOL_SLIDER) {
        drag_local_spk_vol(qa_sl);
        return;
      }
      if (qa_sl->widget_id == WidgetId::QUICK_BRI_SLIDER) {
        const auto bri = resolve_active_brightness_target(
            prefs, weather_state().sun_state, rt_.time_valid, rt_.time_valid ? rt_.time_hour : 12,
            area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
        if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
            bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
          const int next_pct = std::clamp(1 + static_cast<int>(std::lround(qa_sl->norm_x(tx) * 99.0f)), 1, 100);
          if (next_pct != static_cast<int>(bri.pct) && (now_u - last_disp_update_ms() >= 42U)) {
            const bool entering_override = (bri.kind == ActiveBrightnessTargetKind::AMBIENT);
            rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
            rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
            if (entering_override) {
              rt_.schedule_disp();
            } else {
              rt_.schedule_slider_band_disp(*qa_sl);
            }
          }
          return;
        }
        drag_bri_num(TouchGestureEngine::brightness_number_id_for_kind_(bri.kind), qa_sl);
        return;
      }
    }
    (void)try_commit_kinematic_swipe_(false, now_u);
    return;
  }

  const HitRegion *lyr_start_hit =
      (rs.nav.gui_page == PageId::MUSIC && rs.music.view == MusicView::LYRICS)
          ? frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap)
          : nullptr;
  const bool started_on_lyrics_ctrl =
      (lyr_start_hit != nullptr &&
       (lyr_start_hit->widget_id == WidgetId::MUSIC_LYRICS_HUD_BTN ||
        lyr_start_hit->widget_id == WidgetId::MUSIC_PREV_BTN ||
        lyr_start_hit->widget_id == WidgetId::MUSIC_PLAY_PAUSE ||
        lyr_start_hit->widget_id == WidgetId::MUSIC_NEXT_BTN ||
        lyr_start_hit->widget_id == WidgetId::MUSIC_LYRIC_SYNC_BTN));

  const bool is_lyrics_scroll =
      (rs.music.view == MusicView::LYRICS && rs.music.drilldown == MusicDrilldown::NONE &&
       (!rs.music.hud_active
            ? (gest.start_y < ly.home_zone_y())
            : (gest.start_y < compute_music_lyrics_transport_geom(
                                  SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                  LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
                                  LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0)
                                  .vp_bot)));
  const bool is_info_scroll =
      (rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::TRACK_INFO &&
       gest.start_y < ly.chin_guard_y());
  if (rs.nav.gui_page == PageId::MUSIC &&
      rs.music.takeover == MusicTakeover::NONE &&
      (is_lyrics_scroll || is_info_scroll) &&
      !started_on_lyrics_ctrl &&
      !(gest.axis_lock != GestureAxisLock::Slider && gest.start_y <= ly.top_edge_zone_y() && dy > 0) &&
      (gest.axis_lock == GestureAxisLock::Slider ||
       (gest.axis_lock != GestureAxisLock::Horizontal &&
        std::abs(dy) >= ly.drag_start() && is_axis_dominant(dy, dx)))) {
    gest.axis_lock = GestureAxisLock::Slider;
    gest.tap_cancelled = true;
    const int step_px = music_scroll_last_y_ - ty;
    music_scroll_last_y_ = ty;
    if (rs.music.hud_active) rs.music.hud_timer = now_u;
    if (step_px != 0) {
      if (is_lyrics_scroll) {
        auto &lyr = rs.music.lyrics;
        lyr.scroll_px = std::max(0, lyr.scroll_px + step_px);
        lyr.target_scroll_px = lyr.scroll_px;
        lyr.scroll_anim_start_ms = 0U;
        lyr.manual_override_until_ms = now_u + 6000U;
      } else {
        rs.music.info_scroll_px = std::max(0, rs.music.info_scroll_px + step_px);
      }
      if (now_u - last_disp_update_ms() >= 36U) rt_.schedule_disp();
    }
    return;
  }

  const HitRegion *sl_hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitHorizSlider);
  if (sl_hit != nullptr &&
      (gest.axis_lock == GestureAxisLock::Slider ||
       (gest.axis_lock != GestureAxisLock::Vertical &&
        std::abs(dx) >= ly.drag_start() && is_axis_dominant(dx, dy)))) {
    gest.axis_lock = GestureAxisLock::Slider;
    gest.tap_cancelled = true;
    if (sl_hit->widget_id == WidgetId::MUSIC_SCRUB_BAR &&
        rs.nav.gui_page == PageId::MUSIC && rs.music.takeover == MusicTakeover::SCRUB) {
      rs.music.takeover_interacted_ms = (now_u == 0U) ? 1U : now_u;
      const float dur = media_state().duration;
      if (!std::isnan(dur) && dur > 0.0f && (now_u - last_disp_update_ms() >= 42U)) {
        rs.music.pos_base = sl_hit->norm_x(tx) * dur;
        rs.music.pos_sync_time = now_u;
        rt_.schedule_disp();
      }
      return;
    }
    if (sl_hit->widget_id == WidgetId::LIGHT_TEMP_SLIDER &&
        rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
      rs.area.light_insp_local_edit_ms = (now_u == 0U) ? 1U : now_u;
      const int min_k = std::clamp(static_cast<int>(rs.area.light_insp_min_kelvin), 1500, 9000);
      const int max_k = std::max(min_k + 200, std::clamp(static_cast<int>(rs.area.light_insp_max_kelvin), 1700, 10000));
      const int raw_k = min_k +
          static_cast<int>(sl_hit->norm_x(tx) * static_cast<float>(max_k - min_k));
      const int next_k = std::clamp(((raw_k + 50) / 100) * 100, min_k, max_k);
      if (next_k != light_insp_kelvin() && (now_u - last_disp_update_ms() >= 42U)) {
        light_insp_kelvin() = next_k;
        rt_.schedule_slider_band_disp(*sl_hit);
      }
      return;
    }
    if (sl_hit->widget_id == WidgetId::LIGHT_BRI_SLIDER &&
        rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
      rs.area.light_insp_local_edit_ms = (now_u == 0U) ? 1U : now_u;
      const int raw_b = static_cast<int>(sl_hit->norm_x(tx) * 100.0f);
      const int next_b = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
      if (next_b != light_insp_bri_pct() && (now_u - last_disp_update_ms() >= 42U)) {
        light_insp_bri_pct() = next_b;
        light_insp_active() = (next_b > 0);
        if (light_insp_domain() == "cover" || light_insp_domain() == "fan") {
          rt_.schedule_disp();
        } else {
          rt_.schedule_slider_band_disp(*sl_hit);
        }
      }
      return;
    }
    if (sl_hit->widget_id == WidgetId::SYS_BRI_SLIDER &&
        rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::DISPLAY) {
      const auto bri = resolve_active_brightness_target(
          prefs, weather_state().sun_state, rt_.time_valid, rt_.time_valid ? rt_.time_hour : 12,
          area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
      if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
          bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
        const int next_pct = std::clamp(1 + static_cast<int>(std::lround(sl_hit->norm_x(tx) * 99.0f)), 1, 100);
        if (next_pct != static_cast<int>(bri.pct) && (now_u - last_disp_update_ms() >= 42U)) {
          rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
          rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
          rt_.schedule_slider_band_disp(*sl_hit);
        }
        return;
      }
      drag_bri_num(TouchGestureEngine::brightness_number_id_for_kind_(bri.kind), sl_hit);
      return;
    }
    if (sl_hit->widget_id == WidgetId::SYS_ALERT_VOL_SLIDER &&
        rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::AUDIO) {
      const int raw = static_cast<int>(std::lround(sl_hit->norm_x(tx) * 80.0f));
      const int next_pct = std::clamp(20 + ((raw + 2) / 5) * 5, 20, 100);
      const int cur_pct = static_cast<int>(std::lround(rt_.num_val(UiNumberId::ALERT_VOLUME)));
      if (next_pct != cur_pct && (now_u - last_disp_update_ms() >= 42U)) {
        rt_.set_num_val(UiNumberId::ALERT_VOLUME, static_cast<float>(next_pct));
        rt_.schedule_slider_band_disp(*sl_hit);
      }
      return;
    }
  }

  if (rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL &&
      light_insp_domain() == "light" &&
      area_light_insp_shows_color_wheel(rs.area.light_insp_caps, light_insp_mode())) {
    const auto wg = area_light_insp_wheel_geom(rs.area.light_insp_caps);
    float hue = 0.0f, sat = 1.0f;
    const bool started_on_wheel =
        wheel_drag_dirty_ ||
        (gest.axis_lock == GestureAxisLock::Slider) ||
        ui::hsv_wheel_pick(gest.start_x, gest.start_y, wg, hue, sat);
    if (started_on_wheel && ui::hsv_wheel_pick(tx, ty, wg, hue, sat)) {
      wheel_drag_dirty_ = true;
      gest.axis_lock = GestureAxisLock::Slider;
      gest.tap_cancelled = true;
      rs.area.light_insp_local_edit_ms = (now_u == 0U) ? 1U : now_u;
      light_insp_active() = true;
      if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
      light_insp_hue_deg() = hue;
      light_insp_sat() = sat;
      update_light_inspector_hex(hue, sat);
      const int r_out = (wg.max_r_px > 0) ? wg.max_r_px : dp_px(wg.outer_r_466);
      if (now_u - last_disp_update_ms() >= 42U) {
        rt_.schedule_band_disp(std::max(0, wg.cy - r_out - 14), std::min(SCREEN_H - 1, wg.cy + r_out + 14));
      }
      return;
    }
  }

  if (!gest.long_press_armed) cancel_core_timeout(kTimeoutTouchLongPressId);
  if (try_commit_long_press_(now_u)) return;
  (void)try_commit_kinematic_swipe_(false, now_u);
}

bool TouchGestureEngine::try_commit_long_press_(uint32_t now_ms) {
  auto &gest = touch_gesture();
  if (!gest.should_fire_long_press(now_ms)) return false;

  auto &rs = runtime_state();
  const HitRegion *reg = frame_hits().find_by_id_param(gest.long_press_wid, gest.long_press_param);
  if (compute_touch_context(rs) != gest.start_context ||
      (reg != nullptr && !reg->contains_padded(gest.last_x, gest.last_y))) {
    gest.long_press_armed = false;
    cancel_core_timeout(kTimeoutTouchLongPressId);
    return false;
  }

  gest.mark_long_press_fired();
  cancel_core_timeout(kTimeoutTouchLongPressId);

  if (rs.nav.gui_page == PageId::MUSIC &&
      gest.long_press_wid >= WidgetId::MODE_BAR_SLOT_BASE &&
      gest.long_press_wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
      static_cast<int>(gest.long_press_param) == kMusicVolumeModeSlot) {
    if (music_has_mute_cap(media_state())) {
      const uint32_t tkey =
          make_tap_target_key(rs.nav.gui_page, gest.long_press_wid, gest.long_press_param);
      if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        TouchGestureEngine::do_music_toggle_mute_(rt_, now_ms, rs.music.takeover == MusicTakeover::VOLUME);
        return true;
      }
    }
    rt_.schedule_disp();
    return true;
  }

  if (rs.nav.gui_page == PageId::MUSIC &&
      ((gest.long_press_wid >= WidgetId::LIST_SLOT_BASE &&
        gest.long_press_wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots) ||
       (gest.long_press_wid >= WidgetId::MUSIC_ROW_PLAY_BASE &&
        gest.long_press_wid < WidgetId::MUSIC_ROW_PLAY_BASE + kMaxListSlots))) {
    if (TouchGestureEngine::open_music_row_action_sheet_(gest.long_press_param, rs, now_ms)) {
      mark_dirty_full();
      rt_.schedule_disp();
      return true;
    }
  }

  if (rs.nav.gui_page == PageId::REMOTE) {
    const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
    rs.remote.active_slot = act_slot;
    if (gest.long_press_wid >= WidgetId::MODE_BAR_SLOT_BASE &&
        gest.long_press_wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      const auto slot_kind = map_remote_mode_bar_slot(
          static_cast<int>(gest.long_press_param), remote_has_mic_slot(rs));
      if (slot_kind == RemModeSlot::VOLUME) {
        if ((remote_vol_caps() & kRemVolMute) != 0U) {
          const uint32_t tkey =
              make_tap_target_key(rs.nav.gui_page, gest.long_press_wid, gest.long_press_param);
          if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            TouchGestureEngine::do_remote_toggle_mute_(
                act_slot, rt_, now_ms, rs.nav.remote_subpage == RemoteSubpage::VOLUME);
            return true;
          }
        }
        rt_.schedule_disp();
        return true;
      }
      int remote_key = -1;
      bool is_lp_flag = true;
      switch (slot_kind) {
        case RemModeSlot::BACK:
          if (rs.nav.remote_subpage == RemoteSubpage::DPAD) remote_key = 5;
          break;
        case RemModeSlot::HOME:
          remote_key = 6;
          break;
        case RemModeSlot::MIC:
        default:
          break;
      }
      if (remote_key >= 0) {
        const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, gest.long_press_wid, gest.long_press_param);
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          TouchGestureEngine::do_remote_send_key_(remote_key, act_slot, is_lp_flag, now_ms);
          if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
            rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
          }
          rt_.schedule_disp();
          return true;
        }
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      const int remote_key = TouchGestureEngine::remote_key_for_widget_(gest.long_press_wid);
      if (remote_key >= 0) {
        const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, gest.long_press_wid, gest.long_press_param);
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          TouchGestureEngine::do_remote_send_key_(remote_key, act_slot, true, now_ms);
          rt_.schedule_disp();
          return true;
        }
      }
    }
  }
  rt_.schedule_disp();
  return true;
}



void TouchGestureEngine::on_input_event(const std::string &action, int delta, uint32_t now_in) {
  auto &rs = runtime_state();

  if (rs.nav.ota_in_progress) return;

  if (rs.showcase.reel_active) {
    const bool was_dark = (rs.nav.display_power_state != 0 || !rt_.panel_is_on);
    (void)clear_showcase(now_in);
    rt_.cmd(UiHostCmd::APPLY_THEME_PRESET);
    rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
    rt_.apply_power_policy();
    if (was_dark) {
      note_wake_reason(WakeReason::CROWN);
      rt_.cmd(UiHostCmd::WAKE_TO_ACTIVE);
    } else {
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return;
  }

  if (rs.nav.display_power_state != 0 || !rt_.panel_is_on) {
    note_wake_reason(WakeReason::CROWN);
    rt_.cmd(UiHostCmd::WAKE_TO_ACTIVE);
    return;
  }

  display_lifecycle().note_activity(now_in);
  last_user_touch_ms() = now_in;
  activate_ui_focus(now_in);

  // Voice Assistant cancels immediately on hardware input (exempt during live doorbell PTT reply — D-066)
  if (!rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active &&
      should_va_takeover_preempt(rs.voice.active, !rs.voice.status_text.empty(),
                                 rs.voice.intercom_turn, rs.nav.gui_page,
                                 rs.cameras.doorbell_live_popup_active)) {
    rt_.cmd(UiHostCmd::CANCEL_VOICE_ASSISTANT);
    return;
  }
  if (rs.showcase.has_va_preview(now_in)) {
    rs.showcase.va_stage = 0U;
    rt_.apply_power_policy();
    mark_dirty_full();
    rt_.schedule_disp();
    return;
  }

  std::string act = action;
  for (char &c : act) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  int step = delta;
  if (step == 0) {
    if (act == "next" || act == "right" || act == "down" || act == "cw") step = 1;
    else if (act == "prev" || act == "left" || act == "up" || act == "ccw") step = -1;
  }

  if (act == "quick_actions") {
    if (!rs.nav.is_hibernating && !rs.alarms.ringing && !rs.timers.ringing &&
        !rs.alarms.find_my_active && !rs.alert.active &&
        !ui::pin_pad_state().open && !shortcut_confirm_state().open) {
      rs.nav.quick_actions_open = true;
      ui_focus_index() = 0;
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return;
  }

  const auto can_escape_clock = [&]() noexcept -> bool {
    return rs.nav.gui_page == PageId::CLOCK &&
           (persisted_prefs().home_screen_enabled || !is_on_anchor_root(rs));
  };

  if (act == "home") {
    if (rs.nav.quick_actions_open) {
      rs.nav.quick_actions_open = false;
      ui_focus_index() = 0;
      mark_dirty_full();
      rt_.schedule_disp();
      return;
    }
    if (can_go_home(rs) || can_escape_clock()) {
      ui_focus_index() = 0;
      navigate_home(now_in);
    }
    return;
  }

  if (act == "back") {
    if (ui::pin_pad_state().open) {
      TouchGestureEngine::scrub_pin_and_pending_(*this, rs, true);
      ui_focus_index() = 0;
      mark_dirty_full();
      rt_.schedule_disp();
      return;
    }
    if (shortcut_confirm_state().open) {
      shortcut_confirm_state().clear();
      ui_focus_index() = 0;
      mark_dirty_full();
      rt_.schedule_disp();
      return;
    }
    if (rs.nav.quick_actions_open) {
      rs.nav.quick_actions_open = false;
      ui_focus_index() = 0;
      mark_dirty_full();
      rt_.schedule_disp();
      return;
    }
    if (rs.nav.gui_page == PageId::MUSIC &&
        TouchGestureEngine::handle_music_back_step_(rs, rt_, now_in)) {
      ui_focus_index() = 0;
      activate_ui_focus(now_in);
      return;
    }
    if (rs.nav.gui_page == PageId::REMOTE) {
      if (remote_dictation_active(rs)) {
        stop_remote_dictation_if_active(rs, rt_, now_in, "Cancelled");
        ui_focus_index() = 0;
        activate_ui_focus(now_in);
        mark_dirty_full();
        rt_.schedule_disp();
        return;
      }
      if (rs.nav.remote_subpage != RemoteSubpage::DPAD) {
        rs.nav.remote_subpage = RemoteSubpage::DPAD;
        ui_focus_index() = 0;
        activate_ui_focus(now_in);
        mark_dirty_full();
        rt_.schedule_disp();
        return;
      }
    }
    if (rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT) {
      on_touch_down(SCREEN_CX, SCREEN_CY, now_in);
      if (touch_gesture().active) on_touch_up(now_in);
      ui_focus_index() = 0;
      activate_ui_focus(now_in);
      return;
    }
    const HitRegion *back_reg = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    if (back_reg != nullptr) {
      on_touch_down(back_reg->cx(), back_reg->cy(), now_in);
      if (touch_gesture().active) on_touch_up(now_in);
      ui_focus_index() = 0;
      activate_ui_focus(now_in);
      return;
    }
    if (can_go_home(rs) || can_escape_clock()) {
      ui_focus_index() = 0;
      navigate_home(now_in);
    }
    return;
  }

  const int focus_cnt = frame_hits().focus_count();

  if (step != 0) {
    if (!ui::pin_pad_state().open && !shortcut_confirm_state().open &&
        !rs.nav.quick_actions_open &&
        !rs.alarms.ringing && !rs.timers.ringing &&
        !rs.alarms.find_my_active && !rs.alert.active) {
      const int a_cnt = std::min<int>(persisted_prefs().alarm_count, kMaxAlarms);
      if (rs.nav.gui_page == PageId::TIME &&
          rs.nav.time_subpage == TimeSubpage::ALARMS &&
          rs.alarms.edit_idx >= 1 && rs.alarms.edit_idx <= a_cnt) {
        auto &ap = persisted_prefs().alarms[rs.alarms.edit_idx - 1];
        if (rs.nav.alarm_edit_field == 0) {
          ap.hour = static_cast<uint8_t>((static_cast<int>(ap.hour) + 24 + (step % 24)) % 24);
        } else {
          ap.minute = static_cast<uint8_t>((static_cast<int>(ap.minute) + 60 + (step % 60)) % 60);
        }
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        rt_.schedule_disp();
        return;
      }
      if (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game == 0 && !rs.nav.menu_scroll_active) {
        const int game_cnt = active_games_launcher_count(persisted_prefs());
        if (game_cnt > 1) {
          const int cur_slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
          rs.nav.game_carousel_idx = cur_slot;
          rs.nav.menu_scroll_active = true;
          rs.nav.menu_scroll_dir = (step > 0) ? 1 : -1;
          rs.nav.menu_scroll_target_page = step_wrap(cur_slot, step, game_cnt);
          rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
          return;
        }
      }
    }
    if (focus_cnt > 0) {
      ui_focus_index() = step_wrap(ui_focus_index(), step, focus_cnt);
      rt_.schedule_disp();
    }
    return;
  }

  if (act == "select" || act == "enter") {
    if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
      const HitRegion *foc = frame_hits().focus_at(ui_focus_index());
      if (foc != nullptr) {
        on_touch_down(foc->cx(), foc->cy(), now_in);
      } else {
        rs.alarms.ringing = false;
        rs.timers.ringing = false;
        rs.alarms.find_my_active = false;
        latter_core::check_and_emit_timer_alarm_state(now_in);
        rt_.cmd(UiHostCmd::STOP_ALARM_SOUND);
        mark_dirty_full();
        rt_.schedule_disp();
      }
      return;
    }
    if (ui::pin_pad_state().open) {
      const HitRegion *foc = frame_hits().focus_at(ui_focus_index());
      if (foc != nullptr) {
        on_touch_down(foc->cx(), foc->cy(), now_in);
        activate_ui_focus(now_in);
      }
      return;
    }
    if (rs.alert.active) {
      const HitRegion *foc = frame_hits().focus_at(ui_focus_index());
      if (foc != nullptr) {
        on_touch_down(foc->cx(), foc->cy(), now_in);
      } else {
        rt_.cmd(UiHostCmd::DISMISS_NOTIFICATION);
      }
      return;
    }
    if (!rs.nav.quick_actions_open &&
        rs.nav.gui_page == PageId::TIME &&
        rs.nav.time_subpage == TimeSubpage::ALARMS &&
        rs.alarms.edit_idx >= 1 && rs.alarms.edit_idx <= static_cast<int>(kMaxAlarms)) {
      rs.nav.alarm_edit_field = (rs.nav.alarm_edit_field == 0) ? 1 : 0;
      rt_.schedule_disp();
      return;
    }
    const HitRegion *foc = frame_hits().focus_at(ui_focus_index());
    if (foc != nullptr) {
      const int pre_ctx = compute_touch_context(rs);
      on_touch_down(foc->cx(), foc->cy(), now_in);
      if (touch_gesture().active) on_touch_up(now_in);
      if (compute_touch_context(rs) != pre_ctx) {
        ui_focus_index() = 0;
      }
      activate_ui_focus(now_in);
    } else if (can_escape_clock()) {
      ui_focus_index() = 0;
      if (persisted_prefs().home_screen_enabled) {
        rs.nav.gui_page = PageId::HOME;
        rs.nav.home_subpage = 0;
        mark_dirty_full();
        rt_.schedule_disp();
      } else {
        navigate_home(now_in);
      }
    } else if (rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT) {
      on_touch_down(SCREEN_CX, SCREEN_CY, now_in);
      if (touch_gesture().active) on_touch_up(now_in);
      activate_ui_focus(now_in);
    } else if (rs.nav.gui_page == PageId::CAMERAS &&
               !rs.cameras.hud_active && !rs.cameras.quick_reply_open &&
               (rs.cameras.tab == CamerasTab::SINGLE ||
                rs.cameras.tab == CamerasTab::CAROUSEL ||
                rs.cameras.tab == CamerasTab::PINNED)) {
      rs.cameras.hud_active = true;
      rs.cameras.hud_timer = now_in;
      mark_dirty_full();
      rt_.schedule_disp();
      activate_ui_focus(now_in);
    } else if (rs.nav.gui_page == PageId::MUSIC &&
               rs.music.view == MusicView::NOW_PLAYING &&
               rs.music.drilldown == MusicDrilldown::NONE &&
               rs.music.takeover == MusicTakeover::NONE &&
               !rs.music.hud_active &&
               rt_.select_opt(UiSelectId::MUSIC_OVERLAY_STYLE) != "Always Visible") {
      rs.music.hud_active = true;
      rs.music.hud_timer = now_in;
      hud_just_woken_ms_ = now_in;
      mark_dirty_full();
      rt_.schedule_disp();
      activate_ui_focus(now_in);
    }
  }
}



bool TouchGestureEngine::allow_active_touch_down_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &rt = eng.rt_;

  if (rs.nav.ota_in_progress) {
    return false;
  }

  if (rs.nav.is_hibernating) {
    if (rs.nav.hibernate_countdown_val > 0) {
      rs.nav.is_hibernating = false;
      rs.nav.hibernate_countdown_val = 0;
      note_wake_reason(WakeReason::TOUCH);
      rt.cmd(UiHostCmd::WAKE_TO_ACTIVE);
    }
    return false;
  }

  // Standalone Showcase Reel: first physical touch immediately exits the reel and clears
  // volatile showcase overrides while keeping the user on the current screen (D-077).
  if (rs.showcase.reel_active) {
    const bool was_dark = (rs.nav.display_power_state != 0 || !rt.panel_is_on);
    (void)eng.clear_showcase(now_ms);
    rt.cmd(UiHostCmd::APPLY_THEME_PRESET);
    rt.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
    rt.apply_power_policy();
    if (was_dark) {
      note_wake_reason(WakeReason::TOUCH);
      rt.cmd(UiHostCmd::WAKE_TO_ACTIVE);
    } else {
      mark_dirty_full();
      rt.schedule_disp();
    }
    return false;
  }

  if (rs.nav.display_power_state != 0 || !rt.panel_is_on) {
    // Only Screen Off (state 2 or physical panel off) is gated by tap_to_wake; a visible
    // Screensaver (state 1 with panel on) always wakes cleanly on a single tap.
    if (rs.nav.display_power_state == 2 || !rt.panel_is_on) {
      const std::string_view tw_mode = rt.select_opt(UiSelectId::TAP_WAKE_MODE);
      if (!accept_screen_off_tap(tw_mode, rt.usb_connected, now_ms)) return false;
    }
    note_wake_reason(WakeReason::TOUCH);
    rt.cmd(UiHostCmd::WAKE_TO_ACTIVE);
    return false;
  }

  if (now_ms - last_screen_wake_ms() < TOUCH_DEBOUNCE_WAKE) {
    if (latter_core::profiler_enabled()) {
      LATTER_PROF_LOGI("[PROF:TOUCH_BLOCKED] x=%d y=%d page=%d reason=WAKE_DEBOUNCE",
                       tx, ty, rs.nav.gui_page);
    }
    return false;
  }

  if (now_ms - eng.last_touch_activity_ms_ > 1000U) {
    eng.last_touch_activity_ms_ = now_ms;
    display_lifecycle().note_activity(now_ms);
  }
  return true;
}

void TouchGestureEngine::tick(uint32_t now_ms, bool from_render_frame) {
  auto &rs = runtime_state();
  auto &pp = ui::pin_pad_state();
  if (pp.open && pp.last_activity_ms > 0U &&
      static_cast<uint32_t>(now_ms - pp.last_activity_ms) >= ui::PinPadModalState::kAutoDismissMs) {
    TouchGestureEngine::scrub_pin_and_pending_(*this, rs, true);
    mark_dirty_full();
    if (!from_render_frame) rt_.schedule_disp();
  }
  auto &sc = shortcut_confirm_state();
  if (sc.open && sc.opened_ms > 0U &&
      static_cast<uint32_t>(now_ms - sc.opened_ms) >= ShortcutConfirmState::kAutoDismissMs) {
    sc.clear();
    mark_dirty_full();
    if (!from_render_frame) rt_.schedule_disp();
  }
  if (rs.music.expire_optimistic_holdoffs(media_state(), now_ms)) {
    mark_dirty_full();
    if (!from_render_frame) rt_.schedule_disp();
  }
  if (rs.nav.gui_page == PageId::MUSIC && !touch_gesture().active &&
      rs.music.takeover_interacted_ms > 0U) {
    const uint32_t idle_ms = (now_ms >= rs.music.takeover_interacted_ms)
                                 ? (now_ms - rs.music.takeover_interacted_ms)
                                 : 0U;
    if ((rs.music.takeover == MusicTakeover::SCRUB || rs.music.takeover == MusicTakeover::VOLUME) &&
        idle_ms >= 5000U) {
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.hud_active = true;
      rs.music.hud_timer = now_ms;
      mark_dirty_full();
      if (!from_render_frame) rt_.schedule_disp();
    }
  }
  if (rs.nav.gui_page != PageId::REMOTE) {
    rs.remote.mode_bar_win_start = 0;
  }
  (void)try_commit_long_press_(now_ms);
  {
    auto &gest = touch_gesture();
    if (gest.active && gest.repeat_armed) {
      const bool valid_dpad = (rs.nav.gui_page == PageId::REMOTE &&
                               rs.nav.remote_subpage == RemoteSubpage::DPAD);
      const bool valid_vol = (rs.nav.gui_page == PageId::REMOTE &&
                              rs.nav.remote_subpage == RemoteSubpage::VOLUME);
      const bool valid_music_vol = (rs.nav.gui_page == PageId::MUSIC &&
                                    rs.music.takeover == MusicTakeover::VOLUME);
      if ((!valid_dpad && !valid_vol && !valid_music_vol) ||
          compute_touch_context(rs) != gest.start_context) {
        gest.clear_repeat();
        cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
      } else if (gest.should_fire_repeat(now_ms, kRemoteDpadRepeatDelayMs, kRemoteDpadRepeatIntervalMs)) {
        if (valid_music_vol) {
          if (gest.repeat_wid == WidgetId::MUSIC_VOL_UP_STEP ||
              gest.repeat_wid == WidgetId::MUSIC_VOL_DOWN_STEP) {
            TouchGestureEngine::do_music_step_volume_(
                (gest.repeat_wid == WidgetId::MUSIC_VOL_UP_STEP) ? 1 : -1,
                rt_, now_ms, from_render_frame);
            gest.mark_repeat_fired(now_ms);
            schedule_core_timeout(kTimeoutRemoteDpadRepeatId, kRemoteDpadRepeatIntervalMs, []() {
              touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
            });
          } else {
            gest.clear_repeat();
            cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
          }
        } else {
          const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
          rs.remote.active_slot = act_slot;
          if (valid_dpad) {
            const int rkey = TouchGestureEngine::remote_key_for_widget_(gest.repeat_wid);
            if (rkey >= 0 && rkey <= 3) {
              TouchGestureEngine::do_remote_send_key_(rkey, act_slot, false, now_ms);
              gest.mark_repeat_fired(now_ms);
              schedule_core_timeout(kTimeoutRemoteDpadRepeatId, kRemoteDpadRepeatIntervalMs, []() {
                touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
              });
              int fy0 = 0, fy1 = SCREEN_H - 1;
              remote_dpad_feedback_dirty_band(fy0, fy1);
              if (from_render_frame) {
                mark_dirty_band(fy0, fy1);
              } else {
                rt_.schedule_band_disp(fy0, fy1);
              }
            } else {
              gest.clear_repeat();
              cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
            }
          } else if (gest.repeat_wid == WidgetId::REMOTE_VOL_UP ||
                     gest.repeat_wid == WidgetId::REMOTE_VOL_DOWN) {
            TouchGestureEngine::do_remote_step_volume_(
                (gest.repeat_wid == WidgetId::REMOTE_VOL_UP) ? 1 : -1,
                act_slot, rt_, now_ms, from_render_frame);
            gest.mark_repeat_fired(now_ms);
            schedule_core_timeout(kTimeoutRemoteDpadRepeatId, kRemoteDpadRepeatIntervalMs, []() {
              touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
            });
          } else {
            gest.clear_repeat();
            cancel_core_timeout(kTimeoutRemoteDpadRepeatId);
          }
        }
      }
    }
  }
  if (step_remote_volume_auto_return(now_ms, touch_gesture().active)) {
    if (!from_render_frame) rt_.schedule_disp();
  }
}

std::string_view UiTouchRuntime::select_opt(UiSelectId sid) const noexcept {
  using S = UiSelectId;
  const auto &p = persisted_prefs();
  switch (sid) {
    case S::TAP_WAKE_MODE: return pref_tap_to_wake_cstr(p);
    case S::MUSIC_OVERLAY_STYLE: return pref_music_overlay_style_cstr(p);
    case S::MUSIC_AUTO_OPEN: return pref_music_auto_open_cstr(p);
    case S::NAV_BAR_OVERFLOW: return pref_nav_bar_overflow_cstr(p);
    case S::MUSIC_FULLSCREEN_ART_MODE: return pref_album_art_style_cstr(p);
    case S::MUSIC_ALBUM_SORT_ORDER: return pref_album_sort_order_cstr(p);
    case S::MUSIC_ARTIST_ALBUM_SORT_ORDER: return pref_artist_album_sort_order_cstr(p);
    case S::MUSIC_PODCAST_SORT_ORDER: return pref_podcast_sort_order_cstr(p);
    case S::VA_WAKE_WORD_MODE: return pref_wake_word_mode_cstr(p);
    case S::VA_VISUAL_PROFILE: return pref_va_visual_profile_cstr(p);
    case S::WW_SENS_OKAY_NABU: return pref_ww_sens_cstr(p.ww_sens_okay_nabu);
    case S::WW_SENS_HEY_LUNA: return pref_ww_sens_cstr(p.ww_sens_hey_luna);
    case S::WW_SENS_HEY_JARVIS: return pref_ww_sens_cstr(p.ww_sens_hey_jarvis);
    case S::WW_SENS_HEY_MYCROFT: return pref_ww_sens_cstr(p.ww_sens_hey_mycroft);
    case S::WW_SENS_ALEXA: return pref_ww_sens_cstr(p.ww_sens_alexa);
    case S::THEME_PALETTE: return pref_color_profile_cstr(p);
    case S::GLASS_STYLE: return pref_glass_style_cstr(p);
    case S::PICKUP_WAKE_MODE: return pref_pickup_to_wake_cstr(p);
    case S::DISPLAY_OFF_TIMEOUT: return pref_battery_screen_timeout_cstr(p);
    case S::SCREENSAVER_MODE: return pref_screensaver_mode_cstr(p);
    case S::SCREENSAVER_STYLE: return pref_screensaver_style_cstr(p);
    case S::SCREENSAVER_DOCKED_TIMEOUT: return pref_docked_idle_timeout_cstr(p);
    case S::HIBERNATE_TIMEOUT_MODE: return pref_battery_hibernate_timeout_cstr(p);
    case S::DEFAULT_START_APP: return pref_start_screen_cstr(p);
    case S::CLOCK_FACE_STYLE: return pref_clock_face_cstr(p);
    case S::TIME_FORMAT: return pref_time_format_cstr(p);
    case S::HOME_CLOCK_TAP_ACTION: return pref_home_clock_tap_cstr(p);
    case S::HOME_DATE_TAP_ACTION: return pref_home_date_tap_cstr(p);
    case S::HOME_WEATHER_TAP_ACTION: return pref_home_weather_tap_cstr(p);
    case S::AUTO_BRIGHTNESS_MODE: return pref_auto_brightness_mode_cstr(p);
    case S::BEDTIME_DISPLAY: return pref_bedtime_display_cstr(p);
    case S::CAMERA_DEFAULT_VIEW: return pref_camera_default_view_cstr(p);
    case S::CAMERA_CAROUSEL_INTERVAL: return pref_camera_carousel_interval_cstr(p);
    case S::CAMERA_FRAMING: return pref_camera_framing_cstr(p);
    case S::CAMERA_STREAM_MODE: return pref_camera_stream_mode_cstr(p);
    case S::CAMERA_DOORBELL_POPUP: return pref_camera_doorbell_popup_cstr(p);
    case S::BLE_BEACON_MODE: return pref_ble_beacon_mode_cstr(p);
  }
  return {};
}

void UiTouchRuntime::set_select_opt(UiSelectId sid, std::string_view opt, bool /*pub*/) const {
  using S = UiSelectId;
  using K = PrefKey;
  K pk = K::COUNT;
  switch (sid) {
    case S::TAP_WAKE_MODE: pk = K::TAP_TO_WAKE; break;
    case S::MUSIC_OVERLAY_STYLE: pk = K::MUSIC_OVERLAY_STYLE; break;
    case S::MUSIC_AUTO_OPEN: pk = K::MUSIC_AUTO_OPEN; break;
    case S::NAV_BAR_OVERFLOW: pk = K::NAV_BAR_OVERFLOW; break;
    case S::MUSIC_FULLSCREEN_ART_MODE: pk = K::ALBUM_ART_STYLE; break;
    case S::MUSIC_ALBUM_SORT_ORDER: pk = K::ALBUM_SORT_ORDER; break;
    case S::MUSIC_ARTIST_ALBUM_SORT_ORDER: pk = K::ARTIST_ALBUM_SORT_ORDER; break;
    case S::MUSIC_PODCAST_SORT_ORDER: pk = K::PODCAST_SORT_ORDER; break;
    case S::VA_WAKE_WORD_MODE: pk = K::WAKE_WORD_MODE; break;
    case S::VA_VISUAL_PROFILE: pk = K::VA_VISUAL_PROFILE; break;
    case S::WW_SENS_OKAY_NABU: pk = K::WW_SENS_OKAY_NABU; break;
    case S::WW_SENS_HEY_LUNA: pk = K::WW_SENS_HEY_LUNA; break;
    case S::WW_SENS_HEY_JARVIS: pk = K::WW_SENS_HEY_JARVIS; break;
    case S::WW_SENS_HEY_MYCROFT: pk = K::WW_SENS_HEY_MYCROFT; break;
    case S::WW_SENS_ALEXA: pk = K::WW_SENS_ALEXA; break;
    case S::THEME_PALETTE: pk = K::COLOR_PROFILE; break;
    case S::GLASS_STYLE: pk = K::GLASS_STYLE; break;
    case S::PICKUP_WAKE_MODE: pk = K::PICKUP_TO_WAKE; break;
    case S::DISPLAY_OFF_TIMEOUT: pk = K::BATTERY_SCREEN_TIMEOUT; break;
    case S::SCREENSAVER_MODE: pk = K::SCREENSAVER_MODE; break;
    case S::SCREENSAVER_STYLE: pk = K::SCREENSAVER_STYLE; break;
    case S::SCREENSAVER_DOCKED_TIMEOUT: pk = K::DOCKED_IDLE_TIMEOUT; break;
    case S::HIBERNATE_TIMEOUT_MODE: pk = K::BATTERY_HIBERNATE_TIMEOUT; break;
    case S::DEFAULT_START_APP: pk = K::START_SCREEN; break;
    case S::CLOCK_FACE_STYLE: pk = K::CLOCK_FACE; break;
    case S::TIME_FORMAT: pk = K::TIME_FORMAT; break;
    case S::HOME_CLOCK_TAP_ACTION: pk = K::HOME_CLOCK_TAP_ACTION; break;
    case S::HOME_DATE_TAP_ACTION: pk = K::HOME_DATE_TAP_ACTION; break;
    case S::HOME_WEATHER_TAP_ACTION: pk = K::HOME_WEATHER_TAP_ACTION; break;
    case S::AUTO_BRIGHTNESS_MODE: pk = K::AUTO_BRIGHTNESS_MODE; break;
    case S::BEDTIME_DISPLAY: pk = K::BEDTIME_DISPLAY; break;
    case S::CAMERA_DEFAULT_VIEW: pk = K::CAMERA_DEFAULT_VIEW; break;
    case S::CAMERA_CAROUSEL_INTERVAL: pk = K::CAMERA_CAROUSEL_INTERVAL; break;
    case S::CAMERA_FRAMING: pk = K::CAMERA_FRAMING; break;
    case S::CAMERA_STREAM_MODE: pk = K::CAMERA_STREAM_MODE; break;
    case S::CAMERA_DOORBELL_POPUP: pk = K::CAMERA_DOORBELL_POPUP; break;
    case S::BLE_BEACON_MODE: pk = K::BLE_BEACON_MODE; break;
  }
  if (pk == K::COUNT) return;
  const uint32_t now_ms = TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms());
  uint32_t eff = 0U;
  if (latter_core::record_local_pref_edit(pk, opt, now_ms, eff)) {
    device_prefs_state().last_effects |= eff;
    cmd(UiHostCmd::APPLY_DEVICE_PREFS_EFFECTS);
  }
}

bool UiTouchRuntime::sw_state(UiSwitchId swid) const noexcept {
  using W = UiSwitchId;
  const auto &p = persisted_prefs();
  switch (swid) {
    case W::HOME_WEATHER_BG: return p.weather_background;
    case W::WEATHER_APP_BG: return p.weather_app_background;
    case W::HOME_WAKE_GREETING: return p.wake_greeting;
    case W::HOME_SHOW_DATE: return p.home_show_date;
    case W::HOME_SHOW_TIME: return p.home_show_time;
    case W::HOME_SHOW_WEATHER: return p.home_show_weather;
    case W::HOME_SHOW_BATTERY: return p.home_show_battery;
    case W::BLE_AREA_BEACON: return p.ble_beacon_enabled;
    case W::GAME_SOUND: return p.game_sound_effects;
    case W::VA_WAKE_SCREEN: return p.wake_screen_on_assist;
    case W::SCREENSAVER_PHOTO_CLOCK: return p.screensaver_photo_clock;
    case W::BEDTIME_MODE: return p.bedtime_active;
    case W::DO_NOT_DISTURB: return p.do_not_disturb;
  }
  return false;
}

void UiTouchRuntime::sw_toggle(UiSwitchId swid) const {
  using W = UiSwitchId;
  using K = PrefKey;
  const auto &p = persisted_prefs();
  K pk = K::COUNT;
  bool next_val = false;
  switch (swid) {
    case W::HOME_WEATHER_BG: pk = K::WEATHER_BACKGROUND; next_val = !p.weather_background; break;
    case W::WEATHER_APP_BG: pk = K::WEATHER_APP_BACKGROUND; next_val = !p.weather_app_background; break;
    case W::HOME_WAKE_GREETING: pk = K::WAKE_GREETING; next_val = !p.wake_greeting; break;
    case W::HOME_SHOW_DATE: pk = K::HOME_SHOW_DATE; next_val = !p.home_show_date; break;
    case W::HOME_SHOW_TIME: pk = K::HOME_SHOW_TIME; next_val = !p.home_show_time; break;
    case W::HOME_SHOW_WEATHER: pk = K::HOME_SHOW_WEATHER; next_val = !p.home_show_weather; break;
    case W::HOME_SHOW_BATTERY: pk = K::HOME_SHOW_BATTERY; next_val = !p.home_show_battery; break;
    case W::BLE_AREA_BEACON: pk = K::BLE_BEACON_ENABLED; next_val = !p.ble_beacon_enabled; break;
    case W::GAME_SOUND: pk = K::GAME_SOUND_EFFECTS; next_val = !p.game_sound_effects; break;
    case W::VA_WAKE_SCREEN: pk = K::WAKE_SCREEN_ON_ASSIST; next_val = !p.wake_screen_on_assist; break;
    case W::SCREENSAVER_PHOTO_CLOCK: pk = K::SCREENSAVER_PHOTO_CLOCK; next_val = !p.screensaver_photo_clock; break;
    case W::BEDTIME_MODE: pk = K::BEDTIME_ACTIVE; next_val = !p.bedtime_active; break;
    case W::DO_NOT_DISTURB: pk = K::DO_NOT_DISTURB; next_val = !p.do_not_disturb; break;
  }
  if (pk == K::COUNT) return;
  const uint32_t now_ms = TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms());
  uint32_t eff = 0U;
  if (latter_core::record_local_pref_edit(pk, next_val ? "1" : "0", now_ms, eff)) {
    device_prefs_state().last_effects |= eff;
    cmd(UiHostCmd::APPLY_DEVICE_PREFS_EFFECTS);
  }
}

float UiTouchRuntime::num_val(UiNumberId nid) const noexcept {
  using N = UiNumberId;
  const auto &p = persisted_prefs();
  switch (nid) {
    case N::VOLUME_STEP_SIZE: return static_cast<float>(p.volume_step_size);
    case N::SPEAKER_VOLUME:
      if (!std::isnan(local_mp_volume) && local_mp_volume >= 0.0f && local_mp_volume <= 1.0f) {
        return std::round(local_mp_volume * 100.0f);
      }
      return static_cast<float>(p.speaker_volume_pct);
    case N::ALERT_VOLUME: return static_cast<float>(p.alert_volume);
    case N::MANUAL_BRIGHTNESS: return static_cast<float>(p.manual_brightness_pct());
    case N::DAY_BRIGHTNESS: return static_cast<float>(p.day_brightness_pct());
    case N::NIGHT_BRIGHTNESS: return static_cast<float>(p.night_brightness_pct());
    case N::BEDTIME_BRIGHTNESS: return static_cast<float>(p.bedtime_brightness_pct());
    case N::DAY_START_HOUR: return static_cast<float>(p.day_start_hour);
    case N::NIGHT_START_HOUR: return static_cast<float>(p.night_start_hour);
  }
  return 0.0f;
}

void UiTouchRuntime::set_num_val(UiNumberId nid, float val) const {
  using N = UiNumberId;
  using K = PrefKey;
  const uint32_t now_ms = TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms());
  if (nid == N::SPEAKER_VOLUME) {
    const int cl_pct = std::clamp(static_cast<int>(std::lround(val)), 0, 100);
    auto &p = persisted_prefs();
    if (cl_pct > 0) {
      runtime_state().nav.pre_mute_volume_pct = static_cast<uint8_t>(std::clamp(cl_pct, 10, 100));
    }
    if (p.speaker_volume_pct != static_cast<uint8_t>(cl_pct)) {
      p.speaker_volume_pct = static_cast<uint8_t>(cl_pct);
      schedule_persisted_prefs_save(now_ms);
    }
    local_mp_volume = static_cast<float>(cl_pct) * 0.01f;
    last_local_vol_tap_ms() = now_ms;
    cmd(UiHostCmd::SET_LOCAL_SPEAKER_VOL_PCT, cl_pct);
    return;
  }
  K pk = K::COUNT;
  int cl_val = static_cast<int>(std::lround(val));
  switch (nid) {
    case N::VOLUME_STEP_SIZE: pk = K::VOLUME_STEP_SIZE; cl_val = std::clamp(cl_val, 1, 10); break;
    case N::SPEAKER_VOLUME: break;
    case N::ALERT_VOLUME: pk = K::ALERT_VOLUME; cl_val = std::clamp(cl_val, 20, 100); break;
    case N::MANUAL_BRIGHTNESS: pk = K::MANUAL_BRIGHTNESS; cl_val = std::clamp(cl_val, 1, 100); break;
    case N::DAY_BRIGHTNESS: pk = K::DAY_BRIGHTNESS; cl_val = std::clamp(cl_val, 1, 100); break;
    case N::NIGHT_BRIGHTNESS: pk = K::NIGHT_BRIGHTNESS; cl_val = std::clamp(cl_val, 1, 100); break;
    case N::BEDTIME_BRIGHTNESS: pk = K::BEDTIME_BRIGHTNESS; cl_val = std::clamp(cl_val, 1, 100); break;
    case N::DAY_START_HOUR: pk = K::DAY_START_HOUR; cl_val = std::clamp(cl_val, 0, 23); break;
    case N::NIGHT_START_HOUR: pk = K::NIGHT_START_HOUR; cl_val = std::clamp(cl_val, 0, 23); break;
  }
  if (pk == K::COUNT) return;
  char buf[16];
  const int n = std::snprintf(buf, sizeof(buf), "%d", cl_val);
  if (n <= 0) return;
  uint32_t eff = 0U;
  if (latter_core::record_local_pref_edit(pk, std::string_view(buf, static_cast<size_t>(n)), now_ms, eff)) {
    device_prefs_state().last_effects |= eff;
    cmd(UiHostCmd::APPLY_DEVICE_PREFS_EFFECTS);
  }
}

}  // namespace latter_ui
