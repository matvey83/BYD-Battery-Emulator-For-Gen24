#include <gtest/gtest.h>

#include "../../Software/src/battery/SAMSUNG-SDI-LV-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

TEST(SamsungSdiLvTest, PowerLimitsUseVoltsTimesAmps) {
  SamsungSdiLVBattery battery;
  battery.setup();
  battery.update_values();
  EXPECT_EQ(datalayer.battery.info.max_design_voltage_dV, 600);  // setup() limits until 0x502 arrives
  EXPECT_EQ(datalayer.battery.info.min_design_voltage_dV, 300);

  CAN_frame status = {.DLC = 8, .ID = 0x500, .data = {0x14, 0x50, 0, 0, 50, 99, 0, 0}};  // 52.00 V
  battery.handle_incoming_can_frame(status);
  CAN_frame limits = {
      .DLC = 8, .ID = 0x502, .data = {0x02, 0x3A, 0, 100, 0, 80, 0x01, 0xC2}};  // 57.0 V, 100 A, 80 A, 45.0 V
  battery.handle_incoming_can_frame(limits);
  battery.update_values();

  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 5200u);  // 52.00 V x 100 A
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 4160u);
  EXPECT_EQ(datalayer.battery.info.max_design_voltage_dV, 570);
  EXPECT_EQ(datalayer.battery.info.min_design_voltage_dV, 450);
}
