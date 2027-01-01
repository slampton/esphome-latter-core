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
  b.disable();
  LATTER_CHECK(esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE);
}

}  // namespace latter_test
