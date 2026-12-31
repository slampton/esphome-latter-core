// ==============================================================================
// Latter Host Unit Tests — True Two-Way Audio, RFC 6455 WS, Resampler,
// Intercom Protocol/FSM & 9-Geometry Call/Peer/Doorbell UI (test_intercom_audio.cpp)
// ==============================================================================

#include "test_harness.h"
#include "hal_intercom_audio.h"
#include "ui_control_grid.h"
#include "ui_pages.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace latter_test {

namespace {

void test_intercom_wire_codec_and_ws_engine() {
  using namespace latter_core;

  // 1. Binary audio frame codec round-trip + malformed bounds rejection
  int16_t pcm_in[kIntercomFrameSamples]{};
  for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
    pcm_in[i] = static_cast<int16_t>((static_cast<int>(i) - 160) * 120);
  }
  uint8_t pkt[kIntercomFrameTotalBytes]{};
  const uint8_t want_flags = kIntercomFlagTalking | kIntercomFlagAecOn;
  const size_t packed = pack_intercom_audio_frame(
      pkt, sizeof(pkt), pcm_in, kIntercomFrameSamples, 0x1234U, 0x9ABCDEF0U, want_flags);
  LATTER_CHECK(packed == kIntercomFrameTotalBytes);

  uint8_t flags = 0U;
  uint16_t seq = 0U;
  uint32_t ts = 0U;
  const uint8_t *out_pcm = nullptr;
  size_t out_samples = 0U;
  LATTER_CHECK(unpack_intercom_audio_frame(pkt, packed, flags, seq, ts, out_pcm, out_samples));
  LATTER_CHECK(flags == want_flags);
  LATTER_CHECK(seq == 0x1234U);
  LATTER_CHECK(ts == 0x9ABCDEF0U);
  LATTER_CHECK(out_samples == kIntercomFrameSamples);
  LATTER_CHECK(std::memcmp(out_pcm, pcm_in, kIntercomFramePcmBytes) == 0);

  // Bad magic, truncated header, odd PCM length, too small buffer -> rejected
  LATTER_CHECK(pack_intercom_audio_frame(pkt, 10U, pcm_in, kIntercomFrameSamples, 0U, 0U, 0U) == 0U);
  pkt[0] = 0xFFU;
  LATTER_CHECK(!unpack_intercom_audio_frame(pkt, packed, flags, seq, ts, out_pcm, out_samples));
  pkt[0] = kIntercomAudioMagic;
  LATTER_CHECK(!unpack_intercom_audio_frame(pkt, kIntercomFrameHeaderBytes - 1U, flags, seq, ts, out_pcm, out_samples));
  LATTER_CHECK(!unpack_intercom_audio_frame(pkt, packed - 1U, flags, seq, ts, out_pcm, out_samples));

  // 2. WebSocket URL parser (ws://, wss://, IPv6, default ports, malformed)
  ParsedWsUrl u = parse_ws_url("ws://10.0.20.10:8123/api/latter/intercom/ws/desk?sig=abc&exp=99");
  LATTER_CHECK(u.valid && !u.use_tls && u.host == "10.0.20.10" && u.port == 8123U &&
               u.path == "/api/latter/intercom/ws/desk?sig=abc&exp=99");
  u = parse_ws_url("wss://ha.local/ws/call");
  LATTER_CHECK(u.valid && u.use_tls && u.host == "ha.local" && u.port == 443U && u.path == "/ws/call");
  u = parse_ws_url("ws://[::1]:9000/test");
  LATTER_CHECK(u.valid && !u.use_tls && u.host == "::1" && u.port == 9000U && u.path == "/test");
  u = parse_ws_url("http://10.0.20.10/ws");
  LATTER_CHECK(u.valid && !u.use_tls && u.port == 80U);
  LATTER_CHECK(!parse_ws_url("ftp://10.0.20.10/ws").valid);
  LATTER_CHECK(!parse_ws_url("ws://10.0.20.10:99999/ws").valid);
  LATTER_CHECK(!parse_ws_url("").valid);

