# Architecture

## Acyclic 3-Component Firmware Architecture

```mermaid
flowchart TD
    D["devices/*.yaml<br/>one per product"] --> B["boards/*.yaml + modules/hal/<br/>single-source facts & declarative HAL"]
    D --> U["modules/latter_display_firmware.yaml<br/>shared display firmware umbrella"]
    U --> M["modules/<br/>system_core · battery_service · audio_pipeline<br/>voice_assistant · display_pipeline"]
    U --> G["modules/gui.yaml<br/>fonts + !extend disp1 render shell"]
    G --> CUI["components/latter_ui (namespace latter_ui)<br/>LatterUiBridge (IUiBridge), GFX, widgets, compositor, touch & 14 pages"]
    M --> CC["components/latter_core (namespace latter_core)<br/>LatterRuntime (ILatterRuntime) · include/hal/ · state PODs · Protocol v1 · RPC · PM & sleep · video"]
    M --> CB["components/latter_beacon<br/>internal raw-HCI BLE iBeacon advertiser"]
    B --> CC
    CUI --> CC
```

Each product file in `devices/` combines its board HAL with the shared display umbrella (`modules/latter_display_firmware.yaml`) and three compiled C++20 PlatformIO components (`latter_core`, `latter_ui`, `latter_beacon`). Runtime orchestration lives in two native ESPHome C++20 components—`LatterRuntime` (`components/latter_core/latter_runtime.{h,cpp}`, implementing `ILatterRuntime`) and `LatterUiBridge` (`components/latter_ui/latter_ui_bridge.{h,cpp}`, implementing `IUiBridge`)—communicating across the zero-cycle `include/latter_runtime_iface.h` boundary with zero YAML scripts, zero `UiHostCmd` queues, and zero boolean effect structs. Every hand-authored header and translation unit sits inside a zero-cycle `#include` graph enforced by full Tarjan SCC plus coarse component/header boundaries in `tools/verify_core/`:

- **`latter_core` (`namespace latter_core`) and `latter_beacon` never depend on `latter_ui`** (zero `ui_*.h` includes or `latter_ui::` references in core headers or TUs; zero `using namespace` directives in headers; core notifies UI solely through the pure virtual `IUiBridge` interface in `include/latter_runtime_iface.h`).
- **Inside `include/ui_*.h` (`namespace latter_ui`)**, only `ui_esphome_display.h` may include `esphome/*` or `hal_*.h`, keeping the entire graphics, widget, compositor, touch, and 14-page rendering engine pure C++20 and host-compilable (with `SpyLatterRuntime` and `SpyUiBridge` verifying cross-component calls directly in host tests). `ui_gfx` decouples from `page_weather` via `register_psram_cache_evictor()` / `evict_registered_psram_caches()`.
- **Inside `components/latter_ui/`**, `components/latter_ui/__init__.py` stages all `ui_*.h` headers (`STAGED_HEADERS`) with minimal `GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)` and is always auto-loaded by `latter_core` (`AUTO_LOAD = ["latter_ui"]`). ESP-IDF heap/DMA headers stay isolated to `ui_gfx.cpp` and `ui_mdi.cpp`, and domain page renderers never include sibling `page_*.cpp` files (only `page_router.cpp` dispatches across pages).

```yaml
# devices/pocket-assistant.yaml (abridged)
external_components:
  - source: { type: git, url: https://github.com/slampton/esphome-latter-core, ref: ${latter_ref} }
    components: [latter_core, latter_ui, latter_beacon]
    refresh: 0s

packages:
  hal:             !include ../boards/waveshare_s3_175c.yaml
  latter_firmware: !include ../modules/latter_display_firmware.yaml
```

Device files define only what varies per SKU: `wifi` (`id: wifi_ctrl`), `latter_beacon` (`id: ble_ctrl` + `minor`), `improv_serial`, the `Project Firmware` HTTPS OTA manifest URL, and product default substitutions. All volatile runtime state lives in `DeviceRuntimeState` (`latter_core::runtime_state()`, `include/state/device_runtime_state.h`) and all persisted device preferences live in `PersistedDevicePrefs` (CRC-32 versioned TLV NVS blob via code-generated `include/latter_prefs_codec.h`) + cold-boot `HibernateSnapshot` (versioned TLV NVS blob in `include/state/state_nvs_snapshot.h`), with **zero YAML `globals:`**.

---

