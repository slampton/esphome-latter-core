#pragma once

// ==============================================================================
// Latter Concrete Compiled Page & Camera Video Declarations (include/ui_pages.h)
// Pure C++20 UI page declarations — zero ESPHome includes; compiles cleanly on host via
// Rgb565Surface across all 9 canonical panel geometries.
// ==============================================================================

#include "audio_router.h"
#include "latter_protocol.h"
#include "state/device_runtime_state.h"
#include "ui_compositor.h"
#include "ui_gfx.h"
#include "ui_hit_table.h"
#include "ui_layout.h"
#include "ui_types.h"
#include "ui_widgets.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui {

// ------------------------------------------------------------------------------
// 1. Top-Level Page Dispatcher & Concrete Page Renderers
// ------------------------------------------------------------------------------
void render_active_page(Rgb565Surface &it, const UiFrameContext &ctx);

void render_clock_page(Rgb565Surface &it, const UiFrameContext &ctx);

// Unified Clock Face Engine (implemented in clock_faces.cpp) & Screensaver Buffer Lifecycle
enum class ClockRenderMode : uint8_t {
  ActiveApp   = 0,
  Screensaver = 1,
  Bedtime     = 2,
};

void render_clock_face(Rgb565Surface &it, const UiFrameContext &ctx,
                       uint8_t face_idx, ClockRenderMode mode);
bool is_split_flap_animating(uint32_t now_ms) noexcept;
void reset_split_flap_state() noexcept;
void split_flap_cache_drop() noexcept;
void nixie_cache_drop() noexcept;
void release_va_overlay_buffers() noexcept;
bool is_nixie_animating(uint32_t now_ms) noexcept;
void reset_nixie_anim_state() noexcept;
bool clock_face_needs_live_anim(uint8_t face_idx,
                                const latter_core::PersistedDevicePrefs &prefs,
                                const latter_core::DeviceRuntimeState &rs,
                                uint32_t now_ms,
                                bool in_screensaver) noexcept;
bool screensaver_clock_needs_anim_tick(const latter_core::PersistedDevicePrefs &prefs,
                                       const latter_core::DeviceRuntimeState &rs,
                                       uint32_t now_ms) noexcept;
void release_screensaver_heavy_buffers() noexcept;
void render_home_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_music_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_weather_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_area_control_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_home_hub_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_tv_remote_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_system_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_tools_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_time_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_games_page(Rgb565Surface &it, const UiFrameContext &ctx);
void teardown_active_game_session() noexcept;
int32_t get_game_high_score(int game_id) noexcept;
void set_game_high_score(int game_id, int32_t score) noexcept;
void schedule_game_high_scores_save(uint32_t now_ms) noexcept;
bool flush_game_high_scores_if_dirty() noexcept;
void reset_game_high_scores_for_test() noexcept;
void render_pinned_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_calendar_page(Rgb565Surface &it, const UiFrameContext &ctx);
void render_cameras_page(Rgb565Surface &it, const UiFrameContext &ctx);

// Shared live-video blitter & camera placeholder
bool blit_rgb565_fitted_frame(Rgb565Surface &it, const uint16_t *src,
                              int src_w, int src_h, const CameraRect &dst_rect,
                              bool fill, bool clip_round_bezel = false);
void render_camera_video_placeholder(Rgb565Surface &it, const UiFrameContext &ctx,
                                     const CameraRect &vp, const char *title, const char *subtitle,
                                     UiColor icon_col);

// ------------------------------------------------------------------------------
// 2. Shared Settings Row Builders & Activity Collector / Weather / Area / Tools / Games Helpers
// ------------------------------------------------------------------------------
struct SysDashboardTileSpec {
  const char *label;
  latter_core::RouteId route;
};

int collect_system_dashboard_tiles(SysDashboardTileSpec out[latter_core::kMaxSystemDashboardItems]) noexcept;

enum class SysDisplayRowId : uint8_t {
  AUTO_BRIGHT = 0,
  BRIGHTNESS = 1,
  COLOR = 2,
  GLASS_STYLE = 3,
  SAVER_MODE = 4,
  SAVER_STYLE = 5,
};

