#if __has_include("latter_rpc.h")
#include "latter_rpc.h"
#include "latter_json.h"
#include "hal_manifest.h"
#else
#include "../../include/latter_rpc.h"
#include "../../include/latter_json.h"
#include "../../include/hal_manifest.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif
#ifdef USE_ESP32
#include <esp_random.h>
#if __has_include("esphome/core/hal.h")
#include "esphome/core/hal.h"
#endif
#endif

#include <cstdio>
#include <cstring>
#include <utility>

namespace latter_rpc {

// ------------------------------------------------------------------------------
// Compiler-Barrier Volatile RAM Zeroization
// ------------------------------------------------------------------------------
void secure_zero_bytes(void *ptr, size_t len) noexcept {
  if (ptr == nullptr || len == 0U) return;
  volatile unsigned char *vp = static_cast<volatile unsigned char *>(ptr);
  for (size_t i = 0; i < len; ++i) {
    vp[i] = 0U;
  }
}

void secure_zero_string(std::string &s) noexcept {
  if (!s.empty()) {
    volatile char *vp = s.data();
    const size_t n = s.size();
    for (size_t i = 0; i < n; ++i) {
      vp[i] = '\0';
    }
    s.clear();
  }
}

// ------------------------------------------------------------------------------
// Pure C++20 SHA-256 & HMAC-SHA256 (FIPS 180-4 / RFC 2104, Zero External Deps)
// ------------------------------------------------------------------------------
namespace detail {

namespace {

inline constexpr uint32_t rotr32(uint32_t x, unsigned n) noexcept {
  return (x >> n) | (x << (32U - n));
}

struct Sha256Ctx {
  uint32_t state[8]{
      0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
      0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
  };
  uint64_t bit_len = 0ULL;
  uint8_t buf[64]{};
  size_t buf_len = 0U;

