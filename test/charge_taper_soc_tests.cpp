#include <gtest/gtest.h>

#include "../Software/src/datalayer/battery_aggregate.h"
#include "../Software/src/datalayer/datalayer.h"

/* The SOC charge taper: the normal taper on real SOC, plus, when SOC scaling caps the window top
   below 100% real, a taper over the last 2.00% of real SOC before that top. */

namespace {

constexpr uint32_t kFull_W = 7600;

class ChargeTaperSocTest : public ::testing::Test {
 protected:
  void SetUp() override {
    datalayer.battery_settings.soc_scaling_active = false;
    datalayer.battery_settings.soc_window_top_lifted = false;
    datalayer.battery_settings.min_percentage = 0;
    datalayer.battery_settings.max_percentage = 10000;
  }

  void scale(int32_t bottom, int32_t top) {
    datalayer.battery_settings.soc_scaling_active = true;
    datalayer.battery_settings.min_percentage = bottom;
    datalayer.battery_settings.max_percentage = top;
  }

  uint32_t taper(uint16_t real_soc, uint16_t band, uint16_t floor_W = 0) {
    return soc_tapered_charge_power_W(kFull_W, real_soc, band, floor_W);
  }
};

TEST_F(ChargeTaperSocTest, OnePercentPackScaled10To90) {
  scale(1000, 9000);
  EXPECT_EQ(taper(8800, 500), kFull_W);
  EXPECT_EQ(taper(8900, 500), kFull_W / 2);
  EXPECT_EQ(taper(9000, 500), 0u);
}

TEST_F(ChargeTaperSocTest, TeslaTenthPercentPackScaled10To90) {
  scale(1000, 9000);
  // Configured 5% band: only the 2% window taper (88-90% real) acts here
  EXPECT_EQ(taper(8800, 500), kFull_W);
  EXPECT_EQ(taper(8900, 500), kFull_W / 2);
  EXPECT_EQ(taper(8950, 500), kFull_W / 4);
  EXPECT_EQ(taper(9000, 500), 0u);
}

TEST_F(ChargeTaperSocTest, TeslaMandatoryBandStillTapersOnRealSoc) {
  scale(1000, 9000);
  // Mandatory 15% band starts at 85% real: 88% real keeps (100-88)/15, stricter than the window start
  EXPECT_EQ(taper(8800, 1500), kFull_W * 1200 / 1500);
  // 89% real: normal taper (100-89)/15 = 73.3% is above the window taper 50%, so the window wins
  EXPECT_EQ(taper(8900, 1500), kFull_W / 2);
  EXPECT_EQ(taper(8950, 1500), kFull_W / 4);
  EXPECT_EQ(taper(9000, 1500), 0u);
}

TEST_F(ChargeTaperSocTest, HighCapScaled10To98) {
  scale(1000, 9800);
  // 96.00% real: normal 95-100% real taper gives 4/5, window taper not reached yet (starts 96.00%)
  EXPECT_EQ(taper(9600, 500), kFull_W * 4 / 5);
  // 97.00% real: normal taper gives 3/5, window taper (96-98%) gives 1/2, the lower one wins
  EXPECT_EQ(taper(9700, 500), kFull_W / 2);
  EXPECT_EQ(taper(9800, 500), 0u);
  EXPECT_EQ(taper(9900, 500), 0u);
}

TEST_F(ChargeTaperSocTest, ScalingOffUnchanged) {
  EXPECT_EQ(taper(9400, 500), kFull_W);
  EXPECT_EQ(taper(9500, 500), kFull_W);
  EXPECT_EQ(taper(9750, 500), kFull_W / 2);
  EXPECT_EQ(taper(10000, 500), 0u);
  EXPECT_EQ(taper(8500, 1500), kFull_W);
  EXPECT_EQ(taper(9250, 1500), kFull_W / 2);
  EXPECT_EQ(taper(9600, 1500), kFull_W * 400 / 1500);
}

TEST_F(ChargeTaperSocTest, ScaledTopAt100UsesRealSoc) {
  scale(1000, 10000);
  EXPECT_EQ(taper(9500, 500), kFull_W);
  EXPECT_EQ(taper(9750, 500), kFull_W / 2);
  datalayer.battery_settings.soc_window_top_lifted = true;
  datalayer.battery_settings.max_percentage = 9000;
  EXPECT_EQ(taper(9750, 500), kFull_W / 2);
}

TEST_F(ChargeTaperSocTest, FloatChargePowerHeldUntilTop) {
  scale(1000, 9000);
  EXPECT_EQ(taper(8990, 500, 400), 400u);
  EXPECT_EQ(taper(9000, 500, 400), 0u);
  EXPECT_EQ(soc_tapered_charge_power_W(0, 8990, 500, 400), 0u);  // never overrides an incoming zero
  datalayer.battery_settings.soc_scaling_active = false;
  EXPECT_EQ(taper(9990, 500, 400), 400u);
  EXPECT_EQ(taper(10000, 500, 400), 0u);
}

}  // namespace
