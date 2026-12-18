#include <gtest/gtest.h>

#include "../Software/src/battery/balancing_detector.h"

namespace {

constexpr uint8_t CELLS = 96;
constexpr uint32_t HOUR = 3600;

// A pack at rest, one sample a second. Ten high cells start 15 mV above the rest; every cell drifts
// down 0.5 mV/h (relaxation, self-discharge), and a balancing pack bleeds the high cells 2 mV/h more.
// Readings carry a deterministic +-1 mV of ADC noise.
struct Pack {
  uint16_t base_mV = 4100;
  uint16_t high_extra_mV = 15;
  float drift_mV_h = -0.5f;
  float bleed_mV_h = 0.0f;
  BalancingDetector detector;
  BalancingInference out;
  uint16_t cells[CELLS] = {};
  uint32_t now_s = 0;

  void run(uint32_t seconds, int32_t current_dA = 0) {
    for (uint32_t s = 0; s < seconds; s++, now_s++) {
      const float hours = now_s / 3600.0f;
      for (uint8_t i = 0; i < CELLS; i++) {
        const bool high = i % 10 == 3;
        const float mV = base_mV + (i % 4) + (high ? high_extra_mV : 0) + drift_mV_h * hours +
                         (high ? bleed_mV_h * hours : 0) + (int)((now_s * 7 + i * 13) % 3) - 1;
        cells[i] = (uint16_t)(mV + 0.5f);
      }
      detector.update(now_s * 1000u, current_dA, cells, CELLS, false, out);
    }
  }
};

}  // namespace

TEST(BalancingDetector, HighCellsFallingFasterIsBalancing) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(45 * 60 + 4 * HOUR);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_TRUE(pack.out.verdict_current);
  EXPECT_LT(pack.out.spread_end_mV, pack.out.spread_start_mV);
  EXPECT_LT(pack.out.high_dV_dmV, pack.out.median_dV_dmV - 30);
  EXPECT_EQ(pack.out.fastest[0] % 10, 4);  // Cell numbers count from 1, the high cells are 4, 14, 24...
}

TEST(BalancingDetector, WholePackDriftIsNotBalancing) {
  Pack pack;
  pack.drift_mV_h = -3.0f;
  pack.run(45 * 60 + 4 * HOUR);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::NotDetected);
}

TEST(BalancingDetector, CalculatingUntilSettledAndMeasuredTwoHours) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(44 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(2 * HOUR);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(2 * 60);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
}

TEST(BalancingDetector, RelaxationBeforeTheBaselineIsIgnored) {
  Pack pack;
  pack.bleed_mV_h = -20.0f;  // The high cells relax fast, but only in the first 30 minutes
  pack.run(30 * 60);
  pack.bleed_mV_h = 0;
  pack.high_extra_mV = 5;  // Where they ended up, held from then on
  pack.run(15 * 60 + 4 * HOUR);
  EXPECT_NE(pack.out.verdict, BalancingVerdict::Detected);
}

TEST(BalancingDetector, CurrentEndsTheRest) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(45 * 60 + HOUR);
  pack.run(1, 50);  // 5 A
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::RestTooShort);

  pack.run(45 * 60 + 3 * HOUR);  // A long rest gives a verdict
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  pack.run(1, -50);  // which stays on show, marked as from the last rest
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_FALSE(pack.out.verdict_current);
  pack.run(1, 15);  // 1.5 A is still rest
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
}

TEST(BalancingDetector, CellsWithinNoiseAreInconclusive) {
  Pack pack;
  pack.high_extra_mV = 0;
  pack.run(45 * 60 + 3 * HOUR);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::SmallSpread);
}

TEST(BalancingDetector, LfpOnThePlateauIsInconclusive) {
  Pack pack;
  pack.base_mV = 3300;
  pack.drift_mV_h = 0;
  for (uint32_t s = 0; s < 45 * 60 + 3 * HOUR; s++) {
    for (uint8_t i = 0; i < CELLS; i++) {
      pack.cells[i] = 3300 + (i % 10 == 3 ? 15 : i % 4);
    }
    pack.detector.update(s * 1000u, 0, pack.cells, CELLS, true, pack.out);
  }
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::LfpPlateau);
}

TEST(BalancingDetector, CellCountChangeStartsOver) {
  Pack pack;
  pack.run(45 * 60 + HOUR);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  pack.detector.update(pack.now_s * 1000u, 0, pack.cells, CELLS - 1, false, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  EXPECT_EQ(pack.out.phase_s, 0u);
}

TEST(BalancingDetector, BalancingStatusFollowsTheCurrentRest) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(45 * 60 + HOUR);
  EXPECT_EQ(balancing_status_from(pack.out), BALANCING_STATUS_UNKNOWN);  // Still measuring
  pack.run(2 * HOUR);
  EXPECT_EQ(balancing_status_from(pack.out), BALANCING_STATUS_ACTIVE);
  pack.run(1, 50);  // The verdict stays on the page, but is no longer about now
  EXPECT_EQ(balancing_status_from(pack.out), BALANCING_STATUS_UNKNOWN);

  Pack idle;
  idle.run(45 * 60 + 3 * HOUR);
  EXPECT_EQ(balancing_status_from(idle.out), BALANCING_STATUS_READY);

  Pack even;
  even.high_extra_mV = 0;
  even.run(45 * 60 + 3 * HOUR);  // Inconclusive
  EXPECT_EQ(balancing_status_from(even.out), BALANCING_STATUS_UNKNOWN);
}
