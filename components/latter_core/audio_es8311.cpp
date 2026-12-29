#include "audio_router.h"
#include "hal_imu_qmi8658.h"

#include <atomic>

#include "esphome/core/defines.h"
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#ifdef USE_ESP32
#include <driver/gpio.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <soc/gpio_sig_map.h>
#include <soc/soc_caps.h>
#if defined(SOC_I2S_HW_VERSION_2) && SOC_I2S_HW_VERSION_2
#if __has_include(<hal/i2s_periph.h>)
#include <hal/i2s_periph.h>
#elif __has_include(<soc/i2s_periph.h>)
#include <soc/i2s_periph.h>
#endif
#endif
#endif

namespace latter_core {

#ifdef USE_ESP32
namespace {
std::atomic<int> &cached_i2s_mclk_pin() noexcept {
  static std::atomic<int> pin{-1};
  return pin;
}
}  // namespace
#endif

#if defined(USE_I2C) && LATTER_DRV_CODEC_ES8311
namespace {
// Full-duplex ESPHome I2S keeps TX/RX channels permanently initialized after boot, and ESP-IDF's
// i2s_channel_disable() leaves MCLK (12.288 MHz) toggling 24/7 even when codecs are in standby.
// Its 200th/201st harmonics (2457.6/2469.9 MHz) fall inside 2.4 GHz Wi-Fi Ch 11. Gate ONLY the
// external MCLK pad at the GPIO Matrix (clamping it to 0 V DC via SIG_GPIO_OUT_IDX in standby and
// reconnecting mck_out_sig before codec wake) rather than clearing internal tx_clk_active —
// disabling internal I2S clocks while ESP-IDF owns live handles causes i2s_ll_tx_update() to
// spin-deadlock on Core 1 if speaker_task calls i2s_channel_enable() asynchronously.
void set_i2s_mclk_pad_enabled(int i2s_port, bool enabled) noexcept {
#if defined(USE_ESP32) && defined(SOC_I2S_HW_VERSION_2) && SOC_I2S_HW_VERSION_2
#if defined(SOC_I2S_NUM)
  constexpr int kI2sPortCount = SOC_I2S_NUM;
#else
  constexpr int kI2sPortCount = 1;
#endif
  if (i2s_port < 0 || i2s_port >= kI2sPortCount) return;
  const int mclk_pin = cached_i2s_mclk_pin().load(std::memory_order_relaxed);
  if (mclk_pin < 0 || !GPIO_IS_VALID_OUTPUT_GPIO(static_cast<gpio_num_t>(mclk_pin))) return;
  const int mck_sig = static_cast<int>(i2s_periph_signal[i2s_port].mck_out_sig);
  if (mck_sig < 0) return;
  if (enabled) {
    esp_rom_gpio_connect_out_signal(
        static_cast<uint32_t>(mclk_pin), static_cast<uint32_t>(mck_sig), false, false);
  } else {
    gpio_set_level(static_cast<gpio_num_t>(mclk_pin), 0);
    esp_rom_gpio_connect_out_signal(
        static_cast<uint32_t>(mclk_pin), SIG_GPIO_OUT_IDX, false, false);
  }
#else
  (void)i2s_port;
  (void)enabled;
#endif
}
}  // namespace
#endif

#ifdef USE_ESP32
std::atomic<uint32_t> &echo_last_loud_ms() {
  static std::atomic<uint32_t> last{0};
  return last;
}

std::atomic<bool> &echo_meter_active() {
  static std::atomic<bool> active{false};
  return active;
}
#endif

void hal_set_i2s_clock_pins_low_emi(int mclk_pin, int bclk_pin, int lrclk_pin) noexcept {
#ifdef USE_ESP32
  if (mclk_pin >= 0 && GPIO_IS_VALID_OUTPUT_GPIO(static_cast<gpio_num_t>(mclk_pin))) {
    cached_i2s_mclk_pin().store(mclk_pin, std::memory_order_relaxed);
  } else {
    cached_i2s_mclk_pin().store(-1, std::memory_order_relaxed);
  }
  const int pins[3] = {mclk_pin, bclk_pin, lrclk_pin};
  for (int pin : pins) {
    if (pin >= 0 && GPIO_IS_VALID_OUTPUT_GPIO(static_cast<gpio_num_t>(pin))) {
      gpio_set_drive_capability(static_cast<gpio_num_t>(pin), GPIO_DRIVE_CAP_0);
    }
  }
#else
  (void)mclk_pin;
  (void)bclk_pin;
  (void)lrclk_pin;
#endif
}

#ifdef USE_I2C
namespace {
#if LATTER_DRV_CODEC_ES8311
bool write_reg_with_retry(esphome::i2c::I2CBus *bus, uint8_t addr, const uint8_t *data, size_t len) {
  if (bus->write(addr, data, len) == esphome::i2c::ERROR_OK) return true;
#ifdef USE_ESP32
  esp_rom_delay_us(500);
#endif
  return bus->write(addr, data, len) == esphome::i2c::ERROR_OK;
}

bool read_reg_with_retry(esphome::i2c::I2CBus *bus, uint8_t addr, uint8_t reg, uint8_t &out) {
  if (bus->write_readv(addr, &reg, 1, &out, 1) == esphome::i2c::ERROR_OK) return true;
#ifdef USE_ESP32
  esp_rom_delay_us(500);
#endif
  return bus->write_readv(addr, &reg, 1, &out, 1) == esphome::i2c::ERROR_OK;
}

struct CodecStandbyState {
  static constexpr uint8_t kMaxAutoWakeRetries = 3U;
  static constexpr uint8_t kEs8311SnapRegs[] = {0x01, 0x02, 0x0D, 0x0E, 0x12, 0x14, 0x15, 0x17, 0x37, 0x45};
  static constexpr uint8_t kEs7210SnapRegs[] = {0x01, 0x06, 0x40, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C};

