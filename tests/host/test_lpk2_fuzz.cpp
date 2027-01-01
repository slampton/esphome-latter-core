#include "test_harness.h"
#include "../../components/latter_ui/overlay_va_internal.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace latter_test {

namespace {

inline void write_le16(uint8_t *p, uint16_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

inline void write_le32(uint8_t *p, uint32_t v) noexcept {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

struct XorShift32 {
  uint32_t s{0x5EED1234U};
  uint32_t next() noexcept {
    uint32_t x = s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s = x;
    return x;
  }
};

std::vector<uint8_t> make_synthetic_lpk2(uint16_t cw, uint16_t ch, uint8_t lc, uint8_t flags,
                                         uint32_t rle_uncomp_len,
                                         const std::vector<uint8_t> &payload) {
  std::vector<uint8_t> buf(10U + 64U * 2U + 4U + static_cast<size_t>(lc) * 14U + payload.size(), 0U);
  buf[0] = 'L';
  buf[1] = 'P';
  buf[2] = 'K';
  buf[3] = '2';
  write_le16(&buf[4], cw);
  write_le16(&buf[6], ch);
  buf[8] = lc;
  buf[9] = flags;
  for (int i = 0; i < 64; ++i) {
    write_le16(&buf[10U + static_cast<size_t>(i) * 2U], static_cast<uint16_t>(0x0841U * (i + 1)));
  }
  write_le32(&buf[138U], rle_uncomp_len);
  const size_t table_off = 142U;
  for (uint8_t i = 0U; i < lc; ++i) {
    uint8_t *lp = &buf[table_off + static_cast<size_t>(i) * 14U];
    write_le16(lp + 0, 0U);
    write_le16(lp + 2, 0U);
    write_le16(lp + 4, cw);
    write_le16(lp + 6, ch);
    lp[8] = 0U;
    lp[9] = 0U;
    const uint32_t chunk = (i == 0U) ? rle_uncomp_len : 0U;
    write_le32(lp + 10, chunk);
  }
  const size_t pay_off = table_off + static_cast<size_t>(lc) * 14U;
  if (!payload.empty()) {
    std::memcpy(&buf[pay_off], payload.data(), payload.size());
  }
  return buf;
}

std::vector<uint8_t> rle6_encode_synthetic(const std::vector<uint8_t> &px) {
  std::vector<uint8_t> out;
  out.reserve(px.size() / 2U + 16U);
  const size_t n = px.size();
  size_t i = 0U;
  while (i < n) {
    const uint8_t col = static_cast<uint8_t>(px[i] & 0x3FU);
    size_t run = 1U;
    while (i + run < n && (px[i + run] & 0x3FU) == col && run < 259U) {
      ++run;
    }
    if (run <= 3U) {
      out.push_back(static_cast<uint8_t>(((run - 1U) << 6) | col));
    } else {
      out.push_back(static_cast<uint8_t>((3U << 6) | col));
      out.push_back(static_cast<uint8_t>(run - 4U));
    }
    i += run;
  }
  return out;
}

std::vector<uint8_t> lzss_encode_12_4_synthetic(const std::vector<uint8_t> &data) {
  std::vector<uint8_t> out;
  out.reserve(data.size());
  const size_t n = data.size();
  size_t i = 0U;
  while (i < n) {
    const size_t flag_pos = out.size();
    out.push_back(0U);
    uint8_t flags = 0U;
    for (int bit = 0; bit < 8 && i < n; ++bit) {
      size_t best_dist = 0U;
      size_t best_len = 0U;
      if (i + 3U <= n && i > 0U) {
        const size_t scan_lo = (i > 384U) ? (i - 384U) : 0U;
        const size_t max_len = std::min<size_t>(18U, n - i);
        for (size_t pos = i; pos > scan_lo;) {
          --pos;
          if (data[pos] == data[i] && data[pos + 1U] == data[i + 1U] &&
              data[pos + 2U] == data[i + 2U]) {
            size_t mlen = 3U;
            while (mlen < max_len && data[pos + mlen] == data[i + mlen]) {
              ++mlen;
            }
            if (mlen > best_len) {
              best_len = mlen;
              best_dist = i - pos;
              if (best_len == max_len) break;
            }
          }
        }
      }
      if (best_len >= 3U) {
        flags = static_cast<uint8_t>(flags | static_cast<uint8_t>(1U << bit));
        const uint16_t code =
            static_cast<uint16_t>(((best_dist - 1U) << 4) | (best_len - 3U));
        out.push_back(static_cast<uint8_t>(code & 0xFFU));
        out.push_back(static_cast<uint8_t>((code >> 8) & 0xFFU));
        i += best_len;
      } else {
        out.push_back(data[i]);
        ++i;
      }
    }
    out[flag_pos] = flags;
  }
  return out;
}

// Self-contained in-memory 9-layer 240x240 LZSS-compressed synthetic LPK2 pack exercising:
//   - body layers 0..2, blink 3, mouths 4..5, replace-rect tails 6..8,
//   - 4-level AA comic ink edge indices 58..60, and
//   - dynamic theme_primary collar indices 61..63 (zero external file I/O).
std::vector<uint8_t> build_synthetic_9layer_lpk2() {
  constexpr uint16_t kCw = 240U;
  constexpr uint16_t kCh = 240U;
  constexpr uint8_t kLc = 9U;
  constexpr uint8_t kPackFlags = (1U << 0) | (1U << 1) | (1U << 2);  // VAD_TAIL | THINK_TAIL | LZSS

  struct LayerSpec {
    uint16_t x0;
    uint16_t y0;
    uint16_t w;
    uint16_t h;
    uint8_t flags;
  };
  static constexpr std::array<LayerSpec, kLc> kSpecs = {{
      {44U, 24U, 152U, 192U, 0U},   // 0: listen_body
      {42U, 22U, 156U, 194U, 0U},   // 1: vad_body
      {44U, 20U, 152U, 196U, 0U},   // 2: think_body
      {76U, 66U, 88U, 28U, 0U},     // 3: eyes_blink
      {96U, 102U, 48U, 24U, 0U},    // 4: mouth_oh
      {92U, 100U, 56U, 28U, 0U},    // 5: mouth_ah
      {148U, 120U, 64U, 84U, 1U},   // 6: tail_in (replace rect)
      {148U, 120U, 64U, 84U, 1U},   // 7: tail_mid (replace rect)
      {148U, 120U, 64U, 84U, 1U},   // 8: tail_out (replace rect)
  }};

  std::vector<uint8_t> rle_all;
  std::array<uint32_t, kLc> rle_lens{};
  for (uint8_t li = 0U; li < kLc; ++li) {
    const LayerSpec &sp = kSpecs[li];
    std::vector<uint8_t> px(static_cast<size_t>(sp.w) * static_cast<size_t>(sp.h), 0U);
    const int hw = static_cast<int>(sp.w) / 2;
    const int hh = static_cast<int>(sp.h) / 2;
    const int rx2 = std::max<int>(1, (hw - 2) * (hw - 2));
    const int ry2 = std::max<int>(1, (hh - 2) * (hh - 2));
    for (uint16_t ly = 0U; ly < sp.h; ++ly) {
      const int dy = static_cast<int>(ly) - hh;
      const int cy_abs = static_cast<int>(sp.y0 + ly);
      for (uint16_t lx = 0U; lx < sp.w; ++lx) {
        const int dx = static_cast<int>(lx) - hw + ((li >= 6U) ? (static_cast<int>(li) - 7) * 5 : 0);
        // Normalized squared ellipse radius in Q10 (1024 == boundary)
        const int d_q10 = ((dx * dx * 1024) / rx2) + ((dy * dy * 1024) / ry2);
        if (d_q10 > 1024) continue;
        uint8_t idx = 0U;
        if (d_q10 > 960) {
          idx = 58U;  // kIdxInkAa25
        } else if (d_q10 > 896) {
          idx = 59U;  // kIdxInkAa55
        } else if (d_q10 > 820) {
          idx = 60U;  // kIdxInkAa82
        } else if (li <= 2U && cy_abs >= 122 && cy_abs <= 138) {
          // Dynamic theme_primary collar band (61..63)
          idx = static_cast<uint8_t>(61U + ((lx / 12U + ly / 4U) % 3U));
        } else {
          // Cel-shaded fur / eye / mouth / tail palette runs across slots 1..57
          const uint32_t band = (static_cast<uint32_t>(lx) / 4U) +
                                (static_cast<uint32_t>(ly) * 3U / 2U) +
                                static_cast<uint32_t>(li) * 7U;
          idx = static_cast<uint8_t>(1U + (band % 57U));
        }
        px[static_cast<size_t>(ly) * static_cast<size_t>(sp.w) + static_cast<size_t>(lx)] = idx;
      }
    }
    const std::vector<uint8_t> rle = rle6_encode_synthetic(px);
    rle_lens[li] = static_cast<uint32_t>(rle.size());
    rle_all.insert(rle_all.end(), rle.begin(), rle.end());
  }

  const std::vector<uint8_t> lzss = lzss_encode_12_4_synthetic(rle_all);
  const size_t hdr_bytes = 10U + 64U * 2U + 4U + static_cast<size_t>(kLc) * 14U;
  std::vector<uint8_t> blob(hdr_bytes + lzss.size(), 0U);
  blob[0] = 'L';
  blob[1] = 'P';
  blob[2] = 'K';
  blob[3] = '2';
  write_le16(&blob[4], kCw);
  write_le16(&blob[6], kCh);
  blob[8] = kLc;
  blob[9] = kPackFlags;

  // 64-entry RGB565 palette: 0=transparent, 1..57=cel colors, 58..60=dark ink, 61..63=collar
  write_le16(&blob[10], 0x0000U);
  for (int i = 1; i <= 57; ++i) {
    const uint16_t r5 = static_cast<uint16_t>((i * 5 + 7) & 0x1FU);
    const uint16_t g6 = static_cast<uint16_t>((i * 9 + 15) & 0x3FU);
    const uint16_t b5 = static_cast<uint16_t>((i * 3 + 9) & 0x1FU);
    const uint16_t c565 = static_cast<uint16_t>((r5 << 11) | (g6 << 5) | b5);
    write_le16(&blob[10U + static_cast<size_t>(i) * 2U], (c565 != 0U) ? c565 : 0x4208U);
  }
  for (int idx : {58, 59, 60}) {
    write_le16(&blob[10U + static_cast<size_t>(idx) * 2U], 0x0862U);
  }
  write_le16(&blob[10U + 61U * 2U], 0x3A4AU);
  write_le16(&blob[10U + 62U * 2U], 0x6C73U);
  write_le16(&blob[10U + 63U * 2U], 0x8D56U);

  write_le32(&blob[138U], static_cast<uint32_t>(rle_all.size()));
  for (uint8_t li = 0U; li < kLc; ++li) {
    uint8_t *lp = &blob[142U + static_cast<size_t>(li) * 14U];
    write_le16(lp + 0, kSpecs[li].x0);
    write_le16(lp + 2, kSpecs[li].y0);
    write_le16(lp + 4, kSpecs[li].w);
    write_le16(lp + 6, kSpecs[li].h);
    lp[8] = kSpecs[li].flags;
    lp[9] = 0U;
    write_le32(lp + 10, rle_lens[li]);
  }
  std::memcpy(&blob[hdr_bytes], lzss.data(), lzss.size());
  return blob;
}

}  // namespace

const std::vector<uint8_t> &synthetic_jazzy_lpk2_pack() {
  static const std::vector<uint8_t> kPack = build_synthetic_9layer_lpk2();
  return kPack;
}

namespace {

struct ScopedDynamicJazzyPack {
  ScopedDynamicJazzyPack(const uint8_t *data, size_t len) noexcept {
    auto &vs = latter_core::runtime_state().voice;
    vs.dynamic_lpk2_data = data;
    vs.dynamic_lpk2_len = static_cast<uint32_t>(len);
  }
  ~ScopedDynamicJazzyPack() noexcept {
    auto &vs = latter_core::runtime_state().voice;
    vs.dynamic_lpk2_data = nullptr;
    vs.dynamic_lpk2_len = 0U;
  }
  ScopedDynamicJazzyPack(const ScopedDynamicJazzyPack &) = delete;
  ScopedDynamicJazzyPack &operator=(const ScopedDynamicJazzyPack &) = delete;
};

void test_lpk2_malformed_and_truncated_streams() {
  using namespace latter_ui;
  using namespace latter_ui::va_detail;

  const auto &pack = synthetic_jazzy_lpk2_pack();
  const uint8_t *const jazzy = pack.data();
  const size_t jazzy_sz = pack.size();
  LATTER_CHECK(jazzy != nullptr && jazzy_sz > 400U);
  LATTER_CHECK(validate_and_decode_lpk2_pack(jazzy, jazzy_sz, true));

  // 1. Null / tiny / truncated lengths across every header boundary.
  LATTER_CHECK(!validate_and_decode_lpk2_pack(nullptr, 256U, false));
  LATTER_CHECK(!validate_and_decode_lpk2_pack(jazzy, 0U, false));
  for (size_t len = 1U; len < 142U; ++len) {
    LATTER_CHECK(!validate_and_decode_lpk2_pack(jazzy, len, false));
  }
  for (size_t len = 142U; len < jazzy_sz; len += 17U) {
    LATTER_CHECK(!validate_and_decode_lpk2_pack(jazzy, len, false));
  }

  // 2. Bad magic, zero/oversized dims, invalid layer_count, truncated layer table.
  {
    std::vector<uint8_t> mut(jazzy, jazzy + jazzy_sz);
    mut[3] = '1';
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    mut[3] = '2';

    // cw == 0, ch == 0, cw > 384, ch > 384
    write_le16(&mut[4], 0U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    write_le16(&mut[4], 385U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    write_le16(&mut[4], 240U);
    write_le16(&mut[6], 0U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    write_le16(&mut[6], 385U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    write_le16(&mut[6], 240U);

    // lc == 0 and lc > kMaxLpk2Layers (16)
    mut[8] = 0U;
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    mut[8] = 17U;
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
    mut[8] = 255U;
    LATTER_CHECK(!validate_and_decode_lpk2_pack(mut.data(), mut.size(), false));
  }

  // 3. Layer bounds & rle_len overflow/mismatch checks.
  {
    auto p = make_synthetic_lpk2(16U, 16U, 2U, 0U, 4U, {0x01U, 0x01U, 0x01U, 0x01U});
    // Zero-size layer
    write_le16(&p[142U + 4U], 0U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));
    write_le16(&p[142U + 4U], 16U);

    // x0 + w > cw
    write_le16(&p[142U + 0U], 1U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));
    write_le16(&p[142U + 0U], 0U);

    // y0 + h > ch
    write_le16(&p[142U + 2U], 1U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));
    write_le16(&p[142U + 2U], 0U);

    // uint32 overflow across layer rle_len sums
    write_le32(&p[138U], 0x100U);
    write_le32(&p[142U + 10U], 0xFFFFFFF0U);
    write_le32(&p[142U + 14U + 10U], 0x20U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));

    // rle_uncomp_len == 0 and > 256 KB
    write_le32(&p[138U], 0U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));
    write_le32(&p[138U], 256U * 1024U + 1U);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p.data(), p.size(), false));
  }

