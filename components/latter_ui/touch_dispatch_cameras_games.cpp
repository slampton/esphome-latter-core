// ==============================================================================
// Latter Compiled On-Device Cameras & Games Touch Dispatch
// (components/latter_ui/touch_dispatch_cameras_games.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_pages.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

namespace touch_detail {

void leave_home_hub_cameras_if_active(DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                                      uint32_t now_ms) {
  if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
    intercom_session().stop_call_with_hw(now_ms);
  }
  rs.cameras.quick_reply_open = false;
  rs.cameras.doorbell_live_popup_active = false;
  rs.cameras.manual_orient_override = false;
  rt.cmd(UiHostCmd::STOP_CAMERA_STREAM);
  rt.cmd(UiHostCmd::RELEASE_CAMERA_ART);
  rs.alert.loaded_camera_url.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
  rs.cameras.inflight_snapshot_url.clear();
  rs.cameras.inflight_snapshot_entity.clear();
  rt.cmd(UiHostCmd::SYNC_AUDIO_HW_STATE);
}

void enter_cameras_app(int target_tab, std::string_view focus_entity, bool start_listen,
                       DeviceRuntimeState &rs, const UiTouchRuntime &rt, uint32_t now_ms) {
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  CameraRecord cams[MAX_CAMERA_SLOTS]{};
  const int cam_cnt = parse_cameras_records(ac.cameras_summary, cams, MAX_CAMERA_SLOTS);
  const int pinned_idx = find_pinned_camera_index(cams, cam_cnt);

  leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
  rs.nav.gui_page = PageId::CAMERAS;
  rs.nav.home_subpage = 0;
  rs.nav.tools_subpage = 0;
  rs.nav.remote_subpage = 0;
  rs.nav.active_game = 0;
  rs.cameras.quick_reply_open = false;
  rs.cameras.doorbell_live_popup_active = false;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = now_ms;
  rs.cameras.carousel_last_advance_ms = now_ms;

  if (!focus_entity.empty()) {
    const int idx = find_camera_index_by_entity(cams, cam_cnt, focus_entity);
    if (idx >= 0) {
      rs.cameras.selected_idx = idx;
    }
  } else if (cam_cnt > 0) {
    rs.cameras.selected_idx = std::clamp(rs.cameras.selected_idx, 0, cam_cnt - 1);
  } else {
    rs.cameras.selected_idx = 0;
  }

  int chosen_tab = target_tab;
  if (chosen_tab < 0) {
    if (prefs.camera_default_view == 1U) chosen_tab = CamerasTab::SINGLE;
    else if (prefs.camera_default_view == 2U) chosen_tab = CamerasTab::CAROUSEL;
    else if (prefs.camera_default_view == 3U && pinned_idx >= 0) chosen_tab = CamerasTab::PINNED;
    else chosen_tab = CamerasTab::GRID;
  }
  if (cam_cnt <= 1) {
    chosen_tab = CamerasTab::SINGLE;
  } else if (chosen_tab == CamerasTab::PINNED && pinned_idx < 0) {
    chosen_tab = CamerasTab::SINGLE;
  }
  rs.cameras.tab = std::clamp(chosen_tab, CamerasTab::GRID, CamerasTab::PINNED);
  mode_bar_anim().snap(0, rs.cameras.tab);

  if (start_listen) {
    intercom_session().start_call(now_ms);
  }

  cam_error_backoff_until_ms() = 0;
  last_cam_live_fetch_ms() = now_ms;
  rt.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
  if (prefs.camera_stream_mode == 2U || ac.camera_stream_url.empty()) {
    rt.cmd(UiHostCmd::FETCH_ON_DEMAND_CAMERA);
  }
}

}  // namespace touch_detail

