#if __has_include("state/state_nvs_snapshot.h")
#include "latter_tlv.h"
#include "state/state_nvs_snapshot.h"
#else
#include "../../include/latter_tlv.h"
#include "../../include/state/state_nvs_snapshot.h"
#endif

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
#include <nvs.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

namespace {

static constexpr uint8_t kHibFlagWallpaperSky   = 1U << 0;
static constexpr uint8_t kHibFlagDockConfigured = 1U << 1;
static constexpr uint8_t kHibFlagHasRemote      = 1U << 2;
static constexpr uint8_t kHibFlagHasCameras     = 1U << 3;
static constexpr size_t kHibTzRulesWireBytes    = 28U;
static constexpr size_t kHibSlotFixedBytes      = 10U;

struct DecodedHibernateData {
  bool wallpaper_is_day_night_sky = false;
  bool dock_configured = false;
  bool has_remote = false;
  bool has_cameras = false;
  bool has_tz = false;
  uint16_t pinned_total = 0U;
  std::string pinned_page0_title{};
  std::string area_name{};
  std::string area_icon{};
  SnapshotTimezoneInfo tz{};
  PsramVector<ShortcutItem> dock_items{};
  PsramVector<ShortcutItem> pinned_items{};
};

#ifndef USE_ESP32
std::vector<uint8_t> &host_hib_blob_storage() noexcept {
  static std::vector<uint8_t> blob{};
  return blob;
}
#endif

#if LATTER_HAS_ESP_TIMEZONE
SnapshotTimezoneInfo snapshot_tz_from_esphome(const esphome::time::ParsedTimezone &src) noexcept {
  SnapshotTimezoneInfo dst{};
  dst.std_offset_seconds = src.std_offset_seconds;
  dst.dst_offset_seconds = src.dst_offset_seconds;
  dst.dst_start = {src.dst_start.time_seconds, src.dst_start.day, static_cast<uint8_t>(src.dst_start.type),
                   src.dst_start.month, src.dst_start.week, src.dst_start.day_of_week};
  dst.dst_end = {src.dst_end.time_seconds, src.dst_end.day, static_cast<uint8_t>(src.dst_end.type),
                 src.dst_end.month, src.dst_end.week, src.dst_end.day_of_week};
  return dst;
}

#if defined(USE_ESP32) && LATTER_HAS_ESP_TIMEZONE
esphome::time::ParsedTimezone esphome_tz_from_snapshot(const SnapshotTimezoneInfo &src) noexcept {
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
#endif

std::string truncate_utf8_bytes(std::string_view sv, size_t max_bytes) {
  if (sv.size() <= max_bytes) return std::string(sv);
  size_t n = max_bytes;
  while (n > 0U && (static_cast<uint8_t>(sv[n]) & 0xC0U) == 0x80U) {
    --n;
  }
  return std::string(sv.substr(0, n));
}

void append_len_str(std::vector<uint8_t> &out, std::string_view sv, size_t max_bytes) {
  const std::string bounded = truncate_utf8_bytes(sv, max_bytes);
  const uint8_t n = static_cast<uint8_t>(std::min<size_t>(bounded.size(), 255U));
  out.push_back(n);
  if (n > 0U) {
    out.insert(out.end(), bounded.data(), bounded.data() + n);
  }
}

bool read_len_str(const uint8_t *buf, size_t len, size_t &pos, std::string &out) {
  if (pos >= len) return false;
  const uint8_t n = buf[pos++];
  if (len - pos < static_cast<size_t>(n)) return false;
  out.assign(reinterpret_cast<const char *>(buf + pos), n);
  pos += n;
  return true;
}

// Compact variable-length binary slot format (no wasted zero padding for empty slots):
// [kind:u8][flags:u8][route_or_page:u8][col:i8][row:i8][col_span:u8][row_span:u8][r:u8][g:u8][b:u8]
// [icon_len:u8][icon...][label_len:u8][label...][target_len:u8][target...][action_len:u8][action...]
bool pack_slot_bytes(const ShortcutItem &src,
                     std::vector<uint8_t> &out,
                     int8_t resolved_col = -1,
                     int8_t resolved_row = -1,
                     uint8_t resolved_col_span = 1U,
                     uint8_t resolved_row_span = 1U) {
  out.clear();
  uint8_t kind = 0U;
  uint8_t route_or_page = 0U;
  if (src.kind == ShortcutKind::PAGE) {
    if (src.page_target < 0 || src.page_target >= kTileGridMaxLogicalPages) return false;
    kind = 3U;
    route_or_page = static_cast<uint8_t>(src.page_target);
  } else if (src.kind == ShortcutKind::ENTITY) {
    if (src.target.empty() || src.action.empty()) return false;
    kind = 2U;
  } else {
    kind = 1U;
    route_or_page = static_cast<uint8_t>(src.route_id);
  }

  const uint8_t confirm_bit = (src.kind == ShortcutKind::ENTITY && src.confirm) ? 0x01U : 0x00U;
  const uint8_t inv_bit = (src.badge_style == ShortcutBadgeStyle::INVERTED) ? 0x02U : 0x00U;
  const uint8_t acc_bits = static_cast<uint8_t>((static_cast<uint8_t>(src.accent) & 0x07U) << 4U);
  const uint8_t flags = static_cast<uint8_t>(confirm_bit | inv_bit | acc_bits);

  const bool placed = (resolved_col >= 0 && resolved_col < kTileGridMaxCols &&
                       resolved_row >= 0 && resolved_row < kTileGridMaxRows);
  const int8_t col = placed ? resolved_col : static_cast<int8_t>(-1);
  const int8_t row = placed ? resolved_row : static_cast<int8_t>(-1);
  const uint8_t cspan = static_cast<uint8_t>(std::clamp(static_cast<int>(resolved_col_span), 1, kTileGridMaxCols));
  const uint8_t rspan = static_cast<uint8_t>(std::clamp(static_cast<int>(resolved_row_span), 1, kTileGridMaxRows));

  uint8_t cr = 0U, cg = 0U, cb = 0U;
  if (src.accent == ShortcutAccent::CUSTOM) {
    cr = static_cast<uint8_t>((src.custom_accent_rgb >> 16U) & 0xFFU);
    cg = static_cast<uint8_t>((src.custom_accent_rgb >> 8U) & 0xFFU);
    cb = static_cast<uint8_t>(src.custom_accent_rgb & 0xFFU);
  }

  out.reserve(64U);
  out.push_back(kind);
  out.push_back(flags);
  out.push_back(route_or_page);
  out.push_back(static_cast<uint8_t>(col));
  out.push_back(static_cast<uint8_t>(row));
  out.push_back(cspan);
  out.push_back(rspan);
  out.push_back(cr);
  out.push_back(cg);
  out.push_back(cb);

  std::string_view slug(src.icon);
  if (slug.rfind("mdi:", 0) == 0) slug.remove_prefix(4);
  append_len_str(out, slug, 31U);
  append_len_str(out, src.label, kHibernateLabelMaxBytes - 1U);
  if (src.kind == ShortcutKind::ENTITY) {
    append_len_str(out, src.target, 63U);
    append_len_str(out, src.action, 19U);
  } else {
    out.push_back(0U);
    out.push_back(0U);
  }
  return true;
}

bool unpack_slot_bytes(const uint8_t *buf, size_t len, ShortcutItem &dst) {
  if (buf == nullptr || len < kHibSlotFixedBytes + 4U) return false;
  const uint8_t kind = buf[0];
  if (kind != 1U && kind != 2U && kind != 3U) return false;
  const uint8_t flags = buf[1];
  const uint8_t route_or_page = buf[2];
  const int8_t raw_col = static_cast<int8_t>(buf[3]);
  const int8_t raw_row = static_cast<int8_t>(buf[4]);
  const uint8_t cspan = static_cast<uint8_t>(std::clamp(static_cast<int>(buf[5]), 1, kTileGridMaxCols));
  const uint8_t rspan = static_cast<uint8_t>(std::clamp(static_cast<int>(buf[6]), 1, kTileGridMaxRows));
  const uint8_t cr = buf[7], cg = buf[8], cb = buf[9];

  size_t pos = kHibSlotFixedBytes;
  std::string slug, lbl, tgt, act;
  if (!read_len_str(buf, len, pos, slug) ||
      !read_len_str(buf, len, pos, lbl) ||
      !read_len_str(buf, len, pos, tgt) ||
      !read_len_str(buf, len, pos, act)) {
    return false;
  }

  dst = ShortcutItem{};
  const ShortcutBadgeStyle badge =
      ((flags & 0x02U) != 0U) ? ShortcutBadgeStyle::INVERTED : ShortcutBadgeStyle::GLASS;
  const uint8_t raw_acc = static_cast<uint8_t>((flags >> 4U) & 0x07U);
  const ShortcutAccent acc =
      (raw_acc <= static_cast<uint8_t>(ShortcutAccent::CUSTOM))
          ? static_cast<ShortcutAccent>(raw_acc)
          : ShortcutAccent::DEFAULT;
  const uint32_t custom_rgb =
      (acc == ShortcutAccent::CUSTOM)
          ? ((static_cast<uint32_t>(cr) << 16U) | (static_cast<uint32_t>(cg) << 8U) | static_cast<uint32_t>(cb))
          : 0U;

  const bool placed = (raw_col >= 0 && raw_col < kTileGridMaxCols && raw_row >= 0 && raw_row < kTileGridMaxRows);
  dst.badge_style = badge;
  dst.accent = acc;
  dst.custom_accent_rgb = custom_rgb;
  dst.icon = slug.empty() ? "" : ("mdi:" + slug);
  dst.page = placed ? static_cast<int8_t>(0) : static_cast<int8_t>(-1);
  dst.col = placed ? raw_col : static_cast<int8_t>(-1);
  dst.row = placed ? raw_row : static_cast<int8_t>(-1);
  dst.col_span = cspan;
  dst.row_span = rspan;
  dst.state = -1;  // Additive-only cold boot (D-085): neutral until live HA sync arrives.

  if (kind == 1U) {
    const auto rid = static_cast<RouteId>(route_or_page);
    if (rid == RouteId::SETTINGS_ROOT) {
      dst.kind = ShortcutKind::ROUTE;
      dst.route_id = RouteId::SETTINGS_ROOT;
      dst.target = "app:settings";
      dst.label = lbl.empty() ? "Settings" : std::move(lbl);
      return true;
    }
    const auto *spec = shortcut_route_spec(rid);
    if (spec == nullptr) return false;
    dst.kind = ShortcutKind::ROUTE;
    dst.route_id = rid;
    dst.target = spec->token;
    dst.label = lbl.empty() ? std::string(spec->label) : std::move(lbl);
    return true;
  }

  if (kind == 3U) {
    if (route_or_page >= static_cast<uint8_t>(kTileGridMaxLogicalPages)) return false;
    const int pg = static_cast<int>(route_or_page);
    dst.kind = ShortcutKind::PAGE;
    dst.route_id = RouteId::NONE;
    dst.page_target = static_cast<int8_t>(pg);
    dst.target = std::to_string(pg);
    dst.label = lbl.empty() ? ("Page " + std::to_string(pg + 1)) : std::move(lbl);
    return true;
  }

  if (tgt.empty() || act.empty()) return false;
  dst.kind = ShortcutKind::ENTITY;
  dst.route_id = RouteId::NONE;
  dst.target = std::move(tgt);
  dst.action = std::move(act);
  dst.label = lbl.empty() ? dst.target : std::move(lbl);
  dst.confirm = ((flags & 0x01U) != 0U);
  return true;
}

void encode_tz_rules_bytes(const SnapshotTimezoneInfo &tz, uint8_t out[kHibTzRulesWireBytes]) noexcept {
  tlv_write_u32_le(out + 0, static_cast<uint32_t>(tz.std_offset_seconds));
  tlv_write_u32_le(out + 4, static_cast<uint32_t>(tz.dst_offset_seconds));
  tlv_write_u32_le(out + 8, static_cast<uint32_t>(tz.dst_start.time_seconds));
  tlv_write_u16_le(out + 12, tz.dst_start.day);
  out[14] = tz.dst_start.type;
  out[15] = tz.dst_start.month;
  out[16] = tz.dst_start.week;
  out[17] = tz.dst_start.day_of_week;
  tlv_write_u32_le(out + 18, static_cast<uint32_t>(tz.dst_end.time_seconds));
  tlv_write_u16_le(out + 22, tz.dst_end.day);
  out[24] = tz.dst_end.type;
  out[25] = tz.dst_end.month;
  out[26] = tz.dst_end.week;
  out[27] = tz.dst_end.day_of_week;
}

bool decode_tz_rules_bytes(const uint8_t *val, uint16_t len, SnapshotTimezoneInfo &tz) noexcept {
  if (len != kHibTzRulesWireBytes) return false;
  tz.std_offset_seconds = tlv_read_i32_le(val + 0);
  tz.dst_offset_seconds = tlv_read_i32_le(val + 4);
  tz.dst_start.time_seconds = tlv_read_i32_le(val + 8);
  tz.dst_start.day = tlv_read_u16_le(val + 12);
  tz.dst_start.type = val[14];
  tz.dst_start.month = val[15];
  tz.dst_start.week = val[16];
  tz.dst_start.day_of_week = val[17];
  tz.dst_end.time_seconds = tlv_read_i32_le(val + 18);
  tz.dst_end.day = tlv_read_u16_le(val + 22);
  tz.dst_end.type = val[24];
  tz.dst_end.month = val[25];
  tz.dst_end.week = val[26];
  tz.dst_end.day_of_week = val[27];
  return true;
}

bool decode_hibernate_tlv(const void *buf, size_t len, DecodedHibernateData &out) {
  if (buf == nullptr || len < kTlvHeaderBytes || len > kHibernateSnapshotMaxBlobBytes) {
    return false;
  }
  TlvReader reader(buf, len);
  if (!reader.validate_header(kHibernateSnapshotMagic, kHibernateSnapshotVersion)) {
    return false;
  }
  out = DecodedHibernateData{};
  uint16_t tag = 0U;
  const uint8_t *val = nullptr;
  uint16_t vlen = 0U;
  while (reader.next(tag, val, vlen)) {
    switch (static_cast<HibernateTlvTag>(tag)) {
      case HibernateTlvTag::FLAGS_U8:
        if (vlen != 1U) return false;
        out.wallpaper_is_day_night_sky = (val[0] & kHibFlagWallpaperSky) != 0U;
        out.dock_configured = (val[0] & kHibFlagDockConfigured) != 0U;
        out.has_remote = (val[0] & kHibFlagHasRemote) != 0U;
        out.has_cameras = (val[0] & kHibFlagHasCameras) != 0U;
        break;
      case HibernateTlvTag::PINNED_TOTAL_U16:
        if (vlen != 2U) return false;
        out.pinned_total = tlv_read_u16_le(val);
        break;
      case HibernateTlvTag::PINNED_PAGE0_TITLE:
        out.pinned_page0_title = truncate_utf8_bytes(
            std::string_view(reinterpret_cast<const char *>(val), vlen), kHibernateLabelMaxBytes - 1U);
        break;
      case HibernateTlvTag::AREA_NAME:
        out.area_name = truncate_utf8_bytes(
            std::string_view(reinterpret_cast<const char *>(val), vlen), kHibernateAreaNameMaxBytes);
        break;
      case HibernateTlvTag::AREA_ICON:
        out.area_icon = truncate_utf8_bytes(
            std::string_view(reinterpret_cast<const char *>(val), vlen), kHibernateAreaIconMaxBytes);
        break;
      case HibernateTlvTag::TIMEZONE_RULES:
        if (!decode_tz_rules_bytes(val, vlen, out.tz)) return false;
        out.has_tz = true;
        break;
      case HibernateTlvTag::TIMEZONE_POSIX:
        out.tz.posix_tz = truncate_utf8_bytes(
            std::string_view(reinterpret_cast<const char *>(val), vlen), kHibernatePosixTzMaxBytes);
        out.has_tz = true;
        break;
      case HibernateTlvTag::DOCK_SLOT:
        if (out.dock_items.size() < kHibernateDockSlots) {
          ShortcutItem item{};
          if (unpack_slot_bytes(val, vlen, item)) {
            out.dock_items.push_back(std::move(item));
          }
        }
        break;
      case HibernateTlvTag::PINNED_SLOT:
        if (out.pinned_items.size() < kHibernatePinnedPage1Slots) {
          ShortcutItem item{};
          if (unpack_slot_bytes(val, vlen, item)) {
            out.pinned_items.push_back(std::move(item));
          }
        }
        break;
      default:
        // Forward-compatibility: skip unknown tags from newer firmware snapshots.
        break;
    }
  }
  return reader.ok();
}

}  // namespace

HydratedTimezoneState &hydrated_timezone_state() noexcept {
  static HydratedTimezoneState st{};
  return st;
}

HibernateSnapshotSyncState &hibernate_snapshot_sync_state() noexcept {
  static HibernateSnapshotSyncState st{};
  return st;
}

#ifndef USE_ESP32
std::vector<uint8_t> &host_hibernate_snapshot_blob() noexcept {
  return host_hib_blob_storage();
}
#endif

void schedule_hibernate_snapshot_save(uint32_t now_ms) noexcept {
  auto &sync = hibernate_snapshot_sync_state();
  sync.dirty = true;
  sync.dirty_since_ms = now_ms;
}

void note_global_tz_synced(uint32_t now_ms) noexcept {
  auto &tz_st = hydrated_timezone_state();
  tz_st.synced_live = true;
#if LATTER_HAS_ESP_TIMEZONE
  tz_st.tz = snapshot_tz_from_esphome(esphome::time::get_global_tz());
  tz_st.has_value = true;
#endif
  schedule_hibernate_snapshot_save(now_ms);
}

void reset_hibernate_snapshot_for_test() {
#ifndef USE_ESP32
  host_hib_blob_storage().clear();
#endif
  hibernate_snapshot_sync_state() = HibernateSnapshotSyncState{};
  hydrated_timezone_state() = HydratedTimezoneState{};
}

std::vector<uint8_t> encode_hibernate_snapshot_tlv(const SnapshotTimezoneInfo *tz_override) {
  std::vector<uint8_t> blob;
  blob.reserve(512U);
  TlvWriter w(blob);
  w.begin(kHibernateSnapshotMagic, kHibernateSnapshotVersion, 0U);

  const auto &ac = area_ctx_state();
  const auto &sc = shortcuts_state();

  uint8_t flags = 0U;
  if (is_day_night_sky_wallpaper_url(ac.wallpaper_url)) flags |= kHibFlagWallpaperSky;
  if (sc.dock_configured) flags |= kHibFlagDockConfigured;
  if (has_effective_remote_available()) flags |= kHibFlagHasRemote;
  if (has_effective_cameras_available()) flags |= kHibFlagHasCameras;
  w.put_u8(static_cast<uint16_t>(HibernateTlvTag::FLAGS_U8), flags);

  const uint16_t pinned_total =
      sc.live_received
          ? static_cast<uint16_t>(std::min<size_t>(sc.pinned_items.size(), ShortcutsState::kMaxPinnedItems))
          : sc.cold_pinned_total;
  w.put_u16(static_cast<uint16_t>(HibernateTlvTag::PINNED_TOTAL_U16), pinned_total);

  std::string pg0_title;
  std::vector<uint8_t> slot_buf;

  // Dock slots
  const size_t dcnt = std::min<size_t>(sc.dock_items.size(), kHibernateDockSlots);
  for (size_t i = 0U; i < dcnt; ++i) {
    if (pack_slot_bytes(sc.dock_items[i], slot_buf)) {
      w.put_bytes(static_cast<uint16_t>(HibernateTlvTag::DOCK_SLOT), slot_buf.data(), slot_buf.size());
    }
  }

  // Page-0 pinned slots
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
      if (pack_slot_bytes(sc.pinned_items[static_cast<size_t>(pl.item_index)], slot_buf,
                          pl.col, pl.row, pl.col_span, pl.row_span)) {
        w.put_bytes(static_cast<uint16_t>(HibernateTlvTag::PINNED_SLOT), slot_buf.data(), slot_buf.size());
        ++packed;
      }
    }
    pg0_title = std::string(resolve_pinned_page_title(sc, static_cast<int>(page_sources[0])));
  } else {
    pg0_title = std::string(resolve_pinned_page_title(sc, 0));
  }

  if (!pg0_title.empty()) {
    w.put_str(static_cast<uint16_t>(HibernateTlvTag::PINNED_PAGE0_TITLE),
              truncate_utf8_bytes(pg0_title, kHibernateLabelMaxBytes - 1U));
  }
  if (!ac.area_name.empty()) {
    w.put_str(static_cast<uint16_t>(HibernateTlvTag::AREA_NAME),
              truncate_utf8_bytes(ac.area_name, kHibernateAreaNameMaxBytes));
  }
  if (!ac.area_icon.empty()) {
    w.put_str(static_cast<uint16_t>(HibernateTlvTag::AREA_ICON),
              truncate_utf8_bytes(ac.area_icon, kHibernateAreaIconMaxBytes));
  }

  // Semantic timezone (explicit wire fields + optional POSIX TZ string — zero binary struct mirror)
  bool has_tz = false;
  SnapshotTimezoneInfo tz{};
  const auto &tz_st = hydrated_timezone_state();
  if (tz_override != nullptr) {
    tz = *tz_override;
    has_tz = true;
  } else {
#if LATTER_HAS_ESP_TIMEZONE
    const auto live_tz = snapshot_tz_from_esphome(esphome::time::get_global_tz());
    if (tz_st.synced_live || live_tz.std_offset_seconds != 0 || live_tz.dst_offset_seconds != 0 ||
        live_tz.has_dst()) {
      tz = live_tz;
      if (tz.posix_tz.empty() && !tz_st.tz.posix_tz.empty()) {
        tz.posix_tz = tz_st.tz.posix_tz;
      }
      has_tz = true;
    } else if (tz_st.has_value) {
      tz = tz_st.tz;
      has_tz = true;
    }
#else
    if (tz_st.has_value) {
      tz = tz_st.tz;
      has_tz = true;
    }
#endif
  }

  if (has_tz) {
    uint8_t tz_bytes[kHibTzRulesWireBytes];
    encode_tz_rules_bytes(tz, tz_bytes);
    w.put_bytes(static_cast<uint16_t>(HibernateTlvTag::TIMEZONE_RULES), tz_bytes, sizeof(tz_bytes));
    if (!tz.posix_tz.empty()) {
      w.put_str(static_cast<uint16_t>(HibernateTlvTag::TIMEZONE_POSIX),
                truncate_utf8_bytes(tz.posix_tz, kHibernatePosixTzMaxBytes));
    }
  }

  w.finalize();
  return blob;
}

