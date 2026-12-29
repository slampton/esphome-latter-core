#include "hal_battery.h"
#include "latter_runtime_iface.h"
#include "state/device_runtime_state.h"

#include <cmath>
#include <ctime>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/hal.h")
#include "esphome/core/hal.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#ifdef USE_ESP32
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_system.h>
#ifdef USE_WIFI
#include <esp_wifi.h>
#endif
#include <soc/soc_caps.h>
#include <sys/time.h>
#include <time.h>
#endif

#if defined(USE_ESP32) && defined(LATTER_C6_RESET_PIN)
// Runs as a single global constructor in latter_core, before FreeRTOS starts, preceding esp_hosted's
// C6 reset pulse so a deep-sleep pad hold on CHIP_PU never blocks C6 boot.
[[maybe_unused]] __attribute__((constructor)) static void latter_release_c6_reset_hold() {
  gpio_hold_dis(static_cast<gpio_num_t>(LATTER_C6_RESET_PIN));
}
#endif

namespace latter_core {

#ifdef USE_ESP32
namespace {
struct RtcBattSnapshot {
  uint32_t magic;
  uint16_t vraw_mv;
  uint8_t soc;
  uint8_t on_batt;
  uint32_t checksum;
};
constexpr uint32_t kRtcBattSnapMagic = 0x4C424154U;  // "LBAT"
static RTC_NOINIT_ATTR RtcBattSnapshot s_rtc_batt_snap;

inline uint32_t rtc_batt_checksum(uint16_t vraw_mv, uint8_t soc, uint8_t on_batt) {
  return kRtcBattSnapMagic ^ (static_cast<uint32_t>(vraw_mv) << 16) ^ (static_cast<uint32_t>(soc) << 8) ^
         static_cast<uint32_t>(on_batt);
}
}  // namespace

BatteryModel &battery_model() {
  static BatteryModel m;
  return m;
}

void hal_battery_save_rtc_snapshot(const BatteryModel &bm) {
  if (!bm.has_sample || std::isnan(bm.soc_display) || bm.vraw_mv < BatteryModel::kVbatMinValidMv ||
      bm.vraw_mv > BatteryModel::kVbatMaxValidMv) {
    return;
  }
  const long rounded = std::lround(bm.soc_display);
  const uint8_t soc = static_cast<uint8_t>(rounded < 0 ? 0 : (rounded > 100 ? 100 : rounded));
  const uint16_t mv = static_cast<uint16_t>(bm.vraw_mv);
  const uint8_t on_batt = bm.on_battery ? 1U : 0U;
  s_rtc_batt_snap.magic = kRtcBattSnapMagic;
  s_rtc_batt_snap.vraw_mv = mv;
  s_rtc_batt_snap.soc = soc;
  s_rtc_batt_snap.on_batt = on_batt;
  s_rtc_batt_snap.checksum = rtc_batt_checksum(mv, soc, on_batt);
}

void battery_report_fragment(char *buf, size_t len, uint32_t now_ms) {
  if (buf == nullptr || len == 0) return;
  buf[0] = '\0';
  const BatteryModel &b = battery_model();
  if (!b.has_sample) return;
  char dr[16];
  const float rate = b.drain_pct_per_h(now_ms);
  if (std::isnan(rate)) {
    std::snprintf(dr, sizeof(dr), "-");
  } else {
    std::snprintf(dr, sizeof(dr), "%.1f", rate);
  }
  std::snprintf(buf, len, " bat=%d/%d/%.0f/%c dr=%s", b.vraw_mv, b.vrest_mv,
                std::isnan(b.soc_display) ? -1.0f : b.soc_display, b.state_char(), dr);
}

void battery_log_profile(uint32_t now_ms) {
  const BatteryModel &b = battery_model();
  if (!b.has_sample) return;
  const float rate = b.drain_pct_per_h(now_ms);
  const uint32_t below_s = b.cutoff_below_count > 0 ? (now_ms - b.cutoff_below_since_ms) / 1000U : 0U;
  const int32_t settle_left = static_cast<int32_t>(b.settle_until_ms - now_ms);
  LATTER_PROF_LOGI(
      "[PROF:BATT] vraw=%dmV vrest=%dmV ema=%.0fmV soc=%.1f%% disp=%.0f%% state=%c load=%s R=%dmOhm "
      "low=%d fault=%d cut=%u/%lus settle=%lds dr=%.1f%%/h (~%.0fmA) cap=%dmAh",
      b.vraw_mv, b.vrest_mv, std::isnan(b.ema_mv) ? 0.0f : b.ema_mv,
      std::isnan(b.soc_model) ? -1.0f : b.soc_model, std::isnan(b.soc_display) ? -1.0f : b.soc_display,
      b.state_char(), batt_load_name(b.load), kBattPathMilliohm, (int)b.low, (int)b.fault,
      (unsigned)b.cutoff_below_count, (unsigned long)below_s,
      (long)(settle_left > 0 ? settle_left / 1000 : 0), std::isnan(rate) ? 0.0f : rate,
      std::isnan(rate) ? 0.0f : rate * static_cast<float>(kBattCapacityMah) / 100.0f, kBattCapacityMah);
}

void hal_release_pwr_key_wake_pad() {
#if defined(LATTER_PWR_KEY_PIN) && LATTER_PWR_KEY_DEEP_SLEEP_WAKE && SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
  const gpio_num_t pin = static_cast<gpio_num_t>(LATTER_PWR_KEY_PIN);
  if (rtc_gpio_is_valid_gpio(pin)) {
    rtc_gpio_deinit(pin);
  }
#endif
}
#endif  // USE_ESP32

#ifdef USE_I2C
namespace {
[[maybe_unused]] constexpr uint8_t kAxpAddr = 0x34;
[[maybe_unused]] constexpr uint8_t kPcf85063Addr = 0x51;
static_assert(kAxpThermalFoldbackEnterC == 65.0f && kAxpThermalFoldbackClearC == 58.0f,
              "AXP2101 thermal foldback thresholds must remain 65 C enter / 58 C clear.");

[[maybe_unused]] bool axp_rd(esphome::i2c::I2CBus *bus, uint8_t reg, uint8_t *buf, size_t len = 1) {
  return bus != nullptr && bus->write_readv(kAxpAddr, &reg, 1, buf, len) == esphome::i2c::ERROR_OK;
}

[[maybe_unused]] bool axp_wr(esphome::i2c::I2CBus *bus, uint8_t reg, uint8_t val) {
  if (bus == nullptr) return false;
  const uint8_t buf[2] = {reg, val};
  return bus->write(kAxpAddr, buf, 2) == esphome::i2c::ERROR_OK;
}
}  // namespace

float hal_axp2101_read_die_temp_c(esphome::i2c::I2CBus *bus, bool &ok) {
  ok = false;
#if LATTER_DRV_PMU_AXP2101
  uint8_t tbuf[2] = {0, 0};
  if (!axp_rd(bus, 0x56, tbuf, 2)) return 0.0f;
  const int raw = ((tbuf[0] & 0x3F) << 8) | tbuf[1];
  if (raw <= 0 || raw >= 0x3FFF) return 0.0f;
  const float temp_c = 22.0f + (7274.0f - static_cast<float>(raw)) / 20.0f;
  if (temp_c < -25.0f || temp_c > 125.0f) return 0.0f;
  ok = true;
  return temp_c;
#else
  (void)bus;
  return 0.0f;
#endif
}

void hal_axp2101_thermal_charge_foldback(esphome::i2c::I2CBus *bus, bool is_charging) {
#if defined(USE_ESP32) && LATTER_DRV_PMU_AXP2101 && LATTER_HAS_BATTERY
  if (bus == nullptr) return;
  auto &tel = pmu_telemetry();
  bool ok = false;
  const float temp_c = hal_axp2101_read_die_temp_c(bus, ok);
  if (ok) {
    tel.die_temp_c = temp_c;
  }
  if (!is_charging) {
    if (tel.thermal_foldback_active) {
      uint8_t v = 0;
      if (axp_rd(bus, 0x62, &v) &&
          axp_wr(bus, 0x62, static_cast<uint8_t>((v & 0xE0) | axp2101_icc_code(kBattChargeMa)))) {
        tel.icc_ma = kBattChargeMa;
        tel.thermal_foldback_active = false;
      }
    }
    return;
  }
  if (!ok) return;
  bool next_foldback = tel.thermal_foldback_active;
  int next_icc_ma = tel.icc_ma;
  if (!step_thermal_foldback_policy(true, temp_c, kBattChargeMa, next_foldback, next_icc_ma)) return;
  uint8_t v = 0;
  if (axp_rd(bus, 0x62, &v) &&
      axp_wr(bus, 0x62, static_cast<uint8_t>((v & 0xE0) | axp2101_icc_code(next_icc_ma)))) {
    tel.thermal_foldback_active = next_foldback;
    tel.icc_ma = next_icc_ma;
    if (next_foldback) {
      ESP_LOGW("PROF", "[PROF:POWER] trig=PMU_THERMAL_FOLDBACK die=%.1fC >= %.0fC -> ICC=%dmA",
               temp_c, kAxpThermalFoldbackEnterC, next_icc_ma);
    } else {
      LATTER_PROF_LOGI("[PROF:POWER] trig=PMU_THERMAL_RESTORE die=%.1fC <= %.0fC -> ICC=%dmA",
                       temp_c, kAxpThermalFoldbackClearC, next_icc_ma);
    }
  }
#else
  (void)bus;
  (void)is_charging;
#endif
}

int hal_axp2101_read_gauge_pct(esphome::i2c::I2CBus *bus) {
#if LATTER_DRV_PMU_AXP2101
  uint8_t gauge = 0xFF;
  if (!axp_rd(bus, 0xA4, &gauge, 1) || gauge > 100) return -1;
  return static_cast<int>(gauge);
#else
  (void)bus;
  return -1;
#endif
}

void enter_axp2101_hibernate_or_alarm_sleep(esphome::i2c::I2CBus *bus, int32_t sec_until_alarm) {
#ifdef USE_ESP32
  BatteryModel &batt = battery_model();
  if (batt.cutoff_tripped && sec_until_alarm > 0) {
    ESP_LOGW("power", "Battery at cutoff: powering off instead of alarm-sleep (alarm in %lds)", (long)sec_until_alarm);
    sec_until_alarm = -1;
  }

  // Boards whose PWR key cannot wake ESP32 deep sleep (non-LP GPIO PWR keys):
  // On battery, never enter rail-on deep sleep (which would strand the user until the timer fires);
  // instead cut AXP2101 rails cleanly (0x10=0x01) so a single PWRON press cold-boots the board.
#if LATTER_DRV_PMU_AXP2101
  if (!can_wake_for_on_battery_alarm() && sec_until_alarm > 0 && bus != nullptr) {
    uint8_t stat0 = 0;
    const bool vbus_present = axp_rd(bus, 0x00, &stat0, 1) && ((stat0 & 0x20) != 0);
    if (!vbus_present) {
      ESP_LOGD("power", "On battery without LP wake key: powering off cleanly via AXP2101 (skipping alarm in %lds)",
               (long)sec_until_alarm);
      sec_until_alarm = -1;
    }
  }
#endif

#if defined(LATTER_PWR_KEY_PIN) && LATTER_PWR_KEY_DEEP_SLEEP_WAKE
#if defined(SOC_PM_SUPPORT_EXT0_WAKEUP) && SOC_PM_SUPPORT_EXT0_WAKEUP
  esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(LATTER_PWR_KEY_PIN), LATTER_PWR_KEY_ACTIVE_HIGH ? 1 : 0);
#elif defined(SOC_PM_SUPPORT_EXT1_WAKEUP) && SOC_PM_SUPPORT_EXT1_WAKEUP
  esp_sleep_enable_ext1_wakeup_io(
      1ULL << LATTER_PWR_KEY_PIN,
      LATTER_PWR_KEY_ACTIVE_HIGH ? ESP_EXT1_WAKEUP_ANY_HIGH : ESP_EXT1_WAKEUP_ANY_LOW);
#else
#error "LATTER_PWR_KEY_DEEP_SLEEP_WAKE requires EXT0 or EXT1 wakeup support"
#endif
#endif
#ifdef USE_WIFI
  // Mirror esphome#22715 (espressif/esp-idf#19443): leave the AP cleanly before esp_deep_sleep_start()
  // or AXP2101 power-off so esp_wifi_stop() never retransmits 32 duplicate PMF Disassociation frames.
  // On early cold-boot battery cutoff Wi-Fi is uninitialized, so esp_wifi_sta_get_ap_info() returns immediately.
  wifi_ap_record_t ap_info;
  if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
    ESP_LOGD("power", "Disconnecting Wi-Fi station cleanly before hibernate/deep sleep");
    (void)esp_wifi_disconnect();
    esphome::delay(100);
  }
