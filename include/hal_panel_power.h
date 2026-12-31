#pragma once

// ==============================================================================
// Latter HAL: Display Backlight LEDC, DCS Panel Sleep & Touch Monitor Mode
// (hal_panel_power.h)
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/component.h")
#include "esphome/core/component.h"
#define LATTER_HAS_ESPHOME_COMPONENT 1
#else
#define LATTER_HAS_ESPHOME_COMPONENT 0
#endif
#if defined(USE_ESP32) && __has_include("esphome/core/hal.h")
#include "esphome/core/hal.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include "hal_manifest.h"
#include "latter_prof.h"
#include "state/device_runtime_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <type_traits>
#include <utility>

#ifndef LATTER_BRI_PWM_GAMMA_X100
#ifdef LATTER_BRI_GAMMA_X100
#define LATTER_BRI_PWM_GAMMA_X100 LATTER_BRI_GAMMA_X100
#else
#define LATTER_BRI_PWM_GAMMA_X100 220
#endif
#endif
#ifndef LATTER_BRI_DCS_GAMMA_X100
#ifdef LATTER_BRI_GAMMA_X100
#define LATTER_BRI_DCS_GAMMA_X100 LATTER_BRI_GAMMA_X100
#else
#define LATTER_BRI_DCS_GAMMA_X100 150
#endif
#endif
#ifndef LATTER_BRI_DCS_MIN
#define LATTER_BRI_DCS_MIN 2
#endif
#ifndef LATTER_BRI_DCS_MAX
#define LATTER_BRI_DCS_MAX 255
#endif

#ifdef USE_ESP32
#include <driver/gpio.h>
#ifdef LATTER_BACKLIGHT_PIN
#include <driver/ledc.h>
#endif
#include <sdkconfig.h>
#endif
#ifdef USE_I2C
#include "esphome/components/i2c/i2c_bus.h"
#endif

namespace latter_core {

// Reserved numeric timeout IDs dispatched via LatterLoopProbe::schedule_timeout (CoreTimeoutBridge):
//   0x4C410001U..0x4C41000FU : UI compositor frame/weather/activity schedulers (include/ui_compositor.h)
//   0x4C410010U..0x4C41001FU : HAL panel power & MIPI-DCS SLPOUT/DISPON state machine (this file)
inline constexpr uint32_t kTimeoutPanelDcsId = 0x4C410010U;

struct CoreTimeoutBridge {
  void *ctx{nullptr};
  void (*schedule_fn)(void *ctx, uint32_t id, uint32_t delay_ms, std::function<void()> &&fn){nullptr};
  void (*cancel_fn)(void *ctx, uint32_t id){nullptr};

  void bind(void *c,
            void (*sched)(void *, uint32_t, uint32_t, std::function<void()> &&),
            void (*cancel)(void *, uint32_t)) noexcept {
    ctx = c;
    schedule_fn = sched;
    cancel_fn = cancel;
  }

