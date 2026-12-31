#if __has_include("latter_prefs_codec.h")
#include "hal_manifest.h"
#include "latter_prefs_codec.h"
#include "latter_tlv.h"
#include "state/device_runtime_state.h"
#else
#include "../../include/hal_manifest.h"
#include "../../include/latter_prefs_codec.h"
#include "../../include/latter_tlv.h"
#include "../../include/state/device_runtime_state.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef USE_ESP32
#include <nvs.h>
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

bool parse_area_ambient_light(std::string_view raw, int8_t &out_pct) {
  out_pct = -1;
  if (raw.empty()) return false;
  const size_t sep = raw.find('|');
  const std::string_view pct_sv = (sep == std::string_view::npos) ? raw : raw.substr(0, sep);
  if (pct_sv.empty()) return false;
  int parsed = 0;
  for (char ch : pct_sv) {
    if (ch < '0' || ch > '9') return false;
    parsed = parsed * 10 + (ch - '0');
    if (parsed > 100) return false;
  }
  out_pct = static_cast<int8_t>(parsed);
  return true;
}

std::string normalize_tools_items_csv(std::string_view sv) {
  std::string_view seen[6]{};
  int count = 0;
  size_t start = 0;
  while (start <= sv.size() && count < 6) {
    const size_t pos = sv.find(',', start);
    const std::string_view tok = trim_ascii_ws(
        (pos == std::string_view::npos) ? sv.substr(start) : sv.substr(start, pos - start));
    if (tools_subpage_for_token(tok) > 0) {
      bool dup = false;
      for (int i = 0; i < count; ++i) {
        if (seen[i] == tok) {
          dup = true;
          break;
        }
      }
      if (!dup) seen[count++] = tok;
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  if (count <= 0) return std::string(kDefaultToolsItems);
  std::string out;
  out.reserve(56);
  for (int i = 0; i < count; ++i) {
    if (i > 0) out.push_back(',');
    out.append(seen[i]);
  }
  return out;
}

std::string normalize_games_items_csv(std::string_view sv) {
  std::string_view seen[5]{};
  int count = 0;
  size_t start = 0;
  while (start <= sv.size() && count < 5) {
    const size_t pos = sv.find(',', start);
    const std::string_view tok = trim_ascii_ws(
        (pos == std::string_view::npos) ? sv.substr(start) : sv.substr(start, pos - start));
    if (game_id_for_token(tok) > 0) {
      bool dup = false;
      for (int i = 0; i < count; ++i) {
        if (seen[i] == tok) {
          dup = true;
          break;
        }
      }
      if (!dup) seen[count++] = tok;
    }
    if (pos == std::string_view::npos) break;
    start = pos + 1;
  }
  if (count <= 0) return std::string(kDefaultGamesItems);
  std::string out;
  out.reserve(64);
  for (int i = 0; i < count; ++i) {
    if (i > 0) out.push_back(',');
    out.append(seen[i]);
  }
  return out;
}

namespace {

struct PrefsNvsSyncState {
  bool has_saved{false};
  uint32_t saved_crc{0U};
  size_t saved_len{0U};
  uint32_t write_count{0U};
#ifndef USE_ESP32
  std::vector<uint8_t> host_blob{};
#endif
};

PrefsNvsSyncState &prefs_nvs_sync_state() noexcept {
  static PrefsNvsSyncState s{};
  return s;
}

template <typename T>
inline T &pref_member_mut(PersistedDevicePrefs &p, uint16_t offset) noexcept {
  return *reinterpret_cast<T *>(reinterpret_cast<uint8_t *>(&p) + offset);
}

template <typename T>
inline const T &pref_member_ref(const PersistedDevicePrefs &p, uint16_t offset) noexcept {
  return *reinterpret_cast<const T *>(reinterpret_cast<const uint8_t *>(&p) + offset);
}

inline char *pref_cstr_mut(PersistedDevicePrefs &p, uint16_t offset) noexcept {
  return reinterpret_cast<char *>(reinterpret_cast<uint8_t *>(&p) + offset);
}

inline const char *pref_cstr_ref(const PersistedDevicePrefs &p, uint16_t offset) noexcept {
  return reinterpret_cast<const char *>(reinterpret_cast<const uint8_t *>(&p) + offset);
}

inline std::string_view bounded_cstr_sv(const char *buf, size_t cap) noexcept {
  if (buf == nullptr || cap == 0U) return {};
  const void *nul = std::memchr(buf, '\0', cap);
  const size_t len = (nul != nullptr) ? static_cast<size_t>(static_cast<const char *>(nul) - buf) : (cap - 1U);
  return std::string_view(buf, len);
}

inline void write_bounded_cstr(char *dst, size_t cap, std::string_view sv) noexcept {
  if (dst == nullptr || cap == 0U) return;
  const size_t n = std::min(sv.size(), cap - 1U);
  if (n > 0U) std::memcpy(dst, sv.data(), n);
  dst[n] = '\0';
}

inline std::string normalize_pref_text(PrefTextNorm norm, std::string_view sv) {
  switch (norm) {
    case PrefTextNorm::WORLD_CLOCKS: return normalize_world_clocks_spec(sv);
    case PrefTextNorm::CLOCK_LABEL: return sanitize_clock_label(sv);
    case PrefTextNorm::TOOLS_CSV: return normalize_tools_items_csv(sv);
    case PrefTextNorm::GAMES_CSV: return normalize_games_items_csv(sv);
    case PrefTextNorm::NONE: break;
  }
  return std::string(sv);
}

inline uint8_t effective_num_value(const PrefCodecRow &row, uint8_t raw) noexcept {
  if ((row.flags & kPrefFlagSnapLookahead) != 0U) {
    return snap_calendar_lookahead_days(raw);
  }
  if ((row.flags & kPrefFlagZeroOr1To100) != 0U) {
    if (raw == 0U) return 0U;
    return (raw <= 100U) ? raw : 100U;
  }
  if (static_cast<int32_t>(raw) >= row.min_val && static_cast<int32_t>(raw) <= row.max_val) {
    return raw;
  }
  return static_cast<uint8_t>(row.default_int);
}

void encode_alarms_bytes(const PersistedDevicePrefs &p, uint8_t *out, size_t &out_len) noexcept {
  const uint8_t cnt = std::min<uint8_t>(p.alarm_count, kMaxAlarms);
  out[0] = cnt;
  for (uint8_t i = 0U; i < cnt; ++i) {
    const size_t base = 1U + static_cast<size_t>(i) * 4U;
    out[base + 0U] = p.alarms[i].hour;
    out[base + 1U] = p.alarms[i].minute;
    out[base + 2U] = p.alarms[i].enabled ? 1U : 0U;
    out[base + 3U] = p.alarms[i].recurrence;
  }
  out_len = 1U + static_cast<size_t>(cnt) * 4U;
}

bool decode_alarms_bytes(const uint8_t *val, uint16_t len, PersistedDevicePrefs &out) noexcept {
  if (len < 1U) return false;
  const uint8_t cnt = val[0];
  if (cnt > kMaxAlarms) {
    out.alarm_count = 2U;
    return true;
  }
  if (len != static_cast<uint16_t>(1U + static_cast<size_t>(cnt) * 4U)) return false;
  out.alarm_count = cnt;
  for (uint8_t i = 0U; i < cnt; ++i) {
    const size_t base = 1U + static_cast<size_t>(i) * 4U;
    out.alarms[i].hour = (val[base + 0U] <= 23U) ? val[base + 0U] : 7U;
    out.alarms[i].minute = (val[base + 1U] <= 59U) ? val[base + 1U] : 0U;
    out.alarms[i].enabled = (val[base + 2U] != 0U);
    out.alarms[i].recurrence = (val[base + 3U] <= 3U) ? val[base + 3U] : 0U;
  }
  return true;
}

bool apply_internal_tlv_tag(uint16_t tag, const uint8_t *val, uint16_t len,
                            PersistedDevicePrefs &loaded) noexcept {
  switch (static_cast<NvsPrefTag>(tag)) {
    case NvsPrefTag::DEFAULTS_SEEDED:
      if (len != 1U) return false;
      loaded.defaults_seeded = (val[0] != 0U);
      return true;
    case NvsPrefTag::PREFS_SEQ:
      if (len != 4U) return false;
      loaded.prefs_seq = tlv_read_u32_le(val);
      return true;
    case NvsPrefTag::DIRTY_MASK:
      if (len != 32U) return false;
      for (size_t w = 0; w < 4U; ++w) {
        loaded.dirty_mask.words[w] = tlv_read_u64_le(val + w * 8U);
      }
      return true;
    case NvsPrefTag::SPEAKER_VOLUME_PCT:
      if (len != 1U) return false;
      loaded.speaker_volume_pct = val[0];
      return true;
    default:
      return false;
  }
}

bool is_internal_only_tag(uint16_t tag) noexcept {
  switch (static_cast<NvsPrefTag>(tag)) {
    case NvsPrefTag::DEFAULTS_SEEDED:
    case NvsPrefTag::PREFS_SEQ:
    case NvsPrefTag::DIRTY_MASK:
    case NvsPrefTag::SPEAKER_VOLUME_PCT:
      return true;
    default:
      return false;
  }
}

bool apply_codec_row_tlv(const PrefCodecRow &row, const uint8_t *val, uint16_t len,
                         PersistedDevicePrefs &loaded) noexcept {
  switch (row.kind) {
    case PrefCodecKind::ENUM_U8:
    case PrefCodecKind::NUM_U8:
      if (len != 1U) return false;
      pref_member_mut<uint8_t>(loaded, row.offset) = val[0];
      return true;
    case PrefCodecKind::BOOL:
      if (len != 1U) return false;
      pref_member_mut<bool>(loaded, row.offset) = (val[0] != 0U);
      return true;
    case PrefCodecKind::THEME_RGB:
      if (len != 4U) return false;
      pref_member_mut<uint32_t>(loaded, row.offset) = tlv_read_u32_le(val) & 0xFFFFFFU;
      return true;
    case PrefCodecKind::CSTR:
      write_bounded_cstr(pref_cstr_mut(loaded, row.offset), row.capacity,
                         std::string_view(reinterpret_cast<const char *>(val), len));
      return true;
    case PrefCodecKind::ALARMS:
      return decode_alarms_bytes(val, len, loaded);
  }
  return false;
}

}  // namespace

std::vector<uint8_t> encode_persisted_prefs_tlv(const PersistedDevicePrefs &p) {
  std::vector<uint8_t> out;
  out.reserve(768U);
  TlvWriter w(out);
  w.begin(kNvsPrefsTlvMagic, kNvsPrefsTlvFormatVersion, 0U);

  // Core metadata & non-PrefKey fields in ascending tag order
  w.put_bool(static_cast<uint16_t>(NvsPrefTag::DEFAULTS_SEEDED), p.defaults_seeded);
  w.put_u32(static_cast<uint16_t>(NvsPrefTag::PREFS_SEQ), p.prefs_seq);
  {
    uint8_t mask_bytes[32];
    for (size_t i = 0; i < 4U; ++i) {
      tlv_write_u64_le(mask_bytes + i * 8U, p.dirty_mask.words[i]);
    }
    w.put_bytes(static_cast<uint16_t>(NvsPrefTag::DIRTY_MASK), mask_bytes, sizeof(mask_bytes));
  }
  w.put_u8(static_cast<uint16_t>(NvsPrefTag::SPEAKER_VOLUME_PCT), p.speaker_volume_pct);

  // All 90 code-generated PrefKey entries
  for (const auto &row : kPrefCodecTable) {
    const uint16_t tag = static_cast<uint16_t>(row.tag);
    switch (row.kind) {
      case PrefCodecKind::ENUM_U8:
      case PrefCodecKind::NUM_U8:
        w.put_u8(tag, pref_member_ref<uint8_t>(p, row.offset));
        break;
      case PrefCodecKind::BOOL:
        w.put_bool(tag, pref_member_ref<bool>(p, row.offset));
        break;
      case PrefCodecKind::THEME_RGB:
        w.put_u32(tag, pref_member_ref<uint32_t>(p, row.offset) & 0xFFFFFFU);
        break;
      case PrefCodecKind::CSTR:
        w.put_str(tag, bounded_cstr_sv(pref_cstr_ref(p, row.offset), row.capacity));
        break;
      case PrefCodecKind::ALARMS: {
        uint8_t abuf[1U + static_cast<size_t>(kMaxAlarms) * 4U]{};
        size_t alen = 0U;
        encode_alarms_bytes(p, abuf, alen);
        w.put_bytes(tag, abuf, alen);
        break;
      }
    }
  }
  w.finalize();
  return out;
}

bool decode_persisted_prefs_tlv(const void *buf, size_t len, PersistedDevicePrefs &out) {
  if (buf == nullptr || len < kTlvHeaderBytes || len > kNvsPrefsMaxBlobBytes) {
    return false;
  }
  TlvReader reader(buf, len);
  if (!reader.validate_header(kNvsPrefsTlvMagic, kNvsPrefsTlvFormatVersion)) {
    return false;
  }

  // Seed hardware-trait defaults first so any pref added in a newer OTA gets sensible defaults
  // while preserving every setting stored in an older firmware's TLV blob.
  PersistedDevicePrefs loaded{};
  seed_hardware_sleep_defaults(loaded);

  uint16_t tag = 0U;
  const uint8_t *val = nullptr;
  uint16_t vlen = 0U;
  while (reader.next(tag, val, vlen)) {
    if (is_internal_only_tag(tag)) {
      if (!apply_internal_tlv_tag(tag, val, vlen, loaded)) return false;
      continue;
    }
    if (const PrefCodecRow *row = find_pref_codec_by_tag(tag)) {
      if (!apply_codec_row_tlv(*row, val, vlen, loaded)) return false;
      continue;
    }
    // Forward-compatibility: silently skip unknown tags from future firmware downgrades.
  }
  if (!reader.ok()) return false;

  if (loaded.alarm_count > kMaxAlarms) {
    loaded.alarm_count = 2U;
  }
  for (auto &a : loaded.alarms) {
    if (a.hour > 23U) a.hour = 7U;
    if (a.minute > 59U) a.minute = 0U;
    if (a.recurrence > 3U) a.recurrence = 0U;
  }
  clamp_prefs_to_capabilities(loaded);
  out = loaded;
  return true;
}

uint32_t hash_persisted_prefs(const PersistedDevicePrefs &p) noexcept {
  const std::vector<uint8_t> blob = encode_persisted_prefs_tlv(p);
  if (blob.size() < kTlvHeaderBytes) return 0U;
  // Combine deterministic TLV CRC-32 with encoded byte length; completely immune to C++ struct padding.
  return tlv_read_u32_le(blob.data() + 8) ^ (static_cast<uint32_t>(blob.size()) * 2654435761U);
}

uint32_t persisted_prefs_write_count() noexcept {
  return prefs_nvs_sync_state().write_count;
}

void reset_persisted_prefs_nvs_for_test() {
  prefs_nvs_sync_state() = PrefsNvsSyncState{};
}

bool load_persisted_prefs() {
  auto &st = device_prefs_state();
  auto &nvs_sync = prefs_nvs_sync_state();
  st.loaded = true;
  st.nvs_save_pending = false;
  nvs_sync.has_saved = false;
  nvs_sync.saved_crc = 0U;
  nvs_sync.saved_len = 0U;
#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READONLY, &nvs) == ESP_OK) {
    size_t required_size = 0U;
    const esp_err_t sz_err = nvs_get_blob(nvs, kPersistedPrefsNvsKey, nullptr, &required_size);
    bool ok = false;
    std::vector<uint8_t> raw;
    if (sz_err == ESP_OK && required_size >= kTlvHeaderBytes && required_size <= kNvsPrefsMaxBlobBytes) {
      raw.resize(required_size);
      size_t read_len = required_size;
      if (nvs_get_blob(nvs, kPersistedPrefsNvsKey, raw.data(), &read_len) == ESP_OK) {
        ok = decode_persisted_prefs_tlv(raw.data(), read_len, persisted_prefs());
      }
    }
    nvs_close(nvs);
    if (ok) {
      const std::vector<uint8_t> canon = encode_persisted_prefs_tlv(persisted_prefs());
      nvs_sync.has_saved = true;
      nvs_sync.saved_crc = tlv_read_u32_le(canon.data() + 8);
      nvs_sync.saved_len = canon.size();
      return true;
    }
  }
#else
  if (!nvs_sync.host_blob.empty() &&
      decode_persisted_prefs_tlv(nvs_sync.host_blob.data(), nvs_sync.host_blob.size(), persisted_prefs())) {
    const std::vector<uint8_t> canon = encode_persisted_prefs_tlv(persisted_prefs());
    nvs_sync.has_saved = true;
    nvs_sync.saved_crc = tlv_read_u32_le(canon.data() + 8);
    nvs_sync.saved_len = canon.size();
    return true;
  }
#endif
  persisted_prefs() = PersistedDevicePrefs{};
  seed_hardware_sleep_defaults(persisted_prefs());
  clamp_prefs_to_capabilities(persisted_prefs());
  return false;
}

void ensure_persisted_prefs_loaded() {
  if (!device_prefs_state().loaded) {
    load_persisted_prefs();
  }
}

bool save_persisted_prefs() {
  auto &p = persisted_prefs();
  auto &nvs_sync = prefs_nvs_sync_state();
  clamp_prefs_to_capabilities(p);
  device_prefs_state().nvs_save_pending = false;

  const std::vector<uint8_t> blob = encode_persisted_prefs_tlv(p);
  if (blob.size() < kTlvHeaderBytes || blob.size() > kNvsPrefsMaxBlobBytes) {
    return false;
  }
  const uint32_t crc = tlv_read_u32_le(blob.data() + 8);
  if (nvs_sync.has_saved && nvs_sync.saved_crc == crc && nvs_sync.saved_len == blob.size()) {
    return true;
  }
#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READWRITE, &nvs) != ESP_OK) return false;
  esp_err_t err = nvs_set_blob(nvs, kPersistedPrefsNvsKey, blob.data(), blob.size());
  if (err == ESP_OK) {
    err = nvs_commit(nvs);
  }
  nvs_close(nvs);
  if (err == ESP_OK) {
    nvs_sync.has_saved = true;
    nvs_sync.saved_crc = crc;
    nvs_sync.saved_len = blob.size();
    nvs_sync.write_count++;
    return true;
  }
  return false;
#else
  nvs_sync.host_blob = blob;
  nvs_sync.has_saved = true;
  nvs_sync.saved_crc = crc;
  nvs_sync.saved_len = blob.size();
  nvs_sync.write_count++;
  return true;
#endif
}

bool flush_persisted_prefs_if_dirty() {
  if (!device_prefs_state().nvs_save_pending) return false;
  return save_persisted_prefs();
}

bool tick_persisted_prefs_flush(uint32_t now_ms, uint32_t debounce_ms) {
  auto &st = device_prefs_state();
  if (!st.nvs_save_pending) return false;
  if (static_cast<uint32_t>(now_ms - st.nvs_dirty_since_ms) < debounce_ms) return false;
  return save_persisted_prefs();
}

#ifndef USE_ESP32
namespace {
struct HostPrivateNvsEntry {
  std::string key{};
  std::vector<uint8_t> blob{};
};
std::vector<HostPrivateNvsEntry> &host_private_nvs_store() {
  static std::vector<HostPrivateNvsEntry> s{};
  return s;
}
}  // namespace

void nvs_clear_private_blobs_for_test() {
  host_private_nvs_store().clear();
}
#endif

bool nvs_load_private_blob(const char *key, std::vector<uint8_t> &out) {
  out.clear();
  if (key == nullptr || key[0] == '\0') return false;
#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READONLY, &nvs) != ESP_OK) return false;
  size_t blob_len = 0U;
  const esp_err_t sz_err = nvs_get_blob(nvs, key, nullptr, &blob_len);
  bool ok = false;
  if (sz_err == ESP_OK && blob_len > 0U && blob_len <= kNvsPrefsMaxBlobBytes) {
    out.resize(blob_len);
    if (nvs_get_blob(nvs, key, out.data(), &blob_len) == ESP_OK && blob_len == out.size()) {
      ok = true;
    } else {
      out.clear();
    }
  }
  nvs_close(nvs);
  return ok;
#else
  for (const auto &entry : host_private_nvs_store()) {
    if (entry.key == key) {
      out = entry.blob;
      return !out.empty();
    }
  }
  return false;
#endif
}

bool nvs_save_private_blob(const char *key, const uint8_t *data, size_t len) {
  if (key == nullptr || key[0] == '\0' || data == nullptr || len == 0U ||
      len > kNvsPrefsMaxBlobBytes) {
    return false;
  }
#ifdef USE_ESP32
  nvs_handle_t nvs = 0;
  if (nvs_open(kPersistedPrefsNvsNamespace, NVS_READWRITE, &nvs) != ESP_OK) return false;
  esp_err_t err = nvs_set_blob(nvs, key, data, len);
  if (err == ESP_OK) {
    err = nvs_commit(nvs);
  }
  nvs_close(nvs);
  return err == ESP_OK;
#else
  auto &store = host_private_nvs_store();
  for (auto &entry : store) {
    if (entry.key == key) {
      entry.blob.assign(data, data + len);
      return true;
    }
  }
  store.push_back(HostPrivateNvsEntry{std::string(key), std::vector<uint8_t>(data, data + len)});
  return true;
#endif
}

void seed_default_prefs_if_needed(PersistedDevicePrefs &p) {
  if (!p.defaults_seeded) {
    p.defaults_seeded = true;
    seed_hardware_sleep_defaults(p);
    clamp_prefs_to_capabilities(p);
    if (&p == &persisted_prefs()) {
      save_persisted_prefs();
    }
  } else {
    clamp_prefs_to_capabilities(p);
  }
}

std::string get_pref_value_str(PrefKey key, const PersistedDevicePrefs &p) {
  const PrefCodecRow *row = find_pref_codec_by_key(key);
  if (row == nullptr) return "";
  switch (row->kind) {
    case PrefCodecKind::ENUM_U8: {
      const uint8_t idx = pref_member_ref<uint8_t>(p, row->offset);
      const std::string_view sv = pref_option_at_clamped(row->options, idx, row->default_idx);
      return std::string(sv);
    }
    case PrefCodecKind::BOOL:
      return pref_member_ref<bool>(p, row->offset) ? "1" : "0";
    case PrefCodecKind::NUM_U8:
      return std::to_string(effective_num_value(*row, pref_member_ref<uint8_t>(p, row->offset)));
    case PrefCodecKind::CSTR: {
      if (row->text_norm == PrefTextNorm::TOOLS_CSV) return std::string(effective_tools_items_sv(p));
      if (row->text_norm == PrefTextNorm::GAMES_CSV) return std::string(effective_games_items_sv(p));
      return std::string(bounded_cstr_sv(pref_cstr_ref(p, row->offset), row->capacity));
    }
    case PrefCodecKind::ALARMS:
      return format_alarms_summary(p);
    case PrefCodecKind::THEME_RGB: {
      char buf[12];
      std::snprintf(buf, sizeof(buf), "#%06lX",
                    static_cast<unsigned long>(pref_member_ref<uint32_t>(p, row->offset) & 0xFFFFFFUL));
      return std::string(buf);
    }
  }
  return "";
}

bool set_pref_by_key_str(PersistedDevicePrefs &p, PrefKey key, std::string_view sv,
                         PrefMask &changed_mask, uint32_t &effects_mask) {
  const PrefCodecRow *row = find_pref_codec_by_key(key);
  if (row == nullptr) return false;
  if (sv.empty() && (row->flags & kPrefFlagAllowEmpty) == 0U) {
    return false;
  }

  switch (row->kind) {
    case PrefCodecKind::ENUM_U8: {
      const int idx = find_pref_option_index(row->options, sv);
      if (idx < 0) return false;
      uint8_t u = static_cast<uint8_t>(idx);
      if ((row->flags & kPrefFlagClampImuPickup) != 0U && (!LATTER_HAS_IMU || LATTER_IS_STATIONARY)) u = 2U;
      if ((row->flags & kPrefFlagClampBattHibernate) != 0U && (!LATTER_HAS_BATTERY || LATTER_IS_STATIONARY)) u = 4U;
      if ((row->flags & kPrefFlagCoerceStartScreen) != 0U && !p.home_screen_enabled && u == 0U) {
        u = kStartScreenTimeAppIdx;
      }
      if ((row->flags & kPrefFlagClampHwJpegDoorbell) != 0U && !LATTER_HAS_HW_JPEG) u = 0U;
      uint8_t &slot = pref_member_mut<uint8_t>(p, row->offset);
      if (slot == u) return false;
      slot = u;
      changed_mask |= pref_key_bit(key);
      effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      return true;
    }
    case PrefCodecKind::BOOL: {
      const bool b = proto_parse_bool(sv);
      bool &slot = pref_member_mut<bool>(p, row->offset);
      const bool chg = (slot != b);
      if (chg) {
        slot = b;
        changed_mask |= pref_key_bit(key);
        effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      }
      if ((row->flags & kPrefFlagHomeScreenCoerce) != 0U && !p.home_screen_enabled && p.start_screen == 0U) {
        p.start_screen = kStartScreenTimeAppIdx;
        changed_mask |= pref_key_bit(PrefKey::START_SCREEN);
        effects_mask |= (kPrefEffectNavPolicy | kPrefEffectRedraw);
      }
      return chg;
    }
    case PrefCodecKind::NUM_U8: {
      const int parsed = proto_parse_int(sv, -9999);
      if (parsed == -9999) return false;
      uint8_t cl = 0U;
      if ((row->flags & kPrefFlagSnapLookahead) != 0U) {
        cl = snap_calendar_lookahead_days(parsed);
      } else if ((row->flags & kPrefFlagZeroOr1To100) != 0U) {
        cl = (parsed > 0) ? static_cast<uint8_t>(std::clamp<int32_t>(parsed, 1, 100)) : 0U;
      } else {
        cl = static_cast<uint8_t>(std::clamp<int32_t>(parsed, row->min_val, row->max_val));
      }
      uint8_t &slot = pref_member_mut<uint8_t>(p, row->offset);
      if (slot == cl) return false;
      slot = cl;
      changed_mask |= pref_key_bit(key);
      effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      return true;
    }
    case PrefCodecKind::CSTR: {
      const std::string norm = normalize_pref_text(row->text_norm, sv);
      char *slot = pref_cstr_mut(p, row->offset);
      if (row->text_norm == PrefTextNorm::TOOLS_CSV) {
        if (effective_tools_items_sv(p) == norm && slot[0] != '\0') return false;
      } else if (row->text_norm == PrefTextNorm::GAMES_CSV) {
        if (effective_games_items_sv(p) == norm && slot[0] != '\0') return false;
      } else if (bounded_cstr_sv(slot, row->capacity) == norm) {
        return false;
      }
      write_bounded_cstr(slot, row->capacity, norm);
      changed_mask |= pref_key_bit(key);
      effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      return true;
    }
    case PrefCodecKind::ALARMS: {
      PersistedAlarmPref parsed[kMaxAlarms]{};
      uint8_t parsed_count = 0U;
      if (!parse_alarms_summary(sv, parsed, parsed_count)) return false;
      bool diff = (p.alarm_count != parsed_count);
      if (diff) p.alarm_count = parsed_count;
      for (uint8_t i = 0U; i < parsed_count; ++i) {
        if (p.alarms[i].hour != parsed[i].hour ||
            p.alarms[i].minute != parsed[i].minute ||
            p.alarms[i].enabled != parsed[i].enabled ||
            p.alarms[i].recurrence != parsed[i].recurrence) {
          p.alarms[i] = parsed[i];
          diff = true;
        }
      }
      if (!diff) return false;
      changed_mask |= pref_key_bit(key);
      effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      return true;
    }
    case PrefCodecKind::THEME_RGB: {
      if (sv.size() != 7U || sv[0] != '#') return false;
      const uint32_t new_rgb = parse_hex_rgb_u24(sv, 0xFFFFFFFFU);
      uint32_t &slot = pref_member_mut<uint32_t>(p, row->offset);
      if (new_rgb == 0xFFFFFFFFU || new_rgb == slot) return false;
      slot = new_rgb;
      changed_mask |= pref_key_bit(key);
      if (p.accent_color == 4U) {
        effects_mask |= (row->effects_mask | kPrefEffectRedraw);
      }
      return true;
    }
  }
  return false;
}

std::string encode_prefs_mask(PrefMask mask, const PersistedDevicePrefs &p) {
  if (mask.empty()) return "";
  std::string out;
  out.reserve(128);
  JsonWriter w(out);
  w.begin_object();
  for (uint8_t i = 0; i < static_cast<uint8_t>(PrefKey::COUNT); ++i) {
    const auto key = static_cast<PrefKey>(i);
    if ((mask & pref_key_bit(key)).empty()) continue;
    const char *name = pref_key_name(key);
    if (name[0] == '\0') continue;
    w.kv_str(name, get_pref_value_str(key, p));
  }
  w.end_object();
  return out;
}

// Only emit locally modified dirty prefs during device_hello. Clean boots (prefs_seq == 0
// with an empty dirty_mask) return "" so hello stays compact and never dumps ~60 unchanged defaults.
std::string build_hello_dirty_prefs(const PersistedDevicePrefs &p) {
  return encode_prefs_mask(p.dirty_mask, p);
}

namespace {

bool apply_prefs_ack_bits(uint32_t acked_boot_id,
                          uint32_t acked_client_seq,
                          PersistedDevicePrefs &p,
                          DevicePrefsState &st) noexcept {
  bool ack_cleared_any = false;
  const uint32_t my_boot = device_boot_id();
  if (acked_boot_id != 0U && acked_boot_id == my_boot && acked_client_seq != 0U && p.dirty_mask.any()) {
    for (size_t i = 0; i < static_cast<size_t>(PrefKey::COUNT); ++i) {
      const PrefMask bit = pref_key_bit(static_cast<PrefKey>(i));
      if ((p.dirty_mask & bit).empty()) continue;
      const uint32_t kseq = st.key_edit_seq[i];
      if (kseq != 0U && static_cast<int32_t>(acked_client_seq - kseq) >= 0) {
        p.dirty_mask &= ~bit;
        st.key_edit_seq[i] = 0U;
        ack_cleared_any = true;
      }
    }
  }
  return ack_cleared_any;
}

void finalize_prefs_sync(uint32_t in_seq,
                         bool ack_cleared_any,
                         PrefMask changed_mask,
                         uint32_t now_ms,
                         PersistedDevicePrefs &p) {
  bool meta_changed = ack_cleared_any;
  if (in_seq > p.prefs_seq && p.dirty_mask.empty()) {
    p.prefs_seq = in_seq;
    meta_changed = true;
  }

  if ((changed_mask & pref_key_bit(PrefKey::CALENDAR_LOOKAHEAD_DAYS)).any()) {
    runtime_state().nav.session_calendar_lookahead_days = 0U;
  }
  if ((changed_mask & pref_key_bit(PrefKey::SETTINGS_ACCESS_POLICY)).any()) {
    auto &nav = runtime_state().nav;
    nav.settings_pin_unlocked = false;
    nav.pending_settings_route = RouteId::NONE;
    nav.pending_settings_origin = ShortcutOrigin::NONE;
    if (p.settings_access_policy_enum() != SettingsAccessPolicy::Open &&
        nav.gui_page == PageId::SYSTEM &&
        nav.system_menu_mode != 7 /* SystemMenuMode::SYSTEM_INFO */) {
      nav.system_menu_mode = 0;  // SystemMenuMode::DASHBOARD
      nav.gui_page = p.home_screen_enabled ? PageId::HOME : PageId::CLOCK;
      nav.home_subpage = 0;      // HomeSubpage::MAIN
      nav.ui_dirty_full = true;
    }
  }

  if (changed_mask.any() || meta_changed) {
    schedule_persisted_prefs_save(now_ms);
  }
}

void apply_single_pref_kv(std::string_view key_sv,
                          std::string_view val_sv,
                          PersistedDevicePrefs &p,
                          DevicePrefsState &st,
                          PrefMask &changed_mask,
                          uint32_t &out_effects) {
  if (key_sv == "weather_sim_condition") {
    if (!val_sv.empty()) {
      const int sim_idx = find_pref_option_index(
          std::span<const std::string_view>{kPrefOptsWeatherSimCondition}, val_sv);
      if (sim_idx >= 0 && st.weather_sim_condition != static_cast<uint8_t>(sim_idx)) {
        st.weather_sim_condition = static_cast<uint8_t>(sim_idx);
        out_effects |= (kPrefEffectWeatherSky | kPrefEffectRedraw);
      }
    }
    return;
  }
  PrefKey pk = PrefKey::COUNT;
  if (find_pref_key_by_name(key_sv, pk) && (p.dirty_mask & pref_key_bit(pk)).empty()) {
    set_pref_by_key_str(p, pk, val_sv, changed_mask, out_effects);
  }
}

}  // namespace

// Parse Protocol v1 JSON device_prefs payload: {"v":1,"e":...,"r":...,"d":{...}}
bool parse_proto_device_prefs_payload(std::string_view payload,
                                      uint32_t &out_effects,
                                      uint32_t now_ms,
                                      PersistedDevicePrefs &p,
                                      DevicePrefsState &st) {
  out_effects = 0;
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (!is_newer_epoch_rev(st.epoch, st.rev, epoch, rev)) return false;

  // Pass 1: extract sync metadata regardless of JSON key order so ACK bits clear before applying prefs.
  uint32_t in_seq = 0U, acked_boot_id = 0U, acked_client_seq = 0U;
  {
    JsonCursor mcur(data_obj);
    JsonObjectIter mobj{};
    if (!mcur.enter_object(mobj)) return false;
    std::string_view key;
    std::string key_scratch;
    while (mcur.next_key(mobj, key, key_scratch)) {
      if (key == "prefs_seq") {
        if (!mcur.read_u32_or(in_seq, 0U)) return false;
      } else if (key == "acked_boot_id") {
        if (!mcur.read_u32_or(acked_boot_id, 0U)) return false;
      } else if (key == "acked_client_seq") {
        if (!mcur.read_u32_or(acked_client_seq, 0U)) return false;
      } else {
        if (!mcur.skip_value()) return false;
      }
    }
    if (!mcur.ok()) return false;
  }

  const bool ack_cleared_any = apply_prefs_ack_bits(acked_boot_id, acked_client_seq, p, st);

  // Pass 2: apply every pref key present in "d" (unknown future keys are ignored gracefully).
  PrefMask changed_mask{};
  {
    JsonCursor cur(data_obj);
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) return false;
    std::string_view key, val_sv;
    std::string key_scratch, val_scratch;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "prefs_seq" || key == "acked_boot_id" || key == "acked_client_seq") {
        if (!cur.skip_value()) return false;
        continue;
      }
      const JsonType vt = cur.peek_type();
      if (vt == JsonType::Object || vt == JsonType::Array) {
        if (!cur.skip_value()) return false;
        continue;
      }
      if (!cur.read_scalar_as_sv(val_sv, val_scratch)) return false;
      apply_single_pref_kv(key, val_sv, p, st, changed_mask, out_effects);
    }
    if (!cur.ok()) return false;
  }

  commit_epoch_rev(st.epoch, st.rev, epoch, rev);
  finalize_prefs_sync(in_seq, ack_cleared_any, changed_mask, now_ms, p);
  return true;
}

