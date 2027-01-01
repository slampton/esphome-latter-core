#include "test_harness.h"
#include "latter_beacon.h"

#include <array>
#include <cstring>

namespace latter_test {

void run_beacon_vhci_tests() {
  latter_bt_stub::status() = ESP_BT_CONTROLLER_STATUS_IDLE;
  latter_bt_stub::cb() = nullptr;
  latter_bt_stub::init_calls() = 0;
  latter_bt_stub::adv_params_calls() = 0;
  latter_bt_stub::adv_enabled() = false;
  latter_bt_stub::illegal_params_while_adv() = 0;
  latter_bt_stub::last_adv_min_u() = 0;
  latter_bt_stub::last_adv_max_u() = 0;

  std::array<uint8_t, 16> uuid{};
  uuid[0] = 0xAA;
  esphome::latter_beacon::LatterBeacon b(uuid);
  b.set_major(1);
  b.set_minor(2);
  b.set_measured_power(-59);
  b.set_min_interval(500);
  b.set_max_interval(1000);
  b.set_tx_power(ESP_PWR_LVL_P3);
  b.set_profile_logging(true);
  b.setup();
  b.dump_config();
  LATTER_CHECK(!b.is_active() && !b.is_paused() && !b.is_transport_up());

  b.enable();
  LATTER_CHECK(b.is_active() && !b.is_paused() && b.is_transport_up() && b.is_wake_burst_active());
  LATTER_CHECK(latter_bt_stub::init_calls() == 1U);
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_active() && b.is_transport_up() && b.is_wake_burst_active());
  LATTER_CHECK(latter_bt_stub::adv_params_calls() == 1U);
  LATTER_CHECK(latter_bt_stub::last_adv_min_u() == 240U && latter_bt_stub::last_adv_max_u() == 400U);

