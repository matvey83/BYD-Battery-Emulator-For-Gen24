#include <gtest/gtest.h>
#include <algorithm>

#include "../Software/src/battery/balancing_detector.h"

namespace {

// The tests write the cells in whole mV, as before; the detector takes raw 0.1 mV readings
uint16_t dmV_buffer[MAX_AMOUNT_CELLS + 1];
const uint16_t* dmV(const uint16_t* cells_mV, uint16_t count) {
  for (uint16_t i = 0; i < count && i < MAX_AMOUNT_CELLS + 1; i++) {
    dmV_buffer[i] = (uint16_t)(cells_mV[i] * 10);
  }
  return dmV_buffer;
}

constexpr uint8_t CELLS = 96;
constexpr uint32_t HOUR = 3600;
constexpr uint16_t THRESHOLD = 4000;  // Non-LFP; the voltage gate tests pass their own

// A pack at rest, one sample a second. Ten high cells start 15 mV above the rest; every cell drifts
// down 0.5 mV/h (relaxation, self-discharge), and a balancing pack bleeds the high cells 2 mV/h more.
// Readings carry a deterministic +-1 mV of ADC noise.
struct Pack {
  uint16_t base_mV = 4100;
  uint16_t threshold_mV = THRESHOLD;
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
      detector.update(now_s * 1000u, current_dA, dmV(cells, CELLS), CELLS, threshold_mV, out);
    }
  }
};

}  // namespace

TEST(BalancingDetector, HighCellsFallingFasterIsBalancing) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(60 * 60 + 4 * HOUR);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_TRUE(pack.out.verdict_current);
  EXPECT_LT(pack.out.spread_end_mV, pack.out.spread_start_mV);
  EXPECT_LT(pack.out.high_dV_dmV, pack.out.median_dV_dmV);  // The high cells fell faster than the median
  EXPECT_EQ(pack.out.fastest[0] % 10, 4);  // Cell numbers count from 1, the high cells are 4, 14, 24...
}

TEST(BalancingDetector, WholePackDriftIsNotBalancing) {
  Pack pack;
  pack.drift_mV_h = -3.0f;
  pack.run(60 * 60 + 4 * HOUR);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::NotDetected);
}

TEST(BalancingDetector, CalculatingUntilSettledAndDetectedFromThirtyMinutes) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(59 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(29 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(3 * 60);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);  // Reported from 30 minutes of measuring on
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
  pack.run(60 * 60 + 20 * 60);
  pack.run(1, 50);  // 5 A
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::RestTooShort);

  pack.run(60 * 60 + 3 * HOUR);  // A long rest gives a verdict
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  pack.run(1, -50);  // which stays on show, marked as from the last rest
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_FALSE(pack.out.verdict_current);
  pack.run(1, 15);  // 1.5 A ends the rest
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
  pack.run(1, 9);  // 0.9 A is rest
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  pack.run(1, -10);  // 1.0 A ends the rest
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
}

TEST(BalancingDetector, CellsWithinNoiseAreInconclusive) {
  Pack pack;
  pack.high_extra_mV = 0;
  pack.run(60 * 60 + 3 * HOUR);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::SmallSpread);
}

TEST(BalancingDetector, SameRuleOnTheLfpPlateau) {
  Pack idle;  // LFP on its plateau, above the 3.35 V gate, no bleed
  idle.threshold_mV = 3350;
  idle.base_mV = 3360;
  idle.run(60 * 60 + 3 * HOUR);
  EXPECT_EQ(idle.out.verdict, BalancingVerdict::NotDetected);

  Pack bleeding;
  bleeding.threshold_mV = 3350;
  bleeding.base_mV = 3360;
  bleeding.bleed_mV_h = -2.0f;
  bleeding.run(60 * 60 + 3 * HOUR);
  EXPECT_EQ(bleeding.out.verdict, BalancingVerdict::Detected);
}

