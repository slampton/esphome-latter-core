#pragma once

// ==============================================================================
// Latter Core: NVS Preference Handles & Hibernate Cold-Boot Snapshot
// (include/state/state_nvs_snapshot.h)
// ==============================================================================

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#if defined(USE_TIME_TIMEZONE) && __has_include("esphome/components/time/posix_tz.h")
#include "esphome/components/time/posix_tz.h"
#define LATTER_HAS_ESP_TIMEZONE 1
#else
#define LATTER_HAS_ESP_TIMEZONE 0
#endif

#ifdef USE_ESP32
#if __has_include("esphome/core/preferences.h")
#include "esphome/core/preferences.h"
#define LATTER_HAS_ESP_PREFS 1
#endif
#endif

#ifndef LATTER_HAS_ESP_PREFS
#define LATTER_HAS_ESP_PREFS 0
#endif

#include "state/device_runtime_state.h"

namespace latter_core {

// ==============================================================================
// Hibernate Snapshot POD & Cold-Boot Hydration (NVS-backed Frame #1 Seed)
// ==============================================================================
static constexpr uint32_t kHibernateSnapshotMagic   = 0x4C485350U;  // "LHSP"
static constexpr uint16_t kHibernateSnapshotVersion = 1U;
static constexpr uint32_t kHibernateSnapshotHash    = 0x4C484942U;  // "LHIB"
static constexpr size_t kHibernateDockSlots         = 10U;
static constexpr size_t kHibernatePinnedPage1Slots  = 12U;

struct DockSnapshotSlot {
  uint8_t kind = 0;         // 0 = empty, 1 = ROUTE, 2 = ENTITY, 3 = PAGE
  uint8_t confirm = 0;      // bit 0 = confirm, bit 1 = inverted, bits 4..6 = ShortcutAccent (0..6)
  uint8_t route_id = 0;     // RouteId when kind == 1, page_target (0..31) when kind == 3
  int8_t col = -1;          // Resolved page-0 column (0..3) or -1 = auto-flow
  int8_t row = -1;          // Resolved page-0 row (0..2) or -1 = auto-flow
  uint8_t col_span = 1;     // Column span (1..4)
  uint8_t row_span = 1;     // Row span (1..3)
  uint8_t custom_r = 0;     // Custom accent R when ShortcutAccent::CUSTOM
  uint8_t custom_g = 0;     // Custom accent G when ShortcutAccent::CUSTOM
  uint8_t custom_b = 0;     // Custom accent B when ShortcutAccent::CUSTOM
  // Cold-boot Frame #1 preview cache bounded to a single 4 KB NVS flash page (live sync replaces all fields).
  char icon_slug[32]{};     // MDI slug without "mdi:" prefix (or empty for default route glyph)
  char label[28]{};         // Display label (fits kLimitShortcutLabelMaxChars + multi-byte headroom)
  char target[64]{};        // Entity ID when kind == 2 (route token resolved via route_id)
  char action[20]{};        // Explicit HA service action when kind == 2
};

struct SnapshotDstRule {
  int32_t time_seconds = 0;
  uint16_t day = 0;
  uint8_t type = 0;
  uint8_t month = 0;
  uint8_t week = 0;
  uint8_t day_of_week = 0;
  uint16_t _pad = 0U;

  constexpr bool operator==(const SnapshotDstRule &o) const noexcept = default;
};

struct SnapshotParsedTimezone {
  int32_t std_offset_seconds = 0;
  int32_t dst_offset_seconds = 0;
  SnapshotDstRule dst_start{};
  SnapshotDstRule dst_end{};

