#include "esphome_bridge.h"
#include "latter_rpc.h"
#include "state/device_runtime_state.h"

#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/version.h"

#include <cstring>

#if defined(ESPHOME_VERSION_CODE) && defined(VERSION_CODE)
static_assert(ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 12, 3),
              "Latter requires ESPHome 2026.12.3 or newer (devices/*.yaml min_version).");
#endif

#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#ifdef USE_VOICE_ASSISTANT
#include "esphome/components/voice_assistant/voice_assistant.h"
#endif
#ifdef USE_MICRO_WAKE_WORD
#include "esphome/components/micro_wake_word/micro_wake_word.h"
#endif
#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
#include "esphome/components/mipi_dsi/mipi_dsi.h"
#endif

namespace {

// Standard C++ explicit-instantiation private-member bridge, isolated to this single TU.
// Awaits two upstream ESPHome public APIs so these tags can be deleted:
//   1. VoiceAssistant public synchronous session-abort hook
//      (replacing set_state_ and mic_source_; see components/latter_core/README.md).
//   2. MipiDsi public framebuffer pointer getter
//      (replacing MipiDsi::buffer_ for zero-copy RGB565 scanlines on ESP32-P4 MIPI-DSI panels).
// Guarded by the ESPHOME_VERSION_CODE >= 2026.12.3 static_assert above and the weekly
// .github/workflows/esphome-canary.yml build against upstream esphome:dev (validated on 2026.12.3).
template <typename Tag, typename Tag::type M>
struct BridgeRob {
  friend constexpr typename Tag::type bridge_get(Tag) { return M; }
};

#ifdef USE_VOICE_ASSISTANT
struct VA_SetState_Tag {
  using type = void (esphome::voice_assistant::VoiceAssistant::*)(esphome::voice_assistant::State,
                                                                  esphome::voice_assistant::State);
  friend constexpr type bridge_get(VA_SetState_Tag);
};
template struct BridgeRob<VA_SetState_Tag, &esphome::voice_assistant::VoiceAssistant::set_state_>;

#ifdef USE_MICROPHONE
struct VA_MicSource_Tag {
  using type = esphome::microphone::MicrophoneSource *esphome::voice_assistant::VoiceAssistant::*;
  friend constexpr type bridge_get(VA_MicSource_Tag);
};
template struct BridgeRob<VA_MicSource_Tag, &esphome::voice_assistant::VoiceAssistant::mic_source_>;
#endif
#endif  // USE_VOICE_ASSISTANT

#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
struct MipiDsiBufferTag {
  using type = uint8_t *(esphome::mipi_dsi::MipiDsi::*);
  friend constexpr type bridge_get(MipiDsiBufferTag);
};
template struct BridgeRob<MipiDsiBufferTag, &esphome::mipi_dsi::MipiDsi::buffer_>;

struct MipiDsiMarkDirtyTag {
  using type = void (esphome::mipi_dsi::MipiDsi::*)(int, int, int, int);
  friend constexpr type bridge_get(MipiDsiMarkDirtyTag);
};
template struct BridgeRob<MipiDsiMarkDirtyTag, &esphome::mipi_dsi::MipiDsi::mark_dirty_>;
#endif

}  // namespace