TEST(BalancingDetector, CellCountChangeStartsOver) {
  Pack pack;
  pack.run(60 * 60 + HOUR);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  pack.detector.update(pack.now_s * 1000u, 0, dmV(pack.cells, CELLS - 1), CELLS - 1, THRESHOLD, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  EXPECT_EQ(pack.out.phase_s, 0u);
}
// Same pack as Pack, but the clock starts at start_ms, so millis() can wrap during the rest
static void run_from(Pack& pack, uint32_t start_ms, uint32_t seconds, int32_t current_dA = 0) {
  for (uint32_t s = 0; s < seconds; s++, pack.now_s++) {
    const float hours = pack.now_s / 3600.0f;
    for (uint8_t i = 0; i < CELLS; i++) {
      const bool high = i % 10 == 3;
      const float mV = pack.base_mV + (i % 4) + (high ? pack.high_extra_mV : 0) + pack.drift_mV_h * hours +
                       (high ? pack.bleed_mV_h * hours : 0) + (int)((pack.now_s * 7 + i * 13) % 3) - 1;
      pack.cells[i] = (uint16_t)(mV + 0.5f);
    }
    pack.detector.update(start_ms + pack.now_s * 1000u, current_dA, dmV(pack.cells, CELLS), CELLS, THRESHOLD, pack.out);
  }
}

TEST(BalancingDetector, MillisWraparoundKeepsTheRestTiming) {
  Pack plain;
  plain.bleed_mV_h = -2.0f;
  Pack wrapped;
  wrapped.bleed_mV_h = -2.0f;
  const uint32_t start = 0u - 30u * 60u * 1000u;  // Wraps 30 minutes into settling
  run_from(plain, 0, 59 * 60);
  run_from(wrapped, start, 59 * 60);
  EXPECT_EQ(wrapped.out.phase, BalancingRestPhase::Settling);
  EXPECT_EQ(wrapped.out.phase_s, plain.out.phase_s);
  run_from(plain, 0, 29 * 60);
  run_from(wrapped, start, 29 * 60);
  EXPECT_EQ(wrapped.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(wrapped.out.phase_s, plain.out.phase_s);
  EXPECT_EQ(wrapped.out.verdict, BalancingVerdict::None);
  run_from(plain, 0, 2 * HOUR - 29 * 60);
  run_from(wrapped, start, 2 * HOUR - 29 * 60);
  run_from(plain, 0, 2 * HOUR + 5 * 60);
  run_from(wrapped, start, 2 * HOUR + 5 * 60);
  EXPECT_EQ(wrapped.out.verdict, BalancingVerdict::Detected);
  EXPECT_EQ(wrapped.out.verdict, plain.out.verdict);
  EXPECT_EQ(wrapped.out.spread_start_mV, plain.out.spread_start_mV);
  EXPECT_EQ(wrapped.out.spread_end_mV, plain.out.spread_end_mV);

  // Wrap during measuring: rest starts 3 h before the wrap
  Pack late;
  late.bleed_mV_h = -2.0f;
  const uint32_t late_start = 0u - 3u * HOUR * 1000u;
  Pack plain_late;
  plain_late.bleed_mV_h = -2.0f;
  run_from(late, late_start, 60 * 60 + 4 * HOUR);
  run_from(plain_late, 0, 60 * 60 + 4 * HOUR);
  EXPECT_EQ(late.out.verdict, BalancingVerdict::Detected);
  EXPECT_EQ(late.out.verdict, plain_late.out.verdict);
  EXPECT_EQ(late.out.phase_s, plain_late.out.phase_s);
  EXPECT_EQ(late.out.spread_end_mV, plain_late.out.spread_end_mV);
}

TEST(BalancingDetector, PartialZeroReadingsDoNotDisturbTheBaseline) {
  Pack plain;
  plain.bleed_mV_h = -2.0f;
  Pack partial;
  partial.bleed_mV_h = -2.0f;
  run_from(plain, 0, 60 * 60 + HOUR);
  run_from(partial, 0, 60 * 60 + HOUR);
  // Cells 3 and 20 read 0 mV for five minutes while measuring
  const uint32_t until = 60 * 60 + 2 * HOUR + 5 * 60;
  while (plain.now_s < until) {
    run_from(plain, 0, 1);
    const uint32_t s = partial.now_s;
    const float hours = s / 3600.0f;
    for (uint8_t i = 0; i < CELLS; i++) {
      const bool high = i % 10 == 3;
      const float mV = partial.base_mV + (i % 4) + (high ? partial.high_extra_mV : 0) + partial.drift_mV_h * hours +
                       (high ? partial.bleed_mV_h * hours : 0) + (int)((s * 7 + i * 13) % 3) - 1;
      partial.cells[i] = (s < 60 * 60 + HOUR + 5 * 60 && (i == 3 || i == 20)) ? 0 : (uint16_t)(mV + 0.5f);
    }
    partial.detector.update(s * 1000u, 0, dmV(partial.cells, CELLS), CELLS, THRESHOLD, partial.out);
    partial.now_s++;
    EXPECT_EQ(partial.out.phase, BalancingRestPhase::Measuring);
  }
  EXPECT_EQ(partial.out.verdict, BalancingVerdict::Detected);
  EXPECT_EQ(partial.out.spread_start_mV, plain.out.spread_start_mV);
  EXPECT_NEAR(partial.out.spread_end_mV, plain.out.spread_end_mV, 1);
}

TEST(BalancingDetector, CellNeverReadEndsTheRest) {
  BalancingDetector fresh;
  BalancingInference out;
  uint16_t cells[CELLS];
  std::fill(cells, cells + CELLS, 4100);
  cells[5] = 0;  // Never read since boot
  fresh.update(0, 0, dmV(cells, CELLS), CELLS, THRESHOLD, out);
  EXPECT_EQ(out.phase, BalancingRestPhase::NotAtRest);
}

TEST(BalancingDetector, InvalidCellCountsAreIgnored) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(60 * 60 + 20 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  pack.detector.update(pack.now_s * 1000u, 0, dmV(pack.cells, 0), 0, THRESHOLD, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::RestTooShort);

  uint16_t many[MAX_AMOUNT_CELLS + 1];
  std::fill(many, many + MAX_AMOUNT_CELLS + 1, 4100);
  BalancingDetector detector;
  BalancingInference out;
  for (uint32_t s = 0; s < 60; s++) {
    detector.update(s * 1000u, 0, dmV(many, MAX_AMOUNT_CELLS + 1), MAX_AMOUNT_CELLS + 1, THRESHOLD, out);
  }
  EXPECT_EQ(out.phase, BalancingRestPhase::NotAtRest);
  EXPECT_EQ(out.verdict, BalancingVerdict::None);

  // The largest valid count works
  for (uint32_t s = 0; s < 60; s++) {
    detector.update(s * 1000u, 0, dmV(many, MAX_AMOUNT_CELLS), MAX_AMOUNT_CELLS, THRESHOLD, out);
  }
  EXPECT_EQ(out.phase, BalancingRestPhase::Settling);
}

TEST(BalancingDetector, TwoDetectorsKeepSeparateState) {
  Pack balancing;
  balancing.bleed_mV_h = -2.0f;
  Pack idle;
  for (uint32_t s = 0; s < 60 * 60 + 3 * HOUR; s++) {
    run_from(balancing, 0, 1);
    run_from(idle, 0, 1);
  }
  EXPECT_EQ(balancing.out.verdict, BalancingVerdict::Detected);
  EXPECT_EQ(idle.out.verdict, BalancingVerdict::NotDetected);

  idle.run(1, 50);  // Only the second pack starts drawing current
  EXPECT_EQ(idle.out.phase, BalancingRestPhase::NotAtRest);
  EXPECT_EQ(balancing.out.phase, BalancingRestPhase::Measuring);
  EXPECT_TRUE(balancing.out.verdict_current);
}

TEST(BalancingDetector, RestartWhileMeasuringStartsANewWindowWithoutSettling) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(60 * 60 + 3 * HOUR);
  ASSERT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  ASSERT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  ASSERT_TRUE(pack.out.verdict_current);
  ASSERT_GT(pack.out.phase_s, 2 * HOUR);

  // The commanded mode changes: the window before had balancing, the new one does not
  pack.bleed_mV_h = 0.0f;
  pack.detector.restart_measurement(pack.now_s * 1000u, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.phase_s, 0u);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);  // Stays on show
  EXPECT_FALSE(pack.out.verdict_current);                   // but marked as from the earlier window

  pack.run(1);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);  // No settling again
  EXPECT_LE(pack.out.phase_s, 1u);

  pack.run(59 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_FALSE(pack.out.verdict_current);  // Not measured for 60 minutes yet
  pack.run(2 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_TRUE(pack.out.verdict_current);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::NotDetected);  // Judged against the new baseline
  EXPECT_GE(pack.out.window_s, HOUR);
  EXPECT_LT(pack.out.window_s, HOUR + 3 * 60);
}

