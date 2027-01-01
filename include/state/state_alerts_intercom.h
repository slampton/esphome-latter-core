#pragma once

// ==============================================================================
// Latter Core: Notification Banner, Intercom, Camera Records & Stream URLs
// (include/state/state_alerts_intercom.h)
// ==============================================================================

#include "latter_json.h"
#include "state/state_common.h"
#include "state/state_prefs.h"
#include "state/state_areas.h"

#if defined(ESP_PLATFORM) && !defined(LATTER_HOST_TEST) && __has_include(<esp_heap_caps.h>)
#include <esp_heap_caps.h>
#endif

namespace latter_core {

enum class AlertChimeId : uint8_t {
  None = 0,
  Notify = 1,
  NotifyUrgent = 2,
  Doorbell = 3,
  Intercom = 4,
};

// Guard against stray / PA-EMI touches or button glitches swallowing an incoming alert
// within the first 750 ms after arrival (explicit Answer / View taps remain immediate).
inline constexpr uint32_t kAlertDismissGraceMs = 750U;
// Upper bound for deferring doorbell snapshot HTTP fetch while cold speaker audio starts.
inline constexpr uint32_t kAlertSnapFetchColdAudioDeferMaxMs = 420U;

inline constexpr bool alert_dismiss_grace_active(uint32_t now_ms, uint32_t start_ms) noexcept {
  if (start_ms == 0U) return false;
  const uint32_t diff = static_cast<uint32_t>(now_ms - start_ms);
  return (diff >= 0x80000000U) || (diff < kAlertDismissGraceMs);
}

inline constexpr bool alert_snapshot_fetch_should_defer(bool audio_hw_busy, bool chime_wait_start,
                                                        uint32_t now_ms,
                                                        uint32_t alert_start_ms) noexcept {
  if (!audio_hw_busy && !chime_wait_start) return false;
  if (alert_start_ms == 0U) return false;
  const uint32_t diff = static_cast<uint32_t>(now_ms - alert_start_ms);
  return (diff >= 0x80000000U) || (diff < kAlertSnapFetchColdAudioDeferMaxMs);
}

inline constexpr AlertChimeId resolve_alert_chime(bool is_doorbell, std::string_view priority) noexcept {
  if (is_doorbell) return AlertChimeId::Doorbell;
  if (priority == "critical" || priority == "warning") return AlertChimeId::NotifyUrgent;
  return AlertChimeId::Notify;
}

inline constexpr int kMaxAlertQueue = kLimitAlertQueueMax;

struct AlertQueueEntry {
  int alert_id = -1;
  std::string title = "";
  std::string message = "";
  std::string priority = "normal";
  AlertPriority priority_level = AlertPriority::Normal;
  uint32_t duration_ms = 10000U;
  bool chime = true;
  PsramString camera_url = "";
  std::string camera_entity = "";

  bool is_critical() const noexcept {
    return priority_level == AlertPriority::Critical || priority == "critical";
  }
};

struct AlertBannerState {
  bool active = false;
  bool chime_active = false;
  int active_alert_id = -1;
  std::string title = "";
  std::string message = "";
  std::string priority = "normal";
  AlertPriority priority_level = AlertPriority::Normal;
  PsramString camera_url = "";
  std::string camera_entity = "";
  PsramString loaded_camera_url = "";
  uint32_t start_ms = 0;
  uint32_t duration_ms = 10000U;
  int last_seen_alert_id = -1;
  std::vector<AlertQueueEntry> queue{};

  bool is_critical() const noexcept {
    return priority_level == AlertPriority::Critical || priority == "critical";
  }
  int queued_count() const noexcept { return static_cast<int>(queue.size()); }
  int total_count() const noexcept { return (active ? 1 : 0) + queued_count(); }

  void activate_entry(const AlertQueueEntry &entry, uint32_t now_ms) {
    active = true;
    active_alert_id = entry.alert_id;
    title = entry.title;
    message = entry.message;
    priority = entry.priority;
    priority_level = entry.priority_level;
    duration_ms = entry.duration_ms;
    chime_active = entry.chime;
    if (camera_url != entry.camera_url) {
      loaded_camera_url.clear();
    }
    camera_url = entry.camera_url;
    camera_entity = entry.camera_entity;
    start_ms = now_ms;
    if (entry.alert_id > 0) {
      last_seen_alert_id = entry.alert_id;
    }
  }

