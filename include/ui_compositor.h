#pragma once

// ==============================================================================
// Latter UI Compositor, Takeover Precedence & Focus/Takeover Overlay Dispatch
// (include/ui_compositor.h)
// Pure C++20 UI umbrella header — zero ESPHome or HAL includes.
// ==============================================================================

#include "ui_cadence.h"
#include "ui_dirty_band.h"
#include "ui_frame_context.h"
#include "ui_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace latter_ui {

// Pure-C++20 VA takeover precedence check: during inline STT dictation
// (Broadcast, Calendar event entry, Remote text input), keep the host app
// visible instead of covering it with the full-screen Voice Assistant orb.
inline constexpr bool should_va_takeover_preempt(bool va_active, bool has_status_text,
                                                 bool inline_dictation, int gui_page) noexcept {
  if (!va_active && !has_status_text) return false;
  if (inline_dictation && (gui_page == latter_core::PageId::HOME_HUB ||
                           gui_page == latter_core::PageId::CALENDAR ||
                           gui_page == latter_core::PageId::REMOTE)) {
    return false;
  }
  return true;
}

uint32_t compute_takeover_signature(bool ota_in_progress, bool is_hibernating, bool panel_is_on,
                                    int display_power_state, bool alert_ringing, bool va_active,
                                    bool pin_pad_open, bool notif_active,
                                    bool shortcut_confirm_open = false,
                                    bool quick_actions_open = false,
                                    bool intercom_call = false,
                                    bool wifi_ap_setup_open = false);

inline uint32_t compute_takeover_signature(
    const SystemTakeoverState &st,
    const latter_core::DeviceRuntimeState &rs = latter_core::runtime_state()) {
  const bool va_preempt = should_va_takeover_preempt(
      st.va_active, !st.va_status_text.empty(), st.inline_dictation_active,
      rs.nav.gui_page);
  return compute_takeover_signature(
      st.ota_in_progress, st.is_hibernating, st.panel_is_on,
      st.display_power_state,
      st.alarm_ringing || st.timer_ringing || st.find_my_active,
      va_preempt,
      ui::pin_pad_state().open, st.notif_active,
      rs.nav.shortcut_confirm.open,
      st.quick_actions_open,
      st.intercom_call_active,
      st.wifi_ap_setup_open);
}

