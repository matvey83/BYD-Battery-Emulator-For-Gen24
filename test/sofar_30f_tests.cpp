#include <gtest/gtest.h>

#include "../Software/src/inverter/SOFAR-CAN.h"

// Sofar spec, frame 0x30F byte 1: bit0 = charge enable, bit1 = discharge enable.
TEST(Sofar30F, EnableFlagsFollowTheSpecBitOrder) {
  EXPECT_EQ(SofarInverter::enable_flags_for(0), 0x01);  // empty: charge only
  EXPECT_EQ(SofarInverter::enable_flags_for(100), 0x01);
  EXPECT_EQ(SofarInverter::enable_flags_for(101), 0x03);
  EXPECT_EQ(SofarInverter::enable_flags_for(9999), 0x03);
  EXPECT_EQ(SofarInverter::enable_flags_for(10000), 0x02);  // full: discharge only
}
