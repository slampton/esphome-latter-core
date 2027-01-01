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
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>

#include "latter_protocol.h"

namespace latter_rpc {

static constexpr size_t kMaxRpcPayloadBytes = static_cast<size_t>(latter_core::kLimitRpcMaxPayloadBytes);

static constexpr size_t kPinSessionKeyBytes = static_cast<size_t>(latter_core::kLimitPinSessionKeyBytes);
static constexpr size_t kMinPinDigits = static_cast<size_t>(latter_core::kLimitPinMinDigits);
static constexpr size_t kMaxPinDigits = static_cast<size_t>(latter_core::kLimitPinMaxDigits);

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
// Derive per-boot 256-bit HMAC PIN session key + 8-hex key_id via RFC 5869 HKDF-SHA256
// from ESPHome's 32-byte Noise API PSK and the device's boot_id string (zero secrets on hass.bus).
// Returns false and clears active key if psk is null/all-zeros or boot_id is empty/invalid.
bool derive_pin_session_key(const uint8_t psk[kPinSessionKeyBytes],
                            std::string_view boot_id) noexcept;
bool derive_pin_session_key_u32(const uint8_t psk[kPinSessionKeyBytes],
                                uint32_t boot_id) noexcept;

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

enum class RpcValueKind : uint8_t {
  STR = 0,
  INT = 1,
  BOOL = 2,
  RAW_JSON = 3,
};

struct RpcRawJson {
  std::string_view json{};
};

inline constexpr RpcRawJson rpc_raw_json(std::string_view raw) noexcept {
  return RpcRawJson{raw};
}

struct RpcValue {
  RpcValueKind kind = RpcValueKind::STR;
  std::string_view str_val{};
  int64_t int_val = 0;
  bool bool_val = false;

  constexpr RpcValue() noexcept = default;
  constexpr RpcValue(std::string_view sv) noexcept : kind(RpcValueKind::STR), str_val(sv) {}
  constexpr RpcValue(const char *s) noexcept
      : kind(RpcValueKind::STR), str_val(s != nullptr ? std::string_view(s) : std::string_view{}) {}
  RpcValue(const std::string &s) noexcept : kind(RpcValueKind::STR), str_val(s) {}

  template <typename T>
    requires std::same_as<std::remove_cvref_t<T>, bool>
  constexpr RpcValue(T b) noexcept : kind(RpcValueKind::BOOL), bool_val(b) {}

  template <typename T>
    requires (std::integral<std::remove_cvref_t<T>> &&
              !std::same_as<std::remove_cvref_t<T>, bool> &&
              !std::same_as<std::remove_cvref_t<T>, char>)
  constexpr RpcValue(T n) noexcept : kind(RpcValueKind::INT), int_val(static_cast<int64_t>(n)) {}

  constexpr RpcValue(RpcRawJson raw) noexcept : kind(RpcValueKind::RAW_JSON), str_val(raw.json) {}
};

struct RpcField {
  const char *key = nullptr;
  RpcValue value{};
  bool include = true;

  constexpr RpcField(const char *k, RpcValue v, bool inc = true) noexcept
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

void emit(
    std::string_view service,
    std::initializer_list<RpcField> fields = {});

}  // namespace latter_rpc
