// ==============================================================================
// Latter Core: Pure C++20 Intercom Audio Codec, RFC 6455 Framing, Resampler & AEC
// (components/latter_core/intercom_audio.cpp)
// ==============================================================================

#if __has_include("hal_intercom_audio.h")
#include "hal_intercom_audio.h"
#else
#include "../../include/hal_intercom_audio.h"
#endif

#if __has_include("latter_traits.h")
#include "latter_traits.h"
#else
#include "../../include/latter_traits.h"
#endif

#if __has_include("latter_prof.h")
#include "latter_prof.h"
#else
#include "../../include/latter_prof.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && LATTER_HAS_AEC && \
    __has_include(<esp_aec.h>) && __has_include(<esp_heap_caps.h>)
#define LATTER_INTERCOM_ESP_SR_AEC 1
#include <esp_aec.h>
#include <esp_heap_caps.h>
#if __has_include(<esp_ns.h>)
#include <esp_ns.h>
#define LATTER_INTERCOM_ESP_SR_NS 1
#else
#define LATTER_INTERCOM_ESP_SR_NS 0
#endif
#else
#define LATTER_INTERCOM_ESP_SR_AEC 0
#define LATTER_INTERCOM_ESP_SR_NS 0
#endif

namespace latter_core {

namespace {

inline void write_u16_le(uint8_t *p, uint16_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

inline void write_u32_le(uint8_t *p, uint32_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
  p[2] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
  p[3] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

inline uint16_t read_u16_le(const uint8_t *p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8U);
}

inline uint32_t read_u32_le(const uint8_t *p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8U) |
         (static_cast<uint32_t>(p[2]) << 16U) |
         (static_cast<uint32_t>(p[3]) << 24U);
}

inline uint32_t sha1_rol(uint32_t v, unsigned bits) noexcept {
  return (v << bits) | (v >> (32U - bits));
}

// Compact pure-C++20 SHA-1 for RFC 6455 Sec-WebSocket-Accept (zero mbedTLS SHA-1 dependency).
void sha1_compute(const uint8_t *data, size_t len, uint8_t digest[20]) noexcept {
  uint32_t h0 = 0x67452301U;
  uint32_t h1 = 0xEFCDAB89U;
  uint32_t h2 = 0x98BADCFEU;
  uint32_t h3 = 0x10325476U;
  uint32_t h4 = 0xC3D2E1F0U;

  const uint64_t bit_len = static_cast<uint64_t>(len) * 8ULL;
  const size_t total_len = ((len + 9U + 63U) / 64U) * 64U;

  uint8_t block[64];
  uint32_t w[80];
  for (size_t off = 0U; off < total_len; off += 64U) {
    std::memset(block, 0, sizeof(block));
    if (off < len) {
      const size_t cp = std::min<size_t>(64U, len - off);
      std::memcpy(block, data + off, cp);
    }
    if (len >= off && len < off + 64U) {
      block[len - off] = 0x80U;
    }
    if (off + 64U == total_len) {
      for (int i = 0; i < 8; ++i) {
        block[56 + i] = static_cast<uint8_t>((bit_len >> (56 - i * 8)) & 0xFFU);
      }
    }
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<uint32_t>(block[i * 4]) << 24U) |
             (static_cast<uint32_t>(block[i * 4 + 1]) << 16U) |
             (static_cast<uint32_t>(block[i * 4 + 2]) << 8U) |
             static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
      w[i] = sha1_rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1U);
    }
    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
    for (int i = 0; i < 80; ++i) {
      uint32_t f = 0U;
      uint32_t k = 0U;
      if (i < 20) {
        f = (b & c) | ((~b) & d);
        k = 0x5A827999U;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1U;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDCU;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6U;
      }
      const uint32_t tmp = sha1_rol(a, 5U) + f + e + k + w[i];
      e = d;
      d = c;
      c = sha1_rol(b, 30U);
      b = a;
      a = tmp;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
  }
  const uint32_t hs[5] = {h0, h1, h2, h3, h4};
  for (int i = 0; i < 5; ++i) {
    digest[i * 4] = static_cast<uint8_t>((hs[i] >> 24U) & 0xFFU);
    digest[i * 4 + 1] = static_cast<uint8_t>((hs[i] >> 16U) & 0xFFU);
    digest[i * 4 + 2] = static_cast<uint8_t>((hs[i] >> 8U) & 0xFFU);
    digest[i * 4 + 3] = static_cast<uint8_t>(hs[i] & 0xFFU);
  }
}

std::string base64_encode(const uint8_t *data, size_t len) {
  static constexpr char kTbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((len + 2U) / 3U) * 4U);
  for (size_t i = 0U; i < len; i += 3U) {
    const uint32_t b0 = data[i];
    const uint32_t b1 = (i + 1U < len) ? data[i + 1U] : 0U;
    const uint32_t b2 = (i + 2U < len) ? data[i + 2U] : 0U;
    const uint32_t tri = (b0 << 16U) | (b1 << 8U) | b2;
    out.push_back(kTbl[(tri >> 18U) & 0x3FU]);
    out.push_back(kTbl[(tri >> 12U) & 0x3FU]);
    out.push_back((i + 1U < len) ? kTbl[(tri >> 6U) & 0x3FU] : '=');
    out.push_back((i + 2U < len) ? kTbl[tri & 0x3FU] : '=');
  }
  return out;
}