## Why Custom C++20 UI Instead of LVGL?

LVGL is a solid general-purpose widget toolkit, and ESPHome ships first-class integration for it—but Latter's target displays span 320×480 SPI panels, 410×502 / 466×466 QSPI AMOLEDs, 720×720 MIPI-DSI square panels, and 800×480–1280×800 landscape panels while running full-duplex 48 kHz audio, microWakeWord, Sendspin streaming, and MJPEG cameras concurrently in the same address space. Writing a small, self-contained C++20 immediate-mode renderer directly over `Rgb565Surface` gave us deterministic memory, flush bandwidth, and testing guarantees that an object-tree toolkit makes hard to hold:

- **Contiguous `stride == W` `2px` dirty-band DMA:** `DirtyBandTracker` aligns partial redraws (clock ticks, timers, sliders, dock focus) to even-to-odd full-width scanline bands `[y0, y1]` across `0 .. W - 1`, preserving `MipiSpiBuffer`'s zero-copy contiguous DMA fast path via `DispBufferAccessor::mark_dirty_rect` (and `mark_mipi_dsi_dirty_rect` on MIPI-DSI) while cutting SPI/QSPI bus traffic 5–12× without tile-stitching stalls or fragile `get_height()` pointer hacks.
- **One 9-geometry responsive engine with zero object-tree RAM overhead:** All 14 apps share a single immediate-mode layout and co-located `FrameHitTable` (`kMaxRegions = 128`, physical millimetre targets from `LATTER_PANEL_PPI`) scaling isotropically from compact wearables to `720×720` square and `1024×600` / `1280×800` landscape panels—with zero retained widget trees, per-object style allocations, or heap fragmentation across view transitions.
- **PSRAM-budgeted `SkyBaseCache` procedural weather:** Static sky gradients, star domes, and a 256×256 spherical-terminator lunar disc bake once into PSRAM (`SkyBaseCache`, mutually coordinated with `ArtCache` via `register_psram_cache_evictor()`), while live sub-pixel Q4 SWAR cloud blitting and stateless Q8 fixed-point rain, snow, and plasma-corona lightning composite directly over RGB565 scanlines with zero floating-point trig in per-pixel loops.
- **Native 9-geometry ASan/UBSan C++20 host tests:** Because every UI header except `ui_esphome_display.h` has zero ESPHome or ESP-IDF includes, CI compiles and executes all 14 page renderers, hit-table geometry invariants, pluggable HAL drivers, and `TouchFrame[5]` multi-touch dispatch natively on the host across all 9 panel geometries (5 flagships + `360×360` round, `800×480`, `1024×600`, and `1280×800`) under AddressSanitizer and UndefinedBehaviorSanitizer in seconds—no simulator harness or device-in-the-loop required.

---

## Directory Map

### `boards/`: Single-Source Hardware Abstraction & Machine Facts
Each board pairs `boards/<board_id>.yaml` with a schematic-verified `boards/facts/<board_id>.json` ledger synced via `python tools/new_board.py --sync-boards` and checked by `tools/new_board.py --check-boards` and `tools/check_boards.py`:
- **Typed `latter_core:` YAML board schema:** declares `board_id`, `ble_minor`, `chip`, `psram_mb`, `display:`, `backlight:`, `power:` (including declarative `hibernate_holds: [{pin, level}]`), `audio:`, `capabilities:`, explicit typed `drivers:` (`pmu`, `rtc`, `imu`, `audio_codec` -> `LATTER_DRV_*` guards), and `diagnostics:` (`nvs_guard`, `twdt_breadcrumb`), emitting validated `LATTER_*` macros plus generated `latter_board_config.h` (compile-time `static_assert` auto-font parity) without raw `build_flags`.
- **Buses & peripherals:** display (`mipi_spi` or `mipi_dsi`), multi-touch touchscreen (`platform: latter_core`), I2C, and GPIO pins—with zero duplicated per-board hibernate scripts.
- **Shared HAL packages (`modules/hal/`):** pure declarative chip/peripheral modules (`chip_esp32s3.yaml`, `chip_esp32p4.yaml`, `radio_esp32c6_sdio.yaml`, `audio_es8311_duplex.yaml`, `audio_es8311_es7210_duplex.yaml`, `imu_qmi8658.yaml`) with zero UI/audio UX coupling. → [Porting hardware](porting-hardware.md)

### `modules/`: Slim Declarative Core OS YAML Modules