  b.relax_wake_burst();
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_active() && b.is_transport_up() && !b.is_wake_burst_active());
  LATTER_CHECK(latter_bt_stub::init_calls() == 1U);
  LATTER_CHECK(latter_bt_stub::adv_params_calls() == 2U);
  LATTER_CHECK(latter_bt_stub::last_adv_min_u() == 800U && latter_bt_stub::last_adv_max_u() == 1600U);

  b.pause();
  LATTER_CHECK(!b.is_active() && b.is_paused() && b.is_transport_up());
  for (int i = 0; i < 2; ++i) b.loop();

  b.enable();
  LATTER_CHECK(b.is_active() && !b.is_paused() && b.is_transport_up());
  LATTER_CHECK(latter_bt_stub::init_calls() == 1U);
  for (int i = 0; i < 2; ++i) b.loop();

  LATTER_CHECK(!b.set_uuid_hex("invalid"));
  LATTER_CHECK(b.set_uuid_hex("f7826da6-4fa2-4e98-8024-bc5b71e0893e"));
  {
    char ubuf[37] = {};
    b.format_uuid_cstr(ubuf);
    LATTER_CHECK(std::strcmp(ubuf, "F7826DA6-4FA2-4E98-8024-BC5B71E0893E") == 0);
  }
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_active() && b.is_transport_up());
  LATTER_CHECK(latter_bt_stub::illegal_params_while_adv() == 0U);

  // Live UUID rotation while wake burst is active must disable advertising before LE_Set_Adv_Params.
  b.disable();
  b.enable();
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_wake_burst_active() && latter_bt_stub::adv_enabled());
  LATTER_CHECK(b.set_uuid_hex("4c415454-4552-434f-5245-000000000221"));
  for (int i = 0; i < 8; ++i) b.loop();
  LATTER_CHECK(b.is_active() && latter_bt_stub::adv_enabled());
  LATTER_CHECK(latter_bt_stub::illegal_params_while_adv() == 0U);

  b.disable();
  LATTER_CHECK(!b.is_active() && !b.is_paused() && !b.is_transport_up() && !b.is_wake_burst_active());
  LATTER_CHECK(esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE);

  // Mid-burst pause() followed by warm enable() must step down cleanly to steady 500-1000 ms.
  b.enable();
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_wake_burst_active() && latter_bt_stub::last_adv_min_u() == 240U);
  b.pause();
  for (int i = 0; i < 2; ++i) b.loop();
  LATTER_CHECK(!b.is_wake_burst_active() && b.is_paused());
  b.enable();
  for (int i = 0; i < 6; ++i) b.loop();
  LATTER_CHECK(b.is_active() && !b.is_wake_burst_active());
  LATTER_CHECK(latter_bt_stub::last_adv_min_u() == 800U && latter_bt_stub::last_adv_max_u() == 1600U);

  // Stationary Anchor Raw-HCI Passive iBeacon Observer Seam (0x200B / 0x200C / 0x3E:0x02)
  {
    static_assert(sizeof(esphome::latter_beacon::LatterBeacon) <= 512U,
                  "LatterBeacon including 8-slot passive observer table must stay <= 512 B");
    std::array<uint8_t, 16> match_uuid = {
        0x4C, 0x41, 0x54, 0x54, 0x45, 0x52, 0x43, 0x4F,
        0x52, 0x45, 0x00, 0x00, 0x00, 0x00, 0x02, 0x21};
    std::array<uint8_t, 16> other_uuid = match_uuid;
    other_uuid[15] = 0x99U;

    auto inject_ibeacon_report = [](const std::array<uint8_t, 16> &u,
                                    uint16_t maj,
                                    uint16_t min,
                                    int8_t tx_pwr,
                                    int8_t rssi) {
      // H4 Event (0x04), LE Meta Event (0x3E), len=42, subevent=0x02 (LE_Advertising_Report),
      // num_reports=1, evt_type=0x03 (ADV_NONCONN_IND), addr_type=0x00, addr[6], data_len=30, AD[30], rssi
      uint8_t pkt[45]{};
      pkt[0] = 0x04U;
      pkt[1] = 0x3EU;
      pkt[2] = 42U;
      pkt[3] = 0x02U;
      pkt[4] = 1U;
      pkt[5] = 0x03U;
      pkt[6] = 0x00U;
      pkt[13] = 30U;
      // Flags AD + Apple iBeacon AD
      pkt[14] = 0x02U; pkt[15] = 0x01U; pkt[16] = 0x06U;
      pkt[17] = 0x1AU; pkt[18] = 0xFFU; pkt[19] = 0x4CU; pkt[20] = 0x00U; pkt[21] = 0x02U; pkt[22] = 0x15U;
      std::memcpy(pkt + 23U, u.data(), 16U);
      pkt[39] = static_cast<uint8_t>(maj >> 8U);
      pkt[40] = static_cast<uint8_t>(maj & 0xFFU);
      pkt[41] = static_cast<uint8_t>(min >> 8U);
      pkt[42] = static_cast<uint8_t>(min & 0xFFU);
      pkt[43] = static_cast<uint8_t>(tx_pwr);
      pkt[44] = static_cast<uint8_t>(rssi);
      if (latter_bt_stub::cb() != nullptr && latter_bt_stub::cb()->notify_host_recv != nullptr) {
        latter_bt_stub::cb()->notify_host_recv(pkt, sizeof(pkt));
      }
    };

    b.clear_observed();
    b.set_passive_scan_enabled(true, 30U, 300U);
    for (int i = 0; i < 4; ++i) b.loop();
    LATTER_CHECK(b.is_passive_scan_wanted() && b.is_passive_scan_active());
    LATTER_CHECK(b.is_active() && latter_bt_stub::adv_enabled());

    // Non-matching UUID and self-echo (major=1, minor=2) must be filtered out; matching roamers tracked.
    inject_ibeacon_report(other_uuid, 1U, 10U, -59, -45);
    inject_ibeacon_report(match_uuid, 1U, 2U, -59, -35);   // own major/minor -> ignored
    inject_ibeacon_report(match_uuid, 1U, 7U, -59, -64);   // Pocket roamer
    inject_ibeacon_report(match_uuid, 1U, 8U, -58, -52);   // Wrist roamer
    inject_ibeacon_report(match_uuid, 1U, 7U, -59, -60);   // Pocket RSSI update: (-64*3 - 60)/4 = -63
    LATTER_CHECK(b.harvest_scan_reports(5000U) == 3U);
    LATTER_CHECK(b.observed_count() == 2U);

    const auto *strongest = b.strongest_observed(5000U);
    LATTER_CHECK(strongest != nullptr && strongest->major == 1U && strongest->minor == 8U &&
                 strongest->rssi_ema == -52);
    const auto *obs = b.observed_beacons();
    LATTER_CHECK(obs[0].minor == 7U && obs[0].hit_count == 2U && obs[0].rssi == -60 && obs[0].rssi_ema == -63);

    // Fill remaining slots + 1 extra -> evicts stalest entry cleanly within 8-entry table.
    for (uint16_t m = 20U; m < 27U; ++m) {
      inject_ibeacon_report(match_uuid, 1U, m, -59, -70);
      (void)b.harvest_scan_reports(6000U + m);
    }
    LATTER_CHECK(b.observed_count() == esphome::latter_beacon::LatterBeacon::kMaxObservedBeacons);

    // Staleness pruner evicts entries older than max_age_ms.
    LATTER_CHECK(b.prune_stale_observed(25000U, 15000U) == 0U);

    b.set_passive_scan_enabled(false);
    for (int i = 0; i < 3; ++i) b.loop();
    LATTER_CHECK(!b.is_passive_scan_wanted() && !b.is_passive_scan_active());
  }

  b.disable();
  LATTER_CHECK(esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE);
}

}  // namespace latter_test
