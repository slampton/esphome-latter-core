#pragma once

// ==============================================================================
// Latter Core: Zero-Privilege Native Event RPC Transport & PIN Wrap Crypto
// (include/latter_rpc.h)
// Encodes Device -> Home Assistant RPC calls onto the native `esphome.latter_rpc`
// event (`<boot_hex>:<seq>|<json>`, atomic single-packet protobuf frame, zero
// entities, zero SQLite recorder writes, and v1:<key_id>:<nonce_hex8>:<ct_hex>:<mac_hex32>
// HMAC-SHA256 PIN session wrap).
// ==============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>

#include "latter_protocol.h"

namespace latter_rpc {

static constexpr size_t kMaxRpcPayloadBytes = 16384;

static constexpr size_t kPinSessionKeyBytes = 32;
static constexpr size_t kMinPinDigits = 4;
static constexpr size_t kMaxPinDigits = 12;

// ------------------------------------------------------------------------------
// Compiler-Barrier Volatile RAM Zeroization
// ------------------------------------------------------------------------------
void secure_zero_bytes(void *ptr, size_t len) noexcept;
void secure_zero_string(std::string &s) noexcept;

// ------------------------------------------------------------------------------
// Pure C++20 SHA-256 & HMAC-SHA256 (FIPS 180-4 / RFC 2104, Zero External Deps)
// ------------------------------------------------------------------------------
namespace detail {

struct PinSessionState {
  char key_id[9]{};
  uint8_t key_bytes[kPinSessionKeyBytes]{};
  uint32_t nonce = 0U;
  bool active = false;
};

PinSessionState &pin_session_state() noexcept;

}  // namespace detail

void clear_pin_session_key() noexcept;
bool has_pin_session_key() noexcept;
bool set_pin_session_key(std::string_view key_id, std::string_view hex_key) noexcept;

// Wrap a 4..12 digit PIN into `v1:<key_id>:<nonce_hex8>:<ct_hex>:<mac_hex32>` bound to `(entity_id, action)`.
// Returns an empty string if no session key is provisioned, `entity_id`/`action` contain delimiters/control chars,
// or `plain_code` is outside 4..12 ASCII digits.
std::string wrap_pin_code(
    std::string_view entity_id,
    std::string_view action,
    std::string_view plain_code);

// ------------------------------------------------------------------------------
// Atomic Single-Packet RPC Event Transport
// ------------------------------------------------------------------------------
using PublishSinkFn = void (*)(void *ctx, const std::string &frame);

struct RpcQueueState {
  uint32_t boot_id = 0;
  uint32_t next_seq = 1;
  void *sink_ctx = nullptr;
  PublishSinkFn sink_fn = nullptr;
  std::array<int, static_cast<size_t>(SlotChannel::COUNT)> latest_req_id{{0, 0, 0, 0}};
};

RpcQueueState &rpc_state();
int issue_req_id(SlotChannel ch);
bool accept_req_id(SlotChannel ch, int req_id);
SlotChannel classify_browse_mode(std::string_view mode);
void append_json_escaped(std::string &out, std::string_view sv);

struct RpcField {
  const char *key = nullptr;
  std::string_view value{};
  bool include = true;

  constexpr RpcField(const char *k, std::string_view v, bool inc = true) noexcept
      : key(k), value(v), include(inc) {}
};

std::string build_rpc_json(
    std::string_view service,
    std::initializer_list<RpcField> fields);

inline void bind_sink(void *ctx, PublishSinkFn fn) noexcept {
  RpcQueueState &st = rpc_state();
  st.sink_ctx = ctx;
  st.sink_fn = fn;
}

template <typename SensorT>
  requires(!std::is_pointer_v<SensorT>)
inline void bind_sensor_sink(SensorT *sensor) {
  if (sensor == nullptr) return;
  bind_sink(
      static_cast<void *>(sensor),
      [](void *ctx, const std::string &frame) {
        static_cast<SensorT *>(ctx)->publish_state(frame);
      });
}

template <typename SensorT>
inline void bind_sensor_sink(SensorT *const *sensor_ptr) {
  if (sensor_ptr != nullptr) bind_sensor_sink(*sensor_ptr);
}

void emit(
    std::nullptr_t,
    std::string_view service,
    std::initializer_list<RpcField> fields = {});

template <typename SensorT>
  requires(!std::is_pointer_v<SensorT>)
inline void emit(
    SensorT *sensor,
    std::string_view service,
    std::initializer_list<RpcField> fields = {}) {
  bind_sensor_sink(sensor);
  emit(nullptr, service, fields);
}

template <typename SensorT>
inline void emit(
    SensorT *const *sensor_ptr,
    std::string_view service,
    std::initializer_list<RpcField> fields = {}) {
  if (sensor_ptr != nullptr) emit(*sensor_ptr, service, fields);
}

}  // namespace latter_rpc
