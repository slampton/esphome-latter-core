# esphome-latter-core Agent Engineering Guide

Open-source ESPHome smart companion OS platform, Hardware Catalog, and compiled C++20 UI/OS for Latter displays with internal raw-HCI `latter_beacon` (ESPHome `2026.12.3+`, ESP-IDF 6.1+, C++20).

## 1. Acyclic Repository Architecture (Tarjan SCC DAG & Coarse Component Boundaries)

Every hand-authored header, translation unit, YAML package, and tool lives in cohesive functional modules inside a zero-cycle `#include` graph enforced by `tools/verify_core/` (Tarjan SCC + coarse component/header boundaries):

- **Three External Components (`components/`, flat `.cpp` TUs directly under `components/*/` for ESPHome `recursive_sources = False`)**:
  - **`latter_core`** (`namespace latter_core` — core state, native runtime, pluggable HAL, NVS & bridge):
    - Strictly **zero** `ui_*.h` includes or `latter_ui::` references across `latter_core`, `latter_beacon`, `include/state/*`, `include/hal/*`, `include/hal_*`, and non-`ui_*.h` headers; zero `using namespace` in headers. Core calls UI exclusively through the pure virtual `IUiBridge` interface in `include/latter_runtime_iface.h`.
    - **Native `LatterRuntime` & Typed `latter_core:` Board Schema (`components/latter_core/__init__.py`, `latter_runtime.{h,cpp}`)**: Authoritative source for `STAGED_HEADERS`, `GLOBAL_YAML_INCLUDES`, generated `latter_board_config.h` (single-source auto-font `static_assert` parity), board traits (`board_id`, `ble_minor`, `chip`, `psram_mb`, `display:`, `backlight:`, `power:` + `hibernate_holds:`, `audio:`, `capabilities:`, explicit typed `drivers: {pmu, rtc, imu, audio_codec}`, `diagnostics:`), and `AUTO_LOAD = ["latter_ui"]`. Never use raw `-DLATTER_*` `build_flags`. `LatterRuntime` implements `ILatterRuntime` directly in C++20 (retiring YAML orchestration scripts, `AudioRuntimeHooks`, `UiHostCmd`, and boolean effect structs).
    - **Pure Contracts, Pluggable HAL & State PODs**: Leaf traits (`include/latter_traits.h`), `include/latter_touch_types.h` (`TouchFrame[5]`), `include/latter_runtime_iface.h`, pluggable zero-alloc HAL interfaces (`include/hal/{audio_codec,battery_pmu,imu_driver,power_sleep,rtc_driver,touch_driver,hal_registry}.h`), generated Protocol v1 wire/pref contracts (`include/latter_protocol.h` from `protocol/latter_v1.json`), hardware manifest (`include/hal_manifest.h`), `[PROF:*]` flight recorder (`include/latter_prof.h`), native `esphome.latter_rpc` event transport (`include/latter_rpc.h`, `kMaxRpcPayloadBytes = 16384`), `include/audio_router.h`, and pure C++20 state PODs under `include/state/`.
    - **HAL, NVS & Bridge**: `include/latter_tlv.h` (CRC-32 TLV codec), generated `include/latter_prefs_codec.h`, `include/state/state_prefs.h` (`PersistedDevicePrefs` versioned TLV NVS blob) + `include/state/state_nvs_snapshot.h` (`HibernateSnapshot` versioned TLV NVS blob, zero private ESPHome struct mirrors), `include/hal_*.h` (`#ifdef USE_WIFI` guards, `ImuPowerMode`, `hw_gauge_pct`, `20000` mAh ceiling), `components/latter_core/*.cpp` (`latter_runtime.cpp`, NVS/prefs, snapshots, domains/actions, PM/light-sleep, weak-link policy, display lifecycle, video client/parser/decoder, battery/AXP2101/PCF85063, audio ES8311/session, QMI8658 IMU, `IRAM_ATTR` multi-touch HAL, runtime controllers, and `esphome_bridge.cpp`).
  - **`latter_ui`** (`namespace latter_ui` — host-compilable universal display UI + native `LatterUiBridge`):
    - Authoritative staged header manifest lives in `components/latter_ui/__init__.py` (`GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)`). `LatterUiBridge` (`latter_ui_bridge.{h,cpp}`) implements `IUiBridge` natively (display scheduling, 20 ms cadence, theme sync, `TouchFrame[5]` routing, PSRAM art cleanup).
    - Keep `include/ui_*.h` host-compilable: only `ui_esphome_display.h` (`DispBufferAccessor::mark_dirty_rect` + `mark_mipi_dsi_dirty_rect`) may include `esphome/*` or `hal_*.h`. `FrameHitTable::kMaxRegions = 128`.
    - Flat TUs under `components/latter_ui/` cover `latter_ui_bridge.cpp`, GFX/MDI/widgets/grids/compositor, overlays, touch engine & dispatchers, `page_router.cpp`, clock/weather/screensaver/games/showcase FX, and domain `page_*.cpp` renderers. ESP-IDF heap/DMA headers are allowed only in `ui_gfx.cpp` and `ui_mdi.cpp`; `page_*.cpp` never `#include` sibling `page_*.cpp` (except `page_router.cpp`).
  - **`latter_beacon`** (internal leaf component):
    - Raw-HCI iBeacon advertiser (`id: ble_ctrl`) over VHCI or `esp32_hosted` with zero Bluetooth host-stack RAM overhead and `< 1 ms` warm `pause()`/`enable()` transitions; never depends on `latter_ui`.
