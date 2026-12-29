#pragma once

// ==============================================================================
// Latter Core: Versioned TLV Hibernate Cold-Boot Snapshot & Semantic Timezone
// (include/state/state_nvs_snapshot.h)
//
// Stores ONLY non-private cold-boot Frame #1 preview state (Dock/Pinned layout,
// Area name/icon, Day/Night Sky hint, Remote/Camera availability hints, and
// semantic timezone rules / optional POSIX TZ string via public APIs only — zero
// binary mirrors of ESPHome private structs, zero PIN/HMAC/credential fields).
// ==============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "state/device_runtime_state.h"

namespace latter_core {

static constexpr uint32_t kHibernateSnapshotMagic = 0x4C485456U;  // "LHTV"
static constexpr uint16_t kHibernateSnapshotVersion = 2U;
static constexpr const char *kHibernateSnapshotNvsKey = "hib_snap";
static constexpr size_t kHibernateSnapshotMaxBlobBytes = 3900U;
static constexpr size_t kHibernateDockSlots = 10U;
static constexpr size_t kHibernatePinnedPage1Slots = 12U;
static constexpr size_t kHibernateLabelMaxBytes = 28U;
static constexpr size_t kHibernateAreaNameMaxBytes = 47U;
static constexpr size_t kHibernateAreaIconMaxBytes = 31U;
static constexpr size_t kHibernatePosixTzMaxBytes = 64U;

static_assert(kHibernateSnapshotMaxBlobBytes <= 3900U,
              "HibernateSnapshot TLV cold-boot cache must fit inside one 4 KB NVS flash page.");
static_assert(kHibernateLabelMaxBytes >= static_cast<size_t>(kLimitShortcutLabelMaxChars) + 1U,
              "HibernateSnapshot label budget must fit kLimitShortcutLabelMaxChars + NUL.");

enum class HibernateTlvTag : uint16_t {
  FLAGS_U8 = 1U,
  PINNED_TOTAL_U16 = 2U,
  PINNED_PAGE0_TITLE = 3U,
  AREA_NAME = 4U,
  AREA_ICON = 5U,
  TIMEZONE_RULES = 6U,
  TIMEZONE_POSIX = 7U,
  DOCK_SLOT = 16U,
  PINNED_SLOT = 17U,
};

struct SnapshotDstRule {
  int32_t time_seconds = 0;
  uint16_t day = 0;
  uint8_t type = 0;
  uint8_t month = 0;
  uint8_t week = 0;
  uint8_t day_of_week = 0;

  constexpr bool operator==(const SnapshotDstRule &o) const noexcept = default;
};

struct SnapshotTimezoneInfo {
  int32_t std_offset_seconds = 0;
  int32_t dst_offset_seconds = 0;
  SnapshotDstRule dst_start{};
  SnapshotDstRule dst_end{};
  std::string posix_tz{};

  constexpr bool has_dst() const noexcept { return dst_start.type != 0U; }
  bool operator==(const SnapshotTimezoneInfo &o) const noexcept = default;
};

struct HydratedTimezoneState {
  bool has_value = false;
  bool synced_live = false;
  SnapshotTimezoneInfo tz{};
};

struct HibernateSnapshotSyncState {
  bool dirty = false;
  uint32_t dirty_since_ms = 0U;
  bool has_saved = false;
  uint32_t saved_crc = 0U;
  size_t saved_len = 0U;
  uint32_t write_count = 0U;
};

HydratedTimezoneState &hydrated_timezone_state() noexcept;
HibernateSnapshotSyncState &hibernate_snapshot_sync_state() noexcept;

void schedule_hibernate_snapshot_save(uint32_t now_ms) noexcept;
void note_global_tz_synced(uint32_t now_ms) noexcept;
void reset_hibernate_snapshot_for_test();

std::vector<uint8_t> encode_hibernate_snapshot_tlv(const SnapshotTimezoneInfo *tz_override = nullptr);
bool load_hibernate_snapshot_from_buffer(const void *buf, size_t len);
bool save_hibernate_snapshot(const SnapshotTimezoneInfo *tz_override = nullptr, bool *out_written = nullptr);
bool tick_hibernate_snapshot_flush(uint32_t now_ms, uint32_t debounce_ms = 10000U);
bool load_hibernate_snapshot_if_cold();

#ifndef USE_ESP32
std::vector<uint8_t> &host_hibernate_snapshot_blob() noexcept;
#endif

}  // namespace latter_core