bool save_hibernate_snapshot(const SnapshotTimezoneInfo *tz_override, bool *out_written) {
  if (out_written != nullptr) *out_written = false;
  const std::vector<uint8_t> blob = encode_hibernate_snapshot_tlv(tz_override);
  if (blob.size() < kTlvHeaderBytes || blob.size() > kHibernateSnapshotMaxBlobBytes) {
    return false;
  }
  const uint32_t crc = tlv_read_u32_le(blob.data() + 8);
  auto &sync = hibernate_snapshot_sync_state();
  if (sync.has_saved && sync.saved_crc == crc && sync.saved_len == blob.size()) {
    sync.dirty = false;
    return true;
  }

#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READWRITE, &nvs) != ESP_OK) return false;
  esp_err_t err = nvs_set_blob(nvs, kHibernateSnapshotNvsKey, blob.data(), blob.size());
  if (err == ESP_OK) {
    err = nvs_commit(nvs);
  }
  nvs_close(nvs);
  if (err != ESP_OK) return false;
#else
  host_hib_blob_storage() = blob;
#endif
  sync.has_saved = true;
  sync.saved_crc = crc;
  sync.saved_len = blob.size();
  sync.dirty = false;
  sync.write_count++;
  if (out_written != nullptr) *out_written = true;
  return true;
}