  void reset() noexcept {
    ctx = nullptr;
    schedule_fn = nullptr;
    cancel_fn = nullptr;
  }
};

inline CoreTimeoutBridge &core_timeout_bridge() {
  static CoreTimeoutBridge b{};
  return b;
}

inline void schedule_core_timeout(uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
  auto &b = core_timeout_bridge();
  if (b.schedule_fn != nullptr && fn) {
    b.schedule_fn(b.ctx, id, delay_ms, std::move(fn));
  }
}

inline void cancel_core_timeout(uint32_t id) {
  auto &b = core_timeout_bridge();
  if (b.cancel_fn != nullptr) {
    b.cancel_fn(b.ctx, id);
  }
}

struct PanelDcsState {
  enum Phase : uint8_t { AWAKE, WAKING, ASLEEP };
  Phase phase = AWAKE;     // at boot the panel's init sequence has already sent SLPOUT + DISPON
  uint8_t want_bri = 0;    // latest requested brightness byte (0 = screen off)
  uint32_t slpout_ms = 0;  // millis() of the last SLPOUT (0 = none since boot)
};

inline PanelDcsState &panel_dcs_state() {
  static PanelDcsState s;
  return s;
}

inline constexpr uint32_t kPanelDcsSlpoutMs = 120U;

// Milliseconds until the last SLPOUT has settled for state `st` (0 = settled).
inline constexpr uint32_t panel_dcs_settle_left_for(const PanelDcsState &st, uint32_t now_ms) {
  if (st.slpout_ms == 0) return 0U;
  const uint32_t since = monotonic_elapsed_ms(now_ms, st.slpout_ms);
  return (since >= kPanelDcsSlpoutMs) ? 0U : (kPanelDcsSlpoutMs - since);
}

// Milliseconds until the last SLPOUT has settled (0 = settled).
inline uint32_t panel_dcs_settle_left_ms(uint32_t now_ms) {
  return panel_dcs_settle_left_for(panel_dcs_state(), now_ms);
}

struct PanelDcsStepResult {
  bool send_slpout = false;
  bool send_dispon = false;
  bool send_dispoff = false;
  bool send_slpin = false;
  bool apply_hw_bri = false;
  uint8_t hw_bri = 0;
  uint32_t rearm_ms = 0;
};

// Pure state-machine transition for MIPI-DCS panel sleep/wake sequencing.
inline constexpr PanelDcsStepResult step_panel_dcs_state(PanelDcsState &st, uint32_t now_ms) {
  PanelDcsStepResult r{};
  if (st.want_bri > 0) {
    if (st.phase == PanelDcsState::ASLEEP) {
      r.send_slpout = true;
      st.slpout_ms = (now_ms != 0U) ? now_ms : 1U;
      st.phase = PanelDcsState::WAKING;
      r.rearm_ms = kPanelDcsSlpoutMs;
      return r;
    }
    if (st.phase == PanelDcsState::WAKING) {
      const uint32_t left = panel_dcs_settle_left_for(st, now_ms);
      if (left > 0U) {
        r.rearm_ms = left;
        return r;
      }
      r.send_dispon = true;
      st.phase = PanelDcsState::AWAKE;
    }
    r.apply_hw_bri = true;
    r.hw_bri = st.want_bri;
    return r;
  }
  if (st.phase == PanelDcsState::ASLEEP) return r;
  r.apply_hw_bri = true;
  r.hw_bri = 0;
  const uint32_t left = panel_dcs_settle_left_for(st, now_ms);
  if (left > 0U) {
    r.rearm_ms = left;
    return r;
  }
  if (st.phase == PanelDcsState::AWAKE) r.send_dispoff = true;
  r.send_slpin = true;
  st.phase = PanelDcsState::ASLEEP;
  return r;
}

// Moves the panel one step towards panel_dcs_state().want_bri; re-arms itself while a DCS wait runs.
// Supports both self-emissive QSPI AMOLEDs (cmd 0x02, 24-bit addr = DCS << 8 + set_brightness)
// and 1-lane SPI IPS panels with LATTER_PANEL_DCS_SLEEP=1 (e.g. ST7796: 8-bit DCS 0x28/0x10/0x11/0x29).
template <typename DispT>
inline void hal_panel_dcs_service(DispT *disp) {
  if (disp == nullptr) return;
  auto &st = panel_dcs_state();
  auto apply_hw_bri = [disp](uint8_t b) {
    if constexpr (requires(DispT *d, uint8_t v) { d->set_brightness(v); }) {
      disp->set_brightness(b);
    } else {
      (void)b;
    }
  };
#if defined(USE_ESP32) && LATTER_HAS_ESPHOME_COMPONENT && defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
  if constexpr (requires(DispT *d, const uint8_t *b) {
                  d->enable();
                  d->disable();
                  d->write_cmd_addr_data(size_t{8}, uint32_t{0x02}, size_t{24}, uint32_t{0}, b, size_t{0});
                }) {
    if (!disp->is_ready()) {
      apply_hw_bri(st.want_bri);
      return;
    }
    auto dcs = [disp](uint8_t cmd) {
      uint8_t dummy = cmd;
#if LATTER_PANEL_IPS
      static_assert(
          false
#if defined(LATTER_DISPLAY_DC_PIN)
              || true
#endif
          ,
          "1-lane SPI panel with LATTER_PANEL_DCS_SLEEP=1 must define LATTER_DISPLAY_DC_PIN so DCX=0 is asserted");
#if defined(LATTER_DISPLAY_DC_PIN)
      gpio_set_level(static_cast<gpio_num_t>(LATTER_DISPLAY_DC_PIN), 0);
#endif
      disp->enable();
      disp->write_cmd_addr_data(8, static_cast<uint32_t>(cmd), 0, 0, &dummy, 0);
      disp->disable();
#else
      disp->enable();
      disp->write_cmd_addr_data(8, 0x02, 24, static_cast<uint32_t>(cmd) << 8, &dummy, 0);
      disp->disable();
#endif
    };
    auto service_in = [disp](uint32_t delay_ms) {
      schedule_core_timeout(kTimeoutPanelDcsId, delay_ms, [disp]() { hal_panel_dcs_service(disp); });
    };
    const PanelDcsStepResult res = step_panel_dcs_state(st, hal_millis_now());
    if (res.send_slpout) {
      dcs(0x11);
      // MIPI-DCS exit_sleep_mode (0x11): allow >= 5 ms oscillator/charge-pump lock before Frame #1 GRAM writes.
      esphome::delay(5);
    }
    if (res.send_dispon) {
      dcs(0x29);
      LATTER_PROF_LOGI("[PROF:PANEL] dcs=wake");
    }
    if (res.apply_hw_bri) {
      apply_hw_bri(res.hw_bri);
    }
    if (res.send_dispoff) {
      dcs(0x28);
    }
    if (res.send_slpin) {
      dcs(0x10);
      LATTER_PROF_LOGI("[PROF:PANEL] dcs=sleep");
    }
    if (res.rearm_ms > 0U) {
      service_in(res.rearm_ms);
    }
  } else {
    static bool warned = false;
    if (!warned) {
      warned = true;
      ESP_LOGW("power", "LATTER_PANEL_DCS_SLEEP set but display driver exposes no SPI/QSPI command path; panel sleep disabled");
    }
    apply_hw_bri(st.want_bri);
  }
#else
  apply_hw_bri(st.want_bri);
#endif
}

template <typename DispT>
inline void hal_panel_dcs_set_brightness(DispT *disp, uint8_t bri_byte) {
  panel_dcs_state().want_bri = bri_byte;
  hal_panel_dcs_service(disp);
}

// C1-continuous linear toe on [0, kToeT0] smoothly joined (value + first derivative)
// to ((t + a) / (1 + a))^gamma on [kToeT0, 1], where a = (gamma - 1) * kToeT0.
// Eliminates the zero-slope bottom dead-zone of pure t^gamma across 1..15% while
// preserving mid/high-range calibration.
inline float hal_perceptual_curve(float t, float gamma) noexcept {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  const float g = (gamma > 0.05f) ? gamma : 1.0f;
  if (g <= 1.0f) return std::pow(t, g);
  constexpr float kToeT0 = 0.10f;
  const float a = (g - 1.0f) * kToeT0;
  const float inv_denom = 1.0f / (1.0f + a);
  if (t <= kToeT0) {
    const float f_t0 = std::pow((kToeT0 + a) * inv_denom, g);
    return (f_t0 / kToeT0) * t;
  }
  return std::pow((t + a) * inv_denom, g);
}

// Maps perceptual brightness fraction pct in [0.0f, 1.0f] onto hardware range [hw_min, hw_max]
// using a C1 linear-toe perceptual power curve (gamma = 2.20 for linear PWM IPS; 1.50 for DCS AMOLED).
// pct <= 0.0001f returns 0 (screen off); any positive pct maps into [max(1u, hw_min), hw_max].
inline uint32_t hal_map_perceptual_u32(float pct, uint32_t hw_min, uint32_t hw_max,
                                       float gamma = static_cast<float>(LATTER_BRI_PWM_GAMMA_X100) / 100.0f) {
  if (pct <= 0.0001f || hw_max == 0U) return 0U;
  if (hw_min > hw_max) hw_min = hw_max;
  const float clamped = std::clamp(pct, 0.01f, 1.0f);
  const float t = (clamped - 0.01f) / 0.99f;
  const float curve = hal_perceptual_curve(t, gamma);
  const float raw = static_cast<float>(hw_min) + static_cast<float>(hw_max - hw_min) * curve;
  const uint32_t floor_val = (hw_min > 1U) ? hw_min : 1U;
  const uint32_t rounded = static_cast<uint32_t>(std::lround(raw));
  return std::clamp(rounded, floor_val, hw_max);
}

inline constexpr uint32_t hal_backlight_max_duty(uint32_t pwm_bits) {
  return (1UL << pwm_bits) - 1UL;
}

// duty_min_pm / duty_max_pm are in permille (0..1000 = 0.0%..100.0%) so 12-bit PWM FET boards
// can express sub-percent night floors (e.g. 3 permille = 0.3% = 12/4095) cleanly.
inline uint32_t hal_map_pwm_on_duty(float pct, uint32_t pwm_bits, uint32_t duty_min_pm, uint32_t duty_max_pm,
                                    float gamma = static_cast<float>(LATTER_BRI_PWM_GAMMA_X100) / 100.0f) {
  if (pct <= 0.0001f) return 0U;
  const uint32_t max_duty = hal_backlight_max_duty(pwm_bits);
  const uint32_t on_min = (max_duty * duty_min_pm) / 1000UL;
  const uint32_t on_max = (max_duty * duty_max_pm) / 1000UL;
  return hal_map_perceptual_u32(pct, on_min, on_max, gamma);
}

// Ordered-dithered RGB565 sub-floor luma gain in Q8 (1..256) for high-cutoff analog boost
// backlights (LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT > 0):
//   - pct >= toe_frac (or subfloor disabled / screen off): 256 (unity 1.0x, zero pixel pass)
//   - 0 < pct < toe_frac: linear code-space ramp from subfloor_min_q8 (at 1%) up to 256 (at toe_pct),
//     producing a natural gamma ~2.2 optical luminance curve on IPS LCD panels without hardware dropout.
inline uint16_t hal_map_subfloor_gain_q8(
    float pct,
    uint32_t subfloor_toe_pct = static_cast<uint32_t>(LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT),
    uint32_t subfloor_min_q8 = static_cast<uint32_t>(LATTER_BACKLIGHT_SUBFLOOR_MIN_Q8)) noexcept {
  if (subfloor_toe_pct <= 1U || pct <= 0.0001f) return 256U;
  const float toe_frac = static_cast<float>(std::min<uint32_t>(subfloor_toe_pct, 99U)) * 0.01f;
  if (pct >= toe_frac) return 256U;
  const uint32_t min_q8 = std::clamp<uint32_t>(subfloor_min_q8, 1U, 255U);
  if (pct <= 0.01f) return static_cast<uint16_t>(min_q8);
  const float s = (pct - 0.01f) / (toe_frac - 0.01f);
  const long raw = std::lround(static_cast<float>(min_q8) + static_cast<float>(256U - min_q8) * s);
  return static_cast<uint16_t>(std::clamp<long>(raw, static_cast<long>(min_q8), 256L));
}

// Split hardware PWM transfer function when a sub-floor luma toe is active:
//   - 0 < pct <= toe_frac: holds hardware backlight rock-steady at duty_min_pm
//   - toe_frac < pct <= 1.0: remaps [toe_frac, 1.0] across [duty_min_pm, duty_max_pm]
inline uint32_t hal_map_pwm_on_duty_with_subfloor(
    float pct, uint32_t pwm_bits, uint32_t duty_min_pm, uint32_t duty_max_pm,
    uint32_t subfloor_toe_pct = static_cast<uint32_t>(LATTER_BACKLIGHT_SUBFLOOR_TOE_PCT),
    float gamma = static_cast<float>(LATTER_BRI_PWM_GAMMA_X100) / 100.0f) {
  if (pct <= 0.0001f) return 0U;
  if (subfloor_toe_pct <= 1U) {
    return hal_map_pwm_on_duty(pct, pwm_bits, duty_min_pm, duty_max_pm, gamma);
  }
  const float toe_frac = static_cast<float>(std::min<uint32_t>(subfloor_toe_pct, 99U)) * 0.01f;
  if (pct <= toe_frac) {
    return hal_map_pwm_on_duty(0.01f, pwm_bits, duty_min_pm, duty_max_pm, gamma);
  }
  const float remapped = 0.01f + ((std::min(pct, 1.0f) - toe_frac) / (1.0f - toe_frac)) * 0.99f;
  return hal_map_pwm_on_duty(remapped, pwm_bits, duty_min_pm, duty_max_pm, gamma);
}

inline uint8_t hal_map_dcs_brightness(float pct,
                                      uint8_t dcs_min = static_cast<uint8_t>(LATTER_BRI_DCS_MIN),
                                      uint8_t dcs_max = static_cast<uint8_t>(LATTER_BRI_DCS_MAX),
                                      float gamma = static_cast<float>(LATTER_BRI_DCS_GAMMA_X100) / 100.0f) {
  return static_cast<uint8_t>(hal_map_perceptual_u32(pct, dcs_min, dcs_max, gamma));
}

// Throttle [PROF:PANEL] bri_pwm telemetry during 600 ms Ambient Light ramps (16 ms ticks):
// always emit on first call, off<->on transitions, >=5% duty jumps, or >=350 ms elapsed.
inline bool hal_pwm_prof_should_log(uint32_t on_duty, uint32_t max_duty, uint32_t now_ms,
                                    int64_t &last_logged_on, uint32_t &last_log_ms) noexcept {
  const uint32_t step_thresh = std::max<uint32_t>(1U, max_duty / 20U);
  const bool first = (last_logged_on < 0);
  const bool on_off_edge = !first && ((on_duty == 0U) != (last_logged_on == 0));
  const uint32_t delta = first
      ? 0U
      : static_cast<uint32_t>((static_cast<int64_t>(on_duty) >= last_logged_on)
                                  ? (static_cast<int64_t>(on_duty) - last_logged_on)
                                  : (last_logged_on - static_cast<int64_t>(on_duty)));
  if (first || on_off_edge || delta >= step_thresh ||
      monotonic_elapsed_ms(now_ms, last_log_ms) >= 350U) {
    last_logged_on = static_cast<int64_t>(on_duty);
    last_log_ms = now_ms;
    return true;
  }
  return false;
}

#if defined(USE_ESP32) && defined(LATTER_BACKLIGHT_PIN)
inline void hal_ledc_apply_on_duty(uint32_t on_duty, bool is_on) {
  constexpr uint32_t kPwmBits = static_cast<uint32_t>(LATTER_BACKLIGHT_PWM_BITS);
  static_assert(kPwmBits >= 8 && kPwmBits <= 13, "LATTER_BACKLIGHT_PWM_BITS must be 8..13");
  constexpr uint32_t kMaxDuty = hal_backlight_max_duty(kPwmBits);
#if defined(LATTER_BACKLIGHT_INVERTED) && LATTER_BACKLIGHT_INVERTED
  const uint32_t hw_duty = kMaxDuty - on_duty;
  const int gpio_on_lvl = 0;
  const int gpio_off_lvl = 1;
#else
  const uint32_t hw_duty = on_duty;
  const int gpio_on_lvl = 1;
  const int gpio_off_lvl = 0;
#endif
  static bool ledc_timer_inited = false;
  static bool ledc_channel_inited = false;
  static bool ledc_warned = false;
  static int64_t last_hw_duty = -1;
  static int64_t last_prof_on = -1;
  static uint32_t last_prof_ms = 0U;
  if (!ledc_timer_inited) {
    ledc_timer_config_t ledc_timer = {};
    ledc_timer.speed_mode = LEDC_LOW_SPEED_MODE;
    ledc_timer.duty_resolution = static_cast<ledc_timer_bit_t>(kPwmBits);
    ledc_timer.timer_num = LEDC_TIMER_0;
    ledc_timer.freq_hz = LATTER_BACKLIGHT_PWM_HZ;
    ledc_timer.clk_cfg = LEDC_AUTO_CLK;
    const esp_err_t err = ledc_timer_config(&ledc_timer);
    if (err == ESP_OK) {
      ledc_timer_inited = true;
    } else if (!ledc_warned) {
      ledc_warned = true;
#ifdef ESP_LOGW
      ESP_LOGW("power", "Backlight LEDC timer init failed (err=%d, hz=%d, bits=%lu)",
               static_cast<int>(err), static_cast<int>(LATTER_BACKLIGHT_PWM_HZ),
               static_cast<unsigned long>(kPwmBits));
#endif
    }
  }
  if (ledc_timer_inited) {
    if (!ledc_channel_inited) {
      ledc_channel_config_t ledc_channel = {};
      ledc_channel.gpio_num = LATTER_BACKLIGHT_PIN;
      ledc_channel.speed_mode = LEDC_LOW_SPEED_MODE;
      ledc_channel.channel = LEDC_CHANNEL_0;
      // intr_type is zero-initialized by {} (LEDC_INTR_DISABLE == 0 on IDF 5.x; deprecated in IDF 6.x).
      ledc_channel.timer_sel = LEDC_TIMER_0;
      ledc_channel.duty = hw_duty;
      ledc_channel.hpoint = 0;
      const esp_err_t err = ledc_channel_config(&ledc_channel);
      if (err == ESP_OK) {
        ledc_channel_inited = true;
        last_hw_duty = hw_duty;
        last_prof_on = static_cast<int64_t>(on_duty);
        last_prof_ms = esphome::millis();
        LATTER_PROF_LOGI("[PROF:PANEL] bri_pwm init on=%lu/%lu hw=%lu",
                         static_cast<unsigned long>(on_duty), static_cast<unsigned long>(kMaxDuty),
                         static_cast<unsigned long>(hw_duty));
      } else if (!ledc_warned) {
        ledc_warned = true;
#ifdef ESP_LOGW
        ESP_LOGW("power", "Backlight LEDC channel init failed (err=%d, pin=%d)",
                 static_cast<int>(err), static_cast<int>(LATTER_BACKLIGHT_PIN));
#endif
      }
    } else if (last_hw_duty != static_cast<int64_t>(hw_duty)) {
      ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, hw_duty);
      ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
      last_hw_duty = hw_duty;
      if (profiler_enabled() &&
          hal_pwm_prof_should_log(on_duty, kMaxDuty, esphome::millis(), last_prof_on, last_prof_ms)) {
        LATTER_PROF_LOGI("[PROF:PANEL] bri_pwm on=%lu/%lu hw=%lu",
                         static_cast<unsigned long>(on_duty), static_cast<unsigned long>(kMaxDuty),
                         static_cast<unsigned long>(hw_duty));
      }
    }
  } else {
    gpio_set_direction(static_cast<gpio_num_t>(LATTER_BACKLIGHT_PIN), GPIO_MODE_OUTPUT);
    gpio_set_level(static_cast<gpio_num_t>(LATTER_BACKLIGHT_PIN), is_on ? gpio_on_lvl : gpio_off_lvl);
  }
}
#endif