  // 4. LZSS (kPackFlagLzss = 4U) bad backreference & truncation tests.
  {
    constexpr uint8_t kLzssFlag = 1U << 2;
    // dist = 1 > wr (0) on first token
    const std::vector<uint8_t> lzss_dist0{0x01U, 0x00U, 0x00U};
    auto p0 = make_synthetic_lpk2(4U, 4U, 1U, kLzssFlag, 4U, lzss_dist0);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p0.data(), p0.size(), false));

    // dist > wr after 1 literal (wr=1, backreference asks for dist=16)
    const std::vector<uint8_t> lzss_dist_oob{0x02U, 0x41U, 0xF0U, 0x00U};
    auto p1 = make_synthetic_lpk2(4U, 4U, 1U, kLzssFlag, 4U, lzss_dist_oob);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p1.data(), p1.size(), false));

    // Truncated 16-bit backreference pair (bit 1 = 1, only 1 byte follows)
    const std::vector<uint8_t> lzss_trunc{0x02U, 0x41U, 0x00U};
    auto p2 = make_synthetic_lpk2(4U, 4U, 1U, kLzssFlag, 4U, lzss_trunc);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p2.data(), p2.size(), false));

    // Truncated literal after flag byte
    const std::vector<uint8_t> lzss_lit_trunc{0x00U};
    auto p3 = make_synthetic_lpk2(4U, 4U, 1U, kLzssFlag, 4U, lzss_lit_trunc);
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p3.data(), p3.size(), false));

    // Valid LZSS (1 literal 0x41 + backreference dist=1, len=3 -> "AAAA", expected_len=4)
    const std::vector<uint8_t> lzss_ok{0x02U, 0x41U, 0x00U, 0x00U};
    auto p_ok = make_synthetic_lpk2(4U, 4U, 1U, kLzssFlag, 4U, lzss_ok);
    LATTER_CHECK(validate_and_decode_lpk2_pack(p_ok.data(), p_ok.size(), false));
  }

  // 5. RLE6 malformed payload checks (missing ext byte, truncated stream, clamped overflow).
  {
    // 1x4 layer (4 pixels): code=3 (0xC0) without ext byte -> fail
    auto p_ext = make_synthetic_lpk2(2U, 2U, 1U, 0U, 1U, {0xC1U});
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p_ext.data(), p_ext.size(), true));

    // 2x2 layer expecting 4 pixels, stream only gives 2 pixels -> fail
    auto p_short = make_synthetic_lpk2(2U, 2U, 1U, 0U, 1U, {0x41U});  // code=1 -> run=2
    LATTER_CHECK(!validate_and_decode_lpk2_pack(p_short.data(), p_short.size(), true));

    // 2x2 layer, single long run exceeding 4 pixels (code=3, ext=20 -> run=24) -> cleanly clamps to 4 px
    auto p_over = make_synthetic_lpk2(2U, 2U, 1U, 0U, 2U, {0xC2U, 20U});
    LATTER_CHECK(validate_and_decode_lpk2_pack(p_over.data(), p_over.size(), true));
  }

  // 6. Cache poisoning check: failed load after valid Jazzy load must never corrupt next Jazzy reload.
  {
    LATTER_CHECK(validate_and_decode_lpk2_pack(jazzy, jazzy_sz, true));
    std::vector<uint8_t> bad_lzss(jazzy, jazzy + jazzy_sz);
    // Corrupt inside compressed payload near end
    bad_lzss[jazzy_sz - 12U] ^= 0xFFU;
    bad_lzss[jazzy_sz - 11U] = 0x00U;
    // Truncate by 1 byte so LZSS/length cannot accidentally validate
    LATTER_CHECK(!validate_and_decode_lpk2_pack(bad_lzss.data(), 180U, false));
    LATTER_CHECK(validate_and_decode_lpk2_pack(jazzy, jazzy_sz, true));
  }
}