TEST(BalancingDetector, RestartWhileMeasuringBeforeAnyVerdict) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(60 * 60 + 20 * 60);
  ASSERT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  ASSERT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.detector.restart_measurement(pack.now_s * 1000u, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.phase_s, 0u);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(2 * HOUR + 2 * 60);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_TRUE(pack.out.verdict_current);
}

TEST(BalancingDetector, RestartWhileSettlingOrNotAtRestDoesNothing) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(20 * 60);
  ASSERT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  const BalancingInference before = pack.out;
  pack.detector.restart_measurement(pack.now_s * 1000u, pack.out);
  EXPECT_EQ(pack.out.phase, before.phase);
  EXPECT_EQ(pack.out.phase_s, before.phase_s);
  EXPECT_EQ(pack.out.verdict, before.verdict);

  // The settling timer keeps running from the start of the rest
  pack.run(40 * 60 + 2);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_LE(pack.out.phase_s, 1u);

  // Not at rest: nothing changes either
  pack.run(3 * HOUR);
  ASSERT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  pack.run(1, 50);
  ASSERT_EQ(pack.out.phase, BalancingRestPhase::NotAtRest);
  const BalancingInference idle = pack.out;
  pack.detector.restart_measurement(pack.now_s * 1000u, pack.out);
  EXPECT_EQ(pack.out.phase, idle.phase);
  EXPECT_EQ(pack.out.phase_s, idle.phase_s);
  EXPECT_EQ(pack.out.verdict, idle.verdict);
  EXPECT_EQ(pack.out.verdict_current, idle.verdict_current);
}