// Parse Protocol v1 JSON incremental device_prefs_patch payload:
// {"v":1,"e":...,"r":...,"d":{"prefs_seq":...,"acked_boot_id":...,"acked_client_seq":...,"changes":{...}}}
// Shares the device_prefs epoch & monotonic rev space; requires an already-established epoch.
bool parse_proto_device_prefs_patch_payload(std::string_view payload,
                                            uint32_t &out_effects,
                                            uint32_t now_ms,
                                            PersistedDevicePrefs &p,
                                            DevicePrefsState &st) {
  out_effects = 0;
  uint32_t epoch = 0U, rev = 0U;
  std::string_view data_obj;
  if (!parse_proto_json_envelope(payload, kProtocolContractVersion, epoch, rev, data_obj)) {
    return false;
  }
  if (st.epoch == 0U || st.epoch != epoch || rev <= st.rev) {
    return false;
  }

  uint32_t in_seq = 0U, acked_boot_id = 0U, acked_client_seq = 0U;
  std::string_view changes_obj;
  {
    JsonCursor cur(data_obj);
    JsonObjectIter obj{};
    if (!cur.enter_object(obj)) return false;
    std::string_view key;
    std::string key_scratch;
    while (cur.next_key(obj, key, key_scratch)) {
      if (key == "prefs_seq") {
        if (!cur.read_u32_or(in_seq, 0U)) return false;
      } else if (key == "acked_boot_id") {
        if (!cur.read_u32_or(acked_boot_id, 0U)) return false;
      } else if (key == "acked_client_seq") {
        if (!cur.read_u32_or(acked_client_seq, 0U)) return false;
      } else if (key == "changes") {
        if (cur.peek_type() == JsonType::Object) {
          if (!cur.read_raw_value(changes_obj)) return false;
        } else if (cur.peek_type() == JsonType::Null) {
          if (!cur.read_null()) return false;
        } else {
          return false;
        }
      } else {
        if (!cur.skip_value()) return false;
      }
    }
    if (!cur.ok()) return false;
  }

  const bool ack_cleared_any = apply_prefs_ack_bits(acked_boot_id, acked_client_seq, p, st);

  PrefMask changed_mask{};
  if (!changes_obj.empty()) {
    JsonCursor ccur(changes_obj);
    JsonObjectIter cobj{};
    if (ccur.enter_object(cobj)) {
      std::string_view key, val_sv;
      std::string key_scratch, val_scratch;
      while (ccur.next_key(cobj, key, key_scratch)) {
        const JsonType vt = ccur.peek_type();
        if (vt == JsonType::Object || vt == JsonType::Array) {
          if (!ccur.skip_value()) break;
          continue;
        }
        if (!ccur.read_scalar_as_sv(val_sv, val_scratch)) break;
        apply_single_pref_kv(key, val_sv, p, st, changed_mask, out_effects);
      }
    }
  }

  commit_epoch_rev(st.epoch, st.rev, epoch, rev);
  finalize_prefs_sync(in_seq, ack_cleared_any, changed_mask, now_ms, p);
  return true;
}

}  // namespace latter_core