  int last_stby{-1};
  uint8_t es8311_snap[sizeof(kEs8311SnapRegs)]{};
  bool es8311_snap_valid{false};
  uint8_t es7210_snap[sizeof(kEs7210SnapRegs)]{};
  bool es7210_snap_valid{false};
  uint8_t consecutive_wake_failures{0U};
};

CodecStandbyState &codec_standby_state() noexcept {
  static CodecStandbyState s{};
  return s;
}
#endif  // LATTER_DRV_CODEC_ES8311
}  // namespace

void hal_reset_audio_codec_standby_state() noexcept {
#if LATTER_DRV_CODEC_ES8311
  codec_standby_state() = CodecStandbyState{};
#endif
  audio_codecs_just_woke() = false;
  audio_codec_wake_retry_pending() = false;
}

void hal_configure_es8311_soft_ramp(esphome::i2c::I2CBus *bus) {
#if LATTER_DRV_CODEC_ES8311
  if (bus == nullptr) return;
  // REG37 (DAC_RAMPRATE): bits [7:4] = 0x1 (0.25 dB / 4 LRCK ~= 1.3 ms per 4 dB at 48 kHz),
  // bit 3 = 1 (DAC_EQBYPASS, matching ESPHome ES8311::setup()). Eliminates volume-step clicks.
  const uint8_t reg37[2] = {0x37, 0x18};
  if (!write_reg_with_retry(bus, 0x18, reg37, 2)) {
#ifdef ESP_LOGW
    ESP_LOGW("PROF", "[PROF:AUDIO] ES8311 soft-ramp REG37 write failed");
#endif
  }
#else
  (void)bus;
#endif  // LATTER_DRV_CODEC_ES8311
}

void hal_set_es8311_es7210_standby(esphome::i2c::I2CBus *bus, bool standby, bool has_es7210, int i2s_port) {
#if LATTER_DRV_CODEC_ES8311
  if (bus == nullptr) return;

  auto &st = codec_standby_state();
  auto snapshot = [bus](uint8_t addr, const uint8_t *regs, size_t n, uint8_t *out) -> bool {
    for (size_t i = 0; i < n; i++) {
      if (!read_reg_with_retry(bus, addr, regs[i], out[i])) return false;
    }
    return true;
  };
  const int target = standby ? 1 : 0;
  if (standby) {
    audio_codecs_just_woke() = false;
    audio_codec_wake_retry_pending() = false;
    st.consecutive_wake_failures = 0U;
    if (target == st.last_stby) return;
    st.last_stby = target;
    st.es8311_snap_valid = snapshot(0x18, CodecStandbyState::kEs8311SnapRegs,
                                    sizeof(CodecStandbyState::kEs8311SnapRegs), st.es8311_snap);
    if (st.es8311_snap_valid) {
      const uint8_t dac_suspend_seq[][2] = {
          {0x17, 0x00},
          {0x0E, 0xFF},
          {0x12, 0x02},
          {0x14, 0x00},
          {0x0D, 0xFA},
          {0x15, 0x00},
          {0x02, 0x10},
          {0x01, 0x30},
          {0x01, 0x00},
          {0x45, 0x00},
          {0x0D, 0xFC},
          {0x02, 0x00},
      };
      for (const auto &reg : dac_suspend_seq) {
        (void)write_reg_with_retry(bus, 0x18, reg, 2);
      }
    } else {
      const uint8_t dac_lp[2] = {0x0D, 0xFC};
      (void)write_reg_with_retry(bus, 0x18, dac_lp, 2);
    }
    if (has_es7210) {
      st.es7210_snap_valid = snapshot(0x40, CodecStandbyState::kEs7210SnapRegs,
                                      sizeof(CodecStandbyState::kEs7210SnapRegs), st.es7210_snap);
      if (st.es7210_snap_valid) {
        for (uint8_t reg = 0x47; reg <= 0x4A; reg++) {
          const uint8_t lp[2] = {reg, 0xFF};
          (void)write_reg_with_retry(bus, 0x40, lp, 2);
        }
      }
      const uint8_t adc_lp_seq[][2] = {
          {0x4B, 0xFF},
          {0x4C, 0xFF},
          {0x40, 0xC0},
          {0x01, 0x7F},
          {0x06, 0x07},
      };
      for (const auto &reg : adc_lp_seq) {
        (void)write_reg_with_retry(bus, 0x40, reg, 2);
      }
    }
    set_i2s_mclk_pad_enabled(i2s_port, false);
  } else {
    if (st.last_stby <= 0) {
      st.last_stby = 0;
      audio_codecs_just_woke() = false;
      audio_codec_wake_retry_pending() = false;
      st.consecutive_wake_failures = 0U;
      return;
    }
    const int prev_stby = st.last_stby;
    const bool waking_from_standby = (prev_stby == 1);
    set_i2s_mclk_pad_enabled(i2s_port, true);
    if (waking_from_standby) {
#ifdef USE_ESP32
      esp_rom_delay_us(1000);
#endif
    }
    bool es8311_ok = true;
    if (st.es8311_snap_valid) {
      for (size_t i = 0; i < sizeof(CodecStandbyState::kEs8311SnapRegs); i++) {
        const uint8_t reg[2] = {CodecStandbyState::kEs8311SnapRegs[i], st.es8311_snap[i]};
        if (!write_reg_with_retry(bus, 0x18, reg, 2)) es8311_ok = false;
      }
    } else {
      const uint8_t dac_wake[2] = {0x0D, 0x01};
      if (!write_reg_with_retry(bus, 0x18, dac_wake, 2)) es8311_ok = false;
    }
    bool es7210_ok = true;
    if (has_es7210) {
      if (st.es7210_snap_valid) {
        for (size_t i = 0; i < sizeof(CodecStandbyState::kEs7210SnapRegs); i++) {
          const uint8_t reg[2] = {CodecStandbyState::kEs7210SnapRegs[i], st.es7210_snap[i]};
          if (!write_reg_with_retry(bus, 0x40, reg, 2)) es7210_ok = false;
        }
      } else {
        const uint8_t adc_wake_seq[][2] = {
            {0x01, 0x00},
            {0x06, 0x00},
            {0x40, 0x43},
            {0x4B, 0x00},
            {0x4C, 0x00},
        };
        for (const auto &reg : adc_wake_seq) {
          if (!write_reg_with_retry(bus, 0x40, reg, 2)) es7210_ok = false;
        }
      }
    }
    if (es8311_ok && es7210_ok) {
      st.es8311_snap_valid = false;
      if (has_es7210) st.es7210_snap_valid = false;
      st.last_stby = 0;
      st.consecutive_wake_failures = 0U;
      audio_codec_wake_retry_pending() = false;
      audio_codecs_just_woke() = true;
    } else {
      st.last_stby = prev_stby;
      audio_codecs_just_woke() = false;
      if (waking_from_standby) {
        set_i2s_mclk_pad_enabled(i2s_port, false);
      }
      if (st.consecutive_wake_failures < 255U) {
        st.consecutive_wake_failures++;
      }
      audio_codec_wake_retry_pending() =
          (st.consecutive_wake_failures < CodecStandbyState::kMaxAutoWakeRetries);
#ifdef ESP_LOGW
      ESP_LOGW("PROF", "[PROF:AUDIO] codec wake I2C error (es8311=%d es7210=%d attempt=%u); retaining standby state",
               es8311_ok ? 1 : 0, es7210_ok ? 1 : 0, static_cast<unsigned>(st.consecutive_wake_failures));
#endif
    }
  }
#else
  (void)bus;
  (void)standby;
  (void)has_es7210;
  (void)i2s_port;
  audio_codecs_just_woke() = false;
  audio_codec_wake_retry_pending() = false;
#endif  // LATTER_DRV_CODEC_ES8311
}

void hal_latch_es7210_adc_csm(esphome::i2c::I2CBus *bus, bool has_es7210) {
#if LATTER_DRV_CODEC_ES8311
  if (bus == nullptr || !has_es7210) return;
#if defined(LATTER_IS_STATIONARY) && LATTER_IS_STATIONARY
  const uint8_t adc_wake_seq[][2] = {
      {0x01, 0x00},
      {0x06, 0x00},
      {0x40, 0x43},
      {0x4B, 0x00},
      {0x4C, 0x00},
      {0x00, 0x71},
      {0x00, 0x41},
  };
  for (const auto &reg : adc_wake_seq) {
    (void)write_reg_with_retry(bus, 0x40, reg, 2);
  }
#else
  const uint8_t adc_csm_rst[2] = {0x00, 0x71};
  const uint8_t adc_csm_en[2] = {0x00, 0x41};
  (void)write_reg_with_retry(bus, 0x40, adc_csm_rst, 2);
  (void)write_reg_with_retry(bus, 0x40, adc_csm_en, 2);
#endif
#else
  (void)bus;
  (void)has_es7210;
#endif  // LATTER_DRV_CODEC_ES8311
}

void hal_power_down_audio_and_imu_for_hibernate(esphome::i2c::I2CBus *bus, bool has_imu, bool has_es7210) {
  if (bus == nullptr) return;
#if LATTER_DRV_IMU_QMI8658
  if (has_imu) {
    hal_imu_qmi8658_hibernate(bus);
  }
#else
  (void)has_imu;
#endif
#if LATTER_DRV_CODEC_ES8311
  const uint8_t dac_sleep1[2] = {0x0D, 0xFF};
  const uint8_t dac_sleep2[2] = {0x00, 0x80};
  bus->write(0x18, dac_sleep1, 2);
  bus->write(0x18, dac_sleep2, 2);
  if (has_es7210) {
    const uint8_t es7210_pwr[2] = {0x00, 0xFF};
    bus->write(0x40, es7210_pwr, 2);
  }
#else
  (void)has_es7210;
#endif
}

namespace {
#if LATTER_DRV_CODEC_ES8311
class Es8311AudioCodecDriver final : public hal::IAudioCodec {
 public:
  void bind(esphome::i2c::I2CBus *bus, void *dac_ctx, DacMuteFn dac_mute_fn, bool has_es7210) noexcept {
    bus_ = bus;
    dac_ctx_ = dac_ctx;
    dac_mute_fn_ = dac_mute_fn;
    has_es7210_ = has_es7210;
  }

