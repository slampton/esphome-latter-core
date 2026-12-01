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
static_assert(ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 11, 1),
              "Latter requires ESPHome 2026.11.1 or newer (devices/*.yaml min_version).");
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
#define LATTER_CORE_REV 2026113004L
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
#else
inline uint8_t *get_mipi_dsi_buffer(esphome::mipi_dsi::MipiDsi *) { return nullptr; }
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
inline void handle_ota_begin(DispT *disp, bool &ota_in_progress, int &ota_progress_pct,
                             uint32_t &sleep_start_time, int &display_power_state) {
  ota_in_progress = true;
  stall_guard_pause(true);
  wifi_power_ota_begin();
  ota_progress_pct = 0;
  display_lifecycle().on_ota_begin(display_power_state, sleep_start_time);
  if (disp != nullptr) {
    sync_display_poller(disp, /*force=*/true);
    hal_set_display_brightness_f(disp, 0.90f);
    hal_panel_dcs_flush(disp);
  }
}

template <typename DispT>
inline void handle_ota_begin(DispT *const *disp_ptr, bool &ota_in_progress, int &ota_progress_pct,
                             uint32_t &sleep_start_time, int &display_power_state) {
  if (disp_ptr != nullptr) {
    handle_ota_begin(*disp_ptr, ota_in_progress, ota_progress_pct, sleep_start_time, display_power_state);
  }
}

template <typename DispT>
inline void handle_ota_begin(DispT *disp_or_ptr, DeviceRuntimeState &rt = runtime_state()) {
  handle_ota_begin(disp_or_ptr, rt.nav.ota_in_progress, rt.nav.ota_progress_pct,
                   rt.nav.sleep_start_time, rt.nav.display_power_state);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_progress(DispT *disp, float raw_pct, int &ota_progress_pct, uint32_t now_m) {
  static uint32_t last_ota_draw_ms = 0;
  int pct = static_cast<int>(raw_pct);
#if defined(LATTER_DSI_IRAM_SAFE)
  constexpr int min_step_pct = 10;
  constexpr uint32_t min_step_ms = 800U;
#else
  constexpr int min_step_pct = 5;
  constexpr uint32_t min_step_ms = 400U;
#endif
  if (pct != ota_progress_pct &&
      (pct == 100 || (pct - ota_progress_pct >= min_step_pct && (now_m - last_ota_draw_ms >= min_step_ms)) ||
       pct < ota_progress_pct)) {
    ota_progress_pct = pct;
    last_ota_draw_ms = now_m;
    if (disp != nullptr) disp->update();
  }
}

template <typename DispT>
inline void handle_ota_progress(DispT *const *disp_ptr, float raw_pct, int &ota_progress_pct, uint32_t now_m) {
  if (disp_ptr != nullptr) handle_ota_progress(*disp_ptr, raw_pct, ota_progress_pct, now_m);
}

template <typename DispT>
inline void handle_ota_progress(DispT *disp_or_ptr, float raw_pct, uint32_t now_m,
                                DeviceRuntimeState &rt = runtime_state()) {
  handle_ota_progress(disp_or_ptr, raw_pct, rt.nav.ota_progress_pct, now_m);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_end(DispT *disp, bool &ota_in_progress, int &ota_progress_pct) {
  if (ota_in_progress) {
    ota_progress_pct = 100;
  }
  display_lifecycle().on_ota_end(hal_millis_now());
  if (disp != nullptr) {
    disp->update();
    display_lifecycle().poller_held = true;
    sync_display_poller(disp, /*force=*/true);
    hal_panel_cut_off(disp, /*wait_dcs_sleep=*/true);
  }
  ota_in_progress = false;
  stall_guard_pause(false);
  wifi_power_ota_end();
}

template <typename DispT>
inline void handle_ota_end(DispT *const *disp_ptr, bool &ota_in_progress, int &ota_progress_pct) {
  if (disp_ptr != nullptr) handle_ota_end(*disp_ptr, ota_in_progress, ota_progress_pct);
}

template <typename DispT>
inline void handle_ota_end(DispT *disp_or_ptr, DeviceRuntimeState &rt = runtime_state()) {
  handle_ota_end(disp_or_ptr, rt.nav.ota_in_progress, rt.nav.ota_progress_pct);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void handle_ota_error(DispT *disp, bool &ota_in_progress, int &ota_progress_pct,
                             bool &notif_active, std::string &notif_title, std::string &notif_message,
                             std::string &notif_priority, uint32_t &notif_duration_ms,
                             uint32_t &notif_start_ms, uint32_t now_m) {
  ota_in_progress = false;
  ota_progress_pct = 0;
  notif_title = "Update failed";
  notif_message = "Firmware update interrupted";
  notif_priority = "warning";
  notif_duration_ms = 5000U;
  notif_start_ms = now_m;
  notif_active = true;
  display_lifecycle().on_ota_end(now_m);
  stall_guard_pause(false);
  wifi_power_ota_end();
  if (disp != nullptr) {
    sync_display_poller(disp, /*force=*/true);
    disp->update();
  }
}

template <typename DispT>
inline void handle_ota_error(DispT *const *disp_ptr, bool &ota_in_progress, int &ota_progress_pct,
                             bool &notif_active, std::string &notif_title, std::string &notif_message,
                             std::string &notif_priority, uint32_t &notif_duration_ms,
                             uint32_t &notif_start_ms, uint32_t now_m) {
  if (disp_ptr != nullptr) {
    handle_ota_error(*disp_ptr, ota_in_progress, ota_progress_pct,
                     notif_active, notif_title, notif_message,
                     notif_priority, notif_duration_ms, notif_start_ms, now_m);
  }
}

template <typename DispT>
inline void handle_ota_error(DispT *disp_or_ptr, uint32_t now_m, DeviceRuntimeState &rt = runtime_state()) {
  rt.alert.priority_level = AlertPriority::Normal;
  display_lifecycle().on_ota_end(now_m, rt.nav.display_power_state, rt.nav.sleep_start_time);
  handle_ota_error(disp_or_ptr, rt.nav.ota_in_progress, rt.nav.ota_progress_pct,
                   rt.alert.active, rt.alert.title, rt.alert.message,
                   rt.alert.priority, rt.alert.duration_ms, rt.alert.start_ms, now_m);
}

}  // namespace latter_core