enum class SysInterfaceRowId : uint8_t {
  FORMAT = 0,
  CLOCK_FACE = 1,
  WEATHER_SKY = 2,
  MUSIC_AUTO_OPEN = 3,
  NAV_BAR_OVERFLOW = 4,
};

enum class SysAudioRowId : uint8_t {
  WAKE_MODE = 0,
  WAKE_WORD = 1,
  ALERT_VOL = 2,
  WAKE_SCREEN = 3,
};

enum class SysPowerRowId : uint8_t {
  PICKUP_WAKE = 0,
  TAP_WAKE = 1,
  BATTERY_TIMEOUT = 2,
  DOCKED_TIMEOUT = 3,
  HIBERNATE = 4,
  BEDTIME_SCREEN = 5,
};

int collect_system_display_rows(const latter_core::PersistedDevicePrefs &prefs,
                                SysDisplayRowId out[6]) noexcept;
int collect_system_interface_rows(SysInterfaceRowId out[5]) noexcept;
int collect_system_audio_rows(SysAudioRowId out[4]) noexcept;
int collect_system_power_rows(SysPowerRowId out[6]) noexcept;

int collect_home_activities(
    uint32_t now_ms, bool is_24h_format,
    bool stopwatch_running, uint32_t stopwatch_start_time, uint32_t stopwatch_elapsed_ms,
    bool music_playing, const std::string &music_title, const std::string &music_artist,
    uint32_t alarm_snooze_until,
    HomeActivityItem out_items[kMaxHomeActivity],
    int cur_hour = -1, int cur_min = -1,
    const std::string &calendar_agenda_raw = "",
    int cur_day_of_week = -1,
    int snoozed_slot = -1);

// Canonical astronomical day/night reconciliation:
// Trust HA's sun.sun (`below_horizon`/`above_horizon`) whenever known so stale 15-60 min
// weather-provider polls ("sunny" after sunset, "clear-night" after sunrise) never desync
// sky visuals, icons, and labels. Fall back to condition string only when sun_state is unknown.
inline bool resolve_weather_is_night(std::string_view cond, std::string_view sun_state) noexcept {
  if (sun_state == "below_horizon") return true;
  if (sun_state == "above_horizon") return false;
  return cond == "clear-night" || cond == "clearnight" ||
         cond.find("night") != std::string_view::npos;
}

void resolve_weather_sim_view(std::string_view sim_opt, std::string_view &cond, bool &is_night) noexcept;
void apply_weather_sim_override(std::string_view sim_opt, std::string &cond, bool &is_night);
std::string format_weather_title(const std::string &c_in, bool is_night = false);
bool &night_meteor_epoch_initialized();
bool weather_condition_shows_celestial(std::string_view cond, bool is_night) noexcept;
void render_weather_motion_wallpaper(Rgb565Surface &it, int cx, int cy, uint32_t now_ms,
                                     const std::string &cond, bool is_night,
                                     double moon_cycle = 0.5,
                                     int cel_cx = 341, int cel_cy = 91,
                                     float accel_x = 0.0f, float accel_y = 0.0f,
                                     bool show_celestial = true);
void render_static_day_night_sky_base(Rgb565Surface &it, int cx, int cy, bool is_night);
void render_neutral_day_night_sky_base(Rgb565Surface &it, int cx, int cy, bool is_night);
void sky_base_cache_drop() noexcept;
void weather_cloud_cache_drop() noexcept;
void game_arena_drop() noexcept;

void render_climate_controls_deck(Rgb565Surface &it,
                                  const UiFrameContext &ctx,
                                  const latter_core::DeviceRuntimeState &rs,
                                  const latter_core::ThermostatZoneItem &clim,
                                  int content_top,
                                  int content_bot);

// Shared Area Light Inspector capability & color-wheel geometry helpers (D-108).
inline constexpr uint16_t area_light_insp_effective_caps(uint16_t raw_caps) noexcept {
  return (raw_caps != 0U) ? raw_caps : latter_core::kLightCapBrightness;
}

inline constexpr bool area_light_insp_shows_color_wheel(uint16_t raw_caps, int insp_mode) noexcept {
  const uint16_t caps = area_light_insp_effective_caps(raw_caps);
  const bool has_color = (caps & latter_core::kLightCapColor) != 0U;
  const bool has_ct = (caps & latter_core::kLightCapColorTemp) != 0U;
  if (!has_color) return false;
  if (layout().size_class == SizeClass::Expanded) return true;
  if (!has_ct) return true;
  return insp_mode == 0;
}