bool TouchGestureEngine::handle_down_cameras_games_(TouchGestureEngine &eng, int tx, int ty,
                                                  uint32_t now_ms, uint16_t wid) {
  auto &rs = runtime_state();
  auto &rt = eng.rt_;
  auto &gest = touch_gesture();

  if (rs.nav.gui_page == PageId::GAMES) {
    const uint32_t tkey = make_tap_target_key(PageId::GAMES, wid, 0);
    if (rs.nav.active_game > 0) {
      if (wid == WidgetId::BACK_BUTTON) {
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          teardown_active_game_session();
          eng.clear_game_drag_state();
          rt.cmd(UiHostCmd::STOP_ALARM_SOUND);
          if (TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) {
            return true;
          }
          mark_dirty_full();
          rt.schedule_disp();
        }
        return true;
      }
      if (wid == WidgetId::GAME_OVER_CTA && active_game_is_round_over()) {
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          game_input().push(GameInputCmd::PLAY_AGAIN);
          gest.tap_cancelled = true;
          eng.clear_game_drag_state();
          mark_dirty_full();
          rt.schedule_disp();
        }
        return true;
      }
      if (rs.nav.active_game == 5) {
        if (wid == WidgetId::GAME_CTRL_LEFT) {
          game_input().push(GameInputCmd::LEFT);
          game_input().set_held(GameInputCmd::LEFT, now_ms);
          gest.tap_cancelled = true;
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_CTRL_RIGHT) {
          game_input().push(GameInputCmd::RIGHT);
          game_input().set_held(GameInputCmd::RIGHT, now_ms);
          gest.tap_cancelled = true;
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_CTRL_ROTATE) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::ROTATE);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_CTRL_DROP) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::HARD_DROP);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_CTRL_HOLD) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::HOLD);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_BOARD_TAP && !active_game_is_round_over()) {
          eng.blocks_drag_x_ = tx;
          eng.blocks_drag_y_ = ty;
          eng.blocks_drag_active_ = true;
          eng.blocks_drag_stepped_ = false;
        }
        return true;
      }
      if (rs.nav.active_game == 6) {
        if (wid == WidgetId::GAME_MODE_AI) {
          drop4_clear_hover();
          game_input().push(GameInputCmd::MODE_AI);
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_MODE_2P) {
          drop4_clear_hover();
          game_input().push(GameInputCmd::MODE_2P);
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (!active_game_is_round_over()) {
          if (drop4_update_hover(tx, ty)) {
            mark_dirty_full();
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        }
        return true;
      }
      if (rs.nav.active_game == 3) {
#if LATTER_HAS_IMU
        if (!active_game_is_round_over()) {
          rs.nav.marble_touch_x = static_cast<float>(tx);
          rs.nav.marble_touch_y = static_cast<float>(ty);
          rt.schedule_disp();
        }
#else
        if (!active_game_is_round_over() && bricks_touch_slider_event(tx, ty, false)) {
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        }
#endif
        return true;
      }
      if (rs.nav.active_game == 1) {
#if LATTER_HAS_IMU
        if (!active_game_is_round_over()) {
          rs.nav.marble_touch_x = static_cast<float>(tx);
          rs.nav.marble_touch_y = static_cast<float>(ty);
          rt.schedule_disp();
        }
#else
        // Non-IMU Marbles: dragging tilts the board via compute_3d_game_tilt; only quick stationary tap triggers bump
        rt.schedule_disp();
#endif
        return true;
      }
      if (rs.nav.active_game == 2 || rs.nav.active_game == 4) {
        if (!active_game_is_round_over()) {
          rs.nav.marble_touch_x = static_cast<float>(tx);
          rs.nav.marble_touch_y = static_cast<float>(ty);
          rt.schedule_disp();
        }
      }
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::CAMERAS) {
    if (rs.cameras.hud_active) {
      rs.cameras.hud_timer = now_ms;
    }
    const uint32_t tkey = make_tap_target_key(PageId::CAMERAS, wid, 0);
    if (rs.voice.intercom_turn && wid == WidgetId::CAM_PTT_BANNER_STOP &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      gest.active = false;
      rt.cmd(UiHostCmd::ABORT_VOICE_ASSISTANT);
      intercom_session().resume_listen(now_ms);
      rt.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      gest.active = false;
      if (rs.cameras.quick_reply_open) {
        rs.cameras.quick_reply_open = false;
        rs.cameras.hud_active = true;
        rs.cameras.hud_timer = now_ms;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
    }
    return true;
  }

  return false;
}

bool TouchGestureEngine::handle_tap_cameras_games_(
    int tx, int ty, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  (void)tx;
  (void)ty;
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (rs.nav.gui_page == PageId::GAMES) {
    if (wid == WidgetId::GAME_OVER_CTA && rs.nav.active_game > 0 && active_game_is_round_over()) {
      if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        game_input().push(GameInputCmd::PLAY_AGAIN);
        mark_dirty_full();
        rt_.schedule_disp();
      }
      return true;
    }
    if (rs.nav.active_game == 1 && !active_game_is_round_over() &&
        wid != WidgetId::BACK_BUTTON && wid != WidgetId::GAME_OVER_CTA) {
#if !LATTER_HAS_IMU
      rs.nav.marble_touch_x = static_cast<float>(tx);
      rs.nav.marble_touch_y = static_cast<float>(ty);
      rt_.schedule_disp();
#endif
    } else if (rs.nav.active_game == 5) {
      if (wid == WidgetId::GAME_BOARD_TAP && !blocks_drag_stepped_) {
        game_input().push(GameInputCmd::ROTATE);
        rt_.schedule_disp();
      }
    } else if (rs.nav.active_game == 0 && !rs.nav.menu_scroll_active) {
      if (wid == WidgetId::GAMES_SOUND_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rt_.sw_toggle(PrefKey::GAME_SOUND_EFFECTS);
        rt_.schedule_disp();
      } else if ((wid == WidgetId::GAMES_PLAY_BTN || wid == WidgetId::GAMES_HERO_CARD) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        int enabled_ids[kMaxGamesLauncherItems]{};
        const int game_cnt = collect_enabled_games(enabled_ids, persisted_prefs());
        if (game_cnt > 0) {
          const int slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
          rs.nav.game_carousel_idx = slot;
          const int resolved_game =
              (hit != nullptr && hit->param >= 1 && hit->param <= 6 &&
               game_supported_for_imu(static_cast<int>(hit->param), LATTER_HAS_IMU != 0))
                  ? static_cast<int>(hit->param)
                  : enabled_ids[slot];
          rs.nav.active_game = resolved_game;
          game_input().clear();
          audio_arbitrator().cancel_media_idle_debounce();
          if (rt_.local_mp_playing) {
            rt_.cmd(UiHostCmd::PAUSE_LOCAL_MEDIA_PLAYER);
            audio_arbitrator().cancel_media_idle_debounce();
          }
          mark_dirty_full();
          rt_.schedule_disp();
        }
      } else if ((wid == WidgetId::GAMES_PREV_BTN || wid == WidgetId::GAMES_NEXT_BTN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int game_cnt = active_games_launcher_count(persisted_prefs());
        if (game_cnt > 1) {
          const int cur_slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
          rs.nav.game_carousel_idx = cur_slot;
          const int dir = (wid == WidgetId::GAMES_NEXT_BTN) ? 1 : -1;
          rs.nav.menu_scroll_active = true;
          rs.nav.menu_scroll_dir = dir;
          rs.nav.menu_scroll_target_page = step_wrap(cur_slot, dir, game_cnt);
          rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
        }
      }
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::CAMERAS) return false;

  const auto &ac = area_ctx_state();
  CameraRecord cams[MAX_CAMERA_SLOTS]{};
  const int c_total = parse_cameras_records(ac.cameras_summary, cams, MAX_CAMERA_SLOTS);
  const int pinned_idx = find_pinned_camera_index(cams, c_total);
  const bool snap_only = (prefs.camera_stream_mode == 2U) || ac.camera_stream_url.empty();

  auto stop_active_audio_on_switch = [&]() {
    if (cam_call_active() || cam_intercom_ptt_active() || cam_listen_active()) {
      intercom_session().stop_call_with_hw(now_rel);
    }
  };

  auto trigger_cam_refresh = [&]() {
    rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
    if (snap_only) {
      rt_.cmd(UiHostCmd::RELEASE_CAMERA_ART);
      rs.alert.loaded_camera_url.clear();
      rs.cameras.loaded_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_is_grid = false;
      cam_error_backoff_until_ms() = 0;
      last_cam_live_fetch_ms() = now_rel;
      rt_.cmd(UiHostCmd::FETCH_ON_DEMAND_CAMERA);
    }
  };

  if (rs.cameras.quick_reply_open) {
    std::vector<std::string> replies;
    const int reply_cnt = parse_doorbell_reply_phrases(ac.doorbell_reply_phrases, replies);
    const int active_cam_idx =
        (rs.cameras.tab == CamerasTab::PINNED && pinned_idx >= 0)
            ? pinned_idx
            : std::clamp(rs.cameras.selected_idx, 0, std::max(0, c_total - 1));
    const CameraRecord *cur_cam = (c_total > 0) ? &cams[active_cam_idx] : nullptr;
    const int total_rows = reply_cnt + ((cur_cam != nullptr && cur_cam->has_unlock()) ? 1 : 0);
    const int per_pg = camera_quick_reply_per_page();
    const int max_pg = std::max(0, (total_rows - 1) / per_pg);
    if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      rs.cameras.quick_reply_page = std::clamp(
          rs.cameras.quick_reply_page + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 0, max_pg);
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid >= WidgetId::CAM_REPLY_BASE && wid < WidgetId::CAM_REPLY_BASE + kMaxCamReplyHitSlots &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int r_idx = (hit != nullptr) ? static_cast<int>(hit->param)
                                         : static_cast<int>(wid - WidgetId::CAM_REPLY_BASE);
      if (r_idx >= 0 && r_idx < reply_cnt) {
        rs.cameras.quick_reply_open = false;
        rs.cameras.hud_active = true;
        rs.cameras.hud_timer = now_rel;
        rs.intercom.cam_action = "quick_reply";
        rs.intercom.cam_message = replies[static_cast<size_t>(r_idx)];
        cam_intercom_status() = "REPLY SENT";
        rs.intercom.cam_status_ms = now_rel;
        intercom_session().emit_current_cmd();
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if (wid == WidgetId::CAM_UNLOCK_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.quick_reply_open = false;
      rs.cameras.hud_active = true;
      rs.cameras.hud_timer = now_rel;
      rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      mark_dirty_full();
      gate_or_dispatch_doorbell_unlock(now_rel);
    }
  } else if (c_total > 1 &&
             handle_mode_bar_tap(wid, hit, now_rel, PageId::CAMERAS,
                                 (pinned_idx >= 0) ? 4 : 3, rs.cameras.tab, nullptr, rt_,
                                 [&](int target_tab) {
                                   stop_active_audio_on_switch();
                                   rs.cameras.tab = target_tab;
                                   rs.cameras.hud_active = true;
                                   rs.cameras.hud_timer = now_rel;
                                   rs.cameras.carousel_last_advance_ms = now_rel;
                                   trigger_cam_refresh();
                                   mark_dirty_full();
                                   rt_.schedule_disp();
                                 })) {
    return true;
  } else if (rs.cameras.tab == CamerasTab::GRID && c_total > 1) {
    if (wid >= WidgetId::CAM_GRID_TILE_BASE && wid < WidgetId::CAM_GRID_TILE_BASE + 4 &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      stop_active_audio_on_switch();
      rs.cameras.selected_idx = std::clamp(static_cast<int>(hit->param), 0, c_total - 1);
      rs.cameras.tab = CamerasTab::SINGLE;
      rs.cameras.hud_active = true;
      rs.cameras.hud_timer = now_rel;
      trigger_cam_refresh();
      mark_dirty_full();
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CAM_GRID_PREV_BTN || wid == WidgetId::CAM_GRID_NEXT_BTN) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      const int total_pg = std::max(1, (c_total + 3) / 4);
      const int next_pg = std::clamp(
          rs.cameras.grid_page + ((wid == WidgetId::CAM_GRID_NEXT_BTN) ? 1 : -1), 0, total_pg - 1);
      if (next_pg != rs.cameras.grid_page) {
        rs.cameras.grid_page = next_pg;
        trigger_cam_refresh();
        mark_dirty_full();
        rt_.schedule_disp();
      }
    }
  } else if (rs.cameras.tab == CamerasTab::CAROUSEL) {
    int car[MAX_CAMERA_SLOTS]{};
    const int car_cnt = collect_carousel_camera_indices(cams, c_total, car, MAX_CAMERA_SLOTS);
    if (wid == WidgetId::CAM_VIDEO_TAP &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.hud_active = !rs.cameras.hud_active;
      rs.cameras.hud_timer = now_rel;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAM_CAROUSEL_PAUSE_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.carousel_paused = !rs.cameras.carousel_paused;
      rs.cameras.carousel_last_advance_ms = now_rel;
      rs.cameras.hud_timer = now_rel;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CAM_PREV_BTN || wid == WidgetId::CAM_NEXT_BTN) && car_cnt > 1 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      stop_active_audio_on_switch();
      rs.cameras.carousel_idx = step_wrap(
          rs.cameras.carousel_idx, (wid == WidgetId::CAM_NEXT_BTN) ? 1 : -1, car_cnt);
      rs.cameras.carousel_last_advance_ms = now_rel;
      rs.cameras.hud_timer = now_rel;
      trigger_cam_refresh();
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else {
    if (wid == WidgetId::CAM_VIDEO_TAP &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.hud_active = !rs.cameras.hud_active;
      rs.cameras.hud_timer = now_rel;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CAM_PREV_BTN || wid == WidgetId::CAM_NEXT_BTN) &&
               rs.cameras.tab != CamerasTab::PINNED && c_total > 1 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      stop_active_audio_on_switch();
      rs.cameras.selected_idx = step_wrap(
          rs.cameras.selected_idx, (wid == WidgetId::CAM_NEXT_BTN) ? 1 : -1, c_total);
      rs.cameras.hud_timer = now_rel;
      trigger_cam_refresh();
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAM_ORIENT_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.landscape_mode = !rs.cameras.landscape_mode;
      rs.cameras.manual_orient_override = true;
      cam_intercom_status() = rs.cameras.landscape_mode ? "90\xC2\xB0 LANDSCAPE" : "PORTRAIT VIEW";
      rs.intercom.cam_status_ms = now_rel;
      rs.cameras.hud_timer = now_rel;
      trigger_cam_refresh();
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAM_LISTEN_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.hud_timer = now_rel;
      if (cam_call_active() || cam_listen_active()) {
        intercom_session().stop_call_with_hw(now_rel);
      } else {
        intercom_session().start_listen(now_rel);
      }
      rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAM_PTT_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.hud_timer = now_rel;
      if (!cam_call_active()) {
        intercom_session().start_call_ptt(now_rel);
        rt_.cmd(UiHostCmd::START_DOORBELL_PTT);
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (cam_intercom_ptt_active()) {
        rt_.cmd(UiHostCmd::ABORT_VOICE_ASSISTANT);
        intercom_session().resume_listen(now_rel);
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
        rt_.apply_power_policy();
        mark_dirty_full();
        rt_.schedule_disp();
      } else {
        rt_.cmd(UiHostCmd::START_DOORBELL_PTT);
        rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      }
    } else if (wid == WidgetId::CAM_REPLY_MENU_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.quick_reply_open = true;
      rs.cameras.quick_reply_page = 0;
      rt_.cmd(UiHostCmd::SYNC_CAMERA_STREAM);
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAM_UNLOCK_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cameras.hud_timer = now_rel;
      gate_or_dispatch_doorbell_unlock(now_rel);
    }
  }

  return true;
}

}  // namespace latter_ui