- **Single-Source Boards, Slim Declarative YAML & Auto-Discovered 9-Geometry Host Tests (`modules/`, `boards/`, `devices/`, `tools/`, `tests/host/`)**:
  - `boards/facts/*.json` is the single source of truth for board descriptors (`python tools/new_board.py --sync-boards` / `--check-boards` generates and verifies marker-wrapped `latter_core:` blocks in `boards/*.yaml`).
  - `modules/system_core.yaml`: Single YAML source of truth for `version`, `latter_ref: "main"`, `LATTER_YAML_REV`, Native API (`batch_delay: 0ms`, Noise `encryption:`, `outgoing_connection:`), `time:`, Native API action forwarding to `LatterRuntime`, and OTA wiring.
  - `modules/latter_display_firmware.yaml`: Display firmware umbrella composing declarative `system_core.yaml`, `audio_pipeline.yaml`, `voice_assistant.yaml`, `display_pipeline.yaml`, and `gui.yaml`; battery boards include `modules/battery_service.yaml`. Pure declarative chip/peripheral HALs live under `modules/hal/` with zero YAML scripts and zero UI/audio UX coupling.
  - **Zero YAML `globals:`**: All volatile runtime state lives in `DeviceRuntimeState` (`latter_core::runtime_state()`) and persisted prefs/snapshots in CRC-32-checked versioned TLV NVS blobs (`PersistedDevicePrefs` via code-generated `include/latter_prefs_codec.h` + `HibernateSnapshot`). Keep `LATTER_CORE_REV` (`include/esphome_bridge.h` & `include/hal_manifest.h`) equal to `LATTER_YAML_REV` (`modules/system_core.yaml`).
  - `tests/host/*.cpp` suites are auto-discovered across 9 canonical geometries (5 flagships + `360×360` round, `800×480`, `1024×600`, `1280×800`; using `SpyLatterRuntime` & `SpyUiBridge`, zero unity-build `#include *.cpp`).

## 2. Verification & Tooling Commands

Run from repo root (check source files for current rev/version rather than hardcoding in prose):

```bash
python tools/verify_core.py                                           # Full static, DAG, py-tools, syntax & 9-geom C++20 host tests
python tools/verify_core.py --fast                                    # Sub-second static & AST/DAG checks only
python tools/verify_core.py --host-tests-only --quick-geoms           # Fast 4-geometry inner loop (incremental cache)
python tools/verify_core.py --host-tests-only --quick-geoms --filter touch,weather  # Single-suite inner loop
python tools/verify_core.py --py-tools-only                           # Protocol, board, bringup, sound & MDI tool checks
python tools/verify_core.py --syntax-only                             # YAML lambda, beacon & C++20 trait-matrix syntax + stack usage
python tools/gen_protocol.py --check --require-sibling                # Generated C++ headers & sibling protocol_v1.json
python tools/check_protocol_usage.py                                  # Outbound RPCs & inbound actions vs protocol/latter_v1.json
python tools/new_board.py --check-boards                              # Verify boards/*.yaml synced blocks match boards/facts/*.json
python tools/check_boards.py --check-docs                             # Cross-check boards/facts/*.json, boards/*.yaml, devices/*.yaml & docs/hardware.md
python tools/new_board.py --bringup --check                           # Verify examples/bringup/*.yaml probes match board facts
python tools/gen_sounds.py --check                                    # Verify rendered FLAC chimes/alarms match melodies
python tools/gen_mdi_pack.py --check                                  # Verify baked MDI icon catalog matches @mdi/js
```

## 3. Non-Negotiable Engineering Invariants