  AlertQueueEntry snapshot_active() const {
    AlertQueueEntry cur{};
    cur.alert_id = active_alert_id;
    cur.title = title;
    cur.message = message;
    cur.priority = priority;
    cur.priority_level = priority_level;
    cur.duration_ms = duration_ms;
    cur.chime = chime_active;
    cur.camera_url = camera_url;
    cur.camera_entity = camera_entity;
    return cur;
  }

  bool enqueue_or_activate(AlertQueueEntry entry, uint32_t now_ms, bool &out_activated) {
    out_activated = false;
    if (entry.alert_id > 0 && active && entry.alert_id == active_alert_id) {
      activate_entry(entry, now_ms);
      out_activated = true;
      return true;
    }
    if (entry.alert_id > 0) {
      for (auto &q : queue) {
        if (q.alert_id == entry.alert_id) {
          q = std::move(entry);
          return true;
        }
      }
    }
    if (!active) {
      activate_entry(entry, now_ms);
      out_activated = true;
      return true;
    }
    // Critical alert preempts non-critical active banner (demoting active alert to queue front).
    if (entry.is_critical() && !is_critical()) {
      AlertQueueEntry demoted = snapshot_active();
      demoted.chime = false;
      if (static_cast<int>(queue.size()) >= kMaxAlertQueue) {
        // Evict oldest non-critical entry from tail if possible.
        bool evicted = false;
        for (int i = static_cast<int>(queue.size()) - 1; i >= 0; --i) {
          if (!queue[static_cast<size_t>(i)].is_critical()) {
            queue.erase(queue.begin() + i);
            evicted = true;
            break;
          }
        }
        if (!evicted && !queue.empty()) {
          queue.pop_back();
        }
      }
      queue.insert(queue.begin(), std::move(demoted));
      activate_entry(entry, now_ms);
      out_activated = true;
      return true;
    }
    // Queue bounded at kMaxAlertQueue; critical alerts insert ahead of non-critical entries.
    if (static_cast<int>(queue.size()) >= kMaxAlertQueue) {
      if (entry.is_critical()) {
        bool evicted = false;
        for (int i = static_cast<int>(queue.size()) - 1; i >= 0; --i) {
          if (!queue[static_cast<size_t>(i)].is_critical()) {
            queue.erase(queue.begin() + i);
            evicted = true;
            break;
          }
        }
        if (!evicted) {
          note_proto_truncated_records("alert_queue", 1U);
          return false;
        }
      } else {
        // Drop oldest non-critical to make space for newer alert, keeping queue fresh.
        bool evicted = false;
        for (size_t i = 0; i < queue.size(); ++i) {
          if (!queue[i].is_critical()) {
            queue.erase(queue.begin() + static_cast<ptrdiff_t>(i));
            evicted = true;
            break;
          }
        }
        note_proto_truncated_records("alert_queue", 1U);
        if (!evicted) return false;
      }
    }
    if (entry.is_critical()) {
      auto it = queue.begin();
      while (it != queue.end() && it->is_critical()) {
        ++it;
      }
      queue.insert(it, std::move(entry));
    } else {
      queue.push_back(std::move(entry));
    }
    return true;
  }

  bool advance_next(uint32_t now_ms) {
    if (queue.empty()) {
      active = false;
      chime_active = false;
      active_alert_id = -1;
      camera_url.clear();
      camera_entity.clear();
      loaded_camera_url.clear();
      return false;
    }
    AlertQueueEntry next = std::move(queue.front());
    queue.erase(queue.begin());
    activate_entry(next, now_ms);
    return true;
  }

  void clear_all() {
    active = false;
    chime_active = false;
    active_alert_id = -1;
    camera_url.clear();
    camera_entity.clear();
    loaded_camera_url.clear();
    queue.clear();
  }
};


inline constexpr std::string_view kDefaultCamNoiseReduction = "strong";

struct IntercomRuntimeState {
  std::string broadcast_message = "Dinner is ready";
  std::string broadcast_feedback = "";
  uint32_t broadcast_feedback_ms = 0;
  int subtab = 0;          // 0 = Call (2-way peers), 1 = Broadcast (1-way TTS)
  int peer_page = 0;
  std::string cam_action = "listen_doorbell";
  std::string cam_message = "Please leave it at the door.";
  std::string active_audio_cam_entity = "";
  uint32_t cam_status_ms = 0;
  bool broadcast_dictation_active = false;
  bool cam_call_active = false;
  bool cam_listen_active = false;
  std::string cam_intercom_status = "";
  uint32_t last_cam_live_fetch_ms = 0;
  uint32_t cam_error_backoff_until_ms = 0;
  bool cam_download_in_progress = false;
};

struct IntercomPeerRecord {
  PsramString id{};
  PsramString name{};
  PsramString area{};
  char kind{'d'};    // 'd' = Device, 'a' = Area
  char status{'r'};  // 'r' = ready, 'b' = busy, 'd' = dnd/bedtime, 'o' = offline

