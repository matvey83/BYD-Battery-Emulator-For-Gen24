#include <gtest/gtest.h>

#include "../../Software/src/battery/ECMP-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// eCMP marks an abnormal SOC with 0x3FE and an invalid current limit with 0x3FF. Used as readings they
// gave 102.2 % SOC and 1023 A times the pack voltage as power limits.
TEST(EcmpInvalidMarkerTest, MarkersAreNotUsedAsReadings) {
  EcmpBattery battery;
  CAN_frame status = {.DLC = 8, .ID = 0x125, .data = {0x7D, 0x00, 0, 0xB4, 0, 0, 0, 0}};     // 50.0 %, 360 V
  CAN_frame limits = {.DLC = 8, .ID = 0x127, .data = {0x19, 0x00, 0x06, 0x40, 0, 0, 0, 0}};  // 100 A, 100 A
  battery.handle_incoming_can_frame(status);
  battery.handle_incoming_can_frame(limits);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.real_soc, 5000);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 36000u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 36000u);

  CAN_frame abnormal = {.DLC = 8, .ID = 0x125, .data = {0xFF, 0x80, 0, 0xB4, 0, 0, 0, 0}};    // SOC 0x3FE
  CAN_frame invalid = {.DLC = 8, .ID = 0x127, .data = {0xFF, 0xC0, 0x3F, 0xF0, 0, 0, 0, 0}};  // Both 0x3FF
  battery.handle_incoming_can_frame(abnormal);
  battery.handle_incoming_can_frame(invalid);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.real_soc, 5000);  // The last valid SOC
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 0u);
}
