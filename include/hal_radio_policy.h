#pragma once

// ==============================================================================
// Latter Core Wi-Fi Modem Power Save & Smart Off-Site Radio Policy
// (include/hal_radio_policy.h)
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include "hal_manifest.h"
#include "latter_prof.h"

#include <cstdint>
#include <string>

#ifdef USE_ESP32
#include <sdkconfig.h>
#ifdef USE_WIFI
#include <esp_wifi.h>
#endif
#endif
#if defined(USE_WIFI) && __has_include("esphome/components/wifi/wifi_component.h")
#include "esphome/components/wifi/wifi_component.h"
#endif

namespace latter_core {

struct WifiPowerState {
  bool hp_held{false};
  bool base_valid{false};
  bool ota_active{false};
  bool ble_coex_active{false};
  bool hosted_boot_settled{false};
  bool offsite_gate_passed{false};
  int base{-1};
  uint32_t offsite_since_ms{0};
  uint32_t scan_window_start_ms{0};
  uint32_t pause_until_ms{0};
  uint8_t backoff_stage{0};  // 0 -> 15 s, 1 -> 60 s, 2 -> 300 s
};

inline WifiPowerState &wifi_power_state() {
  static WifiPowerState s;
  return s;
}

inline int wifi_ps_mode_now() {
#if defined(USE_ESP32) && defined(USE_WIFI)
  wifi_ps_type_t t;
  if (esp_wifi_get_ps(&t) == ESP_OK) return static_cast<int>(t);
#endif
  return -1;
}

inline void wifi_sync_ps_none_now() {
#if defined(USE_ESP32) && defined(USE_WIFI)
  (void)esp_wifi_set_ps(WIFI_PS_NONE);
#endif
}

// ESP-IDF Software Coexistence (CONFIG_ESP_COEX_SW_COEXIST_ENABLE) requires Wi-Fi to stay in
// WIFI_PS_MIN_MODEM whenever the shared 2.4 GHz BLE controller is up (enabled or warm-paused)
// so the Wi-Fi MAC signals PM=1 to the AP before yielding the single radio to BLE channels
// 37/38/39. Forcing WIFI_PS_NONE while ble_up==true causes AP frames to hit a deaf radio
// (400-1118 ms ping spikes even on USB at 240 MHz with zero light sleep).
inline constexpr bool wifi_high_tput_allowed(bool high_tput_needed, bool ble_up) noexcept {
  return high_tput_needed && !ble_up;
}

// Re-clamp any upstream ESPHome caller (e.g., SendspinHub time-sync burst calling
// WiFiComponent::request_high_performance()) back to WIFI_PS_MIN_MODEM whenever the shared
// 2.4 GHz BLE controller is up.
inline constexpr bool wifi_ps_needs_coex_clamp(bool requested_ps_none, bool ble_coex_active) noexcept {
  return requested_ps_none && ble_coex_active;
}

// Native VHCI (ESP32-S3) can tear down the BT controller cleanly without P4's ~110-130 ms
// esp_hosted HCI RPC stall. Tear down (disable()) for long-duration BLE-off states ("Handheld Only" screen-off,
// off-site Wi-Fi disconnect, or weak_link rescue) to reclaim ~36 KB internal SRAM, release the
// 40 MHz MAIN_XTAL light-sleep hold, and let ESP-IDF SW Coex release WIFI_PS_MIN_MODEM.
// Keep <1 ms warm pause() for 4 s standby burst troughs, transient VA/HA-sync yields, and
// esp_hosted co-processor targets.
inline constexpr bool ble_should_disable_for_idle(bool hosted_transport, bool burst_paused,
                                                  bool beacon_paused, bool weak_link) noexcept {
  if (hosted_transport || burst_paused) return false;
  return beacon_paused || weak_link;
}

template <bool IsStationary, bool HasHostedRadio, bool TicklessIdle, typename ModeT, typename WifiT>
inline void apply_wifi_power_policy_impl(WifiT *wifi, bool high_tput_needed, int display_power_state,
                                         bool force_ps_sync, ModeT mode_light, ModeT mode_high,
                                         void (*sync_ps_none_fn)(),
                                         void (*sync_ps_base_fn)(ModeT)) {
  if (wifi == nullptr) return;
  auto &st = wifi_power_state();
  bool ap_active = false;
  if constexpr (requires { wifi->is_ap_active(); }) {
    ap_active = wifi->is_ap_active();
  }
  const bool ap_want_hp = wifi_high_tput_allowed(ap_active, st.ble_coex_active);
  if constexpr (!IsStationary) {
    ModeT base = mode_light;
    if constexpr (HasHostedRadio || TicklessIdle) {
      (void)display_power_state;
      (void)mode_high;
    } else {
      base = (display_power_state == 2) ? mode_high : mode_light;
    }
    const bool want_hp = high_tput_needed || st.ota_active || ap_want_hp;
    const bool base_changed = !st.base_valid || st.base != static_cast<int>(base);
    const bool need_hw_sync = force_ps_sync || !st.base_valid;
    const bool was_hp_held = st.hp_held;
    if (!want_hp && st.hp_held) {
      wifi->release_high_performance();
      st.hp_held = false;
    }
    // Never call set_power_save_mode(base) while hp_held is true: WiFiComponent::set_power_save_mode()
    // overwrites power_save_ directly while leaving is_high_performance_mode_ true.
    if (base_changed && !st.hp_held) {
      wifi->set_power_save_mode(base);
      st.base = static_cast<int>(base);
      st.base_valid = true;
    }
    if (want_hp) {
      if (!st.hp_held) {
        st.hp_held = wifi->request_high_performance();
      }
      if (need_hw_sync) {
        sync_ps_none_fn();
        if (st.base == static_cast<int>(base)) {
          st.base_valid = true;
        }
      }
    } else if (need_hw_sync || was_hp_held) {
      sync_ps_base_fn(base);
    }
  } else {
    (void)high_tput_needed;
    (void)display_power_state;
    (void)mode_light;
    (void)mode_high;
    (void)sync_ps_base_fn;
    const bool want_hp = st.ota_active || ap_want_hp;
    if (want_hp && !st.hp_held) {
      st.hp_held = wifi->request_high_performance();
    } else if (!want_hp && st.hp_held) {
      wifi->release_high_performance();
      st.hp_held = false;
    }
    if (want_hp && (force_ps_sync || !st.base_valid)) {
      sync_ps_none_fn();
      st.base_valid = true;
    }
  }
}

#ifdef USE_WIFI
inline void wifi_sync_ps_base_now(esphome::wifi::WiFiPowerSaveMode base) {
#if defined(USE_ESP32)
  wifi_ps_type_t ps = WIFI_PS_NONE;
  if (base == esphome::wifi::WIFI_POWER_SAVE_HIGH) {
    ps = WIFI_PS_MAX_MODEM;
  } else if (base == esphome::wifi::WIFI_POWER_SAVE_LIGHT) {
    ps = WIFI_PS_MIN_MODEM;
  }
  (void)esp_wifi_set_ps(ps);
#else
  (void)base;
#endif
}

inline void handle_wifi_power_save_changed(esphome::wifi::WiFiPowerSaveMode mode) {
  if (wifi_ps_needs_coex_clamp(mode == esphome::wifi::WIFI_POWER_SAVE_NONE,
                               wifi_power_state().ble_coex_active)) {
    wifi_sync_ps_base_now(esphome::wifi::WIFI_POWER_SAVE_LIGHT);
  }
}

template <typename WifiT>
inline void apply_wifi_power_policy(WifiT *wifi, bool high_tput_needed, int display_power_state,
                                    bool force_ps_sync = false) {
#if defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
  constexpr bool kTicklessIdle = true;
#else
  constexpr bool kTicklessIdle = false;
#endif
  apply_wifi_power_policy_impl<LATTER_IS_STATIONARY != 0, LATTER_HAS_HOSTED_RADIO != 0, kTicklessIdle>(
      wifi, high_tput_needed, display_power_state, force_ps_sync,
      esphome::wifi::WIFI_POWER_SAVE_LIGHT, esphome::wifi::WIFI_POWER_SAVE_HIGH,
      &wifi_sync_ps_none_now, &wifi_sync_ps_base_now);
}
#endif

// Pre-OTA handshake wake window: ESPHome's ESPHomeOTAComponent does not emit OTA_STARTED
// (ota: on_begin:) until after TCP accept, MAGIC_BYTES, features, Noise handshake, and any
// UDP fallback probe have already completed. On battery screen-off devices in automatic light
// sleep + WIFI_PS_MIN_MODEM, letting the chip re-sleep between handshake packets stretches
// replies past espota2.py's 0.75 s UDP_SLOW_EXCHANGE threshold and forces the entire transfer
// onto slower UDP. Watching ota_esphome->is_in_loop_state() on the first wake tick invokes
// apply_policy (acquiring latter_awake and tearing down BLE via ble_ctrl->disable() so ESP-IDF
// coex stops forcing WIFI_PS_MIN_MODEM) before synchronously applying WIFI_PS_NONE.
// Covers ESPHome's full 60 s OTA_SOCKET_TIMEOUT_HANDSHAKE (+5 s margin) so the wake guard
// never drops back into light sleep + BLE mid-handshake or across OTA_HANDSHAKE_PREEMPT retries.
inline constexpr uint32_t kOtaHandshakeBoostCapMs = 65000U;

inline void wifi_power_ota_handshake_wake() {
  wifi_sync_ps_none_now();
}

struct OtaHandshakeWakeGuard {
  using IsActiveFn = bool (*)();
  using ApplyPolicyFn = void (*)();

