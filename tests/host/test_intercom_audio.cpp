// ==============================================================================
// Latter Host Unit Tests — True Two-Way Audio, RFC 6455 WS, Resampler,
// & Intercom Protocol/FSM (test_intercom_audio.cpp)
// ==============================================================================

#include "test_harness.h"
#include "hal_intercom_audio.h"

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
  MockRpcOutbox outbox{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);

  intercom_session().toggle_mute(3500U);
  LATTER_CHECK(!outbox.published.empty() && outbox.published.back().find("\"mute\"") != std::string::npos);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().toggle_mute(3600U);
  LATTER_CHECK(outbox.published.back().find("\"unmute\"") != std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().set_ptt(true, 3700U);
  LATTER_CHECK(outbox.published.back().find("\"ptt_start\"") != std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  intercom_session().call_area("office", 4000U, true);
  LATTER_CHECK(outbox.published.back().find("\"call_area\"") != std::string::npos);
  LATTER_CHECK(outbox.published.back().find("\"office\"") != std::string::npos);
  LATTER_CHECK(outbox.published.back().find("doorbell_intercom") == std::string::npos);

  reset_test_rpc_outbox();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  reset_runtime_state();
}

void test_afe_microphone_and_speaker_ref_downsampler() {
  using namespace latter_core;

  // 1. SpeakerRefDownsampler3x: DC unity gain, arbitrary odd chunk sizes, stereo->mono fold,
  //    and exact spectral null at 16 kHz (period-3 zero-sum cos(2*pi*n/3) wave).
  {
    SpeakerRefDownsampler3x ds{};
    int16_t dc_in[97];
    for (int16_t &s : dc_in) s = 4500;
    int16_t out16[64]{};
    // Feed in awkward chunk lengths (7, 13, 31, 46 = 97 frames -> floor(97/3) = 32 samples).
    size_t n = 0U;
    n += ds.process(dc_in + 0, 7U, 1U, out16 + n, 64U - n);
    n += ds.process(dc_in + 7, 13U, 1U, out16 + n, 64U - n);
    n += ds.process(dc_in + 20, 31U, 1U, out16 + n, 64U - n);
    n += ds.process(dc_in + 51, 46U, 1U, out16 + n, 64U - n);
    LATTER_CHECK(n == 32U);
    // After 2-sample startup transient, steady-state DC must be exact 4500.
    for (size_t i = 2U; i < n; ++i) {
      LATTER_CHECK(out16[i] == 4500);
    }

    // Exact 16 kHz alias-folding tone at 48 kHz: [+9000, -4500, -4500, +9000, -4500, -4500, ...]
    // 5-tap sinc^2 [1,2,3,2,1]/9 must annihilate 16 kHz to 0 in steady state!
    ds.reset();
    int16_t tone16k[60];
    for (size_t i = 0U; i < 60U; ++i) {
      tone16k[i] = (i % 3U == 0U) ? 9000 : -4500;
    }
    int16_t tone_out[20]{};
    const size_t tn = ds.process(tone16k, 60U, 1U, tone_out, 20U);
    LATTER_CHECK(tn == 20U);
    for (size_t i = 2U; i < tn; ++i) {
      LATTER_CHECK(tone_out[i] == 0);
    }

    // Stereo 48 kHz input averages L and R cleanly.
    ds.reset();
    int16_t stereo48[24];  // 12 stereo frames: L=+6000, R=+2000 -> mono +4000
    for (size_t i = 0U; i < 12U; ++i) {
      stereo48[i * 2U] = 6000;
      stereo48[i * 2U + 1U] = 2000;
    }
    int16_t st_out[4]{};
    LATTER_CHECK(ds.process(stereo48, 12U, 2U, st_out, 4U) == 4U);
    LATTER_CHECK(st_out[2] == 4000 && st_out[3] == 4000);
  }

  // 2. LatterAfeMicrophone fan-out seam: raw 16 kHz mic + 48->16 kHz post-mixer ref + DMA timestamps
  {
    struct BargeInCapture {
      size_t mic_samples{0U};
      size_t ref_samples{0U};
      uint32_t dma_frames{0U};
      int64_t last_mic_ts{0};
      int64_t last_dma_ts{0};
      int16_t last_ref_val{0};
    };
    BargeInCapture cap{};
    auto &afe = latter_afe_microphone();
    afe.reset();
    LATTER_CHECK(!afe.has_barge_in_consumer());

    afe.bind_barge_in_consumer(
        &cap,
        +[](void *c, const int16_t *, size_t n, int64_t ts) {
          auto *b = static_cast<BargeInCapture *>(c);
          b->mic_samples += n;
          b->last_mic_ts = ts;
        },
        +[](void *c, const int16_t *ref, size_t n, uint32_t) {
          auto *b = static_cast<BargeInCapture *>(c);
          b->ref_samples += n;
          if (n > 0U) b->last_ref_val = ref[n - 1U];
        },
        +[](void *c, uint32_t frames, int64_t ts) {
          auto *b = static_cast<BargeInCapture *>(c);
          b->dma_frames += frames;
          b->last_dma_ts = ts;
        });
    LATTER_CHECK(afe.has_barge_in_consumer());

    const int16_t mic_frame[160]{123, -123};
    afe.on_raw_mic_pcm16(mic_frame, 160U, 550000LL);
    afe.on_speaker_dma_played(480U, 548000LL);

    int16_t spk48[960];
    for (int16_t &s : spk48) s = 1800;
    const size_t produced16 = afe.on_post_mixer_speaker_pcm48(spk48, 960U, 1U);
    LATTER_CHECK(produced16 == 320U);
    LATTER_CHECK(cap.mic_samples == 160U && cap.last_mic_ts == 550000LL);
    LATTER_CHECK(cap.dma_frames == 480U && cap.last_dma_ts == 548000LL);
    LATTER_CHECK(cap.ref_samples == 320U && cap.last_ref_val == 1800);
    LATTER_CHECK(afe.raw_mic_callbacks() == 1U && afe.speaker_dma_callbacks() == 1U);

    afe.clear_barge_in_consumer();
    LATTER_CHECK(!afe.has_barge_in_consumer());
    afe.reset();
  }
}

}  // namespace

void run_intercom_audio_tests() {
  test_intercom_wire_codec_and_ws_engine();
  test_intercom_dsp_rings_and_upsampler();
  test_intercom_protocol_and_session_fsm();
  test_afe_microphone_and_speaker_ref_downsampler();
}

}  // namespace latter_test