#endif
  if (sec_until_alarm > 0 && sec_until_alarm <= 43200) {
    uint64_t wake_sec = static_cast<uint64_t>((sec_until_alarm > 90) ? (sec_until_alarm - 90) : 15);
    ESP_LOGD("power", "Armed alarm in %lds: entering timer-wake deep sleep (wake in %llus, AXP2101 rails kept ON)",
             (long)sec_until_alarm, (unsigned long long)wake_sec);
    esp_sleep_enable_timer_wakeup(wake_sec * 1000000ULL);
#if defined(LATTER_C6_RESET_PIN) && !defined(CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
    gpio_set_level(static_cast<gpio_num_t>(LATTER_C6_RESET_PIN), 0);
    gpio_hold_en(static_cast<gpio_num_t>(LATTER_C6_RESET_PIN));
#endif
    esp_deep_sleep_start();
    return;
  }
#if LATTER_DRV_PMU_AXP2101
  if (bus != nullptr) {
    const uint16_t rec_mv = batt.vraw_mv > 0 ? static_cast<uint16_t>(batt.vraw_mv) : 0U;
    const uint8_t rec_soc = std::isnan(batt.soc_display) ? 0xFF : static_cast<uint8_t>(std::lround(batt.soc_display));
    const uint8_t rec[4] = {static_cast<uint8_t>(kHibRecordMagic | (static_cast<uint8_t>(batt.hib_reason) & 0x0F)),
                            static_cast<uint8_t>(rec_mv >> 8), static_cast<uint8_t>(rec_mv & 0xFF), rec_soc};
    for (uint8_t i = 0; i < 4; i++) {
      axp_wr(bus, static_cast<uint8_t>(0x04 + i), rec[i]);
    }
    ESP_LOGD("power", "AXP2101 power-off: reason=%s vbat=%umV soc=%u", hibernate_reason_name(rec[0] & 0x0F),
             (unsigned)rec_mv, (unsigned)rec_soc);
    if (!axp_wr(bus, 0x10, 0x01)) {
      ESP_LOGW("power", "AXP2101 power-off write (0x10=0x01) failed; falling back to ESP deep sleep");
    }
  }
