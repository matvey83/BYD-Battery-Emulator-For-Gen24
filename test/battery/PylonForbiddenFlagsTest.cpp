#include <gtest/gtest.h>

#include "../../Software/src/battery/PYLON-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// The BMS's charge/discharge forbidden marks in 0x4280 were decoded but never used
TEST(PylonForbiddenFlagsTest, ForbiddenDirectionGetsNoPower) {
  PylonBattery battery;
  CAN_frame status = {.ext_ID = true, .DLC = 8, .ID = 0x4210, .data = {0x10, 0x0E, 0x30, 0x75, 0xE8, 0x03, 50, 100}};
  CAN_frame limits = {.ext_ID = true, .DLC = 8, .ID = 0x4220, .data = {0, 0, 0, 0, 0x94, 0x75, 0xCC, 0x74}};
  battery.handle_incoming_can_frame(status);  // 360.0 V
  battery.handle_incoming_can_frame(limits);  // 10.0 A charge, 10.0 A discharge
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 3600u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 3600u);

  CAN_frame forbidden = {.ext_ID = true, .DLC = 8, .ID = 0x4280, .data = {0xAA, 0x00, 0, 0, 0, 0, 0, 0}};
  battery.handle_incoming_can_frame(forbidden);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 3600u);

  forbidden.data.u8[0] = 0x00;
  forbidden.data.u8[1] = 0xAA;
  battery.handle_incoming_can_frame(forbidden);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 3600u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 0u);
}