TEST(BalancingDetector, BelowTheVoltageGateNothingIsDetected) {
  for (uint16_t threshold : {(uint16_t)3350, (uint16_t)4000}) {
    Pack pack;
    pack.threshold_mV = threshold;
    pack.bleed_mV_h = -2.0f;
    pack.base_mV = threshold - 40;  // Highest cell stays below the gate
    pack.run(60 * 60 + 4 * HOUR);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::VoltageTooLow);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
    EXPECT_EQ(pack.out.min_max_cell_mV, threshold);
  }
}

TEST(BalancingDetector, AtTheVoltageGateDetectionRunsNormally) {
  for (uint16_t threshold : {(uint16_t)3350, (uint16_t)4000}) {
    Pack pack;
    pack.threshold_mV = threshold;
    pack.bleed_mV_h = -2.0f;
    pack.high_extra_mV = 0;
    pack.base_mV = threshold;  // Every cell is at or above the gate, even with the +-1 mV noise
    pack.run(10 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
    pack.high_extra_mV = 15;
    pack.base_mV = threshold + 20;
    pack.run(60 * 60 + 3 * HOUR);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  }
}

TEST(BalancingDetector, DroppingBelowTheVoltageGateEndsTheRest) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(60 * 60 + 3 * HOUR);
  ASSERT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  pack.base_mV = 3900;
  pack.run(5 * 60);  // The smoothed cells take a few minutes to follow the drop
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::VoltageTooLow);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);  // Stays on show
  EXPECT_FALSE(pack.out.verdict_current);                   // but marked as from the last rest

  // Back above the gate, the rest starts over with the settling time
  pack.base_mV = 4100;
  pack.run(10 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
}