#else
  (void)bus;
#endif
  esphome::delay(100);
  esp_deep_sleep_start();
#else
  (void)bus;
  (void)sec_until_alarm;
#endif
}

void hal_axp2101_boot_battery_check(esphome::i2c::I2CBus *bus) {
#if defined(USE_ESP32) && LATTER_DRV_PMU_AXP2101
  if (bus == nullptr) return;
  uint8_t stat0 = 0;
  if (!axp_rd(bus, 0x00, &stat0, 1)) return;
  const bool vbus_good = (stat0 & 0x20) != 0;
  const bool bat_present = (stat0 & 0x08) != 0;
  if (vbus_good || !bat_present) return;
  int best_mv = -1;
  for (int i = 0; i < 3; i++) {
    uint8_t vbuf[2] = {0, 0};
    if (axp_rd(bus, 0x34, vbuf, 2)) {
      const int mv = ((vbuf[0] & 0x3F) << 8) | vbuf[1];
      if (mv > best_mv) best_mv = mv;
      if (best_mv > BatteryModel::kBootCutoffMv) break;
    }
    if (i < 2) esphome::delay(20);
  }
  if (best_mv < BatteryModel::kVbatMinValidMv || best_mv > BatteryModel::kBootCutoffMv) return;
  ESP_LOGW("PROF", "[PROF:POWER] trig=CRITICAL_BATT_BOOT vbat=%dmV <= %dmV on battery -> power off", best_mv,
           BatteryModel::kBootCutoffMv);
  BatteryModel &batt = battery_model();
  batt.vraw_mv = best_mv;
  batt.soc_display = 0.0f;
  batt.cutoff_tripped = true;
  batt.hib_reason = HibernateReason::CRITICAL;
  enter_axp2101_hibernate_or_alarm_sleep(bus, -1);
#else
  (void)bus;
#endif
}

