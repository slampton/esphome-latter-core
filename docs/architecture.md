# Architecture

Latter spans two lockstep repositories—**[`ha-latter`](https://github.com/slampton/ha-latter)** (the local Home Assistant server brain and **Latter Studio** web control plane) and **`esphome-latter-core`** (this repository: the deterministic C++20 real-time display OS, raw-HCI BLE radio leaf, and hardware catalog). For the complete end-to-end four-layer overview across Studio, Home Assistant, shared contracts, and firmware, see the **[Latter System Architecture Guide](https://github.com/slampton/ha-latter/blob/main/docs/architecture.md)**.

## Full-Stack Context & Shared Contracts

| Layer / Boundary | Technology Stack | Responsibility & Why It Wins |
| :--- | :--- | :--- |
| **1. Latter Studio** *(`ha-latter/frontend_src/`)* | `TypeScript` + stock `Lit` + `esbuild` (`~62 KB .br`) | Native Home Assistant sidebar control plane (`Sites`, `Areas`, `Devices`, `Groups`, visual pinned tile grids, BLE radar, `Policies`) rendering 91 preferences directly from `studio_contract.json`. |
| **2. `ha-latter` Hub** *(`custom_components/latter/`)* | In-process `Python asyncio` (4-tier zero-cycle DAG) | Offloads entity curation, BLE Area presence (**Voice Follows Me**), Music Assistant browsing, shared FFmpeg camera transcoding, baseline-JPEG resizing, 20 ms multi-party PCM intercom mixing, and 4-tier RBAC onto Home Assistant with zero MQTT or cloud dependencies. |
| **3. Shared Contracts & Dual-Channel Wire** | `protocol/latter_v1.json` codegen + Native API & Signed LAN `/api/latter/*` | `tools/gen_protocol.py` generates `latter_protocol.h`, `PersistedDevicePrefs` + NVS TLV codec (`latter_prefs_codec.h`), and `ha-latter`'s `protocol_v1.json`. Interactive state/RPCs use the Noise-encrypted ESPHome Native API (`esphome.latter_rpc`), while heavy images, MJPEG cameras, `LPK2` animations, and 16 kHz PCM intercom streams use `HKDF-SHA256`-signed LAN HTTP/WebSockets so media downloads never block UI taps. |
| **4. `esphome-latter-core`** *(this repository)* | `ESPHome 2026.12.3+` + `ESP-IDF 6.1+` + `C++20` | Slim declarative YAML for Wi-Fi/API/OTA/Assist plumbing + three compiled C++20 components (`latter_core`, `latter_ui`, `latter_beacon`) with SPIRAM-backed state, C++20 `concept` HAL drivers, direct `RGB565` scanline rendering, and `< 320 B` raw-HCI BLE. |

---

## Acyclic 3-Component Firmware Architecture

```mermaid
flowchart TD
    D["devices/*.yaml<br/>one per product"] --> B["boards/*.yaml + modules/hal/<br/>single-source facts & declarative HAL"]
    D --> U["modules/latter_display_firmware.yaml<br/>shared display firmware umbrella"]
    U --> M["modules/<br/>system_core · battery_service · audio_pipeline<br/>voice_assistant · display_pipeline · game_sounds"]
    U --> G["modules/gui.yaml<br/>fonts + !extend disp1 render shell"]
    G --> CUI["components/latter_ui (namespace latter_ui)<br/>LatterUiBridge (IUiBridge), GFX, DirtyYBands, FrameHitTable & 14 IApp pages"]
    M --> CC["components/latter_core (namespace latter_core)<br/>LatterRuntime (ILatterRuntime) · C++20 concept HalDrivers · SPIRAM state · Protocol v1 · RPC · PM/sleep · AFE audio"]
    M --> CB["components/latter_beacon<br/>raw-HCI BLE iBeacon TX & passive observer"]
    B --> CC
    CUI --> CC
```

Each product file in `devices/` combines its board HAL with the shared display umbrella (`modules/latter_display_firmware.yaml`) and three compiled C++20 PlatformIO components (`latter_core`, `latter_ui`, `latter_beacon`). Runtime orchestration lives in two native ESPHome C++20 components—`LatterRuntime` (`components/latter_core/latter_runtime.{h,cpp}`, implementing `ILatterRuntime`) and `LatterUiBridge` (`components/latter_ui/latter_ui_bridge.{h,cpp}`, implementing `IUiBridge`)—communicating across the narrow pure-virtual `include/latter_runtime_iface.h` boundary (`28` runtime virtuals, `21` UI bridge virtuals) with zero YAML scripts and zero untyped adapter trampolines. Every hand-authored header and translation unit sits inside a zero-cycle `#include` graph enforced by full Tarjan SCC plus coarse component/header boundaries in `tools/verify_core/`:

- **`latter_core` (`namespace latter_core`) and `latter_beacon` never depend on `latter_ui`** (zero `ui_*.h` includes or `latter_ui::` references in core headers or TUs; zero `using namespace` directives in headers; core notifies UI solely through `IUiBridge` in `include/latter_runtime_iface.h`).
- **Inside `include/ui_*.h` (`namespace latter_ui`)**, only `ui_esphome_display.h` may include `esphome/*` or `hal_*.h`, keeping the entire graphics, widget, compositor, touch, and 14-page `IApp` rendering engine pure C++20 and host-compilable (with `SpyLatterRuntime` and `SpyUiBridge` verifying cross-component calls directly in host tests). `ui_gfx` decouples from `page_weather` via `register_psram_cache_evictor()` / `evict_registered_psram_caches()`.
- **Inside `components/latter_ui/`**, `components/latter_ui/__init__.py` stages all `ui_*.h` headers (`STAGED_HEADERS`) and `*.inc` runtime units with minimal `GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)` and is always auto-loaded by `latter_core` (`AUTO_LOAD = ["latter_ui"]`). ESP-IDF heap/DMA headers stay isolated to `ui_gfx.cpp` and `ui_mdi.cpp` / `ui_mdi_runtime.inc`, and domain page renderers never include sibling `page_*.cpp` files (only `page_router.cpp` dispatches across pages).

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

Device files define only what varies per SKU: `wifi` (`id: wifi_ctrl`), `latter_beacon` (`id: ble_ctrl` + `minor`), `improv_serial`, the `Project Firmware` HTTPS OTA manifest URL, and product default substitutions. All volatile runtime state lives in `DeviceRuntimeState` (`latter_core::runtime_state()`, `include/state/device_runtime_state.h`—using 12-byte zero-SSO `PsramString` and `PsramVector<T>` in external SPIRAM so dynamic catalogs never fragment internal SRAM, plus lazily allocated `CalendarWindowStore` and streamed `VaAssetLoader`), and all persisted preferences live in code-generated `PersistedDevicePrefs` (`include/latter_prefs_codec.h`, CRC-32 versioned TLV NVS blob) + cold-boot `HibernateSnapshot` (`include/state/state_nvs_snapshot.h`), with **zero YAML `globals:`**.

---

## Why Custom C++20 UI Instead of LVGL?

LVGL is a solid general-purpose widget toolkit, and ESPHome ships first-class integration for it—but Latter's target displays span 320×480 SPI panels, 410×502 / 466×466 QSPI AMOLEDs, 720×720 MIPI-DSI square panels, and 800×480–1280×800 landscape panels while running full-duplex 48 kHz audio, microWakeWord, Sendspin streaming, and MJPEG cameras concurrently in the same address space. Writing a small, self-contained C++20 immediate-mode renderer directly over `Rgb565Surface` gave us deterministic memory, flush bandwidth, and testing guarantees that an object-tree toolkit makes hard to hold:

- **1-pass 2-band `DirtyYBands` contiguous DMA (`stride == W`):** `DirtyYBands` (`include/ui_dirty_band.h`) tracks up to two disjoint `2px`-aligned full-width horizontal bands `[y0, y1]` rendered in a single pass via `set_frame_clip_y_bands()`, flushing two independent dirty rects on ESP32-P4 MIPI-DSI (preserving hardware 2D `PPA` SRM scaling/rotation) and a contiguous vertical union on SPI/QSPI (`DispBufferAccessor::mark_dirty_rect`), cutting bus traffic 5–12× without tile-stitching stalls.
- **One 9-geometry responsive engine with zero object-tree RAM overhead:** All 14 self-contained `IApp` page singletons share a single immediate-mode layout (`SafeFrame`, `solve_vstack`, and `ExpandedSplitLayout` 2-pane Master/Detail on `>= 800 dp` tablets) and co-located `FrameHitTable` (`kMaxRegions = 192` 16-byte `HitRegion` entries with `(slot_idx, WidgetPart)` sub-targeting and `>= 7.0 mm` physical millimetre targets from `LATTER_PANEL_PPI`)—with zero retained widget trees, per-object style allocations, or heap fragmentation across view transitions.
- **PSRAM-budgeted procedural weather & two-tier vector icons:** Static sky gradients, star domes, and a `16.8 KB` 8×8 BC4 lunar albedo LUT (`lunar_albedo_lut.cpp`) bake once into PSRAM (`SkyBaseCache`), while Q4 SWAR clouds and Q8 fixed-point rain, snow, and lightning composite over `LATTER_HOT_PIXEL` (`-O2`) RGB565 scanlines with zero per-pixel floating-point math. Icons render from a curated **305-icon Core Pack** (`27.2 KB` `.rodata`) paired with a 64-slot PSRAM dynamic `icon_pack` LRU cache streaming any of the 7,447 `@mdi/js` icons on demand from `ha-latter`.
- **Native 9-geometry ASan/UBSan C++20 host tests:** Because every UI header except `ui_esphome_display.h` has zero ESPHome or ESP-IDF includes, CI compiles and executes all 14 `IApp` modules, hit-table geometry invariants, C++20 `concept` HAL drivers, and `TouchFrame[5]` multi-touch dispatch natively on the host across all 9 panel geometries (`5.59M` checks per geometry) under AddressSanitizer and UndefinedBehaviorSanitizer in seconds—no simulator harness or physical flashing required.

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
| `system_core.yaml` | Unified declarative core foundation: `version`, `${latter_ref}` default, Native API (`batch_delay: 0ms`, Noise `encryption:`, `keepalive: ${api_keepalive}`, `outgoing_connection:`, `on_client_synced:` -> `LatterRuntime::send_device_hello()`), `time:` (`ha_time` + `sntp_time`), `LATTER_CORE_REV == LATTER_YAML_REV`, all Native API actions forwarding straight into `LatterRuntime`, and deduplicated pull + Noise-encrypted push OTA wiring (`handle_ota_*`). |
| `battery_service.yaml` | Declarative hardware-agnostic battery diagnostics & PWR-key GPIO wiring (included by battery boards; all 1 Hz polling, cutoff, and hibernate sequencing live in `LatterRuntime` & `BatteryPmuDriver`). |
| `audio_pipeline.yaml`, `voice_assistant.yaml` & `game_sounds.yaml` | Declarative audio mixer (`speaker::is_played_out()` exact DMA/mixer drain), Sendspin `Music` media player + album art, `micro_wake_word` (`models/`, `task_core: 1`), `voice_assistant` (`wake_word_audio` two-stage HA verification), internal FLAC `latter_sound_player` (`sounds/<rate>/`), and capability-isolated arcade SFX (`game_sounds.yaml`, omitted when `capabilities.games: false`). Audio arbitration, `LatterAfeMicrophone` (`48 -> 16 kHz` decimator), and on-demand `VaAssetLoader` live natively in `LatterRuntime`. |
| `display_pipeline.yaml` | Declarative `http_request`, `online_image` slots (artwork, wallpaper, screensaver photo, camera; baseline JPEG decoded to RGB565 in PSRAM), and internal `display_brightness` mirrored to Home Assistant via `display_state` RPC. |
| `hal/chip_esp32s3.yaml`, `hal/chip_esp32p4.yaml`, `hal/radio_esp32c6_sdio.yaml` | Shared chip `sdkconfig_options`, ESP32-S3 automatic FreeRTOS light sleep (`240/80 MHz`), ESP32-P4 fixed-`CPLL` / `200 MHz` PSRAM + `esp_ldo` PHY rail, and parameterized ESP32-C6 SDIO Wi-Fi/BLE co-processor (omitted on Ethernet-only P4 boards). |
| `hal/audio_es8311_duplex.yaml`, `hal/audio_es8311_es7210_duplex.yaml` | Full-duplex 48 kHz I2S bus, ES8311 / ES7210 codecs, `physical_speaker` (`timeout: 4s`), and `LatterAfeMicrophone` 16 kHz fan-out; codec power/mute/MCLK control runs in `Es8311AudioCodecDriver`. |
| `hal/imu_qmi8658.yaml` | Declarative QMI8658 accel/gyro sensors and WoM `INT1` pin wiring; power-mode transitions and WoM qualification run in `Qmi8658ImuDriver`. |

### `include/` & `components/`: 3-Component Compiled C++20 Platform

| Component | Staged Headers & Compiled Translation Units |
| :--- | :--- |
| **`components/latter_core/`** *(`namespace latter_core`, zero `ui_*.h` coupling)* | **Headers (`include/`, `include/hal/`, & `include/state/`, `STAGED_HEADERS`, minimal `GLOBAL_YAML_INCLUDES`):** `latter_traits.h`, `latter_touch_types.h`, `latter_runtime_iface.h` (`ILatterRuntime` / `IUiBridge`), non-polymorphic C++20 `concept` HAL `hal/hal_drivers.h` (`AudioCodecDriver`, `BatteryPmuDriver`, `RtcDriver`, `ImuDriver`, `PowerSleepDriver`, `TouchHalDriver` + `Null*` structs + `HalDrivers`), SPIRAM-backed `state/{state_common,state_tile_grid,state_prefs,state_shortcuts,state_nav,state_media,state_areas,state_weather_cal,state_time_alarms,state_alerts_intercom,device_runtime_state,state_nvs_snapshot}.h`, `latter_tlv.h`, `latter_prefs_codec.h` (generated), `esphome_bridge.h`, `hal_manifest.h`, `hal_battery.h`, `hal_imu_qmi8658.h`, `hal_panel_power.h`, `hal_{sleep_pm,radio_policy,display_lifecycle}.h`, `hal_touch.h`, `hal_video_stream.h`, `hal_intercom_audio.h` (`LatterAfeMicrophone`), `hal_link_report.h`, `audio_router.h` (`VaAssetLoader`), `latter_protocol.h` (generated), `latter_rpc.h`, `latter_actions.h`, `latter_prof.h`.<br/>**Flat TUs (`components/latter_core/`):** `latter_runtime.cpp`, `latter_runtime_{audio,voice,media,power,link}.cpp`, `state_prefs_nvs.cpp`, `state_domains.cpp`, `state_actions.cpp`, `latter_rpc.cpp`, `latter_actions.cpp`, `power_battery.cpp`, `audio_es8311.cpp`, `audio_session.cpp`, `va_asset_loader.cpp`, `intercom_audio.cpp`, `intercom_client_esp.cpp`, `imu_qmi8658.cpp`, `touch_hal.cpp`, `pm_light_sleep.cpp`, `pm_telemetry_stall.cpp`, `weak_link_policy.cpp`, `display_lifecycle.cpp`, `video_{parser,decoder,client_esp}.cpp`, `core_store.cpp`, `runtime_controllers.cpp`, `device_sync_controllers.cpp`, `esphome_bridge.cpp`. Always auto-loads `latter_ui`. |
| **`components/latter_ui/`** *(`namespace latter_ui`, universal display UI)* | **Staged Headers (`STAGED_HEADERS`, `ui_*.h`, `GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)`):** pure leaves (`ui_{panel_traits,scale,color,surface,widget_ids,panel_metrics,hit_table,page_geoms,types,app_module}.h`), host-compilable GFX/widgets/compositor/pages/touch (`ui_{mdi,touch_recognizer,dirty_band,frame_context,gfx,layout,widgets,tile_grid,control_grid,compositor,pages,touch_engine}.h`), and sole ESPHome bridge (`ui_esphome_display.h`).<br/>**Flat TUs (`components/latter_ui/`):** `latter_ui_bridge.cpp`, `hit_table`, `ui_gfx`, `ui_gfx_text_art`, `ui_mdi` + `ui_mdi_runtime.inc`, `ui_widgets`, `ui_widgets_icons_chrome`, `ui_tile_grid`, `ui_control_grid`, `ui_compositor` (unified compositor & 20 ms/250 ms cadence), `compositor_state_hash`, `overlay_{notification,quick_actions,takeover,voice_assistant,va_waves,va_volumetric,va_character}`, `touch_engine`, `touch_dispatch_nav`, `touch_security_shortcuts`, `page_router`, `clock_faces`, `clock_nixie`, `lunar_albedo_lut`, `weather_sky_fx`, `games_{imu,touch}`, `screensaver_fx`, `showcase_engine` (`LATTER_HAS_SHOWCASE`), and 14 self-contained `IApp` domain pages (`page_{clock,home,time,music,area_hub,home_hub,cameras,remote,weather,calendar,tools,pinned,games,system}.cpp`). |
| **`components/latter_beacon/`** *(internal leaf BLE component)* | `latter_beacon.h` / `latter_beacon.cpp`: raw-HCI BLE iBeacon advertiser and passive observer (`ble_ctrl`) over VHCI or `esp32_hosted` (`< 320 B` ISR-safe ring buffer + RSSI EMA table) with zero Bluedroid/NimBLE host-stack RAM and `< 1 ms` warm `pause()`/`enable()` transitions; never depends on `latter_ui`. |

### `examples/`, `manifests/` & `index.html`
- **`examples/bringup/`**: Hardware bring-up probes generated by `tools/new_board.py --bringup`.
- **`manifests/` & `index.html`**: GitHub Pages ESP Web Tools installer and per-device/per-silicon release manifests.

---

## Power Management, Sleep & OTA Safety

- **Single Awake-Lock Owner (`latter_awake`).** Coordinated exclusively in [`components/latter_core/`](../components/latter_core/) (`LatterRuntime::apply_power_policy()` -> `hal_drivers().power_sleep.apply()` / `pm_apply()` in `pm_light_sleep.cpp` / `include/hal_sleep_pm.h`). Held while the screen or screensaver is active, USB power is connected, or audio, wake word, Assist, OTA, games, ringing alarms/timers, Find My, alerts, or doorbell audio are active; released only in battery screen-off quiet.
- **ESP32-S3 Automatic Light Sleep (`~5–8 mA`).** `chip_esp32s3.yaml` enables `enable_light_sleep: true` (`240 MHz` max / `80 MHz` min, `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"`, stock Wi-Fi MAC/baseband power-down). Releasing `latter_awake` arms `< 300 us` GPIO wake pins (`LATTER_PWR_KEY_PIN`, `LATTER_ACTION_BTN_PIN`, `LATTER_TOUCH_INT_PIN`, `LATTER_IMU_INT1_PIN` with ISR edge re-delivery), pauses `latter_beacon` in `< 1 ms` via `HCI_LE_Set_Adv_Enable(0)` during battery screen-off / HA sync yields (tearing down the BT controller via `ble_ctrl->disable()` on USB unless `ble_beacon_mode == "always"`, and on pre-OTA TCP accept / active OTA, so ESP-IDF Wi-Fi/BT coex releases `WIFI_PS_MIN_MODEM` and allows true `WIFI_PS_NONE`), and stretches the main loop to **`1,000 ms`** (**`250 ms`** while touch wake is armed). Active screens (`display_power_state == 0`), HA link settling, and sustained weak RSSI below **`-82 dBm`** (clearing only after staying above **`-78 dBm`** for 2 minutes; `#ifdef USE_WIFI`-guarded so Ethernet-only boards compile cleanly) hold both `latter_awake` and `WIFI_PS_NONE`; off-site (`!wifi_connected`), Wi-Fi scans back off exponentially (`15 s -> 60 s -> 300 s`, `~2–4 mA`).
- **ESP32-P4 Fixed-CPLL Quiet Loop & MIPI-DSI OTA.** ESP32-P4 boards intentionally omit `power_management:` (`40 MHz` XTAL DFS retunes MSPI timing across `esp_hosted` SDIO DMA and causes WDT resets), keeping fixed `CPLL` (`360` / `400 MHz`) + `200 MHz` PSRAM and pacing battery screen-off loops at `1,000 ms` (`250 ms` touch wake) so both RISC-V cores idle in `wfi`. On MIPI-DSI targets (`display.dsi_iram_safe: true`), ESPHome `2026.11.0+` natively places the MIPI-DSI refresh callback in IRAM (`CONFIG_LCD_DSI_ISR_CACHE_SAFE`), paired with `CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"` (`>= 10%` / `>= 500 ms` OTA redraws after evicting lazy PSRAM stores) so DPI scanout never tears during flash erases on ESP-IDF 6.1+.

---

## Build, CI & Requirements

- **Validation Gate (`validate.yml`):** Runs a fast `Preflight` gate (`tools/verify_core.py --fast` + Python generators), 4 balanced ASan/UBSan 9-geometry C++20 host test shards (`tests/host/*.cpp`), C++20 trait-matrix syntax & `<= 2,048 B` stack-usage checks, 4-way parallel `esphome config` across `examples/bringup/*.yaml` and all 6 flagship device configs, and full 6-variant firmware compilation on `dev` before fast-forwarding `main`.
- **Release (`release.yml`):** Enforces zero `L`-confidence board facts (`check_boards.py --release --check-docs`), compiles all device and P4 silicon variants in `esphome/esphome:2026.12.3`, generates MD5 OTA manifests + `.elf` debug symbols, and deploys the Web Installer to GitHub Pages.
- **Compiler Requirements:** ESPHome `2026.12.3+` (`ESPHOME_VERSION_CODE` + `LATTER_CORE_REV == LATTER_YAML_REV` static asserts in `include/esphome_bridge.h` / `modules/system_core.yaml`), ESP-IDF 6.1+ C++20, PSRAM full-frame RGB565 display buffers, `esp32.framework.advanced.compiler_optimization` (`SIZE` on 8 MB PSRAM S3 with function-level `LATTER_HOT_PIXEL` `-O2` + compile-time endianness / `PERF` on 32 MB PSRAM P4), `flash_mode: qio`, and `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` S3 / `"128"` P4).