inline int compute_active_subpage_id(
    const latter_core::DeviceRuntimeState &rs = latter_core::runtime_state()) noexcept {
  switch (rs.nav.gui_page) {
    case latter_core::PageId::HOME:
      return (rs.nav.home_subpage & 0xFF) | ((latter_core::home_dock_page() & 0xFF) << 8);
    case latter_core::PageId::MUSIC:
      return (static_cast<int>(rs.music.view) & 0x0F) |
             ((static_cast<int>(rs.music.drilldown) & 0x07) << 4) |
             ((static_cast<int>(rs.music.takeover) & 0x07) << 7) |
             ((rs.music.mode_bar_win_start & 0x07) << 10);
    case latter_core::PageId::GAMES:
      return rs.nav.active_game;
    case latter_core::PageId::SYSTEM: {
      const int disp_pg = (rs.nav.system_menu_mode == SystemMenuMode::INTERFACE)
                              ? rs.nav.interface_menu_page
                              : rs.nav.display_menu_page;
      return (rs.nav.system_menu_mode & 0xFF) |
             ((rs.nav.system_dashboard_page & 0x0F) << 8) |
             ((rs.nav.power_menu_page & 0x0F) << 12) |
             ((disp_pg & 0x0F) << 16);
    }
    case latter_core::PageId::WEATHER:
      return rs.nav.sky_weather_subpage;
    case latter_core::PageId::AREA:
      return rs.nav.area_subpage;
    case latter_core::PageId::REMOTE:
      return rs.nav.remote_subpage;
    case latter_core::PageId::TOOLS:
      return (rs.nav.tools_subpage & 0xFF) |
             ((rs.nav.tools_menu_page & 0xFF) << 8) |
             ((latter_core::timer_view_slot() & 0x0F) << 16);
    case latter_core::PageId::HOME_HUB: {
      const int ic_pg = (rs.intercom.subtab == 0) ? rs.intercom.peer_page
                                                  : latter_core::home_hub_state().broadcast_page;
      const int hub_drill = (rs.intercom.broadcast_dictation_active ? 4 : 0) |
                            (latter_core::home_hub_state().more_open ? 2 : 0) |
                            (rs.intercom.subtab & 1) |
                            ((latter_core::home_hub_tab() == latter_core::HomeHubTab::INTERCOM
                                  ? ic_pg
                                  : latter_core::home_hub_state().entry_page) << 3);
      return (latter_core::home_hub_tab() & 0x0F) |
             ((latter_core::home_hub_mode_bar_page() & 0x0F) << 4) |
             ((hub_drill & 0xFF) << 8);
    }
    case latter_core::PageId::TIME:
      return (rs.nav.time_subpage & 0x0F) |
             ((rs.nav.world_clock_page & 0x0F) << 4) |
             ((latter_core::timer_view_slot() & 0x0F) << 8) |
             ((rs.alarms.edit_idx & 0x0F) << 12);
    case latter_core::PageId::PINNED:
      return rs.nav.pinned_menu_page & 0xFFFF;
    case latter_core::PageId::CALENDAR: {
      int cal_vert_pg = rs.cal.overview_page;
      if (rs.cal.drilldown >= latter_core::CalDrilldown::PICK_TITLE) {
        cal_vert_pg = rs.cal.picker_page;
      } else if (rs.cal.subpage == latter_core::CalendarSubpage::DAY) {
        cal_vert_pg = rs.cal.day_page;
      } else if (rs.cal.subpage == latter_core::CalendarSubpage::WEEK) {
        cal_vert_pg = rs.cal.week_page;
      }
      return (rs.cal.subpage & 0x0F) |
             ((rs.cal.drilldown & 0x0F) << 4) |
             ((cal_vert_pg & 0xFF) << 8) |
             (rs.cal.delete_confirm_open ? (1 << 16) : 0);
    }
    case latter_core::PageId::CAMERAS:
      return (rs.cameras.tab & 0x0F) |
             ((rs.cameras.grid_page & 0x0F) << 4) |
             (rs.cameras.hud_active ? (1 << 8) : 0) |
             (rs.cameras.quick_reply_open ? (1 << 9) : 0) |
             (rs.cameras.landscape_mode ? (1 << 10) : 0);
    default:
      return 0;
  }
}

bool is_music_lyrics_anim_active(uint32_t now_ms, bool local_media_playing = false);
uint32_t compute_idle_state_signature(const UiFrameContext &ctx);
bool compute_live_sec_active(const UiFrameContext &ctx);

// System takeover overlay renderers (implemented in overlay_takeover.cpp)
void render_alert_ringing_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st);
void render_intercom_call_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st);
void render_voice_assistant_overlay(Rgb565Surface &it, const SystemTakeoverState &st);
void render_notification_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                 const SystemTakeoverState &st);
// Zero-heap ISO/IEC 18004 QR Code (Byte mode, ECC Level L, Versions 1..5, up to 37x37)
// for Wi-Fi AP Captive-Portal Setup (`WIFI:S:<ssid>;T:nopass;;`).
struct QrCodeMatrix {
  static constexpr int kMaxSize = 37;
  int version{0};
  int size{0};
  uint8_t bits[(kMaxSize * kMaxSize + 7) / 8]{};

  constexpr bool dark(int x, int y) const noexcept {
    if (x < 0 || y < 0 || x >= size || y >= size) return false;
    const int idx = y * size + x;
    return ((bits[idx >> 3] >> (idx & 7)) & 1U) != 0U;
  }
  constexpr void set(int x, int y, bool val) noexcept {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    const int idx = y * size + x;
    if (val) bits[idx >> 3] |= static_cast<uint8_t>(1U << (idx & 7));
    else bits[idx >> 3] &= static_cast<uint8_t>(~(1U << (idx & 7)));
  }
};

size_t format_wifi_qr_payload(std::string_view ssid, std::string_view password,
                              char *out, size_t out_cap) noexcept;
bool encode_qr_code_l(std::string_view payload, QrCodeMatrix &out) noexcept;

void render_quick_actions_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st);
void render_wifi_ap_setup_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st);
void render_docked_screensaver(Rgb565Surface &it, const UiFrameContext &ctx,
                               const SystemTakeoverState &st);