- **Terminology & Trait-Only Clean-Slate Code**: Use standard IT and Home Assistant terms (`System`, `Sites`, `Areas`, `Devices`, `Roles`, `Policies`, `Bridges`) — never `"household"`, `"fleet"`, or `"room"`. Never hardcode marketing device names, board filenames, or SoC names in core C++/YAML logic; branch strictly on `LATTER_*` capability traits and typed `LATTER_DRV_*` driver interfaces (`hal::HalRegistry`) with zero legacy shims.
- **Display Buffers, P4 DMA & MIPI-DSI IRAM Safety**:
  - Every board uses 100% full-frame PSRAM display buffers, `esp32.framework.advanced.compiler_optimization` (`SIZE` on 8 MB PSRAM S3 with selective `-O2` on hot `latter_ui` render TUs / `PERF` on 32 MB PSRAM P4), `CONFIG_SPIRAM_USE_CAPS_ALLOC: "n"` + `CONFIG_SPIRAM_USE_MALLOC: "y"`, `flash_mode: qio`, and `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` S3 / `"128"` P4).
  - On `esp32_hosted:` targets (`modules/hal/radio_esp32c6_sdio.yaml`), set `use_psram: true` and **never** set `CONFIG_CACHE_L2_CACHE_LINE_128B: "y"`.
  - On MIPI-DSI targets (`display.dsi_iram_safe: true`), pair `CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"` with ESPHome `2026.11.0+` native `CONFIG_LCD_DSI_ISR_CACHE_SAFE` IRAM DPI callbacks.
  - During OTA (`handle_ota_begin` / `handle_ota_progress` in `esphome_bridge.cpp`), stop the display poller on begin and throttle progress redraws (`>= 5%` / `>= 400 ms` on SPI/QSPI; `>= 10%` / `>= 800 ms` on MIPI-DSI). Configure `ledc_channel_config()` only once.
- **Power Management & Light Sleep**:
  - `LatterRuntime::apply_power_policy()` (`latter_runtime.cpp` -> `hal_power_sleep().apply()` / `pm_apply()` in `pm_light_sleep.cpp` / `include/hal_sleep_pm.h`) is the sole owner of the `latter_awake` lock.
  - S3 battery boards enable automatic light sleep (`min_frequency: 80MHz`, `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"`, `1,000 ms` quiet loop, `250 ms` while touch wake is armed; never `CONFIG_RTC_CLK_SRC_INT_8MD256`), holding `weak_link` awake (and disabling BLE on S3 VHCI so `WIFI_PS_NONE` engages) below `-82 dBm` smoothed RSSI (clearing above `-78 dBm` for 2 minutes), with `WiFiPowerSaveListener` inside `LatterRuntime` clamping upstream `WIFI_PS_NONE` requests back to `WIFI_PS_MIN_MODEM` while BLE is up. P4 boards keep fixed `CPLL` + `200 MHz` PSRAM (never `power_management:` / `40 MHz` XTAL DFS across `esp_hosted` SDIO DMA) and stretch battery quiet loops to `1,000 ms` / `250 ms` (`wfi`). Mobile Devices (`LATTER_IS_STATIONARY=0`) set `reboot_timeout: 0s`.
- **Full-Duplex 48 kHz Audio & Voice**:
  - All Latter boards run one `full_duplex: true` I2S bus at `48000` Hz with `latter_mic` resampling microphone input to `16000` Hz. Never add a `resampler` speaker or `rtttl:`. Lower I2S clock pad drive strength (`MCLK`/`BCLK`/`LRCLK`) to 5 mA (`GPIO_DRIVE_CAP_0`) at boot via `hal_audio_codec().init_low_emi()`, gate the external `MCLK` pad at the GPIO Matrix inside `Es8311AudioCodecDriver::set_standby()` (`esp_rom_gpio_connect_out_signal`: clamp `MCLK` to `0 V` via `SIG_GPIO_OUT_IDX` in codec standby and reconnect `mck_out_sig` + `1 ms` settle before codec wake — never call `i2s_ll_tx_disable_clock` on initialized ESP-IDF I2S channels because `speaker_task` calling `i2s_channel_enable()` -> `i2s_ll_tx_update()` spin-deadlocks Core 1), and guard `physical_speaker` active/DMA tail (`!is_stopped()` / `phys_spk_running || phys_spk_buffered`) with `step_1s` stop-edge re-sync.
  - Render alarm/timer takeovers above the Voice Assistant takeover, stop VA teardown when an alarm rings, and never clear `continue_conversation_`.
- **Device UI & Protocol v1**:
  - Read `docs/device-ui-design.md` (Active Spec + Standing Decisions Index; open `docs/archive/device-ui-decisions-v0.9.md` on demand when altering a specific `D-xxx`) before changing `modules/gui.yaml`, `include/ui_*.h`, or `components/latter_ui/`. Render strictly with row-major RGB565 `fast_*` primitives and `blit_rgb565_scanline` over `Rgb565Surface` (with rotated `fallback_print_fn`, never `it.image()`, `it.draw_pixels_at()`, or lossy masks), paint backgrounds once via `frame_base()`, convert gesture thresholds from `UiLayout` millimetre constants via `LATTER_PANEL_PPI`, and gate home navigation through `latter_ui::can_go_home()`.
  - Inbound state uses Protocol v1 (`protocol/latter_v1.json`); outbound calls use `latter_rpc::emit` over native `esphome.latter_rpc` events (`HomeassistantActionRequest` `is_event = true`, never `homeassistant.action`).