void hal_init_axp2101(esphome::i2c::I2CBus *bus) {
#if defined(USE_ESP32) && LATTER_DRV_PMU_AXP2101
  if (bus == nullptr) return;

  for (uint8_t reg = 0x40; reg <= 0x42; reg++) axp_wr(bus, reg, 0x00);
  for (uint8_t reg = 0x48; reg <= 0x4A; reg++) axp_wr(bus, reg, 0xFF);

  uint8_t v = 0;
  if (axp_rd(bus, 0x30, &v)) {
    uint8_t adc_en = static_cast<uint8_t>(v | 0x05);
#if LATTER_PMU_TS_DISABLE
    adc_en = static_cast<uint8_t>(adc_en & ~0x02);
#endif
    axp_wr(bus, 0x30, adc_en);
  }
#if LATTER_PMU_TS_DISABLE
  if (axp_rd(bus, 0x50, &v)) axp_wr(bus, 0x50, static_cast<uint8_t>((v & 0xF0) | 0x10));
#endif

#if defined(LATTER_PMU_DCDC_KEEP_MASK)
  static_assert((LATTER_PMU_DCDC_KEEP_MASK & 0x01) != 0, "LATTER_PMU_DCDC_KEEP_MASK must keep DCDC1 (SoC 3V3)");
  if (axp_rd(bus, 0x80, &v)) axp_wr(bus, 0x80, static_cast<uint8_t>(v & (0xE0 | (LATTER_PMU_DCDC_KEEP_MASK & 0x1F))));
#endif
#if defined(LATTER_PMU_LDO_KEEP_MASK)
  if (axp_rd(bus, 0x90, &v)) axp_wr(bus, 0x90, static_cast<uint8_t>(v & (LATTER_PMU_LDO_KEEP_MASK & 0xFF)));
  if (axp_rd(bus, 0x91, &v)) axp_wr(bus, 0x91, static_cast<uint8_t>(v & (0xFE | ((LATTER_PMU_LDO_KEEP_MASK >> 8) & 0x01))));
#endif

#if LATTER_HAS_BATTERY
  static_assert(kBattChargeMa >= 100 && kBattChargeMa <= 1000, "charge current outside the AXP2101 range");
  if (axp_rd(bus, 0x62, &v)) axp_wr(bus, 0x62, static_cast<uint8_t>((v & 0xE0) | axp2101_icc_code(kBattChargeMa)));
  if (axp_rd(bus, 0x61, &v)) axp_wr(bus, 0x61, static_cast<uint8_t>((v & 0xF0) | (kBattPrechargeMa / 25)));
  if (axp_rd(bus, 0x63, &v)) axp_wr(bus, 0x63, static_cast<uint8_t>((v & 0xE0) | 0x10 | (kBattTermMa / 25)));
  if (axp_rd(bus, 0x64, &v)) axp_wr(bus, 0x64, static_cast<uint8_t>((v & 0xF8) | kBattCvCode));
#endif

  {
    uint8_t rec[4] = {0, 0, 0, 0};
    bool rec_ok = true;
    for (uint8_t i = 0; i < 4; i++) rec_ok = axp_rd(bus, static_cast<uint8_t>(0x04 + i), &rec[i]) && rec_ok;
    HibernateRecord &prev = battery_model().prev_hib;
    if (rec_ok && (rec[0] & 0xF0) == kHibRecordMagic) {
      prev.valid = true;
      prev.reason = rec[0] & 0x0F;
      prev.mv = static_cast<uint16_t>((rec[1] << 8) | rec[2]);
      prev.soc = rec[3];
    }
    for (uint8_t i = 0; i < 4; i++) axp_wr(bus, static_cast<uint8_t>(0x04 + i), 0x00);
  }

  uint8_t r62 = 0, r64 = 0;
  axp_rd(bus, 0x62, &r62);
  axp_rd(bus, 0x64, &r64);
  const uint8_t icc = r62 & 0x1F;
  const int icc_ma = (icc <= 8) ? (icc * 25) : (200 + (icc - 8) * 100);
  auto &tel = pmu_telemetry();
  axp_rd(bus, 0x20, &tel.on_src);
  axp_rd(bus, 0x21, &tel.off_src);
  tel.cv_reg = r64;
  tel.icc_ma = icc_ma;
  tel.boot_valid = true;
#if !defined(ESPHOME_LOG_LEVEL) || (ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_DEBUG)
  uint8_t r61 = 0, r63 = 0, r80 = 0, r90 = 0, r91 = 0, r30 = 0, r50 = 0, r27 = 0, r16 = 0, r18 = 0, r24 = 0;
  axp_rd(bus, 0x61, &r61);
  axp_rd(bus, 0x63, &r63);
  axp_rd(bus, 0x16, &r16);
  axp_rd(bus, 0x18, &r18);
  axp_rd(bus, 0x24, &r24);
  axp_rd(bus, 0x80, &r80);
  axp_rd(bus, 0x90, &r90);
  axp_rd(bus, 0x91, &r91);
  axp_rd(bus, 0x30, &r30);
  axp_rd(bus, 0x50, &r50);
  axp_rd(bus, 0x27, &r27);
  static const int kCvMv[8] = {0, 4000, 4100, 4200, 4350, 4400, 0, 0};
  ESP_LOGD("pmu",
           "AXP2101: ICC=%dmA (0x62=0x%02X) IPRE=%dmA ITERM=%dmA%s CV=%dmV (0x%02X) cell=%dmAh "
           "DCDC=0x%02X LDO0=0x%02X LDO1=0x%02X ADC=0x%02X TS=0x%02X PWRON=0x%02X ILIM=0x%02X CHG=0x%02X VOFF=0x%02X",
           icc_ma, r62, (r61 & 0x0F) * 25, (r63 & 0x0F) * 25, (r63 & 0x10) ? "" : "(off)", kCvMv[r64 & 0x07], r64,
           kBattCapacityMah, r80, r90, r91, r30, r50, r27, r16, r18, r24);
#endif

  // Immediately seed USB/VBUS and initial battery voltage/SoC at t = 0 so on_boot: -100 power policy
  // and Frame #1 render accurate docked/battery state without waiting for the 1,000 ms PMU poll tick.
  auto &rs = runtime_state();
  uint8_t stat0 = 0;
  if (axp_rd(bus, 0x00, &stat0, 1)) {
    const bool vbus_good = (stat0 & 0x20) != 0;
    const bool bat_present = (stat0 & 0x08) != 0;
    const bool vbus = vbus_good || !bat_present;
    rs.hw_usb_connected = vbus;
    uint8_t chg_state = static_cast<uint8_t>(ChargePhase::IDLE);
    bool is_charging = false;
    if (vbus) {
      uint8_t stat1 = 0;
      if (axp_rd(bus, 0x01, &stat1, 1)) {
        chg_state = stat1 & 0x07;
        is_charging = (((stat1 >> 5) & 0x03) == 1) && (chg_state < 4);
      }
    }
    rs.hw_batt_charging = is_charging;
#if LATTER_HAS_BATTERY
    if (bat_present) {
      uint8_t vbuf[2] = {0, 0};
      if (axp_rd(bus, 0x34, vbuf, 2)) {
        const int vbat_mv = ((vbuf[0] & 0x3F) << 8) | vbuf[1];
        const int hw_gauge = hal_axp2101_read_gauge_pct(bus);
        if (hw_gauge >= 0) {
          tel.gauge_raw = hw_gauge;
        }
        const uint32_t boot_ms = esphome::millis();
        BatteryModel &bm = battery_model();
        if (bm.prev_hib.valid && bm.prev_hib.soc <= 100U && bm.prev_hib.mv >= BatteryModel::kVbatMinValidMv) {
          bm.seed_from_saved_soc(bm.prev_hib.soc, bm.prev_hib.mv);
        } else {
          const esp_reset_reason_t rr = esp_reset_reason();
          if (rr != ESP_RST_POWERON && rr != ESP_RST_BROWNOUT && s_rtc_batt_snap.magic == kRtcBattSnapMagic &&
              s_rtc_batt_snap.checksum ==
                  rtc_batt_checksum(s_rtc_batt_snap.vraw_mv, s_rtc_batt_snap.soc, s_rtc_batt_snap.on_batt) &&
              s_rtc_batt_snap.on_batt != 0U) {
            bm.seed_from_saved_soc(s_rtc_batt_snap.soc, s_rtc_batt_snap.vraw_mv);
          }
        }
        // AXP2101 REG A4 OTP gauge is uncalibrated telemetry only (stored in tel.gauge_raw); pass -1 to OCV model.
        bm.update(vbat_mv, !vbus, static_cast<ChargePhase>(chg_state), BattLoad::SCREEN,
                  boot_ms == 0U ? 1U : boot_ms, -1, kBattCapacityMah, tel.icc_ma);
        hal_battery_save_rtc_snapshot(bm);
        if (!std::isnan(bm.soc_display)) {
          rs.hw_batt_level = std::round(bm.soc_display);
        }
        if (bm.vraw_mv > 0) {
          rs.hw_batt_voltage = static_cast<float>(bm.vraw_mv) / 1000.0f;
        }
        latter_runtime().update_battery_level_sensor();
      }
    }
#endif
  }
#else
  (void)bus;
#endif
}