bool ascii_istarts_with(std::string_view hay, std::string_view prefix) noexcept {
  if (hay.size() < prefix.size()) return false;
  for (size_t i = 0U; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(hay[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
  }
  return true;
}

inline int16_t clamp_i16(int32_t v) noexcept {
  if (v > 32767) return 32767;
  if (v < -32768) return -32768;
  return static_cast<int16_t>(v);
}

// 4-point Catmull-Rom interpolation at t = 1/3 (k=1) and t = 2/3 (k=2) in integer arithmetic.
// Avoids floating point in audio inner loops while staying smooth up to 7.5 kHz.
inline int16_t catmull_third(int32_t p0, int32_t p1, int32_t p2, int32_t p3) noexcept {
  // t = 1/3: weights = [-4/54, 42/54, 18/54, -2/54] -> [-2, 21, 9, -1] / 27
  const int32_t num = (-2 * p0 + 21 * p1 + 9 * p2 - p3);
  return clamp_i16((num >= 0 ? (num + 13) : (num - 13)) / 27);
}

inline int16_t catmull_two_thirds(int32_t p0, int32_t p1, int32_t p2, int32_t p3) noexcept {
  // t = 2/3: symmetric weights = [-1, 9, 21, -2] / 27
  const int32_t num = (-p0 + 9 * p1 + 21 * p2 - 2 * p3);
  return clamp_i16((num >= 0 ? (num + 13) : (num - 13)) / 27);
}

}  // namespace

size_t pack_intercom_audio_frame(uint8_t *dst,
                                 size_t dst_cap,
                                 const int16_t *pcm,
                                 size_t sample_count,
                                 uint16_t seq,
                                 uint32_t ts_ms,
                                 uint8_t flags) noexcept {
  const size_t pcm_bytes = sample_count * sizeof(int16_t);
  const size_t total = kIntercomFrameHeaderBytes + pcm_bytes;
  if (dst == nullptr || (pcm == nullptr && pcm_bytes > 0U) || dst_cap < total) {
    return 0U;
  }
  dst[0] = kIntercomAudioMagic;
  dst[1] = static_cast<uint8_t>(((kIntercomAudioVersion & 0x0FU) << 4U) | (flags & 0x0FU));
  write_u16_le(dst + 2U, seq);
  write_u32_le(dst + 4U, ts_ms);
  if (pcm_bytes > 0U) {
    std::memcpy(dst + kIntercomFrameHeaderBytes, pcm, pcm_bytes);
  }
  return total;
}

bool unpack_intercom_audio_frame(const uint8_t *src,
                                 size_t src_len,
                                 uint8_t &out_flags,
                                 uint16_t &out_seq,
                                 uint32_t &out_ts_ms,
                                 const uint8_t *&out_pcm_bytes,
                                 size_t &out_sample_count) noexcept {
  if (src == nullptr || src_len <= kIntercomFrameHeaderBytes) return false;
  if (src[0] != kIntercomAudioMagic) return false;
  if (((src[1] >> 4U) & 0x0FU) != kIntercomAudioVersion) return false;
  const size_t pcm_bytes = src_len - kIntercomFrameHeaderBytes;
  if ((pcm_bytes & 1U) != 0U) return false;
  out_flags = static_cast<uint8_t>(src[1] & 0x0FU);
  out_seq = read_u16_le(src + 2U);
  out_ts_ms = read_u32_le(src + 4U);
  out_pcm_bytes = src + kIntercomFrameHeaderBytes;
  out_sample_count = pcm_bytes / sizeof(int16_t);
  return true;
}

ParsedWsUrl parse_ws_url(std::string_view url) {
  ParsedWsUrl out{};
  std::string_view rest;
  if (ascii_istarts_with(url, "wss://")) {
    out.use_tls = true;
    out.port = 443U;
    rest = url.substr(6U);
  } else if (ascii_istarts_with(url, "ws://")) {
    out.use_tls = false;
    out.port = 80U;
    rest = url.substr(5U);
  } else if (ascii_istarts_with(url, "https://")) {
    out.use_tls = true;
    out.port = 443U;
    rest = url.substr(8U);
  } else if (ascii_istarts_with(url, "http://")) {
    out.use_tls = false;
    out.port = 80U;
    rest = url.substr(7U);
  } else {
    return out;
  }

  const size_t slash = rest.find('/');
  const std::string_view authority = (slash == std::string_view::npos) ? rest : rest.substr(0U, slash);
  out.path = (slash == std::string_view::npos) ? "/" : std::string(rest.substr(slash));
  if (authority.empty()) return out;

  if (authority.front() == '[') {
    const size_t rb = authority.find(']');
    if (rb == std::string_view::npos || rb <= 1U) return out;
    out.host = std::string(authority.substr(1U, rb - 1U));
    if (rb + 1U < authority.size()) {
      if (authority[rb + 1U] != ':') return out;
      const std::string_view psv = authority.substr(rb + 2U);
      uint32_t port_acc = 0U;
      if (psv.empty()) return out;
      for (char ch : psv) {
        if (ch < '0' || ch > '9') return out;
        port_acc = port_acc * 10U + static_cast<uint32_t>(ch - '0');
        if (port_acc > 65535U) return out;
      }
      if (port_acc == 0U) return out;
      out.port = static_cast<uint16_t>(port_acc);
    }
  } else {
    const size_t colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
      out.host = std::string(authority.substr(0U, colon));
      const std::string_view psv = authority.substr(colon + 1U);
      uint32_t port_acc = 0U;
      if (psv.empty()) return out;
      for (char ch : psv) {
        if (ch < '0' || ch > '9') return out;
        port_acc = port_acc * 10U + static_cast<uint32_t>(ch - '0');
        if (port_acc > 65535U) return out;
      }
      if (port_acc == 0U) return out;
      out.port = static_cast<uint16_t>(port_acc);
    } else {
      out.host = std::string(authority);
    }
  }
  auto has_ctrl_or_space = [](std::string_view sv) noexcept -> bool {
    for (unsigned char ch : sv) {
      if (ch <= 0x20U || ch >= 0x7FU) return true;
    }
    return false;
  };
  out.valid = !out.host.empty() && !out.path.empty() &&
              !has_ctrl_or_space(out.host) && !has_ctrl_or_space(out.path);
  return out;
}

std::string ws_encode_client_key(const uint8_t nonce16[16]) {
  return base64_encode(nonce16, 16U);
}

std::string ws_compute_accept_key(std::string_view client_key_b64) {
  static constexpr std::string_view kWsGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  std::string combined;
  combined.reserve(client_key_b64.size() + kWsGuid.size());
  combined.append(client_key_b64);
  combined.append(kWsGuid);
  uint8_t digest[20]{};
  sha1_compute(reinterpret_cast<const uint8_t *>(combined.data()), combined.size(), digest);
  return base64_encode(digest, sizeof(digest));
}

std::string ws_build_upgrade_request(const ParsedWsUrl &url, std::string_view client_key_b64) {
  std::string req;
  req.reserve(256U + url.path.size() + url.host.size());
  req += "GET ";
  req += url.path;
  req += " HTTP/1.1\r\nHost: ";
  const bool ipv6 = (url.host.find(':') != std::string::npos);
  if (ipv6) req.push_back('[');
  req += url.host;
  if (ipv6) req.push_back(']');
  const uint16_t def_port = url.use_tls ? 443U : 80U;
  if (url.port != def_port) {
    req.push_back(':');
    req += std::to_string(url.port);
  }
  req += "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ";
  req.append(client_key_b64);
  req += "\r\nSec-WebSocket-Version: 13\r\n\r\n";
  return req;
}

