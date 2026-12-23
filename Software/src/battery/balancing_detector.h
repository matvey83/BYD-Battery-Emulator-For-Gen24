#ifndef BALANCING_DETECTOR_H
#define BALANCING_DETECTOR_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include "../datalayer/datalayer.h"

/* Infers cell balancing from cell voltages, for packs whose BMS does not report it (Tesla sends no
   balancing flag, current or bleed mask). A bleeding cell falls faster than the others. Over hours
   at rest, with the pack-wide relaxation, self-discharge and temperature drift removed by
   subtracting the median change, balancing shows as all of: the spread shrinking, the high cells
   falling clearly faster than the median, and the higher a cell started the more it fell.

   update() runs once a second. Each cell is smoothed (about 30 s) against 1-2 mV of ADC noise. A
   rest starts when the current drops below 1 A; the first 60 minutes are skipped so the relaxation
   after charging does not look like balancing, then the baseline is taken. From 2 hours of
   measuring on, the verdict is worked out once a minute. When the median cell falls faster than
   15 mV/h the pack is sagging off the top knee, which shrinks the spread like balancing does, so the
   verdict is inconclusive (MedianSag). Current coming back ends the rest; the
   verdict stays on show, marked as from the last rest. */
class BalancingDetector {
 public:
  static constexpr int32_t REST_CURRENT_dA = 10;  // At rest while |current| < 1.0 A
  static constexpr uint32_t SETTLE_S = 60u * 60u;
  static constexpr uint32_t MIN_MEASURE_S = 2u * 60u * 60u;
  static constexpr uint32_t EVALUATE_EVERY_S = 60u;
  static constexpr uint16_t GATE_HYSTERESIS_mV = 10;   // Once passed, the voltage gate closes this far below
  static constexpr uint16_t MIN_SPREAD_mV = 5;         // Below this the cells are within noise
  static constexpr uint16_t HIGH_ABOVE_MEDIAN_mV = 5;  // A high cell, at the baseline
  static constexpr int32_t HIGH_DROP_dmV = 30;         // High cells fall 3 mV more than the median
  static constexpr int32_t SPREAD_NOISE_mV = 2;
  static constexpr float MAX_CORRELATION = -0.3f;            // Start voltage against change, over all cells
  static constexpr int32_t MAX_MEDIAN_DROP_dmV_PER_H = 150;  // Median falling faster is pack sag, 15.0 mV/h
  // Slow bleed: a second, stricter way to Detected, for balancing that only moves the high cells a
  // fraction of a mV an hour, which needs 1-2 mV of drop to clear the rule above. It asks for less
  // drop, but for a clearly proportional pattern (stronger correlation) and a spread that shrinks
  static constexpr int32_t SLOW_SPREAD_NOISE_dmV = 5;  // Spread shrank by at least 0.5 mV
  static constexpr int32_t SLOW_SPREAD_RISE_dmV = 10;  // Spread never grew more than 1.0 mV past the start
  static constexpr int32_t SLOW_HIGH_DROP_dmV = 10;    // High cells fell 1.0 mV more than the median
  static constexpr float SLOW_MAX_CORRELATION = -0.65f;

  // Starts a new measuring window from now, without waiting out the settling time again. Only does
  // something once the rest has settled and is measuring; while settling or not at rest it changes
  // nothing. A verdict from the window before stays on show, marked as from an earlier window.
  void restart_measurement(uint32_t now_ms, BalancingInference& out) {
    if (!at_rest_ || !measuring_) {
      return;
    }
    if (out.verdict != BalancingVerdict::None) {
      out.verdict_current = false;
    }
    take_baseline(now_ms);
    out.phase = BalancingRestPhase::Measuring;
    out.phase_s = 0;
  }

  // Takes the baseline now instead of waiting out the settling time, for a pack the user knows has
  // been at rest for hours already. Only does something while the rest is settling; measuring, not
  // at rest, below the voltage gate or before every cell was read it changes nothing.
  void skip_settle(uint32_t now_ms, BalancingInference& out) {
    if (!at_rest_ || measuring_ || out.phase != BalancingRestPhase::Settling) {
      return;
    }
    take_baseline(now_ms);
    out.phase = BalancingRestPhase::Measuring;
    out.phase_s = 0;
  }