| File | Role |
| :--- | :--- |
| `latter_display_firmware.yaml` | Shared display firmware umbrella (`logger:`, `safe_mode:`, core declarative modules, audio/voice modules, display pipeline, and `modules/gui.yaml`). |
| `gui.yaml` | Thin declarative UI shell with auto-sized fonts (`latter_board_config.h` parity), `theme_primary`, and `!extend disp1` render lambda delegating to `render_esphome_display_frame()` (`ui_esphome_display.h` + `ui_compositor.cpp`). → [Device UI design guide](device-ui-design.md) |
| `system_core.yaml` | Unified declarative core foundation: `version: "0.9.0"`, `${latter_ref}` default, Native API (`batch_delay: 0ms`, Noise `encryption:`, `keepalive: ${api_keepalive}`, `outgoing_connection:`, `on_client_synced:` -> `LatterRuntime::send_device_hello()`), `time:` (`ha_time` + `sntp_time`), `LATTER_CORE_REV == LATTER_YAML_REV`, all 9 Native API actions (`latter_ping`, `latter_push_v1`, `latter_device_command`, `latter_set_slots`, `latter_show_notification`, `latter_set_beacon_uuid`, `latter_factory_reset`, `latter_set_calendar_view`, `latter_set_music_lyrics`) forwarding straight into `LatterRuntime`, and deduplicated pull + Noise-encrypted push OTA wiring (`handle_ota_*`). |
| `battery_service.yaml` | Declarative hardware-agnostic battery diagnostics & PWR-key GPIO wiring (included by battery boards; all 1 Hz polling, cutoff, and hibernate sequencing live in `LatterRuntime` & `IBatteryPmu`). |
| `audio_pipeline.yaml` & `voice_assistant.yaml` | Declarative audio mixer (`speaker::is_played_out()` exact DMA/mixer drain), Sendspin `Music` media player + album art, `micro_wake_word` (`models/`, `task_core: 1`), `voice_assistant` (`wake_word_audio` two-stage HA verification with silent false-wake rejection and two-tier proposer cutoffs), and internal FLAC `latter_sound_player` (`sounds/<rate>/`). All audio arbitration, session sequencing, and ducking/resume live natively in `LatterRuntime` (`AudioPathArbitrator` + `AudioSessionController`). |
| `display_pipeline.yaml` | Declarative `http_request`, `online_image` slots (artwork, wallpaper, screensaver photo, camera; baseline JPEG decoded to RGB565 in PSRAM), and internal `display_brightness` (`internal: true`, `hal_set_display_brightness`, mirrored to Home Assistant via `display_state` RPC onto `light.<slug>_screen` and `switch.<slug>_screensaver`). |
| `hal/chip_esp32s3.yaml`, `hal/chip_esp32p4.yaml`, `hal/radio_esp32c6_sdio.yaml` | Shared chip `sdkconfig_options`, ESP32-S3 automatic FreeRTOS light sleep (`240/80 MHz`), ESP32-P4 fixed-`CPLL` / `200 MHz` PSRAM + `esp_ldo` PHY rail, and parameterized ESP32-C6 SDIO Wi-Fi/BLE co-processor (omitted on Ethernet-only P4 boards). |
| `hal/audio_es8311_duplex.yaml`, `hal/audio_es8311_es7210_duplex.yaml` | Full-duplex 48 kHz I2S bus, ES8311 / ES7210 codecs, `physical_speaker` (`timeout: 4s`), and `latter_mic` resampler microphone (16 kHz); codec power/mute/MCLK control runs in `Es8311AudioCodecDriver`. |
| `hal/imu_qmi8658.yaml` | Declarative QMI8658 accel/gyro sensors and WoM `INT1` pin wiring; power-mode transitions and WoM qualification run in `Qmi8658ImuDriver`. |

### `include/` & `components/`: 3-Component Compiled C++20 Platform