int ws_extract_http_status_code(std::string_view response_headers) noexcept {
  if (response_headers.size() < 12U) return 0;
  const size_t first_eol = response_headers.find("\r\n");
  const std::string_view status_line =
      (first_eol == std::string_view::npos) ? response_headers : response_headers.substr(0U, first_eol);
  if (!ascii_istarts_with(status_line, "HTTP/")) return 0;
  const size_t sp = status_line.find(' ');
  if (sp == std::string_view::npos) return 0;
  size_t pos = sp;
  while (pos < status_line.size() && status_line[pos] == ' ') ++pos;
  if (pos + 3U > status_line.size()) return 0;
  int code = 0;
  for (size_t i = 0U; i < 3U; ++i) {
    const char ch = status_line[pos + i];
    if (ch < '0' || ch > '9') return 0;
    code = code * 10 + (ch - '0');
  }
  if (pos + 3U < status_line.size()) {
    const char next = status_line[pos + 3U];
    if (next >= '0' && next <= '9') return 0;
  }
  return code;
}

bool ws_validate_upgrade_response(std::string_view response_headers,
                                  std::string_view expected_accept) noexcept {
  if (response_headers.empty() || expected_accept.empty()) return false;
  if (ws_extract_http_status_code(response_headers) != 101) return false;
  const size_t first_eol = response_headers.find("\r\n");
  if (first_eol == std::string_view::npos) return false;

  size_t pos = first_eol + 2U;
  while (pos < response_headers.size()) {
    const size_t eol = response_headers.find("\r\n", pos);
    const std::string_view line =
        (eol == std::string_view::npos) ? response_headers.substr(pos)
                                        : response_headers.substr(pos, eol - pos);
    if (line.empty()) break;
    if (ascii_istarts_with(line, "sec-websocket-accept:")) {
      std::string_view val = line.substr(21U);
      while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) val.remove_prefix(1U);
      while (!val.empty() && (val.back() == ' ' || val.back() == '\t')) val.remove_suffix(1U);
      return val == expected_accept;
    }
    if (eol == std::string_view::npos) break;
    pos = eol + 2U;
  }
  return false;
}

size_t ws_encode_client_frame(uint8_t *dst,
                              size_t dst_cap,
                              WsOpcode opcode,
                              const uint8_t *payload,
                              size_t payload_len,
                              uint32_t mask_key) noexcept {
  if (dst == nullptr || (payload == nullptr && payload_len > 0U) || payload_len > 65535U) {
    return 0U;
  }
  const size_t hdr_len = (payload_len < 126U) ? 6U : 8U;
  if (dst_cap < hdr_len + payload_len) return 0U;

  dst[0] = static_cast<uint8_t>(0x80U | (static_cast<uint8_t>(opcode) & 0x0FU));
  size_t off = 2U;
  if (payload_len < 126U) {
    dst[1] = static_cast<uint8_t>(0x80U | payload_len);
  } else {
    dst[1] = static_cast<uint8_t>(0x80U | 126U);
    dst[2] = static_cast<uint8_t>((payload_len >> 8U) & 0xFFU);
    dst[3] = static_cast<uint8_t>(payload_len & 0xFFU);
    off = 4U;
  }
  const uint8_t mask[4] = {
      static_cast<uint8_t>(mask_key & 0xFFU),
      static_cast<uint8_t>((mask_key >> 8U) & 0xFFU),
      static_cast<uint8_t>((mask_key >> 16U) & 0xFFU),
      static_cast<uint8_t>((mask_key >> 24U) & 0xFFU),
  };
  std::memcpy(dst + off, mask, 4U);
  off += 4U;
  for (size_t i = 0U; i < payload_len; ++i) {
    dst[off + i] = static_cast<uint8_t>(payload[i] ^ mask[i & 3U]);
  }
  return off + payload_len;
}

bool WsFrameDecoder::feed(const uint8_t *data, size_t n) noexcept {
  if (data == nullptr || n == 0U) return true;
  if (len_ + n > kBufCap) {
    protocol_error_ = true;
    return false;
  }
  std::memcpy(buf_ + len_, data, n);
  len_ += n;
  return true;
}

bool WsFrameDecoder::next_frame(WsDecodedFrame &out, size_t &out_frame_total_bytes) noexcept {
  if (len_ < 2U) return false;
  const uint8_t b0 = buf_[0];
  const uint8_t b1 = buf_[1];
  const bool fin = (b0 & 0x80U) != 0U;
  const auto opcode = static_cast<WsOpcode>(b0 & 0x0FU);
  const bool masked = (b1 & 0x80U) != 0U;
  uint64_t plen = static_cast<uint64_t>(b1 & 0x7FU);
  size_t hdr_len = 2U;

  if (plen == 126U) {
    if (len_ < 4U) return false;
    plen = (static_cast<uint64_t>(buf_[2]) << 8U) | static_cast<uint64_t>(buf_[3]);
    hdr_len = 4U;
  } else if (plen == 127U) {
    if (len_ < 10U) return false;
    plen = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
      plen = (plen << 8U) | static_cast<uint64_t>(buf_[2U + i]);
    }
    hdr_len = 10U;
  }

  if (plen > kIntercomMaxWsPayloadBytes) {
    protocol_error_ = true;
    return false;
  }
  const size_t mask_len = masked ? 4U : 0U;
  const size_t total = hdr_len + mask_len + static_cast<size_t>(plen);
  if (len_ < total) return false;

  if (masked) {
    const uint8_t *mask = buf_ + hdr_len;
    uint8_t *pay = buf_ + hdr_len + 4U;
    for (size_t i = 0U; i < static_cast<size_t>(plen); ++i) {
      pay[i] ^= mask[i & 3U];
    }
  }
  out.opcode = opcode;
  out.fin = fin;
  out.payload = buf_ + hdr_len + mask_len;
  out.length = static_cast<size_t>(plen);
  out_frame_total_bytes = total;
  return true;
}

void WsFrameDecoder::consume(size_t frame_total_bytes) noexcept {
  if (frame_total_bytes >= len_) {
    len_ = 0U;
    return;
  }
  const size_t rem = len_ - frame_total_bytes;
  std::memmove(buf_, buf_ + frame_total_bytes, rem);
  len_ = rem;
}

