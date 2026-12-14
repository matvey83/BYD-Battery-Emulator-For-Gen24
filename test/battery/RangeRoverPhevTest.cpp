#include <gtest/gtest.h>

#include "../../Software/src/battery/RANGE-ROVER-PHEV-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// The long-term power limit sits in bytes 0-1 of 0x10A (charge) and bytes 6-7 of 0x100 (discharge).
static CAN_frame range_rover_limit_frame(uint32_t id, uint16_t raw) {
  CAN_frame frame = {.DLC = 8, .ID = id};
  uint8_t at = (id == 0x10A) ? 0 : 6;
  frame.data.u8[at] = raw >> 8;
  frame.data.u8[at + 1] = raw & 0xFF;
  return frame;
}

TEST(RangeRoverPhevTest, PowerLimitBelowTheOffsetIsZeroNotAWrappedHugeValue) {
  auto saved = datalayer.battery;  // The datalayer is shared by every test
  RangeRoverPhevBattery battery;
  battery.handle_incoming_can_frame(range_rover_limit_frame(0x10A, 100));
  battery.handle_incoming_can_frame(range_rover_limit_frame(0x100, 100));
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 0u);

  battery.handle_incoming_can_frame(range_rover_limit_frame(0x10A, 1000));
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 3450u);
  datalayer.battery = saved;
}
