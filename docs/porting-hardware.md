# Porting to New Hardware

Each supported board is a concise declarative file in `boards/` whose `latter_core:` block is generated directly from its single-source facts ledger `boards/facts/<board_id>.json` (`python tools/new_board.py --sync-boards`), paired with shared chip/peripheral YAML modules in [`modules/hal/`](../modules/hal/) and compiled zero-allocation C++20 HAL drivers inside [`components/latter_core/`](../components/latter_core/) implementing [`include/hal/`](../include/hal/). Everything above the board file is shared. Porting means authoring `boards/facts/<board_id>.json`, scaffolding `boards/<board_id>.yaml` and `devices/<slug>.yaml` via `tools/new_board.py`, and syncing/validating with `tools/new_board.py --check-boards` and `tools/check_boards.py --check-docs`.

**Start from an existing board in [`boards/`](../boards/) alongside [`boards/facts/`](../boards/facts/) and `tools/new_board.py`.**

---

## 1. Required IDs

The core components (`LatterRuntime` in `components/latter_core/` and `LatterUiBridge` in `components/latter_ui/`) bind these ESPHome IDs automatically in Python codegen (optional IDs are only required when that capability/module is included):

| ID | Component | Notes |
| :--- | :--- | :--- |
| `disp1` | `display` | Full-frame buffer in PSRAM. `modules/gui.yaml` adds its render lambda with `!extend`; `LatterUiBridge` drives dirty-band / MIPI-DSI partial flushes. |
| `touch_screen` | `touchscreen` | First-party `platform: latter_core` capacitive multi-touch driver delivering `TouchFrame[5]` directly into `IUiBridge::on_touch_frame()`. |
| `boot_button` | `binary_sensor` | `system_core.yaml` extends it: wake, dismiss alerts, game button, or start/stop a voice turn. |
| `bus_internal` | `i2c` | Shared I2C bus for PMU, IMU, codecs, RTC, and touch. |
| `latter_mic` | `microphone` | 16 kHz (`audio_in_rate`) mono `resampler` microphone over `latter_mic_i2s` on the 48 kHz I2S bus. |
| `physical_speaker` | `speaker` | Set `timeout: 4s` (longer than the 3 s idle power-down so gaps between tracks never stop I2S clocks under a powered amplifier). |
| `speaker_enable` | `switch` | Amplifier enable. Only `LatterRuntime` turns it on, after I2S clocks run. |
| `wifi_ctrl` | `wifi` | Defined in Wi-Fi device files (Ethernet-only builds omit `wifi:` — Wi-Fi policy code is `#ifdef USE_WIFI`-guarded). |
| `ble_ctrl` | `latter_beacon` | Optional raw-HCI advertising-only iBeacon (VHCI on ESP32-S3, `esp_hosted` on ESP32-P4). When omitted, manifest emits `"beacon":null`. |
| `latter_firmware_update` | `update` | Defined in the device file. |

## 2. Pluggable Zero-Alloc C++20 HAL Interfaces (`include/hal/`)

There are **zero YAML HAL scripts** (`hal_*`) to implement or duplicate per board. Instead, `LatterRuntime` registers concrete, zero-allocation C++20 driver instances into `latter_core::hal::HalRegistry` (`include/hal/hal_registry.h`) at boot based on the typed `latter_core.drivers:` and `latter_core.power.hibernate_holds:` declarations generated from `boards/facts/<board_id>.json`. Unpopulated slots default to static `Null*` implementations so call sites never branch on board names or null pointers:

| Interface (`include/hal/`) | Concrete Driver(s) (`components/latter_core/`) | Selected By | Responsibility |
| :--- | :--- | :--- | :--- |
| `IAudioCodec` (`audio_codec.h`) | `Es8311AudioCodecDriver` (`audio_es8311.cpp`) | `drivers.audio_codec: es8311 \| es8311_es7210 \| none` | 5 mA low-EMI I2S clocks, GPIO Matrix `MCLK` gating, soft-ramp DAC mute, standby, ADC CSM latch, and hibernate cutoff |
| `IBatteryPmu` (`battery_pmu.h`) | `Axp2101BatteryPmu` (`power_battery.cpp`) | `drivers.pmu: axp2101 \| none` | Boot battery cutoff guard, rail keep-masks, 0.5C charge current (`<= 500 mA`), `65 °C` thermal foldback, 1 Hz VBUS/VBAT/fuel-gauge polling, and hibernate/alarm sleep |
| `IRtcDriver` (`rtc_driver.h`) | `Pcf85063RtcDriver` (`power_battery.cpp`) | `drivers.rtc: pcf85063 \| none` | Battery-backed I2C hardware RTC clock restore at boot and drift-checked UTC synchronization |
| `IImuDriver` (`imu_driver.h`) | `Qmi8658ImuDriver` (`imu_qmi8658.cpp`) | `drivers.imu: qmi8658 \| none` | Generic `ImuPowerMode` (`Off`, `AccelOnly`, `AccelAndGyro`, `WakeOnMotion`), hardware WoM `INT1` qualification, and hibernate power-down |
| `IPowerSleepHal` (`power_sleep.h`) | `EspPowerSleepHal` (`pm_light_sleep.cpp`) | `chip:` + `power.hibernate_holds:` | Single `latter_awake` lock (`pm_apply`), S3 light-sleep wake pins / P4 fixed-CPLL quiet loop, wake-grace windows, and declarative deep-sleep GPIO holds (`[{pin, level}]`) |
| `ITouchDriver` (`touch_driver.h`) | `LatterTouchscreen` (`touch_hal.cpp` / `touchscreen.py`) | `touchscreen: platform: latter_core` | IRAM GPIO edge ISR wake, non-blocking `reset_pin` recovery, `8–16 ms` active tracking, hardware-verified `0 ms` lift, and direct `TouchFrame[5]` delivery into `IUiBridge::on_touch_frame()` |

**Audio bus (full duplex at 48 kHz is required):**
- **One full-duplex I2S bus**: set `full_duplex: true` on the bus and run the codecs, `physical_speaker`, and `latter_mic_i2s` at `audio_out_rate` (`"48000"`). `latter_mic` is a `resampler` microphone converting to `audio_in_rate` (`"16000"`) inside the I2S reader callback for wake word and voice assistant.
- **Single-codec vs dual-codec boards**: include `modules/hal/audio_es8311_duplex.yaml` (single ES8311 DAC+ADC, as on `waveshare_p4_35.yaml`) or `modules/hal/audio_es8311_es7210_duplex.yaml` (ES8311 DAC + ES7210 ADC sharing BCLK/WS/MCLK, as on S3 boards and `waveshare_p4_86_panel.yaml`).
- **Never add a `resampler` speaker**: every output source arrives at `audio_out_rate`, and local FLAC chimes/alarms come from `sounds/<audio_out_rate>/` (`python tools/gen_sounds.py`).

## 3. Shared `modules/hal/` YAML & `components/latter_core/` C++ HAL drivers

### Shared YAML HAL & service modules

Include only the hardware modules fitted on your board (no `*_none.yaml` stub files exist; chip HALs under `modules/hal/` are purely declarative with zero UI/audio UX coupling and zero PMU YAML wrapper):

```yaml
packages:
  latter_chip:            !include ../modules/hal/chip_esp32s3.yaml               # or chip_esp32p4.yaml (+ radio_esp32c6_sdio.yaml for Wi-Fi/BLE P4)
  latter_audio_hal:       !include ../modules/hal/audio_es8311_es7210_duplex.yaml # or audio_es8311_duplex.yaml
  latter_imu:             !include ../modules/hal/imu_qmi8658.yaml                # omit when capabilities.imu: false
  latter_battery_service: !include ../modules/battery_service.yaml                # include on any battery board (AXP2101 or custom fuel gauge)
```

### Compiled C++20 HAL drivers (`components/latter_core/` & `include/hal_*.h`)

