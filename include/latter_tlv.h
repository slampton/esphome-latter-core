#pragma once

// ==============================================================================
// Latter Core: Versioned CRC-32 Checked Binary TLV Serialization Codec
// (include/latter_tlv.h)
//
// Wire layout (all integers little-endian):
//   Header (12 bytes): [magic:u32][format_ver:u16][flags:u16][crc32:u32]
//   Entries (0..N):    [tag:u16][len:u16][value:len bytes]
//
// CRC-32 (IEEE 802.3, poly 0xEDB88320) covers header bytes [0..8) followed by
// payload bytes [12..total_len). Unknown tags are skipped cleanly on read so
// firmware upgrades/downgrades never wipe persisted device state.
// ==============================================================================

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace latter_core {

static constexpr size_t kTlvHeaderBytes = 12U;
static constexpr size_t kTlvEntryHeaderBytes = 4U;

inline constexpr uint32_t crc32_ieee_update(uint32_t crc, const uint8_t *data, size_t len) noexcept {
  uint32_t c = ~crc;
  for (size_t i = 0; i < len; ++i) {
    c ^= static_cast<uint32_t>(data[i]);
    for (int bit = 0; bit < 8; ++bit) {
      const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(c & 1U));
      c = (c >> 1U) ^ (0xEDB88320U & mask);
    }
  }
  return ~c;
}

inline constexpr uint32_t crc32_ieee(const uint8_t *data, size_t len) noexcept {
  return crc32_ieee_update(0U, data, len);
}

inline constexpr uint16_t tlv_read_u16_le(const uint8_t *p) noexcept {
  return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8U));
}

inline constexpr uint32_t tlv_read_u32_le(const uint8_t *p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8U) |
         (static_cast<uint32_t>(p[2]) << 16U) |
         (static_cast<uint32_t>(p[3]) << 24U);
}

inline constexpr uint64_t tlv_read_u64_le(const uint8_t *p) noexcept {
  return static_cast<uint64_t>(tlv_read_u32_le(p)) |
         (static_cast<uint64_t>(tlv_read_u32_le(p + 4)) << 32U);
}

inline constexpr int32_t tlv_read_i32_le(const uint8_t *p) noexcept {
  return static_cast<int32_t>(tlv_read_u32_le(p));
}

