#include "test_harness.h"

#include "latter_prefs_codec.h"
#include "latter_tlv.h"

#include <cstring>
#include <string>
#include <vector>

namespace latter_test {

namespace {

void test_tlv_primitives_and_crc32() {
  using namespace latter_core;

  // Standard IEEE 802.3 CRC-32 check vector: CRC32("123456789") == 0xCBF43926
  static constexpr const char kCheckVec[] = "123456789";
  LATTER_CHECK(crc32_ieee(reinterpret_cast<const uint8_t *>(kCheckVec), 9U) == 0xCBF43926U);

  std::vector<uint8_t> buf;
  TlvWriter w(buf);
  w.begin(0x11223344U, 7U, 0x0003U);
  LATTER_CHECK(w.put_u8(1U, 0xABU));
  LATTER_CHECK(w.put_u16(2U, 0xBEEFU));
  LATTER_CHECK(w.put_u32(3U, 0xCAFEBABEU));
  LATTER_CHECK(w.put_i32(4U, -123456));
  LATTER_CHECK(w.put_str(5U, "Latter Area"));
  const uint32_t crc = w.finalize();
  LATTER_CHECK(crc != 0U);

  TlvReader r(buf.data(), buf.size());
  uint16_t flags = 0U;
  uint32_t read_crc = 0U;
  LATTER_CHECK(r.validate_header(0x11223344U, 7U, &flags, &read_crc));
  LATTER_CHECK(flags == 0x0003U && read_crc == crc);

  uint16_t tag = 0U, vlen = 0U;
  const uint8_t *val = nullptr;
  LATTER_CHECK(r.next(tag, val, vlen) && tag == 1U && vlen == 1U && val[0] == 0xABU);
  LATTER_CHECK(r.next(tag, val, vlen) && tag == 2U && vlen == 2U && tlv_read_u16_le(val) == 0xBEEFU);
  LATTER_CHECK(r.next(tag, val, vlen) && tag == 3U && vlen == 4U && tlv_read_u32_le(val) == 0xCAFEBABEU);
  LATTER_CHECK(r.next(tag, val, vlen) && tag == 4U && vlen == 4U && tlv_read_i32_le(val) == -123456);
  LATTER_CHECK(r.next(tag, val, vlen) && tag == 5U &&
               std::string_view(reinterpret_cast<const char *>(val), vlen) == "Latter Area");
  LATTER_CHECK(!r.next(tag, val, vlen) && r.ok());
}

void test_prefs_tlv_full_roundtrip_and_table_parity() {
  using namespace latter_core;

  PersistedDevicePrefs src{};
  src.defaults_seeded = true;
  src.prefs_seq = 1337U;
  src.dirty_mask = PrefMask{0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL, 0x1111ULL, 0x8000ULL};
  src.custom_theme_rgb = 0x38BDF8U;
  src.speaker_volume_pct = 73U;
  src.high_score_marbles = 111;
  src.high_score_archery = 222;
  src.high_score_bricks = 333;
  src.high_score_blocks = 444;
  src.high_score_drop_four = 555;
  src.alarm_count = 3U;
  src.alarms[0] = {6, 15, true, 1};
  src.alarms[1] = {8, 45, false, 2};
  src.alarms[2] = {21, 30, true, 0};
  src.manual_brightness = 64U;
  src.day_brightness = 82U;
  src.night_brightness = 14U;
  src.bedtime_brightness = 9U;
  src.screensaver_brightness = 19U;
  src.glass_style = 2U;
  src.do_not_disturb = true;
  src.dnd_allow_critical = false;
  src.show_clock_seconds = false;
  src.nav_bar_overflow = 1U;
  src.screensaver_camera_layout = 1U;
  src.screensaver_camera_clock = false;
  src.ble_beacon_enabled = true;
  copy_bounded_cstr(src.local_clock_label, "Pacific");
  copy_bounded_cstr(src.world_clocks_spec, "Tokyo|Asia/Tokyo;London|Europe/London");
  copy_bounded_cstr(src.tools_items, "dice,flashlight,stopwatch");
  copy_bounded_cstr(src.games_items, "bricks,blocks");
  clamp_prefs_to_capabilities(src);

  const std::vector<uint8_t> blob = encode_persisted_prefs_tlv(src);
  LATTER_CHECK(blob.size() >= kTlvHeaderBytes && blob.size() < 1200U);

  PersistedDevicePrefs dst{};
  LATTER_CHECK(decode_persisted_prefs_tlv(blob.data(), blob.size(), dst));
  LATTER_CHECK(dst.defaults_seeded == src.defaults_seeded);
  LATTER_CHECK(dst.prefs_seq == 1337U);
  LATTER_CHECK(dst.dirty_mask == src.dirty_mask);
  LATTER_CHECK(dst.custom_theme_rgb == 0x38BDF8U);
  LATTER_CHECK(dst.speaker_volume_pct == 73U);
  LATTER_CHECK(dst.high_score_marbles == 111 && dst.high_score_drop_four == 555);
  LATTER_CHECK(dst.alarm_count == 3U && dst.alarms[2].hour == 21 && dst.alarms[2].minute == 30);
  LATTER_CHECK(dst.manual_brightness == 64U && dst.glass_style == 2U);
  LATTER_CHECK(dst.do_not_disturb && !dst.dnd_allow_critical && !dst.show_clock_seconds);
  LATTER_CHECK(dst.nav_bar_overflow == 1U && dst.screensaver_camera_layout == 1U && !dst.screensaver_camera_clock);
  LATTER_CHECK(dst.ble_beacon_enabled);
  LATTER_CHECK(std::string_view(dst.local_clock_label) == "Pacific");
  LATTER_CHECK(std::string_view(dst.world_clocks_spec) == "Tokyo|Asia/Tokyo;London|Europe/London");
  LATTER_CHECK(std::string_view(dst.tools_items) == "dice,flashlight,stopwatch");
  LATTER_CHECK(std::string_view(dst.games_items) == "bricks,blocks");

  // Every one of the 90 PrefKey entries must survive get_pref_value_str() identically after TLV round-trip.
  for (uint8_t i = 0U; i < static_cast<uint8_t>(PrefKey::COUNT); ++i) {
    const auto pk = static_cast<PrefKey>(i);
    LATTER_CHECK(get_pref_value_str(pk, dst) == get_pref_value_str(pk, src));
  }
}

void test_prefs_tlv_forward_and_backward_migration() {
  using namespace latter_core;

  // 1. Forward compatibility (downgrade from newer firmware with unknown future tags)
  PersistedDevicePrefs src{};
  src.defaults_seeded = true;
  src.prefs_seq = 88U;
  src.manual_brightness = 57U;
  src.glass_style = 1U;
  src.custom_theme_rgb = 0x10B981U;
  std::vector<uint8_t> future_blob = encode_persisted_prefs_tlv(src);

  auto append_raw_tlv = [](std::vector<uint8_t> &b, uint16_t tag, const void *data, uint16_t len) {
    const size_t base = b.size();
    b.resize(base + kTlvEntryHeaderBytes + len);
    tlv_write_u16_le(b.data() + base, tag);
    tlv_write_u16_le(b.data() + base + 2, len);
    if (len > 0U && data != nullptr) {
      std::memcpy(b.data() + base + kTlvEntryHeaderBytes, data, len);
    }
  };

  // Append unknown future tags (empty, scalar, string, max tag ID) and re-sign CRC-32.
  const uint32_t future_val = 0xDEADBEEFU;
  const char future_str[] = "future-feature-v2-setting";
  append_raw_tlv(future_blob, 0x0900U, nullptr, 0U);
  append_raw_tlv(future_blob, 0x0901U, &future_val, sizeof(future_val));
  append_raw_tlv(future_blob, 0xFFFEU, future_str, static_cast<uint16_t>(sizeof(future_str) - 1U));
  LATTER_CHECK(tlv_resign_crc32(future_blob.data(), future_blob.size()));

  PersistedDevicePrefs downgraded{};
  LATTER_CHECK(decode_persisted_prefs_tlv(future_blob.data(), future_blob.size(), downgraded));
  LATTER_CHECK(downgraded.defaults_seeded);
  LATTER_CHECK(downgraded.prefs_seq == 88U);
  LATTER_CHECK(downgraded.manual_brightness == 57U);
  LATTER_CHECK(downgraded.glass_style == 1U);
  LATTER_CHECK(downgraded.custom_theme_rgb == 0x10B981U);

  // 2. Backward compatibility (older firmware blob missing newer pref tags initializes missing fields to HW defaults)
  std::vector<uint8_t> old_blob;
  TlvWriter old_w(old_blob);
  old_w.begin(kNvsPrefsTlvMagic, kNvsPrefsTlvFormatVersion, 0U);
  old_w.put_bool(static_cast<uint16_t>(NvsPrefTag::DEFAULTS_SEEDED), true);
  old_w.put_u32(static_cast<uint16_t>(NvsPrefTag::PREFS_SEQ), 12U);
  old_w.put_u8(static_cast<uint16_t>(NvsPrefTag::MANUAL_BRIGHTNESS), 43U);
  old_w.put_u8(static_cast<uint16_t>(NvsPrefTag::GLASS_STYLE), 2U);
  old_w.finalize();

  PersistedDevicePrefs upgraded{};
  upgraded.manual_brightness = 99U;
  LATTER_CHECK(decode_persisted_prefs_tlv(old_blob.data(), old_blob.size(), upgraded));
  LATTER_CHECK(upgraded.defaults_seeded);
  LATTER_CHECK(upgraded.prefs_seq == 12U);
  LATTER_CHECK(upgraded.manual_brightness == 43U);
  LATTER_CHECK(upgraded.glass_style == 2U);

  // Missing tags inherited hardware-trait defaults rather than zeroed garbage!
  PersistedDevicePrefs hw_ref{};
  seed_hardware_sleep_defaults(hw_ref);
  clamp_prefs_to_capabilities(hw_ref);
  LATTER_CHECK(upgraded.wake_word_mode == hw_ref.wake_word_mode);
  LATTER_CHECK(upgraded.battery_screen_timeout == hw_ref.battery_screen_timeout);
  LATTER_CHECK(upgraded.screensaver_mode == hw_ref.screensaver_mode);
  LATTER_CHECK(std::string_view(upgraded.tools_items) == kDefaultToolsItems);
  LATTER_CHECK(std::string_view(upgraded.games_items) == kDefaultGamesItems);
}

void test_prefs_tlv_corruption_and_zero_write_amplification() {
  using namespace latter_core;

  PersistedDevicePrefs src{};
  src.prefs_seq = 77U;
  src.manual_brightness = 61U;
  const std::vector<uint8_t> valid = encode_persisted_prefs_tlv(src);

  PersistedDevicePrefs sentinel{};
  sentinel.prefs_seq = 9999U;
  sentinel.manual_brightness = 22U;

  // Null, empty, truncated at every prefix length, oversized
  LATTER_CHECK(!decode_persisted_prefs_tlv(nullptr, valid.size(), sentinel));
  for (size_t cut = 0U; cut < valid.size(); ++cut) {
    LATTER_CHECK(!decode_persisted_prefs_tlv(valid.data(), cut, sentinel));
  }
  LATTER_CHECK(sentinel.prefs_seq == 9999U && sentinel.manual_brightness == 22U);

  std::vector<uint8_t> oversized(kNvsPrefsMaxBlobBytes + 4U, 0U);
  LATTER_CHECK(!decode_persisted_prefs_tlv(oversized.data(), oversized.size(), sentinel));

  // Single-bit flip across header + body must ALWAYS fail CRC-32 without mutating sentinel!
  for (size_t byte_i = 0U; byte_i < valid.size(); byte_i += 7U) {
    std::vector<uint8_t> corrupted = valid;
    corrupted[byte_i] ^= 0x01U;
    LATTER_CHECK(!decode_persisted_prefs_tlv(corrupted.data(), corrupted.size(), sentinel));
  }
  LATTER_CHECK(sentinel.prefs_seq == 9999U && sentinel.manual_brightness == 22U);

  // Wrong magic / unsupported format version with valid CRC-32 still rejected cleanly
  {
    std::vector<uint8_t> bad_magic = valid;
    tlv_write_u32_le(bad_magic.data(), 0xBAD00001U);
    tlv_resign_crc32(bad_magic.data(), bad_magic.size());
    LATTER_CHECK(!decode_persisted_prefs_tlv(bad_magic.data(), bad_magic.size(), sentinel));

    std::vector<uint8_t> bad_ver = valid;
    tlv_write_u16_le(bad_ver.data() + 4, kNvsPrefsTlvFormatVersion + 1U);
    tlv_resign_crc32(bad_ver.data(), bad_ver.size());
    LATTER_CHECK(!decode_persisted_prefs_tlv(bad_ver.data(), bad_ver.size(), sentinel));
  }

  // Zero NVS write amplification + padding-free determinism
  reset_persisted_prefs_nvs_for_test();
  auto &p = persisted_prefs();
  p = PersistedDevicePrefs{};
  seed_hardware_sleep_defaults(p);
  p.defaults_seeded = true;
  p.manual_brightness = 55U;

  LATTER_CHECK(persisted_prefs_write_count() == 0U);
  LATTER_CHECK(save_persisted_prefs());
  LATTER_CHECK(persisted_prefs_write_count() == 1U);
  // Repeating save with identical semantic content MUST NOT trigger an NVS flash write.
  LATTER_CHECK(save_persisted_prefs());
  LATTER_CHECK(persisted_prefs_write_count() == 1U);

  // Reloading from host NVS store preserves values and keeps write_count at 1 on no-op save.
  p = PersistedDevicePrefs{};
  LATTER_CHECK(load_persisted_prefs());
  LATTER_CHECK(p.manual_brightness == 55U);
  LATTER_CHECK(save_persisted_prefs());
  LATTER_CHECK(persisted_prefs_write_count() == 1U);

  // Semantic edit triggers exactly 1 new write.
  p.manual_brightness = 56U;
  LATTER_CHECK(save_persisted_prefs());
  LATTER_CHECK(persisted_prefs_write_count() == 2U);

  // Two structs constructed over differently-poisoned memory hash identically (zero padding sensitivity).
  alignas(PersistedDevicePrefs) uint8_t raw_a[sizeof(PersistedDevicePrefs)];
  alignas(PersistedDevicePrefs) uint8_t raw_b[sizeof(PersistedDevicePrefs)];
  std::memset(raw_a, 0xAA, sizeof(raw_a));
  std::memset(raw_b, 0x55, sizeof(raw_b));
  auto *pa = new (raw_a) PersistedDevicePrefs{};
  auto *pb = new (raw_b) PersistedDevicePrefs{};
  LATTER_CHECK(hash_persisted_prefs(*pa) == hash_persisted_prefs(*pb));
  LATTER_CHECK(encode_persisted_prefs_tlv(*pa) == encode_persisted_prefs_tlv(*pb));
}

void test_hibernate_snapshot_tlv_migration_and_corruption() {
  using namespace latter_core;

  reset_hibernate_snapshot_for_test();
  area_ctx_state() = AreaContextState{};
  shortcuts_state() = ShortcutsState{};
  cameras_state() = CamerasState{};
  remote_state() = RemoteState{};
  runtime_state().area = AreaRuntimeState{};

  area_ctx_state().area_name = "Main Studio";
  area_ctx_state().area_icon = "mdi:desk";
  area_ctx_state().wallpaper_url = std::string(kDayNightSkyWallpaperUrl);
  shortcuts_state().dock_configured = true;
  shortcuts_state().live_received = true;
  shortcuts_state().dock_items.push_back(ShortcutItem{
      ShortcutKind::ROUTE, RouteId::APP_MUSIC, "app:music", "", "Music", "", false, -1});

  SnapshotTimezoneInfo tz{};
  tz.std_offset_seconds = 28800;
  tz.dst_offset_seconds = 25200;
  tz.dst_start = {7200, 0, 1U, 3U, 2U, 0U};
  tz.dst_end = {7200, 0, 1U, 11U, 1U, 0U};
  tz.posix_tz = "PST8PDT,M3.2.0,M11.1.0";

  std::vector<uint8_t> blob = encode_hibernate_snapshot_tlv(&tz);
  LATTER_CHECK(blob.size() >= kTlvHeaderBytes && blob.size() < 512U);  // Compact vs 3.5 KB POD!

  // Inject an unknown future TLV tag, re-sign CRC-32, and verify clean forward-compat load!
  const char future_note[] = "future_hib_field";
  const size_t base = blob.size();
  blob.resize(base + kTlvEntryHeaderBytes + sizeof(future_note) - 1U);
  tlv_write_u16_le(blob.data() + base, 0x00FEU);
  tlv_write_u16_le(blob.data() + base + 2, static_cast<uint16_t>(sizeof(future_note) - 1U));
  std::memcpy(blob.data() + base + kTlvEntryHeaderBytes, future_note, sizeof(future_note) - 1U);
  LATTER_CHECK(tlv_resign_crc32(blob.data(), blob.size()));

  area_ctx_state() = AreaContextState{};
  shortcuts_state() = ShortcutsState{};
  hydrated_timezone_state() = HydratedTimezoneState{};
  LATTER_CHECK(load_hibernate_snapshot_from_buffer(blob.data(), blob.size()));
  LATTER_CHECK(area_ctx_state().area_name == "Main Studio");
  LATTER_CHECK(area_ctx_state().area_icon == "mdi:desk");
  LATTER_CHECK(hydrated_timezone_state().has_value);
  LATTER_CHECK(hydrated_timezone_state().tz == tz);
  LATTER_CHECK(hydrated_timezone_state().tz.posix_tz == "PST8PDT,M3.2.0,M11.1.0");
  LATTER_CHECK(shortcuts_state().dock_items.size() == 1U);

  // Corrupted CRC-32 / truncated / wrong version must fail cleanly
  std::vector<uint8_t> bad = blob;
  bad[bad.size() - 1U] ^= 0x80U;
  LATTER_CHECK(!load_hibernate_snapshot_from_buffer(bad.data(), bad.size()));
  LATTER_CHECK(!load_hibernate_snapshot_from_buffer(blob.data(), kTlvHeaderBytes - 1U));
  reset_hibernate_snapshot_for_test();
}

}  // namespace

void run_nvs_tlv_migration_tests() {
  test_tlv_primitives_and_crc32();
  test_prefs_tlv_full_roundtrip_and_table_parity();
  test_prefs_tlv_forward_and_backward_migration();
  test_prefs_tlv_corruption_and_zero_write_amplification();
  test_hibernate_snapshot_tlv_migration_and_corruption();
}

}  // namespace latter_test