bool tick_hibernate_snapshot_flush(uint32_t now_ms, uint32_t debounce_ms) {
  const auto &sync = hibernate_snapshot_sync_state();
  if (!sync.dirty) return false;
  if (static_cast<uint32_t>(now_ms - sync.dirty_since_ms) < debounce_ms) return false;
  bool written = false;
  (void)save_hibernate_snapshot(nullptr, &written);
  return written;
}

bool load_hibernate_snapshot_from_buffer(const void *buf, size_t len) {
  DecodedHibernateData snap{};
  if (!decode_hibernate_tlv(buf, len, snap)) {
    return false;
  }
  {
    auto &sync = hibernate_snapshot_sync_state();
    sync.has_saved = true;
    sync.saved_crc = tlv_read_u32_le(static_cast<const uint8_t *>(buf) + 8);
    sync.saved_len = len;
    sync.dirty = false;
  }

  if (snap.has_tz) {
    auto &tz_st = hydrated_timezone_state();
    tz_st.tz = snap.tz;
    tz_st.has_value = true;
#if LATTER_HAS_ESP_TIMEZONE && defined(ESP_PLATFORM) && !defined(LATTER_HOST_TEST)
    esphome::time::set_global_tz(esphome_tz_from_snapshot(snap.tz));
#endif
  }

  auto &sc = shortcuts_state();
  if (!sc.live_received && sc.epoch == 0U) {
    sc.cold_pinned_total = snap.pinned_total;
    if (snap.dock_configured && sc.dock_items.empty()) {
      sc.dock_configured = true;
      sc.dock_items = std::move(snap.dock_items);
    }
    if (sc.pinned_items.empty() && snap.pinned_total > 0U) {
      sc.pinned_items = std::move(snap.pinned_items);
    }
    if (sc.pinned_page_titles.empty() && !snap.pinned_page0_title.empty()) {
      sc.pinned_page_titles.push_back(PinnedPageTitle{0U, std::string_view(snap.pinned_page0_title)});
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
  if (ac.area_name.empty() && !snap.area_name.empty()) {
    ac.area_name = snap.area_name;
    if (runtime_state().area.active_area_name.empty() ||
        runtime_state().area.active_area_name == "Area Control") {
      runtime_state().area.active_area_name = snap.area_name;
    }
  }
  if (ac.area_icon.empty() && !snap.area_icon.empty()) {
    ac.area_icon = snap.area_icon;
  }
  if (ac.media_epoch == 0U && ac.media_rev == 0U && ac.wallpaper_url.empty() &&
      snap.wallpaper_is_day_night_sky) {
    ac.wallpaper_url = std::string(kDayNightSkyWallpaperUrl);
  }
  return true;
}

bool load_hibernate_snapshot_if_cold() {
#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READONLY, &nvs) != ESP_OK) return false;
  size_t required_size = 0U;
  const esp_err_t sz_err = nvs_get_blob(nvs, kHibernateSnapshotNvsKey, nullptr, &required_size);
  std::vector<uint8_t> raw;
  bool read_ok = false;
  if (sz_err == ESP_OK && required_size >= kTlvHeaderBytes && required_size <= kHibernateSnapshotMaxBlobBytes) {
    raw.resize(required_size);
    size_t read_len = required_size;
    read_ok = (nvs_get_blob(nvs, kHibernateSnapshotNvsKey, raw.data(), &read_len) == ESP_OK &&
               read_len == required_size);
  }
  nvs_close(nvs);
  if (!read_ok) return false;
  return load_hibernate_snapshot_from_buffer(raw.data(), raw.size());
#else
  const auto &blob = host_hib_blob_storage();
  if (blob.empty()) return false;
  return load_hibernate_snapshot_from_buffer(blob.data(), blob.size());
#endif
}

}  // namespace latter_core