// Every cell at the same voltage, so the highest cell sits right at `level_mV` apart from the noise
static void run_flat(Pack& pack, uint16_t level_mV, uint32_t seconds) {
  for (uint32_t s = 0; s < seconds; s++, pack.now_s++) {
    for (uint8_t i = 0; i < CELLS; i++) {
      pack.cells[i] = (uint16_t)(level_mV + (int)((pack.now_s * 7 + i * 13) % 3) - 1);  // +-1 mV noise
    }
    pack.detector.update(pack.now_s * 1000u, 0, dmV(pack.cells, CELLS), CELLS, pack.threshold_mV, pack.out);
  }
}

TEST(BalancingDetector, NoiseAtTheVoltageGateDoesNotResetTheRest) {
  for (uint16_t threshold : {(uint16_t)3350, (uint16_t)4000}) {
    Pack pack;
    pack.threshold_mV = threshold;
    run_flat(pack, threshold, 20 * 60);
    ASSERT_EQ(pack.out.phase, BalancingRestPhase::Settling);
    const uint32_t settled_s = pack.out.phase_s;
    EXPECT_GE(settled_s, 20 * 60 - 1);

    run_flat(pack, threshold, 40 * 60 + 2);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);  // Settling was not restarted

    run_flat(pack, threshold, 2 * HOUR + 2 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
    EXPECT_NE(pack.out.verdict, BalancingVerdict::None);  // Reached a verdict (inconclusive: no spread)
    EXPECT_TRUE(pack.out.verdict_current);
  }
}

TEST(BalancingDetector, VoltageGateHasTenMillivoltHysteresis) {
  for (uint16_t threshold : {(uint16_t)3350, (uint16_t)4000}) {
    Pack pack;
    pack.threshold_mV = threshold;

    // Just below the threshold the gate stays closed
    run_flat(pack, threshold - 3, 5 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::VoltageTooLow);

    run_flat(pack, threshold + 2, 20 * 60);
    ASSERT_EQ(pack.out.phase, BalancingRestPhase::Settling);

    // Inside the 10 mV band the rest carries on
    run_flat(pack, threshold - 6, 10 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
    EXPECT_GE(pack.out.phase_s, 25 * 60);  // Counting on from before the drop, not restarted

    // Below threshold - 10 mV it closes (give the smoothing a few minutes to follow)
    run_flat(pack, threshold - 15, 5 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::VoltageTooLow);

    // Closed: inside the band is not enough to open it again
    run_flat(pack, threshold - 5, 5 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::VoltageTooLow);

    // Back at the threshold it opens, and the rest starts with the settling time
    run_flat(pack, threshold + 2, 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Settling);
    EXPECT_LE(pack.out.phase_s, 60u);
  }
}

// Modeled on a real Model 3 LFP rest with no balancing: the cells sagged off the top knee from about
// 3494-3568 mV to about 3404-3438 mV over 2 h, and the spread shrank from 74 to 34 mV. The high cells
// fell faster than the low ones, which used to look like balancing.
TEST(BalancingDetector, LfpTopKneeSagIsInconclusiveNotBalancing) {
  Pack pack;
  pack.threshold_mV = 3350;
  const uint32_t settle = BalancingDetector::SETTLE_S;
  const uint32_t span = 2 * HOUR;
  for (uint32_t s = 0; s <= settle + span; s++, pack.now_s++) {
    const float f = s <= settle ? 0.0f : (float)(s - settle) / span;  // Held during settling, then sagging
    for (uint8_t i = 0; i < CELLS; i++) {
      const float q = (float)i / (CELLS - 1);  // Lowest cell to highest cell
      const float start = 3494.0f + 74.0f * q, end = 3404.0f + 34.0f * q;
      pack.cells[i] = (uint16_t)(start + f * (end - start) + (int)((s * 7 + i * 13) % 3) - 1 + 0.5f);
    }
    pack.detector.update(pack.now_s * 1000u, 0, dmV(pack.cells, CELLS), CELLS, 3350, pack.out);
  }
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_LT(pack.out.spread_end_mV, pack.out.spread_start_mV);
  EXPECT_LT(pack.out.median_dV_dmV, -300);  // Median fell well over 15 mV/h
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::MedianSag);
}