size_t IntercomUpsampler3x::process(const int16_t *in_pcm,
                                    size_t in_samples,
                                    int16_t *out_pcm,
                                    uint8_t out_channels,
                                    int32_t target_gain_q15) noexcept {
  if (in_pcm == nullptr || out_pcm == nullptr || in_samples == 0U) return 0U;
  const uint8_t ch = (out_channels >= 2U) ? 2U : 1U;
  const int32_t clamped_tgt = std::clamp<int32_t>(target_gain_q15, 0, 32768);

  size_t out_idx = 0U;
  auto emit_sample = [&](int16_t s) noexcept {
    // Smooth gain ramp (~256 samples ≈ 5 ms @ 48 kHz) prevents audible click on ducking toggles.
    if (gain_q15_ != clamped_tgt) {
      const int32_t diff = clamped_tgt - gain_q15_;
      const int32_t step = (diff > 128) ? 128 : ((diff < -128) ? -128 : diff);
      gain_q15_ += step;
    }
    const int16_t scaled = (gain_q15_ == 32768)
                               ? s
                               : clamp_i16((static_cast<int32_t>(s) * gain_q15_) >> 15);
    out_pcm[out_idx++] = scaled;
    if (ch == 2U) {
      out_pcm[out_idx++] = scaled;
    }
  };

  for (size_t i = 0U; i < in_samples; ++i) {
    const int32_t p0 = hist_[0];
    const int32_t p1 = hist_[1];
    const int32_t p2 = hist_[2];
    const int32_t p3 = in_pcm[i];

    emit_sample(static_cast<int16_t>(p1));
    emit_sample(catmull_third(p0, p1, p2, p3));
    emit_sample(catmull_two_thirds(p0, p1, p2, p3));

    hist_[0] = hist_[1];
    hist_[1] = hist_[2];
    hist_[2] = in_pcm[i];
  }
  return out_idx;
}

uint16_t compute_intercom_pcm_rms(const int16_t *pcm, size_t count) noexcept {
  if (pcm == nullptr || count == 0U) return 0U;
  uint64_t acc = 0ULL;
  for (size_t i = 0U; i < count; ++i) {
    const int32_t s = pcm[i];
    acc += static_cast<uint64_t>(s * s);
  }
  const double mean = static_cast<double>(acc) / static_cast<double>(count);
  return static_cast<uint16_t>(std::min<double>(32767.0, std::sqrt(mean)));
}

EchoRefTimeline::CbSnap EchoRefTimeline::read_cb_snap_() const noexcept {
  CbSnap out{};
  for (int tries = 0; tries < 6; ++tries) {
    const uint32_t s1 = cb_seq_.load(std::memory_order_acquire);
    if ((s1 & 1U) != 0U) continue;
    const uint32_t p_lo = cb_played_lo_.load(std::memory_order_relaxed);
    const uint32_t p_hi = cb_played_hi_.load(std::memory_order_relaxed);
    const uint32_t t_lo = cb_last_end_ts_lo_.load(std::memory_order_relaxed);
    const uint32_t t_hi = cb_last_end_ts_hi_.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint32_t s2 = cb_seq_.load(std::memory_order_relaxed);
    if (s1 == s2) {
      out.played_48k = (static_cast<uint64_t>(p_hi) << 32U) | static_cast<uint64_t>(p_lo);
      out.end_ts_us =
          static_cast<int64_t>((static_cast<uint64_t>(t_hi) << 32U) | static_cast<uint64_t>(t_lo));
      return out;
    }
  }
  return out;
}

void EchoRefTimeline::reset() noexcept {
  const CbSnap snap = read_cb_snap_();
  std::memset(buf_, 0, sizeof(buf_));
  written_48k_ = 0ULL;
  written_16k_ = 0ULL;
  base_played_48k_ = snap.played_48k;
  base_end_ts_us_ = snap.end_ts_us;
  ref_offset_ = 0;
  fallback_read_16k_ = 0ULL;
  resync_count_ = 0U;
  last_est_latency_ms_ = 0;
  hw_locked_ = false;
}

