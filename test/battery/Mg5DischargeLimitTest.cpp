#include <gtest/gtest.h>

#include "../../Software/src/battery/MG-5-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// At 10.00-10.99 % SOC the discharge taper divided 0 by 0, and the NaN became the power limit
TEST(Mg5DischargeLimitTest, TenPercentSocGivesTheTrickleLimit) {
  Mg5Battery battery;
  battery.update_soc(105);  // 10.5 %
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 20u);
  battery.update_soc(95);  // 9.5 %, unchanged
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, 20u);
}