// Modeled on a real Model 3 LFP rest where balancing worked: the high cells fell about 9-10 mV/h
// while the median fell about 3 mV/h, over several hours.
TEST(BalancingDetector, LfpBalancingWithSlowMedianDriftIsDetected) {
  Pack pack;
  pack.threshold_mV = 3350;
  const uint32_t settle = BalancingDetector::SETTLE_S;
  for (uint32_t s = 0; s <= settle + 4 * HOUR; s++, pack.now_s++) {
    const float hours = s <= settle ? 0.0f : (s - settle) / 3600.0f;
    for (uint8_t i = 0; i < CELLS; i++) {
      const bool high = i % 10 == 3;  // Ten high cells, 40 mV above the rest
      const float mV =
          3500.0f + (i % 4) + (high ? 40.0f - 9.5f * hours : -3.0f * hours) + (int)((s * 7 + i * 13) % 3) - 1;
      pack.cells[i] = (uint16_t)(mV + 0.5f);
    }
    pack.detector.update(pack.now_s * 1000u, 0, dmV(pack.cells, CELLS), CELLS, 3350, pack.out);
  }
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_NEAR(pack.out.median_dV_dmV, -120, 15);  // About 3 mV/h over 4 h
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::None);
}

// Raw 0.1 mV readings, one sample a second. Cells are spread evenly from -spread/2 to +spread/2
// around 4100 mV. Balancing shrinks every cell's offset in proportion to it, by k per hour.
// Readings carry uniform noise of +-noise_dmV (in 0.1 mV), from a deterministic generator.
struct RawPack {
  float spread_dmV = 140;
  float k_per_h = 0.0f;
  float noise_dmV = 0.4f;  // 0.04 mV, quiet DRIVE
  float drift_dmV_h = -5.0f;
  bool correlated = true;
  bool uncorrelated_drift = false;
  BalancingDetector detector;
  BalancingInference out;
  uint16_t cells[CELLS] = {};
  uint32_t now_s = 0;
  uint32_t rng = 12345;

  float noise() {
    rng = rng * 1664525u + 1013904223u;
    return ((rng >> 8) & 0xFFFF) / 65535.0f * 2.0f * noise_dmV - noise_dmV;
  }
  float offset(uint8_t k) const { return -spread_dmV / 2 + spread_dmV * k / (CELLS - 1); }

  void run(uint32_t seconds, int32_t current_dA = 0) {
    for (uint32_t s = 0; s < seconds; s++, now_s++) {
      const float hours = now_s / 3600.0f;
      for (uint8_t i = 0; i < CELLS; i++) {
        const float x = offset(i);
        float y = x;
        if (correlated) {
          y = x * (1.0f - k_per_h * hours);
        } else {
          // Same offsets and the same changes, but the change is not tied to the starting offset
          y = x - offset((uint8_t)((i * 37) % CELLS)) * k_per_h * hours;
        }
        if (uncorrelated_drift) {
          y += ((i * 53) % 7 - 3) * 0.3f * hours;
        }
        const float v = 41000.0f + y + drift_dmV_h * hours + noise();
        cells[i] = (uint16_t)(v + 0.5f);
      }
      detector.update(now_s * 1000u, current_dA, cells, CELLS, THRESHOLD, out);
    }
  }
};