  // 3. RFC 6455 Section 1.3 official Sec-WebSocket-Accept SHA-1 + Base64 test vector
  const std::string accept = ws_compute_accept_key("dGhlIHNhbXBsZSBub25jZQ==");
  LATTER_CHECK(accept == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
  const std::string resp_ok =
      "HTTP/1.1 101 Switching Protocols\r\n"
      "Upgrade: websocket\r\n"
      "Connection: Upgrade\r\n"
      "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
  LATTER_CHECK(ws_validate_upgrade_response(resp_ok, accept));
  LATTER_CHECK(!ws_validate_upgrade_response("HTTP/1.1 403 Forbidden\r\n\r\n", accept));

  // 4. Client frame encoding + WsFrameDecoder (masked, unmasked, 16-bit length, byte-by-byte fragments)
  uint8_t ws_buf[kIntercomFrameTotalBytes + 16U]{};
  const uint32_t mask_key = 0x3D21FA37U;
  const size_t ws_len = ws_encode_client_frame(
      ws_buf, sizeof(ws_buf), WsOpcode::Binary, pkt, packed, mask_key);
  LATTER_CHECK(ws_len == packed + 8U);

  WsFrameDecoder dec;
  for (size_t i = 0U; i < ws_len; ++i) {
    LATTER_CHECK(dec.feed(ws_buf + i, 1U));
  }
  WsDecodedFrame df{};
  size_t consumed = 0U;
  LATTER_CHECK(dec.next_frame(df, consumed));
  LATTER_CHECK(df.opcode == WsOpcode::Binary && df.fin && df.length == packed);
  LATTER_CHECK(std::memcmp(df.payload, pkt, packed) == 0);
  dec.consume(consumed);
  LATTER_CHECK(!dec.next_frame(df, consumed));

  // Small Ping frame (<126 bytes)
  const uint8_t ping_payload[4] = {'p', 'i', 'n', 'g'};
  const size_t ping_len = ws_encode_client_frame(
      ws_buf, sizeof(ws_buf), WsOpcode::Ping, ping_payload, 4U, mask_key);
  LATTER_CHECK(ping_len == 10U);
  LATTER_CHECK(dec.feed(ws_buf, ping_len));
  LATTER_CHECK(dec.next_frame(df, consumed));
  LATTER_CHECK(df.opcode == WsOpcode::Ping && df.length == 4U &&
               std::memcmp(df.payload, ping_payload, 4U) == 0);
  dec.consume(consumed);

  // Reject oversized server frame (> kIntercomMaxWsPayloadBytes = 2048)
  dec.reset();
  LATTER_CHECK(dec.buffered_bytes() == 0U && dec.free_space() == WsFrameDecoder::kBufCap);
  const uint8_t huge_hdr[4] = {0x82U, 126U, 0x10U, 0x00U};  // 4096 bytes
  LATTER_CHECK(dec.feed(huge_hdr, sizeof(huge_hdr)));
  LATTER_CHECK(dec.buffered_bytes() == 4U && dec.free_space() == WsFrameDecoder::kBufCap - 4U);
  LATTER_CHECK(!dec.next_frame(df, consumed));
  LATTER_CHECK(dec.has_error());
}

void test_intercom_dsp_rings_and_upsampler() {
  using namespace latter_core;

  // 1. 16->48 kHz 3:1 Catmull-Rom upsampler (mono & stereo + smooth -24 dB ducking ramp)
  IntercomUpsampler3x up;
  int16_t dc_in[kIntercomFrameSamples];
  for (size_t i = 0U; i < kIntercomFrameSamples; ++i) dc_in[i] = 16000;
  int16_t out_mono[kIntercomOutFrameSamples]{};
  const size_t n1 = up.process(dc_in, kIntercomFrameSamples, out_mono, 1U, 32768);
  LATTER_CHECK(n1 == kIntercomOutFrameSamples);
  // After initial 4-sample warm-up, steady DC should match 16000 closely
  LATTER_CHECK(std::abs(static_cast<int>(out_mono[kIntercomOutFrameSamples - 1U]) - 16000) <= 8);

  // Smooth ramp down to -24 dB ducking gain (2048 => ~1000 amplitude)
  const size_t n2 = up.process(dc_in, kIntercomFrameSamples, out_mono, 1U, 2048);
  LATTER_CHECK(n2 == kIntercomOutFrameSamples);
  LATTER_CHECK(out_mono[0] > 8000);  // Smooth ramp, no instant step click
  LATTER_CHECK(std::abs(static_cast<int>(out_mono[kIntercomOutFrameSamples - 1U]) - 1000) <= 30);

  // Stereo duplication (2 channels => 1920 int16 values)
  int16_t out_stereo[kIntercomOutFrameSamples * 2U]{};
  const size_t n_st = up.process(dc_in, kIntercomFrameSamples, out_stereo, 2U, 2048);
  LATTER_CHECK(n_st == kIntercomOutFrameSamples * 2U);
  LATTER_CHECK(out_stereo[100] == out_stereo[101]);

  // 2. Lock-free SPSC ring wrap-around + hardware capture timestamp interpolation + drop accounting
  IntercomPcmRing<512U> ring;
  int16_t wbuf[384]{};
  int16_t rbuf[384]{};
  for (int i = 0; i < 384; ++i) wbuf[i] = static_cast<int16_t>(i + 1);
  LATTER_CHECK(ring.push_timed(wbuf, 384U, 1000000LL) == 384U);
  LATTER_CHECK(ring.push_timed(wbuf, 256U, 1024000LL) == 128U);  // Only 128 slots left -> 128 dropped
  LATTER_CHECK(ring.dropped_samples() == 128U);
  int64_t ts0 = 0;
  LATTER_CHECK(ring.pop_timed(rbuf, 384U, ts0) == 384U);
  LATTER_CHECK(rbuf[0] == 1 && rbuf[383] == 384 && ts0 == 1000000LL);
  int64_t ts1 = 0;
  LATTER_CHECK(ring.pop_timed(rbuf, 128U, ts1) == 128U);
  // 384 samples @ 16 kHz = 24,000 us after ts0
  LATTER_CHECK(rbuf[0] == 1 && rbuf[127] == 128 && ts1 == 1024000LL);
  LATTER_CHECK(ring.available() == 0U);

  // 3. EchoRefTimeline: HW-timestamped DAC->Mic alignment, ±3 ms jitter immunity, pause re-snap & fallback
  EchoRefTimeline tl;
  tl.reset();
  // Pre-session stale speaker callback must be absorbed before sample 0 of new session
  tl.on_speaker_played(960U, 500000LL);
  int16_t far[kIntercomFrameSamples]{};
  int16_t ref[kIntercomFrameSamples]{};
  LATTER_CHECK(!tl.pop_aligned(0ULL, 1000000LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(ref[0] == 0 && ref[319] == 0);

  // Simulate 110 ms speaker pipeline: push 10 frames (200 ms = 3200 samples @ 16 kHz)
  for (int f = 0; f < 10; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      far[i] = static_cast<int16_t>(100 + f * 320 + static_cast<int>(i));
    }
    tl.push_written(far, kIntercomFrameSamples, static_cast<uint32_t>(kIntercomFrameSamples * 3U));
  }
  // Suppose samples [0..1440) (90 ms = 4320 frames @ 48 kHz) finished leaving DAC at t = 2,000,000 us.
  // Mic captures frame starting at t = 2,000,000 us -> with kCausalLeadUs (12 ms = 192 samples),
  // aligned ref[0] must be sample index 1440 + 192 = 1632 (value 100 + 1632 = 1732).
  tl.on_speaker_played(4320U, 2000000LL);
  LATTER_CHECK(tl.pop_aligned(10000ULL, 2000000LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(tl.is_hw_locked());
  LATTER_CHECK(ref[0] == 1732 && ref[319] == 2051);
  LATTER_CHECK(tl.last_est_latency_ms() >= 90 && tl.last_est_latency_ms() <= 130);

  // Next 20 ms frame with +2 ms ISR timestamp jitter (still within ±6 ms deadband):
  // MUST advance contiguously by exact 320 samples (no adaptive-filter phase jump!)
  tl.on_speaker_played(960U, 2022000LL);
  LATTER_CHECK(tl.pop_aligned(10320ULL, 2020000LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(ref[0] == 2052 && ref[319] == 2371 && tl.resync_count() == 0U);

  // Simulate 3-second silence pause + burst #2 -> outputs silence during pause, then snaps cleanly
  LATTER_CHECK(tl.pop_aligned(58320ULL, 5020000LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(ref[0] == 0 && ref[319] == 0);
  for (int f = 0; f < 4; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      far[i] = static_cast<int16_t>(5000 + f * 320 + static_cast<int>(i));
    }
    tl.push_written(far, kIntercomFrameSamples, static_cast<uint32_t>(kIntercomFrameSamples * 3U));
  }
  // Burst #1 had 3200 samples total (1760 already played -> 1440 remaining); burst #2 adds 1280.
  // Playing remaining 1440 + 320 of burst #2 brings session_played_16k to 3520 @ t=5,120,000.
  tl.on_speaker_played((1440U + 320U) * 3U, 5120000LL);
  LATTER_CHECK(tl.pop_aligned(59920ULL, 5120000LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(tl.resync_count() >= 1U);
  // 3520 + 192 (12 ms lead) = 3712 => offset 512 into burst #2 => value 5512
  LATTER_CHECK(ref[0] == 5512);

  // Fallback mode without hardware timestamps still returns delayed samples cleanly
  EchoRefTimeline tl_fb;
  tl_fb.reset();
  for (int f = 0; f < 8; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) far[i] = static_cast<int16_t>(777);
    tl_fb.push_written(far, kIntercomFrameSamples, static_cast<uint32_t>(kIntercomFrameSamples * 3U));
  }
  LATTER_CHECK(!tl_fb.pop_aligned(0ULL, 0LL, ref, kIntercomFrameSamples));
  LATTER_CHECK(ref[0] == 777 && ref[319] == 777);

  IntercomAecProcessor aec_stub;
  aec_stub.flush_fifo();  // Safe no-op on host / uninitialized AEC

  // 4. Closed-Loop Two-Device Acoustic Feedback Stability Proof (0 dB AEC, 2.5x enclosure coupling!)
  {
    IntercomEchoSuppressor sup_a, sup_b;
    IntercomSpeechAgc agc_a, agc_b;
    sup_a.reset();
    sup_b.reset();
    agc_a.reset();
    agc_b.reset();

    // 5-frame (100 ms) network + speaker acoustic propagation delay ring between Device A & Device B
    constexpr size_t kDelayFrames = 5U;
    int16_t pipe_a_to_b[kDelayFrames][kIntercomFrameSamples]{};
    int16_t pipe_b_to_a[kDelayFrames][kIntercomFrameSamples]{};
    uint16_t a_tx_rms_last = 0U;
    uint16_t b_tx_rms_last = 0U;
    uint16_t max_tail_rms = 0U;

    for (size_t f = 0U; f < 100U; ++f) {
      const size_t slot = f % kDelayFrames;
      int16_t rx_on_a[kIntercomFrameSamples]{};
      int16_t rx_on_b[kIntercomFrameSamples]{};
      std::memcpy(rx_on_a, pipe_b_to_a[slot], sizeof(rx_on_a));
      std::memcpy(rx_on_b, pipe_a_to_b[slot], sizeof(rx_on_b));
      const uint16_t spk_rms_a = compute_intercom_pcm_rms(rx_on_a, kIntercomFrameSamples);
      const uint16_t spk_rms_b = compute_intercom_pcm_rms(rx_on_b, kIntercomFrameSamples);

      // Device A mic: 200 ms human speech burst (frames 0..9) + harsh 2.5x uncancelled speaker echo
      int16_t mic_a[kIntercomFrameSamples]{};
      int16_t mic_b[kIntercomFrameSamples]{};
      for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
        const float ph = 2.0f * 3.14159265f * 520.0f *
                         static_cast<float>(f * kIntercomFrameSamples + i) / 16000.0f;
        const int32_t speech_a = (f < 10U) ? static_cast<int32_t>(std::lround(700.0f * std::sin(ph))) : 0;
        const int32_t echo_a = (static_cast<int32_t>(rx_on_a[i]) * 5) / 2;  // 2.5x (+8 dB) coupling!
        const int32_t echo_b = (static_cast<int32_t>(rx_on_b[i]) * 5) / 2;
        mic_a[i] = static_cast<int16_t>(std::clamp<int32_t>(speech_a + echo_a, -32768, 32767));
        mic_b[i] = static_cast<int16_t>(std::clamp<int32_t>(echo_b, -32768, 32767));
      }

      const uint16_t raw_a = compute_intercom_pcm_rms(mic_a, kIntercomFrameSamples);
      const uint16_t raw_b = compute_intercom_pcm_rms(mic_b, kIntercomFrameSamples);
      const auto res_a = sup_a.process(mic_a, kIntercomFrameSamples, raw_a, spk_rms_a, spk_rms_a, false);
      const auto res_b = sup_b.process(mic_b, kIntercomFrameSamples, raw_b, spk_rms_b, spk_rms_b, false);
      a_tx_rms_last = agc_a.process(mic_a, kIntercomFrameSamples, res_a.far_end_active);
      b_tx_rms_last = agc_b.process(mic_b, kIntercomFrameSamples, res_b.far_end_active);

      std::memcpy(pipe_a_to_b[slot], mic_a, sizeof(mic_a));
      std::memcpy(pipe_b_to_a[slot], mic_b, sizeof(mic_b));
      if (f >= 40U) {
        max_tail_rms = std::max<uint16_t>(max_tail_rms, std::max(a_tx_rms_last, b_tx_rms_last));
      }
    }
    // Loop MUST decay to near-silence rather than howling/oscillating!
    LATTER_CHECK(max_tail_rms < 120U);
    LATTER_CHECK(a_tx_rms_last < 30U && b_tx_rms_last < 30U);
  }

  // 5. Converged Linear AEC (20 dB ERLE): Single-Talk Echo Suppression, True Double-Talk & Howl Breaker
  {
    IntercomEchoSuppressor sup;
    IntercomSpeechAgc agc;
    sup.reset();
    agc.reset();
    int16_t buf[kIntercomFrameSamples]{};

    // 8 frames of single-talk far-end (spk=2200, raw mic=4000, post-AEC residual=280 -> ~23 dB ERLE)
    IntercomEchoSuppressor::Result res{};
    uint16_t tx_rms = 0U;
    for (int f = 0; f < 8; ++f) {
      for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
        const float ph = 2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 16000.0f;
        buf[i] = static_cast<int16_t>(std::lround(400.0f * std::sin(ph)));  // ~283 RMS residual
      }
      res = sup.process(buf, kIntercomFrameSamples, 4000U, 2200U, 2200U, true);
      tx_rms = agc.process(buf, kIntercomFrameSamples, res.far_end_active);
    }
    LATTER_CHECK(res.aec_converged && res.far_end_active);
    LATTER_CHECK(res.gain_pct <= 10U && tx_rms < 80U);
    LATTER_CHECK(agc.current_gain() <= IntercomSpeechAgc::kMaxFarActiveGain + 0.05f);

    // Simultaneous near-end double-talk (post-AEC voice = 1100 RMS while far-end continues at 2200)
    for (int f = 0; f < 6; ++f) {
      for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
        const float ph = 2.0f * 3.14159265f * 620.0f * static_cast<float>(i) / 16000.0f;
        buf[i] = static_cast<int16_t>(std::lround(1560.0f * std::sin(ph)));  // ~1100 RMS near voice
      }
      res = sup.process(buf, kIntercomFrameSamples, 4200U, 2200U, 2200U, true);
      tx_rms = agc.process(buf, kIntercomFrameSamples, res.far_end_active);
    }
    LATTER_CHECK(res.aec_converged && res.gain_pct >= 80U && tx_rms >= 1500U);
    LATTER_CHECK(agc.current_gain() <= IntercomSpeechAgc::kMaxFarActiveGain + 0.05f);

    // Emergency anti-howl circuit breaker trips if sustained dual-high runaway occurs (>240 ms)
    for (int f = 0; f < 16; ++f) {
      for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
        const float ph = 2.0f * 3.14159265f * 880.0f * static_cast<float>(i) / 16000.0f;
        buf[i] = static_cast<int16_t>(std::lround(3400.0f * std::sin(ph)));  // ~2400 RMS howl
      }
      res = sup.process(buf, kIntercomFrameSamples, 2500U, 2200U, 2200U, true);
    }
    LATTER_CHECK(!res.aec_converged && res.gain_pct <= 20U);
  }

  // 6. Far-End-Protected Speech-Gated TX AGC + 80 Hz HPF + Soft-Clip Limiter
  IntercomSpeechAgc agc;
  agc.reset();
  int16_t frame[kIntercomFrameSamples]{};

  // Pure silence -> exact 0 RMS, nominal gain preserved
  LATTER_CHECK(agc.process(frame, kIntercomFrameSamples, false) == 0U);
  LATTER_CHECK(std::fabs(agc.current_gain() - IntercomSpeechAgc::kNominalGain) < 0.01f);

  // Idle room noise floor (rms ~ 15 < kSpeechGateRms) must NEVER ramp gain up
  for (int f = 0; f < 40; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      frame[i] = static_cast<int16_t>((i & 1U) ? 15 : -15);
    }
    const uint16_t out_rms = agc.process(frame, kIntercomFrameSamples, false);
    LATTER_CHECK(out_rms < 120U);
  }
  LATTER_CHECK(agc.current_gain() <= IntercomSpeechAgc::kNominalGain + 0.1f);

  // Conversational unclipped ES7210 speech (~450 raw RMS) converges cleanly near target ~2800 RMS
  agc.reset();
  uint16_t conv_rms = 0U;
  for (int f = 0; f < 30; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      const float phase = 2.0f * 3.14159265f * 440.0f * static_cast<float>(f * kIntercomFrameSamples + i) / 16000.0f;
      frame[i] = static_cast<int16_t>(std::lround(640.0f * std::sin(phase)));  // ~453 RMS
    }
    conv_rms = agc.process(frame, kIntercomFrameSamples, false);
  }
  LATTER_CHECK(conv_rms >= 2200U && conv_rms <= 3200U);

  // Far-field quiet speech (~160 raw RMS) boosts cleanly (>=1000 RMS) up to kMaxGain = 8.0x
  agc.reset();
  uint16_t far_rms = 0U;
  for (int f = 0; f < 30; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      const float phase = 2.0f * 3.14159265f * 500.0f * static_cast<float>(f * kIntercomFrameSamples + i) / 16000.0f;
      frame[i] = static_cast<int16_t>(std::lround(230.0f * std::sin(phase)));  // ~163 RMS
    }
    far_rms = agc.process(frame, kIntercomFrameSamples, false);
  }
  LATTER_CHECK(far_rms >= 1000U && agc.current_gain() >= 6.5f &&
               agc.current_gain() <= IntercomSpeechAgc::kMaxGain + 0.01f);

  // Far-end active IMMEDIATELY clamps elevated gain down to <= kMaxFarActiveGain (never pumps!)
  for (int f = 0; f < 10; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      const float phase = 2.0f * 3.14159265f * 500.0f * static_cast<float>(i) / 16000.0f;
      frame[i] = static_cast<int16_t>(std::lround(230.0f * std::sin(phase)));
    }
    (void)agc.process(frame, kIntercomFrameSamples, true);
  }
  LATTER_CHECK(agc.current_gain() <= IntercomSpeechAgc::kMaxFarActiveGain + 0.05f);

