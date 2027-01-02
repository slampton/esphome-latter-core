# Architecture

Latter spans two lockstep repositories—**[`ha-latter`](https://github.com/slampton/ha-latter)** (the local Home Assistant server brain and **Latter Studio** web control plane) and **`esphome-latter-core`** (this repository: the deterministic C++20 real-time display OS, raw-HCI BLE radio leaf, and hardware catalog). For the complete end-to-end four-layer overview across Studio, Home Assistant, shared contracts, and firmware, see the **[Latter System Architecture Guide](https://github.com/slampton/ha-latter/blob/main/docs/architecture.md)**.

## Full-Stack Context & Shared Contracts

| Layer / Boundary | Technology Stack | Responsibility & Why It Wins |
| :--- | :--- | :--- |
| **1. Latter Studio** *(`ha-latter/frontend_src/`)* | `TypeScript` + stock `Lit` + `esbuild` (`62.64 KiB .br`) | Native Home Assistant sidebar control plane (`Sites`, `Areas`, `Devices`, `Groups`, visual pinned tile grids, BLE radar, `Policies`) rendering 91 preferences directly from `studio_contract.json` with live 4-tier RBAC (`studio_role_bindings`). |
| **2. `ha-latter` Hub** *(`custom_components/latter/`)* | In-process `Python asyncio` (4-tier zero-cycle DAG) | Offloads entity curation, shared-UUID BLE Area presence (**Voice Follows Me**), Music Assistant browsing, host-adaptive `MediaBudgetManager` pools, shared FFmpeg camera transcoding, baseline 4:2:0 JPEG resizing, zero-DSP `O(1)` 2-party / Area hunt-group intercom relay (+ 4-frame `N > 2` PCM mixer), pure-stdlib non-Latin phonetic transliteration (`clean_proto_text()`), and 4-tier RBAC onto Home Assistant with zero MQTT or cloud dependencies. |
| **3. Shared Contracts & Dual-Channel Wire** | `protocol/latter_v1.json` codegen + Native API & Signed LAN `/api/latter/*` | `tools/gen_protocol.py` generates `latter_protocol.h`, `PersistedDevicePrefs` + NVS TLV codec (`latter_prefs_codec.h`), and `ha-latter`'s byte-identical `protocol_v1.json` (`protocol_rev = 3`, **OTA-Safe Quarantine Mode** on version skew). Interactive state/RPCs use the Noise-encrypted ESPHome Native API (`esphome.latter_rpc`), while baseline JPEGs, MJPEG cameras, `LPK2` animations, and 16 kHz PCM intercom streams use per-Device subnet/VLAN CIDR-matched `HKDF-SHA256` LAN URLs (`UrlSigner.get_lan_base_url(device_ip=...)` + `lan_media_base_url`) alongside `Sendspin` lossless music so heavy media never lags UI taps. |
| **4. `esphome-latter-core`** *(this repository)* | `ESPHome 2026.12.3+` + `ESP-IDF 6.1+` + `C++20` | Slim declarative YAML for Wi-Fi (`ap:` fallback), API, OTA, `Sendspin`, and Assist plumbing + three compiled C++20 components (`latter_core`, `latter_ui`, `latter_beacon`) with single-writer `loopTask` SPIRAM state, background PSRAM `StaticTask` workers (`0 ms` art decode stalls), non-polymorphic C++20 `concept` HAL drivers (`hal::hal_*()`), direct `RGB565` scanline rendering + AP Setup QR card, and `320–328 B` raw-HCI BLE. |

---

## Acyclic 3-Component Firmware Architecture

```mermaid
flowchart TD
    D["devices/*.yaml<br/>one per product"] --> B["boards/*.yaml + modules/hal/<br/>single-source facts & declarative HAL"]
    D --> U["modules/latter_display_firmware.yaml<br/>shared display firmware umbrella"]
    U --> M["modules/<br/>system_core · battery_service · audio_pipeline<br/>voice_assistant · display_pipeline · game_sounds"]
    U --> G["modules/gui.yaml<br/>fonts + !extend disp1 render shell"]
    G --> CUI["components/latter_ui (namespace latter_ui)<br/>LatterUiBridge (IUiBridge), GFX, DirtyYBands, FrameHitTable, AP Setup QR & 14 IApp pages"]
    M --> CC["components/latter_core (namespace latter_core)<br/>LatterRuntime (ILatterRuntime) · C++20 concept hal::hal_*() · SPIRAM state · StaticTask workers · Protocol v1 · PM/sleep · AFE audio"]
    M --> CB["components/latter_beacon<br/>raw-HCI BLE iBeacon TX (shared Site UUID + NVS major/minor) & passive observer"]
    B --> CC
    CUI --> CC
```

Each product file in `devices/` combines its board HAL with the shared display umbrella (`modules/latter_display_firmware.yaml`) and three compiled C++20 PlatformIO components (`latter_core`, `latter_ui`, `latter_beacon`). Runtime orchestration lives in two native ESPHome C++20 components—`LatterRuntime` (`components/latter_core/latter_runtime.{h,cpp}`, implementing `ILatterRuntime`) and `LatterUiBridge` (`components/latter_ui/latter_ui_bridge.{h,cpp}`, implementing `IUiBridge`)—communicating across the narrow pure-virtual `include/latter_runtime_iface.h` boundary (`28` runtime virtuals, `21` UI bridge virtuals) with zero YAML scripts and zero untyped adapter trampolines. Every hand-authored header and translation unit sits inside a zero-cycle `#include` graph enforced by full Tarjan SCC plus coarse component/header boundaries in `tools/verify_core/`:

- **`latter_core` (`namespace latter_core`) and `latter_beacon` never depend on `latter_ui`** (zero `ui_*.h` includes or `latter_ui::` references in core headers or TUs; zero `using namespace` directives in headers; core notifies UI solely through `IUiBridge` in `include/latter_runtime_iface.h`).
- **Inside `include/ui_*.h` (`namespace latter_ui`)**, only `ui_esphome_display.h` may include `esphome/*` or `hal_*.h`, keeping the entire graphics, widget, compositor, Wi-Fi AP QR onboarding surface, touch, and 14-page `IApp` rendering engine pure C++20 and host-compilable (with `SpyLatterRuntime` and `SpyUiBridge` verifying cross-component calls directly in host tests). `ui_gfx` decouples from domain pages and background loaders via `register_psram_cache_evictor()` / `evict_registered_psram_caches()`.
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

Device files define only what varies per SKU: `wifi` (`id: wifi_ctrl`), `latter_beacon` (`id: ble_ctrl` + default `minor`), `improv_serial`, the `Project Firmware` HTTPS OTA manifest URL, and product default substitutions. All volatile runtime state lives in `DeviceRuntimeState` (`latter_core::runtime_state()`, `include/state/device_runtime_state.h`—using 12-byte zero-SSO `PsramString` and `PsramVector<T>` in external SPIRAM so dynamic catalogs never fragment internal SRAM, plus lazily allocated `CalendarWindowStore`, background decoded art slots, and streamed `VaAssetLoader`), and all persisted state lives in code-generated `PersistedDevicePrefs` (`include/latter_prefs_codec.h`, CRC-32 versioned TLV NVS blob), NVS-persisted BLE `(uuid, major, minor)` identity, and cold-boot `HibernateSnapshot` v2 (`include/state/state_nvs_snapshot.h`), with **zero YAML `globals:`**.

---

## Why Custom C++20 UI Instead of LVGL?

LVGL is a solid general-purpose widget toolkit, and ESPHome ships first-class integration for it—but Latter's target displays span `320×480` SPI panels, `360×360` / `466×466` round and `410×502` rectangular QSPI AMOLEDs, `720×720` MIPI-DSI square panels, and `800×480`–`1280×800` landscape panels while running full-duplex 48 kHz audio, `microWakeWord`, `Sendspin` streaming, and MJPEG cameras concurrently in the same address space. Writing a small, self-contained C++20 immediate-mode renderer directly over `Rgb565Surface` gave us deterministic memory, flush bandwidth, and testing guarantees that an object-tree toolkit makes hard to hold:

- **1-pass 2-band `DirtyYBands` contiguous DMA (`stride == W`):** `DirtyYBands` (`include/ui_dirty_band.h`) tracks up to two disjoint `2px`-aligned full-width horizontal bands `[y0, y1]` rendered in a single pass via `set_frame_clip_y_bands()`, flushing two independent dirty rects on ESP32-P4 MIPI-DSI (preserving hardware 2D `PPA` SRM scaling/rotation) and a contiguous vertical union on SPI/QSPI (`DispBufferAccessor::mark_dirty_rect`), cutting bus traffic 5–12× without tile-stitching stalls. *(Tradeoff: `>= 3` simultaneous vertically separated animations coalesce into 2 bands for those frames—bounded deterministically with zero extra render passes.)*
- **One 9-geometry responsive engine with zero object-tree RAM overhead:** All 14 self-contained `IApp` page singletons (plus the zero-heap Wi-Fi AP Setup QR onboarding card) share a single immediate-mode layout (`SafeFrame`, `solve_vstack`, and `ExpandedSplitLayout` 2-pane Master/Detail on `>= 800 dp` tablets) and co-located `FrameHitTable` (`kMaxRegions = 192` 16-byte `HitRegion` entries with `(slot_idx, WidgetPart)` sub-targeting and `>= 7.0 mm` physical millimetre primary targets from `LATTER_PANEL_PPI`)—with zero retained widget trees, per-object style allocations, or heap fragmentation across view transitions.
- **PSRAM-budgeted procedural weather, two-tier vector icons & server-side transliteration:** Static sky gradients, star domes, and a `16.8 KB` 8×8 BC4 lunar albedo LUT (`lunar_albedo_lut.cpp`, saving `156 KB` `.rodata`) bake once into PSRAM (`SkyBaseCache`), while Q4 SWAR clouds and Q8 fixed-point rain, snow, and lightning composite over `LATTER_HOT_PIXEL` (`-O2`) RGB565 scanlines with zero per-pixel floating-point math. Icons render from a curated **305-icon Core Pack** (**`29.7 KB`** total `.rodata` in `ui_mdi.cpp`—`27.2 KB` compressed Bezier blob + lookup tables) paired with a 64-slot (`24 KiB`) PSRAM dynamic `icon_pack` LRU cache streaming any of the 7,447 `@mdi/js` icons on demand from `ha-latter`. Baked Roboto/Orbitron bitmap fonts stay lean on Latin-1 + Latin Extended-A while `ha-latter`'s `clean_proto_text()` phonetically transliterates Cyrillic, Greek, Japanese Hiragana/Katakana, and Korean Hangul titles into legible Latin glyphs before transmission.
- **Native 9-geometry ASan/UBSan C++20 host tests:** Because every UI header except `ui_esphome_display.h` has zero ESPHome or ESP-IDF includes, CI compiles and executes all 14 `IApp` modules, Wi-Fi AP QR onboarding, hit-table geometry invariants, C++20 `concept` HAL drivers, and `TouchFrame[5]` multi-touch dispatch natively on the host across all 9 panel geometries (`320×480`..`1280×800`) plus `CORE_HOST` (**`93.85M` (`93,853,337`) total checks**, scaling from `3.23M` to `28.43M` per target) under AddressSanitizer and UndefinedBehaviorSanitizer in seconds.

---

## FreeRTOS Task Topology, Memory Budgets & Audio Data Paths

```mermaid
flowchart LR
    subgraph LOOP["ESPHome loopTask (Single Writer of DeviceRuntimeState, I2C & latter_ui)"]
        RT["LatterRuntime + Protocol v1 JsonCursor"]
        UI["latter_ui (14 IApp Pages + AP QR + DirtyYBands)"]
        RT <--> UI
    end

    subgraph WORKERS["PSRAM-Stacked StaticTask Workers & Core 1 Tasks"]
        ART["art_loader_esp StaticTask (16 KiB · BG HTTP + HW/SW JPEG Decode)"]
        VID["latter_video StaticTask (8 KiB · MJPEG RX + HW/SW Decode)"]
        IC["latter_ic StaticTask (12 KiB Core 1 · Binary WS + esp-sr AEC)"]
        VA["VaAssetLoader StaticTask (6 KiB · Streamed LPK2 -> SPIRAM)"]
        MWW["micro_wake_word (Core 1 TFLite -> 1500 ms wake_word_audio)"]
    end

    subgraph IO["Controller / DMA / IRAM Callbacks"]
        HCI["VHCI / esp_hosted HCI RX -> 8-Slot SPSC Ring + Seqlock UUID"]
        I2S["48 kHz Duplex I2S + Sendspin FLAC/PCM + 16 kHz LatterAfeMicrophone"]
        DSI["IRAM MIPI-DSI / GDMA Scanout + S3 GPIO Wake (< 300 us)"]
    end

    ART -->|"Atomic PSRAM RGB565 Swap (0 ms stall)"| RT
    VID -->|"Double-Buffered PSRAM idx_mux"| UI
    IC <-->|"4096-Sample Ring + EchoRefTimeline"| I2S
    I2S --> MWW
    VA -->|"SPIRAM Pointer Publish"| RT
    HCI -->|"Atomics / Seqlock"| RT
```

1. **Single-Writer `loopTask` Concurrency Contract:** `DeviceRuntimeState`, all I2C peripheral drivers (`hal::hal_*()`), Protocol v1 `JsonCursor` ingestion, and `latter_ui` frame composition execute exclusively on `loopTask`—eliminating recursive mutexes and lock-order deadlocks. Blocking network I/O, JPEG decompression, and real-time DSP execute on dedicated PSRAM-stacked `esphome::StaticTask` workers (`art_loader_esp` [`16 KiB`, replacing stock synchronous `online_image` so wallpaper/artwork/snapshot JPEGs incur **`0 ms` `loopTask` decode stalls**], `latter_video` [`8 KiB`], `latter_ic` [`12 KiB` on Core 1], `latter_va_lpk` [`6 KiB`], and Core 1 `micro_wake_word`), crossing back to `loopTask` strictly via bounded lock-free SPSC rings or spinlock-swapped PSRAM double buffers.
2. **SRAM, SPIRAM & Deterministic Eviction Order:**
   - **Internal SRAM protection:** `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` on 8 MB PSRAM S3, `"128"` on 32 MB PSRAM P4), GCC `-Wstack-usage <= 2048 B` enforced in CI, 12-byte zero-SSO `PsramString` / `PsramVector<T>`, `320–328 B` static-only `latter_beacon` (zero heap, saving ~40+ KB vs. NimBLE/Bluedroid), and HMAC-signed LAN HTTP media (avoiding 3× ~40 KB internal-SRAM mbedTLS sessions on S3).
   - **Deterministic PSRAM eviction ladder (`evict_registered_psram_caches()` / `evict_heavy_psram_caches()`):** On screen-off, hibernate, low-SPIRAM pressure, or pre-OTA (`handle_ota_begin()`), firmware deterministically evicts decoded background art/wallpaper slots, `SkyBaseCache`, `CalendarWindowStore` (`125.06 KiB`), `VaAssetLoader` (`va_jazzy.lpk2`), live MJPEG video buffers, and dynamic Tier-1 `MdiRasterCache` entries while keeping active `RGB565` display scanout (`300–425 KB` on S3; `1.04–2.05 MB` on P4 up to `1280×800`) intact.
