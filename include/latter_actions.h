#pragma once

// ==============================================================================
// Latter Core: Typed Outbound Protocol v1 RPC Action Helpers (latter_actions.h)
// ==============================================================================
// Provides typed C++ functions around latter_rpc::emit(...) for all 20 outbound
// RPC methods declared in protocol/latter_v1.json so C++ touch/UI handlers
// emit RPC calls directly without trampoline layers or scratch globals.
// ==============================================================================

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "latter_rpc.h"
#include "state/device_runtime_state.h"

namespace latter_core {

struct TimerAlarmSyncTracker {
  bool inited = false;
  bool pending_sync = false;
  bool running = false;
  bool paused = false;
  bool ringing = false;
  int last_emitted_rem = 0;
  bool sw_running = false;
  bool sw_paused = false;
  int last_emitted_sw_sec = 0;
  uint32_t last_emitted_ms = 0;
};

TimerAlarmSyncTracker &timer_alarm_sync_tracker();

struct DeviceCommandEffects {
  bool stop_sound = false;
  bool sync_brightness = false;
  bool apply_power = false;
  bool mark_dirty_full = false;
};

// 1. device_hello / device_telemetry / display_state
uint32_t emit_device_hello();
void emit_device_telemetry(std::string_view link_json,
                           int int_ram_free_kb,
                           int int_ram_min_kb,
                           int int_ram_largest_kb,
                           int psram_min_kb,
                           bool ble_active,
                           bool profiler_on);
void emit_display_state(int power_state,
                        int brightness_pct,
                        bool remote_active = false);

// 2. music_browse & lyrics_fetch
int emit_music_browse(std::string_view mode,
                      int page,
                      std::string_view search = "",
                      std::string_view speaker = "",
                      std::string_view last_speaker = "",
                      std::string_view album_sort = "name",
                      std::string_view artist_album_sort = "year",
                      std::string_view podcast_sort = "newest",
                      int page_size = LATTER_SLOT_COUNT,
                      uint32_t now_ms = 0);
int emit_music_lyrics_fetch(std::string_view track_key = "",
                            std::string_view speaker = "",
                            uint32_t now_ms = 0);

// 3. set_active_speaker
void emit_set_active_speaker(std::string_view entity_id,
                             bool transfer_queue = false);

// 4. media_command (transport, seek, MA enqueue/radio, queue actions, toggles & grouping)
void emit_media_command(std::string_view command);
void emit_media_seek(int seek_seconds);
void emit_media_play_item(std::string_view entity_id,
                          std::string_view media_id,
                          std::string_view media_type,
                          std::string_view enqueue = "play",
                          bool radio_mode = false);
void emit_media_queue_play(std::string_view queue_item_id,
                           std::string_view entity_id = "");
void emit_media_queue_move(std::string_view queue_item_id,
                           std::string_view pos_shift,
                           std::string_view entity_id = "");
void emit_media_queue_move(std::string_view queue_item_id,
                           int pos_shift,
                           std::string_view entity_id = "");
void emit_media_queue_delete(std::string_view queue_item_id,
                             std::string_view entity_id = "");
void emit_media_mute_toggle(std::string_view entity_id = "");
void emit_media_shuffle_toggle(std::string_view entity_id = "");
void emit_media_repeat_cycle(std::string_view entity_id = "");
void emit_media_favorite_toggle(std::string_view media_id = "",
                                std::string_view entity_id = "");
void emit_speaker_join(std::string_view active_speaker_entity,
                       std::string_view group_member_entity);
void emit_speaker_unjoin(std::string_view target_speaker_entity);

// 5. media_volume
void emit_media_volume(std::string_view entity_id,
                       std::string_view action,
                       int volume_pct = -1);

// 6. area_browse (entities & areas list)
int emit_area_browse_entities(std::string_view area_id,
                              std::string_view domain_filter,
                              int page = 1,
                              int page_size = static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage));
int emit_area_browse_list(std::string_view area_id,
                          int page = 1,
                          int page_size = LATTER_SLOT_COUNT);
int emit_area_browse_entity(std::string_view entity_id);

// 7. area_action (entity control + alarm panel service)
void emit_area_action(std::string_view entity_id,
                      std::string_view action,
                      int level = 0,
                      std::string_view area_id = "",
                      std::string_view code = "");
void emit_alarm_action(std::string_view action,
                       std::string_view code = "",
                       std::string_view entity_id = "");

// 8. set_active_area
void emit_set_active_area(std::string_view area_id);

// 9. remote_action
void emit_remote_action(int slot_1based,
                        std::string_view action,
                        std::string_view command = "",
                        float hold_secs = 0.0f,
                        int volume_level = -1,
                        std::string_view text = "");

// 10-11. calendar_fetch / calendar_create_event / calendar_delete_event
int emit_calendar_fetch_window(std::string_view start_date,
                               std::string_view end_date,
                               int days = 30);
void emit_calendar_create_event(std::string_view calendar_entity,
                                std::string_view summary,
                                bool all_day,
                                std::string_view start_val,
                                std::string_view end_val,
                                std::string_view location = "",
                                std::string_view rrule = "");
void emit_calendar_delete_event(std::string_view calendar_entity,
                                std::string_view uid,
                                std::string_view recurrence_id = "");

// 12-13. intercom_broadcast & intercom_call
void emit_intercom_broadcast(std::string_view message);
void emit_intercom_call(std::string_view action,
                        std::string_view call_id = "",
                        std::string_view target_id = "",
                        std::string_view camera_entity = "",
                        int camera_index = -1,
                        std::string_view message = "",
                        std::string_view noise_reduction = "strong",
                        bool aec_available = false);

// 14. save_custom_color
bool record_local_custom_color_save(uint32_t rgb24,
                                    uint32_t now_ms,
                                    uint32_t &out_effects);

// 15. shortcut_action & verify_settings_pin
void emit_shortcut_action(std::string_view entity_id,
                          std::string_view action,
                          std::string_view code = "");
bool emit_verify_settings_pin(std::string_view code);

// 16. set_device_prefs
bool record_local_pref_edit(PrefKey key, std::string_view val,
                            uint32_t now_ms, uint32_t &out_effects);
void sync_local_pref_key_edit(PrefKey key);

// 17. timer_alarm_state & timer_action
bool check_and_emit_timer_alarm_state(uint32_t now_ms,
                                      bool force_if_active = false,
                                      bool force_emit = false);
void emit_timer_action(std::string_view action,
                       int slot,
                       std::string_view timer_id,
                       int duration_sec,
                       int delta_sec,
                       std::string_view name);

DeviceCommandEffects handle_device_cmd_dismiss_ringing(uint32_t now_ms);
DeviceCommandEffects handle_device_cmd_cancel_timer(uint32_t now_ms);
DeviceCommandEffects handle_device_cmd_reset_stopwatch(uint32_t now_ms);

}  // namespace latter_core
