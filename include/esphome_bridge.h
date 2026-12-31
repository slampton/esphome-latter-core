#pragma once

// ==============================================================================
// Isolated ESPHome Version Gate, Bridge Declarations & OTA Lifecycle Helpers
// (include/esphome_bridge.h)
// ==============================================================================
// Declares the VoiceAssistant session/wake-word helpers, MipiDsi framebuffer
// getter, firmware update metadata readers, and OTA display lifecycle hooks.
// All Rob<> private-member accessors live exclusively inside
// components/latter_core/esphome_bridge.cpp behind ESPHOME_VERSION_CODE guards.
// ==============================================================================

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/version.h")
#include "esphome/core/version.h"
#endif

#if defined(ESPHOME_VERSION_CODE) && defined(VERSION_CODE)
static_assert(ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 12, 3),
              "Latter requires ESPHome 2026.12.3 or newer (devices/*.yaml min_version).");
#endif

#ifdef USE_ESP32
#include <esp_sleep.h>
#endif

#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "hal_radio_policy.h"
#include "hal_sleep_pm.h"
#include "state/device_runtime_state.h"

#ifndef LATTER_CORE_REV
#define LATTER_CORE_REV 2026123005L
#endif

namespace esphome {
namespace voice_assistant {
class VoiceAssistant;
}  // namespace voice_assistant
namespace micro_wake_word {
class MicroWakeWord;
}  // namespace micro_wake_word
namespace mipi_dsi {
class MipiDsi;
}  // namespace mipi_dsi
}  // namespace esphome