bool hal_rtc_restore_system_clock(esphome::i2c::I2CBus *bus) {
#if defined(USE_ESP32) && LATTER_DRV_RTC_PCF85063
  if (bus == nullptr) return false;
  uint8_t reg[7] = {};
  const uint8_t start_reg = 0x04;
  if (bus->write_readv(kPcf85063Addr, &start_reg, 1, reg, sizeof(reg)) != esphome::i2c::ERROR_OK) {
    return false;
  }
  int64_t epoch64 = 0;
  if (!pcf85063_regs_to_epoch(reg, epoch64)) {
    ESP_LOGD("rtc", "PCF85063 clock not yet valid (reg04=0x%02X year_bcd=0x%02X)", reg[0], reg[6]);
    return false;
  }
  const time_t cur = std::time(nullptr);
  if (cur < static_cast<time_t>(1735689600LL)) {
    struct timeval tv {};
    tv.tv_sec = static_cast<time_t>(epoch64);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    ESP_LOGD("rtc", "Restored system UTC clock from PCF85063 RTC (epoch=%lld)",
             static_cast<long long>(epoch64));
  }
  return true;
#else
  (void)bus;
  return false;
#endif
}

bool hal_rtc_sync_from_system_clock(esphome::i2c::I2CBus *bus) {
#if defined(USE_ESP32) && LATTER_DRV_RTC_PCF85063
  if (bus == nullptr) return false;
  const time_t now = std::time(nullptr);
  if (now < static_cast<time_t>(1735689600LL)) return false;

  static uint32_t s_last_sync_ms = 0;
  static int64_t s_last_sync_epoch = 0;
  const uint32_t now_ms = esphome::millis();
  if (s_last_sync_ms != 0U && (now_ms - s_last_sync_ms) < 60000U) {
    const int64_t expected_epoch = s_last_sync_epoch + static_cast<int64_t>((now_ms - s_last_sync_ms) / 1000U);
    const int64_t drift = static_cast<int64_t>(now) - expected_epoch;
    if (drift >= -2 && drift <= 2) {
      return false;
    }
  }

  struct tm tm_utc {};
  if (gmtime_r(&now, &tm_utc) == nullptr) return false;
  const int full_year = tm_utc.tm_year + 1900;
  if (full_year < 2025 || full_year > 2099) return false;

  // Ensure PCF85063 Control_1 (0x00) runs continuously (STOP=0) in 24-hour mode (12_24=0).
  uint8_t ctrl1 = 0;
  const uint8_t ctrl1_reg = 0x00;
  bool ctrl1_fixed = false;
  if (bus->write_readv(kPcf85063Addr, &ctrl1_reg, 1, &ctrl1, 1) == esphome::i2c::ERROR_OK &&
      (ctrl1 & 0x22U) != 0U) {
    const uint8_t fix_ctrl1[2] = {0x00, static_cast<uint8_t>(ctrl1 & ~0x22U)};
    bus->write(kPcf85063Addr, fix_ctrl1, sizeof(fix_ctrl1));
    ctrl1_fixed = true;
  }

  // Skip redundant 60s I2C register writes when PCF85063 already matches system UTC within < 2s.
  if (!ctrl1_fixed) {
    uint8_t cur_regs[7] = {};
    const uint8_t start_reg = 0x04;
    int64_t cur_rtc_epoch = 0;
    if (bus->write_readv(kPcf85063Addr, &start_reg, 1, cur_regs, sizeof(cur_regs)) == esphome::i2c::ERROR_OK &&
        pcf85063_regs_to_epoch(cur_regs, cur_rtc_epoch)) {
      const int64_t hw_drift = static_cast<int64_t>(now) - cur_rtc_epoch;
      if (hw_drift > -2 && hw_drift < 2) {
        s_last_sync_ms = (now_ms == 0U) ? 1U : now_ms;
        s_last_sync_epoch = static_cast<int64_t>(now);
        return false;
      }
    }
  }

  const int sec = tm_utc.tm_sec > 59 ? 59 : (tm_utc.tm_sec < 0 ? 0 : tm_utc.tm_sec);
  const uint8_t pkt[8] = {
      0x04,
      static_cast<uint8_t>(rtc_bcd_encode(sec) & 0x7FU),  // bit 7 VL/OS = 0 (oscillator integrity valid)
      static_cast<uint8_t>(rtc_bcd_encode(tm_utc.tm_min) & 0x7FU),
      static_cast<uint8_t>(rtc_bcd_encode(tm_utc.tm_hour) & 0x3FU),
      static_cast<uint8_t>(rtc_bcd_encode(tm_utc.tm_mday) & 0x3FU),
      static_cast<uint8_t>(tm_utc.tm_wday & 0x07U),
      static_cast<uint8_t>(rtc_bcd_encode(tm_utc.tm_mon + 1) & 0x1FU),
      rtc_bcd_encode(full_year - 2000),
  };
  if (bus->write(kPcf85063Addr, pkt, sizeof(pkt)) != esphome::i2c::ERROR_OK) {
    return false;
  }
  s_last_sync_ms = (now_ms == 0U) ? 1U : now_ms;
  s_last_sync_epoch = static_cast<int64_t>(now);
  ESP_LOGD("rtc", "Synced PCF85063 RTC from system UTC clock (%04d-%02d-%02d %02d:%02d:%02dZ)",
           full_year, tm_utc.tm_mon + 1, tm_utc.tm_mday, tm_utc.tm_hour, tm_utc.tm_min, sec);
  return true;
#else
  (void)bus;
  return false;
#endif
}