  // Loud close-mic speech -> soft limiter keeps peaks <= kHardCeiling (zero int16 wrap) & fast attack reduces gain
  agc.reset();
  for (int f = 0; f < 10; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      const float phase = 2.0f * 3.14159265f * 600.0f * static_cast<float>(f * kIntercomFrameSamples + i) / 16000.0f;
      frame[i] = static_cast<int16_t>(std::lround(26000.0f * std::sin(phase)));
    }
    (void)agc.process(frame, kIntercomFrameSamples, false);
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) {
      LATTER_CHECK(frame[i] <= 32000 && frame[i] >= -32000);
    }
  }
  LATTER_CHECK(agc.current_gain() < 1.0f && agc.current_gain() >= IntercomSpeechAgc::kMinGain - 0.01f);

  // DC offset removal via 80 Hz HPF
  agc.reset();
  uint16_t dc_rms = 0U;
  for (int f = 0; f < 20; ++f) {
    for (size_t i = 0U; i < kIntercomFrameSamples; ++i) frame[i] = 4000;
    dc_rms = agc.process(frame, kIntercomFrameSamples, false);
  }
  LATTER_CHECK(dc_rms < 50U);

  // 7. Active intercom call selects voice-floor DAC mode (volume_mode_hint == 1)
  reset_runtime_state();
  intercom_call_state().state = "active";
  intercom_call_state().ws_url = "ws://10.0.0.1/api/latter/intercom/ws/desk?call_id=c1&sig=1.a";
  AudioHwSnapshot ic_hw{};
  ic_hw.wifi_connected = true;
  const AudioHwDesiredState ic_des = resolve_audio_hw_state(5000U, ic_hw, kHwHintForceSpeaker);
  LATTER_CHECK(ic_des.speaker_path_on && !ic_des.dac_muted && ic_des.volume_mode_hint == 1);
  reset_runtime_state();
}