inline constexpr int hal_backlight_en_gpio_level(
    bool is_on, bool en_inverted = (LATTER_BACKLIGHT_EN_INVERTED != 0)) noexcept {
  return en_inverted ? (is_on ? 0 : 1) : (is_on ? 1 : 0);
}

inline uint8_t hal_backlight_float_to_pct(float pct) noexcept {
  if (pct <= 0.0001f) return 0U;
  const float clamped = std::clamp(pct, 0.0f, 1.0f);
  const long rounded = std::lround(clamped * 100.0f);
  return static_cast<uint8_t>(std::clamp<long>(rounded, 1L, 100L));
}

template <bool CustomBacklight, typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline bool hal_set_display_brightness_impl(DispT *disp, float pct) {
  [[maybe_unused]] const bool is_on = (pct > 0.0001f);
  auto &nav = runtime_state().nav;
  const int16_t raw_bench = is_on ? nav.bench_raw_bri : static_cast<int16_t>(-1);
  [[maybe_unused]] const bool effective_en_on = (raw_bench >= 0) ? (raw_bench > 0) : is_on;
  const uint16_t want_gain_q8 =
      (!is_on || raw_bench >= 0) ? 256U : hal_map_subfloor_gain_q8(pct);
  bool need_subfloor_redraw = false;
  if (nav.subfloor_gain_q8 != want_gain_q8) {
    nav.subfloor_gain_q8 = want_gain_q8;
    nav.ui_dirty_full = true;
    need_subfloor_redraw = is_on && (nav.display_power_state != 2) && !nav.is_hibernating;
  }
#if defined(USE_ESP32) && defined(LATTER_BACKLIGHT_EN_PIN)
  {
    static int s_last_en = -1;
    const int want_en = hal_backlight_en_gpio_level(effective_en_on);
    if (s_last_en != want_en) {
      gpio_set_direction(static_cast<gpio_num_t>(LATTER_BACKLIGHT_EN_PIN), GPIO_MODE_OUTPUT);
      gpio_set_level(static_cast<gpio_num_t>(LATTER_BACKLIGHT_EN_PIN), want_en);
      s_last_en = want_en;
    }
  }
#endif
  if constexpr (CustomBacklight) {
    const uint8_t custom_lvl = (raw_bench >= 0)
        ? static_cast<uint8_t>(std::clamp<int>(raw_bench, 0, 100))
        : hal_backlight_float_to_pct(pct);
    if (raw_bench >= 0) {
      static int s_last_bench_custom = -1;
      if (s_last_bench_custom != static_cast<int>(custom_lvl)) {
        s_last_bench_custom = static_cast<int>(custom_lvl);
#ifdef ESP_LOGI
        ESP_LOGI("power", "Bench raw custom brightness: %u%%", static_cast<unsigned>(custom_lvl));
#endif
      }
    }
    if (auto fn = runtime_state().hw_set_backlight_level; fn != nullptr) {
      fn(custom_lvl);
    }
#if defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
    const uint8_t dcs_wake = effective_en_on
        ? static_cast<uint8_t>(std::max<uint32_t>(1U, static_cast<uint32_t>(std::lround(std::clamp(pct, 0.0f, 1.0f) * 255.0f))))
        : static_cast<uint8_t>(0U);
    if (disp != nullptr) hal_panel_dcs_set_brightness(disp, dcs_wake);
#else
    (void)disp;
#endif
  } else {
#if defined(USE_ESP32) && defined(LATTER_BACKLIGHT_PIN)
    constexpr uint32_t kPwmBits = static_cast<uint32_t>(LATTER_BACKLIGHT_PWM_BITS);
    static_assert(kPwmBits >= 8 && kPwmBits <= 13, "LATTER_BACKLIGHT_PWM_BITS must be 8..13");
    static_assert(LATTER_BACKLIGHT_DUTY_MIN_PM >= 0 && LATTER_BACKLIGHT_DUTY_MIN_PM < LATTER_BACKLIGHT_DUTY_MAX_PM &&
                      LATTER_BACKLIGHT_DUTY_MAX_PM <= 1000,
                  "LATTER_BACKLIGHT_DUTY_MIN_PM/_MAX_PM must satisfy 0 <= MIN < MAX <= 1000");
    uint32_t on_duty = 0U;
    if (raw_bench >= 0) {
      const uint32_t raw_pm = static_cast<uint32_t>(std::clamp<int>(raw_bench, 0, 1000));
      constexpr uint32_t kMaxDuty = hal_backlight_max_duty(kPwmBits);
      on_duty = (kMaxDuty * raw_pm) / 1000UL;
      static int s_last_bench_pm = -1;
      if (s_last_bench_pm != static_cast<int>(raw_pm)) {
        s_last_bench_pm = static_cast<int>(raw_pm);
#ifdef ESP_LOGI
        ESP_LOGI("power", "Bench raw PWM: %lu permille -> on_duty=%lu/%lu",
                 static_cast<unsigned long>(raw_pm), static_cast<unsigned long>(on_duty),
                 static_cast<unsigned long>(kMaxDuty));
#endif
      }
    } else {
      on_duty = hal_map_pwm_on_duty_with_subfloor(
          pct, kPwmBits, static_cast<uint32_t>(LATTER_BACKLIGHT_DUTY_MIN_PM),
          static_cast<uint32_t>(LATTER_BACKLIGHT_DUTY_MAX_PM));
    }
    hal_ledc_apply_on_duty(on_duty, effective_en_on);
#if defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
    const uint8_t dcs_wake = effective_en_on
        ? static_cast<uint8_t>(std::max<uint32_t>(1U, static_cast<uint32_t>(std::lround(std::clamp(pct, 0.0f, 1.0f) * 255.0f))))
        : static_cast<uint8_t>(0U);
    if (disp != nullptr) hal_panel_dcs_set_brightness(disp, dcs_wake);
#else
    (void)disp;
#endif
#else
    static_assert(requires(DispT *d, uint8_t v) { d->set_brightness(v); },
                  "Display driver lacks set_brightness() and neither LATTER_BACKLIGHT_PIN nor LATTER_BACKLIGHT_CUSTOM is configured");
    uint8_t bri_byte = 0U;
    if (raw_bench >= 0) {
      bri_byte = static_cast<uint8_t>(std::clamp<int>(raw_bench, 0, 255));
      static int s_last_bench_dcs = -1;
      if (s_last_bench_dcs != static_cast<int>(bri_byte)) {
        s_last_bench_dcs = static_cast<int>(bri_byte);
#ifdef ESP_LOGI
        ESP_LOGI("power", "Bench raw DCS DBV: %u/255", static_cast<unsigned>(bri_byte));
#endif
      }
    } else {
      bri_byte = hal_map_dcs_brightness(pct);
    }
    if (disp != nullptr) hal_panel_dcs_set_brightness(disp, bri_byte);
#endif
  }
  return need_subfloor_redraw;
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline bool hal_set_display_brightness_f(DispT *disp, float pct) {
  return hal_set_display_brightness_impl<(LATTER_BACKLIGHT_CUSTOM != 0)>(disp, pct);
}

template <typename DispT>
inline bool hal_set_display_brightness_f(DispT *const *disp_pp, float pct) {
  return (disp_pp != nullptr) && hal_set_display_brightness_f(*disp_pp, pct);
}

// Completes a pending DCS transition now, waiting out the SLPOUT settle time (OTA begin/end only).
template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void hal_panel_dcs_flush(DispT *disp) {
#if defined(USE_ESP32) && defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
  const auto &st = panel_dcs_state();
  const bool pending = (st.phase == PanelDcsState::WAKING) ||
                       (st.want_bri == 0 && st.phase != PanelDcsState::ASLEEP);
  if (!pending || disp == nullptr) return;
  const uint32_t left = panel_dcs_settle_left_ms(hal_millis_now());
  if (left > 0) esphome::delay(left);
  hal_panel_dcs_service(disp);
#else
  (void)disp;
#endif
}

// Non-blocking self-healing poll: completes any settled pending DCS transition (e.g. WAKING -> DISPON)
// without stalling the main loop, guarding against dropped or cancelled Component timeouts.
template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void hal_panel_dcs_poll(DispT *disp) {
#if defined(USE_ESP32) && defined(LATTER_PANEL_DCS_SLEEP) && LATTER_PANEL_DCS_SLEEP
  const auto &st = panel_dcs_state();
  const bool pending = (st.phase == PanelDcsState::WAKING) ||
                       (st.want_bri == 0 && st.phase != PanelDcsState::ASLEEP);
  if (pending && disp != nullptr && panel_dcs_settle_left_ms(hal_millis_now()) == 0U) {
    hal_panel_dcs_service(disp);
  }
#else
  (void)disp;
#endif
}

template <typename DispT>
inline void hal_panel_dcs_poll(DispT *const *disp_pp) {
  if (disp_pp != nullptr) hal_panel_dcs_poll(*disp_pp);
}

}  // namespace latter_core