void test_lpk2_prng_fuzz_1500_cases() {
  using namespace latter_ui;
  using namespace latter_ui::va_detail;

  const auto &pack = synthetic_jazzy_lpk2_pack();
  const uint8_t *const jazzy = pack.data();
  const size_t jazzy_sz = pack.size();
  HostSurfaceFixture fix{};
  VaRenderCtx vc{};
  vc.cx = SCREEN_CX;
  vc.cy = SCREEN_CY;
  vc.now_ms = 64000U;
  vc.va_t = 1.5f;
  vc.va_scale = 1.0f;
  vc.theme_primary = UiColor{0x5A, 0x9C, 0xC8};

  XorShift32 rng{};
  std::vector<uint8_t> fuzz_buf;
  uint32_t valid_count = 0U;
  uint32_t invalid_count = 0U;

  for (int iter = 0; iter < 1500; ++iter) {
    fuzz_buf.assign(jazzy, jazzy + jazzy_sz);
    const uint32_t mode = rng.next() % 5U;
    if (mode == 0U) {
      // Random truncation including header & mid-stream cuts
      const size_t cut = static_cast<size_t>(rng.next() % static_cast<uint32_t>(jazzy_sz));
      fuzz_buf.resize(cut);
    } else if (mode == 1U) {
      // Corrupt header bytes [0..142]
      const int n = 1 + static_cast<int>(rng.next() % 4U);
      for (int k = 0; k < n; ++k) {
        fuzz_buf[rng.next() % 142U] = static_cast<uint8_t>(rng.next() & 0xFFU);
      }
    } else if (mode == 2U) {
      // Corrupt layer table [142 .. 142 + 9*14]
      const size_t start = 142U;
      const size_t span = std::min<size_t>(9U * 14U, fuzz_buf.size() - start);
      const int n = 1 + static_cast<int>(rng.next() % 6U);
      for (int k = 0; k < n; ++k) {
        fuzz_buf[start + (rng.next() % span)] ^= static_cast<uint8_t>(1U + (rng.next() % 255U));
      }
    } else if (mode == 3U) {
      // Corrupt compressed LZSS / RLE payload
      const size_t pay = 142U + 9U * 14U;
      const size_t span = (fuzz_buf.size() > pay) ? (fuzz_buf.size() - pay) : 1U;
      const int n = 1 + static_cast<int>(rng.next() % 12U);
      for (int k = 0; k < n; ++k) {
        fuzz_buf[pay + (rng.next() % span)] ^= static_cast<uint8_t>(rng.next() & 0xFFU);
      }
    } else {
      // Random unaligned buffer with fuzz garbage appended or zero-byte header mutations
      const size_t rand_len = rng.next() % 600U;
      fuzz_buf.resize(rand_len);
      for (size_t i = 0; i < rand_len; ++i) {
        fuzz_buf[i] = static_cast<uint8_t>(rng.next() & 0xFFU);
      }
    }

    const bool ok = validate_and_decode_lpk2_pack(fuzz_buf.data(), fuzz_buf.size(), true);
    if (ok) ++valid_count;
    else ++invalid_count;

    if ((iter % 25) == 0) {
      fix.fill(0U);
      render_va_character_pack(fix.surf, vc, fuzz_buf.data(), fuzz_buf.size());
    }
  }
  LATTER_CHECK(invalid_count >= 750U && (valid_count + invalid_count) == 1500U);

  // Verify clean recovery with streamed Jazzy asset after 1,500 fuzz iterations.
  {
    ScopedDynamicJazzyPack guard(jazzy, jazzy_sz);
    fix.fill(0U);
    vc.gap_reset = true;
    LATTER_CHECK(render_va_jazzy(fix.surf, vc));
    size_t nz = 0U;
    for (uint16_t px : fix.pixels) {
      if (px != 0U) ++nz;
    }
    LATTER_CHECK(nz > 64U);
  }
  LATTER_CHECK(latter_core::runtime_state().voice.dynamic_lpk2_data == nullptr);
  LATTER_CHECK(latter_core::runtime_state().voice.dynamic_lpk2_len == 0U);
}