  IntercomPeerRecord() = default;
  IntercomPeerRecord(std::string_view peer_id, std::string_view peer_name,
                     std::string_view peer_area = "", char peer_kind = 'd',
                     char peer_status = 'r')
      : id(peer_id), name(peer_name), area(peer_area), kind(peer_kind), status(peer_status) {}

  constexpr bool is_area() const noexcept { return kind == 'a'; }
  constexpr bool is_callable() const noexcept { return status == 'r'; }
};

struct IntercomPeersState {
  uint32_t epoch = 0;
  uint32_t rev = 0;
  uint32_t state_rev = 0;
  PsramVector<IntercomPeerRecord> peers{};
};

struct IntercomCallState {
  uint32_t epoch = 0;
  uint32_t rev = 0;
  uint32_t state_rev = 0;
  std::string call_id{};
  std::string state = "idle";  // idle | ringing_in | ringing_out | active
  std::string kind{};          // "" | device | area | doorbell
  std::string peer_name{};
  std::string peer_area{};
  std::string camera_entity{};
  std::string duplex{};        // "" | full | ptt | listen
  bool muted = false;
  bool talking = false;
  PsramString ws_url{};
  uint32_t local_active_since_ms = 0;

  bool is_idle() const noexcept { return state.empty() || state == "idle"; }
  bool is_ringing_in() const noexcept { return state == "ringing_in"; }
  bool is_ringing_out() const noexcept { return state == "ringing_out"; }
  bool is_active() const noexcept { return state == "active"; }
  bool is_busy() const noexcept { return !is_idle(); }
  bool is_doorbell() const noexcept { return kind == "doorbell"; }
  bool is_full_duplex() const noexcept { return duplex == "full"; }
  bool is_ptt() const noexcept { return duplex == "ptt"; }
  bool is_listen_only() const noexcept { return duplex == "listen"; }
};

extern IntercomCallState g_intercom_call_state;
extern IntercomPeersState g_intercom_peers_state;

inline IntercomCallState &intercom_call_state() noexcept {
  return g_intercom_call_state;
}

inline IntercomPeersState &intercom_peers_state() noexcept {
  return g_intercom_peers_state;
}

bool parse_proto_intercom_call_payload(std::string_view payload,
                                       uint32_t now_ms = 0U,
                                       IntercomCallState &st = intercom_call_state());
bool parse_proto_intercom_peers_payload(std::string_view payload,
                                        IntercomPeersState &st = intercom_peers_state());


struct CamerasRuntimeState {
  int tab = CamerasTab::GRID;
  int selected_idx = 0;
  int grid_page = 0;
  int quick_reply_page = 0;
  int carousel_idx = 0;
  uint32_t carousel_last_advance_ms = 0;
  bool carousel_paused = false;
  bool hud_active = true;
  uint32_t hud_timer = 0;
  bool quick_reply_open = false;
  bool landscape_mode = false;
  bool manual_orient_override = false;
  bool has_imu_orient = false;
  bool last_imu_landscape = false;
  bool doorbell_live_popup_active = false;
  PsramString inflight_snapshot_url{};
  std::string inflight_snapshot_entity{};
  bool inflight_snapshot_fill = false;
  bool inflight_snapshot_rot90 = false;
  bool inflight_snapshot_is_grid = false;
  int inflight_snapshot_grid_page = 0;
  std::string loaded_snapshot_entity{};
  bool loaded_snapshot_fill = false;
  bool loaded_snapshot_rot90 = false;
  bool loaded_snapshot_is_grid = false;
  int loaded_snapshot_grid_page = 0;
  int video_y0 = 0;
  int video_y1 = LATTER_SCREEN_H - 1;
  uint32_t last_stream_sync_ms = 0;

  bool effective_fill(const PersistedDevicePrefs &p = persisted_prefs()) const noexcept {
    return p.camera_framing == 1;
  }
};


inline constexpr int MAX_CAMERA_SLOTS = kLimitCamerasMaxRecords;
inline constexpr int kMaxDoorbellReplyPhrases = kLimitDoorbellReplyPhrasesMaxRecords;

struct CameraRecord {
  PsramString entity_id = "";
  PsramString name = "";
  PsramString area_id = "";
  uint16_t caps = 0;
  PsramString unlock_entity = "";