void EchoRefTimeline::on_speaker_played(uint32_t frames_48k, int64_t end_ts_us) noexcept {
  if (frames_48k == 0U || end_ts_us <= 0) return;
  cb_played_writer_48k_ += static_cast<uint64_t>(frames_48k);
  const uint64_t p_bits = cb_played_writer_48k_;
  const uint64_t t_bits = static_cast<uint64_t>(end_ts_us);
  const uint32_t s = cb_seq_.load(std::memory_order_relaxed);
  cb_seq_.store(s + 1U, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  cb_played_lo_.store(static_cast<uint32_t>(p_bits & 0xFFFFFFFFULL), std::memory_order_relaxed);
  cb_played_hi_.store(static_cast<uint32_t>(p_bits >> 32U), std::memory_order_relaxed);
  cb_last_end_ts_lo_.store(static_cast<uint32_t>(t_bits & 0xFFFFFFFFULL), std::memory_order_relaxed);
  cb_last_end_ts_hi_.store(static_cast<uint32_t>(t_bits >> 32U), std::memory_order_relaxed);
  cb_seq_.store(s + 2U, std::memory_order_release);
}

void EchoRefTimeline::push_written(const int16_t *pcm_16k,
                                   size_t count_16k,
                                   uint32_t accepted_frames_48k) noexcept {
  if (pcm_16k == nullptr || count_16k == 0U || accepted_frames_48k == 0U) return;
  if (written_16k_ == 0ULL) {
    // Absorb any pre-session drain callbacks before sample 0 of this call enters the DAC.
    const CbSnap snap = read_cb_snap_();
    base_played_48k_ = snap.played_48k;
    base_end_ts_us_ = snap.end_ts_us;
  }
  written_48k_ += static_cast<uint64_t>(accepted_frames_48k);
  const uint64_t target_16k = written_48k_ / static_cast<uint64_t>(kIntercomUpsampleRatio);
  const uint64_t raw_delta = (target_16k > written_16k_) ? (target_16k - written_16k_) : 0ULL;
  const size_t to_store = static_cast<size_t>(std::min<uint64_t>(raw_delta, count_16k));
  for (size_t i = 0U; i < to_store; ++i) {
    buf_[static_cast<size_t>(written_16k_ + static_cast<uint64_t>(i)) & kMask] = pcm_16k[i];
  }
  // If rounding created a tiny gap, pad with last sample so written_16k_ stays exact.
  for (uint64_t i = static_cast<uint64_t>(to_store); i < raw_delta; ++i) {
    buf_[static_cast<size_t>(written_16k_ + i) & kMask] = pcm_16k[count_16k - 1U];
  }
  written_16k_ = target_16k;
}

bool EchoRefTimeline::pop_aligned(uint64_t mic_pop_total_16k,
                                  int64_t mic_ts_us,
                                  int16_t *out_ref,
                                  size_t count) noexcept {
  if (out_ref == nullptr || count == 0U) return hw_locked_;
  const CbSnap snap = read_cb_snap_();
  if (written_16k_ == 0ULL) {
    base_played_48k_ = snap.played_48k;
    base_end_ts_us_ = snap.end_ts_us;
    std::memset(out_ref, 0, count * sizeof(int16_t));
    return false;
  }

  const uint64_t session_played_48k =
      (snap.played_48k >= base_played_48k_) ? (snap.played_48k - base_played_48k_) : 0ULL;
  const uint64_t session_played_16k =
      std::min<uint64_t>(session_played_48k / static_cast<uint64_t>(kIntercomUpsampleRatio),
                         written_16k_);

  const int64_t anchor_diff_us = mic_ts_us - snap.end_ts_us;
  const bool has_hw_anchor =
      (mic_ts_us > 0) && (snap.end_ts_us > base_end_ts_us_) && (session_played_16k > 0ULL) &&
      (anchor_diff_us > -kMaxAnchorAgeUs) && (anchor_diff_us < kMaxAnchorAgeUs);

  if (has_hw_anchor) {
    const int64_t dt_us = (mic_ts_us + kCausalLeadUs) - snap.end_ts_us;
    const int64_t delta_samples =
        (dt_us * static_cast<int64_t>(kIntercomSampleRate / 1000U) + (dt_us >= 0 ? 500LL : -500LL)) /
        1000LL;
    const int64_t target_ref_idx = static_cast<int64_t>(session_played_16k) + delta_samples;
    const int64_t measured_offset = target_ref_idx - static_cast<int64_t>(mic_pop_total_16k);

    if (!hw_locked_) {
      ref_offset_ = measured_offset;
      hw_locked_ = true;
    } else {
      const int64_t err = measured_offset - ref_offset_;
      if (err > kMaxStepLockErrorSamples || err < -kMaxStepLockErrorSamples) {
        // Real pipeline step (pause, underrun, or DMA resync) -> snap cleanly.
        // Inside ±kMaxStepLockErrorSamples (±6 ms), hold ref_offset_ strictly constant
        // so full-duplex I2S ISR quantization never causes adaptive-filter phase slips.
        ref_offset_ = measured_offset;
        ++resync_count_;
      }
    }

    const int64_t in_flight_16k = static_cast<int64_t>(written_16k_) - target_ref_idx;
    const int64_t lat_ms = std::clamp<int64_t>(
        (in_flight_16k + static_cast<int64_t>((kCausalLeadUs * 16LL) / 1000LL)) / 16LL,
        0LL, 999LL);
    last_est_latency_ms_ = static_cast<int16_t>(lat_ms);
  }

  int64_t base_idx = 0;
  if (hw_locked_) {
    base_idx = static_cast<int64_t>(mic_pop_total_16k) + ref_offset_;
  } else {
    // Fallback before the very first I2S TX DMA completion ISR (or on non-timestamped sinks).
    if (written_16k_ > fallback_read_16k_ + kFallbackDelaySamples) {
      const uint64_t lag = written_16k_ - fallback_read_16k_;
      if (lag > kFallbackDelaySamples + 1600ULL) {
        fallback_read_16k_ = written_16k_ - kFallbackDelaySamples;
      }
      base_idx = static_cast<int64_t>(fallback_read_16k_);
      fallback_read_16k_ += static_cast<uint64_t>(count);
    } else {
      std::memset(out_ref, 0, count * sizeof(int16_t));
      return false;
    }
  }

  const int64_t oldest =
      (written_16k_ > kCap) ? static_cast<int64_t>(written_16k_ - kCap) : 0LL;
  const int64_t newest = static_cast<int64_t>(written_16k_);
  for (size_t i = 0U; i < count; ++i) {
    const int64_t idx = base_idx + static_cast<int64_t>(i);
    if (idx >= oldest && idx < newest) {
      out_ref[i] = buf_[static_cast<size_t>(idx) & kMask];
    } else {
      out_ref[i] = 0;
    }
  }
  return hw_locked_;
}

IntercomEchoSuppressor::Result IntercomEchoSuppressor::process(
    int16_t *pcm,
    size_t count,
    uint16_t pre_aec_rms,
    uint16_t ref_rms,
    uint16_t rx_in_flight_rms,
    bool aec_active) noexcept {
  Result res{};
  if (pcm == nullptr || count == 0U) return res;

  const uint16_t post_rms = compute_intercom_pcm_rms(pcm, count);
  res.post_aec_rms = post_rms;

  const float far_inst = std::max(
      static_cast<float>(ref_rms),
      static_cast<float>(rx_in_flight_rms) * 0.65f);
  if (far_inst > far_env_) {
    far_env_ += kFarAttackAlpha * (far_inst - far_env_);
  } else {
    far_env_ *= kFarDecayFactor;
    if (far_env_ < 1.0f) far_env_ = 0.0f;
  }

  const bool far_active = (far_env_ >= kFarActiveRms);
  res.far_end_active = far_active;

  // Emergency anti-howl circuit breaker: sustained dual-high energy (>240 ms) guarantees
  // immediate fail-safe back to voice-switched echo suppression even if an enclosure rattle
  // or delay jump briefly fools linear AEC.
  if (far_env_ >= 1200.0f && post_rms >= 1800U) {
    if (howl_streak_ < 255U) ++howl_streak_;
    if (howl_streak_ >= kHowlBreakerFrames) {
      converged_frames_ = 0U;
      hold_frames_ = kSuppressHoldFrames;
    }
  } else {
    howl_streak_ = 0U;
  }

  float target_gain = 1.0f;
  if (!far_active) {
    if (hold_frames_ > 0U) {
      if (post_rms >= 140U) {
        // Near-end speaker started replying right after far-end stopped -> open immediately.
        hold_frames_ = 0U;
      } else {
        --hold_frames_;
        target_gain = kSuppressFloor;
      }
    }
  } else {
    const bool converged_now = aec_active && (converged_frames_ >= kConvergeFramesReq);
    // +8 dB (2.5x) margin above the learned single-talk residual echo ratio (min 22% of far_env):
    // keeps single-talk residual echo muted while opening cleanly for genuine double-talk.
    const float dt_thresh = std::max(
        160.0f, far_env_ * std::max(0.22f, res_ratio_ema_ * 2.5f));
    const bool in_double_talk = converged_now && (static_cast<float>(post_rms) >= dt_thresh);

    // Update linear AEC convergence & residual floor strictly during single-talk so
    // near-end double-talk voice never poisons res_ratio_ema_ and self-gates mid-sentence.
    if (!in_double_talk && aec_active && far_env_ >= 180.0f && pre_aec_rms >= 150U) {
      const float inst_erle =
          (post_rms > 1U) ? (static_cast<float>(pre_aec_rms) / static_cast<float>(post_rms))
                          : 100.0f;
      if (inst_erle >= kMinConvergeErle) {
        if (converged_frames_ < kConvergeFramesCap) ++converged_frames_;
        const float ratio = std::clamp(
            static_cast<float>(post_rms) / std::max(1.0f, far_env_), 0.01f, 0.40f);
        res_ratio_ema_ = 0.85f * res_ratio_ema_ + 0.15f * ratio;
      }
    }

    if (in_double_talk) {
      // Confirmed double-talk: linear AEC stripped the echo and near-end voice dominates.
      target_gain = 1.0f;
      hold_frames_ = 0U;
    } else {
      // Either single-talk residual echo or unconverged AEC cold start / non-AEC hardware:
      // suppress smoothly to comfort-noise floor to guarantee round-trip loop gain << 0 dB.
      target_gain = kSuppressFloor;
      hold_frames_ = kSuppressHoldFrames;
    }
  }

  const float prev_gain = gain_;
  const float alpha = (target_gain < prev_gain) ? 0.65f : 0.35f;
  const float next_gain =
      std::clamp(prev_gain + alpha * (target_gain - prev_gain), kSuppressFloor, 1.0f);
  gain_ = next_gain;

  if (prev_gain < 0.999f || next_gain < 0.999f) {
    const float step = (next_gain - prev_gain) / static_cast<float>(count);
    double out_sq = 0.0;
    for (size_t i = 0U; i < count; ++i) {
      const float g = prev_gain + step * static_cast<float>(i);
      const int16_t out_v = clamp_i16(static_cast<int32_t>(std::lround(static_cast<float>(pcm[i]) * g)));
      pcm[i] = out_v;
      const double d = static_cast<double>(out_v);
      out_sq += d * d;
    }
    res.out_rms = static_cast<uint16_t>(
        std::min<double>(32767.0, std::sqrt(out_sq / static_cast<double>(count))));
  } else {
    res.out_rms = post_rms;
  }

  res.aec_converged = is_aec_converged();
  res.gain_pct = gain_pct();
  return res;
}

uint16_t IntercomSpeechAgc::process(int16_t *pcm,
                                    size_t count,
                                    bool far_end_active) noexcept {
  if (pcm == nullptr || count == 0U) return 0U;

  // Pass 1: 1st-order ~80 Hz DC/rumble-blocking HPF (pole = 0.96875 @ 16 kHz)
  // and measure pre-AGC frame RMS.
  double sum_sq = 0.0;
  float px = hpf_prev_x_;
  float py = hpf_prev_y_;
  for (size_t i = 0U; i < count; ++i) {
    const float x = static_cast<float>(pcm[i]);
    const float y = (x - px) + 0.96875f * py;
    px = x;
    py = y;
    const int16_t clamped = clamp_i16(static_cast<int32_t>(std::lround(y)));
    pcm[i] = clamped;
    const double d = static_cast<double>(clamped);
    sum_sq += d * d;
  }
  hpf_prev_x_ = px;
  hpf_prev_y_ = py;

  const float frame_rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(count)));
  const float prev_gain = gain_;
  float next_gain = prev_gain;

  if (far_end_active) {
    // Freeze upward gain adaptation during far-end playback so residual echo can never
    // pump loop gain; cap gain smoothly <= kMaxFarActiveGain while still attenuating loud peaks.
    if (next_gain > kMaxFarActiveGain) {
      next_gain = prev_gain + 0.45f * (kMaxFarActiveGain - prev_gain);
    }
    if (frame_rms >= kSpeechGateRms) {
      const float desired = std::clamp(kTargetRms / frame_rms, kMinGain, kMaxFarActiveGain);
      if (desired < next_gain) {
        next_gain = prev_gain + 0.45f * (desired - prev_gain);
      }
    }
  } else if (frame_rms >= kSpeechGateRms) {
    hangover_ = kHangoverFrames;
    const float desired = std::clamp(kTargetRms / frame_rms, kMinGain, kMaxGain);
    // Fast attack on loud transients (~40 ms), smooth release when raising quiet speech (~140 ms).
    const float alpha = (desired < prev_gain) ? 0.45f : 0.14f;
    next_gain = prev_gain + alpha * (desired - prev_gain);
  } else if (hangover_ > 0U) {
    --hangover_;
  } else {
    // Extended silence: gently relax toward nominal ready gain instead of amplifying room floor.
    next_gain = prev_gain + 0.03f * (kNominalGain - prev_gain);
  }
  next_gain = std::clamp(next_gain, kMinGain, far_end_active ? kMaxFarActiveGain : kMaxGain);
  gain_ = next_gain;

  // Pass 2: Per-sample smoothed gain ramp + transparent soft-clip limiter above kSoftKnee.
  const float gain_step = (next_gain - prev_gain) / static_cast<float>(count);
  constexpr float kHeadroom = kHardCeiling - kSoftKnee;  // 8000.0f
  double out_sq = 0.0;
  for (size_t i = 0U; i < count; ++i) {
    const float g = prev_gain + gain_step * static_cast<float>(i);
    float s = static_cast<float>(pcm[i]) * g;
    const float abs_s = std::fabs(s);
    if (abs_s > kSoftKnee) {
      const float excess = abs_s - kSoftKnee;
      const float limited = kSoftKnee + (kHeadroom * excess) / (kHeadroom + excess);
      s = (s < 0.0f) ? -limited : limited;
    }
    const int16_t out_v = clamp_i16(static_cast<int32_t>(std::lround(s)));
    pcm[i] = out_v;
    const double d = static_cast<double>(out_v);
    out_sq += d * d;
  }
  const double out_rms = std::sqrt(out_sq / static_cast<double>(count));
  return static_cast<uint16_t>(std::min<double>(32767.0, out_rms));
}