void test_jazzy_stream_states_and_nebula_fallback() {
  using namespace latter_ui;
  using namespace latter_ui::va_detail;
  using namespace latter_core;

  auto &vs = runtime_state().voice;
  vs.dynamic_lpk2_data = nullptr;
  vs.dynamic_lpk2_len = 0U;

  HostSurfaceFixture fix{};
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
  frame_base_begin();

  VaRenderCtx vc{};
  vc.cx = SCREEN_CX;
  vc.cy = SCREEN_CY;
  vc.now_ms = 65000U;
  vc.va_t = 0.8f;
  vc.va_scale = static_cast<float>(SCREEN_MIN_DIM) / 466.0f;
  vc.theme_primary = UiColor{0x5A, 0x9C, 0xC8};

  // 1. Null or zero-length dynamic LPK2 returns false from render_va_jazzy / render_va_character_pack.
  LATTER_CHECK(!render_va_character_pack(fix.surf, vc, nullptr, 0U));
  LATTER_CHECK(!render_va_jazzy(fix.surf, vc));

  // 2. Voice Assistant overlay with profile "jazzy" gracefully falls back to "nebula" when unseeded.
  SystemTakeoverState st{};
  st.cx = SCREEN_CX;
  st.cy = SCREEN_CY;
  st.now_ms = 66000U;
  st.va_active = true;
  st.va_status_text = "Listening...";
  st.va_visual_profile_opt = "jazzy";
  st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
  st.col_white = UiColor{255, 255, 255};
  st.col_solaris_gold = UiColor{255, 220, 30};

  fix.fill(0U);
  render_voice_assistant_overlay(fix.surf, st);
  size_t nz_null = 0U;
  for (uint16_t px : fix.pixels) {
    if (px != 0U) ++nz_null;
  }
  LATTER_CHECK(nz_null > 64U);

  const auto &pack = synthetic_jazzy_lpk2_pack();
  vs.dynamic_lpk2_data = pack.data();
  vs.dynamic_lpk2_len = 0U;
  fix.fill(0U);
  st.now_ms = 66100U;
  render_voice_assistant_overlay(fix.surf, st);
  size_t nz_empty = 0U;
  for (uint16_t px : fix.pixels) {
    if (px != 0U) ++nz_empty;
  }
  LATTER_CHECK(nz_empty > 64U);
  vs.dynamic_lpk2_data = nullptr;

  // 3. Seeded 9-layer synthetic pack renders across Listening/Blink, VAD, Thinking, and Speaking
  //    and dynamically re-tints collar slots 61..63 when theme_primary changes.
  {
    ScopedDynamicJazzyPack guard(pack.data(), pack.size());
    std::vector<uint16_t> snap_blue;
    for (int phase = 0; phase < 4; ++phase) {
      fix.fill(0U);
      st.now_ms = 67000U + static_cast<uint32_t>(phase) * 80U;
      st.va_vad_active = (phase == 1);
      st.va_tts_received = (phase == 3);
      st.va_status_text = (phase == 2) ? "Thinking..." : ((phase == 3) ? "Responding..." : "Listening...");
      st.theme_primary = UiColor{0x38, 0x8E, 0xD8};
      render_voice_assistant_overlay(fix.surf, st);
      size_t nz = 0U;
      for (uint16_t px : fix.pixels) {
        if (px != 0U) ++nz;
      }
      LATTER_CHECK(nz > 64U);
      if (phase == 0) snap_blue = fix.pixels;
    }

    // Re-render Listening with a contrasting coral theme_primary and verify dynamic collar update.
    fix.fill(0U);
    st.now_ms = 68000U;
    st.va_vad_active = false;
    st.va_tts_received = false;
    st.va_status_text = "Listening...";
    st.theme_primary = UiColor{0xE8, 0x52, 0x3A};
    render_voice_assistant_overlay(fix.surf, st);
    LATTER_CHECK(fix.pixels != snap_blue);
  }

  LATTER_CHECK(vs.dynamic_lpk2_data == nullptr && vs.dynamic_lpk2_len == 0U);
}

#if LATTER_FB_PPA
void test_ppa_partial_y_band_srm() {
  using namespace latter_ui;
  using namespace latter_core;

  const auto &pack = synthetic_jazzy_lpk2_pack();
  ScopedDynamicJazzyPack guard(pack.data(), pack.size());

  const size_t fb_px = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H);
  auto *fb = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px, sizeof(uint16_t)));
  LATTER_CHECK(fb != nullptr);
  Rgb565Surface surf = bind_host_surface(fb, SCREEN_W, SCREEN_H, 1);

  SystemTakeoverState st{};
  st.cx = SCREEN_CX;
  st.cy = SCREEN_CY;
  st.now_ms = 90000U;
  st.va_active = true;
  st.va_status_text = "Responding...";
  st.va_tts_received = true;
  st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
  st.col_white = UiColor{255, 255, 255};
  st.col_solaris_gold = UiColor{255, 220, 30};

  // 1. Rim Aura on 4px-aligned partial Y-band [0, band_h - 1]
  const int rim_band_h = ((SCREEN_H / 2) / 4) * 4;
  if (rim_band_h >= 16 && rim_band_h < SCREEN_H) {
    reset_clip_rect();
    set_clip_y_band(0, rim_band_h - 1);
    std::fill_n(fb, fb_px, uint16_t{0U});
    ppa_host_mock_reset();
    st.va_visual_profile_opt = "rim_aura";
    render_voice_assistant_overlay(surf, st);
    LATTER_CHECK(ppa_host_mock_stats().srm_calls > 0U &&
                 ppa_host_mock_stats().m2c_unaligned_calls == 0U);
  }

  // 2. Nebula & Solaris sliced cleanly across [0, SCREEN_CY - 1] (exact N/2 integer source-row step)
  for (const char *prof : {"nebula", "solaris"}) {
    reset_clip_rect();
    set_clip_y_band(0, SCREEN_CY - 1);
    std::fill_n(fb, fb_px, uint16_t{0U});
    ppa_host_mock_reset();
    st.now_ms += 60U;
    st.va_visual_profile_opt = prof;
    render_voice_assistant_overlay(surf, st);
    LATTER_CHECK(ppa_host_mock_stats().srm_calls > 0U &&
                 ppa_host_mock_stats().m2c_unaligned_calls == 0U);
  }

  // 3. Jazzy inside partial Y-band [2, SCREEN_H - 3] (cy0 != 0 && cy1 != SCREEN_H - 1)
  if (SCREEN_H >= 64) {
    reset_clip_rect();
    set_clip_y_band(2, SCREEN_H - 3);
    std::fill_n(fb, fb_px, uint16_t{0U});
    ppa_host_mock_reset();
    st.now_ms += 60U;
    st.va_visual_profile_opt = "jazzy";
    render_voice_assistant_overlay(surf, st);
    LATTER_CHECK(ppa_host_mock_stats().srm_calls > 0U &&
                 ppa_host_mock_stats().m2c_unaligned_calls == 0U);
  }

  // 4. Screensaver coarse field (Prism Silk) on div_y-aligned partial Y-band [0, SCREEN_H / 2 - 1]
  if ((SCREEN_H % 120) == 0 && (SCREEN_H % 72) == 0) {
    UiFrameContext ctx{};
    ctx.cx = SCREEN_CX;
    ctx.cy = SCREEN_CY;
    ctx.now_ms = 91000U;
    st.screensaver_style_opt = "prism_silk";
    reset_clip_rect();
    set_clip_y_band(0, (SCREEN_H / 2) - 1);
    std::fill_n(fb, fb_px, uint16_t{0U});
    ppa_host_mock_reset();
    render_docked_screensaver(surf, ctx, st);
    LATTER_CHECK(ppa_host_mock_stats().srm_calls > 0U &&
                 ppa_host_mock_stats().m2c_unaligned_calls == 0U);
  }

  reset_clip_y_band();
  evict_registered_psram_caches();
  ui_psram_free(fb);
}
#endif