  CameraRecord() = default;
  CameraRecord(std::string_view eid, std::string_view nm, std::string_view aid = "",
               uint16_t cp = 0U, std::string_view unl = "")
      : entity_id(eid), name(nm), area_id(aid), caps(cp), unlock_entity(unl) {}

  constexpr bool has_audio() const noexcept { return (caps & kCamCapAudio) != 0U; }
  constexpr bool has_talkback() const noexcept { return (caps & kCamCapTalkback) != 0U; }
  constexpr bool is_doorbell() const noexcept { return (caps & kCamCapDoorbell) != 0U; }
  constexpr bool in_carousel() const noexcept { return (caps & kCamCapCarousel) != 0U; }
  constexpr bool show_reply() const noexcept { return (caps & kCamCapReply) != 0U; }
  constexpr bool is_pinned() const noexcept { return (caps & kCamCapPinned) != 0U; }
  bool has_unlock() const noexcept { return ((caps & kCamCapUnlock) != 0U) && !unlock_entity.empty(); }
  bool unlock_is_lock() const noexcept { return unlock_entity.starts_with("lock."); }
};

struct ScreensaverCameraTargets {
  static constexpr size_t kMaxGridTargets = 8U;
  PsramString single{};
  std::array<PsramString, kMaxGridTargets> grid{};
  uint8_t grid_count = 0;
  uint64_t wire_hash = kFnv1a64Offset;

  void clear() noexcept {
    single.clear();
    for (auto &g : grid) g.clear();
    grid_count = 0;
    wire_hash = kFnv1a64Offset;
  }
  bool empty() const noexcept { return single.empty() && grid_count == 0U; }
};

inline bool parse_screensaver_camera_targets(std::string_view raw,
                                             ScreensaverCameraTargets &out) {
  out.clear();
  const std::string_view trimmed = trim_ascii_ws(raw);
  if (trimmed.empty()) return true;
  JsonCursor cur(trimmed);
  JsonObjectIter obj{};
  if (!cur.enter_object(obj)) {
    out.clear();
    return false;
  }
  std::string_view key;
  std::string key_scratch;
  while (cur.next_key(obj, key, key_scratch)) {
    bool ok = true;
    if (key == "single") {
      PsramString s;
      ok = cur.read_string_or_null(s);
      if (ok) out.single.assign(trim_ascii_ws(s.view()));
    } else if (key == "grid") {
      if (cur.peek_type() == JsonType::Array) {
        JsonArrayIter arr{};
        ok = cur.enter_array(arr);
        while (ok && cur.next_elem(arr)) {
          PsramString item;
          if (!cur.read_string_or_null(item)) {
            ok = false;
            break;
          }
          const std::string_view seg = trim_ascii_ws(item.view());
          if (!seg.empty() && out.grid_count < ScreensaverCameraTargets::kMaxGridTargets) {
            bool dup = false;
            for (uint8_t i = 0; i < out.grid_count; ++i) {
              if (out.grid[i] == seg) {
                dup = true;
                break;
              }
            }
            if (!dup) out.grid[out.grid_count++].assign(seg);
          }
        }
      } else if (cur.peek_type() == JsonType::Null) {
        ok = cur.read_null();
      } else {
        ok = false;
      }
    } else {
      ok = cur.skip_value();
    }
    if (!ok) {
      out.clear();
      return false;
    }
  }
  if (!cur.ok()) {
    out.clear();
    return false;
  }
  out.wire_hash = fnv1a_64(trimmed);
  return true;
}

struct CamerasState {
  uint32_t catalog_epoch = 0;
  uint32_t catalog_rev = 0;
  uint32_t live_epoch = 0;
  uint32_t live_rev = 0;
  uint64_t catalog_hash = 0ULL;
  // Multi-chunk staging for cameras_catalog atomic commit
  uint32_t stage_epoch = 0;
  uint32_t stage_rev = 0;
  uint16_t stage_next_chunk = 0;
  uint16_t stage_chunk_count = 0;
  PsramString stage_snapshot_url = "";
  PsramString stage_stream_url = "";
  PsramString stage_grid_url = "";
  ScreensaverCameraTargets stage_screensaver_cameras{};
  PsramVector<CameraRecord> stage_records{};
  PsramVector<PsramString> stage_reply_phrases{};

  PsramString camera_snapshot_url = "";
  PsramString camera_stream_url = "";
  PsramString camera_grid_url = "";
  ScreensaverCameraTargets screensaver_cameras{};
  PsramVector<CameraRecord> records{};
  PsramVector<PsramString> reply_phrases{};
  bool cold_has_cameras = false;  // Cold-boot structural hint from HibernateSnapshot until live cameras_catalog arrives