// ------------------------------------------------------------------------------
// On-Device AEC + NS Processor (ESP-SR 3.0 when LATTER_HAS_AEC=1 on ESP32)
// ------------------------------------------------------------------------------
IntercomAecProcessor::~IntercomAecProcessor() {
  deinit();
}

bool IntercomAecProcessor::runtime_available() noexcept {
#if LATTER_INTERCOM_ESP_SR_AEC
  // Strict memory & largest-contiguous-block gate (protects S3 SRAM >= 40 KB and prevents fragmented alloc failure).
  const size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t int_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return int_free >= (64U * 1024U) && int_largest >= (32U * 1024U) && psram_free >= (550U * 1024U);
#else
  return false;
#endif
}

bool IntercomAecProcessor::init() noexcept {
  deinit();
#if LATTER_INTERCOM_ESP_SR_AEC
  if (!runtime_available()) {
    return false;
  }
  // Honor D-146: P4 uses 8-block (128 ms) high-perf FD AEC with low-cost fallback;
  // S3 uses 4-block (64 ms) low-cost FD AEC directly to protect Core 1 CPU & internal SRAM.
  aec_config_t cfg{};
  cfg.mic_num = 1;
  cfg.ref_num = 1;
  cfg.out_num = 1;
  cfg.sample_rate = static_cast<int>(kIntercomSampleRate);
  cfg.caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  cfg.nlp_level = AEC_NLP_LEVEL_VERYAGGR;
  cfg.dr_filter_length = 0;
  cfg.dr_delay = 0;
  cfg.dr_mode = AEC_DR_MODE_AEC_ONLY;
#if LATTER_CHIP_P4
  cfg.filter_length = 8;
  cfg.mode = AEC_MODE_FD_HIGH_PERF;
  aec_handle_t *aec = aec_create_from_config(&cfg);
  if (aec == nullptr) {
    cfg.filter_length = 4;
    cfg.mode = AEC_MODE_FD_LOW_COST;
    aec = aec_create_from_config(&cfg);
  }
#else
  cfg.filter_length = 4;
  cfg.mode = AEC_MODE_FD_LOW_COST;
  aec_handle_t *aec = aec_create_from_config(&cfg);
#endif
  if (aec == nullptr) {
    return false;
  }
  const int chunk = aec_get_chunksize(aec);
  if (chunk <= 0 || chunk > 512) {
    aec_destroy(aec);
    return false;
  }
  chunk_samples_ = static_cast<size_t>(chunk);
  const size_t buf_bytes = chunk_samples_ * sizeof(int16_t);
  aec_in_buf_ = static_cast<int16_t *>(
      heap_caps_aligned_alloc(16U, buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  aec_ref_buf_ = static_cast<int16_t *>(
      heap_caps_aligned_alloc(16U, buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  aec_out_buf_ = static_cast<int16_t *>(
      heap_caps_aligned_alloc(16U, buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (aec_in_buf_ == nullptr || aec_ref_buf_ == nullptr || aec_out_buf_ == nullptr) {
    aec_destroy(aec);
    deinit();
    return false;
  }
  aec_handle_ = aec;
#if LATTER_INTERCOM_ESP_SR_NS
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= (24U * 1024U)) {
    ns_handle_ = ns_create(10);  // 10 ms = 160 samples @ 16 kHz; optional if nullptr
  } else {
    ns_handle_ = nullptr;
  }
#endif
  accum_in_ = 0U;
  accum_out_read_ = 0U;
  accum_out_avail_ = 0U;
  active_ = true;
  return true;
#else
  return false;
#endif
}

void IntercomAecProcessor::deinit() noexcept {
  active_ = false;
#if LATTER_INTERCOM_ESP_SR_AEC
  if (aec_handle_ != nullptr) {
    aec_destroy(static_cast<aec_handle_t *>(aec_handle_));
    aec_handle_ = nullptr;
  }
#if LATTER_INTERCOM_ESP_SR_NS
  if (ns_handle_ != nullptr) {
    ns_destroy(ns_handle_);
    ns_handle_ = nullptr;
  }
#endif
  if (aec_in_buf_ != nullptr) {
    heap_caps_free(aec_in_buf_);
    aec_in_buf_ = nullptr;
  }
  if (aec_ref_buf_ != nullptr) {
    heap_caps_free(aec_ref_buf_);
    aec_ref_buf_ = nullptr;
  }
  if (aec_out_buf_ != nullptr) {
    heap_caps_free(aec_out_buf_);
    aec_out_buf_ = nullptr;
  }
#endif
  accum_in_ = 0U;
  accum_out_read_ = 0U;
  accum_out_avail_ = 0U;
}

void IntercomAecProcessor::process(const int16_t *mic_in,
                                   const int16_t *ref_in,
                                   int16_t *out,
                                   size_t count) noexcept {
  if (mic_in == nullptr || out == nullptr || count == 0U) return;
#if LATTER_INTERCOM_ESP_SR_AEC
  if (!active_ || aec_handle_ == nullptr) {
    std::memcpy(out, mic_in, count * sizeof(int16_t));
    return;
  }
  auto *aec = static_cast<const aec_handle_t *>(aec_handle_);
  constexpr size_t kOutFifoCap = sizeof(out_fifo_) / sizeof(out_fifo_[0]);
  size_t idx = 0U;
  while (idx < count) {
    const size_t need = chunk_samples_ - accum_in_;
    const size_t take = std::min<size_t>(need, count - idx);
    std::memcpy(aec_in_buf_ + accum_in_, mic_in + idx, take * sizeof(int16_t));
    if (ref_in != nullptr) {
      std::memcpy(aec_ref_buf_ + accum_in_, ref_in + idx, take * sizeof(int16_t));
    } else {
      std::memset(aec_ref_buf_ + accum_in_, 0, take * sizeof(int16_t));
    }
    accum_in_ += take;
    idx += take;

    if (accum_in_ == chunk_samples_) {
      aec_process(aec, aec_in_buf_, aec_ref_buf_, aec_out_buf_);
      accum_in_ = 0U;
      // Append AEC output into linear FIFO (recompact first if needed).
      if (accum_out_read_ + accum_out_avail_ + chunk_samples_ > kOutFifoCap) {
        if (accum_out_avail_ > 0U && accum_out_read_ > 0U) {
          std::memmove(out_fifo_, out_fifo_ + accum_out_read_,
                       accum_out_avail_ * sizeof(int16_t));
        }
        accum_out_read_ = 0U;
      }
      if (accum_out_avail_ + chunk_samples_ <= kOutFifoCap) {
        std::memcpy(out_fifo_ + accum_out_read_ + accum_out_avail_, aec_out_buf_,
                    chunk_samples_ * sizeof(int16_t));
        accum_out_avail_ += chunk_samples_;
      }
    }
  }
  if (accum_out_avail_ >= count) {
    std::memcpy(out, out_fifo_ + accum_out_read_, count * sizeof(int16_t));
    accum_out_read_ += count;
    accum_out_avail_ -= count;
    if (accum_out_avail_ == 0U) accum_out_read_ = 0U;
  } else {
    // Prime latency on very first chunk -> silence rather than echo burst.
    std::memset(out, 0, count * sizeof(int16_t));
  }
#if LATTER_INTERCOM_ESP_SR_NS
  if (ns_handle_ != nullptr && count == 320U) {
    int16_t ns_tmp[160];
    ns_process(ns_handle_, out, ns_tmp);
    std::memcpy(out, ns_tmp, sizeof(ns_tmp));
    ns_process(ns_handle_, out + 160U, ns_tmp);
    std::memcpy(out + 160U, ns_tmp, sizeof(ns_tmp));
  }
#endif
#else
  (void)ref_in;
  std::memcpy(out, mic_in, count * sizeof(int16_t));
#endif
}

// ------------------------------------------------------------------------------
// 48 kHz -> 16 kHz 3:1 Anti-Aliased Speaker-Reference Decimator & Shared AFE Seam
// ------------------------------------------------------------------------------
size_t SpeakerRefDownsampler3x::process(const int16_t *in_pcm_48k,
                                        size_t in_frames_48k,
                                        uint8_t in_channels,
                                        int16_t *out_pcm_16k,
                                        size_t out_cap_16k) noexcept {
  if (in_pcm_48k == nullptr || out_pcm_16k == nullptr || in_frames_48k == 0U || out_cap_16k == 0U) {
    return 0U;
  }
  const uint8_t ch = (in_channels >= 2U) ? 2U : 1U;
  size_t written = 0U;
  for (size_t i = 0U; i < in_frames_48k; ++i) {
    int32_t mono = 0;
    if (ch == 2U) {
      const int32_t l = in_pcm_48k[i * 2U];
      const int32_t r = in_pcm_48k[i * 2U + 1U];
      mono = (l + r) >> 1;
    } else {
      mono = in_pcm_48k[i];
    }

    // 5-tap sinc^2 FIR: [1, 2, 3, 2, 1] / 9 evaluated every 3rd 48 kHz input frame.
    if (phase_ == 2U) {
      phase_ = 0U;
      if (written < out_cap_16k) {
        const int32_t acc = static_cast<int32_t>(hist_[0]) +
                            2 * static_cast<int32_t>(hist_[1]) +
                            3 * static_cast<int32_t>(hist_[2]) +
                            2 * static_cast<int32_t>(hist_[3]) +
                            mono;
        const int32_t rounded = (acc >= 0) ? ((acc + 4) / 9) : ((acc - 4) / 9);
        out_pcm_16k[written++] = clamp_i16(rounded);
      }
    } else {
      ++phase_;
    }

    hist_[0] = hist_[1];
    hist_[1] = hist_[2];
    hist_[2] = hist_[3];
    hist_[3] = clamp_i16(mono);
  }
  return written;
}

void LatterAfeMicrophone::reset() noexcept {
  clear_barge_in_consumer();
  ref_downsampler_.reset();
  mic_cb_count_.store(0U, std::memory_order_relaxed);
  dma_cb_count_.store(0U, std::memory_order_relaxed);
}

void LatterAfeMicrophone::bind_barge_in_consumer(void *ctx,
                                                 RawMicCallbackFn on_mic_fn,
                                                 SpeakerRefCallbackFn on_ref_fn,
                                                 SpeakerDmaPlayedFn on_dma_fn) noexcept {
  barge_in_mic_fn_.store(nullptr, std::memory_order_release);
  barge_in_ref_fn_.store(nullptr, std::memory_order_release);
  barge_in_dma_fn_.store(nullptr, std::memory_order_release);
  ref_downsampler_.reset();
  barge_in_ctx_.store(ctx, std::memory_order_release);
  barge_in_ref_fn_.store(on_ref_fn, std::memory_order_release);
  barge_in_dma_fn_.store(on_dma_fn, std::memory_order_release);
  barge_in_mic_fn_.store(on_mic_fn, std::memory_order_release);
}

void LatterAfeMicrophone::clear_barge_in_consumer() noexcept {
  barge_in_mic_fn_.store(nullptr, std::memory_order_release);
  barge_in_ref_fn_.store(nullptr, std::memory_order_release);
  barge_in_dma_fn_.store(nullptr, std::memory_order_release);
  barge_in_ctx_.store(nullptr, std::memory_order_release);
}

void LatterAfeMicrophone::on_raw_mic_pcm16(const int16_t *samples,
                                           size_t count,
                                           int64_t capture_time_us) noexcept {
  if (samples == nullptr || count == 0U) return;
  mic_cb_count_.fetch_add(1U, std::memory_order_relaxed);
  intercom_audio_client().on_mic_pcm16(samples, count, capture_time_us);
  const auto fn = barge_in_mic_fn_.load(std::memory_order_acquire);
  if (fn != nullptr) {
    fn(barge_in_ctx_.load(std::memory_order_relaxed), samples, count, capture_time_us);
  }
}

void LatterAfeMicrophone::on_speaker_dma_played(uint32_t frames_48k, int64_t end_ts_us) noexcept {
  if (frames_48k == 0U) return;
  dma_cb_count_.fetch_add(1U, std::memory_order_relaxed);
  intercom_audio_client().on_speaker_played(frames_48k, end_ts_us);
  const auto fn = barge_in_dma_fn_.load(std::memory_order_acquire);
  if (fn != nullptr) {
    fn(barge_in_ctx_.load(std::memory_order_relaxed), frames_48k, end_ts_us);
  }
}

size_t LatterAfeMicrophone::on_post_mixer_speaker_pcm48(const int16_t *pcm_48k,
                                                        size_t frames_48k,
                                                        uint8_t channels) noexcept {
  if (pcm_48k == nullptr || frames_48k == 0U) return 0U;
  const auto fn = barge_in_ref_fn_.load(std::memory_order_acquire);
  void *const ctx = barge_in_ctx_.load(std::memory_order_relaxed);
  const uint8_t ch = (channels >= 2U) ? 2U : 1U;
  constexpr size_t kChunk48 = 384U;   // -> 128 mono 16 kHz samples (256 B stack)
  int16_t ref_chunk16[128];
  size_t total_out16 = 0U;
  size_t offset_frames = 0U;
  while (offset_frames < frames_48k) {
    const size_t take48 = std::min<size_t>(kChunk48, frames_48k - offset_frames);
    const size_t n16 = ref_downsampler_.process(
        pcm_48k + offset_frames * ch, take48, ch, ref_chunk16, 128U);
    total_out16 += n16;
    if (fn != nullptr && n16 > 0U) {
      fn(ctx, ref_chunk16, n16, static_cast<uint32_t>(take48));
    }
    offset_frames += take48;
  }
  return total_out16;
}

LatterAfeMicrophone &latter_afe_microphone() noexcept {
  static LatterAfeMicrophone inst{};
  return inst;
}

}  // namespace latter_core