inline void tlv_write_u16_le(uint8_t *p, uint16_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

inline void tlv_write_u32_le(uint8_t *p, uint32_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
  p[2] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
  p[3] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

inline void tlv_write_u64_le(uint8_t *p, uint64_t v) noexcept {
  tlv_write_u32_le(p, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
  tlv_write_u32_le(p + 4, static_cast<uint32_t>((v >> 32U) & 0xFFFFFFFFULL));
}

class TlvWriter {
 public:
  explicit TlvWriter(std::vector<uint8_t> &buf) noexcept : buf_(buf) {}

  void begin(uint32_t magic, uint16_t format_ver, uint16_t flags = 0U) {
    buf_.clear();
    buf_.resize(kTlvHeaderBytes, 0U);
    tlv_write_u32_le(buf_.data() + 0, magic);
    tlv_write_u16_le(buf_.data() + 4, format_ver);
    tlv_write_u16_le(buf_.data() + 6, flags);
  }

  bool put_bytes(uint16_t tag, const void *data, size_t len) {
    if (len > 0xFFFFU || (len > 0U && data == nullptr)) return false;
    const size_t base = buf_.size();
    buf_.resize(base + kTlvEntryHeaderBytes + len);
    tlv_write_u16_le(buf_.data() + base, tag);
    tlv_write_u16_le(buf_.data() + base + 2, static_cast<uint16_t>(len));
    if (len > 0U) {
      std::memcpy(buf_.data() + base + kTlvEntryHeaderBytes, data, len);
    }
    return true;
  }

  bool put_u8(uint16_t tag, uint8_t v) { return put_bytes(tag, &v, 1U); }
  bool put_bool(uint16_t tag, bool v) { return put_u8(tag, v ? 1U : 0U); }

  bool put_u16(uint16_t tag, uint16_t v) {
    uint8_t b[2];
    tlv_write_u16_le(b, v);
    return put_bytes(tag, b, sizeof(b));
  }

  bool put_u32(uint16_t tag, uint32_t v) {
    uint8_t b[4];
    tlv_write_u32_le(b, v);
    return put_bytes(tag, b, sizeof(b));
  }

  bool put_i32(uint16_t tag, int32_t v) { return put_u32(tag, static_cast<uint32_t>(v)); }

  bool put_str(uint16_t tag, std::string_view sv) {
    return put_bytes(tag, sv.data(), sv.size());
  }

  uint32_t finalize() noexcept {
    if (buf_.size() < kTlvHeaderBytes) return 0U;
    uint32_t crc = crc32_ieee_update(0U, buf_.data(), 8U);
    if (buf_.size() > kTlvHeaderBytes) {
      crc = crc32_ieee_update(crc, buf_.data() + kTlvHeaderBytes, buf_.size() - kTlvHeaderBytes);
    }
    tlv_write_u32_le(buf_.data() + 8, crc);
    return crc;
  }

 private:
  std::vector<uint8_t> &buf_;
};

class TlvReader {
 public:
  TlvReader(const void *buf, size_t len) noexcept
      : data_(static_cast<const uint8_t *>(buf)), len_(len), pos_(0U), ok_(true) {}

  bool validate_header(uint32_t expected_magic,
                       uint16_t expected_ver,
                       uint16_t *out_flags = nullptr,
                       uint32_t *out_crc = nullptr) noexcept {
    if (data_ == nullptr || len_ < kTlvHeaderBytes) {
      ok_ = false;
      return false;
    }
    const uint32_t magic = tlv_read_u32_le(data_ + 0);
    const uint16_t ver = tlv_read_u16_le(data_ + 4);
    const uint16_t flags = tlv_read_u16_le(data_ + 6);
    const uint32_t stored_crc = tlv_read_u32_le(data_ + 8);
    if (magic != expected_magic || ver != expected_ver) {
      ok_ = false;
      return false;
    }
    uint32_t calc_crc = crc32_ieee_update(0U, data_, 8U);
    if (len_ > kTlvHeaderBytes) {
      calc_crc = crc32_ieee_update(calc_crc, data_ + kTlvHeaderBytes, len_ - kTlvHeaderBytes);
    }
    if (calc_crc != stored_crc) {
      ok_ = false;
      return false;
    }
    if (out_flags != nullptr) *out_flags = flags;
    if (out_crc != nullptr) *out_crc = stored_crc;
    pos_ = kTlvHeaderBytes;
    ok_ = true;
    return true;
  }

  // Advances to next TLV entry. Returns false on clean EOF (ok()==true) or structural truncation (ok()==false).
  bool next(uint16_t &out_tag, const uint8_t *&out_val, uint16_t &out_len) noexcept {
    if (!ok_ || pos_ >= len_) return false;
    if (len_ - pos_ < kTlvEntryHeaderBytes) {
      ok_ = false;
      return false;
    }
    const uint16_t tag = tlv_read_u16_le(data_ + pos_);
    const uint16_t vlen = tlv_read_u16_le(data_ + pos_ + 2);
    pos_ += kTlvEntryHeaderBytes;
    if (len_ - pos_ < static_cast<size_t>(vlen)) {
      ok_ = false;
      return false;
    }
    out_tag = tag;
    out_val = data_ + pos_;
    out_len = vlen;
    pos_ += vlen;
    return true;
  }

  bool ok() const noexcept { return ok_; }

 private:
  const uint8_t *data_;
  size_t len_;
  size_t pos_;
  bool ok_;
};

// Recomputes the IEEE CRC-32 header slot in-place for a TLV buffer (useful in tests & patchers).
inline bool tlv_resign_crc32(uint8_t *buf, size_t len) noexcept {
  if (buf == nullptr || len < kTlvHeaderBytes) return false;
  uint32_t crc = crc32_ieee_update(0U, buf, 8U);
  if (len > kTlvHeaderBytes) {
    crc = crc32_ieee_update(crc, buf + kTlvHeaderBytes, len - kTlvHeaderBytes);
  }
  tlv_write_u32_le(buf + 8, crc);
  return true;
}

}  // namespace latter_core