  void set_screensaver_cameras_json(std::string_view raw) {
    (void)parse_screensaver_camera_targets(raw, screensaver_cameras);
  }

  void clear_catalog_staging() {
    stage_epoch = 0U;
    stage_rev = 0U;
    stage_next_chunk = 0U;
    stage_chunk_count = 0U;
    stage_snapshot_url.clear();
    stage_stream_url.clear();
    stage_grid_url.clear();
    stage_screensaver_cameras.clear();
    stage_records.clear();
    stage_reply_phrases.clear();
  }
};

extern CamerasState g_cameras_state;

inline CamerasState &cameras_state() noexcept {
  return g_cameras_state;
}

bool parse_proto_cameras_catalog_payload(std::string_view payload, CamerasState &st = cameras_state());

template <typename VecT>
inline int append_cameras_records(std::string_view raw, VecT &out,
                                  int max_slots = MAX_CAMERA_SLOTS) {
  if (raw.empty() || max_slots <= 0) return 0;
  const int cap = (max_slots < MAX_CAMERA_SLOTS) ? max_slots : MAX_CAMERA_SLOTS;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  int added = 0;
  uint32_t dropped = 0U;
  std::string key_scratch;
  while (cur.next_elem(arr)) {
    if (cur.peek_type() != JsonType::Object) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (static_cast<int>(out.size()) >= cap) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) break;
    CameraRecord item{};
    std::string_view key;
    bool ok = true;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "id") {
        ok = cur.read_string_or_null(item.entity_id);
      } else if (key == "n") {
        ok = cur.read_string_or_null(item.name);
      } else if (key == "a") {
        ok = cur.read_string_or_null(item.area_id);
      } else if (key == "c") {
        uint32_t raw_caps = 0U;
        ok = cur.read_u32_or(raw_caps, 0U);
        item.caps = static_cast<uint16_t>(raw_caps & 0xFFFFU);
      } else if (key == "u") {
        ok = cur.read_string_or_null(item.unlock_entity);
      } else {
        ok = cur.skip_value();
      }
      if (!ok) break;
    }
    if (!ok || !cur.ok()) break;
    if (!item.entity_id.empty()) {
      if (item.name.empty()) item.name = item.entity_id;
      out.push_back(std::move(item));
      ++added;
    }
  }
  if (dropped > 0U) {
    note_proto_truncated_records("cameras_catalog", dropped);
  }
  return added;
}

template <typename VecT>
inline int parse_cameras_records(std::string_view raw, VecT &out,
                                 int max_slots = MAX_CAMERA_SLOTS) {
  out.clear();
  return append_cameras_records(raw, out, max_slots);
}

inline const PsramVector<CameraRecord> &resolved_camera_records(const CamerasState &cs = cameras_state()) noexcept {
  return cs.records;
}

inline int count_configured_cameras(const CamerasState &cs = cameras_state()) noexcept {
  if (!cs.records.empty()) return static_cast<int>(cs.records.size());
  return (!cs.camera_stream_url.empty() || !cs.camera_snapshot_url.empty()) ? 1 : 0;
}

inline bool can_start_online_art_fetch(bool has_existing_buffer = false) noexcept {
#if defined(ESP_PLATFORM)
  const size_t int_blk = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (int_blk > 0U && int_blk < 8192U) {
    return false;
  }
  const size_t need_psram = has_existing_buffer
                                ? 65536U
                                : (static_cast<size_t>(LATTER_SCREEN_W) *
                                       static_cast<size_t>(LATTER_SCREEN_H) * sizeof(uint16_t) +
                                   49152U);
  const size_t psram_blk = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (psram_blk < need_psram) {
    return false;
  }
#else
  (void)has_existing_buffer;
#endif
  return true;
}


template <typename VecT>
inline int parse_broadcast_phrases(std::string_view raw, VecT &out) {
  out.clear();
  if (raw.empty()) return 0;
  JsonCursor cur(raw);
  JsonArrayIter arr{};
  if (!cur.enter_array(arr)) return 0;
  uint32_t dropped = 0U;
  PsramString tmp;
  while (cur.next_elem(arr)) {
    if (cur.peek_type() != JsonType::String) {
      if (!cur.skip_value()) break;
      continue;
    }
    if (out.size() >= static_cast<size_t>(kMaxBroadcastPhrases)) {
      ++dropped;
      if (!cur.skip_value()) break;
      continue;
    }
    if (!cur.read_string(tmp)) break;
    const std::string_view cleaned = trim_ascii_ws(tmp.view());
    if (!cleaned.empty()) {
      out.emplace_back(utf8_safe_prefix(cleaned, static_cast<size_t>(kLimitBroadcastPhraseMaxBytes)));
    }
  }
  if (dropped > 0U) {
    note_proto_truncated_records("broadcast_phrases", dropped);
  }
  return static_cast<int>(out.size());
}

