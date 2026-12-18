#include <gtest/gtest.h>

#include "../Software/src/battery/BATTERIES.h"

/* The settings page shows the Manual LFP balancing card from the saved battery type and Tesla
   chassis, so the card follows a change before the reboot that applies it, and stays hidden for
   an S/X chassis, where TeslaBattery never applies the balancing request. */

TEST(ManualBalancingCardTests, OnlyTeslaWithModel3OrYChassisShowsTheCard) {
  struct {
    BatteryType type;
    uint16_t chassis;
    bool shown;
  } cases[] = {
      {BatteryType::TeslaModel3Y, 0, false}, {BatteryType::TeslaModel3Y, 2, true}, {BatteryType::TeslaModel3Y, 3, true},
      {BatteryType::TeslaModelSX, 1, false}, {BatteryType::TeslaModelSX, 2, true}, {BatteryType::TeslaModelSX, 3, true},
      {BatteryType::None, 2, false},         {BatteryType::TeslaLegacy, 2, false}, {BatteryType::NissanLeaf, 2, false},
      {BatteryType::BydAtto3, 2, false},
  };
  for (auto c : cases) {
    EXPECT_EQ(battery_supports_manual_balancing(c.type, c.chassis), c.shown)
        << static_cast<int>(c.type) << " chassis " << c.chassis;
  }
}