void test_psram_eviction_and_backdrop_luma_cache() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
  frame_base_begin();

  // Exercise VA Bloom, Rim Aura, and Jazzy caches, then run tiered & full eviction.
  {
    const auto &pack = synthetic_jazzy_lpk2_pack();
    ScopedDynamicJazzyPack guard(pack.data(), pack.size());
    for (const char *prof : {"bloom", "rim_aura", "jazzy"}) {
      fix.fill(0U);
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = 70000U;
      st.va_active = true;
      st.va_status_text = "Listening...";
      st.va_visual_profile_opt = prof;
      st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      render_voice_assistant_overlay(fix.surf, st);
    }
  }
  evict_heavy_psram_caches();
  evict_registered_psram_caches();

  // Re-render Bloom & Rim Aura cleanly after total PSRAM eviction.
  for (const char *prof : {"bloom", "rim_aura"}) {
    fix.fill(0U);
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = 71000U;
    st.va_active = true;
    st.va_status_text = "Responding...";
    st.va_tts_received = true;
    st.va_visual_profile_opt = prof;
    st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};
    render_voice_assistant_overlay(fix.surf, st);
    size_t nz = 0U;
    for (uint16_t px : fix.pixels) {
      if (px != 0U) ++nz;
    }
    LATTER_CHECK(nz > 32U);
  }

  // Verify 8-strip backdrop_strip_luma_at caching & invalidation.
  fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
  reset_clip_y_band();
  backdrop_active() = true;
  const uint16_t dark_hw = encode_hw_rgb565(UiColor{16, 18, 22});
  const uint16_t bright_hw = encode_hw_rgb565(UiColor{220, 230, 240});
  const int mid_y = SCREEN_H / 2;
  for (int y = 0; y < SCREEN_H; ++y) {
    const uint16_t c = (y < mid_y) ? dark_hw : bright_hw;
    std::fill_n(fix.pixels.data() + static_cast<size_t>(y) * SCREEN_W, SCREEN_W, c);
  }
  invalidate_backdrop_strip_luma_cache();
  const uint8_t top_lum = backdrop_strip_luma_at(10);
  const uint8_t bot_lum = backdrop_strip_luma_at(SCREEN_H - 12);
  LATTER_CHECK(top_lum < 45U && bot_lum > 180U);

  // Overwrite top strip pixels with bright color WITHOUT invalidating -> cached value stays low.
  std::fill_n(fix.pixels.data(), static_cast<size_t>(mid_y) * SCREEN_W, bright_hw);
  LATTER_CHECK(backdrop_strip_luma_at(10) == top_lum);

  // After invalidating, top strip refreshes to bright luminance.
  invalidate_backdrop_strip_luma_cache();
  LATTER_CHECK(backdrop_strip_luma_at(10) > 180U);
  backdrop_active() = false;
  evict_registered_psram_caches();

  // Bounded-range VA fast trig helpers (va_fast_sin_b / va_fast_cos_b / va_fast_sincos_b)
  // match std::sin/cos within 2.5e-4 across [-3000..+3000] rad (zero fmod/floor branches).
  for (int i = -600; i <= 600; ++i) {
    const float rad = static_cast<float>(i) * 5.0f;
    const float fs = va_detail::va_fast_sin_b(rad);
    const float fc = va_detail::va_fast_cos_b(rad);
    float sc_s = 0.0f, sc_c = 0.0f;
    va_detail::va_fast_sincos_b(rad, sc_s, sc_c);
    LATTER_CHECK(std::fabs(fs - sc_s) < 1e-6f);
    LATTER_CHECK(std::fabs(fc - sc_c) < 1e-6f);
    LATTER_CHECK(std::fabs(fs - std::sin(rad)) < 2.5e-4f);
    LATTER_CHECK(std::fabs(fc - std::cos(rad)) < 2.5e-4f);
  }
}

}  // namespace

void run_lpk2_fuzz_tests() {
  test_lpk2_malformed_and_truncated_streams();
  test_lpk2_prng_fuzz_1500_cases();
  test_jazzy_stream_states_and_nebula_fallback();
  test_psram_eviction_and_backdrop_luma_cache();
#if LATTER_FB_PPA
  test_ppa_partial_y_band_srm();
#endif
}

}  // namespace latter_test