| Component | Staged Headers & Compiled Translation Units |
| :--- | :--- |
| **`components/latter_core/`** *(`namespace latter_core`, zero `ui_*.h` coupling)* | **Headers (`include/`, `include/hal/`, & `include/state/`, `STAGED_HEADERS`, minimal `GLOBAL_YAML_INCLUDES`):** `latter_traits.h`, `latter_touch_types.h`, `latter_runtime_iface.h` (`ILatterRuntime` / `IUiBridge` / `WakeReason` / `HibernateReason`), `hal/{audio_codec,battery_pmu,imu_driver,power_sleep,rtc_driver,touch_driver,hal_registry}.h`, `state/{state_common,state_tile_grid,state_prefs,state_shortcuts,state_nav,state_media,state_areas,state_weather_cal,state_time_alarms,state_alerts_intercom,device_runtime_state,state_nvs_snapshot}.h`, `latter_tlv.h`, `latter_prefs_codec.h` (generated), `esphome_bridge.h`, `hal_manifest.h`, `hal_battery.h`, `hal_imu_qmi8658.h`, `hal_panel_power.h`, `hal_{sleep_pm,radio_policy,display_lifecycle}.h`, `hal_touch.h`, `hal_video_stream.h`, `hal_link_report.h`, `audio_router.h`, `latter_protocol.h` (generated), `latter_rpc.h`, `latter_actions.h`, `latter_prof.h`.<br/>**Flat TUs (`components/latter_core/`):** `latter_runtime.cpp`, `latter_runtime_{audio,voice,media,power,link}.cpp`, `state_prefs_nvs.cpp`, `state_domains.cpp`, `state_actions.cpp`, `latter_rpc.cpp`, `latter_actions.cpp`, `power_battery.cpp`, `audio_es8311.cpp`, `audio_session.cpp`, `intercom_audio.cpp`, `intercom_client_esp.cpp`, `imu_qmi8658.cpp`, `touch_hal.cpp`, `pm_light_sleep.cpp`, `pm_telemetry_stall.cpp`, `weak_link_policy.cpp`, `display_lifecycle.cpp`, `video_{parser,decoder,client_esp}.cpp`, `core_store.cpp`, `runtime_controllers.cpp`, `device_sync_controllers.cpp`, `esphome_bridge.cpp`. Always auto-loads `latter_ui`. |
| **`components/latter_ui/`** *(`namespace latter_ui`, universal display UI)* | **Staged Headers (`STAGED_HEADERS`, `ui_*.h`, `GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)`):** pure leaves (`ui_{panel_traits,scale,color,surface,widget_ids,panel_metrics,hit_table,page_geoms,types,app_module}.h`), host-compilable GFX/widgets/compositor/pages/touch (`ui_{mdi,touch_recognizer,dirty_band,frame_context,cadence,gfx,layout,widgets,tile_grid,control_grid,compositor,pages,touch_engine}.h`), and sole ESPHome bridge (`ui_esphome_display.h`).<br/>**Flat TUs (`components/latter_ui/`):** `latter_ui_bridge.cpp`, `hit_table`, `ui_gfx`, `ui_gfx_text_art`, `ui_mdi`, `ui_widgets`, `ui_widgets_icons_chrome`, `ui_tile_grid`, `ui_control_grid`, `ui_compositor`, `compositor_state_hash`, `overlay_{notification,quick_actions,takeover,voice_assistant,va_waves,va_volumetric,va_character}`, `touch_engine`, `touch_dispatch_{nav,home_area,music,time_cal,cameras_games,system_tools,swipes}`, `page_router`, `clock_faces`, `clock_nixie`, `lunar_albedo_lut`, `weather_sky_fx`, `games_{imu,touch}`, `screensaver_fx`, `showcase_engine`, and 14 domain renderers (`page_{clock,home,time,music,area_hub,home_hub,cameras,remote,weather,calendar,tools,pinned,games,system}.cpp`). |
| **`components/latter_beacon/`** *(internal leaf BLE component)* | `latter_beacon.h` / `latter_beacon.cpp`: raw-HCI BLE iBeacon advertiser (`ble_ctrl`) over VHCI or `esp32_hosted` with zero Bluedroid/NimBLE host-stack RAM and `< 1 ms` warm `pause()`/`enable()` transitions; never depends on `latter_ui`. |

### `examples/`, `manifests/` & `index.html`
- **`examples/bringup/`**: Hardware bring-up probes generated by `tools/new_board.py --bringup`.
- **`manifests/` & `index.html`**: GitHub Pages ESP Web Tools installer and per-device/per-silicon release manifests.

---

## Power Management, Sleep & OTA Safety