namespace {

#if LATTER_DRV_PMU_AXP2101
class Axp2101PmuDriver final : public hal::IBatteryPmu {
 public:
  void bind(esphome::i2c::I2CBus *bus) noexcept { bus_ = bus; }

  const char *name() const noexcept override { return "axp2101"; }
  bool present() const noexcept override { return bus_ != nullptr; }

  void boot_battery_check() noexcept override {
    if (bus_ != nullptr) {
      hal_axp2101_boot_battery_check(bus_);
    }
  }

  void init() noexcept override {
    if (bus_ != nullptr) {
      hal_init_axp2101(bus_);
    }
  }

  void poll_1s(uint32_t now_ms, bool voice_active, bool audio_load,
               int display_power_state) noexcept override {
#ifdef USE_ESP32
    if (bus_ == nullptr) return;
    auto &rs = runtime_state();
    auto &bm = battery_model();
    const bool near_cutoff =
        !rs.hw_usb_connected &&
        (bm.cutoff_below_count > 0 || (bm.has_sample && bm.vrest_mv <= BatteryModel::kFastSampleMv));
    if (voice_active && !near_cutoff) return;
    const bool quiet = !rs.hw_usb_connected && (display_power_state == 2) && !audio_load;

    bool vbus = rs.hw_usb_connected;
    if (!quiet || last_stat0_ms_ == 0U || (now_ms - last_stat0_ms_) >= 5000U) {
      last_stat0_ms_ = (now_ms == 0U) ? 1U : now_ms;
      uint8_t stat0 = 0;
      if (axp_rd(bus_, 0x00, &stat0, 1)) {
        const bool vbus_good = (stat0 & 0x20U) != 0U;
        bat_present_ = (stat0 & 0x08U) != 0U;
        // Powered via UART USB-C with no LiPo attached (bat_present == false) => USB 5V power.
        vbus = vbus_good || !bat_present_;
        if (!usb_seeded_ || rs.hw_usb_connected != vbus) {
          usb_seeded_ = true;
          rs.hw_usb_connected = vbus;
          latter_runtime().on_usb_power_changed(vbus, now_ms);
        }
      }
    }

    uint8_t chg_state = static_cast<uint8_t>(ChargePhase::IDLE);
    bool is_charging = false;
    bool stat1_valid = !vbus;
    if (vbus) {
      uint8_t stat1 = 0;
      if (axp_rd(bus_, 0x01, &stat1, 1)) {
        stat1_valid = true;
        chg_state = stat1 & 0x07U;
        is_charging = (((stat1 >> 5) & 0x03U) == 1U) && (chg_state < 4U);
        if ((stat1 & 0x67U) != last_stat1_) {
          last_stat1_ = stat1 & 0x67U;
          if (!bm.fault && profiler_enabled()) {
            uint8_t r0 = 0, r50 = 0, r48 = 0, r36 = 0, r37 = 0;
            axp_rd(bus_, 0x00, &r0, 1);
            axp_rd(bus_, 0x50, &r50, 1);
            axp_rd(bus_, 0x48, &r48, 1);
            axp_rd(bus_, 0x36, &r36, 1);
            axp_rd(bus_, 0x37, &r37, 1);
            LATTER_PROF_LOGI(
                "[PROF:POWER] trig=CHG_STATE stat0=0x%02X stat1=0x%02X phase=%u dir=%u "
                "ts_cfg=0x%02X ts_raw=%u temp_irq=0x%X",
                r0, stat1, static_cast<unsigned>(chg_state),
                static_cast<unsigned>((stat1 >> 5) & 0x03U), r50,
                static_cast<unsigned>(((r36 & 0x3F) << 8) | r37),
                static_cast<unsigned>(r48 & 0x0F));
          }
        }
      } else {
        is_charging = rs.hw_batt_charging;
      }
    } else {
      last_stat1_ = 0xFFU;
    }

    if (bat_present_ && stat1_valid) {
      bm.note_charger_phase(vbus, static_cast<ChargePhase>(chg_state), now_ms);
    }
    if (bm.fault && !fault_logged_) {
      ESP_LOGW("PROF", "[PROF:POWER] trig=BATT_FAULT vraw=%dmV cycles=%u", bm.vraw_mv,
               static_cast<unsigned>(bm.rapid_done_cycles));
    }
    fault_logged_ = bm.fault;

    if (stat1_valid) {
      hal_axp2101_thermal_charge_foldback(bus_, is_charging);
      const bool pub_charging = is_charging && !bm.fault;
      rs.hw_batt_charging = pub_charging;
      const char *chg_text =
          bat_present_ ? battery_charge_state_text(!vbus, chg_state, bm.fault) : "No Battery";
      latter_runtime().on_battery_status_updated(pub_charging, chg_text, now_ms);
    }

    if (bat_present_ && bm.sample_due(now_ms, quiet)) {
      uint8_t vbuf[2] = {0, 0};
      if (axp_rd(bus_, 0x34, vbuf, 2)) {
        const int vbat_mv = ((vbuf[0] & 0x3F) << 8) | vbuf[1];
        if (profiler_enabled()) {
          const int hw_gauge = hal_axp2101_read_gauge_pct(bus_);
          if (hw_gauge >= 0) {
            pmu_telemetry().gauge_raw = hw_gauge;
          }
        }
        BattLoad load = BattLoad::QUIET;
        if (audio_load) {
          load = BattLoad::AUDIO;
        } else if (display_power_state != 2) {
          load = BattLoad::SCREEN;
        }
        // Pass -1 for hw_gauge_pct: AXP2101 REG A4 OTP gauge is uncalibrated telemetry only.
        const bool cutoff = bm.update(
            vbat_mv, !vbus, static_cast<ChargePhase>(chg_state),
            load, now_ms, -1, kBattCapacityMah, pmu_telemetry().icc_ma);
        hal_battery_save_rtc_snapshot(bm);
        rs.hw_batt_level = std::isnan(bm.soc_display) ? NAN : std::round(bm.soc_display);
        if (bm.vraw_mv > 0) {
          rs.hw_batt_voltage = static_cast<float>(bm.vraw_mv) / 1000.0f;
        }
        latter_runtime().on_battery_sample_updated(cutoff, now_ms);
      }
    }
#else
    (void)now_ms;
    (void)voice_active;
    (void)audio_load;
    (void)display_power_state;
#endif
  }

