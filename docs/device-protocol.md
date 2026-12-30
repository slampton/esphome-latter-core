# Device Protocol & Backend Interaction

This guide explains how an ESPHome Device running **Latter Core** and the **[Latter (`ha-latter`)](https://github.com/slampton/ha-latter)** Home Assistant integration discover, authenticate, and synchronize state at runtime.

> **Canonical Wire Schema:** Exact field indices (`LATTER_CORE_REV` in `include/hal_manifest.h`, `STUDIO_REV` in `ha-latter/custom_components/latter/const.py`), enum constants, `constexpr` `PrefContractSpec` bounds, action variables, and outbound RPC methods are auto-generated from [`protocol/latter_v1.json`](../protocol/latter_v1.json) into [`include/latter_protocol.h`](../include/latter_protocol.h) (while `ha-latter/custom_components/latter/studio_contract.json` owns HA services, Studio WS commands, world-clock catalogs, and UI preference metadata). This page explains how the pieces work together at runtime.

The contract has four moving parts:
1. **Discovery & Bound Identity.** How `ha-latter` identifies and binds to an ESPHome Device by `esphome_device_id` and MAC address.
2. **Handshake, Hardware Manifest & Offline Preference Sync.** What `device_hello` reports on connect and how offline NVS edits reconcile.
3. **Inbound (`HA -> Device`).** Nine bound Native API actions (`latter_ping`, `latter_push_v1`, `latter_set_beacon_uuid`, `latter_factory_reset`, `latter_device_command`, `latter_set_slots`, `latter_set_music_lyrics`, `latter_set_calendar_view`, `latter_show_notification`).
4. **Outbound (`Device -> HA`).** Private bound-device RPC methods emitted as atomic `<8hex_boot_id>:<seq>|<json>` frames over native **`esphome.latter_rpc`** ESPHome Native API events (`HomeassistantActionRequest` `is_event = true`) and routed strictly through `LatterRpcDispatcher` (kept separate from the 7 public `latter.*` Home Assistant automation actions).

Reference implementations: [`modules/latter_display_firmware.yaml`](../modules/latter_display_firmware.yaml) for the shared display firmware umbrella and [`modules/system_core.yaml`](../modules/system_core.yaml) for the unified API/RPC/boot foundation. **Devices never require ESPHome's *"Allow the device to perform Home Assistant actions"* permission.**

---

## 1. Discovery & Strict Bound Identity

An ESPHome device qualifies as a Latter Device if it has at least one ESPHome entity **and** meets **any** of these checks:
- It registers the `latter_push_v1` Native API action (`esphome.<node>_latter_push_v1`).
- Its model or firmware version string contains `latter`.
- It exposes an `update` entity whose ID ends in `_project_firmware`.

When you accept **Discovered: Latter**, `ha-latter` creates a Device subentry storing `esphome_device_id` and hardware MAC (`via_device_id`). Every inbound `esphome.<node>_latter_*` call and outbound `esphome.latter_rpc` event resolves strictly from that bound ESPHome device—never from entity slugs or substring matches. You can run multiple identical boards and rename them freely in Home Assistant without editing YAML.

**Discovery & core API (`modules/system_core.yaml`):** declares `latter_ping` (`id: latter_ping_action`), `latter_push_v1`, `latter_device_command`, `send_device_hello`, and native `esphome.latter_rpc` event emission via `latter_core` (zero extra HA entities, automatically added to `Recorder.exclude_event_types`). After Home Assistant starts, `ha-latter` calls `latter_ping` on every bound Device so a `device_hello` emitted during startup is never missed, while `LatterRpcReceiver` tracks dual-source ESPHome availability (`esphome_entry.runtime_data.available` + `async_subscribe_device_updated`) and performs same-`boot_id` delta reconnect sync (skipping unchanged domains). On battery boards with `display_power_state == 2` (screen off), non-wake pushes are deferred until display wake (`power_state == 0`), while `device_prefs`, `intercom_call` (incoming call wake), and critical notifications push immediately.

---

## 2. Handshake, Hardware Manifest, Telemetry & Two-Way Preference Sync

Each Device describes its hardware at compile time from `LATTER_*` flags via [`include/hal_manifest.h`](../include/hal_manifest.h) and reports live operational health over `esphome.latter_rpc`:

| RPC Method | Builder / Source | Purpose |
| :--- | :--- | :--- |
| **`device_hello`** (emitted on API connect and `latter_ping`) | `latter_core::build_hardware_manifest_json()` | Hardware Manifest v1 JSON (`v: 1`), plus `prefs_seq` and `dirty_prefs` for offline NVS preference reconciliation |
| **`device_telemetry`** (on connect, `request_telemetry`, profiler toggle, every `15 min` awake/docked or `60 s` while profiler is ON; paused in battery screen-off quiet) | `system_core.yaml` / `hal_link_report.h` | Reports `link_json`, `int_ram_free_kb`, `int_ram_min_kb`, `int_ram_largest_kb`, `psram_min_kb`, `ble_active`, and `profiler_on` into Studio **Developer & telemetry** and `diagnostics.py` without cluttering stock ESPHome device pages |
| **`display_state`** (on physical power/brightness/saver transitions) | `latter_core::emit_display_state()` | Synchronizes physical panel power, perceptual brightness (`1..100%`), and screensaver state two-way with `light.<slug>_screen` and `switch.<slug>_screensaver` |

| Manifest Keys | How `ha-latter` Uses Them |
| :--- | :--- |
| `w`, `h`, `shape`, `ips` | Server-side baseline-JPEG crop dimensions (`<= 1280×1280` wallpapers, `<= 480×480` art) and circular masking (`circle` vs. `square`) |
| `imu`, `battery`, `has_rtc`, `video`, `hw_jpeg` | Gates Studio controls and HA entities on varying board hardware (motion wake & IMU games gate on `imu`; battery policy & Home battery readout gate on `battery`; live doorbell video popup gates on `hw_jpeg`) |
| `stationary`, `wearable` | Classifies roaming hardware (`stationary == 0` or `wearable == 1`), enabling *Voice Follows Me* Area tracking |
| `slot_count`, `card_slot_count` | Sizes paginated browse lists and Area entity card pages to the panel geometry |
| `audio` (`out_rate`, `out_ch`, `out_bits`, `in_rate`, `aec`) | Reports I2S bus format and on-device full-duplex AEC (`espressif/esp-sr`) capability for intercom and doorbell calls |
| `beacon` (`uuid`, `major`, `minor`, or `null` without `latter_beacon`), `board`, `chip`, `psram_mb` | Pairs BLE iBeacon advertisements (`minor` + MAC + provisioned 128-bit System UUID) and populates Studio diagnostics |
| `proto_rev`, `proto_caps`, `core_rev`, `fw`, `boot_id`, `reset`, `crash`, `rollback` | Checks `proto_rev` against `MIN_PROTOCOL_REV` / `SUPPORTED_PROTOCOL_REV` (decoupled from firmware `LATTER_CORE_REV`, raising auto-clearing `outdated_firmware` / `integration_update_recommended` Repairs and Studio warnings) and raises Repairs on panics, brownouts, or OTA rollbacks |

**Sleep-Safe Two-Way `device_prefs` Reconciliation:**
- Studio and sleep-safe Home Assistant `EntityCategory.CONFIG` entities (`select.<slug>_device_group`, `select.<slug>_wake_word_mode`, `select.<slug>_glass_style`, `switch.<slug>_bedtime_mode`, `switch.<slug>_do_not_disturb`, `number.<slug>_alert_volume`, plus the 8 Tier A and 10 opt-in Tier B config entities) write preferences immediately to the Device's subentry—even while a battery Device is hibernating—incrementing `prefs_seq` and pushing the `device_prefs` domain when connected.
- On-device **Settings** and **Quick Actions** edits save to `PersistedDevicePrefs` (`kPersistedPrefsVersion = 1U`, CRC-32-checked versioned TLV NVS blob in `include/state/state_prefs.h`; cold-boot `HibernateSnapshot` `kHibernateSnapshotVersion = 2U` in `include/state/state_nvs_snapshot.h`; Mini-Games high scores live separately in their own `"latter_games"` CRC-32 TLV NVS blob when `LATTER_HAS_GAMES=1`) and emit `set_device_prefs` (`base_seq`, `changes`). If the Device was offline when edited, `device_hello` sends `prefs_seq` + `dirty_prefs` on reconnect so `ha-latter` merges offline edits with per-key last-writer-wins reconciliation before pushing the converged `device_prefs` frame.

---

## 3. Inbound (`HA -> Device` Native API Actions)

All 9 ESPHome Native API actions use the `latter_` prefix (full variable schemas in [`protocol/latter_v1.json`](../protocol/latter_v1.json)):

- **`latter_push_v1` (`domain`, `payload`)**: Pushes any of the **17 Protocol v1 domains** (`area_telemetry`, `device_media_urls`, `device_runtime_config`, `home_hub_catalog`, `home_hub_live`, `cameras_catalog`, `intercom_call`, `intercom_peers`, `active_media`, `remote_catalog`, `remote_live`, `weather_forecast`, `calendar_agenda`, `device_prefs`, `device_prefs_patch`, `shortcuts`, and `icon_pack`; `protocol_rev: 2`). Every domain payload is **100% Compact RFC 8259 JSON** (`{"v":1,"e":<epoch>,"r":<rev>,"d":{...}}`) serialized without spaces, parsed on-device by zero-alloc `latter_core::JsonCursor` (no `cJSON`, no custom `\x1f`/`\x1e`/`|` delimiter escaping), UTF-8 byte-safe, and reduced by `latter_core::proto_domain_reducer()`. When a Device advertises `kProtoCapIconCache` in `proto_caps`, `ha-latter` automatically pushes any non-core MDI icon bytecode from `data/mdi_catalog.bin` over `icon_pack` (base64 Bezier bytecode) into the Device's 64-slot 24 KB PSRAM dynamic LRU cache ahead of domain and browse-slot payloads; `kProtoCapGames` advertises optional compiled-in Mini-Games (`LATTER_HAS_GAMES`), and `kProtoCapTwoWayAudio` advertises the native `16 kHz` binary WebSocket intercom/doorbell audio engine.
- **`latter_set_slots` (`is_area_slots`, `req_id`, `push_seq`, `area_id`, `mode`, `page`, `total_pages`, `slots`)**, **`latter_set_music_lyrics`**, and **`latter_set_calendar_view`**: Push paginated media/Area browse slots (JSON array), chunked LRC/plain Music Assistant lyrics (`[[t_ms, "text"], ...]`), and chunked windowed calendar events (JSON array). Out-of-order responses with stale `req_id` or `push_seq` are discarded.
- **`latter_show_notification` (`title`, `message`, `priority`, `duration`, `chime`, `camera_url`, `camera_entity`, `alert_id`)**: Deduplicates by `alert_id`, respects `bedtime_active`, `do_not_disturb`, `dnd_allow_critical`, and `notify_wake_policy` (rendering silent visual doorbell popups with `chime = false` under DND), and loads the signed LAN camera snapshot or live MJPEG stream.
- **`latter_device_command` (`command`)**: Executes typed lifecycle, display, telemetry, showcase, and security commands (`restart`, `find_my`, `wake_screen`, `screen_off`, `set_screen_bri:<1..100>`, `bri_raw:<0..1000|off>`, `activate_screensaver`, `deactivate_screensaver`, `set_profiler_on` [emits compact boot/link/heap/power forensic burst and auto-disables after `24 h`], `set_profiler_off`, `request_telemetry`, `settings_unlock:<ok|denied|locked|no_pin>`, `nav:<route>`, `nav_silent:<route>`, `showcase:<on[:sec]|off|...>`, `trigger_va`, `dismiss_ringing`, `cancel_timer`, `reset_stopwatch`).
- **`latter_set_beacon_uuid` (`uuid`)**, **`latter_factory_reset`**, and **`latter_ping`**: Provision the System's 128-bit BLE UUID into `latter_beacon` NVS, wipe NVS preferences and reboot, or trigger `device_hello`.

---

## 4. Outbound (`Device -> HA` Private RPC Dispatcher & PIN Wrapping)

Instead of calling `homeassistant.action` or exposing internal device methods on `hass.services`, firmware emits atomic RPC envelopes over native **`esphome.latter_rpc`** events using helpers in [`include/latter_actions.h`](../include/latter_actions.h):

```cpp
// Issues a monotonic req_id, uses LATTER_SLOT_COUNT, and emits an atomic esphome.latter_rpc event
const int req_id = latter_core::emit_music_browse("favorites", 1);
```

`latter_rpc::emit` ([`include/latter_rpc.h`](../include/latter_rpc.h)) formats compact `<8hex_boot_id>:<seq>|<json>` frames (up to `kMaxRpcPayloadBytes = 16384` bytes, zero chunking or inter-frame pacing) and dispatches them over ESPHome's Native API `HomeassistantActionRequest` (`is_event = true`, `service = "esphome.latter_rpc"`, `data = [{"p", frame}]`). On the Home Assistant side, a singleton `O(1)` event router in `services/rpc_receiver.py` automatically registers `"esphome.latter_rpc"` in `Recorder.exclude_event_types`, validates event keys (`{"device_id", "p"}`), deduplicates `(boot_id, seq)` via `RpcDeduplicator`, caches unbound `device_hello` manifests (bounded 32-entry LRU), binds `caller_subentry_id`, and dispatches privately to **`LatterRpcDispatcher`** (`services/rpc_dispatcher.py`) across all outbound RPC methods (including `intercom_call` for two-way Device/Area/Doorbell call control, `timer_action` for two-way Home Assistant `timer_list` synchronization, and `verify_settings_pin` for PIN-gated on-device Settings; [`protocol/latter_v1.json`](../protocol/latter_v1.json)), while `hass.services` exposes only the **7 public user automation actions** (`latter.notify`, `latter.intercom_broadcast`, `latter.set_active_area`, `latter.set_active_speaker`, `latter.reset_device`, `latter.navigate`, `latter.dump_ble_diagnostics`).

**Authenticated HKDF-SHA256 PIN Wrapping (`4–12` Digits) & Persistent Brute-Force Lockout:**
- Both firmware and Home Assistant independently derive the per-boot 256-bit PIN session key `(key_id, key_bytes)` in RAM using RFC 5869 HKDF-SHA256 over the bound ESPHome Noise PSK (`salt = "latter:pin-session:v1|" + boot_id`) — key material is never sent over `call_service` or logged in `Recorder`. Before emitting `area_action`, `shortcut_action`, or `verify_settings_pin`, firmware wraps any `4–12` digit PIN as `"v1:<key_id>:<nonce_hex8>:<ct_hex>:<mac_hex32>"` bound to `entity_id` + `action` (`"system.settings"` + `"unlock"` for Settings access), rejects `|` delimiter injection, and scrubs all RAM/ring buffers via `latter_rpc::secure_zero_string` so plaintext PINs never touch `esphome.latter_rpc` or Home Assistant's state history.
- `home_hub_catalog.alarms_meta` gates numeric keypad bits (`0x01`/`0x02`) strictly on `code_format == "number"` and passes Home Assistant alarm panel codes straight through after unwrapping (tracking native alarm rejections against lockout and never blocking `arm_*` under `security_pin_policy: block`), while opening locks, opening garage covers, and disarming code-less alarms enforce the Device's **Perimeter Security Policy** (`auto`, `allow`, `require_pin`, or `block`) with PBKDF2-HMAC-SHA256 verification and persisted per-Device isolated brute-force lockout (`5` failed attempts -> `60 s` exponential backoff up to `900 s`, persisted across HA restarts in `.storage/latter.runtime.<subentry_id>`).