// Renders all system-owned global takeovers in strict priority order:
//   OTA -> Hibernation -> Panel Off -> Alarm/Timer/Find-My -> Intercom Call ->
//   Voice Assistant -> PIN Pad Modal -> Push Notification -> Shortcut Confirm ->
//   Quick Actions -> Docked Screensaver.
bool render_system_takeovers(Rgb565Surface &it, const UiFrameContext &ctx,
                             const SystemTakeoverState &st);

// Compiled per-frame pipeline (implemented in ui_compositor.cpp)
struct FrameRenderPlan {
  BackdropMode bd_mode{BackdropMode::SolidBlack};
  bool cam_live_canvas{false};
  bool weather_sky_active{false};
  bool weather_sky_stepping{false};
  bool w_has_fast_motion{false};
  bool w_is_fog{false};
  bool on_home_main{false};
  bool dock_anim_now{false};
  bool page_horiz_bounce_now{false};
  bool vert_bounce_now{false};
  bool lyrics_anim_now{false};
  bool greet_fading_now{false};
  bool has_act_band{false};
  int act_y0{0};
  int act_y1{0};
  bool va_visible{false};
  bool alert_ringing{false};
  uint32_t takeover_sig{0};
  SystemTakeoverState takeover_st{};
  int band_y0{0};
  int band_y1{0};
  DirtyYBands dirty_bands{};
};

struct PostFrameSchedule {
  bool anim_full{false};
  bool anim_band{false};
  int anim_band_y0{0};
  int anim_band_y1{0};
  bool record_ambient_ms{false};
  bool weather_full{false};
  bool weather_band{false};
  uint32_t weather_gap_ms{0};
  int weather_band_y0{0};
  int weather_band_y1{0};
  uint32_t wake_greeting_hold_ms{0};
  uint32_t activity_rotate_ms{0};
  int activity_rotate_y0{0};
  int activity_rotate_y1{0};
};

inline constexpr int kQuickActionsBriRowIdx = 0;
inline constexpr int kQuickActionsVolRowIdx = 1;
inline constexpr uint32_t kQaHibSnapbackMs = 210U;

inline uint8_t effective_qa_hib_slide_q8(const latter_core::DeviceRuntimeState &rs,
                                         uint32_t now_ms) noexcept {
  if (rs.nav.qa_hib_drag_armed || rs.nav.qa_hib_slide_q8 > 0U) {
    return rs.nav.qa_hib_slide_q8;
  }
  if (rs.nav.qa_hib_release_ms == 0U || rs.nav.qa_hib_release_q8 == 0U) {
    return 0U;
  }
  const uint32_t dt = static_cast<uint32_t>(now_ms - rs.nav.qa_hib_release_ms);
  if (dt >= kQaHibSnapbackMs) {
    return 0U;
  }
  const float t = static_cast<float>(dt) / static_cast<float>(kQaHibSnapbackMs);
  const float inv = 1.0f - t;
  const float rem = inv * inv * inv;  // 1 - ease_out_cubic(t)
  return static_cast<uint8_t>(std::clamp<int>(
      static_cast<int>(std::lround(static_cast<float>(rs.nav.qa_hib_release_q8) * rem)), 0, 255));
}

inline bool is_qa_hib_snapback_active(const latter_core::DeviceRuntimeState &rs,
                                      uint32_t now_ms) noexcept {
  if (!rs.nav.quick_actions_open || rs.nav.qa_hib_drag_armed ||
      rs.nav.qa_hib_release_ms == 0U || rs.nav.qa_hib_release_q8 == 0U) {
    return false;
  }
  return static_cast<uint32_t>(now_ms - rs.nav.qa_hib_release_ms) < (kQaHibSnapbackMs + 40U);
}

void populate_frame_context_state(UiFrameContext &ctx);
void music_volume_dirty_band(int &out_y0, int &out_y1) noexcept;
void quick_actions_row_dirty_band(int row_idx, int &out_y0, int &out_y1, uint32_t now_ms = 0U) noexcept;
void light_detail_slider_dirty_band(int &out_y0, int &out_y1) noexcept;
void intercom_call_duration_dirty_band(int &out_y0, int &out_y1) noexcept;
bool prepare_frame_plan(const UiFrameContext &ctx, FrameRenderPlan &out);
void render_composed_frame(Rgb565Surface &it, const UiFrameContext &ctx, const FrameRenderPlan &plan);
PostFrameSchedule compute_post_frame_schedule(const UiFrameContext &ctx, const FrameRenderPlan &plan);

}  // namespace latter_ui