  constexpr bool has_dst() const noexcept { return dst_start.type != 0U; }
  constexpr bool operator==(const SnapshotParsedTimezone &o) const noexcept = default;
};

static_assert(sizeof(SnapshotDstRule) == 12U, "SnapshotDstRule must match esphome::time::DSTRule size.");
static_assert(sizeof(SnapshotParsedTimezone) == 32U,
              "SnapshotParsedTimezone must match esphome::time::ParsedTimezone size.");
#if LATTER_HAS_ESP_TIMEZONE
static_assert(sizeof(SnapshotParsedTimezone) == sizeof(esphome::time::ParsedTimezone),
              "SnapshotParsedTimezone size must stay aligned with esphome::time::ParsedTimezone.");
#endif

struct HibernateSnapshot {
  uint32_t magic = kHibernateSnapshotMagic;
  uint16_t version = kHibernateSnapshotVersion;
  bool wallpaper_is_day_night_sky = false;
  bool dock_configured = false;
  bool has_remote = false;
  bool has_cameras = false;
  bool has_parsed_tz = false;
  uint16_t dock_count = 0;
  uint16_t pinned_total = 0;
  DockSnapshotSlot dock_slots[kHibernateDockSlots]{};
  DockSnapshotSlot pinned_page1[kHibernatePinnedPage1Slots]{};
  char pinned_page0_title[28]{};
  char area_name[48]{};
  char area_icon[32]{};
  SnapshotParsedTimezone parsed_tz{};
};

static_assert(std::is_trivially_copyable_v<HibernateSnapshot>,
              "HibernateSnapshot must remain a POD blob for ESPPreferenceObject.");
static_assert(sizeof(HibernateSnapshot) <= 3900U,
              "HibernateSnapshot cold-boot cache must fit comfortably inside one 4 KB NVS flash page.");
static_assert(sizeof(DockSnapshotSlot::label) >= static_cast<size_t>(kLimitShortcutLabelMaxChars) + 1U,
              "DockSnapshotSlot::label must fit kLimitShortcutLabelMaxChars + NUL.");

inline void pack_snapshot_shortcut_slot(const ShortcutItem &src,
                                        DockSnapshotSlot &dst,
                                        int8_t resolved_col = -1,
                                        int8_t resolved_row = -1,
                                        uint8_t resolved_col_span = 1,
                                        uint8_t resolved_row_span = 1) {
  dst = DockSnapshotSlot{};
  if (src.kind == ShortcutKind::PAGE) {
    if (src.page_target < 0 || src.page_target >= kTileGridMaxLogicalPages) return;
    dst.kind = 3U;
  } else {
    dst.kind = (src.kind == ShortcutKind::ENTITY) ? 2U : 1U;
  }
  const uint8_t confirm_bit = (src.kind == ShortcutKind::ENTITY && src.confirm) ? 0x01U : 0x00U;
  const uint8_t inv_bit = (src.badge_style == ShortcutBadgeStyle::INVERTED) ? 0x02U : 0x00U;
  const uint8_t acc_bits = static_cast<uint8_t>((static_cast<uint8_t>(src.accent) & 0x07U) << 4);
  dst.confirm = static_cast<uint8_t>(confirm_bit | inv_bit | acc_bits);
  if (src.accent == ShortcutAccent::CUSTOM) {
    dst.custom_r = static_cast<uint8_t>((src.custom_accent_rgb >> 16) & 0xFFU);
    dst.custom_g = static_cast<uint8_t>((src.custom_accent_rgb >> 8) & 0xFFU);
    dst.custom_b = static_cast<uint8_t>(src.custom_accent_rgb & 0xFFU);
  }
  dst.route_id = (src.kind == ShortcutKind::PAGE)
                     ? static_cast<uint8_t>(src.page_target)
                     : static_cast<uint8_t>(src.route_id);
  dst.col = (resolved_col >= 0 && resolved_col < kTileGridMaxCols &&
             resolved_row >= 0 && resolved_row < kTileGridMaxRows)
                ? resolved_col
                : static_cast<int8_t>(-1);
  dst.row = (dst.col >= 0) ? resolved_row : static_cast<int8_t>(-1);
  dst.col_span = static_cast<uint8_t>(std::clamp(static_cast<int>(resolved_col_span), 1, kTileGridMaxCols));
  dst.row_span = static_cast<uint8_t>(std::clamp(static_cast<int>(resolved_row_span), 1, kTileGridMaxRows));
  std::string_view slug(src.icon);
  if (slug.rfind("mdi:", 0) == 0) slug.remove_prefix(4);
  copy_bounded_cstr(dst.icon_slug, slug);
  copy_bounded_cstr(dst.label, src.label);
  if (src.kind == ShortcutKind::ENTITY) {
    copy_bounded_cstr(dst.target, src.target);
    copy_bounded_cstr(dst.action, src.action);
  }
}

inline bool unpack_snapshot_shortcut_slot(const DockSnapshotSlot &src, ShortcutItem &dst) {
  if (src.kind != 1U && src.kind != 2U && src.kind != 3U) return false;
  dst = ShortcutItem{};
  const ShortcutBadgeStyle unpacked_badge =
      ((src.confirm & 0x02U) != 0U) ? ShortcutBadgeStyle::INVERTED : ShortcutBadgeStyle::GLASS;
  const uint8_t raw_acc = static_cast<uint8_t>((src.confirm >> 4) & 0x07U);
  const ShortcutAccent unpacked_accent =
      (raw_acc <= static_cast<uint8_t>(ShortcutAccent::CUSTOM))
          ? static_cast<ShortcutAccent>(raw_acc)
          : ShortcutAccent::DEFAULT;
  const uint32_t unpacked_custom_rgb =
      (unpacked_accent == ShortcutAccent::CUSTOM)
          ? ((static_cast<uint32_t>(src.custom_r) << 16) |
             (static_cast<uint32_t>(src.custom_g) << 8) |
             static_cast<uint32_t>(src.custom_b))
          : 0U;

  const char *icon_end = static_cast<const char *>(std::memchr(src.icon_slug, '\0', sizeof(src.icon_slug)));
  const size_t icon_len = (icon_end != nullptr) ? static_cast<size_t>(icon_end - src.icon_slug) : (sizeof(src.icon_slug) - 1U);
  const std::string_view slug_sv(src.icon_slug, icon_len);

  const char *lbl_end = static_cast<const char *>(std::memchr(src.label, '\0', sizeof(src.label)));
  const size_t lbl_len = (lbl_end != nullptr) ? static_cast<size_t>(lbl_end - src.label) : (sizeof(src.label) - 1U);
  const std::string_view lbl_sv(src.label, lbl_len);

  const bool has_placed_pos =
      (src.col >= 0 && src.col < kTileGridMaxCols && src.row >= 0 && src.row < kTileGridMaxRows);
  const int8_t unpacked_page = has_placed_pos ? static_cast<int8_t>(0) : static_cast<int8_t>(-1);
  const int8_t unpacked_col = has_placed_pos ? src.col : static_cast<int8_t>(-1);
  const int8_t unpacked_row = has_placed_pos ? src.row : static_cast<int8_t>(-1);
  const uint8_t unpacked_col_span =
      static_cast<uint8_t>(std::clamp(static_cast<int>(src.col_span), 1, kTileGridMaxCols));
  const uint8_t unpacked_row_span =
      static_cast<uint8_t>(std::clamp(static_cast<int>(src.row_span), 1, kTileGridMaxRows));

  if (src.kind == 1U) {
    const auto rid = static_cast<RouteId>(src.route_id);
    if (rid == RouteId::SETTINGS_ROOT) {
      dst.kind = ShortcutKind::ROUTE;
      dst.route_id = RouteId::SETTINGS_ROOT;
      dst.target = "app:settings";
      dst.label = lbl_sv.empty() ? "Settings" : std::string(lbl_sv);
    } else {
      const auto *spec = shortcut_route_spec(rid);
      if (spec == nullptr) return false;
      dst.kind = ShortcutKind::ROUTE;
      dst.route_id = rid;
      dst.target = spec->token;
      dst.label = lbl_sv.empty() ? std::string(spec->label) : std::string(lbl_sv);
    }
    dst.icon = slug_sv.empty() ? "" : ("mdi:" + std::string(slug_sv));
    dst.confirm = false;
    dst.state = -1;
    dst.badge_style = unpacked_badge;
    dst.accent = unpacked_accent;
    dst.custom_accent_rgb = unpacked_custom_rgb;
    dst.page = unpacked_page;
    dst.col = unpacked_col;
    dst.row = unpacked_row;
    dst.col_span = unpacked_col_span;
    dst.row_span = unpacked_row_span;
    return true;
  }

  if (src.kind == 3U) {
    if (src.route_id >= static_cast<uint8_t>(kTileGridMaxLogicalPages)) return false;
    const int pg = static_cast<int>(src.route_id);
    dst.kind = ShortcutKind::PAGE;
    dst.route_id = RouteId::NONE;
    dst.page_target = static_cast<int8_t>(pg);
    dst.target = std::to_string(pg);
    dst.action.clear();
    dst.label = lbl_sv.empty() ? ("Page " + std::to_string(pg + 1)) : std::string(lbl_sv);
    dst.icon = slug_sv.empty() ? "" : ("mdi:" + std::string(slug_sv));
    dst.confirm = false;
    dst.state = -1;
    dst.badge_style = unpacked_badge;
    dst.accent = unpacked_accent;
    dst.custom_accent_rgb = unpacked_custom_rgb;
    dst.page = unpacked_page;
    dst.col = unpacked_col;
    dst.row = unpacked_row;
    dst.col_span = unpacked_col_span;
    dst.row_span = unpacked_row_span;
    dst.value_text.clear();
    return true;
  }

  const char *tgt_end = static_cast<const char *>(std::memchr(src.target, '\0', sizeof(src.target)));
  const size_t tgt_len = (tgt_end != nullptr) ? static_cast<size_t>(tgt_end - src.target) : (sizeof(src.target) - 1U);
  const std::string_view tgt_sv(src.target, tgt_len);

  const char *act_end = static_cast<const char *>(std::memchr(src.action, '\0', sizeof(src.action)));
  const size_t act_len = (act_end != nullptr) ? static_cast<size_t>(act_end - src.action) : (sizeof(src.action) - 1U);
  const std::string_view act_sv(src.action, act_len);

  if (tgt_sv.empty() || act_sv.empty()) return false;
  dst.kind = ShortcutKind::ENTITY;
  dst.route_id = RouteId::NONE;
  dst.target = std::string(tgt_sv);
  dst.action = std::string(act_sv);
  dst.label = lbl_sv.empty() ? std::string(tgt_sv) : std::string(lbl_sv);
  dst.icon = slug_sv.empty() ? "" : ("mdi:" + std::string(slug_sv));
  dst.confirm = ((src.confirm & 0x01U) != 0U);
  dst.state = -1;  // Neutral/pending until live HA shortcuts arrive (D-085)
  dst.badge_style = unpacked_badge;
  dst.accent = unpacked_accent;
  dst.custom_accent_rgb = unpacked_custom_rgb;
  dst.page = unpacked_page;
  dst.col = unpacked_col;
  dst.row = unpacked_row;
  dst.col_span = unpacked_col_span;
  dst.row_span = unpacked_row_span;
  return true;
}

#if LATTER_HAS_ESP_PREFS
inline esphome::ESPPreferenceObject &hibernate_snapshot_handle() {
  static esphome::ESPPreferenceObject pref;
  static bool inited = false;
  if (!inited && esphome::global_preferences != nullptr) {
    pref = esphome::global_preferences->make_preference<HibernateSnapshot>(kHibernateSnapshotHash);
    inited = true;
  }
  return pref;
}
#else
struct HostHibernateSnapshotStore {
  bool has_saved = false;
  HibernateSnapshot blob{};
};

inline HostHibernateSnapshotStore &host_hibernate_snapshot_store() {
  static HostHibernateSnapshotStore st{};
  return st;
}
#endif

struct HydratedTimezoneState {
  bool has_value = false;
  bool synced_live = false;
  SnapshotParsedTimezone tz{};
};

inline HydratedTimezoneState &hydrated_timezone_state() noexcept {
  static HydratedTimezoneState st{};
  return st;
}

#if LATTER_HAS_ESP_TIMEZONE
inline SnapshotParsedTimezone snapshot_tz_from_esphome(const esphome::time::ParsedTimezone &src) noexcept {
  SnapshotParsedTimezone dst{};
  dst.std_offset_seconds = src.std_offset_seconds;
  dst.dst_offset_seconds = src.dst_offset_seconds;
  dst.dst_start = {src.dst_start.time_seconds, src.dst_start.day, static_cast<uint8_t>(src.dst_start.type),
                   src.dst_start.month, src.dst_start.week, src.dst_start.day_of_week};
  dst.dst_end = {src.dst_end.time_seconds, src.dst_end.day, static_cast<uint8_t>(src.dst_end.type),
                 src.dst_end.month, src.dst_end.week, src.dst_end.day_of_week};
  return dst;
}

inline esphome::time::ParsedTimezone esphome_tz_from_snapshot(const SnapshotParsedTimezone &src) noexcept {
  esphome::time::ParsedTimezone dst{};
  dst.std_offset_seconds = src.std_offset_seconds;
  dst.dst_offset_seconds = src.dst_offset_seconds;
  dst.dst_start = {src.dst_start.time_seconds, src.dst_start.day,
                   static_cast<esphome::time::DSTRuleType>(src.dst_start.type),
                   src.dst_start.month, src.dst_start.week, src.dst_start.day_of_week};
  dst.dst_end = {src.dst_end.time_seconds, src.dst_end.day,
                 static_cast<esphome::time::DSTRuleType>(src.dst_end.type),
                 src.dst_end.month, src.dst_end.week, src.dst_end.day_of_week};
  return dst;
}
#endif

struct HibernateSnapshotSyncState {
  bool dirty = false;
  uint32_t dirty_since_ms = 0U;
  bool has_saved_hash = false;
  uint32_t saved_hash = 0U;
  uint32_t write_count = 0U;
};

inline HibernateSnapshotSyncState &hibernate_snapshot_sync_state() noexcept {
  static HibernateSnapshotSyncState st{};
  return st;
}

inline uint32_t hash_hibernate_snapshot(const HibernateSnapshot &snap) noexcept {
  const auto *bytes = reinterpret_cast<const uint8_t *>(&snap);
  uint32_t h = 2166136261U;
  for (size_t i = 0; i < sizeof(HibernateSnapshot); ++i) {
    h = (h ^ bytes[i]) * 16777619U;
  }
  return h;
}

inline void schedule_hibernate_snapshot_save(uint32_t now_ms) noexcept {
  auto &sync = hibernate_snapshot_sync_state();
  sync.dirty = true;
  sync.dirty_since_ms = now_ms;
}

inline void note_global_tz_synced(uint32_t now_ms) noexcept {
  auto &tz_st = hydrated_timezone_state();
  tz_st.synced_live = true;
#if LATTER_HAS_ESP_TIMEZONE
  tz_st.tz = snapshot_tz_from_esphome(esphome::time::get_global_tz());
  tz_st.has_value = true;
#endif
  schedule_hibernate_snapshot_save(now_ms);
}

#if !LATTER_HAS_ESP_PREFS
inline void reset_hibernate_snapshot_for_test() {
  host_hibernate_snapshot_store() = HostHibernateSnapshotStore{};
  hibernate_snapshot_sync_state() = HibernateSnapshotSyncState{};
  hydrated_timezone_state() = HydratedTimezoneState{};
}
#endif

#if LATTER_HAS_ESP_PREFS
inline void reset_hibernate_snapshot_for_test() {
  hibernate_snapshot_sync_state() = HibernateSnapshotSyncState{};
  hydrated_timezone_state() = HydratedTimezoneState{};
}
#endif

inline bool save_hibernate_snapshot(const SnapshotParsedTimezone *tz_override = nullptr, bool *out_written = nullptr) {
  if (out_written != nullptr) *out_written = false;
  auto snap_ptr = std::make_unique<HibernateSnapshot>();
  HibernateSnapshot &snap = *snap_ptr;
  std::memset(static_cast<void *>(&snap), 0, sizeof(HibernateSnapshot));
  snap.magic = kHibernateSnapshotMagic;
  snap.version = kHibernateSnapshotVersion;
  const auto &ac = area_ctx_state();
  const auto &sc = shortcuts_state();

  snap.wallpaper_is_day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  snap.dock_configured = sc.dock_configured;
  snap.has_remote = has_effective_remote_available();
  snap.has_cameras = has_effective_cameras_available();
  const size_t dcnt = std::min<size_t>(sc.dock_items.size(), kHibernateDockSlots);
  snap.dock_count = static_cast<uint16_t>(dcnt);
  for (size_t i = 0; i < dcnt; ++i) {
    pack_snapshot_shortcut_slot(sc.dock_items[i], snap.dock_slots[i]);
  }
  snap.pinned_total = sc.live_received
                          ? static_cast<uint16_t>(std::min<size_t>(sc.pinned_items.size(), ShortcutsState::kMaxPinnedItems))
                          : sc.cold_pinned_total;
  if (!sc.pinned_items.empty()) {
    const int grid_cols = tile_grid_cols_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                             LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                                             LATTER_IS_STATIONARY != 0);
    const int grid_rows = tile_grid_rows_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                             LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                                             LATTER_IS_STATIONARY != 0);
    TileGridPlacement *placements = pinned_grid_placements_scratch();
    int8_t page_sources[kTileGridMaxLogicalPages]{};
    const auto layout_res = resolve_pinned_grid_layout(
        sc, grid_cols, grid_rows, placements, static_cast<int>(ShortcutsState::kMaxPinnedItems),
        page_sources, kTileGridMaxLogicalPages);
    size_t packed = 0U;
    for (int i = 0; i < layout_res.placement_count && packed < kHibernatePinnedPage1Slots; ++i) {
      const auto &pl = placements[static_cast<size_t>(i)];
      if (pl.visual_page != 0) continue;
      if (pl.item_index < 0 || static_cast<size_t>(pl.item_index) >= sc.pinned_items.size()) continue;
      pack_snapshot_shortcut_slot(sc.pinned_items[static_cast<size_t>(pl.item_index)],
                                  snap.pinned_page1[packed++],
                                  pl.col, pl.row, pl.col_span, pl.row_span);
    }
    const std::string_view pg0_title = resolve_pinned_page_title(sc, static_cast<int>(page_sources[0]));
    if (!pg0_title.empty()) {
      copy_bounded_cstr(snap.pinned_page0_title, pg0_title);
    }
  } else {
    const std::string_view pg0_title = resolve_pinned_page_title(sc, 0);
    if (!pg0_title.empty()) {
      copy_bounded_cstr(snap.pinned_page0_title, pg0_title);
    }
  }

  copy_bounded_cstr(snap.area_name, ac.area_name);
  copy_bounded_cstr(snap.area_icon, ac.area_icon);
  const auto &tz_st = hydrated_timezone_state();
  if (tz_override != nullptr) {
    snap.parsed_tz = *tz_override;
    snap.has_parsed_tz = true;
  } else {
#if LATTER_HAS_ESP_TIMEZONE
    const auto live_tz = snapshot_tz_from_esphome(esphome::time::get_global_tz());
    if (tz_st.synced_live || live_tz.std_offset_seconds != 0 || live_tz.dst_offset_seconds != 0 ||
        live_tz.has_dst()) {
      snap.parsed_tz = live_tz;
      snap.has_parsed_tz = true;
    } else if (tz_st.has_value) {
      snap.parsed_tz = tz_st.tz;
      snap.has_parsed_tz = true;
    }
#else
    if (tz_st.has_value) {
      snap.parsed_tz = tz_st.tz;
      snap.has_parsed_tz = true;
    }
#endif
  }

  auto &sync = hibernate_snapshot_sync_state();
  const uint32_t snap_hash = hash_hibernate_snapshot(snap);
  if (sync.has_saved_hash && sync.saved_hash == snap_hash) {
    sync.dirty = false;
    return true;
  }