  // min_max_cell_mV: detection only runs while the highest smoothed cell is at least this high
  // (3350 mV for LFP, 4000 mV otherwise). Below it the rest is ended and the phase is VoltageTooLow.
  // Once the gate has passed, it only closes again below min_max_cell_mV - GATE_HYSTERESIS_mV, so
  // ADC noise right at the threshold does not keep resetting the settling time.
  void update(uint32_t now_ms, int32_t current_dA, const uint16_t* cells_mV, uint8_t cells, uint16_t min_max_cell_mV,
              BalancingInference& out) {
    out.min_max_cell_mV = min_max_cell_mV;
    if (cells == 0 || cells > MAX_AMOUNT_CELLS) {
      end_rest(out);
      cells_ = 0;
      gate_open_ = false;
      return;
    }
    if (cells != cells_) {  // First reading, or the cell count changed: start over
      end_rest(out);
      cells_ = cells;
      std::fill(ema_q8_, ema_q8_ + MAX_AMOUNT_CELLS, 0);
    }

    const bool quiet = abs(current_dA) < REST_CURRENT_dA;
    if (!quiet) {
      end_rest(out);  // Before the loaded sample reaches the averages
    }
    bool all_read = true;
    for (uint8_t i = 0; i < cells_; i++) {
      const int32_t v = (int32_t)cells_mV[i] * 256;
      if (cells_mV[i] == 0) {
        all_read = all_read && ema_q8_[i] != 0;
      } else if (ema_q8_[i] == 0) {
        ema_q8_[i] = v;
      } else {
        ema_q8_[i] += (v - ema_q8_[i]) / 32;
      }
    }
    // Highest smoothed cell, mV * 256 (the raw reading only for a cell the averages have not seen)
    int32_t max_q8 = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      const int32_t v = ema_q8_[i] != 0 ? ema_q8_[i] : (int32_t)cells_mV[i] * 256;
      max_q8 = std::max(max_q8, v);
    }
    if (max_q8 != 0) {
      if (gate_open_) {
        const uint16_t close_below_mV =
            min_max_cell_mV > GATE_HYSTERESIS_mV ? (uint16_t)(min_max_cell_mV - GATE_HYSTERESIS_mV) : 0;
        gate_open_ = max_q8 >= (int32_t)close_below_mV * 256;
      } else {
        gate_open_ = max_q8 >= (int32_t)min_max_cell_mV * 256;
      }
      if (!gate_open_) {
        end_rest(out);
        out.phase = BalancingRestPhase::VoltageTooLow;
        return;
      }
    }
    if (!quiet) {
      return;
    }
    if (!all_read) {
      end_rest(out);
      return;
    }

    if (!at_rest_) {
      at_rest_ = true;
      rest_start_ms_ = now_ms;
    }
    if (!measuring_) {
      out.phase = BalancingRestPhase::Settling;
      out.phase_s = (now_ms - rest_start_ms_) / 1000u;
      if (out.phase_s < SETTLE_S) {
        return;
      }
      take_baseline(now_ms);
    }

