#include <gtest/gtest.h>

#include "../../Software/src/battery/RANGE-ROVER-PHEV-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// The long-term power limit sits in bytes 0-1 of 0x10A (charge) and bytes 6-7 of 0x100 (discharge).
TEST(RangeRoverPhevTest, PowerLimitBelowTheOffsetIsZeroNotAWrappedHugeValue) {
  RangeRoverPhevBattery battery;
  CAN_frame charge = {.DLC = 8, .ID = 0x10A};
  CAN_frame discharge = {.DLC = 8, .ID = 0x100};
  charge.data.u8[1] = 100;  // 100 * 10 W is below the 6550 W offset
  discharge.data.u8[7] = 100;
  battery.handle_incoming_can_frame(charge);
  battery.handle_incoming_can_frame(discharge);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 0u);

  charge.data.u8[0] = 0x03;  // 0x03E8 = 1000
  charge.data.u8[1] = 0xE8;
  battery.handle_incoming_can_frame(charge);
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 3450u);
}
