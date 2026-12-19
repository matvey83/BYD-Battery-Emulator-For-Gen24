#include <gtest/gtest.h>
#include <vector>

#include "../../Software/src/battery/BYD-BATTERY-BOX-BATTERY.h"

const std::vector<CAN_frame>& get_transmitted_frames();
void clear_transmitted_frames();

static int frames_with_id(uint32_t id) {
  int count = 0;
  for (const CAN_frame& f : get_transmitted_frames()) {
    count += (f.ID == id) ? 1 : 0;
  }
  return count;
}

// transmit_can() runs every millisecond; the 10 s and 60 s frames must go out once per interval, not every call.
TEST(BydBatteryBox, SendsTimedFramesOncePerInterval) {
  BYDBatteryBoxBattery battery{};
  clear_transmitted_frames();
  for (unsigned long ms = 0; ms <= 60000; ms++) {
    battery.transmit_can(ms);
  }
  EXPECT_EQ(frames_with_id(0x091), 6);  // At 10, 20, ... 60 s
  EXPECT_EQ(frames_with_id(0x0D1), 6);
  EXPECT_EQ(frames_with_id(0x151), 1);  // At 60 s
  clear_transmitted_frames();
}