Hardware drivers compile inside [`components/latter_core/`](../components/latter_core/) alongside interfaces in [`include/hal/`](../include/hal/) and helpers in [`include/`](../include/) (full component inventory in [Architecture](architecture.md#include--components-3-component-compiled-c20-platform)). Every chip-specific I2C bus write is gated strictly on explicit typed `drivers:` (`LATTER_DRV_*` macros)—never on generic capability flags—so third-party boards with different PMICs, IMUs, RTCs, codecs, or touch ICs never get spurious I2C traffic on `0x34`, `0x51`, `0x6B`, `0x18`/`0x40`, or `0x38`:

| File(s) | Responsibility |
| :--- | :--- |
| `power_battery.cpp` + `include/hal_battery.h` | `Axp2101BatteryPmu` (`drivers.pmu: axp2101`, `LATTER_DRV_PMU_AXP2101`), 0.5C charge current derived from `LATTER_BATTERY_MAH` (up to `20000` mAh), `65 °C` die-temperature foldback, rail keep-masks, hibernate/alarm-sleep entry, load-compensated OCV + hardware fuel-gauge `hw_gauge_pct` (`0..100`, including SoC-only gauges) SoC modeling, and `Pcf85063RtcDriver` (`drivers.rtc: pcf85063`, `LATTER_DRV_RTC_PCF85063`) |
| `imu_qmi8658.cpp` + `include/hal_imu_qmi8658.h` | `Qmi8658ImuDriver` (`drivers.imu: qmi8658`, `LATTER_DRV_IMU_QMI8658`) `ImuPowerMode` active, accelerometer-only, power-down, and hardware wake-on-motion (`INT1`) register programming |
| `include/hal_touch.h` + `touch_hal.cpp` + `touchscreen.py` | First-party `platform: latter_core` I2C multi-touch driver (`protocol: ft6336 \| ft3168 \| gt911 \| cst9217 \| cst816s`), IRAM GPIO edge ISR wake (`pm_wake_loop_from_isr` -> `App.wake_loop_threadsafe`), non-blocking `reset_pin:` + boot recovery, polymorphic FocalTech low-power monitor-mode (`0xA3` chip-ID verified), high-rate `8–16 ms` active-finger tracking, hardware-verified `0 ms` lift release, race-free `GT911` `0x814E` ack, direct `TouchFrame[5]` delivery into `IUiBridge::on_touch_frame()`, and `[PROF:TOUCH_HAL]` diagnostics |
| `include/hal_panel_power.h` | Backlight PWM (`ledc_channel_config` initialized once, active-low `en_inverted`, or `custom` via `hw_set_backlight_level`), and `mipi_spi` DCS `0x10 SLPIN` / `0x11 SLPOUT` panel sleep templates |
| `audio_es8311.cpp` + `include/audio_router.h` | `Es8311AudioCodecDriver` (`drivers.audio_codec: es8311 \| es8311_es7210`, `LATTER_DRV_CODEC_ES8311` / `LATTER_DRV_CODEC_ES7210`) 5 mA low-EMI clocks, GPIO Matrix `MCLK` gating, soft-ramp DAC mute, and low-power standby/wake transitions |
| `pm_light_sleep.cpp` + `include/hal_{sleep_pm,radio_policy,display_lifecycle}.h` | `EspPowerSleepHal` (`latter_awake` power-management lock via `hal_power_sleep().apply()` / `pm_apply()`), declarative `power.hibernate_holds` GPIO hold/release, `DisplayLifecycleController`, light-sleep wake-pin critical section & ISR edge re-delivery, `< 1 ms` `latter_beacon` pause/resume, and `#ifdef USE_WIFI`-guarded Wi-Fi modem-sleep policy |
| `latter_runtime.{h,cpp}` + `esphome_bridge.{h,cpp}` | Native C++20 `LatterRuntime` (`esphome::Component` implementing `ILatterRuntime`) owning power, audio, voice, timers, fetchers, OTA, and `WiFiPowerSaveListener`; `esphome_bridge.h` holds `ESPHOME_VERSION_CODE` `static_assert`, `get_mipi_dsi_buffer` + `mark_mipi_dsi_dirty_rect`, and throttled OTA lifecycle handlers (`handle_ota_*`) |

- **QMI8658 interrupt:** set `imu_int1_pin` in `substitutions:` to match `latter_core.power.imu_int1_pin`. With the screen off, raise-to-wake arms hardware wake-on-motion instead of polling the accelerometer.
- **Axis inversions:** apply board-specific axis inversions (`- multiply: -1.0` via `!extend`) in the board file, not in the shared module.

## 4. Single-Source Board Descriptors & Typed `latter_core:` Schema

`boards/facts/<board_id>.json` is the single source of truth for board geometry, capabilities, typed driver selections, and deep-sleep GPIO hold pins. `python tools/new_board.py --sync-boards` renders the marker-wrapped `latter_core:` YAML block inside each `boards/<board_id>.yaml` (verified in CI by `tools/new_board.py --check-boards` and `tools/check_boards.py --check-docs`). `components/latter_core/__init__.py` validates every key at ESPHome config time and emits both the `LATTER_*` defines and the generated single-source `latter_board_config.h` header (compile-time `kAutoFonts` `static_assert` parity with `modules/gui.yaml` fonts — never raw `-DLATTER_*` `build_flags`):

```yaml
# BEGIN GENERATED: tools/new_board.py --sync-boards (do not edit by hand)
latter_core:
  board_id: my_board_id
  ble_minor: 6
  chip: esp32s3               # esp32s3 | esp32p4
  psram_mb: 8
  display:
    width: 480
    height: 480
    ppi: 313                  # diagonal pixels / active-area diagonal inches
    round: false
    ips: false
    dcs_sleep: true
    touch_int_pin: 11
    touch_rst_pin: 40
  power:
    battery_mah: 1000         # fitted cell (0..20000, matching boards/facts power.battery_mah)
    pwr_key_pin: 16
    pwr_key_active_high: true
    pwr_key_deep_sleep_wake: true
    action_btn_pin: 18
    imu_int1_pin: 17
    pmu_ts_disable: true
    pmu_dcdc_keep_mask: 0x01
    pmu_ldo_keep_mask: 0x001
    hibernate_holds:          # declarative deep-sleep GPIO holds (level: 0=LOW, 1=HIGH)
      - {pin: 46, level: 0}
      - {pin: 12, level: 1}
  audio:
    out_rate: 48000
    out_channels: 1
    out_bits: 16
    in_rate: 16000
  capabilities:
    imu: true
    battery: true
    rtc: false
    stationary: false
    wearable: false
    hw_jpeg: false            # true on ESP32-P4 hardware JPEG panels
  drivers:                    # typed driver selection (default: none)
    pmu: axp2101              # none | axp2101
    rtc: none                 # none | pcf85063
    imu: qmi8658              # none | qmi8658
    audio_codec: es8311_es7210 # none | es8311 | es8311_es7210
# END GENERATED: tools/new_board.py
```

`display.ppi` (`LATTER_PANEL_PPI`) converts physical millimetre touch and typography thresholds in `UiLayout`. See [Device UI design guide → Per-board adaptation](device-ui-design.md#6-per-board-adaptation).

Optional `latter_core:` keys:

| Schema Path | Generated Macro(s) / Binding & When |
| :--- | :--- |
| `backlight.{pin, en_pin, en_inverted, inverted, custom}` | `LATTER_BACKLIGHT_*` — LCD panels with PWM/analog-dimmed backlight, active-low `EN` (`en_inverted: true`), or custom driver (`custom: true` binding `rs.hw_set_backlight_level`) |
| `backlight.{pwm_hz, pwm_bits, duty_min_pm, duty_max_pm}` | `LATTER_BACKLIGHT_PWM_*` / `DUTY_*_PM` — PWM frequency, resolution, and usable duty window in permille (`0..1000`; use `>= 5000 Hz` for RC-filtered analog-dimming boost converters) |
| `backlight.{subfloor_toe_pct, subfloor_min_q8}` | `LATTER_BACKLIGHT_SUBFLOOR_*` — RGB565 Bayer-dithered sub-floor luma toe (`0..50%` toe / `1..255` Q8 minimum gain) for bistable analog-dimming drivers |
| `display.{dc_pin, corner_r, view_scale, dsi_iram_safe, bri_gamma_x100, bri_dcs_min, bri_dcs_max}` | 1-lane SPI DC pin, custom bezel corner radius, isotropic `view_scale` multiplier (`0.75..2.0`, `LATTER_VIEW_SCALE_PCT`), MIPI-DSI IRAM-safe OTA throttling, and panel brightness curve overrides |
| `power.{c6_reset_pin, battery_mah, pmu_*, hibernate_holds}` | ESP32-C6 co-processor reset pin, cell capacity (`<= 20000` mAh; AXP2101 0.5C charge current, OCV curve & empty cutoff), AXP2101 rail keep-masks, and declarative deep-sleep GPIO hold pin list (`HibernateHoldPin[]`) |
| `audio.{dac_vol_min, dac_vol_max}` | `LATTER_DAC_VOL_MIN` / `LATTER_DAC_VOL_MAX` — hardware DAC volume floor (`0.05..0.70`) and ceiling (`0.40..0.85`) |
| `capabilities.{video_stream, video_max_dim, hw_jpeg}` | Video streaming, maximum decode dimension (`256..1280` multiple of `16`, `LATTER_VIDEO_MAX_DIM`), and hardware JPEG decode capability flags (gating Live Doorbell Popup cleanly) |
| `diagnostics.{nvs_guard, twdt_breadcrumb}` | Enable/disable NVS write-guard linker wraps (`--wrap=nvs_set_blob` / `esp_flash_erase_region`) and TWDT ISR breadcrumbs (both `true` by default) |

### Light sleep (ESP32-S3 battery boards)

ESP32-S3 battery boards include `modules/hal/chip_esp32s3.yaml`, which configures `esp32_power_management` (`max_frequency: 240MHz`, `min_frequency: 80MHz`, `enable_light_sleep: true`, `profiling: ${pm_profiling}`), `CONFIG_PM_LIGHT_SLEEP_CALLBACKS: "y"`, `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"`, Wi-Fi sleep IRAM/beacon-lost recovery options (using ESP-IDF stock PHY early/timeout defaults), `CONFIG_LWIP_DHCP_COARSE_TIMER_SECS: "10"`, `CONFIG_MDNS_TIMER_PERIOD_MS: "1000"`, and `CONFIG_ESP_PANIC_HANDLER_IRAM: "y"` (never enable `CONFIG_RTC_CLK_SRC_INT_8MD256`, which causes watchdog resets).

In screen-off quiet on battery, `LatterRuntime::apply_power_policy()` releases `latter_awake` via `hal_power_sleep().apply()` (`components/latter_core/pm_light_sleep.cpp` / `include/hal_sleep_pm.h`), arms the light-sleep wake pins, and stretches the main loop interval to **`1,000 ms`** (**`250 ms`** while touch wake is armed). With `CONFIG_BT_CTRL_MODEM_SLEEP` and `CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP` enabled in `latter_beacon`, S3 boards sustain ~80–86% light-sleep duty in screen-off standby (`WiFiPowerSaveListener` inside `LatterRuntime` clamps upstream `WIFI_PS_NONE` requests such as Sendspin time-sync bursts back to `WIFI_PS_MIN_MODEM` whenever BLE is up). S3 VHCI boards tear down the BT controller via `ble_ctrl->disable()` for long-duration BLE-off states (docked on USB unless `ble_beacon_mode == "Always"`, `"Handheld Only"` screen-off, off-site Wi-Fi disconnect, `weak_link`, and pre-OTA/OTA) to reclaim ~36 KB internal SRAM, release the 40 MHz XTAL light-sleep hold, and let ESP-IDF coex release `WIFI_PS_MIN_MODEM`, while keeping `< 1 ms` warm `pause()` for 4 s standby burst troughs and transient VA/HA-sync yields. Active screens, HA link settling, and smoothed Wi-Fi RSSI below **`-82 dBm`** (clearing only after staying above **`-78 dBm`** for 2 minutes; `kWeakLink*` in `include/hal_link_report.h`) hold `latter_awake` and request `WIFI_PS_NONE` (with S3 disabling BLE during `weak_link` so `WIFI_PS_NONE` engages cleanly). Never enable light sleep on MIPI-DSI boards.

## 5. Substitutions and sdkconfig

- **Substitutions:** auto-computed font sizes (`size: 1` placeholders in `modules/gui.yaml`, patched by `latter_core` Python codegen from the single-source `compute_auto_font_sizes()` formula and compile-time verified via `static_assert` in generated `latter_board_config.h` with zero per-board `font_*_size` substitutions), image resize bounds (`art_resize`, `sendspin_art_resize`), Native API timing (`api_reboot_timeout`: `"15min"` stationary / `"0s"` battery, `api_outgoing_delay`: `"10s"` stationary / `"1s"` battery, `api_keepalive`: `"60s"` stationary / `"180s"` battery), audio rates (`audio_out_rate: "48000"`, `audio_out_channels: "1"`, `audio_out_bits: "16"`, `audio_in_rate: "16000"`), buffer sizes (`sendspin_buffer_size`, `announcement_buffer_size`), and `mww_internal_ram`. Display dimensions, roundness, initial device preferences (including round vs. rectangular `clock_face`), and sleep/wake policies come strictly from `latter_core:` traits in C++ (`seed_default_prefs_if_needed()` — zero `default_*` or `screen_w`/`screen_h`/`art_shape` YAML substitutions).
- **sdkconfig (via `modules/hal/chip_esp32*.yaml`):** `esp32.framework.advanced.compiler_optimization` (`SIZE` on 8 MB PSRAM S3 with selective `-O2` on hot `latter_ui` render TUs / `PERF` on 32 MB PSRAM P4), `flash_mode: qio`, `CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"` + `CONFIG_SPIRAM_USE_MALLOC: "y"`, and `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` S3 / `"128"` P4) on every board (32 MB flash boards add `enable_idf_experimental_features: true` under `esp32.framework.advanced:`).

## 6. ESP32-P4

- **MIPI PHY rail (`chip_esp32p4.yaml`):** powered by `esp_ldo: channel: 3, voltage: 2.5V`.
- **Wi-Fi / BLE co-processor (`modules/hal/radio_esp32c6_sdio.yaml`):** parameterized `esp32_hosted:` SDIO pins (`c6_sdio_*` substitutions) with `use_psram: true`. Ethernet-only ESP32-P4 boards simply omit `radio_esp32c6_sdio.yaml` and include only `chip_esp32p4.yaml`.
- **Cache line size:** **never** set `CONFIG_CACHE_L2_CACHE_LINE_128B: "y"` (breaks 64-byte-aligned `esp_hosted` PSRAM SDIO buffers with `ESP_ERR_INVALID_ARG`).
- **MIPI-DSI panels (`waveshare_p4_86_panel.yaml`):**
  - Enable `CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"` (ESPHome `2026.11.0+` `mipi_dsi` automatically enables `CONFIG_LCD_DSI_ISR_CACHE_SAFE` and marks its DPI refresh callback `IRAM_ATTR`; do not set legacy `CONFIG_GDMA_ISR_IRAM_SAFE`, which was removed in ESP-IDF 6.0).
  - Set `display.dsi_iram_safe: true` in `latter_core:` so OTA progress redraws throttle to `>= 10%` / `>= 800 ms` while DW-GDMA DPI scanout continues cleanly across flash erases.
- **Chip revision & power:** P4 boards declare `p4_silicon` (`rev1` = `true` / `360MHz`, `rev3` = `false` / `400MHz`; CI validates and publishes dual variants for SKUs that shipped across both silicon steppings, such as `waveshare_p4_86_panel`) and keep `CPLL` + `200 MHz` PSRAM fixed—never declare `power_management:` (`min_frequency: 40MHz` XTAL DFS retunes MSPI speed modes across `esp_hosted` SDIO DMA and causes `int-wdt`/panic resets). Battery P4 boards stretch the screen-off main loop to `1,000 ms` (`250 ms` with touch wake) in `pm_light_sleep.cpp`.

## 7. Device config, board facts, and validation

1. Author `boards/facts/<board_id>.json` against [`boards/facts/schema.json`](../boards/facts/schema.json) (including typed `drivers` and `hibernate_holds`).
2. Scaffold initial files, sync `latter_core:` blocks, and generate bring-up probes (`--repo` / `--facts` supported for out-of-tree boards):
   ```bash
   python tools/new_board.py <board_id>
   python tools/new_board.py --sync-boards
   python tools/new_board.py --bringup
   ```
3. Run the static and board-facts verifiers:
   ```bash
   python tools/new_board.py --check-boards
   python tools/check_boards.py --render-docs
   python tools/check_boards.py --check-docs
   python tools/verify_core.py
   esphome compile devices/<my-device>.yaml
   ```