namespace latter_core {

#if defined(USE_API) && defined(USE_API_HOMEASSISTANT_SERVICES)
bool emit_api_rpc_event(std::string_view frame) {
  if (link_state().ha_actions_pending ||
      esphome::api::global_api_server == nullptr ||
      !esphome::api::global_api_server->is_connected()) {
    return false;
  }
  esphome::api::HomeassistantActionRequest req;
  req.service = esphome::ProgmemStringRef::from_lit("esphome.latter_rpc");
  req.is_event = true;
  req.data.init(1);
  auto &kv = req.data.emplace_back();
  kv.key = esphome::ProgmemStringRef::from_lit("p");
  kv.value = esphome::ProgmemStringRef(frame.data(), frame.size());
  return esphome::api::global_api_server->send_homeassistant_action(req);
}
#endif

#if defined(USE_API) && defined(USE_API_NOISE)
bool refresh_pin_session_key_from_api() {
  if (esphome::api::global_api_server == nullptr) {
    latter_rpc::clear_pin_session_key();
    return false;
  }
  const auto &noise_ctx = esphome::api::global_api_server->get_noise_ctx();
  if (!noise_ctx.has_psk()) {
    latter_rpc::clear_pin_session_key();
    return false;
  }
  esphome::noise::psk_t psk{};
  noise_ctx.load_psk(psk);
  if (esphome::noise::NoiseContext::is_all_zeros(psk)) {
    latter_rpc::clear_pin_session_key();
    return false;
  }
  const auto &prev_pin = latter_rpc::detail::pin_session_state();
  const bool had_active = prev_pin.active;
  char prev_kid[9]{};
  if (had_active) {
    std::memcpy(prev_kid, prev_pin.key_id, 9U);
  }
  const bool ok = latter_rpc::derive_pin_session_key_u32(psk.data(), device_boot_id());
  volatile uint8_t *wipe = psk.data();
  for (size_t i = 0U; i < psk.size(); ++i) {
    wipe[i] = 0U;
  }
  if (!ok || (had_active && std::memcmp(prev_pin.key_id, prev_kid, 8U) != 0)) {
    runtime_state().nav.settings_pin_unlocked = false;
  }
  return ok;
}
#endif

#ifdef USE_VOICE_ASSISTANT
void stop_va_microphone(esphome::voice_assistant::VoiceAssistant *va) {
  if (va == nullptr) return;
#ifdef USE_MICROPHONE
  auto *ms = va->*bridge_get(VA_MicSource_Tag{});
  if (ms != nullptr && ms->is_running()) {
    ms->stop();
  }
#endif
}

void abort_voice_assistant(esphome::voice_assistant::VoiceAssistant *va) {
#ifdef USE_API
  esphome::api::APIConnection *conn = nullptr;
  if (va != nullptr) {
    conn = va->get_api_connection();
    stop_va_microphone(va);
    va->request_stop();
    va->reset_conversation_id();
    (va->*bridge_get(VA_SetState_Tag{}))(esphome::voice_assistant::State::IDLE,
                                         esphome::voice_assistant::State::IDLE);
  }
  if (conn != nullptr) {
    esphome::api::VoiceAssistantRequest msg;
    msg.start = false;
    bool sent = conn->send_message(msg);
    (void)sent;
  }
#else
  if (va != nullptr) {
    stop_va_microphone(va);
    va->request_stop();
    va->reset_conversation_id();
    (va->*bridge_get(VA_SetState_Tag{}))(esphome::voice_assistant::State::IDLE,
                                         esphome::voice_assistant::State::IDLE);
  }
#endif
}

void on_api_client_authenticated(esphome::voice_assistant::VoiceAssistant *va,
                                 std::string_view client_info,
                                 std::string_view client_address) {
#ifdef USE_API
  if (va == nullptr) return;
  if (client_info.find("Home Assistant") != std::string_view::npos) {
    if (auto *old_conn = va->get_api_connection(); old_conn != nullptr) {
      ESP_LOGD("va_api", "Releasing stale VoiceAssistant API client for new Home Assistant connection (%.*s)",
               static_cast<int>(client_address.size()), client_address.empty() ? "" : client_address.data());
      va->client_subscription(old_conn, false);
    }
  }
#else
  (void)va;
  (void)client_info;
  (void)client_address;
#endif
}

void clean_disconnect_api_before_hibernate(esphome::voice_assistant::VoiceAssistant *va) {
#ifdef USE_API
  if (va != nullptr) {
    if (auto *old_conn = va->get_api_connection(); old_conn != nullptr) {
      va->client_subscription(old_conn, false);
    }
  }
  if (esphome::api::global_api_server != nullptr) {
    ESP_LOGD("power", "Sending clean API DisconnectRequest to Home Assistant before Hibernate rail cut");
    esphome::api::global_api_server->on_shutdown();
  }
#else
  (void)va;
#endif
}
#endif  // USE_VOICE_ASSISTANT

#if defined(USE_VOICE_ASSISTANT) && defined(USE_MICRO_WAKE_WORD)
std::string primary_wake_word_name(esphome::micro_wake_word::MicroWakeWord *mww) {
  if (mww != nullptr) {
    for (auto *model : mww->get_wake_words()) {
      if (model->is_enabled()) return model->get_wake_word();
    }
  }
  return "None";
}

void cycle_primary_wake_word(esphome::voice_assistant::VoiceAssistant *va,
                             esphome::micro_wake_word::MicroWakeWord *mww) {
  if (va == nullptr || mww == nullptr) return;
  const auto models = mww->get_wake_words();
  const size_t n = models.size();
  if (n == 0) return;
  size_t primary = n, second = n;
  for (size_t i = 0; i < n; i++) {
    if (!models[i]->is_enabled()) continue;
    if (primary == n) {
      primary = i;
    } else if (second == n) {
      second = i;
    }
  }
  size_t next = (primary == n) ? 0 : (primary + 1) % n;
  if (next == second) {
    if (n <= 2) return;
    next = (next + 1) % n;
  }
  const bool has_second = (second != n && second != next);
  esphome::FixedVector<std::string> active;
  active.init(has_second ? 2U : 1U);
  active.push_back(models[next]->get_id());
  if (has_second) active.push_back(models[second]->get_id());
  va->on_set_configuration(active);
}
#endif

#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
uint8_t *get_mipi_dsi_buffer(esphome::mipi_dsi::MipiDsi *d) {
  return (d != nullptr) ? (d->*bridge_get(MipiDsiBufferTag{})) : nullptr;
}

void mark_mipi_dsi_dirty_rect(esphome::mipi_dsi::MipiDsi *d, int x, int y, int w, int h) {
  if (d != nullptr && w > 0 && h > 0) {
    (d->*bridge_get(MipiDsiMarkDirtyTag{}))(x, y, w, h);
  }
}
#endif

}  // namespace latter_core