  const char *name() const noexcept override {
    return has_es7210_ ? "es8311_es7210" : "es8311";
  }

  bool has_separate_adc() const noexcept override { return has_es7210_; }

  void init_low_emi(int mclk_pin, int bclk_pin, int lrclk_pin, int i2s_port) noexcept override {
    i2s_port_ = i2s_port;
    hal_set_i2s_clock_pins_low_emi(mclk_pin, bclk_pin, lrclk_pin);
  }

  void configure_soft_ramp() noexcept override {
    hal_configure_es8311_soft_ramp(bus_);
  }

  void set_dac_mute(bool muted) noexcept override {
    if (dac_mute_fn_ != nullptr) {
      dac_mute_fn_(dac_ctx_, muted);
    }
  }

  void set_standby(bool standby) noexcept override {
    hal_set_es8311_es7210_standby(bus_, standby, has_es7210_, i2s_port_);
  }

  void latch_adc_csm() noexcept override {
    hal_latch_es7210_adc_csm(bus_, has_es7210_);
  }

  void hibernate() noexcept override {
    if (bus_ == nullptr) return;
    const uint8_t dac_sleep1[2] = {0x0D, 0xFF};
    const uint8_t dac_sleep2[2] = {0x00, 0x80};
    bus_->write(0x18, dac_sleep1, 2);
    bus_->write(0x18, dac_sleep2, 2);
    if (has_es7210_) {
      const uint8_t es7210_pwr[2] = {0x00, 0xFF};
      bus_->write(0x40, es7210_pwr, 2);
    }
  }

  void reset_standby_state() noexcept override {
    hal_reset_audio_codec_standby_state();
  }

 private:
  esphome::i2c::I2CBus *bus_{nullptr};
  void *dac_ctx_{nullptr};
  DacMuteFn dac_mute_fn_{nullptr};
  int i2s_port_{-1};
  bool has_es7210_{false};
};
#endif  // LATTER_DRV_CODEC_ES8311
}  // namespace

void register_es8311_audio_codec(esphome::i2c::I2CBus *bus,
                                 void *dac_ctx,
                                 DacMuteFn dac_mute_fn,
                                 bool has_es7210) noexcept {
#if LATTER_DRV_CODEC_ES8311
  static Es8311AudioCodecDriver s_drv{};
  s_drv.bind(bus, dac_ctx, dac_mute_fn, has_es7210);
  hal::hal_registry().set_audio_codec(&s_drv);
#else
  (void)bus;
  (void)dac_ctx;
  (void)dac_mute_fn;
  (void)has_es7210;
#endif
}
#endif  // USE_I2C

}  // namespace latter_core
