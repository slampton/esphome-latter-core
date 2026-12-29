#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: Audio Codec Driver (include/hal/audio_codec.h)
// ==============================================================================
// Pure virtual, zero-allocation interface for full-duplex audio codec power,
// low-EMI clock drive, DAC mute/soft-ramp, ADC CSM latch, and hibernate cutoff.
// Concrete driver implementations live flat under components/latter_core/.
// ==============================================================================

namespace latter_core::hal {

class IAudioCodec {
 public:
  virtual ~IAudioCodec() = default;
  virtual const char *name() const noexcept = 0;
  virtual bool has_separate_adc() const noexcept = 0;
  virtual void init_low_emi(int mclk_pin, int bclk_pin, int lrclk_pin, int i2s_port) noexcept = 0;
  virtual void configure_soft_ramp() noexcept = 0;
  virtual void set_dac_mute(bool muted) noexcept = 0;
  virtual void set_standby(bool standby) noexcept = 0;
  virtual void latch_adc_csm() noexcept = 0;
  virtual void hibernate() noexcept = 0;
  virtual void reset_standby_state() noexcept = 0;
};

class NullAudioCodec final : public IAudioCodec {
 public:
  const char *name() const noexcept override { return "none"; }
  bool has_separate_adc() const noexcept override { return false; }
  void init_low_emi(int, int, int, int) noexcept override {}
  void configure_soft_ramp() noexcept override {}
  void set_dac_mute(bool) noexcept override {}
  void set_standby(bool) noexcept override {}
  void latch_adc_csm() noexcept override {}
  void hibernate() noexcept override {}
  void reset_standby_state() noexcept override {}
};

}  // namespace latter_core::hal
