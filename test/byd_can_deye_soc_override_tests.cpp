#include <gtest/gtest.h>

#include "../Software/src/inverter/BYD-CAN-deye-soc.h"
#include "../Software/src/inverter/InverterProtocol.h"

TEST(BydCanDeyeSocOverride, ForcesFullWhenChargeLimitIsZero) {
  EXPECT_EQ(byd_can_deye_soc_override(true, true, 0, 500), 10000);
}

TEST(BydCanDeyeSocOverride, ForcesEmptyWhenDischargeLimitIsZero) {
  EXPECT_EQ(byd_can_deye_soc_override(true, true, 500, 0), 0);
}

// The discharge check runs after the charge check in BYD-CAN.cpp, so 0% wins
TEST(BydCanDeyeSocOverride, DischargeLimitWinsWhenBothLimitsAreZero) {
  EXPECT_EQ(byd_can_deye_soc_override(true, true, 0, 0), 0);
}

TEST(BydCanDeyeSocOverride, NoOverrideWhileBothLimitsAreAboveZero) {
  EXPECT_EQ(byd_can_deye_soc_override(true, true, 1, 1), -1);
}

TEST(BydCanDeyeSocOverride, NoOverrideWhenWorkaroundIsDisabled) {
  EXPECT_EQ(byd_can_deye_soc_override(true, false, 0, 500), -1);
  EXPECT_EQ(byd_can_deye_soc_override(true, false, 500, 0), -1);
  EXPECT_EQ(byd_can_deye_soc_override(true, false, 0, 0), -1);
}

TEST(BydCanDeyeSocOverride, NoOverrideForOtherInverterProtocols) {
  EXPECT_EQ(byd_can_deye_soc_override(false, true, 0, 500), -1);
  EXPECT_EQ(byd_can_deye_soc_override(false, true, 500, 0), -1);
  EXPECT_NE(InverterProtocolType::BydModbus, InverterProtocolType::BydCan);
}