#if LATTER_HAS_ESP_PREFS
  if (esphome::global_preferences == nullptr) return false;
  auto &pref = hibernate_snapshot_handle();
  const bool ok = pref.save(&snap) && pref.sync();
  if (ok) {
    sync.has_saved_hash = true;
    sync.saved_hash = snap_hash;
    sync.dirty = false;
    sync.write_count++;
    if (out_written != nullptr) *out_written = true;
  }
  return ok;
#else
  auto &store = host_hibernate_snapshot_store();
  store.blob = snap;
  store.has_saved = true;
  sync.has_saved_hash = true;
  sync.saved_hash = snap_hash;
  sync.dirty = false;
  sync.write_count++;
  if (out_written != nullptr) *out_written = true;
  return true;
#endif
}

inline bool tick_hibernate_snapshot_flush(uint32_t now_ms, uint32_t debounce_ms = 10000U) {
  const auto &sync = hibernate_snapshot_sync_state();
  if (!sync.dirty) return false;
  if (static_cast<uint32_t>(now_ms - sync.dirty_since_ms) < debounce_ms) return false;
  bool written = false;
  (void)save_hibernate_snapshot(nullptr, &written);
  return written;
}

inline bool load_hibernate_snapshot_if_cold() {
  auto snap_ptr = std::make_unique<HibernateSnapshot>();
  HibernateSnapshot &snap = *snap_ptr;
  std::memset(static_cast<void *>(&snap), 0, sizeof(HibernateSnapshot));
#if LATTER_HAS_ESP_PREFS
  if (esphome::global_preferences == nullptr) return false;
  if (!hibernate_snapshot_handle().load(&snap)) return false;
#else
  const auto &store = host_hibernate_snapshot_store();
  if (!store.has_saved) return false;
  snap = store.blob;
#endif
  if (snap.magic != kHibernateSnapshotMagic || snap.version != kHibernateSnapshotVersion) {
    return false;
  }
  snap.pinned_page0_title[sizeof(snap.pinned_page0_title) - 1] = '\0';
  snap.area_name[sizeof(snap.area_name) - 1] = '\0';
  snap.area_icon[sizeof(snap.area_icon) - 1] = '\0';
  {
    auto &sync = hibernate_snapshot_sync_state();
    sync.has_saved_hash = true;
    sync.saved_hash = hash_hibernate_snapshot(snap);
    sync.dirty = false;
  }

  if (snap.has_parsed_tz) {
    auto &tz_st = hydrated_timezone_state();
    tz_st.tz = snap.parsed_tz;
    tz_st.has_value = true;
#if LATTER_HAS_ESP_TIMEZONE && defined(ESP_PLATFORM) && !defined(LATTER_HOST_TEST)
    esphome::time::set_global_tz(esphome_tz_from_snapshot(snap.parsed_tz));
#endif
  }

  auto &sc = shortcuts_state();
  if (!sc.live_received && sc.epoch == 0U) {
    sc.cold_pinned_total = snap.pinned_total;
    if (snap.dock_configured && sc.dock_items.empty()) {
      sc.dock_configured = true;
      const size_t dcnt = std::min<size_t>(snap.dock_count, kHibernateDockSlots);
      for (size_t i = 0; i < dcnt; ++i) {
        ShortcutItem item{};
        if (unpack_snapshot_shortcut_slot(snap.dock_slots[i], item)) {
          sc.dock_items.push_back(std::move(item));
        }
      }
    }
    if (sc.pinned_items.empty() && snap.pinned_total > 0U) {
      for (size_t i = 0; i < kHibernatePinnedPage1Slots; ++i) {
        ShortcutItem item{};
        if (unpack_snapshot_shortcut_slot(snap.pinned_page1[i], item)) {
          sc.pinned_items.push_back(std::move(item));
        }
      }
    }
    if (sc.pinned_page_titles.empty() && snap.pinned_page0_title[0] != '\0') {
      sc.pinned_page_titles.push_back(PinnedPageTitle{0U, std::string(snap.pinned_page0_title)});
    }
  }

  auto &rem = remote_state();
  if (rem.catalog_epoch == 0U && !has_any_configured_remote()) {
    rem.cold_has_remote = snap.has_remote;
  }

  auto &cs = cameras_state();
  if (cs.catalog_epoch == 0U && count_configured_cameras(cs) == 0) {
    cs.cold_has_cameras = snap.has_cameras;
  }
  auto &ac = area_ctx_state();
  if (ac.area_name.empty() && snap.area_name[0] != '\0') {
    ac.area_name = snap.area_name;
    if (runtime_state().area.active_area_name.empty() ||
        runtime_state().area.active_area_name == "Area Control") {
      runtime_state().area.active_area_name = snap.area_name;
    }
  }
  if (ac.area_icon.empty() && snap.area_icon[0] != '\0') {
    ac.area_icon = snap.area_icon;
  }
  if (ac.media_epoch == 0U && ac.media_rev == 0U && ac.wallpaper_url.empty() && snap.wallpaper_is_day_night_sky) {
    ac.wallpaper_url = std::string(kDayNightSkyWallpaperUrl);
  }
  return true;
}


}  // namespace latter_core