- **Single Awake-Lock Owner (`latter_awake`).** Coordinated exclusively in [`components/latter_core/`](../components/latter_core/) (`LatterRuntime::apply_power_policy()` -> `hal_power_sleep().apply()` / `pm_apply()` in `pm_light_sleep.cpp` / `include/hal_sleep_pm.h`). Held while the screen or screensaver is active, USB power is connected, or audio, wake word, Assist, OTA, games, ringing alarms/timers, Find My, alerts, or doorbell audio are active; released only in battery screen-off quiet.
- **ESP32-S3 Automatic Light Sleep (`~5–8 mA`).** `chip_esp32s3.yaml` enables `enable_light_sleep: true` (`240 MHz` max / `80 MHz` min, `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"`, stock Wi-Fi MAC/baseband power-down). Releasing `latter_awake` arms GPIO wake pins (`LATTER_PWR_KEY_PIN`, `LATTER_ACTION_BTN_PIN`, `LATTER_TOUCH_INT_PIN`, `LATTER_IMU_INT1_PIN` with ISR edge re-delivery), pauses `latter_beacon` in `< 1 ms` via `HCI_LE_Set_Adv_Enable(0)` during battery screen-off / HA sync yields (tearing down the BT controller via `ble_ctrl->disable()` on USB unless `ble_beacon_mode == "Always"`, and on pre-OTA TCP accept / active OTA, so ESP-IDF Wi-Fi/BT coex releases `WIFI_PS_MIN_MODEM` and allows true `WIFI_PS_NONE`), and stretches the main loop to **`1,000 ms`** (**`250 ms`** while touch wake is armed). Active screens (`display_power_state == 0`), HA link settling, and sustained weak RSSI below **`-82 dBm`** (clearing only after staying above **`-78 dBm`** for 2 minutes; `#ifdef USE_WIFI`-guarded so Ethernet-only boards compile cleanly) hold both `latter_awake` and `WIFI_PS_NONE`; off-site (`!wifi_connected`), Wi-Fi scans back off exponentially (`15 s -> 60 s -> 300 s`, `~2–4 mA`).
- **ESP32-P4 Fixed-CPLL Quiet Loop & MIPI-DSI OTA.** ESP32-P4 boards intentionally omit `power_management:` (`40 MHz` XTAL DFS retunes MSPI timing across `esp_hosted` SDIO DMA and causes WDT resets), keeping fixed `CPLL` (`360` / `400 MHz`) + `200 MHz` PSRAM and pacing battery screen-off loops at `1,000 ms` (`250 ms` touch wake) so both RISC-V cores idle in `wfi`. On MIPI-DSI targets (`display.dsi_iram_safe: true`), ESPHome `2026.11.0+` natively places the MIPI-DSI refresh callback in IRAM (`CONFIG_LCD_DSI_ISR_CACHE_SAFE`), paired with `CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"` (`>= 10%` / `>= 800 ms` OTA redraws) so DPI scanout never tears during flash erases on ESP-IDF 6.1+.

---

## Build, CI & Requirements

- **Validation Gate (`validate.yml`):** Runs `tools/verify_core.py`, `tools/gen_protocol.py --check --require-sibling`, `tools/check_protocol_usage.py`, `tools/new_board.py --check-boards`, `tools/check_boards.py --release --check-docs`, `tools/new_board.py --bringup --check`, `tools/gen_sounds.py --check`, `tools/gen_mdi_pack.py --check`, 9-geometry C++20 host unit tests (`tests/host/*.cpp`), `esphome config` across `examples/bringup/*.yaml` and all 6 flagship device configs, and full 6-variant firmware compilation on `dev` before fast-forwarding `main`.
- **Release (`release.yml`):** Enforces zero `L`-confidence board facts (`check_boards.py --release --check-docs`), compiles all device and P4 silicon variants in `esphome/esphome:2026.12.3`, generates MD5 OTA manifests + `.elf` debug symbols, and deploys the Web Installer to GitHub Pages.
- **Compiler Requirements:** ESPHome `2026.12.3+` (`ESPHOME_VERSION_CODE` + `LATTER_CORE_REV == LATTER_YAML_REV` static asserts in `include/esphome_bridge.h` / `modules/system_core.yaml`), ESP-IDF 6.1+ C++20, PSRAM full-frame RGB565 display buffers, `esp32.framework.advanced.compiler_optimization` (`SIZE` on 8 MB PSRAM S3 with selective `-O2` on hot `latter_ui` render TUs / `PERF` on 32 MB PSRAM P4), `flash_mode: qio`, and `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` S3 / `"128"` P4).