    out.phase = BalancingRestPhase::Measuring;
    out.phase_s = (now_ms - baseline_ms_) / 1000u;
    max_spread_dmV_ = std::max(max_spread_dmV_, spread_now_dmV());
    if (out.phase_s >= MIN_MEASURE_S && now_ms - last_evaluation_ms_ >= EVALUATE_EVERY_S * 1000u) {
      last_evaluation_ms_ = now_ms;
      evaluate(out.phase_s, out);
    }
  }

 private:
  // Smoothed cell voltage in 0.1 mV. The baseline and the spreads are kept in 0.1 mV as well, so a
  // slow bleed of a fraction of a mV an hour is not lost to whole-mV rounding (up to 0.5 mV a cell)
  uint16_t dmV(uint8_t i) const { return (uint16_t)((ema_q8_[i] * 10 + 128) / 256); }

  static uint16_t to_mV(uint16_t dmV) { return (uint16_t)((dmV + 5) / 10); }

  uint16_t spread_now_dmV() const {
    uint16_t lo = UINT16_MAX, hi = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      lo = std::min(lo, dmV(i));
      hi = std::max(hi, dmV(i));
    }
    return hi - lo;
  }

  void take_baseline(uint32_t now_ms) {
    uint16_t sorted[MAX_AMOUNT_CELLS];
    for (uint8_t i = 0; i < cells_; i++) {
      baseline_dmV_[i] = dmV(i);
      sorted[i] = baseline_dmV_[i];
    }
    std::nth_element(sorted, sorted + cells_ / 2, sorted + cells_);
    baseline_median_dmV_ = sorted[cells_ / 2];
    spread_start_dmV_ = spread_now_dmV();
    max_spread_dmV_ = spread_start_dmV_;
    baseline_ms_ = now_ms;
    last_evaluation_ms_ = now_ms;
    measuring_ = true;
  }

  // Works out the verdict for the window so far from the smoothed cells against the baseline
  void evaluate(uint32_t window_s, BalancingInference& out) const {
    int16_t dv[MAX_AMOUNT_CELLS];  // Change of each cell since the baseline, 0.1 mV
    int16_t sorted[MAX_AMOUNT_CELLS];
    for (uint8_t i = 0; i < cells_; i++) {
      dv[i] = (int16_t)((int32_t)dmV(i) - (int32_t)baseline_dmV_[i]);
      sorted[i] = dv[i];
    }
    std::nth_element(sorted, sorted + cells_ / 2, sorted + cells_);
    const int16_t median = sorted[cells_ / 2];

    int32_t high_sum = 0, high_count = 0;
    double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      if (baseline_dmV_[i] >= baseline_median_dmV_ + HIGH_ABOVE_MEDIAN_mV * 10) {
        high_sum += dv[i];
        high_count++;
      }
      const double x = baseline_dmV_[i], y = dv[i];
      sx += x;
      sy += y;
      sxx += x * x;
      syy += y * y;
      sxy += x * y;
    }
    const double n = cells_;
    const double cov = sxy - sx * sy / n, var_x = sxx - sx * sx / n, var_y = syy - sy * sy / n;
    const float correlation = (var_x > 0 && var_y > 0) ? (float)(cov / sqrt(var_x * var_y)) : 0.0f;

    out.window_s = window_s;
    out.spread_start_mV = to_mV(spread_start_dmV_);
    out.spread_end_mV = to_mV(spread_now_dmV());
    out.median_dV_dmV = median;
    out.high_dV_dmV = high_count ? (int16_t)(high_sum / high_count) : 0;
    for (uint8_t k = 0; k < 3; k++) {  // The three cells that fell most against the median
      out.fastest[k] = 0;
      for (uint8_t i = 0; i < cells_; i++) {
        const bool taken = (k > 0 && out.fastest[0] == i + 1) || (k > 1 && out.fastest[1] == i + 1);
        if (!taken && dv[i] < median && (out.fastest[k] == 0 || dv[i] < dv[out.fastest[k] - 1])) {
          out.fastest[k] = i + 1;
        }
      }
    }

    out.reason = BalancingInconclusive::None;
    const uint16_t spread_end_dmV = spread_now_dmV();
    const bool spread_falls = spread_end_dmV + SPREAD_NOISE_mV * 10 <= spread_start_dmV_ &&
                              max_spread_dmV_ <= spread_start_dmV_ + SPREAD_NOISE_mV * 10;
    const bool slow_spread_falls = spread_end_dmV + SLOW_SPREAD_NOISE_dmV <= spread_start_dmV_ &&
                                   max_spread_dmV_ <= spread_start_dmV_ + SLOW_SPREAD_RISE_dmV;
    const bool median_sags =
        median < 0 && (int64_t)(-median) * 3600 > (int64_t)MAX_MEDIAN_DROP_dmV_PER_H * (int64_t)window_s;
    if (spread_start_dmV_ < MIN_SPREAD_mV * 10 || high_count == 0) {
      out.verdict = BalancingVerdict::Inconclusive;
      out.reason = BalancingInconclusive::SmallSpread;
    } else if (median_sags) {
      out.verdict = BalancingVerdict::Inconclusive;
      out.reason = BalancingInconclusive::MedianSag;
    } else if ((spread_falls && high_sum / high_count - median <= -HIGH_DROP_dmV && correlation <= MAX_CORRELATION) ||
               (slow_spread_falls && high_sum / high_count - median <= -SLOW_HIGH_DROP_dmV &&
                correlation <= SLOW_MAX_CORRELATION)) {
      out.verdict = BalancingVerdict::Detected;
    } else {
      out.verdict = BalancingVerdict::NotDetected;
    }
    out.verdict_current = true;
  }

  void end_rest(BalancingInference& out) {
    if (measuring_ && !out.verdict_current) {  // Measured, but not for long enough
      evaluate(out.phase_s, out);
      out.verdict = BalancingVerdict::Inconclusive;
      out.reason = BalancingInconclusive::RestTooShort;
    }
    out.verdict_current = false;
    out.phase = BalancingRestPhase::NotAtRest;
    out.phase_s = 0;
    at_rest_ = false;
    measuring_ = false;
  }

  int32_t ema_q8_[MAX_AMOUNT_CELLS] = {};         // Smoothed cell voltage, mV * 256
  uint16_t baseline_dmV_[MAX_AMOUNT_CELLS] = {};  // 0.1 mV
  uint32_t rest_start_ms_ = 0;
  uint32_t baseline_ms_ = 0;
  uint32_t last_evaluation_ms_ = 0;
  uint16_t baseline_median_dmV_ = 0;  // 0.1 mV
  uint16_t spread_start_dmV_ = 0;     // 0.1 mV
  uint16_t max_spread_dmV_ = 0;       // 0.1 mV
  uint8_t cells_ = 0;
  bool at_rest_ = false;
  bool measuring_ = false;
  bool gate_open_ = false;  // The highest smoothed cell passed min_max_cell_mV
};

#endif
