#include <gtest/gtest.h>

#include <vector>

#include "../Software/src/charger/CHEVY-VOLT-CHARGER.h"
#include "../Software/src/charger/NISSAN-LEAF-CHARGER.h"
#include "../Software/src/devboard/safety/safety.h"

void clear_transmitted_frames();
const std::vector<CAN_frame>& get_transmitted_frames();

namespace {

class ChargerStopTest : public ::testing::Test {
 protected:
  void SetUp() override {
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.info.equipment_stop_active = false;
    emulator_pause_request_ON = false;
    datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
    datalayer.battery.status.max_charge_power_W = 3000;
    datalayer.battery.status.voltage_dV = 3500;
    datalayer.charger.charger_HV_enabled = true;
    datalayer.charger.charger_setpoint_HV_VDC = 400;
    datalayer.charger.charger_setpoint_HV_IDC = 5;
  }
  void TearDown() override { SetUp(); }

  // Byte of the last frame with this ID sent in one transmit cycle, -1 if none
  int sent_byte(CanCharger& charger, unsigned long now, uint32_t id, int byte) {
    clear_transmitted_frames();
    charger.transmit_can(now);
    int value = -1;
    for (const CAN_frame& frame : get_transmitted_frames()) {
      if (frame.ID == id) {
        value = frame.data.u8[byte];
      }
    }
    return value;
  }
};

TEST_F(ChargerStopTest, ChevyVoltDropsHvModeWhenChargingIsNotAllowed) {
  ChevyVoltCharger charger;
  const int hv = 2;  // MODE_HV in the 0x30E keepalive
  EXPECT_EQ(sent_byte(charger, 1000, 0x30E, 0) & hv, hv);

  datalayer.system.status.system_status = FAULT;
  EXPECT_EQ(sent_byte(charger, 2000, 0x30E, 0) & hv, 0);
  SetUp();
  emulator_pause_request_ON = true;
  EXPECT_EQ(sent_byte(charger, 3000, 0x30E, 0) & hv, 0);
  SetUp();
  datalayer.battery.status.CAN_battery_still_alive = 0;
  EXPECT_EQ(sent_byte(charger, 4000, 0x30E, 0) & hv, 0);
  SetUp();
  datalayer.battery.status.max_charge_power_W = 0;
  EXPECT_EQ(sent_byte(charger, 5000, 0x30E, 0) & hv, 0);
}

TEST_F(ChargerStopTest, NissanLeafPdmGoesToNoPowerWhenChargingIsNotAllowed) {
  NissanLeafCharger charger;
  CAN_frame plugged_in = {.DLC = 8, .ID = 0x390, .data = {0, 0, 0, 0, 0, 4 << 1, 0, 0}};  // CHARGING_OR_INTERRUPTED
  charger.map_can_frame_to_variable(plugged_in);
  EXPECT_GT(sent_byte(charger, 1000, 0x1F2, 1), 0x64);

  datalayer.system.status.system_status = FAULT;
  EXPECT_EQ(sent_byte(charger, 2000, 0x1F2, 1), 0x64);  // 0x64 = no charge
  SetUp();
  datalayer.system.info.equipment_stop_active = true;
  EXPECT_EQ(sent_byte(charger, 3000, 0x1F2, 1), 0x64);
}

}  // namespace