inline constexpr ui::ColorWheelGeom area_light_insp_wheel_geom(uint16_t raw_caps) noexcept {
  const uint16_t caps = area_light_insp_effective_caps(raw_caps);
  const bool has_ct = (caps & latter_core::kLightCapColorTemp) != 0U;
  const bool show_seg = has_ct && (layout().size_class != SizeClass::Expanded);
  return ui::area_color_wheel_geom(show_seg, true);
}

inline constexpr int home_hub_intercom_seg_h() noexcept {
  return std::max(32, dp_px(36));
}

inline constexpr int home_hub_intercom_list_top(bool has_mode_bar, bool show_seg = true) noexcept {
  const auto ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  if (!show_seg) return cb.top;
  const int seg_h = home_hub_intercom_seg_h();
  const int seg_hit_h = std::max(seg_h, ly.min_row_hit_px());
  return cb.top + seg_hit_h + std::max(4, dp_px(6));
}

inline constexpr int home_hub_intercom_peers_per_page(bool has_mode_bar) noexcept {
  const auto ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int list_top = home_hub_intercom_list_top(has_mode_bar, true);
  const int avail = std::max(40, cb.bot - list_top);
  const int row_h = std::max(34, std::min(ly.min_row_hit_px(), ly.slot5_h));
  const int min_gap = std::max(4, dp_px(6));
  const int rows = (avail + min_gap) / (row_h + min_gap);
  return std::clamp(rows, 1, 5);
}

inline constexpr int home_hub_broadcast_per_page(bool has_mode_bar, bool show_seg = false) noexcept {
  const auto ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int list_top = home_hub_intercom_list_top(has_mode_bar, show_seg);
  const int speak_h = action_pill_std_h(kUiScaleMilli);
  const int speak_hit_h = std::max(speak_h, UiLayout::mm_to_px(7.0f));
  const int speak_cy = cb.bot - speak_h / 2 - std::max(2, dp_px(4));
  const int rows_bot = speak_cy - speak_hit_h / 2 - std::max(4, dp_px(6));
  const int avail = std::max(40, rows_bot - list_top);
  const int row_h = std::max(34, std::min(ly.min_row_hit_px(), ly.slot5_h));
  const int min_gap = std::max(4, dp_px(6));
  const int rows = (avail + min_gap) / (row_h + min_gap);
  return std::clamp(rows, 1, 5);
}

inline constexpr int time_world_clock_per_page() noexcept {
  const auto ly = layout();
  if (ly.size_class == SizeClass::Expanded) return 4;
  return (SCREEN_H >= 640) ? 3 : 2;
}

inline constexpr int camera_quick_reply_per_page() noexcept {
  return std::clamp(layout().list_rows, 4, 5);
}

void reset_calculator_state();
void handle_calculator_key_index(int key_idx);
const char *calculator_display_text() noexcept;
uint32_t calculator_state_sig() noexcept;

bool active_game_needs_anim(uint32_t now_ms) noexcept;
uint32_t active_game_idle_sig() noexcept;
bool active_game_is_round_over() noexcept;
bool bricks_touch_slider_event(int tx, int ty, bool is_release) noexcept;
int blocks_drag_cell_px() noexcept;
bool drop4_update_hover(int tx, int ty) noexcept;
bool drop4_commit_hover() noexcept;
void drop4_clear_hover() noexcept;

#if !LATTER_HAS_IMU
bool blocks_can_place(const int8_t board[20][10], int kind, int rot, int px, int py) noexcept;
bool blocks_try_srs_rotate(const int8_t board[20][10], int kind, int &rot, int &px, int &py) noexcept;
int blocks_clear_full_rows(int8_t board[20][10], uint32_t &out_mask) noexcept;
int blocks_guideline_clear_score(int lines_cleared, int level) noexcept;
int drop4_find_winner(const uint8_t board[6][7], int out_cells[4][2] = nullptr) noexcept;
int drop4_choose_ai_col(const uint8_t board[6][7], int streak, uint32_t &rng_state) noexcept;
#endif

}  // namespace latter_ui