TEST(BalancingDetector, RawQuietDriveSlowBleedIsDetectedAtThirtyMinutes) {
  RawPack pack;
  pack.k_per_h = 0.037f;
  pack.run(BalancingDetector::SETTLE_S + 29 * 60);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::None);
  pack.run(2 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
  EXPECT_NEAR(pack.out.spread_start_mV, 14, 1);
}

TEST(BalancingDetector, RawNoisyConditioningSlowBleedIsDetectedAtThirtyMinutes) {
  RawPack pack;
  pack.k_per_h = 0.037f;
  pack.noise_dmV = 3.0f;  // 0.30 mV
  pack.run(BalancingDetector::SETTLE_S + 31 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);
}

TEST(BalancingDetector, RawWideSpreadSlowBleedIsDetectedAtThirtyMinutes) {
  for (float noise : {0.4f, 3.0f}) {
    RawPack pack;
    pack.spread_dmV = 260;
    pack.k_per_h = 0.037f;
    pack.noise_dmV = noise;
    pack.run(BalancingDetector::SETTLE_S + 31 * 60);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected) << noise;
    EXPECT_NEAR(pack.out.spread_start_mV, 26, 1);
  }
}

TEST(BalancingDetector, RawFlatNoiseIsNotDetected) {
  for (float noise : {0.4f, 3.0f}) {
    RawPack pack;
    pack.noise_dmV = noise;
    pack.run(BalancingDetector::SETTLE_S + 45 * 60);
    EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::None) << noise;  // Still measuring, no verdict before 60 min
    pack.run(16 * 60);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::NotDetected) << noise;
    pack.run(2 * HOUR);
    EXPECT_EQ(pack.out.verdict, BalancingVerdict::NotDetected) << noise;
  }
}

TEST(BalancingDetector, RawUncorrelatedDriftIsNotDetected) {
  RawPack pack;
  pack.k_per_h = 0.037f;
  pack.correlated = false;
  pack.run(BalancingDetector::SETTLE_S + 2 * HOUR);
  EXPECT_NE(pack.out.verdict, BalancingVerdict::Detected);
}

TEST(BalancingDetector, RawProportionalSagIsInconclusive) {
  RawPack pack;
  pack.k_per_h = 0.037f;
  pack.drift_dmV_h = -200.0f;  // Median falls 20 mV/h
  pack.run(BalancingDetector::SETTLE_S + 61 * 60);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(pack.out.reason, BalancingInconclusive::MedianSag);
}

TEST(BalancingDetector, SpreadIsReportedFromTheBaselineAverageAndTheCurrentEstimate) {
  RawPack pack;
  pack.spread_dmV = 260;
  pack.noise_dmV = 0.0f;
  pack.drift_dmV_h = 0.0f;
  pack.run(BalancingDetector::SETTLE_S + 61 * 60);
  EXPECT_EQ(pack.out.spread_start_mV, 26);
  EXPECT_EQ(pack.out.spread_end_mV, 26);

  RawPack flat;  // All cells equal: var(x) = 0 and var(y) = 0, no division by zero
  flat.spread_dmV = 0;
  flat.noise_dmV = 0.0f;
  flat.run(BalancingDetector::SETTLE_S + 61 * 60);
  EXPECT_EQ(flat.out.verdict, BalancingVerdict::Inconclusive);
  EXPECT_EQ(flat.out.reason, BalancingInconclusive::SmallSpread);
  EXPECT_EQ(flat.out.spread_start_mV, 0);
}

TEST(BalancingDetector, SlopeLimitFollowsTheStartingSpread) {
  EXPECT_NEAR(BalancingDetector::slope_limit(140), -0.0070f, 0.00005f);
  EXPECT_NEAR(BalancingDetector::slope_limit(240), -0.004083f, 0.00005f);
  EXPECT_NEAR(BalancingDetector::slope_limit(300), -0.0041f, 0.00005f);
  EXPECT_LT(BalancingDetector::slope_limit(100), -0.0090f);
}