void test_intercom_protocol_and_session_fsm() {
  using namespace latter_core;
  reset_runtime_state();

  // 1. Parse intercom_peers payload (devices + areas)
  std::string peers_json;
  {
    JsonWriter jw(peers_json);
    jw.begin_object();
    jw.key("peers");
    jw.begin_array();
    jw.begin_object();
    jw.kv_str("id", "kitchen-desk");
    jw.kv_str("n", "Kitchen Desk");
    jw.kv_str("a", "Kitchen");
    jw.kv_str("k", "d");
    jw.kv_str("s", "r");
    jw.end_object();
    jw.begin_object();
    jw.kv_str("id", "office");
    jw.kv_str("n", "Office");
    jw.kv_str("a", "");
    jw.kv_str("k", "a");
    jw.kv_str("s", "r");
    jw.end_object();
    jw.begin_object();
    jw.kv_str("id", "bedroom-wrist");
    jw.kv_str("n", "Bedroom");
    jw.kv_str("a", "Bedroom");
    jw.kv_str("k", "d");
    jw.kv_str("s", "d");
    jw.end_object();
    jw.end_array();
    jw.end_object();
  }
  LATTER_CHECK(dispatch_proto_domain_push("intercom_peers", build_proto_json_packet(10, 1, peers_json), 1000U));
  const auto &peers = intercom_peers_state().peers;
  LATTER_CHECK(peers.size() == 3U);
  LATTER_CHECK(!peers[0].is_area() && peers[0].is_callable() && peers[0].name == "Kitchen Desk");
  LATTER_CHECK(peers[1].is_area() && peers[1].is_callable() && peers[1].id == "office");
  LATTER_CHECK(!peers[2].is_callable() && peers[2].status == 'd');

  // 2. Parse intercom_call transitions: ringing_in -> active (full) -> idle
  LATTER_CHECK(dispatch_proto_domain_push(
      "intercom_call",
      build_proto_kv_packet(10, 1, {{"call_id", "ic_100"},
                                    {"state", "ringing_in"},
                                    {"kind", "device"},
                                    {"peer_id", "kitchen-desk"},
                                    {"peer_name", "Kitchen Desk"},
                                    {"peer_area", "Kitchen"},
                                    {"duplex", "full"}}),
      2000U));
  const int prev_chimes = spy_runtime().play_alert_chime_calls;
  proto_domain_reducer().reduce("intercom_call", 2000U);
  LATTER_CHECK(intercom_call_state().is_ringing_in());
  LATTER_CHECK(intercom_call_takeover_active());
  LATTER_CHECK(spy_runtime().play_alert_chime_calls == prev_chimes + 1);
  LATTER_CHECK(spy_runtime().last_chime_id == AlertChimeId::Intercom);

  const int prev_stop_chimes = spy_runtime().stop_alert_chime_calls;
  LATTER_CHECK(dispatch_proto_domain_push(
      "intercom_call",
      build_proto_kv_packet(10, 2, {{"call_id", "ic_100"},
                                    {"state", "active"},
                                    {"kind", "device"},
                                    {"peer_id", "kitchen-desk"},
                                    {"peer_name", "Kitchen Desk"},
                                    {"duplex", "full"},
                                    {"ws_url", "ws://10.0.20.10:8123/api/latter/intercom/ws/desk?sig=xyz"}}),
      3000U));
  proto_domain_reducer().reduce("intercom_call", 3000U);
  LATTER_CHECK(spy_runtime().stop_alert_chime_calls == prev_stop_chimes + 1);
  LATTER_CHECK(intercom_call_state().is_active() && intercom_call_state().local_active_since_ms == 3000U);
  LATTER_CHECK(intercom_session().phase() == IntercomPhase::TwoWayActive);

  // Incoming ring cancelled/timed out before pickup also stops the repeating chime immediately
  LATTER_CHECK(dispatch_proto_domain_push(
      "intercom_call",
      build_proto_kv_packet(10, 3, {{"call_id", "ic_101"},
                                    {"state", "ringing_in"},
                                    {"kind", "device"},
                                    {"peer_id", "kitchen-desk"},
                                    {"peer_name", "Kitchen Desk"},
                                    {"duplex", "full"}}),
      3100U));
  proto_domain_reducer().reduce("intercom_call", 3100U);
  LATTER_CHECK(spy_runtime().play_alert_chime_calls == prev_chimes + 2);
  LATTER_CHECK(dispatch_proto_domain_push(
      "intercom_call",
      build_proto_kv_packet(10, 4, {{"call_id", ""}, {"state", "idle"}}),
      3200U));
  proto_domain_reducer().reduce("intercom_call", 3200U);
  LATTER_CHECK(spy_runtime().stop_alert_chime_calls == prev_stop_chimes + 2);

  // Restore active call state for session controller RPC checks below
  LATTER_CHECK(dispatch_proto_domain_push(
      "intercom_call",
      build_proto_kv_packet(10, 5, {{"call_id", "ic_100"},
                                    {"state", "active"},
                                    {"kind", "device"},
                                    {"peer_id", "kitchen-desk"},
                                    {"peer_name", "Kitchen Desk"},
                                    {"duplex", "full"},
                                    {"ws_url", "ws://10.0.20.10:8123/api/latter/intercom/ws/desk?sig=xyz"}}),
      3300U));
  proto_domain_reducer().reduce("intercom_call", 3300U);

  // 3. Session controller RPC outputs
  struct FakeOutbox {
    std::vector<std::string> frames;
    void publish_state(const std::string &s) { frames.push_back(s); }
  } outbox;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);

  intercom_session().toggle_mute(3500U);
  LATTER_CHECK(!outbox.frames.empty() && outbox.frames.back().find("\"mute\"") != std::string::npos);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().toggle_mute(3600U);
  LATTER_CHECK(outbox.frames.back().find("\"unmute\"") != std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().set_ptt(true, 3700U);
  LATTER_CHECK(outbox.frames.back().find("\"ptt_start\"") != std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().call_area("office", 4000U, true);
  LATTER_CHECK(outbox.frames.back().find("\"call_area\"") != std::string::npos);
  LATTER_CHECK(outbox.frames.back().find("\"office\"") != std::string::npos);
  LATTER_CHECK(outbox.frames.back().find("doorbell_intercom") == std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  reset_runtime_state();
}

void test_intercom_call_and_hub_ui_9geom() {
  using namespace latter_core;
  using namespace latter_ui;

  reset_runtime_state();
  reset_test_spies();
  HostSurfaceFixture fix;
  TouchGestureEngine eng;
  auto &rs = runtime_state();
  auto &ic = intercom_call_state();

  auto render_at = [&](uint32_t now_ms) {
    fix.fill(0U);
    fix.ctx.now_ms = now_ms;
    fix.ctx.panel_is_on = true;
    frame_hits().clear();
    mark_dirty_full();
    FrameRenderPlan plan{};
    LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
    render_composed_frame(fix.surf, fix.ctx, plan);
  };

  // 1. Incoming Call Takeover -> Answer & Decline buttons hit-test cleanly without overlap
  ic = IntercomCallState{};
  ic.call_id = "ic_in";
  ic.state = "ringing_in";
  ic.kind = "device";
  ic.peer_name = "Kitchen Desk";
  ic.peer_area = "Kitchen";
  ic.state_rev = 1U;
  render_at(10000U);
  const HitRegion *ans = frame_hits().find_by_id(WidgetId::CALL_ANSWER_BTN);
  const HitRegion *dec = frame_hits().find_by_id(WidgetId::CALL_DECLINE_BTN);
  LATTER_CHECK(ans != nullptr && dec != nullptr);
  LATTER_CHECK(ans->x1 < dec->x0 || dec->x1 < ans->x0 ||
               ans->y1 < dec->y0 || dec->y1 < ans->y0);
  LATTER_CHECK(!can_go_home(rs));
  eng.on_touch_down(ans->cx(), ans->cy(), 10100U);
  eng.on_touch_up(10150U);
  LATTER_CHECK(spy_runtime().intercom_answer_call_calls == 1);
  eng.on_touch_down(dec->cx(), dec->cy(), 10400U);
  eng.on_touch_up(10450U);
  LATTER_CHECK(spy_runtime().intercom_decline_call_calls == 1);

  // 2. Outgoing Call Takeover -> Cancel button calls intercom_hangup_call
  ic.state = "ringing_out";
  ic.state_rev = 2U;
  render_at(11000U);
  const HitRegion *cancel = frame_hits().find_by_id(WidgetId::CALL_HANGUP_BTN);
  LATTER_CHECK(cancel != nullptr);
  eng.on_touch_down(cancel->cx(), cancel->cy(), 11100U);
  eng.on_touch_up(11150U);
  LATTER_CHECK(spy_runtime().intercom_hangup_call_calls == 1);

  // 3. Active Full-Duplex Call -> Mute + End pills, steady cadence occlusion & dirty-band 1 Hz timer
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  persisted_prefs().weather_background = true;
  weather_state().condition = "rainy";
  weather_state().sun_state = "above_horizon";
  weather_state().temperature = 68.0f;
  ic.state = "active";
  ic.duplex = "full";
  ic.local_active_since_ms = 11500U;
  ic.state_rev = 3U;
  render_at(15500U);
  const HitRegion *mute_r = frame_hits().find_by_id(WidgetId::CALL_MUTE_BTN);
  const HitRegion *end_r = frame_hits().find_by_id(WidgetId::CALL_HANGUP_BTN);
  LATTER_CHECK(mute_r != nullptr && end_r != nullptr);
  // Active call occludes Home Live Weather Sky (stops 8 FPS background anim poller)
  frame_cadence().reset();
  const auto cad_active = frame_cadence().step_20ms(
      15600U, true, false, false, false, false, true, 8000U);
  LATTER_CHECK(!cad_active.anim_driving_disp);

  // Same-second tick -> idle skip (zero wasted redraws)
  {
    fix.ctx.now_ms = 15800U;
    FrameRenderPlan skip_plan{};
    LATTER_CHECK(!prepare_frame_plan(fix.ctx, skip_plan));
  }
  // Next-second tick (00:04 -> 00:05) -> localized dirty-band redraw ONLY, preserving all pill hits!
  {
    int want_y0 = 0, want_y1 = SCREEN_H - 1;
    intercom_call_duration_dirty_band(want_y0, want_y1);
    LATTER_CHECK(want_y1 > want_y0 && (want_y1 - want_y0 + 1) < (SCREEN_H / 2));
    fix.ctx.now_ms = 16600U;
    FrameRenderPlan band_plan{};
    LATTER_CHECK(prepare_frame_plan(fix.ctx, band_plan));
    LATTER_CHECK(!dirty_band().is_full());
    LATTER_CHECK(band_plan.band_y0 == want_y0 && band_plan.band_y1 == want_y1);
    render_composed_frame(fix.surf, fix.ctx, band_plan);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CALL_MUTE_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CALL_HANGUP_BTN) != nullptr);
  }
  eng.on_touch_down(mute_r->cx(), mute_r->cy(), 15600U);
  eng.on_touch_up(15650U);
  LATTER_CHECK(spy_runtime().intercom_toggle_mute_calls == 1);

  // Ringing call keeps anim poller alive for smooth bezel pulse even over static Home Hub
  rs.nav.gui_page = PageId::HOME_HUB;
  ic.state = "ringing_in";
  ic.state_rev = 30U;
  frame_cadence().reset();
  const auto cad_ring = frame_cadence().step_20ms(
      15900U, true, false, false, false, false, false, 8000U);
  LATTER_CHECK(cad_ring.anim_driving_disp);
  ic.state = "active";

  // 4. Active PTT Call -> Speak + End pills
  ic.duplex = "ptt";
  ic.talking = false;
  ic.state_rev = 4U;
  render_at(16000U);
  const HitRegion *ptt_r = frame_hits().find_by_id(WidgetId::CALL_PTT_BTN);
  LATTER_CHECK(ptt_r != nullptr && frame_hits().find_by_id(WidgetId::CALL_HANGUP_BTN) != nullptr);
  eng.on_touch_down(ptt_r->cx(), ptt_r->cy(), 16100U);
  eng.on_touch_up(16150U);
  LATTER_CHECK(spy_runtime().intercom_set_ptt_calls == 1 && spy_runtime().last_intercom_ptt_talking);

  // 5. Home Hub -> Intercom (Call | Broadcast segmented toggle + Peer rows)
  ic = IntercomCallState{};
  rs.nav.gui_page = PageId::HOME_HUB;
  home_hub_tab() = HomeHubTab::INTERCOM;
  home_hub_state().catalog_epoch = 1U;
  home_hub_state().home_categories = "intercom";
  home_hub_state().broadcast_phrase_list = {"Dinner is ready", "Come downstairs"};
  intercom_peers_state().peers = {
      IntercomPeerRecord{"kitchen-desk", "Kitchen Desk", "Kitchen", 'd', 'r'},
      IntercomPeerRecord{"office", "Office", "", 'a', 'r'},
  };
  intercom_peers_state().state_rev = 5U;
  rs.intercom.subtab = 0;
  render_at(17000U);
  const HitRegion *tab_call = frame_hits().find_by_id(WidgetId::HUB_INTERCOM_TAB_CALL);
  const HitRegion *tab_bc = frame_hits().find_by_id(WidgetId::HUB_INTERCOM_TAB_BROADCAST);
  const HitRegion *peer0 = frame_hits().find_by_id(WidgetId::INTERCOM_PEER_BASE);
  LATTER_CHECK(tab_call != nullptr && tab_bc != nullptr && peer0 != nullptr);

  eng.on_touch_down(peer0->cx(), peer0->cy(), 17100U);
  eng.on_touch_up(17150U);
  LATTER_CHECK(spy_runtime().intercom_call_device_calls == 1 &&
               spy_runtime().last_intercom_target == "kitchen-desk");

  const HitRegion *peer1 = frame_hits().find_by_id(WidgetId::INTERCOM_PEER_BASE + 1U);
  if (intercom_call_grid_per_page() < 2) {
    const HitRegion *next_p = frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT);
    LATTER_CHECK(next_p != nullptr);
    eng.on_touch_down(next_p->cx(), next_p->cy(), 17250U);
    eng.on_touch_up(17300U);
    render_at(17350U);
    peer1 = frame_hits().find_by_id(WidgetId::INTERCOM_PEER_BASE);
    tab_bc = frame_hits().find_by_id(WidgetId::HUB_INTERCOM_TAB_BROADCAST);
  }
  LATTER_CHECK(peer1 != nullptr && tab_bc != nullptr);

  eng.on_touch_down(peer1->cx(), peer1->cy(), 17400U);
  eng.on_touch_up(17450U);
  LATTER_CHECK(spy_runtime().intercom_call_area_calls == 1 &&
               spy_runtime().last_intercom_target == "office");

  // Switch to Broadcast subtab -> renders ControlTileGrid quick phrases + Speak button
  eng.on_touch_down(tab_bc->cx(), tab_bc->cy(), 17800U);
  eng.on_touch_up(17850U);
  LATTER_CHECK(rs.intercom.subtab == 1);
  render_at(18000U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::INTERCOM_ROW_BASE) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN) != nullptr);

  // Multi-page Call tile grid -> header < > chevrons page cleanly
  rs.intercom.subtab = 0;
  rs.intercom.peer_page = 0;
  intercom_peers_state().peers.clear();
  for (int pi = 0; pi < 10; ++pi) {
    intercom_peers_state().peers.push_back(IntercomPeerRecord{
        "peer_" + std::to_string(pi), "Panel " + std::to_string(pi + 1), "Area", 'd', 'r'});
  }
  intercom_peers_state().state_rev = 6U;
  render_at(18200U);
  const HitRegion *pg_next = frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT);
  LATTER_CHECK(pg_next != nullptr);
  eng.on_touch_down(pg_next->cx(), pg_next->cy(), 18250U);
  eng.on_touch_up(18300U);
  LATTER_CHECK(rs.intercom.peer_page == 1);
  render_at(18400U);
  const HitRegion *pg2_peer0 = frame_hits().find_by_id(WidgetId::INTERCOM_PEER_BASE);
  LATTER_CHECK(pg2_peer0 != nullptr && pg2_peer0->param == intercom_call_grid_per_page());

  // 6. Cameras Single Doorbell Live 2-Way buttons (Listen/Talk)
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.hud_active = true;
  cameras_state().records = {
      CameraRecord{"camera.front", "Front Door", "porch",
                   static_cast<uint16_t>(kCamCapAudio | kCamCapTalkback | kCamCapDoorbell | kCamCapReply),
                   ""},
  };
  render_at(19000U);
  const HitRegion *cam_listen = frame_hits().find_by_id(WidgetId::CAM_LISTEN_BTN);
  const HitRegion *cam_talk = frame_hits().find_by_id(WidgetId::CAM_PTT_BTN);
  LATTER_CHECK(cam_listen != nullptr && cam_talk != nullptr);
  eng.on_touch_down(cam_talk->cx(), cam_talk->cy(), 19100U);
  eng.on_touch_up(19150U);
  LATTER_CHECK(spy_runtime().intercom_call_doorbell_calls == 1 && !spy_runtime().last_intercom_listen_only);

  // 7. H5: Listen-only camera snapshot popup opens Cameras in listen_only=true mode
  cameras_state().records = {
      CameraRecord{"camera.driveway", "Driveway", "yard",
                   static_cast<uint16_t>(kCamCapAudio), ""},
  };
  rs.alert = AlertBannerState{};
  rs.alert.active = true;
  rs.alert.title = "Motion";
  rs.alert.camera_entity = "camera.driveway";
  rs.alert.camera_url = "http://10.0.0.1/snap.jpg";
  rs.cameras.doorbell_live_popup_active = false;
  render_at(20000U);
  const HitRegion *snap_ans = frame_hits().find_by_id(WidgetId::NOTIF_ANSWER_BTN);
  LATTER_CHECK(snap_ans != nullptr);
  eng.on_touch_down(snap_ans->cx(), snap_ans->cy(), 20100U);
  eng.on_touch_up(20150U);
  LATTER_CHECK(spy_runtime().intercom_call_doorbell_calls == 2 && spy_runtime().last_intercom_listen_only);

  // 8. H4: leave_active_app(..., force_stop_intercom=true) stops non-doorbell intercom calls even for PageId::CAMERAS
  rs.alert.active = false;
  rs.nav.gui_page = PageId::CAMERAS;
  ic = IntercomCallState{};
  ic.call_id = "ic_sleep";
  ic.state = "active";
  ic.kind = "device";
  ic.peer_name = "Kitchen Desk";
  intercom_session().sync_from_call_state(21000U);
  LATTER_CHECK(intercom_call_busy());
  eng.teardown_before_remote_nav_(rs, 21100U, /*target_is_camera=*/true);
  LATTER_CHECK(ic.is_idle());

  reset_runtime_state();
}

}  // namespace

void run_intercom_audio_tests() {
  test_intercom_wire_codec_and_ws_engine();
  test_intercom_dsp_rings_and_upsampler();
  test_intercom_protocol_and_session_fsm();
  test_intercom_call_and_hub_ui_9geom();
}

}  // namespace latter_test