  bool read_die_temp_c(float &out_temp_c) noexcept override {
    bool ok = false;
    out_temp_c = hal_axp2101_read_die_temp_c(bus_, ok);
    return ok;
  }

  int read_gauge_pct() noexcept override {
    return hal_axp2101_read_gauge_pct(bus_);
  }

  void enter_hibernate_or_alarm_sleep(int32_t sec_until_alarm) noexcept override {
    enter_axp2101_hibernate_or_alarm_sleep(bus_, sec_until_alarm);
  }

 private:
  esphome::i2c::I2CBus *bus_{nullptr};
  uint32_t last_stat0_ms_{0U};
  uint8_t last_stat1_{0xFFU};
  bool bat_present_{true};
  bool usb_seeded_{false};
  bool fault_logged_{false};
};
#endif  // LATTER_DRV_PMU_AXP2101

#if LATTER_DRV_RTC_PCF85063
class Pcf85063RtcDriver final : public hal::IRtcDriver {
 public:
  void bind(esphome::i2c::I2CBus *bus) noexcept { bus_ = bus; }

  const char *name() const noexcept override { return "pcf85063"; }
  bool present() const noexcept override { return bus_ != nullptr; }

  bool restore_system_clock() noexcept override {
    return hal_rtc_restore_system_clock(bus_);
  }

  bool sync_from_system_clock() noexcept override {
    return hal_rtc_sync_from_system_clock(bus_);
  }

 private:
  esphome::i2c::I2CBus *bus_{nullptr};
};
#endif  // LATTER_DRV_RTC_PCF85063

}  // namespace

void register_axp2101_pmu(esphome::i2c::I2CBus *bus) noexcept {
#if LATTER_DRV_PMU_AXP2101
  static Axp2101PmuDriver s_drv{};
  s_drv.bind(bus);
  hal::hal_registry().set_battery_pmu(&s_drv);
  auto &rs = runtime_state();
  rs.hw_usb_connected = false;
  rs.hw_batt_charging = false;
  rs.hw_batt_level = NAN;
  rs.hw_batt_voltage = NAN;
#else
  (void)bus;
#endif
}

void register_pcf85063_rtc(esphome::i2c::I2CBus *bus) noexcept {
#if LATTER_DRV_RTC_PCF85063
  static Pcf85063RtcDriver s_drv{};
  s_drv.bind(bus);
  hal::hal_registry().set_rtc(&s_drv);
#else
  (void)bus;
#endif
}
#endif  // USE_I2C

}  // namespace latter_core