#ifdef LATTER_PPA_STANDALONE_MAIN
int main() {
  using namespace latter_ui;
  using namespace latter_core;
  using namespace latter_test;

  latter_test::run_lpk2_fuzz_tests();

  ppa_host_mock_reset();
  const PpaHostMockStats s0 = ppa_host_mock_stats();
  LATTER_CHECK(s0.active);

  // Allocate aligned PSRAM-style framebuffer on host so P4 PPA alignment checks pass.
  const size_t fb_px = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H);
  auto *fb = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px, sizeof(uint16_t)));
  LATTER_CHECK(fb != nullptr);
  Rgb565Surface surf = bind_host_surface(fb, SCREEN_W, SCREEN_H, 1);
  reset_clip_y_band();

  // 1. Test ppa_srm_scale_rgb565 across DIRECT_ALIGNED (odd y0 full-width), OFFSET_FB, and STAGED.
  {
    const int src_w = 180, src_h = 180;
    auto *src = static_cast<uint16_t *>(ui_psram_aligned_calloc(static_cast<size_t>(src_w) * src_h, sizeof(uint16_t)));
    LATTER_CHECK(src != nullptr);
    const uint16_t test_px = encode_hw_rgb565(UiColor{48, 192, 96});
    std::fill_n(src, static_cast<size_t>(src_w) * src_h, test_px);

    // Direct aligned full-width with dst_y0 = 1 (tests cache-line writeback even when dst_w == out_pic_w)
    ppa_host_mock_reset();
    std::fill_n(fb, fb_px, uint16_t{0U});
    LATTER_CHECK(ppa_srm_scale_rgb565(fb, SCREEN_W, 0, 1, SCREEN_W, SCREEN_H - 1,
                                      src, src_w, src_h, 0, 0, src_w, src_h, true));
    const PpaHostMockStats st1 = ppa_host_mock_stats();
    LATTER_CHECK(st1.srm_calls == 1U && st1.writeback_calls >= 2U && st1.invalidate_calls >= 1U);
    LATTER_CHECK(fb[static_cast<size_t>(1) * SCREEN_W + 10U] == test_px);

    // Offset FB mode (shift dst_fb + 16 pixels = +32B)
    ppa_host_mock_reset();
    std::fill_n(fb, fb_px, uint16_t{0U});
    LATTER_CHECK(ppa_srm_scale_rgb565(fb + 16, SCREEN_W, 32, 8, 360, 360,
                                      src, src_w, src_h, 0, 0, src_w, src_h, false));
    LATTER_CHECK(ppa_host_mock_stats().srm_calls == 1U);
    LATTER_CHECK((fb + 16)[static_cast<size_t>(8) * SCREEN_W + 32U] == test_px);

    // Staged mode (dst_x0 < pad_px)
    ppa_host_mock_reset();
    std::fill_n(fb, fb_px, uint16_t{0U});
    LATTER_CHECK(ppa_srm_scale_rgb565(fb + 16, SCREEN_W, 4, 4, 240, 240,
                                      src, src_w, src_h, 0, 0, src_w, src_h, false));
    LATTER_CHECK(ppa_host_mock_stats().srm_calls == 1U);
    LATTER_CHECK((fb + 16)[static_cast<size_t>(4) * SCREEN_W + 4U] == test_px);

    // Invalid bounds return false cleanly
    LATTER_CHECK(!ppa_srm_scale_rgb565(fb, SCREEN_W, 0, 0, 0, 100, src, src_w, src_h, 0, 0, src_w, src_h));
    LATTER_CHECK(!ppa_srm_scale_rgb565(src, src_w, 0, 0, src_w, src_h, src, src_w, src_h, 0, 0, src_w, src_h));

    ui_psram_free(src);
  }

  // 2. Test ppa_blend_uniform_dim_rgb565 & ppa_blend_row_dim_rgb565 cache writeback + blending.
  {
    const uint16_t bright = encode_hw_rgb565(UiColor{240, 240, 240});
    std::fill_n(fb, fb_px, bright);
    ppa_host_mock_reset();
    LATTER_CHECK(ppa_blend_uniform_dim_rgb565(fb, fb, SCREEN_W, SCREEN_H, 128));
    const PpaHostMockStats su = ppa_host_mock_stats();
    LATTER_CHECK(su.blend_calls == 1U && su.writeback_calls >= 1U && su.invalidate_calls >= 1U);
    LATTER_CHECK(fb[10U] != bright && fb[10U] != 0U);

    std::vector<uint8_t> row_alpha(static_cast<size_t>(SCREEN_H), 0U);
    for (int y = 0; y < SCREEN_H; ++y) {
      row_alpha[static_cast<size_t>(y)] = (y < SCREEN_H / 2) ? 0U : 220U;
    }
    std::fill_n(fb, fb_px, bright);
    ppa_host_mock_reset();
    LATTER_CHECK(ppa_blend_row_dim_rgb565(fb, fb, SCREEN_W, SCREEN_H, row_alpha.data(), 0x1234U));
    const PpaHostMockStats sr = ppa_host_mock_stats();
    LATTER_CHECK(sr.blend_calls == 1U && sr.writeback_calls >= 2U && sr.invalidate_calls >= 1U &&
                 sr.m2c_unaligned_calls == 0U);
    LATTER_CHECK(fb[10U] == bright);
    LATTER_CHECK(fb[static_cast<size_t>(SCREEN_H - 10) * SCREEN_W + 10U] < bright);

    // 2b. Unaligned phase-matched buffers (rem=28 mod 64, matching MIPI-DSI phase-allocated ArtCanvasCache):
    // must accelerate the aligned interior via PPA Blend with zero unaligned M2C calls and dim head/tail on CPU.
    auto *raw_unaligned = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px + 32U, sizeof(uint16_t)));
    auto *raw_phase_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px + 32U, sizeof(uint16_t)));
    LATTER_CHECK(raw_unaligned != nullptr && raw_phase_src != nullptr);
    uint16_t *const unaligned_dst = raw_unaligned + 14U;  // +28 bytes (rem=28 mod 64, head_px=18)
    uint16_t *const phased_src = raw_phase_src + 14U;     // matching rem=28 phase
    std::fill_n(unaligned_dst, fb_px, bright);
    std::fill_n(phased_src, fb_px, bright);

    // In-place uniform dim on rem=28 buffer
    ppa_host_mock_reset();
    LATTER_CHECK(ppa_blend_uniform_dim_rgb565(unaligned_dst, unaligned_dst, SCREEN_W, SCREEN_H, 128));
    const PpaHostMockStats su_un = ppa_host_mock_stats();
    LATTER_CHECK(su_un.blend_calls == 1U && su_un.m2c_unaligned_calls == 0U && su_un.writeback_calls >= 3U);
    LATTER_CHECK(unaligned_dst[0U] != bright && unaligned_dst[0U] != 0U);           // head
    LATTER_CHECK(unaligned_dst[17U] != bright && unaligned_dst[17U] != 0U);         // last head px
    LATTER_CHECK(unaligned_dst[18U] != bright && unaligned_dst[18U] != 0U);         // first interior px
    LATTER_CHECK(unaligned_dst[fb_px / 2U] != bright && unaligned_dst[fb_px / 2U] != 0U);
    LATTER_CHECK(unaligned_dst[fb_px - 1U] != bright && unaligned_dst[fb_px - 1U] != 0U);  // tail

    // Out-of-place phase-matched uniform dim & phase-mismatch rejection
    std::fill_n(unaligned_dst, fb_px, uint16_t{0U});
    ppa_host_mock_reset();
    LATTER_CHECK(ppa_blend_uniform_dim_rgb565(unaligned_dst, phased_src, SCREEN_W, SCREEN_H, 128));
    LATTER_CHECK(ppa_host_mock_stats().blend_calls == 1U && ppa_host_mock_stats().m2c_unaligned_calls == 0U);
    LATTER_CHECK(unaligned_dst[0U] != 0U && unaligned_dst[fb_px - 1U] != 0U);
    LATTER_CHECK(!ppa_blend_uniform_dim_rgb565(unaligned_dst, raw_phase_src, SCREEN_W, SCREEN_H, 128));

    // In-place row dim on rem=28 buffer (row 0 alpha=0 stays bright across head + interior, tail row dimmed)
    std::fill_n(unaligned_dst, fb_px, bright);
    ppa_host_mock_reset();
    LATTER_CHECK(ppa_blend_row_dim_rgb565(unaligned_dst, unaligned_dst, SCREEN_W, SCREEN_H, row_alpha.data(), 0x1234U));
    const PpaHostMockStats sr_un = ppa_host_mock_stats();
    LATTER_CHECK(sr_un.blend_calls == 1U && sr_un.m2c_unaligned_calls == 0U && sr_un.writeback_calls >= 3U);
    LATTER_CHECK(unaligned_dst[0U] == bright && unaligned_dst[17U] == bright && unaligned_dst[18U] == bright);
    LATTER_CHECK(unaligned_dst[fb_px - 1U] < bright && unaligned_dst[fb_px - 1U] != 0U);

    // End-to-end phase-aligned ArtCanvasCache misses on unaligned rem=28 fb (2x PPA scale + uniform & row dim)
    const int half_w = SCREEN_W / 2;
    const int half_h = SCREEN_H / 2;
    auto *art_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(
        static_cast<size_t>(half_w) * static_cast<size_t>(half_h), sizeof(uint16_t)));
    LATTER_CHECK(art_src != nullptr);
    std::fill_n(art_src, static_cast<size_t>(half_w) * static_cast<size_t>(half_h), bright);
    art_canvas_drop_all();
    Rgb565Surface unaligned_surf = bind_host_surface(unaligned_dst, SCREEN_W, SCREEN_H, 1);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::MUSIC, 0, 0U, true);
    frame_base_begin();
    ppa_host_mock_reset();
    LATTER_CHECK(render_album_art_canvas_view(
        unaligned_surf, ArtImageView{art_src, half_w, half_h}, SCREEN_CX,
        false, false, true, false, kArtDimMusicHud));
    const PpaHostMockStats sa_un = ppa_host_mock_stats();
    LATTER_CHECK(sa_un.srm_calls >= 1U && sa_un.blend_calls >= 1U && sa_un.m2c_unaligned_calls == 0U);
    ppa_host_mock_reset();
    LATTER_CHECK(render_album_art_canvas_view(
        unaligned_surf, ArtImageView{art_src, half_w, half_h}, SCREEN_CX,
        false, false, false, true, kArtDimMusicHud));
    const PpaHostMockStats sa_scrim = ppa_host_mock_stats();
    LATTER_CHECK(sa_scrim.srm_calls >= 1U && sa_scrim.blend_calls >= 1U && sa_scrim.m2c_unaligned_calls == 0U);
    art_canvas_drop_all();
    surf = bind_host_surface(fb, SCREEN_W, SCREEN_H, 1);
    dirty_band() = DirtyBandTracker{};
    frame_base_begin();

    ui_psram_free(art_src);
    ui_psram_free(raw_phase_src);
    ui_psram_free(raw_unaligned);
  }

  // 3. Test async PPA fb_clear lifecycle + adaptive glass blend rect + VA Rim Aura / Jazzy PPA paths.
  {
    int dummy_owner = 1;
    ppa_host_mock_reset();
    fb_clear_bind_raw(&dummy_owner, fb);
    const UiColor base_c{18, 28, 42};
    const uint16_t base_hw = encode_hw_rgb565(base_c);
    frame_base(surf, base_c);
    fb_clear_frame_end();
    fb_clear_after_update();
    fb_clear_wait();
    LATTER_CHECK(fb_clear_consume(base_hw));
    LATTER_CHECK(ppa_host_mock_stats().fill_calls == 1U);
    LATTER_CHECK(fb[fb_px / 2U] == base_hw);

    // Glass rect via PPA
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
    fill_round_rect_glass(surf, 60, 60, 240, 120, 18.0f, UiColor{80, 130, 180}, 120, 96, 0);
    LATTER_CHECK(ppa_host_mock_stats().blend_calls >= 1U);

    // Rim Aura & Jazzy over PPA SRM
    {
      const auto &pack = synthetic_jazzy_lpk2_pack();
      ScopedDynamicJazzyPack guard(pack.data(), pack.size());
      ppa_host_mock_reset();
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = 80000U;
      st.va_active = true;
      st.va_status_text = "Responding...";
      st.va_tts_received = true;
      st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      for (const char *prof : {"rim_aura", "jazzy"}) {
        std::fill_n(fb, fb_px, uint16_t{0U});
        st.va_visual_profile_opt = prof;
        render_voice_assistant_overlay(surf, st);
      }
      LATTER_CHECK(ppa_host_mock_stats().srm_calls >= 2U);
    }
    fb_clear_bind_raw(nullptr, nullptr);
  }

  // 4. Wave 4 (A1 + B4): Unaligned PSRAM cache-line M2C safety (zero unaligned M2C + sentinels preserved)
  //    and speculative between-frames fb_clear_start() gating.
  {
    const uint16_t kSentinel = 0xA55AU;
    auto *pad_fb = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px + 64U, sizeof(uint16_t)));
    LATTER_CHECK(pad_fb != nullptr);
    std::fill_n(pad_fb, fb_px + 64U, kSentinel);
    ppa_host_mock_reset();

    // Unaligned sub-span inside pad_fb: must writeback partial edge cache lines and never issue unaligned M2C
    ui_psram_cache_invalidate(pad_fb + 16, 4096U);
    LATTER_CHECK(ppa_host_mock_stats().m2c_unaligned_calls == 0U);
    for (int i = 0; i < 16; ++i) {
      LATTER_CHECK(pad_fb[static_cast<size_t>(i)] == kSentinel);
    }

    // Unaligned render_album_art_canvas_view via PPA: leading & trailing sentinels untouched,
    // zero unaligned M2C, and un-dimmed IPS-graded pixels mirrored cleanly into unaligned fb.
    const int art_w = 128;
    const int art_h = 128;
    auto *art_px = static_cast<uint16_t *>(ui_psram_calloc(static_cast<size_t>(art_w * art_h), sizeof(uint16_t)));
    LATTER_CHECK(art_px != nullptr);
    const uint16_t art_raw = encode_hw_rgb565_unmapped(UiColor{40, 180, 220});
    std::fill_n(art_px, static_cast<size_t>(art_w * art_h), art_raw);
    ArtImageView av{art_px, art_w, art_h};
    ppa_host_mock_reset();
    Rgb565Surface unaligned_surf = bind_host_surface(pad_fb + 16, SCREEN_W, SCREEN_H, 1);
    frame_base_begin();
    art_canvas_drop_all();
    LATTER_CHECK(render_album_art_canvas_view(unaligned_surf, av, SCREEN_CX, false, false, false, false, 0));
    LATTER_CHECK(ppa_host_mock_stats().m2c_unaligned_calls == 0U);
    LATTER_CHECK(pad_fb[16U + fb_px / 2U] == map_panel_rgb565(art_raw));
    for (int i = 0; i < 16; ++i) {
      LATTER_CHECK(pad_fb[static_cast<size_t>(i)] == kSentinel);
      LATTER_CHECK(pad_fb[16U + fb_px + static_cast<size_t>(i)] == kSentinel);
    }
    art_canvas_drop_all();
    ui_psram_free(art_px);
    ui_psram_free(pad_fb);
    surf = bind_host_surface(fb, SCREEN_W, SCREEN_H, 1);

    // 5. P4 IPS pre-scale art grading cache: grades smaller source (half-res -> full-res) before
    //    PPA SRM + Blend, reuses across dim/scrim modes, and invalidates on pixel change.
    {
      const int sw = SCREEN_W / 2;
      const int sh = SCREEN_H / 2;
      auto *src_px = static_cast<uint16_t *>(ui_psram_aligned_calloc(static_cast<size_t>(sw * sh), sizeof(uint16_t)));
      LATTER_CHECK(src_px != nullptr);
      const uint16_t raw_cyan = encode_hw_rgb565_unmapped(UiColor{40, 175, 225});
      const uint16_t expected_cyan = map_panel_rgb565(raw_cyan);
#if LATTER_PANEL_IPS
      LATTER_CHECK(expected_cyan != raw_cyan);
#endif
      std::fill_n(src_px, static_cast<size_t>(sw * sh), raw_cyan);
      ArtImageView sv{src_px, sw, sh};

      art_canvas_drop_all();
      std::fill_n(fb, fb_px, uint16_t{0U});
      ppa_host_mock_reset();
      frame_base_begin();
      LATTER_CHECK(render_album_art_canvas_view(surf, sv, SCREEN_CX, false, false, false, false, 0));
      LATTER_CHECK(ppa_host_mock_stats().srm_calls >= 1U);
      LATTER_CHECK(ppa_host_mock_stats().blend_calls >= 1U);
      LATTER_CHECK(ppa_host_mock_stats().m2c_unaligned_calls == 0U);
      LATTER_CHECK(fb[fb_px / 2U] == expected_cyan);

      // Subsequent dim/scrim transitions reuse the pre-graded source over hardware PPA SRM + Blend.
      for (int dim : {kArtDimMusicHud, kArtDimMenu, kArtDimLyrics}) {
        std::fill_n(fb, fb_px, uint16_t{0U});
        ppa_host_mock_reset();
        frame_base_begin();
        LATTER_CHECK(render_album_art_canvas_view(surf, sv, SCREEN_CX, false, false, true, true, dim));
        LATTER_CHECK(ppa_host_mock_stats().srm_calls >= 1U);
        LATTER_CHECK(ppa_host_mock_stats().blend_calls >= 1U);
        LATTER_CHECK(ppa_host_mock_stats().m2c_unaligned_calls == 0U);
        const uint16_t got = fb[fb_px / 2U];
        LATTER_CHECK(got != 0U && got != expected_cyan);
      }

      // Mutating pixels at the same pointer invalidates via art_sample_hash() and re-grades cleanly.
      const uint16_t raw_warm = encode_hw_rgb565_unmapped(UiColor{235, 130, 35});
      const uint16_t expected_warm = map_panel_rgb565(raw_warm);
      std::fill_n(src_px, static_cast<size_t>(sw * sh), raw_warm);
      std::fill_n(fb, fb_px, uint16_t{0U});
      ppa_host_mock_reset();
      frame_base_begin();
      LATTER_CHECK(render_album_art_canvas_view(surf, sv, SCREEN_CX, false, false, false, false, 0));
      LATTER_CHECK(ppa_host_mock_stats().m2c_unaligned_calls == 0U);
      LATTER_CHECK(fb[fb_px / 2U] == expected_warm);

      art_canvas_drop_all();
      ui_psram_free(src_px);
    }

    // B4: Speculative between-frames fb_clear_start() suppressed when ui_anim_poller is idle
    int dummy_owner2 = 2;
    ppa_host_mock_reset();
    fb_clear_bind_raw(&dummy_owner2, fb);
    set_fb_speculative_clear_allowed(false);
    frame_base_begin();
    frame_base(surf, UiColor{10, 12, 16});
    LATTER_CHECK(!frame_base_psram_clean());
    fb_clear_frame_end();
    fb_clear_after_update();
    fb_clear_wait();
    LATTER_CHECK(ppa_host_mock_stats().fill_calls == 0U);
    set_fb_speculative_clear_allowed(true);
    frame_base_begin();
    frame_base(surf, UiColor{10, 12, 16});
    fb_clear_frame_end();
    fb_clear_after_update();
    fb_clear_wait();
    LATTER_CHECK(ppa_host_mock_stats().fill_calls == 1U);
    // Consuming a finished speculative PPA clear marks the frame base PSRAM-clean for OFFSET_FB callers.
    frame_base_begin();
    LATTER_CHECK(!frame_base_psram_clean());
    frame_base(surf, UiColor{10, 12, 16});
    LATTER_CHECK(frame_base_psram_clean());
    fb_clear_bind_raw(nullptr, nullptr);
  }

  // 6. P4 OFFSET_FB_STRIP unaligned full-frame SRM, src_cache_clean PPA blend skip, and
  //    dst_cache_clean OFFSET_FB pre-DMA writeback skip.
  {
    const uint16_t kSent = 0x5AA5U;
    auto *raw_strip = static_cast<uint16_t *>(ui_psram_aligned_calloc(fb_px + 96U, sizeof(uint16_t)));
    LATTER_CHECK(raw_strip != nullptr);

    // 6a. Exact 2x full-frame scale into rem=20 (pad_px=22, P4-86 MIPI-DSI phase) and rem=28 (pad_px=18)
    const int half_w = SCREEN_W / 2;
    const int half_h = SCREEN_H / 2;
    auto *pat_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(
        static_cast<size_t>(half_w) * static_cast<size_t>(half_h), sizeof(uint16_t)));
    LATTER_CHECK(pat_src != nullptr);
    for (int y = 0; y < half_h; ++y) {
      for (int x = 0; x < half_w; ++x) {
        pat_src[static_cast<size_t>(y) * static_cast<size_t>(half_w) + static_cast<size_t>(x)] =
            static_cast<uint16_t>((((y * 7 + 3) & 0xFFU) << 8) | ((x * 5 + 1) & 0xFEU) | 0x0001U);
      }
    }

    for (size_t off_px : {size_t{42U}, size_t{46U}}) {  // 32+10 -> rem=20 (pad=22), 32+14 -> rem=28 (pad=18)
      uint16_t *const dst = raw_strip + off_px;
      for (bool sync_m2c : {true, false}) {
        std::fill_n(raw_strip, fb_px + 96U, kSent);
        std::fill_n(dst, fb_px, uint16_t{0U});
        ppa_host_mock_reset();
        LATTER_CHECK(ppa_srm_scale_rgb565(dst, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H,
                                          pat_src, half_w, half_h, 0, 0, half_w, half_h, sync_m2c));
        const PpaHostMockStats st = ppa_host_mock_stats();
        LATTER_CHECK(st.srm_calls == 1U && st.m2c_unaligned_calls == 0U);
        for (int y : {0, 1, 17, SCREEN_H / 2, SCREEN_H - 3, SCREEN_H - 2, SCREEN_H - 1}) {
          const int sy = std::min(half_h - 1, y / 2);
          for (int x : {0, 1, 17, 18, 21, 22, 23, SCREEN_W / 2, SCREEN_W - 2, SCREEN_W - 1}) {
            const int sx = std::min(half_w - 1, x / 2);
            const uint16_t want =
                pat_src[static_cast<size_t>(sy) * static_cast<size_t>(half_w) + static_cast<size_t>(sx)];
            LATTER_CHECK(dst[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)] == want);
          }
        }
        for (size_t i = 0U; i < off_px; ++i) LATTER_CHECK(raw_strip[i] == kSent);
        for (size_t i = off_px + fb_px; i < fb_px + 96U; ++i) LATTER_CHECK(raw_strip[i] == kSent);
      }
    }

    // 6b. Non-integer full-frame scale (400x400 -> SCREEN_WxSCREEN_H on rem=20): exercises left strip,
    //     PPA interior, right edge replication, and bottom CPU rows with zero sentinel corruption.
    {
      const int ns_w = 400;
      const int ns_h = 400;
      auto *ns_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(
          static_cast<size_t>(ns_w) * static_cast<size_t>(ns_h), sizeof(uint16_t)));
      LATTER_CHECK(ns_src != nullptr);
      for (size_t i = 0U; i < static_cast<size_t>(ns_w * ns_h); ++i) {
        ns_src[i] = static_cast<uint16_t>((i * 131U) | 0x0421U);
      }
      uint16_t *const dst = raw_strip + 42U;  // rem=20
      std::fill_n(raw_strip, fb_px + 96U, kSent);
      std::fill_n(dst, fb_px, uint16_t{0U});
      ppa_host_mock_reset();
      LATTER_CHECK(ppa_srm_scale_rgb565(dst, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H,
                                        ns_src, ns_w, ns_h, 0, 0, ns_w, ns_h, false));
      LATTER_CHECK(ppa_host_mock_stats().srm_calls == 1U && ppa_host_mock_stats().m2c_unaligned_calls == 0U);
      for (int y : {0, 1, SCREEN_H / 2, SCREEN_H - 2, SCREEN_H - 1}) {
        for (int x : {0, 21, 22, SCREEN_W / 2, SCREEN_W - 1}) {
          LATTER_CHECK(dst[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)] != 0U);
        }
      }
      for (size_t i = 0U; i < 42U; ++i) LATTER_CHECK(raw_strip[i] == kSent);
      for (size_t i = 42U + fb_px; i < fb_px + 96U; ++i) LATTER_CHECK(raw_strip[i] == kSent);
      ui_psram_free(ns_src);
    }

    // 6c. src_cache_clean=true skips the redundant 1 MB interior writeback in uniform & row dim
    //     while producing bit-identical dimmed pixels across head, interior, and tail.
    {
      uint16_t *const dst = raw_strip + 42U;  // rem=20
      const uint16_t bright = encode_hw_rgb565(UiColor{232, 232, 232});
      std::fill_n(dst, fb_px, bright);
      ppa_host_mock_reset();
      LATTER_CHECK(ppa_blend_uniform_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, 112, false));
      const uint32_t wb_u_dirty = ppa_host_mock_stats().writeback_calls;
      const std::vector<uint16_t> uni_ref(dst, dst + fb_px);

      std::fill_n(dst, fb_px, bright);
      ppa_host_mock_reset();
      LATTER_CHECK(ppa_blend_uniform_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, 112, true));
      const PpaHostMockStats su_clean = ppa_host_mock_stats();
      LATTER_CHECK(su_clean.blend_calls == 1U && su_clean.m2c_unaligned_calls == 0U);
      LATTER_CHECK(su_clean.writeback_calls + 1U == wb_u_dirty);
      LATTER_CHECK(std::equal(uni_ref.begin(), uni_ref.end(), dst));

      std::vector<uint8_t> row_a(static_cast<size_t>(SCREEN_H), 0U);
      for (int y = 0; y < SCREEN_H; ++y) row_a[static_cast<size_t>(y)] = static_cast<uint8_t>((y * 220) / SCREEN_H);
      // Warm cached row-dim alpha mask for key 0x5678U so dirty vs clean counts isolate src_lo writeback.
      std::fill_n(dst, fb_px, bright);
      LATTER_CHECK(ppa_blend_row_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, row_a.data(), 0x5678U, false));
      std::fill_n(dst, fb_px, bright);
      ppa_host_mock_reset();
      LATTER_CHECK(ppa_blend_row_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, row_a.data(), 0x5678U, false));
      const uint32_t wb_r_dirty = ppa_host_mock_stats().writeback_calls;
      const std::vector<uint16_t> row_ref(dst, dst + fb_px);

      std::fill_n(dst, fb_px, bright);
      ppa_host_mock_reset();
      LATTER_CHECK(ppa_blend_row_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, row_a.data(), 0x5678U, true));
      const PpaHostMockStats sr_clean = ppa_host_mock_stats();
      LATTER_CHECK(sr_clean.blend_calls == 1U && sr_clean.m2c_unaligned_calls == 0U);
      LATTER_CHECK(sr_clean.writeback_calls + 1U == wb_r_dirty);
      LATTER_CHECK(std::equal(row_ref.begin(), row_ref.end(), dst));
    }

    // 6d. dst_cache_clean=true on centered OFFSET_FB (Nebula/Solaris/Jazzy) skips interior pre-DMA writeback.
    {
      const int vn = 128;
      auto *vol_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(
          static_cast<size_t>(vn * vn), sizeof(uint16_t)));
      LATTER_CHECK(vol_src != nullptr);
      const uint16_t glow_px = encode_hw_rgb565(UiColor{96, 180, 250});
      std::fill_n(vol_src, static_cast<size_t>(vn * vn), glow_px);

      uint16_t *const dst = raw_strip + 42U;  // rem=20 (pad_px=22)
      const int side = std::min(512, SCREEN_MIN_DIM - 128);
      const int x0 = (SCREEN_W - side) / 2;
      const int y0 = (SCREEN_H - side) / 2;
      if (x0 >= 22 && y0 >= 1 && y0 + side <= SCREEN_H - 1) {
        std::fill_n(dst, fb_px, uint16_t{0U});
        ppa_host_mock_reset();
        LATTER_CHECK(ppa_srm_scale_rgb565(dst, SCREEN_W, x0, y0, side, side,
                                          vol_src, vn, vn, 0, 0, vn, vn, true, false));
        const uint32_t wb_dirty = ppa_host_mock_stats().writeback_calls;
        LATTER_CHECK(dst[static_cast<size_t>(y0) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x0)] == glow_px);

        std::fill_n(dst, fb_px, uint16_t{0U});
        ppa_host_mock_reset();
        LATTER_CHECK(ppa_srm_scale_rgb565(dst, SCREEN_W, x0, y0, side, side,
                                          vol_src, vn, vn, 0, 0, vn, vn, true, true));
        const PpaHostMockStats st_clean = ppa_host_mock_stats();
        LATTER_CHECK(st_clean.srm_calls == 1U && st_clean.m2c_unaligned_calls == 0U);
        LATTER_CHECK(st_clean.writeback_calls + 1U == wb_dirty);
        LATTER_CHECK(dst[static_cast<size_t>(y0) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x0)] == glow_px);
      }
      ui_psram_free(vol_src);
    }

    ui_psram_free(pat_src);
    ui_psram_free(raw_strip);
  }

  evict_registered_psram_caches();
  ui_psram_free(fb);
  std::printf("[HOST P4 PPA MOCK + LPK2 FUZZ] All checks passed on %dx%d\n", SCREEN_W, SCREEN_H);
  return 0;
}
#endif
