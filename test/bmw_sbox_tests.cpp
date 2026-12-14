#include <gtest/gtest.h>

#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/shunt/BMW-SBOX.h"

#include "Arduino.h"

TEST(BmwSboxTest, OneSecondAverageKeepsTheSignOfADischargeCurrent) {
  BmwSbox sbox;
  // 0x200 carries the current as a signed 24-bit value in mA, bytes 0-2 little endian: -5000 mA
  CAN_frame frame = {.DLC = 8, .ID = 0x200};
  frame.data.u8[0] = 0x78;
  frame.data.u8[1] = 0xEC;
  frame.data.u8[2] = 0xFF;
  for (int i = 0; i < 10; i++) {
    set_millis64(1000 + i * 200);  // Samples are taken at most every 100 ms
    sbox.handle_incoming_can_frame(frame);
  }
  EXPECT_EQ(datalayer.shunt.measured_amperage_mA, -5000);
  EXPECT_EQ(datalayer.shunt.measured_avg1S_amperage_mA, -5000);
}
