# Latter Core

Turnkey firmware and an open-source compiled C++20 companion OS for five off-the-shelf Waveshare ESP32-P4 and ESP32-S3 touch displays, with modular board porting and an internal raw-HCI `latter_beacon` BLE iBeacon component.

[![Validate](https://github.com/slampton/esphome-latter-core/actions/workflows/validate.yml/badge.svg)](https://github.com/slampton/esphome-latter-core/actions/workflows/validate.yml)
[![Release](https://img.shields.io/github/v/release/slampton/esphome-latter-core)](https://github.com/slampton/esphome-latter-core/releases)
[![License](https://img.shields.io/badge/License-Apache%202.0-green.svg)](LICENSE)

Built on [ESPHome](https://esphome.io) and paired with the **[Latter (`ha-latter`)](https://github.com/slampton/ha-latter)** Home Assistant integration, every supported display runs the **exact same compiled OS**—flashed from your browser in ~2 minutes and configured live from Home Assistant with **zero hardcoded entity IDs and zero YAML reflashing**.

| Repository | Runs on | Responsibility |
| :--- | :--- | :--- |
| **[ha-latter](https://github.com/slampton/ha-latter)** | Home Assistant | Integration and **Latter Studio**: live entity mapping, visual tile-grid editor, BLE Area presence, signed LAN media proxy, and automations. **Start there** if you're setting up a home. |
| **esphome-latter-core** *(this repo)* | ESP32-P4 / ESP32-S3 | Compiled C++20 companion OS (`latter_core`, `latter_ui`, `latter_beacon`), [Web Installer](https://slampton.github.io/esphome-latter-core/), and hardware board-porting catalog. |

---

## Supported Hardware & 3-Minute Setup

Already own a Waveshare 4" ESP32-P4 panel (`ESP32-P4-86-Panel-ETH-2RO` or `WIFI6-Touch-LCD-4B`) from another project? **Desk Assistant** is the quickest board to flash and try out—and the four handheld/wearable boards below run the exact same firmware if you want roaming voice, music, and Area presence:

| Device | Waveshare Hardware | Display | Best For |
| :--- | :--- | :--- | :--- |
| **Desk Assistant** *(recommended first board)* | [ESP32-P4-86-Panel-ETH-2RO / WIFI6-Touch-LCD-4B][ws-p4-desk] | 4.0" IPS, 720×720 | Always-on desk or wall panel with sharp HD typography and wake word on by default |
| **Remote Assistant** | [ESP32-P4-WIFI6-Touch-LCD-3.5][ws-p4-35] | 3.5" IPS, 320×480 | Fast P4 handheld couch remote for TVs, AV receivers, and whole-home control |
| **Mobile Assistant** | [ESP32-S3-Touch-AMOLED-2.16][ws-216] | 2.16" square AMOLED, 480×480 | Roaming handheld with extra space for album art, sliders, and browsing |
| **Pocket Assistant** | [ESP32-S3-Touch-AMOLED-1.75C][ws-175c] | 1.75" round AMOLED, 466×466 | Carrying Area to Area; voice, music, and quick Area controls |
| **Wrist Assist** | [ESP32-S3-Touch-AMOLED-2.06][ws-206] | 2.06" watch AMOLED, 410×502 | Wearable timers, alarms, Assist, and per-person BLE presence |

<sub>Hardware links above are Waveshare affiliate links—completely optional, and buying through them helps cover hardware bring-up costs at no extra cost to you. On the Desk Assistant page, both `ESP32-P4-86-Panel-ETH-2RO` and `ESP32-P4-WIFI6-Touch-LCD-4B` share the same validated mainboard; Waveshare ships Desk Assistant with either `rev1` or `rev3` ESP32-P4 silicon—pick yours upfront in the Web Installer or see the [Flashing guide](docs/flashing.md).</sub>

All five boards share one **universal GUI and C++20 OS**. Each board file declares only pins, buses, and a validated `latter_core:` YAML board schema; layout, typography, touch hit targets, and power policy adapt automatically at compile time (and our 9-geometry host test suite already validates layouts up to 7" `1024×600` and 10.1" `1280×800` panels for future board ports). → [Hardware specs & pin maps](docs/hardware.md)

### Quickstart
1. **Pick a board** from the table above and connect it with a USB-C data cable.
2. **Flash from your browser** using the **[Latter Web Installer](https://slampton.github.io/esphome-latter-core/)** (~2 minutes, including Wi-Fi setup over USB via Improv Serial), or compile locally in ESPHome Device Builder. → [Flashing guide](docs/flashing.md)
3. **Adopt in Home Assistant:** Add the discovered ESPHome device (leave *"Allow the device to perform Home Assistant actions"* **off**), install **[Latter (`ha-latter`)](https://github.com/slampton/ha-latter)** via Home Assistant Marketplace, accept **Discovered: Latter**, and open **Latter** in the sidebar. → [Getting started walkthrough](https://github.com/slampton/ha-latter/blob/main/docs/getting-started.md)

---

## What Runs on the Device

| App | Highlights |
| :--- | :--- |
| **Pinned & Kiosk Mode** | Adaptive `2×3` / `3×3` / `4×3` variable-span custom tile grids (`1×1`–`4×3` tiles, up to 32 custom-titled horizontal swipe pages) designed visually in Latter Studio—pair with **Single-App Mode** for a zero-compile dedicated wall/desk dashboard |
| **Home** | Digital clock, live weather sky, native Day & Night Sky, or up to `1280 px` wallpaper, adaptive `0/1/2`-row **Activity Card** (calls, timers, alarms, stopwatch, music queue, next event), and customizable up-to-24-item app dock |
| **Area Control** | Entity cards and dedicated inspectors scoped to the device's current Area (Scenes, Lights with HSV wheel & 2000–6500 K slider, Blinds & Curtains, Fans, Switches, Climate, Media) |
| **Music** | 4-slot Music Assistant & media deck (**Now Playing**, 8-category **Library** with Recently Played & Play Shuffled, **Track** with queue, album tracks, artist/album bios & direct tap-to-seek synced LRC/plain **Lyrics**, and an anchored **Volume** HUD popover, with **Speakers** grouping & one-tap queue transfer via the Now Playing speaker switcher) |
| **Cameras** | Live MJPEG app (**Grid** 2×2, **Single** uncropped feed + two-way doorbell audio with on-device P4 AEC / S3 Tap-to-Talk, quick replies & unlock, **Carousel**, and optional **Pinned** fixed monitor tab) plus auto-detected doorbell ring popups |
| **Home Hub** | 5-tab whole-home deck: **Alarm**, **Intercom** (two-way Device/Area **Call** + **Broadcast** `Speak` inline STT & Quick Phrases), **Thermostat**, **Entry & Garage**, and **Vacuum**, with separate HA Alarm PIN vs. `v1:` session-key-wrapped Perimeter Security PIN prompts (`4–12` digits) |
| **Remote** | Zero-latency D-pad (with directional hold-to-repeat and `480 ms` hold-press on `OK`/`Home`/`Back`/`Menu`), capability-aware volume slider, power across up to 64 active TVs/streamers/AVRs per device, and on-device **voice-to-text dictation** directly into TV search boxes |
| **Sky & Weather** | Current conditions, 5-day forecast, solar arc, and real-albedo 3D lunar phase over animated clouds, fog, rain, snow, plasma-bolt storms, tumbling leaves, and night meteors |
| **Time & Clock** | 4-tab **Time** app (local clock + up to 4 custom-city World Clocks, up to 6 local + Assist Timers, 0–6 recurring 2-way NVS Alarms, Stopwatch) plus 8 zero-chrome **Clock** faces (Minimal Digital, Split-Flap, Hybrid Ring, Chronograph, Poster Stack, Nixie Tube, Word Clock, Live Weather) |
| **Calendar & Tools** | Dedicated 4-tab **Calendar** (`Overview`, `Day`, `Week`, `Month` + `+ Add Event` composer & `zone.*` location picker), plus **Tools** (Calculator, Dice, Coin Flip, Flashlight, Bubble Level on IMU boards, Analog Chronograph on round displays) |
| **Voice** | On-device [microWakeWord](https://github.com/kahrendt/microWakeWord) (*Okay Nabu*, *Hey Jarvis*, *Hey Mycroft*, with Voice PE-calibrated Next-generation voice presets & custom per-model cutoffs) into Home Assistant Assist with **9 reactive visual overlays** (up to 25 FPS with hardware 2D PPA on ESP32-P4) |
| **Games** | Optional hardware-matched mini-games: 3 IMU motion games (pure-tilt Marbles, Archery, Bricks) on IMU displays, and 3 touch-native games (Blocks, Drop Four with 1P AI & 2P, and touch-slider Bricks) on non-IMU displays |

→ [Using your device](docs/using-your-device.md)

---

## Under the Hood

```mermaid
flowchart LR
    DEV["ESP32-P4 / S3 Display<br/>(esphome-latter-core)"] -- "esphome.latter_rpc<br/>(bound RPC methods)" --> HA["Latter Integration<br/>(ha-latter)"]
    HA -- "latter_push_v1 & latter_set_slots<br/>(17 domains + signed Zero-WAN LAN media)" --> DEV
    BLE["ESPHome BLE Proxies"] -- "RSSI" --> HA
    HA <--> STUDIO["Latter Studio<br/>(live admin panel)"]
    HA <--> ECOSYS["HA Areas · Assist · Music Assistant"]
```

If you're evaluating the firmware or porting another ESP32-S3/P4 board, these are the core engineering choices—and [why Latter uses a custom C++20 UI instead of LVGL](docs/architecture.md#why-custom-c20-ui-instead-of-lvgl):

- **1-Pass 2-Band `DirtyYBands` Compositor & Co-Located `FrameHitTable`.** Localized updates (clock ticks, timers, sliders, dock focus) align dirty rows `[y0, y1]` to up to two full-width even-to-odd `DirtyYBands` (flushing two rects on MIPI-DSI and a contiguous span on SPI/QSPI), preserving zero-copy DMA and ESP32-P4 `PPA` acceleration while cutting bus traffic 5–12×. Interactive controls draw in row-major RGB565 with Bayer-dithered adaptive frosted glass (`glass_style`: `auto` | `clear` | `dark`), register their exact rendered bounds into `FrameHitTable` (`kMaxRegions = 192` with `(slot_idx, WidgetPart)` sub-targeting and `>= 7.0 mm` primary targets) as they draw, and render from a curated 305-icon Core Material Design Icons pack plus a 64-slot PSRAM dynamic LRU cache fed by `icon_pack` (LZSS Bezier bytecode with `4×` AA across the full 7,447-icon catalog). → [`ui_compositor.h`](include/ui_compositor.h), [`ui_gfx.h`](include/ui_gfx.h), [`ui_hit_table.h`](include/ui_hit_table.h), [`ui_mdi.h`](include/ui_mdi.h)
- **Procedural `WeatherSkyEngine` & Zero-Trig Hot Path.** Static atmospheric gradients, star domes, and a 256×256 spherical-terminator lunar albedo LUT bake once into a PSRAM `SkyBaseCache`, while live sub-pixel SWAR cloud blitting and stateless rain, snow, and plasma-corona lightning composite on top in Q8 fixed-point using a 60-entry trig LUT and flash bezel SDFs, keeping `sinf` and `sqrtf` out of per-pixel loops (animating continuously on USB, or for 35 s after wake on battery before fading to 0 FPS). → [`page_weather.cpp`](components/latter_ui/page_weather.cpp), [`ui_types.h`](include/ui_types.h)
- **Zero-Privilege Bound RPC & Sleep-Safe NVS Sync.** Outbound actions emit atomic `<boot_id>:<seq>|<json>` envelopes over native `esphome.latter_rpc` events (with `v1:` HMAC-SHA256 session-key wrapping on `4–12` digit PINs and automatic Home Assistant Recorder exclusion), while inbound state arrives across 17 domains via `latter_push_v1` and `latter_set_slots` without `allow_service_calls` or `device_slug` substitutions. Storing device preferences in one NVS struct (`PersistedDevicePrefs` + cold-boot `HibernateSnapshot`) saves ESP32-S3 internal SRAM and reconciles offline edits on `device_hello`. → [`latter_rpc.h`](include/latter_rpc.h), [`device_runtime_state.h`](include/state/device_runtime_state.h), [`protocol/latter_v1.json`](protocol/latter_v1.json)
- **Full-Duplex 48 kHz Audio, Two-Way Intercom & Synchronous Voice Preemption.** Every board runs DAC and ADC together on one shared-clock 48 kHz I2S bus (resampling mic input to 16 kHz for wake word, Assist, and live intercom), eliminating I2S teardown clicks and bus handoffs. `AudioPathArbitrator` and `AudioSessionController` pause media and drain mixer buffers synchronously on voice turns, run unified 16 kHz mono PCM16 WebSocket two-way audio for Device/Area intercom and live doorbells (with on-device `esp-sr` full-duplex AEC+NS on ESP32-P4 and Tap-to-Talk + `-24 dB` auto-ducking on ESP32-S3), mute wake-word listening over local playback, and never resume music over a ringing alarm or timer. → [`audio_router.h`](include/audio_router.h), [`audio_session.cpp`](components/latter_core/audio_session.cpp), [`intercom_audio.cpp`](components/latter_core/intercom_audio.cpp), [`audio_pipeline.yaml`](modules/audio_pipeline.yaml)
- **S3 Light Sleep, `< 1 ms` Raw-HCI Beacon & IRAM-Safe P4 DSI.** ESP32-S3 battery boards use FreeRTOS tickless light sleep (bench-verified at `82–87%` standby light-sleep duty, `~5–8 mA` quiet with BLE paused, `~24–35 mA` with BLE modem-sleep active, `0%` packet loss), while `latter_beacon` speaks raw HCI over VHCI or `esp_hosted` with zero Bluedroid/NimBLE RAM overhead and `< 1 ms` warm transitions. ESP32-P4 panels keep fixed `CPLL` + `200 MHz` PSRAM and pair ESPHome `2026.11.0+` native IRAM MIPI-DSI callbacks with IRAM GDMA ISRs so the 720×720 panel stays tear-free during OTA flash erases. → [`pm_light_sleep.cpp`](components/latter_core/pm_light_sleep.cpp), [`latter_beacon.cpp`](components/latter_beacon/latter_beacon.cpp), [`power_battery.cpp`](components/latter_core/power_battery.cpp), [`waveshare_p4_86_panel.yaml`](boards/waveshare_p4_86_panel.yaml)
- **Adaptive Frame Cadence & `[PROF:*]` Telemetry Profiler.** `FrameCadenceController` coalesces same-loop redraws into 18 ms frames on P4 and 26 ms on S3, stepping ambient screensavers at `16.7 FPS` (`12.5 FPS` during audio) and P4 voice visualizations at `25 FPS`. Studio's **Developer & telemetry** toggle enables live `[PROF:*]` telemetry profiler logs over `device_telemetry` RPC alongside `RTC_NOINIT` `PmCrumb` crash breadcrumbs. → [`ui_compositor.h`](include/ui_compositor.h), [`latter_prof.h`](include/latter_prof.h)

---

## Porting & Platform Structure

These five boards are meant to be a starting point, not a ceiling. Latter Core is organized around three zero-cycle compiled C++20 PlatformIO components (`latter_core`, `latter_ui`, `latter_beacon`) with coarse component/header boundaries, so you can port other ESP32-S3 or ESP32-P4 touch-display + audio boards without forking the OS:

```text
components/  Compiled C++20 components: latter_core (LatterRuntime, pluggable HAL, state, RPC, audio/power), latter_ui (LatterUiBridge & compiled C++20 UI), latter_beacon (internal raw-HCI BLE)
boards/      Single-source board facts ledger (boards/facts/*.json) synced into boards/*.yaml typed latter_core: blocks
modules/     Slim declarative OS YAML: system_core, gui, battery_service, audio/voice/display pipelines, hal/*, and latter_display_firmware
devices/     Turnkey product configs combining one board HAL with latter_display_firmware.yaml
```

| Guide | When to read it |
| :--- | :--- |
| **[Architecture](docs/architecture.md)** | How the 3 C++20 components, zero-cycle coarse boundaries, YAML modules, custom UI rationale, and S3/P4 power policies fit together |
| **[Device protocol](docs/device-protocol.md)** & **[Schema](protocol/latter_v1.json)** | How `ha-latter` discovers, pushes 17 domains to, and receives bound RPC methods from a device |
| **[Device UI design guide](docs/device-ui-design.md)** | Design tokens, adaptive 3-way `glass_style`, layout math, `FrameHitTable`, and rendering budgets |
| **[Porting hardware](docs/porting-hardware.md)** | Bringing up a new ESP32-S3 or ESP32-P4 board with `latter_core:`, `boards/facts/*.json`, `tools/new_board.py`, and `tools/check_boards.py --check-docs` |

---

## Project Status

Version **0.9.0 (Pre-1.0 Public Beta)** — feature-complete and bench-validated by the maintainer across all five boards above, now open for community testing, bug reports, and board-porting feedback on the road to `1.0.0`.

| Area | Status |
| :--- | :--- |
| Five flagship devices, universal GUI, Visual Tile-Grid & Kiosk Mode, 17-domain live sync, full-duplex audio, voice, and power | **Tested on hardware (Pre-1.0 Beta)** |
| Two-way doorbell & Device/Area intercom audio | **Tested on hardware (Pre-1.0 Beta):** unified 16 kHz mono PCM16 WebSocket audio with on-device `esp-sr` full-duplex AEC+NS on ESP32-P4, Tap-to-Talk + auto-ducking on ESP32-S3, FFmpeg noise-reduced camera downlink, and `go2rtc` / `media_player` talkback |

- Every push to `dev` passes static architecture checks, 9-geometry ASan/UBSan C++20 host tests (5 flagships + `360×360` round, `800×480`, `1024×600`, and `1280×800`), and full 6-variant ESPHome firmware compilation before CI fast-forwards `main`, alongside a weekly `esphome:dev` canary (see [`CONTRIBUTING.md`](CONTRIBUTING.md)).
- Feedback, bugs, and board-porting ideas: [GitHub Issues](https://github.com/slampton/esphome-latter-core/issues).

## Documentation

| | |
| :--- | :--- |
| **Use** | [Hardware](docs/hardware.md) · [Flashing](docs/flashing.md) · [Using your device](docs/using-your-device.md) |
| **Build** | [Architecture](docs/architecture.md) · [Device protocol](docs/device-protocol.md) · [Protocol schema](protocol/latter_v1.json) · [Device UI design](docs/device-ui-design.md) · [Porting hardware](docs/porting-hardware.md) |

## Credits & Support

Built on [ESPHome](https://esphome.io), [microWakeWord](https://github.com/kahrendt/microWakeWord), [Music Assistant](https://music-assistant.io) & Sendspin, [Pictogrammers Material Design Icons](https://pictogrammers.com/library/mdi/), and [ESP Web Tools](https://esphome.github.io/esp-web-tools/).

Latter is free and open source ([Apache License 2.0](LICENSE)), maintained by Sean Lampton (AI coding assistants are used for drafting code and docs; design direction, hardware bring-up, and bench testing are done by hand). Hardware bring-up costs real money—if Latter is useful to you:
- [GitHub Sponsors](https://github.com/sponsors/slampton) · [Buy Me a Coffee](https://www.buymeacoffee.com/slampton)

[ws-p4-desk]: https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-4b.htm?&aff_id=140049
[ws-p4-35]: https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-3.5.htm?&aff_id=140049
[ws-216]: https://www.waveshare.com/esp32-s3-touch-amoled-2.16.htm?&aff_id=140049
[ws-175c]: https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm?&aff_id=140049
[ws-206]: https://www.waveshare.com/esp32-s3-touch-amoled-2.06.htm?&aff_id=140049