namespace latter_core {

#if defined(USE_API) && defined(USE_API_HOMEASSISTANT_SERVICES)
bool emit_api_rpc_event(std::string_view frame);
#else
inline bool emit_api_rpc_event(std::string_view) { return false; }
#endif

#if defined(USE_API) && defined(USE_API_NOISE)
bool refresh_pin_session_key_from_api();
#else
inline bool refresh_pin_session_key_from_api() { return false; }
#endif

inline void emit_api_rpc_event_sink(void *, const std::string &frame) {
  (void)emit_api_rpc_event(std::string_view(frame.data(), frame.size()));
}

#ifdef USE_VOICE_ASSISTANT
void stop_va_microphone(esphome::voice_assistant::VoiceAssistant *va);
void abort_voice_assistant(esphome::voice_assistant::VoiceAssistant *va);
void on_api_client_authenticated(esphome::voice_assistant::VoiceAssistant *va,
                                 std::string_view client_info,
                                 std::string_view client_address);
void clean_disconnect_api_before_hibernate(esphome::voice_assistant::VoiceAssistant *va);
#else
inline void stop_va_microphone(esphome::voice_assistant::VoiceAssistant *) {}
inline void abort_voice_assistant(esphome::voice_assistant::VoiceAssistant *) {}
inline void on_api_client_authenticated(esphome::voice_assistant::VoiceAssistant *,
                                        std::string_view, std::string_view) {}
inline void clean_disconnect_api_before_hibernate(esphome::voice_assistant::VoiceAssistant *) {}
#endif

#if defined(USE_VOICE_ASSISTANT) && defined(USE_MICRO_WAKE_WORD)
std::string primary_wake_word_name(esphome::micro_wake_word::MicroWakeWord *mww);
void cycle_primary_wake_word(esphome::voice_assistant::VoiceAssistant *va,
                             esphome::micro_wake_word::MicroWakeWord *mww);
#else
inline std::string primary_wake_word_name(esphome::micro_wake_word::MicroWakeWord *) { return "None"; }
inline void cycle_primary_wake_word(esphome::voice_assistant::VoiceAssistant *,
                                    esphome::micro_wake_word::MicroWakeWord *) {}
#endif

#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
uint8_t *get_mipi_dsi_buffer(esphome::mipi_dsi::MipiDsi *d);
void mark_mipi_dsi_dirty_rect(esphome::mipi_dsi::MipiDsi *d, int x, int y, int w, int h);
#else
inline uint8_t *get_mipi_dsi_buffer(esphome::mipi_dsi::MipiDsi *) { return nullptr; }
inline void mark_mipi_dsi_dirty_rect(esphome::mipi_dsi::MipiDsi *, int, int, int, int) {}
#endif

template <typename UpdT>
  requires(!std::is_pointer_v<UpdT>)
inline std::string fw_update_latest_version(const UpdT *upd) {
  if (upd == nullptr) return "";
  if constexpr (requires { upd->update_info.latest_version; }) {
    return upd->update_info.latest_version;
  }
  return "";
}

template <typename UpdT>
inline std::string fw_update_latest_version(UpdT *const *upd_ptr) {
  return (upd_ptr != nullptr) ? fw_update_latest_version(*upd_ptr) : std::string{};
}

template <typename UpdT>
  requires(!std::is_pointer_v<UpdT>)
inline std::string fw_update_release_summary(const UpdT *upd) {
  if (upd == nullptr) return "";
  if constexpr (requires { upd->update_info.summary; }) {
    return upd->update_info.summary;
  }
  return "";
}

template <typename UpdT>
inline std::string fw_update_release_summary(UpdT *const *upd_ptr) {
  return (upd_ptr != nullptr) ? fw_update_release_summary(*upd_ptr) : std::string{};
}

inline bool &speaker_volume_boot_synced() {
  static bool synced = false;
  return synced;
}

// ==============================================================================
// Unified Display Poller, Panel Cut-Off & OTA Lifecycle Helpers
// ==============================================================================
template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void sync_display_poller(DispT *disp, bool force = false) {
  if (disp == nullptr) return;
  auto &dl = display_lifecycle();
  const bool want = dl.want_disp_poller();
  if (!force && dl.disp_poller_running == want) return;
  dl.disp_poller_running = want;
  if (want) {
    disp->start_poller();
  } else {
    disp->stop_poller();
  }
}

template <typename DispT>
inline void sync_display_poller(DispT *const *disp_ptr, bool force = false) {
  if (disp_ptr != nullptr) sync_display_poller(*disp_ptr, force);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void hal_panel_cut_off(DispT *disp, bool wait_dcs_sleep = false) {
  if (disp == nullptr) return;
#if defined(USE_ESP32) && defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
  const bool was_not_asleep = (panel_dcs_state().phase != PanelDcsState::ASLEEP);
#else
  const bool was_not_asleep = false;
#endif
  hal_set_display_brightness_f(disp, 0.0f);
  if (wait_dcs_sleep) {
    hal_panel_dcs_flush(disp);
#if defined(USE_ESP32) && defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
    if (was_not_asleep) {
      esphome::delay(kPanelDcsSlpoutMs);
    }
#else
    (void)was_not_asleep;
#endif
  } else {
    (void)was_not_asleep;
  }
}

template <typename DispT>
inline void hal_panel_cut_off(DispT *const *disp_ptr, bool wait_dcs_sleep = false) {
  if (disp_ptr != nullptr) hal_panel_cut_off(*disp_ptr, wait_dcs_sleep);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_begin(DispT *disp, DeviceRuntimeState &rt = runtime_state()) {
  rt.nav.ota_in_progress = true;
  stall_guard_pause(true);
  wifi_power_ota_begin();
  rt.nav.ota_progress_pct = 0;
  rt.nav.ota_last_draw_ms = 0U;
  rt.nav.ota_draw_seeded = false;
  display_lifecycle().on_ota_begin(rt.nav.display_power_state, rt.nav.sleep_start_time);
  if (disp != nullptr) {
    sync_display_poller(disp, /*force=*/true);
    hal_set_display_brightness_f(disp, 0.90f);
    hal_panel_dcs_flush(disp);
  }
}

template <typename DispT>
inline void handle_ota_begin(DispT *const *disp_ptr, DeviceRuntimeState &rt = runtime_state()) {
  if (disp_ptr != nullptr) handle_ota_begin(*disp_ptr, rt);
}

// Pure time-gated OTA progress redraw: draws every >=1% step once the minimum inter-frame
// interval has elapsed (eliminating double-gate pct-floor skipping against ESPHome's ~1 s
// native OTA callback cadence while bounding flash-write redraw overhead).
inline constexpr uint32_t ota_progress_min_step_ms() noexcept {
#if defined(LATTER_DSI_IRAM_SAFE) && LATTER_DSI_IRAM_SAFE
  return 500U;
#else
  return 250U;
#endif
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_progress(DispT *disp, float raw_pct, uint32_t now_m,
                                DeviceRuntimeState &rt = runtime_state()) {
  const int pct = std::clamp(static_cast<int>(raw_pct), 0, 100);
  const bool elapsed_ok =
      !rt.nav.ota_draw_seeded ||
      (static_cast<uint32_t>(now_m - rt.nav.ota_last_draw_ms) >= ota_progress_min_step_ms());
  if (pct != rt.nav.ota_progress_pct &&
      (pct == 100 || pct < rt.nav.ota_progress_pct || elapsed_ok)) {
    rt.nav.ota_progress_pct = pct;
    rt.nav.ota_last_draw_ms = now_m;
    rt.nav.ota_draw_seeded = true;
    if (disp != nullptr) disp->update();
  }
}

template <typename DispT>
inline void handle_ota_progress(DispT *const *disp_ptr, float raw_pct, uint32_t now_m,
                                DeviceRuntimeState &rt = runtime_state()) {
  if (disp_ptr != nullptr) handle_ota_progress(*disp_ptr, raw_pct, now_m, rt);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_end(DispT *disp, DeviceRuntimeState &rt = runtime_state()) {
  if (rt.nav.ota_in_progress) {
    rt.nav.ota_progress_pct = 100;
  }
  display_lifecycle().on_ota_end(hal_millis_now(), rt.nav.display_power_state, rt.nav.sleep_start_time);
  if (disp != nullptr) {
    disp->update();
    display_lifecycle().poller_held = true;
    sync_display_poller(disp, /*force=*/true);
    hal_panel_cut_off(disp, /*wait_dcs_sleep=*/true);
  }
  rt.nav.ota_in_progress = false;
  rt.nav.ota_last_draw_ms = 0U;
  rt.nav.ota_draw_seeded = false;
  stall_guard_pause(false);
  wifi_power_ota_end();
}

template <typename DispT>
inline void handle_ota_end(DispT *const *disp_ptr, DeviceRuntimeState &rt = runtime_state()) {
  if (disp_ptr != nullptr) handle_ota_end(*disp_ptr, rt);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_error(DispT *disp, uint32_t now_m, DeviceRuntimeState &rt = runtime_state()) {
  rt.nav.ota_in_progress = false;
  rt.nav.ota_progress_pct = 0;
  rt.nav.ota_last_draw_ms = 0U;
  rt.nav.ota_draw_seeded = false;
  rt.alert.title = "Update failed";
  rt.alert.message = "Firmware update interrupted";
  rt.alert.priority = "warning";
  rt.alert.priority_level = AlertPriority::Warning;
  rt.alert.duration_ms = 5000U;
  rt.alert.start_ms = now_m;
  rt.alert.active = true;
  display_lifecycle().on_ota_end(now_m, rt.nav.display_power_state, rt.nav.sleep_start_time);
  stall_guard_pause(false);
  wifi_power_ota_end();
  if (disp != nullptr) {
    sync_display_poller(disp, /*force=*/true);
    disp->update();
  }
}

template <typename DispT>
inline void handle_ota_error(DispT *const *disp_ptr, uint32_t now_m, DeviceRuntimeState &rt = runtime_state()) {
  if (disp_ptr != nullptr) handle_ota_error(*disp_ptr, now_m, rt);
}

}  // namespace latter_core