  IsActiveFn is_ota_active{nullptr};
  ApplyPolicyFn apply_policy{nullptr};
  bool saw_idle{false};
  bool boost_active{false};
  uint32_t boost_until_ms{0U};

  void bind(IsActiveFn active_fn, ApplyPolicyFn policy_fn) noexcept {
    is_ota_active = active_fn;
    apply_policy = policy_fn;
    saw_idle = false;
    boost_active = false;
    boost_until_ms = 0U;
  }

  void reset() noexcept {
    saw_idle = false;
    boost_active = false;
    boost_until_ms = 0U;
  }

  bool active(uint32_t now_ms) const noexcept {
    return boost_active && boost_until_ms != 0U &&
           static_cast<int32_t>(boost_until_ms - now_ms) > 0;
  }

  void clear() noexcept {
    boost_active = false;
    boost_until_ms = 0U;
  }

  // Returns true whenever radio/PM policy should be re-evaluated (rising edge into OTA
  // handshake, falling edge back to idle, or hard 65 s cap expiry).
  bool poll(uint32_t now_ms) {
    if (is_ota_active == nullptr) return false;
    const bool ota_loop_on = is_ota_active();
    if (!ota_loop_on) {
      saw_idle = true;
      if (boost_active) {
        clear();
        wifi_power_state().base_valid = false;
        if (apply_policy != nullptr) apply_policy();
        return true;
      }
      return false;
    }
    if (saw_idle && !boost_active) {
      saw_idle = false;
      boost_active = true;
      const uint32_t target = now_ms + kOtaHandshakeBoostCapMs;
      boost_until_ms = (target == 0U) ? 1U : target;
      if (apply_policy != nullptr) apply_policy();
      wifi_power_ota_handshake_wake();
      return true;
    }
    if (boost_active && !active(now_ms)) {
      clear();
      wifi_power_state().base_valid = false;
      if (apply_policy != nullptr) apply_policy();
      return true;
    }
    return false;
  }
};

inline OtaHandshakeWakeGuard &ota_handshake_wake() noexcept {
  static OtaHandshakeWakeGuard g{};
  return g;
}

// OTA blocks the main loop inside ESPHomeOTAComponent::handle_data_() for the entire transfer, so
// WiFiComponent::loop() never runs to apply request_high_performance(). Switch the modem out of
// power save synchronously here while still latching ota_active so apply_wifi_power_policy() keeps
// ESPHome's refcount in sync and restores the configured base mode if the OTA errors or aborts.
inline void wifi_power_ota_begin() {
  wifi_power_state().ota_active = true;
  ota_handshake_wake().clear();
#if defined(USE_ESP32) && defined(USE_WIFI)
  (void)esp_wifi_set_ps(WIFI_PS_NONE);
#endif
}

inline void wifi_power_ota_end() {
  auto &st = wifi_power_state();
  st.ota_active = false;
  st.base_valid = false;
}

inline uint32_t &radio_boost_until_ms() {
  static uint32_t until = 0;
  return until;
}

inline void request_radio_boost(uint32_t now_ms, uint32_t duration_ms) {
  radio_boost_until_ms() = (now_ms + duration_ms) | 1U;
}

inline bool radio_boost_active(uint32_t now_ms) {
  uint32_t &until = radio_boost_until_ms();
  if (until == 0U) return false;
  if (static_cast<int32_t>(until - now_ms) > 0) return true;
  until = 0U;
  return false;
}

inline int beacon_mode_index(const std::string &opt) {
  if (opt == "always") return 2;
  if (opt == "handheld_screen_off") return 1;
  return 0;  // "handheld_only"
}

inline constexpr uint32_t kHaConnectWaitMs = 30000U;
inline constexpr uint32_t kHaPostConnectSettleMs = 20000U;
inline constexpr uint32_t kHaPostHelloSettleHoldMs = 3000U;
inline constexpr uint32_t kHelloInFlightCapMs = 31000U;
inline constexpr uint32_t kBeaconPostHelloSettleMs = 3000U;
inline constexpr uint32_t kBleColdBootStaggerMs = 3000U;
inline constexpr uint32_t kOffsiteScanGateMs = 6000U;

// Battery screen-off BLE burst duty-cycling ("Handheld + Screen Off" mode):
// 2 s ON (2-3 multi-channel iBeacon events across ch 37/38/39) followed by 4 s PAUSED
// (warm HCI LE_Set_Adv_Enable(0) shutting down esp_coex TDM 67% of standby). Packet gaps
// stay ~4.5 s (even one missed burst is ~12.5-13.5 s < 18 s HA STALE_PROXY_SECONDS).
inline constexpr uint32_t kBleStandbyBurstOnMs = 2000U;
inline constexpr uint32_t kBleStandbyBurstPauseMs = 4000U;
// Absorb up to 150 ms of 1 s supervisor tick / FreeRTOS tickless-idle wake jitter so
// a 2 s ON window never shortens to 1 s and a 4 s pause never stretches to 5 s.
inline constexpr uint32_t kBleStandbyBurstJitterMs = 150U;

struct BleBurstState {
  bool burst_mode{false};
  bool burst_paused{false};
  uint32_t phase_start_ms{0U};
};

inline BleBurstState &ble_burst_state() {
  static BleBurstState s;
  return s;
}

inline void reset_ble_burst_state() {
  ble_burst_state() = BleBurstState{};
}

// Dock-settle / boot-locate BLE window for battery handhelds in "Handheld Only" or
// "Handheld + Screen Off" mode: on cold boot while docked OR on an unplugged -> USB-docked
// transition, keep BLE advertising active for 20 s (starting once Wi-Fi + HA sync yield
// clear) so LatterBleFabric locks onto the docked Area (clearing MIN_HOLD_SECONDS and
// Voice Follows Me dwell) before disabling BLE to restore full docked WIFI_PS_NONE throughput.
inline constexpr uint32_t kBleDockSettleMs = 20000U;

struct BleDockSettleState {
  bool initialized{false};
  bool prev_usb{false};
  bool pending{false};
  uint32_t active_start_ms{0U};
};

inline BleDockSettleState &ble_dock_settle_state() {
  static BleDockSettleState s;
  return s;
}

inline void reset_ble_dock_settle_state() {
  ble_dock_settle_state() = BleDockSettleState{};
}

// Pure phase state machine for the bounded 20 s dock-settle / boot-locate BLE window.
// Returns true while the dock-settle window should keep BLE eligible on USB power.
inline bool step_ble_dock_settle(bool eligible_mode, bool usb_powered, bool can_advertise,
                                 uint32_t now_ms, BleDockSettleState &st) {
  const bool entering_dock =
      (!st.initialized && usb_powered) || (st.initialized && !st.prev_usb && usb_powered);
  st.initialized = true;
  st.prev_usb = usb_powered;

  if (!eligible_mode || !usb_powered) {
    st.pending = false;
    st.active_start_ms = 0U;
    return false;
  }
  if (entering_dock) {
    st.pending = true;
    st.active_start_ms = 0U;
  }
  if (!st.pending) {
    return false;
  }
  if (!can_advertise) {
    return true;
  }
  if (st.active_start_ms == 0U) {
    st.active_start_ms = (now_ms == 0U) ? 1U : now_ms;
    return true;
  }
  const int32_t delta = static_cast<int32_t>(now_ms - st.active_start_ms);
  if (delta < 0) {
    st.active_start_ms = (now_ms == 0U) ? 1U : now_ms;
    return true;
  }
  if (static_cast<uint32_t>(delta) >= kBleDockSettleMs) {
    st.pending = false;
    st.active_start_ms = 0U;
    return false;
  }
  return true;
}

// Pure phase state machine for battery screen-off BLE burst duty-cycling.
// Returns true when advertising should be warm-paused in the 4 s trough.
inline bool step_ble_standby_burst(bool eligible, uint32_t now_ms, BleBurstState &st) {
  if (!eligible) {
    st = BleBurstState{};
    return false;
  }
  if (!st.burst_mode) {
    st.burst_mode = true;
    st.burst_paused = false;
    st.phase_start_ms = now_ms;
    return false;
  }
  const int32_t delta = static_cast<int32_t>(now_ms - st.phase_start_ms);
  if (delta < 0) {
    st.phase_start_ms = now_ms;
    return st.burst_paused;
  }
  const uint32_t elapsed = static_cast<uint32_t>(delta);
  const uint32_t threshold = st.burst_paused
                                 ? (kBleStandbyBurstPauseMs - kBleStandbyBurstJitterMs)
                                 : (kBleStandbyBurstOnMs - kBleStandbyBurstJitterMs);
  if (elapsed >= threshold) {
    st.burst_paused = !st.burst_paused;
    st.phase_start_ms = now_ms;
  }
  return st.burst_paused;
}

// True when BLE Area Presence tracking is logically active (either advertising or inside
// a 4 s standby burst trough). Keeps device telemetry & HA away-tracking stable without
// emitting publish_device_telemetry RPCs on every burst pulse.
inline bool ble_beacon_logically_active(bool hw_active) {
  return hw_active || ble_burst_state().burst_paused;
}

// Latest anchor (Wi-Fi connect or HA disconnect) for the bounded 30 s HA reconnect-wait window.
inline constexpr uint32_t ha_connect_wait_anchor_ms(uint32_t last_wifi_connect_ms,
                                                    uint32_t last_ha_disconnect_ms,
                                                    uint32_t now_ms) {
  return latest_monotonic_ts(last_wifi_connect_ms, last_ha_disconnect_ms, now_ms);
}

inline constexpr bool ha_connect_wait_active(bool wifi_connected, bool api_subscribed,
                                             uint32_t last_wifi_connect_ms,
                                             uint32_t last_ha_disconnect_ms,
                                             uint32_t now_ms) {
  if (!wifi_connected || api_subscribed) return false;
  const uint32_t anchor =
      ha_connect_wait_anchor_ms(last_wifi_connect_ms, last_ha_disconnect_ms, now_ms);
  return monotonic_elapsed_ms(now_ms, anchor) < kHaConnectWaitMs;
}

inline constexpr bool ha_link_settling_active(bool wifi_connected, bool ota_in_progress,
                                              bool api_subscribed,
                                              uint32_t last_wifi_connect_ms,
                                              uint32_t last_ha_connect_ms,
                                              uint32_t last_ha_disconnect_ms,
                                              uint32_t now_ms,
                                              bool post_hello_settled = false,
                                              uint32_t post_hello_settled_ms = 0U) {
  if (!wifi_connected || ota_in_progress) return false;
  if (!api_subscribed) {
    return ha_connect_wait_active(wifi_connected, false, last_wifi_connect_ms, last_ha_disconnect_ms, now_ms);
  }
  if (post_hello_settled) {
    return post_hello_settled_ms != 0U &&
           monotonic_elapsed_ms(now_ms, post_hello_settled_ms) < kHaPostHelloSettleHoldMs;
  }
  if (last_ha_connect_ms == 0U ||
      monotonic_elapsed_ms(now_ms, last_ha_connect_ms) >= kHaPostConnectSettleMs) {
    return false;
  }
  return true;
}

inline constexpr bool hello_sync_in_progress(bool hello_in_flight, uint32_t hello_started_ms,
                                             uint32_t now_ms) {
  return hello_in_flight &&
         (hello_started_ms == 0U || monotonic_elapsed_ms(now_ms, hello_started_ms) < kHelloInFlightCapMs);
}

// Yield 2.4 GHz BLE advertising during HA TCP/Noise handshakes, device_hello drain, and post-hello
// Protocol v1 hydration + cold wallpaper fetch on both cold boots and mid-session reconnects.
// Releases early as soon as post_hello_settled becomes true (plus an optional settle_stagger_ms
// cooldown so S3 VHCI BT controller init does not collide with the initial MWW/wallpaper/Sendspin burst);
// kBeaconPostHelloSettleMs (3 s) stays as the hard safety ceiling.
inline constexpr bool beacon_yield_for_ha_sync(bool wifi_connected, bool api_subscribed,
                                               bool ha_connected,
                                               uint32_t last_wifi_connect_ms,
                                               uint32_t last_ha_disconnect_ms,
                                               bool hello_in_flight, uint32_t hello_started_ms,
                                               uint32_t hello_sent_ms, uint32_t now_ms,
                                               bool post_hello_settled = false,
                                               uint32_t post_hello_settled_ms = 0U,
                                               uint32_t settle_stagger_ms = 0U) {
  if (!wifi_connected) return false;
  if (ha_connect_wait_active(wifi_connected, api_subscribed, last_wifi_connect_ms, last_ha_disconnect_ms, now_ms)) {
    return true;
  }
  if (hello_sync_in_progress(hello_in_flight, hello_started_ms, now_ms)) {
    return true;
  }
  if (post_hello_settled) {
    if (settle_stagger_ms > 0U && post_hello_settled_ms != 0U &&
        monotonic_elapsed_ms(now_ms, post_hello_settled_ms) < settle_stagger_ms) {
      return true;
    }
    return false;
  }
  return ha_connected && hello_sent_ms != 0U &&
         monotonic_elapsed_ms(now_ms, hello_sent_ms) < kBeaconPostHelloSettleMs;
}

template <typename BleCtrlT, typename WifiT>
inline void evaluate_radio_policy(BleCtrlT *ble_ctrl, WifiT *wifi, bool wifi_connected, bool ble_beacon_switch_on,
                                  int beacon_mode, bool usb_powered,
                                  bool is_hibernating, bool ota_in_progress, int display_power_state,
                                  bool high_tput_needed, uint32_t now_ms,
                                  bool ha_connected = false, bool va_radio_priority = false,
                                  bool ble_link_yield = false, bool weak_link = false) {
  auto ble_is_up = [&]() -> bool {
    if (ble_ctrl == nullptr) return false;
    if (ble_ctrl->is_active()) return true;
    if constexpr (requires { ble_ctrl->is_transport_up(); }) {
      if (ble_ctrl->is_transport_up()) return true;
    }
    if constexpr (requires { ble_ctrl->is_paused(); }) {
      if (ble_ctrl->is_paused()) return true;
    }
    return false;
  };
  if (is_hibernating || ota_in_progress) {
    reset_ble_burst_state();
    (void)step_ble_dock_settle(false, usb_powered, false, now_ms, ble_dock_settle_state());
    if (ble_is_up()) {
      ESP_LOGD("ble", "Disabling BLE radio (%s)", is_hibernating ? "hibernating" : "OTA in progress");
      ble_ctrl->disable();
    }
    wifi_power_state().ble_coex_active = ble_is_up();
#ifdef USE_WIFI
    if (ota_in_progress && !is_hibernating && wifi != nullptr) {
      apply_wifi_power_policy(wifi, true, display_power_state, /*force_ps_sync=*/true);
    }
#endif
    return;
  }

  bool ble_torn_down = false;
  bool ble_brought_up = false;
  if (!ble_beacon_switch_on) {
    reset_ble_burst_state();
    (void)step_ble_dock_settle(false, usb_powered, false, now_ms, ble_dock_settle_state());
    if (ble_is_up()) {
      ESP_LOGD("ble", "Disabling BLE radio (beacon switch off)");
      ble_ctrl->disable();
      ble_torn_down = true;
    }
  } else {
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
#if LATTER_HAS_HOSTED_RADIO
    if (ha_connected || now_ms > 8000U) {
      wifi_power_state().hosted_boot_settled = true;
    }
    const bool dock_radio_ready = wifi_connected && wifi_power_state().hosted_boot_settled;
#else
    const bool dock_radio_ready = wifi_connected;
#endif
    const bool can_adv_dock =
        dock_radio_ready && !va_radio_priority && !ble_link_yield && !weak_link;
    const bool dock_settle_active = step_ble_dock_settle(
        beacon_mode < 2, usb_powered, can_adv_dock, now_ms, ble_dock_settle_state());
    const bool docked_ble_off = usb_powered && (beacon_mode < 2) && !dock_settle_active;
    const bool beacon_context_ok =
        !docked_ble_off && (dock_settle_active || (beacon_mode >= 1) || (display_power_state != 2));
#elif LATTER_HAS_BATTERY
    const bool docked_ble_off = false;
    const bool beacon_context_ok = usb_powered || (beacon_mode >= 1) || (display_power_state != 2);
#else
    (void)beacon_mode;
    (void)usb_powered;
    const bool docked_ble_off = false;
    const bool beacon_context_ok = true;
#endif
    if (docked_ble_off) {
      reset_ble_burst_state();
      if (ble_is_up()) {
        ESP_LOGD("ble", "Disabling BLE radio (docked on USB)");
        ble_ctrl->disable();
        ble_torn_down = true;
      }
    } else {
      const bool beacon_paused = !beacon_context_ok || !wifi_connected;
      if (ble_ctrl == nullptr) {
        reset_ble_burst_state();
      } else {
#if LATTER_HAS_HOSTED_RADIO
        if (ha_connected || now_ms > 8000U) {
          wifi_power_state().hosted_boot_settled = true;
        }
        const bool radio_ready = wifi_connected && wifi_power_state().hosted_boot_settled;
#else
        (void)ha_connected;
        const bool radio_ready = wifi_connected;
#endif
        const bool want_ble_logical =
            !beacon_paused && radio_ready && !va_radio_priority && !ble_link_yield && !weak_link;
#if LATTER_HAS_HOSTED_RADIO
        constexpr bool kBleHostedTransport = true;
#else
        constexpr bool kBleHostedTransport = false;
#endif
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
        constexpr bool kHasWarmPause = requires(BleCtrlT *b) { b->pause(); };
        const bool burst_eligible =
            kHasWarmPause && want_ble_logical && !usb_powered && (display_power_state == 2) &&
            (beacon_mode == 1) && !ble_ctrl->is_failed();
#else
        const bool burst_eligible = false;
#endif
        const bool was_burst_paused = ble_burst_state().burst_paused;
        const bool burst_paused = step_ble_standby_burst(burst_eligible, now_ms, ble_burst_state());
        const bool want_ble = want_ble_logical && !burst_paused;
        const bool should_disable =
            ble_should_disable_for_idle(kBleHostedTransport, burst_paused, beacon_paused, weak_link);
        if (want_ble && !ble_ctrl->is_active() && !ble_ctrl->is_failed()) {
          const bool cold_bring_up = !ble_is_up();
#ifdef USE_WIFI
          if (cold_bring_up && wifi != nullptr) {
            // Put Wi-Fi into WIFI_PS_MIN_MODEM before enabling the shared 2.4 GHz BT controller
            // so ESP-IDF SW Coex never starts while Wi-Fi is still advertising PM=0 (WIFI_PS_NONE).
            wifi_power_state().ble_coex_active = true;
            apply_wifi_power_policy(wifi, false, display_power_state, /*force_ps_sync=*/true);
          }
#endif
          if (!was_burst_paused) {
            ESP_LOGD("ble", "Enabling BLE radio (Area Presence Beacon)");
          }
          ble_ctrl->enable();
          if (cold_bring_up && ble_is_up()) {
            ble_brought_up = true;
          }
        } else if (!want_ble && should_disable && ble_is_up()) {
          reset_ble_burst_state();
          ESP_LOGD("ble", "Disabling BLE radio (%s)",
                   weak_link ? "weak Wi-Fi link"
                             : (!wifi_connected ? "off-site" : "screen-off on battery"));
          ble_ctrl->disable();
          ble_torn_down = true;
        } else if (!want_ble && ble_ctrl->is_active()) {
          if (!burst_paused) {
            ESP_LOGD("ble", "Pausing BLE radio (beacon %s)",
                     va_radio_priority ? "yielded for voice session"
                                       : (ble_link_yield ? "yielded for HA sync"
                                                         : (weak_link ? "yielded for weak Wi-Fi link"
                                                                      : (!wifi_connected ? "paused off-site"
                                                                                         : "paused for screen-off on battery"))));
          }
          if constexpr (requires { ble_ctrl->pause(); }) {
            ble_ctrl->pause();
          } else {
            ble_ctrl->disable();
            ble_torn_down = true;
          }
          if (ble_ctrl->is_failed()) {
            reset_ble_burst_state();
          }
        }
      }
    }
  }

  const bool ble_up_now = ble_is_up();
  wifi_power_state().ble_coex_active = ble_up_now;

#ifdef USE_WIFI
  if (wifi != nullptr) {
    bool wifi_paused_offsite = false;
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
    auto &ws = wifi_power_state();
    if (now_ms > kOffsiteScanGateMs) {
      ws.offsite_gate_passed = true;
    }
    if (ws.offsite_gate_passed) {
      if constexpr (requires { wifi->enable(); wifi->disable(); wifi->is_disabled(); }) {
        if (wifi_connected || usb_powered || display_power_state != 2) {
          ws.offsite_since_ms = 0;
          ws.scan_window_start_ms = 0;
          ws.pause_until_ms = 0;
          ws.backoff_stage = 0;
          if (wifi->is_disabled()) {
            ESP_LOGD("power", "Wake / USB: resuming Wi-Fi station scan immediately");
            ws.base_valid = false;
            wifi->enable();
          }
        } else {
          if (ws.offsite_since_ms == 0) {
            ws.offsite_since_ms = now_ms | 1U;
            ws.scan_window_start_ms = now_ms | 1U;
          }
          if (wifi->is_disabled()) {
            if (ws.pause_until_ms != 0 && static_cast<int32_t>(now_ms - ws.pause_until_ms) >= 0) {
              ws.pause_until_ms = 0;
              ws.scan_window_start_ms = now_ms | 1U;
              ws.base_valid = false;
              wifi->enable();
            } else {
              wifi_paused_offsite = true;
            }
          } else {
            const uint32_t active_limit_ms =
                (ws.backoff_stage == 0 && monotonic_elapsed_ms(now_ms, ws.offsite_since_ms) < 32000U)
                    ? 30000U
                    : 12000U;
            if (ws.scan_window_start_ms != 0 &&
                monotonic_elapsed_ms(now_ms, ws.scan_window_start_ms) >= active_limit_ms) {
              static constexpr uint32_t kBackoffMs[3] = {15000U, 60000U, 300000U};
              const uint32_t pause_ms = kBackoffMs[ws.backoff_stage < 3 ? ws.backoff_stage : 2];
              if (ws.backoff_stage < 2) ws.backoff_stage++;
              ws.pause_until_ms = (now_ms + pause_ms) | 1U;
              ESP_LOGD("power", "Off-site standby: pausing Wi-Fi scan for %lus",
                       static_cast<unsigned long>(pause_ms / 1000U));
              if (ws.hp_held) {
                wifi->release_high_performance();
                ws.hp_held = false;
              }
              ws.base_valid = false;
              wifi->disable();
              return;
            }
          }
        }
      }
    }
#endif
    if (!wifi_paused_offsite) {
      apply_wifi_power_policy(wifi, wifi_high_tput_allowed(high_tput_needed, ble_up_now),
                              display_power_state, ble_torn_down || ble_brought_up);
    }
  }
#else
  (void)wifi;
  (void)display_power_state;
  (void)high_tput_needed;
  (void)now_ms;
  (void)ble_torn_down;
  (void)ble_brought_up;
#endif
}

}  // namespace latter_core