template <typename VecT>
inline int parse_doorbell_reply_phrases(std::string_view raw, VecT &out,
                                        bool include_defaults = true) {
  out.clear();
  if (!raw.empty()) {
    JsonCursor cur(raw);
    JsonArrayIter arr{};
    if (cur.enter_array(arr)) {
      uint32_t dropped = 0U;
      PsramString tmp;
      while (cur.next_elem(arr)) {
        if (cur.peek_type() != JsonType::String) {
          if (!cur.skip_value()) break;
          continue;
        }
        if (out.size() >= static_cast<size_t>(kMaxDoorbellReplyPhrases)) {
          ++dropped;
          if (!cur.skip_value()) break;
          continue;
        }
        if (!cur.read_string(tmp)) break;
        const std::string_view cleaned = trim_ascii_ws(tmp.view());
        if (!cleaned.empty()) {
          out.emplace_back(utf8_safe_prefix(cleaned, static_cast<size_t>(kLimitDoorbellReplyPhraseMaxBytes)));
        }
      }
      if (dropped > 0U) {
        note_proto_truncated_records("doorbell_reply_phrases", dropped);
      }
    }
  }
  if (include_defaults && out.empty()) {
    out.emplace_back("Be right there.");
    out.emplace_back("Leave it at the door.");
    out.emplace_back("Not interested, thanks.");
  }
  return static_cast<int>(out.size());
}


inline int find_camera_index_by_entity(const CameraRecord *cams, int cam_cnt,
                                       std::string_view entity_id) noexcept {
  if (cams == nullptr || cam_cnt <= 0 || entity_id.empty()) return -1;
  for (int i = 0; i < cam_cnt; ++i) {
    if (cams[i].entity_id == entity_id) return i;
  }
  return -1;
}

inline int find_pinned_camera_index(const CameraRecord *cams, int cam_cnt) noexcept {
  if (cams == nullptr || cam_cnt <= 0) return -1;
  for (int i = 0; i < cam_cnt; ++i) {
    if (cams[i].is_pinned()) return i;
  }
  return -1;
}

inline int collect_carousel_camera_indices(const CameraRecord *cams, int cam_cnt,
                                           std::vector<int> &out_indices) {
  out_indices.clear();
  if (cams == nullptr || cam_cnt <= 0) return 0;
  for (int i = 0; i < cam_cnt; ++i) {
    if (cams[i].in_carousel()) {
      out_indices.push_back(i);
    }
  }
  if (out_indices.empty()) {
    for (int i = 0; i < cam_cnt; ++i) {
      out_indices.push_back(i);
    }
  }
  return static_cast<int>(out_indices.size());
}

inline constexpr int cam_align16_floor(int px) noexcept {
  return (px <= 16) ? 16 : (px & ~15);
}

inline void resolve_camera_stream_dims(int panel_w, int panel_h, bool is_round,
                                       bool is_grid, bool is_p4, bool low_bw,
                                       uint16_t &out_w, uint16_t &out_h,
                                       bool rot90 = false, bool fill = false,
                                       int grid_frame_w = 0, int grid_frame_h = 0,
                                       int p4_max_dim = (LATTER_HAS_HW_JPEG
                                                             ? static_cast<int>(LATTER_VIDEO_MAX_VIEWPORT_DIM)
                                                             : 768)) noexcept {
  const int max_dim = is_p4 ? (low_bw ? std::min(512, p4_max_dim) : p4_max_dim) : (low_bw ? 320 : 480);
  auto scale_box = [&](int src_w, int src_h) {
    src_w = std::max(64, src_w);
    src_h = std::max(64, src_h);
    const int long_edge = std::max(src_w, src_h);
    if (long_edge > max_dim) {
      src_w = (src_w * max_dim) / long_edge;
      src_h = (src_h * max_dim) / long_edge;
    }
    out_w = static_cast<uint16_t>(std::max(64, cam_align16_floor(src_w)));
    out_h = static_cast<uint16_t>(std::max(64, cam_align16_floor(src_h)));
  };

  if (is_round) {
    const int min_dim = std::max(128, std::min(panel_w, panel_h));
    if (is_grid) {
      if (grid_frame_w > 0 && grid_frame_h > 0) {
        scale_box(grid_frame_w, grid_frame_h);
      } else {
        const int side = std::max(64, cam_align16_floor(
            std::min(max_dim, (min_dim * (low_bw ? 56 : 68)) / 100)));
        out_w = static_cast<uint16_t>(side);
        out_h = static_cast<uint16_t>(side);
      }
      return;
    }
    if (fill) {
      const int pct = low_bw ? 70 : (is_p4 ? 100 : 84);
      const int side = std::max(64, cam_align16_floor(
          std::min(max_dim, (min_dim * pct) / 100)));
      out_w = static_cast<uint16_t>(side);
      out_h = static_cast<uint16_t>(side);
      return;
    }
    int w = std::max(64, cam_align16_floor(
        std::min(max_dim, (min_dim * (low_bw ? 70 : 84)) / 100)));
    int h = std::max(64, cam_align16_floor((w * 7) / 12));
    if (rot90) std::swap(w, h);
    out_w = static_cast<uint16_t>(w);
    out_h = static_cast<uint16_t>(h);
    return;
  }

  int src_w = panel_w;
  int src_h = panel_h;
  if (is_grid) {
    if (grid_frame_w > 0 && grid_frame_h > 0) {
      src_w = grid_frame_w;
      src_h = grid_frame_h;
    } else {
      src_h = std::max(128, panel_h - 96);
    }
  }
  scale_box(src_w, src_h);
}