TEST(BalancingDetector, SkipSettleStartsMeasuringWhileSettling) {
  Pack pack;
  pack.bleed_mV_h = -2.0f;
  pack.run(20 * 60);
  ASSERT_EQ(pack.out.phase, BalancingRestPhase::Settling);
  pack.detector.skip_settle(pack.now_s * 1000u, pack.out);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.phase_s, 0u);

  pack.run(1);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);  // Settling is not waited out
  EXPECT_LE(pack.out.phase_s, 1u);
  pack.run(2 * HOUR + 2 * 60);
  EXPECT_EQ(pack.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(pack.out.verdict, BalancingVerdict::Detected);  // Judged against the baseline taken at the skip
  EXPECT_GE(pack.out.window_s, 2 * HOUR);
  EXPECT_LT(pack.out.window_s, 2 * HOUR + 3 * 60);
}

TEST(BalancingDetector, SkipSettleDoesNothingOutsideSettling) {
  // Not at rest
  Pack idle;
  idle.detector.skip_settle(0, idle.out);
  idle.run(1, 50);
  ASSERT_EQ(idle.out.phase, BalancingRestPhase::NotAtRest);
  idle.detector.skip_settle(idle.now_s * 1000u, idle.out);
  EXPECT_EQ(idle.out.phase, BalancingRestPhase::NotAtRest);
  idle.run(1);
  EXPECT_EQ(idle.out.phase, BalancingRestPhase::Settling);
  EXPECT_LE(idle.out.phase_s, 1u);  // The rest still settles from its start

  // Measuring: the baseline and the window stay
  Pack measuring;
  measuring.bleed_mV_h = -2.0f;
  measuring.run(BalancingDetector::SETTLE_S + HOUR);
  ASSERT_EQ(measuring.out.phase, BalancingRestPhase::Measuring);
  const uint32_t phase_s = measuring.out.phase_s;
  measuring.detector.skip_settle(measuring.now_s * 1000u, measuring.out);
  EXPECT_EQ(measuring.out.phase, BalancingRestPhase::Measuring);
  EXPECT_EQ(measuring.out.phase_s, phase_s);
  measuring.run(1);
  EXPECT_EQ(measuring.out.phase_s, phase_s + 1);

  // Below the voltage gate
  Pack low;
  low.bleed_mV_h = -2.0f;
  low.base_mV = THRESHOLD - 40;
  low.run(30 * 60);
  ASSERT_EQ(low.out.phase, BalancingRestPhase::VoltageTooLow);
  low.detector.skip_settle(low.now_s * 1000u, low.out);
  EXPECT_EQ(low.out.phase, BalancingRestPhase::VoltageTooLow);
  low.run(1);
  EXPECT_EQ(low.out.phase, BalancingRestPhase::VoltageTooLow);
}

TEST(BalancingDetector, SkipSettleDoesNothingBeforeEveryCellWasRead) {
  BalancingDetector detector;
  BalancingInference out;
  uint16_t cells[CELLS];
  std::fill(cells, cells + CELLS, 4100);
  cells[5] = 0;  // Never read since boot
  for (uint32_t s = 0; s < 10 * 60; s++) {
    detector.update(s * 1000u, 0, dmV(cells, CELLS), CELLS, THRESHOLD, out);
  }
  ASSERT_EQ(out.phase, BalancingRestPhase::NotAtRest);
  detector.skip_settle(10 * 60 * 1000u, out);
  EXPECT_EQ(out.phase, BalancingRestPhase::NotAtRest);
  detector.update(10 * 60 * 1000u, 0, dmV(cells, CELLS), CELLS, THRESHOLD, out);
  EXPECT_EQ(out.phase, BalancingRestPhase::NotAtRest);
}
