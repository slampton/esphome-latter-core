#pragma once

// Latter Core main-loop probe for [PROF:WAKE] (include/latter_prof.h) & audio fast-loop cadence.

#include "esphome/core/defines.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "audio_router.h"
#include "hal_panel_power.h"
#include "hal_radio_policy.h"
#include "hal_sleep_pm.h"
#include "hal_touch.h"
#include "esphome_bridge.h"
#include "latter_prof.h"
#include "latter_rpc.h"

#include <cstdint>
#include <functional>
#include <utility>

namespace latter_core {

class LatterLoopProbe : public ::esphome::Component
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
                      ,
                        public ::esphome::wifi::WiFiPowerSaveListener
#endif
{
 public:
  LatterLoopProbe() { this->bind_timeout_bridge_(); }

  void setup() override {
    this->bind_timeout_bridge_();
    if (::latter_rpc::rpc_state().sink_fn == nullptr) {
      ::latter_rpc::bind_sink(nullptr, &emit_api_rpc_event_sink);
    }
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
    if (!this->ps_listener_registered_ && ::esphome::wifi::global_wifi_component != nullptr) {
      ::esphome::wifi::global_wifi_component->add_power_save_listener(this);
      this->ps_listener_registered_ = true;
    }
#endif
  }

#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  void on_wifi_power_save(::esphome::wifi::WiFiPowerSaveMode mode) override {
    handle_wifi_power_save_changed(mode);
  }
#endif

  void schedule_timeout(uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
    this->set_timeout(id, delay_ms, std::move(fn));
  }

  void cancel_scheduled_timeout(uint32_t id) {
    this->cancel_timeout(id);
  }

  void loop() override {
    LoopProbeStats &s = loop_probe_stats();
    const uint32_t now = ::esphome::millis();
    ota_handshake_wake().poll(now);
    pm_poll_loop(now);
    if (s.last_ms != 0) {
      const uint32_t gap = now - s.last_ms;
      const int b = gap < 20U ? 0 : gap < 50U ? 1 : gap < 200U ? 2 : gap < 1000U ? 3 : 4;
      s.gaps[b]++;
    }
    s.last_ms = now;
    s.passes++;
    if (::esphome::HighFrequencyLoopRequester::is_high_frequency()) s.hf_passes++;

    audio_arbitrator().poll_loop(now);
    const bool need_hf = audio_arbitrator().needs_fast_loop();
    if (need_hf && !this->audio_hf_held_) {
      this->audio_hf_.start();
      this->audio_hf_held_ = true;
    } else if (!need_hf && this->audio_hf_held_) {
      this->audio_hf_.stop();
      this->audio_hf_held_ = false;
    }
  }
  float get_setup_priority() const override { return ::esphome::setup_priority::LATE; }

 protected:
  void bind_timeout_bridge_() noexcept {
    core_timeout_bridge().bind(
        this,
        +[](void *ctx, uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
          static_cast<LatterLoopProbe *>(ctx)->schedule_timeout(id, delay_ms, std::move(fn));
        },
        +[](void *ctx, uint32_t id) {
          static_cast<LatterLoopProbe *>(ctx)->cancel_scheduled_timeout(id);
        });
  }

  ::esphome::HighFrequencyLoopRequester audio_hf_{};
  bool audio_hf_held_{false};
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  bool ps_listener_registered_{false};
#endif
};

}  // namespace latter_core