inline constexpr uint8_t resolve_camera_stream_fps(bool is_p4, bool is_grid,
                                                   bool low_bw, bool audio_or_ptt_active,
                                                   bool on_battery = false) noexcept {
  if (is_p4) {
    if (is_grid) return low_bw ? 4U : (on_battery ? 5U : 6U);
    return low_bw ? 6U : (on_battery ? 10U : 12U);
  }
  if (audio_or_ptt_active) return 2U;
  if (is_grid) return 2U;
  return low_bw ? 3U : 5U;
}

inline std::string strip_query_param(std::string_view url, std::string_view key) {
  std::string out;
  out.reserve(url.size());
  const size_t qpos = url.find('?');
  if (qpos == std::string_view::npos) return std::string(url);
  out.append(url.substr(0, qpos + 1));
  std::string_view qs = url.substr(qpos + 1);
  bool first = true;
  size_t pos = 0;
  while (pos <= qs.size()) {
    const size_t amp = qs.find('&', pos);
    const std::string_view seg =
        (amp == std::string_view::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
    if (!seg.empty()) {
      const size_t eq = seg.find('=');
      const std::string_view k = (eq == std::string_view::npos) ? seg : seg.substr(0, eq);
      if (k != key) {
        if (!first) out.push_back('&');
        out.append(seg);
        first = false;
      }
    }
    if (amp == std::string_view::npos) break;
    pos = amp + 1;
  }
  return out;
}

inline bool is_safe_camera_entity_id(std::string_view sv) noexcept {
  if (sv.empty() || sv.size() > 128U) return false;
  for (unsigned char ch : sv) {
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                    (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
    if (!ok) return false;
  }
  return true;
}

inline std::string build_camera_single_stream_url(std::string_view base_stream_url,
                                                  std::string_view entity_id,
                                                  uint16_t w, uint16_t h, uint8_t fps,
                                                  bool fill, bool rot90 = false) {
  if (base_stream_url.empty()) return "";
  std::string out = strip_query_param(base_stream_url, "entity_id");
  const char sep = (out.find('?') == std::string::npos) ? '?' : '&';
  if (!entity_id.empty()) {
    if (!is_safe_camera_entity_id(entity_id)) return "";
    out.push_back(sep);
    out.append("entity_id=");
    out.append(entity_id);
  }
  auto append_kv = [&](const char *k, const std::string &v) {
    out.push_back((out.find('?') == std::string::npos) ? '?' : '&');
    out.append(k);
    out.push_back('=');
    out.append(v);
  };
  append_kv("w", std::to_string(w));
  append_kv("h", std::to_string(h));
  append_kv("fps", std::to_string(fps));
  append_kv("fit", fill ? "fill" : "contain");
  if (rot90) append_kv("rot", "90");
  return out;
}

inline std::string build_camera_grid_stream_url(std::string_view base_grid_url,
                                                const std::string *entities, int count,
                                                uint16_t w, uint16_t h, uint8_t fps,
                                                bool fill = false) {
  if (base_grid_url.empty() || entities == nullptr || count <= 0) return "";
  std::string base = strip_query_param(base_grid_url, "entity_id");
  std::string cams_csv;
  const int lim = std::min(count, 4);
  for (int i = 0; i < lim; ++i) {
    if (entities[i].empty() || !is_safe_camera_entity_id(entities[i])) continue;
    if (!cams_csv.empty()) cams_csv.push_back(',');
    cams_csv.append(entities[i]);
  }
  if (cams_csv.empty()) return "";
  auto append_kv = [&](const char *k, const std::string &v) {
    base.push_back((base.find('?') == std::string::npos) ? '?' : '&');
    base.append(k);
    base.push_back('=');
    base.append(v);
  };
  append_kv("cameras", cams_csv);
  append_kv("w", std::to_string(w));
  append_kv("h", std::to_string(h));
  append_kv("fps", std::to_string(fps));
  append_kv("fit", fill ? "fill" : "contain");
  return base;
}

inline std::string build_camera_grid_snapshot_url(std::string_view base_grid_url,
                                                  const std::string *entities, int count,
                                                  uint16_t w, uint16_t h, bool fill,
                                                  uint32_t ts_ms) {
  std::string url = build_camera_grid_stream_url(base_grid_url, entities, count, w, h, 1U, fill);
  if (url.empty()) return "";
  url.append("&single_frame=1&v=");
  url.append(std::to_string(ts_ms));
  return url;
}

inline std::string build_camera_snapshot_url(std::string_view base_snap_url,
                                             std::string_view entity_id,
                                             bool fill, bool rot90, uint32_t ts_ms) {
  if (base_snap_url.empty()) return "";
  std::string out = strip_query_param(base_snap_url, "entity_id");
  out = strip_query_param(out, "fit");
  out = strip_query_param(out, "rot");
  out = strip_query_param(out, "ts");
  auto append_kv = [&](const char *k, std::string_view v) {
    out.push_back((out.find('?') == std::string::npos) ? '?' : '&');
    out.append(k);
    out.push_back('=');
    out.append(v);
  };
  if (!entity_id.empty()) {
    if (!is_safe_camera_entity_id(entity_id)) return "";
    append_kv("entity_id", entity_id);
  }
  append_kv("fit", fill ? "fill" : "contain");
  if (rot90) append_kv("rot", "90");
  append_kv("ts", std::to_string(ts_ms));
  return out;
}

struct ScreensaverCameraSelection {
  bool is_grid = false;
  int count = 0;
  std::string entity_ids[4]{};
};

template <typename VecT>
inline ScreensaverCameraSelection resolve_screensaver_camera_targets(
    const VecT &cams_vec,
    const ScreensaverCameraTargets &targets,
    uint8_t layout_idx) {
  ScreensaverCameraSelection out{};
  const int cam_cnt = static_cast<int>(cams_vec.size());
  const CameraRecord *cams = cams_vec.data();
  if (cam_cnt <= 0) {
    return out;
  }

  const bool want_grid = (layout_idx == static_cast<uint8_t>(ScreensaverCameraLayout::Grid));
  if (want_grid) {
    for (uint8_t i = 0; i < targets.grid_count && out.count < 4; ++i) {
      const std::string_view seg = targets.grid[i].view();
      if (!seg.empty() && find_camera_index_by_entity(cams, cam_cnt, seg) >= 0) {
        out.entity_ids[out.count++] = std::string(seg);
      }
    }
    if (out.count == 0) {
      const int lim = std::min(4, cam_cnt);
      for (int i = 0; i < lim; ++i) {
        out.entity_ids[out.count++] = cams[i].entity_id.str();
      }
    }
    out.is_grid = (out.count > 1);
    return out;
  }

  // Single layout: explicit pick -> pinned camera -> first visible camera
  int chosen = -1;
  if (!targets.single.empty()) {
    chosen = find_camera_index_by_entity(cams, cam_cnt, targets.single.view());
  }
  if (chosen < 0) {
    chosen = find_pinned_camera_index(cams, cam_cnt);
  }
  if (chosen < 0) {
    chosen = 0;
  }
  out.is_grid = false;
  out.count = 1;
  out.entity_ids[0] = cams[chosen].entity_id.str();
  return out;
}

template <typename VecT>
inline ScreensaverCameraSelection resolve_screensaver_camera_targets(
    const VecT &cams_vec,
    std::string_view screensaver_cameras_wire,
    uint8_t layout_idx) {
  ScreensaverCameraTargets parsed{};
  (void)parse_screensaver_camera_targets(screensaver_cameras_wire, parsed);
  return resolve_screensaver_camera_targets(cams_vec, parsed, layout_idx);
}


}  // namespace latter_core
