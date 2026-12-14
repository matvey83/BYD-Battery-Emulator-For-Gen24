#include <gtest/gtest.h>

#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/shunt/BMW-SBOX.h"

#include "Arduino.h"

// The S-BOX sends its current on 0x200 as a signed 24-bit value in mA, bytes 0-2 little endian.
static CAN_frame sbox_current_frame(int32_t mA) {
  CAN_frame frame = {};
  frame.ID = 0x200;
  frame.DLC = 8;
  frame.data.u8[0] = mA & 0xFF;
  frame.data.u8[1] = (mA >> 8) & 0xFF;
  frame.data.u8[2] = (mA >> 16) & 0xFF;
  return frame;
}

TEST(BmwSboxTest, OneSecondAverageKeepsTheSignOfADischargeCurrent) {
  auto saved = datalayer.shunt;
  BmwSbox sbox;
  for (int i = 0; i < 10; i++) {
    set_millis64(1000 + i * 200);  // Samples are taken at most every 100 ms
    sbox.handle_incoming_can_frame(sbox_current_frame(-5000));
  }
  EXPECT_EQ(datalayer.shunt.measured_amperage_mA, -5000);
  EXPECT_EQ(datalayer.shunt.measured_avg1S_amperage_mA, -5000);
  datalayer.shunt = saved;  // The datalayer is shared by every test
}
