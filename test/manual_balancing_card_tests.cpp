#include <gtest/gtest.h>

#include "../Software/src/battery/BATTERIES.h"

/* The settings page shows the Manual LFP balancing card from the saved battery type and Tesla
   chassis, so the card follows a change before the reboot that applies it, and stays hidden for
   an S/X chassis, where TeslaBattery never applies the balancing request. */

TEST(ManualBalancingCardTests, TeslaWithModel3OrYChassisShowsTheCard) {
  for (auto type : {BatteryType::TeslaModel3Y, BatteryType::TeslaModelSX}) {
    EXPECT_TRUE(battery_supports_manual_balancing(type, 2)) << static_cast<int>(type);
    EXPECT_TRUE(battery_supports_manual_balancing(type, 3)) << static_cast<int>(type);
  }
}

TEST(ManualBalancingCardTests, ModelSOrXChassisHidesTheCard) {
  EXPECT_FALSE(battery_supports_manual_balancing(BatteryType::TeslaModel3Y, 0));
  EXPECT_FALSE(battery_supports_manual_balancing(BatteryType::TeslaModelSX, 1));
}

TEST(ManualBalancingCardTests, OtherBatteriesHideTheCard) {
  for (auto type : {BatteryType::None, BatteryType::TeslaLegacy, BatteryType::NissanLeaf, BatteryType::BydAtto3}) {
    EXPECT_FALSE(battery_supports_manual_balancing(type, 2)) << static_cast<int>(type);
  }
}