3. **`Sendspin` Lossless Music & Two-Stage `wake_word_audio` Verification:**
   - While `ha-latter` curates Music Assistant browse trees, queues, favorites, and synced LRC lyrics over Protocol v1, lossless `FLAC` / `PCM` music audio streams directly to the Device's `Sendspin` media player (`modules/audio_pipeline.yaml`) into the 48 kHz hardware mixer (`speaker::is_played_out()` exact DMA/mixer drain).
   - On-device `micro_wake_word` (`task_core: 1`, fed by `LatterAfeMicrophone`'s 5-tap `sinc^2` `48 -> 16 kHz` decimator) triggers `voice_assistant.wake_word_audio` (`1,500 ms` pre-roll buffer, `2 s` timeout) for **silent Home Assistant server verification**—rejecting false wakes before waking the screen or ducking/pausing `Sendspin` music, while enabling sensitive two-tier server-verified wake cutoffs (`128/102/77`).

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
| `latter_display_firmware.yaml` | Shared display firmware umbrella (`logger:`, `safe_mode:`, Wi-Fi `ap:` + `captive_portal:` + `improv_serial:` onboarding fallback, core declarative modules, audio/voice modules, display pipeline, and `modules/gui.yaml`). |
| `gui.yaml` | Thin declarative UI shell with auto-sized fonts (`latter_board_config.h` parity), `theme_primary`, and `!extend disp1` render lambda delegating to `render_esphome_display_frame()` (`ui_esphome_display.h` + `ui_compositor.cpp`). → [Device UI design guide](device-ui-design.md) |
| `system_core.yaml` | Unified declarative core foundation: `version`, `${latter_ref}` default, Native API (`batch_delay: 0ms`, Noise `encryption:`, `keepalive: ${api_keepalive}`, `outgoing_connection:`, `on_client_synced:` -> `LatterRuntime::on_api_client_synced()`), `time:` (`ha_time` + `sntp_time`), `LATTER_CORE_REV == LATTER_YAML_REV`, all Native API actions (including `latter_set_beacon_uuid(uuid, major, minor)`) forwarding straight into `LatterRuntime`, and deduplicated pull + Noise-encrypted push OTA wiring (`handle_ota_*`). |
| `battery_service.yaml` | Declarative hardware-agnostic battery diagnostics & PWR-key GPIO wiring (included by battery boards; all 1 Hz polling, cutoff, and hibernate sequencing live in `LatterRuntime` & `BatteryPmuDriver`). |
| `audio_pipeline.yaml`, `voice_assistant.yaml` & `game_sounds.yaml` | Declarative audio mixer (`speaker::is_played_out()` exact DMA/mixer drain), `Sendspin` `Music` media player (`FLAC`/`PCM`) + local `album_art`, `micro_wake_word` (`models/`, `task_core: 1`), `voice_assistant` (`wake_word_audio` two-stage HA verification), internal FLAC `latter_sound_player` (`sounds/<rate>/`), and capability-isolated arcade SFX (`game_sounds.yaml`, omitted when `capabilities.games: false`). Audio arbitration, `LatterAfeMicrophone` (`48 -> 16 kHz` decimator), and on-demand `VaAssetLoader` live natively in `LatterRuntime`. |
| `display_pipeline.yaml` | Declarative `http_request` client paired with `latter_core`'s background PSRAM-stacked `StaticTask` JPEG art loader (`art_loader_esp`, reusing `video_decoder.cpp` for P4 HW JPEG DMA + S3 background `esp_jpeg` decode into PSRAM `RGB565` across remote album art, home wallpaper, screensaver photo, and camera snapshot slots with `0 ms` `loopTask` stalls), plus internal `display_brightness` mirrored to Home Assistant via `display_state` RPC. |
| `hal/chip_esp32s3.yaml`, `hal/chip_esp32p4.yaml`, `hal/radio_esp32c6_sdio.yaml` | Shared chip `sdkconfig_options`, ESP32-S3 automatic FreeRTOS light sleep (`240/80 MHz`), ESP32-P4 fixed-`CPLL` / `200 MHz` PSRAM + `esp_ldo` PHY rail, and parameterized ESP32-C6 SDIO Wi-Fi/BLE co-processor (omitted on Ethernet-only P4 boards). |
| `hal/audio_es8311_duplex.yaml`, `hal/audio_es8311_es7210_duplex.yaml` | Full-duplex 48 kHz I2S bus, ES8311 / ES7210 codecs, `physical_speaker` (`timeout: 4s`), and `LatterAfeMicrophone` 16 kHz fan-out; codec power/mute/MCLK control runs in `Es8311AudioCodecDriver`. |
| `hal/imu_qmi8658.yaml` | Declarative QMI8658 accel/gyro sensors and WoM `INT1` pin wiring; power-mode transitions and WoM qualification run in `Qmi8658ImuDriver`. |

### `include/` & `components/`: 3-Component Compiled C++20 Platform

| Component | Staged Headers & Compiled Translation Units |
| :--- | :--- |
| **`components/latter_core/`** *(`namespace latter_core`, zero `ui_*.h` coupling)* | **Headers (`include/`, `include/hal/`, & `include/state/`, `STAGED_HEADERS`, minimal `GLOBAL_YAML_INCLUDES`):** `latter_traits.h`, `latter_touch_types.h`, `latter_runtime_iface.h` (`ILatterRuntime` / `IUiBridge`), non-polymorphic C++20 `concept` HAL `hal/hal_drivers.h` (`AudioCodecDriver`, `BatteryPmuDriver`, `RtcDriver`, `ImuDriver`, `PowerSleepDriver`, `TouchDriver` + `0-byte` `Null*` structs + free accessors `hal::hal_audio_codec()`, `hal::hal_battery_pmu()`, `hal::hal_rtc()`, `hal::hal_imu()`, `hal::hal_power_sleep()`, `hal::hal_touch()`), SPIRAM-backed `state/{state_common,state_tile_grid,state_prefs,state_shortcuts,state_nav,state_media,state_areas,state_weather_cal,state_time_alarms,state_alerts_intercom,device_runtime_state,state_nvs_snapshot}.h`, `latter_json.h`, `latter_tlv.h`, `latter_prefs_codec.h` (generated), `esphome_bridge.h`, `hal_manifest.h`, `hal_battery.h`, `hal_imu_qmi8658.h`, `hal_panel_power.h`, `hal_{sleep_pm,radio_policy,display_lifecycle}.h`, `hal_touch.h`, `hal_art_loader.h` (`LatterArtLoader`), `hal_video_stream.h`, `hal_intercom_audio.h` (`LatterAfeMicrophone`), `hal_link_report.h`, `audio_router.h` (`VaAssetLoader`), `latter_protocol.h` (generated), `latter_rpc.h`, `latter_actions.h`, `latter_prof.h`.<br/>**Flat TUs (`components/latter_core/`):** `latter_runtime.cpp`, `latter_runtime_{audio,media,power}.cpp`, `latter_json.cpp`, `state_prefs_nvs.cpp`, `state_nvs_snapshot.cpp`, `state_domains.cpp`, `state_actions.cpp`, `latter_rpc.cpp`, `latter_actions.cpp`, `power_battery.cpp`, `audio_es8311.cpp`, `audio_session.cpp`, `va_asset_loader.cpp`, `art_loader_esp.cpp`, `intercom_audio.cpp`, `intercom_client_esp.cpp`, `imu_qmi8658.cpp`, `touch_hal.cpp`, `pm_light_sleep.cpp`, `pm_telemetry_stall.cpp`, `weak_link_policy.cpp`, `display_lifecycle.cpp`, `video_{parser,decoder,client_esp}.cpp`, `core_store.cpp`, `runtime_controllers.cpp`, `device_sync_controllers.cpp`, `esphome_bridge.cpp`. Always auto-loads `latter_ui`. |
| **`components/latter_ui/`** *(`namespace latter_ui`, universal display UI)* | **Staged Headers (`STAGED_HEADERS`, `ui_*.h`, `GLOBAL_YAML_INCLUDES = ("ui_esphome_display.h",)`):** pure leaves (`ui_{panel_traits,scale,color,surface,widget_ids,panel_metrics,hit_table,page_geoms,types,cadence,app_module}.h`), host-compilable GFX/widgets/compositor/pages/touch (`ui_{mdi,touch_recognizer,dirty_band,frame_context,gfx,layout,widgets,tile_grid,control_grid,compositor,pages,touch_engine}.h`), and sole ESPHome bridge (`ui_esphome_display.h`).<br/>**Flat TUs (`components/latter_ui/`):** `latter_ui_bridge.cpp`, `hit_table.cpp`, `ui_gfx.cpp`, `ui_gfx_text_art.cpp`, `ui_mdi.cpp` + `ui_mdi_runtime.inc`, `ui_widgets.cpp`, `ui_widgets_icons_chrome.cpp`, `ui_tile_grid.cpp`, `ui_control_grid.cpp`, `ui_compositor.cpp` (unified compositor & 20 ms/250 ms cadence), `overlay_{notification,quick_actions,takeover,voice_assistant,va_waves,va_volumetric,va_character}.cpp` (incl. zero-heap ISO/IEC 18004 Wi-Fi AP Setup QR takeover in `overlay_takeover.cpp`), `touch_engine.cpp`, `touch_dispatch_nav.cpp`, `touch_security_shortcuts.cpp`, `page_router.cpp`, `clock_faces.cpp`, `clock_nixie.cpp`, `lunar_albedo_lut.cpp`, `weather_sky_fx.cpp`, `games_{imu,touch}.cpp`, `screensaver_fx.cpp`, `showcase_engine.cpp` (`LATTER_HAS_SHOWCASE`), and 14 self-contained `IApp` domain pages (`page_{clock,home,time,music,area_hub,home_hub,cameras,remote,weather,calendar,tools,pinned,games,system}.cpp`). |
| **`components/latter_beacon/`** *(internal leaf BLE component)* | `latter_beacon.h` / `latter_beacon.cpp`: raw-HCI BLE iBeacon advertiser (shared Site `system_ble_uuid` + NVS-persisted `major`/`minor`) and stationary-anchor passive HCI observer seam (`ble_ctrl`) over `VHCI` or `esp_hosted` (`236 B` 8-slot lock-free SPSC ring + RSSI EMA table; `320 B` P4 / `328 B` S3 total static + instance RAM, zero heap) with `< 1 ms` warm `pause()`/`enable()` transitions; never depends on `latter_ui`. |

### `examples/`, `manifests/` & `index.html`
- **`examples/bringup/`**: Hardware bring-up probes generated by `tools/new_board.py --bringup`.
- **`manifests/` & `index.html`**: GitHub Pages ESP Web Tools installer and per-device/per-silicon release manifests.

---

## Power Management, Offline Autonomy, Version Skew & Security

### Power State Machine & Measured Current Envelope

| Power State | ESP32-S3 (`8 MB` PSRAM) | ESP32-P4 + ESP32-C6 (`32 MB` PSRAM) | Governing Policy |
| :--- | :--- | :--- | :--- |
| **Active Screen / Media** | `~85–160 mA` | `~180–320 mA` (MIPI-DSI + PPA/audio) | `latter_awake` held; `WIFI_PS_NONE` while screen on or weak RSSI `< -82 dBm`. |
| **Connected Battery Standby** | `~5–8 mA` (`82–87%` DTIM-3 auto light-sleep duty) | `~45 mA` (`Docked Only` fixed-`CPLL` RISC-V `wfi`) | `1,000 ms` quiet loop (`250 ms` when touch wake armed); `< 300 µs` S3 GPIO wake. |
| **Always-On Wake Word** | Held on USB / docked policy | `~71 mA` (Core 1 `micro_wake_word` active) | 2-stage `wake_word_audio` rejects false wakes before screen wake. |
| **Off-Site Wi-Fi Disconnected** | `~2–4 mA` | Quiet `wfi` + C6 scan backoff | Exponential Wi-Fi scan backoff (`15 s -> 60 s -> 300 s`). |
| **Battery Hibernate** | `< 50 µA` | `< 50 µA` (AXP2101 / hold cutoff) | Saves `HibernateSnapshot` v2 CRC-32 NVS blob; wakes on PWR key / RTC alarm. |

- **Single Awake-Lock Owner (`latter_awake`).** Coordinated exclusively in [`components/latter_core/`](../components/latter_core/) (`LatterRuntime::apply_power_policy()` -> `hal::hal_power_sleep().apply()` / `pm_apply()` in `pm_light_sleep.cpp` / `include/hal_sleep_pm.h`). Held while the screen or screensaver is active, USB power is connected, or audio, wake word, Assist, OTA, games, ringing alarms/timers, Find My, alerts, or doorbell audio are active; released only in battery screen-off quiet.
- **ESP32-S3 Automatic Light Sleep (`~5–8 mA`).** `chip_esp32s3.yaml` enables `enable_light_sleep: true` (`240 MHz` max / `80 MHz` min, `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP: "n"`, stock Wi-Fi MAC/baseband power-down). Releasing `latter_awake` arms `< 300 µs` GPIO wake pins (`LATTER_PWR_KEY_PIN`, `LATTER_ACTION_BTN_PIN`, `LATTER_TOUCH_INT_PIN`, `LATTER_IMU_INT1_PIN` with ISR edge re-delivery), pauses `latter_beacon` in `< 1 ms` via `HCI_LE_Set_Adv_Enable(0)` during battery screen-off / HA sync yields (tearing down the BT controller via `ble_ctrl->disable()` on USB unless `ble_beacon_mode == "always"`, and on pre-OTA TCP accept / active OTA, freeing `+49 KB` SRAM and unlocking true `WIFI_PS_NONE`), and stretches the main loop to **`1,000 ms`** (**`250 ms`** while touch wake is armed). Active screens (`display_power_state == 0`), HA link settling, and sustained weak RSSI below **`-82 dBm`** (clearing only after staying above **`-78 dBm`** for 2 minutes; `#ifdef USE_WIFI`-guarded) hold both `latter_awake` and `WIFI_PS_NONE`.
- **ESP32-P4 Fixed-CPLL Quiet Loop & MIPI-DSI OTA.** ESP32-P4 boards intentionally omit `power_management:` (`40 MHz` XTAL DFS retunes MSPI timing across `esp_hosted` SDIO DMA and causes WDT resets), keeping fixed `CPLL` (`360` / `400 MHz`) + `200 MHz` PSRAM and pacing battery screen-off loops at `1,000 ms` (`250 ms` touch wake) so both RISC-V cores idle in `wfi`. On MIPI-DSI targets (`display.dsi_iram_safe: true`), ESPHome places the MIPI-DSI refresh callback in IRAM (`CONFIG_LCD_DSI_ISR_CACHE_SAFE`) alongside `CONFIG_DW_GDMA_ISR_IRAM_SAFE: "y"`, redrawing OTA progress at **`>= 1%` steps time-gated at `500 ms` on MIPI-DSI (`250 ms` on SPI/QSPI)** via `ota_progress_min_step_ms()` after `evict_registered_psram_caches()` so DPI scanout never tears during flash erases.

### Offline Autonomy, Rolling Upgrades & Cryptographic Boundaries

- **Offline MCU Autonomy & In-Wall AP Onboarding:** During Wi-Fi drops or `30–90 s` Home Assistant restarts, the MCU keeps accurate time via hardware `PCF85063` / internal RTC, fires local alarms and multi-slot countdown timers autonomously, hydrates cold boots from `HibernateSnapshot` v2, surfaces a non-intrusive `Offline` pill after an `8 s` grace window, and reconciles offline preference tweaks against queued Studio edits on reconnect via `prefs_seq` + 256-bit `dirty_mask` (with same-`boot_id` delta domain sync). Hardwired in-wall 86-box panels without `improv_ble` automatically fall back to Wi-Fi `ap:` captive-portal mode and render a native zero-heap **Wi-Fi AP Setup QR card** on `latter_ui` so credentials can be updated without removing the panel from the wall.
- **Rolling System Upgrades & OTA-Safe Quarantine (`device_hello`):** On `on_api_client_synced()`, firmware emits `device_hello` (`boot_id`, `protocol_rev`, `min_protocol_rev`, `capabilities` bitmask, hardware manifest, and active `beacon` `(uuid, major, minor)`). If `proto_rev < MIN_PROTOCOL_REV`, `ha-latter` places the Device into **OTA-Safe Quarantine Mode**—suppressing incompatible `latter_push_v1` / slot pushes while keeping ESPHome `update.*` OTA, `latter_ping`, `latter_factory_reset`, and `outdated_firmware` Repairs active, then auto-clearing quarantine on post-OTA `device_hello`. Post-`v1.0`, `min_protocol_rev` stays frozen across additive minor releases so hibernating battery Devices wake cleanly months later. → [Device protocol](device-protocol.md)
- **Cryptographic Key Hierarchy & LAN Media Plane:** Control traffic and touch PINs (`v1:` HMAC tokens derived per boot via RFC 5869 `HKDF-SHA256` from ESPHome's 32-byte **Noise PSK** + `boot_id`) travel over the Noise-encrypted Native API. High-bandwidth `/api/latter/*` media streams use short-TTL capability URLs signed with `HKDF-SHA256` subkeys (`"assets"` and epoch-rotatable `"privacy"`) over local LAN HTTP/WS (`UrlSigner.get_lan_base_url(device_ip=...)` multi-VLAN CIDR matching + RFC1918 guard), saving 3× ~40 KB internal-SRAM mbedTLS overhead on ESP32-S3 while external WAN access terminates TLS at a reverse proxy.

---

## Build, CI & Requirements

- **Validation Gate (`validate.yml`):** Runs a fast `Preflight` gate (`tools/verify_core.py --fast` + Python generators), 4 balanced ASan/UBSan 9-geometry C++20 host test shards (`tests/host/*.cpp`), C++20 trait-matrix syntax & `<= 2,048 B` stack-usage checks, 4-way parallel `esphome config` across `examples/bringup/*.yaml` and all 6 flagship device configs, and full 6-variant firmware compilation on `dev` before fast-forwarding `main`.
- **Release (`release.yml`):** Enforces zero `L`-confidence board facts (`check_boards.py --release --check-docs`), compiles all device and P4 silicon variants in `esphome/esphome:2026.12.3`, generates MD5 OTA manifests + `.elf` debug symbols, and deploys the Web Installer to GitHub Pages.
- **Compiler Requirements:** ESPHome `2026.12.3+` (`ESPHOME_VERSION_CODE` + `LATTER_CORE_REV == LATTER_YAML_REV` static asserts in `include/esphome_bridge.h` / `modules/system_core.yaml`), ESP-IDF 6.1+ C++20, PSRAM full-frame RGB565 display buffers, `esp32.framework.advanced.compiler_optimization` (`SIZE` on 8 MB PSRAM S3 with function-level `LATTER_HOT_PIXEL` `-O2` + compile-time endianness / `PERF` on 32 MB PSRAM P4), `flash_mode: qio`, and `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (`"32"` S3 / `"128"` P4).