  void transform_block(const uint8_t block[64]) noexcept {
    static constexpr uint32_t kK[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
    };
    uint32_t w[64];
    for (size_t i = 0; i < 16U; ++i) {
      w[i] = (static_cast<uint32_t>(block[i * 4U]) << 24U) |
             (static_cast<uint32_t>(block[i * 4U + 1U]) << 16U) |
             (static_cast<uint32_t>(block[i * 4U + 2U]) << 8U) |
             static_cast<uint32_t>(block[i * 4U + 3U]);
    }
    for (size_t i = 16U; i < 64U; ++i) {
      const uint32_t s0 = rotr32(w[i - 15U], 7U) ^ rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
      const uint32_t s1 = rotr32(w[i - 2U], 17U) ^ rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
      w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (size_t i = 0; i < 64U; ++i) {
      const uint32_t s1 = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = h + s1 + ch + kK[i] + w[i];
      const uint32_t s0 = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = s0 + maj;
      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
    secure_zero_bytes(w, sizeof(w));
  }

  void update(const uint8_t *data, size_t len) noexcept {
    if (data == nullptr || len == 0U) return;
    bit_len += static_cast<uint64_t>(len) * 8ULL;
    size_t pos = 0U;
    if (buf_len > 0U) {
      const size_t take = (len < (64U - buf_len)) ? len : (64U - buf_len);
      std::memcpy(buf + buf_len, data, take);
      buf_len += take;
      pos += take;
      if (buf_len == 64U) {
        transform_block(buf);
        buf_len = 0U;
      }
    }
    while (pos + 64U <= len) {
      transform_block(data + pos);
      pos += 64U;
    }
    if (pos < len) {
      buf_len = len - pos;
      std::memcpy(buf, data + pos, buf_len);
    }
  }

  void update_sv(std::string_view sv) noexcept {
    update(reinterpret_cast<const uint8_t *>(sv.data()), sv.size());
  }

  void finish(uint8_t out[32]) noexcept {
    buf[buf_len++] = 0x80U;
    if (buf_len > 56U) {
      while (buf_len < 64U) buf[buf_len++] = 0U;
      transform_block(buf);
      buf_len = 0U;
    }
    while (buf_len < 56U) buf[buf_len++] = 0U;
    for (int i = 0; i < 8; ++i) {
      buf[56 + i] = static_cast<uint8_t>((bit_len >> (56 - i * 8)) & 0xFFU);
    }
    transform_block(buf);
    for (size_t i = 0; i < 8U; ++i) {
      out[i * 4U] = static_cast<uint8_t>((state[i] >> 24U) & 0xFFU);
      out[i * 4U + 1U] = static_cast<uint8_t>((state[i] >> 16U) & 0xFFU);
      out[i * 4U + 2U] = static_cast<uint8_t>((state[i] >> 8U) & 0xFFU);
      out[i * 4U + 3U] = static_cast<uint8_t>(state[i] & 0xFFU);
    }
    secure_zero_bytes(buf, sizeof(buf));
    secure_zero_bytes(state, sizeof(state));
  }
};

void hmac_sha256_parts(
    const uint8_t *key, size_t key_len,
    std::initializer_list<std::string_view> msg_parts,
    uint8_t out[32]) noexcept {
  uint8_t k_block[64]{};
  if (key_len > 64U) {
    Sha256Ctx kh;
    kh.update(key, key_len);
    kh.finish(k_block);
  } else if (key != nullptr && key_len > 0U) {
    std::memcpy(k_block, key, key_len);
  }

  uint8_t ipad[64];
  uint8_t opad[64];
  for (size_t i = 0; i < 64U; ++i) {
    ipad[i] = static_cast<uint8_t>(k_block[i] ^ 0x36U);
    opad[i] = static_cast<uint8_t>(k_block[i] ^ 0x5cU);
  }

  uint8_t inner_digest[32];
  {
    Sha256Ctx inner;
    inner.update(ipad, sizeof(ipad));
    for (std::string_view part : msg_parts) {
      inner.update_sv(part);
    }
    inner.finish(inner_digest);
  }
  {
    Sha256Ctx outer;
    outer.update(opad, sizeof(opad));
    outer.update(inner_digest, sizeof(inner_digest));
    outer.finish(out);
  }

  secure_zero_bytes(k_block, sizeof(k_block));
  secure_zero_bytes(ipad, sizeof(ipad));
  secure_zero_bytes(opad, sizeof(opad));
  secure_zero_bytes(inner_digest, sizeof(inner_digest));
}

inline std::string_view trim_ascii_ws(std::string_view sv) noexcept {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}

inline int hex_nibble(char ch) noexcept {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
  if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
  return -1;
}

inline void bytes_to_lower_hex(const uint8_t *src, size_t n, char *dst) noexcept {
  static constexpr char kHex[] = "0123456789abcdef";
  for (size_t i = 0; i < n; ++i) {
    dst[i * 2U] = kHex[(src[i] >> 4U) & 0x0FU];
    dst[i * 2U + 1U] = kHex[src[i] & 0x0FU];
  }
}

inline bool has_pin_binding_forbidden_char(std::string_view sv) noexcept {
  for (unsigned char ch : sv) {
    if (ch == '|' || ch < 0x20U || ch == 0x7FU) return true;
  }
  return false;
}

}  // namespace

PinSessionState &pin_session_state() noexcept {
  static PinSessionState st;
  return st;
}

}  // namespace detail

void clear_pin_session_key() noexcept {
  auto &st = detail::pin_session_state();
  secure_zero_bytes(st.key_id, sizeof(st.key_id));
  secure_zero_bytes(st.key_bytes, sizeof(st.key_bytes));
  st.nonce = 0U;
  st.active = false;
}

bool has_pin_session_key() noexcept {
  return detail::pin_session_state().active;
}

bool derive_pin_session_key(const uint8_t psk[kPinSessionKeyBytes],
                            std::string_view boot_id) noexcept {
  if (psk == nullptr) {
    clear_pin_session_key();
    return false;
  }
  uint8_t acc = 0U;
  for (size_t i = 0U; i < kPinSessionKeyBytes; ++i) {
    acc |= psk[i];
  }
  if (acc == 0U) {
    clear_pin_session_key();
    return false;
  }
  const std::string_view bid = detail::trim_ascii_ws(boot_id);
  if (bid.empty() || bid.size() > 32U || detail::has_pin_binding_forbidden_char(bid)) {
    clear_pin_session_key();
    return false;
  }

  // RFC 5869 HKDF-SHA256:
  //   salt = "latter:pin-session:v1|" + boot_id
  //   PRK  = HMAC-SHA256(key=salt, msg=psk)
  //   key  = HMAC-SHA256(key=PRK,  msg="key\x01")
  //   kid  = hex(HMAC-SHA256(key=PRK, msg="kid\x01")[0..3])
  char salt_buf[64]{};
  static constexpr std::string_view kSaltPrefix = "latter:pin-session:v1|";
  const size_t salt_len = kSaltPrefix.size() + bid.size();
  if (salt_len > sizeof(salt_buf)) {
    clear_pin_session_key();
    return false;
  }
  std::memcpy(salt_buf, kSaltPrefix.data(), kSaltPrefix.size());
  std::memcpy(salt_buf + kSaltPrefix.size(), bid.data(), bid.size());

  uint8_t prk[32]{};
  const std::string_view psk_sv(reinterpret_cast<const char *>(psk), kPinSessionKeyBytes);
  detail::hmac_sha256_parts(
      reinterpret_cast<const uint8_t *>(salt_buf), salt_len, {psk_sv}, prk);

  uint8_t derived_key[32]{};
  static constexpr char kKeyInfo[4] = {'k', 'e', 'y', '\x01'};
  detail::hmac_sha256_parts(prk, sizeof(prk), {std::string_view(kKeyInfo, sizeof(kKeyInfo))}, derived_key);

  uint8_t derived_kid[32]{};
  static constexpr char kKidInfo[4] = {'k', 'i', 'd', '\x01'};
  detail::hmac_sha256_parts(prk, sizeof(prk), {std::string_view(kKidInfo, sizeof(kKidInfo))}, derived_kid);

  char norm_kid[9]{};
  detail::bytes_to_lower_hex(derived_kid, 4U, norm_kid);
  norm_kid[8] = '\0';

  auto &st = detail::pin_session_state();
  const bool same_key =
      st.active &&
      std::memcmp(st.key_id, norm_kid, 8U) == 0 &&
      std::memcmp(st.key_bytes, derived_key, kPinSessionKeyBytes) == 0;
  if (!same_key) {
    std::memcpy(st.key_id, norm_kid, sizeof(norm_kid));
    std::memcpy(st.key_bytes, derived_key, sizeof(derived_key));
    st.nonce = 0U;
    st.active = true;
  }

  secure_zero_bytes(salt_buf, sizeof(salt_buf));
  secure_zero_bytes(prk, sizeof(prk));
  secure_zero_bytes(derived_key, sizeof(derived_key));
  secure_zero_bytes(derived_kid, sizeof(derived_kid));
  return true;
}

bool derive_pin_session_key_u32(const uint8_t psk[kPinSessionKeyBytes],
                                uint32_t boot_id) noexcept {
  if (boot_id == 0U) {
    clear_pin_session_key();
    return false;
  }
  char buf[16]{};
  const int n = std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(boot_id));
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(buf)) {
    clear_pin_session_key();
    return false;
  }
  return derive_pin_session_key(psk, std::string_view(buf, static_cast<size_t>(n)));
}

std::string wrap_pin_code(
    std::string_view entity_id,
    std::string_view action,
    std::string_view plain_code) {
  auto &st = detail::pin_session_state();
  if (!st.active) return {};

  const std::string_view code = detail::trim_ascii_ws(plain_code);
  if (code.size() < kMinPinDigits || code.size() > kMaxPinDigits) return {};
  for (char ch : code) {
    if (ch < '0' || ch > '9') return {};
  }

  const std::string_view ent_sv = detail::trim_ascii_ws(entity_id);
  const std::string_view act_sv = detail::trim_ascii_ws(action);
  if (detail::has_pin_binding_forbidden_char(ent_sv) ||
      detail::has_pin_binding_forbidden_char(act_sv)) {
    return {};
  }

  const uint32_t next_nonce = st.nonce + 1U;
  if (next_nonce == 0U) {
    clear_pin_session_key();
    return {};
  }
  st.nonce = next_nonce;

  char nonce_hex[9]{};
  std::snprintf(nonce_hex, sizeof(nonce_hex), "%08x", static_cast<unsigned>(next_nonce));
  const std::string_view kid_sv(st.key_id, 8U);
  const std::string_view nonce_sv(nonce_hex, 8U);

  uint8_t keystream[32]{};
  detail::hmac_sha256_parts(st.key_bytes, kPinSessionKeyBytes, {"stream|", kid_sv, "|", nonce_sv}, keystream);

  uint8_t ct_bytes[kMaxPinDigits]{};
  for (size_t i = 0; i < code.size(); ++i) {
    ct_bytes[i] = static_cast<uint8_t>(static_cast<uint8_t>(code[i]) ^ keystream[i]);
  }
  char ct_hex[kMaxPinDigits * 2U + 1U]{};
  detail::bytes_to_lower_hex(ct_bytes, code.size(), ct_hex);
  const std::string_view ct_hex_sv(ct_hex, code.size() * 2U);

  uint8_t full_mac[32]{};
  detail::hmac_sha256_parts(
      st.key_bytes,
      kPinSessionKeyBytes,
      {"latter-pin-v1|", kid_sv, "|", nonce_sv, "|", ent_sv, "|", act_sv, "|", ct_hex_sv},
      full_mac);

  char mac_hex32[33]{};
  detail::bytes_to_lower_hex(full_mac, 16U, mac_hex32);

  std::string out;
  out.reserve(3U + 8U + 1U + 8U + 1U + ct_hex_sv.size() + 1U + 32U);
  out += "v1:";
  out.append(kid_sv);
  out.push_back(':');
  out.append(nonce_sv);
  out.push_back(':');
  out.append(ct_hex_sv);
  out.push_back(':');
  out.append(mac_hex32, 32U);

  secure_zero_bytes(keystream, sizeof(keystream));
  secure_zero_bytes(ct_bytes, sizeof(ct_bytes));
  secure_zero_bytes(full_mac, sizeof(full_mac));
  return out;
}

RpcQueueState &rpc_state() {
  static RpcQueueState st;
  if (st.boot_id == 0U) {
    const uint32_t bid = latter_core::device_boot_id();
    st.boot_id = (bid != 0U) ? bid : 1U;
  }
  return st;
}

int issue_req_id(SlotChannel ch) {
  auto &slot = rpc_state().latest_req_id[static_cast<size_t>(ch)];
  slot = (slot >= 1000000) ? 1 : (slot + 1);
  return slot;
}

bool accept_req_id(SlotChannel ch, int req_id) {
  if (req_id <= 0) return true;
  const int latest = rpc_state().latest_req_id[static_cast<size_t>(ch)];
  return req_id >= latest;
}

SlotChannel classify_browse_mode(std::string_view mode) {
  if (mode == "areas") return SlotChannel::AREA_LIST;
  if (mode == "calendar_agenda") return SlotChannel::CALENDAR;
  if (mode == "entities" || mode == "home" || mode.starts_with("area_")) return SlotChannel::AREA_ENTITIES;
  return SlotChannel::MUSIC;
}

void append_json_escaped(std::string &out, std::string_view sv) {
  out.push_back('"');
  latter_core::append_json_escaped(out, sv);
  out.push_back('"');
}

std::string build_rpc_json(
    std::string_view service,
    std::initializer_list<RpcField> fields) {
  std::string out;
  out.reserve(160);
  latter_core::JsonWriter w(out);
  w.begin_object();
  w.kv_str("s", service);
  w.key("d");
  w.begin_object();
  for (const auto &kv : fields) {
    if (!kv.include || kv.key == nullptr) continue;
    switch (kv.value.kind) {
      case RpcValueKind::STR:
        w.kv_str(kv.key, kv.value.str_val);
        break;
      case RpcValueKind::INT:
        w.kv_int(kv.key, kv.value.int_val);
        break;
      case RpcValueKind::BOOL:
        w.kv_bool(kv.key, kv.value.bool_val);
        break;
      case RpcValueKind::RAW_JSON: {
        std::string_view raw = kv.value.str_val;
        while (!raw.empty() &&
               (raw.front() == ' ' || raw.front() == '\t' || raw.front() == '\r' || raw.front() == '\n')) {
          raw.remove_prefix(1);
        }
        while (!raw.empty() &&
               (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r' || raw.back() == '\n')) {
          raw.remove_suffix(1);
        }
        w.kv_raw(kv.key, raw.empty() ? std::string_view("{}") : raw);
        break;
      }
    }
  }
  w.end_object();
  w.end_object();
  return out;
}

void emit(
    std::string_view service,
    std::initializer_list<RpcField> fields) {
  RpcQueueState &st = rpc_state();
  std::string body = build_rpc_json(service, fields);
  if (body.size() > kMaxRpcPayloadBytes) {
#ifdef ESP_LOGW
    ESP_LOGW("latter_rpc", "Dropping oversized RPC payload (%u B exceeds %u B cap)",
             static_cast<unsigned>(body.size()), static_cast<unsigned>(kMaxRpcPayloadBytes));
#endif
    secure_zero_string(body);
    return;
  }
  const uint32_t seq = st.next_seq;
  st.next_seq = seq + 1U;
  if (st.next_seq == 0U) st.next_seq = 1U;

  char hdr[28];
  const int hlen = std::snprintf(
      hdr, sizeof(hdr), "%08x:%u|",
      static_cast<unsigned>(st.boot_id),
      static_cast<unsigned>(seq));
  std::string frame;
  frame.reserve(static_cast<size_t>(hlen > 0 ? hlen : 0) + body.size());
  if (hlen > 0) frame.append(hdr, static_cast<size_t>(hlen));
  frame.append(body);
  secure_zero_string(body);

  if (st.sink_fn != nullptr) {
    st.sink_fn(st.sink_ctx, frame);
  }
  secure_zero_string(frame);
}

}  // namespace latter_rpc
