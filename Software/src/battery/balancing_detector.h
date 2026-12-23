#ifndef BALANCING_DETECTOR_H
#define BALANCING_DETECTOR_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include "../datalayer/datalayer.h"

/* Infers cell balancing from cell voltages, for packs whose BMS does not report it (Tesla sends no
   balancing flag, current or bleed mask). Balancing moves every cell towards the pack median, in
   proportion to how far it started from it, so the offset of each cell from the median shrinks by
   about the same share. Pack-wide drift (relaxation, self-discharge, temperature) moves all cells
   alike and drops out when the offsets are compared.

   update() runs once a second on the raw 0.1 mV cell readings. A rest starts when the current drops
   below 1 A; the first 60 minutes are skipped so the relaxation after charging does not look like
   balancing. Measuring then starts: the baseline is the average of the first 3 minutes, and the
   current estimate is an EMA of the smoothed cells with a time constant of 150 s. From 30 minutes of measuring on, the
   verdict is worked out once a minute. The least squares slope of the change of each cell's offset
   against its baseline offset is the share of the offset removed, negative when balancing; the
   correlation tells how evenly the cells follow that. When the median cell falls faster than
   15 mV/h the pack is sagging off the top knee, which shrinks the offsets like balancing does, so
   the verdict is inconclusive (MedianSag). Before 60 minutes only a Detected verdict is reported;
   from 60 minutes on the verdict is reported either way and keeps being updated once a minute.
   Current coming back ends the rest; the verdict stays on show, marked as from the last rest. */
class BalancingDetector {
 public:
  static constexpr int32_t REST_CURRENT_dA = 10;  // At rest while |current| < 1.0 A
  static constexpr uint32_t SETTLE_S = 60u * 60u;
  static constexpr uint32_t BASELINE_AVG_S = 180u;       // Baseline: average of the first 3 min of measuring
  static constexpr int32_t CELL_EMA_DIVISOR = 32;        // Per-cell smoothing against ADC noise, about 32 s
  static constexpr int32_t CURRENT_EMA_TAU_S = 150;      // Current estimate: EMA of the smoothed cells, 150 s
  static constexpr uint32_t EARLY_DETECT_S = 30u * 60u;  // From here a Detected verdict is reported
  static constexpr uint32_t MIN_MEASURE_S = 60u * 60u;   // From here any verdict is reported
  static constexpr uint32_t EVALUATE_EVERY_S = 60u;
  static constexpr uint16_t GATE_HYSTERESIS_mV = 10;   // Once passed, the voltage gate closes this far below
  static constexpr int32_t MIN_START_SPREAD_dmV = 50;  // Below 5.0 mV at the baseline the cells are within noise
  static constexpr float MAX_CORRELATION = -0.60f;     // Baseline offset against change of offset, over all cells
  static constexpr float SLOPE_LIMIT_FLOOR = -0.0041f;
  static constexpr float SLOPE_REF_dmV_FACTOR = -0.98f;      // -0.098 / spread_start_mV, spread in 0.1 mV
  static constexpr int32_t MAX_MEDIAN_DROP_dmV_PER_H = 150;  // Median falling faster is pack sag, 15.0 mV/h

  // slope_limit = min(-0.0041, -0.98 / spread_start_dmV): -0.0070 at 14 mV, -0.0041 from 24 mV on,
  // steeper below 14 mV
  static float slope_limit(uint16_t spread_start_dmV) {
    if (spread_start_dmV == 0) {
      return SLOPE_LIMIT_FLOOR;
    }
    return std::min(SLOPE_LIMIT_FLOOR, SLOPE_REF_dmV_FACTOR / (float)spread_start_dmV);
  }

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
  // been at rest for an hour or more already. Only does something while the rest is settling; measuring,
  // not at rest, below the voltage gate or before every cell was read it changes nothing.
  void skip_settle(uint32_t now_ms, BalancingInference& out) {
    if (!at_rest_ || measuring_ || out.phase != BalancingRestPhase::Settling) {
      return;
    }
    take_baseline(now_ms);
    out.phase = BalancingRestPhase::Measuring;
    out.phase_s = 0;
  }

  // cells_dmV: raw cell readings in 0.1 mV, 0 for a cell not read.
  // min_max_cell_mV: detection only runs while the highest smoothed cell is at least this high
  // (3350 mV for LFP, 4000 mV otherwise). Below it the rest is ended and the phase is VoltageTooLow.
  // Once the gate has passed, it only closes again below min_max_cell_mV - GATE_HYSTERESIS_mV, so
  // ADC noise right at the threshold does not keep resetting the settling time.
  void update(uint32_t now_ms, int32_t current_dA, const uint16_t* cells_dmV, uint8_t cells, uint16_t min_max_cell_mV,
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
      const int32_t v = (int32_t)cells_dmV[i] * 256;
      if (cells_dmV[i] == 0) {
        all_read = all_read && ema_q8_[i] != 0;
      } else if (ema_q8_[i] == 0) {
        ema_q8_[i] = v;
      } else {
        ema_q8_[i] += (v - ema_q8_[i]) / CELL_EMA_DIVISOR;
      }
    }
    // Highest smoothed cell, 0.1 mV * 256 (the raw reading only for a cell the averages have not seen)
    int32_t max_q8 = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      const int32_t v = ema_q8_[i] != 0 ? ema_q8_[i] : (int32_t)cells_dmV[i] * 256;
      max_q8 = std::max(max_q8, v);
    }
    if (max_q8 != 0) {
      if (gate_open_) {
        const uint16_t close_below_mV =
            min_max_cell_mV > GATE_HYSTERESIS_mV ? (uint16_t)(min_max_cell_mV - GATE_HYSTERESIS_mV) : 0;
        gate_open_ = max_q8 >= (int32_t)close_below_mV * 2560;
      } else {
        gate_open_ = max_q8 >= (int32_t)min_max_cell_mV * 2560;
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
    for (uint8_t i = 0; i < cells_; i++) {
      if (baseline_samples_ < BASELINE_AVG_S) {
        baseline_sum_q8_[i] += ema_q8_[i];
      }
      current_q8_[i] += (ema_q8_[i] - current_q8_[i]) / CURRENT_EMA_TAU_S;
    }
    if (baseline_samples_ < BASELINE_AVG_S) {
      baseline_samples_++;
    }
    if (out.phase_s >= EARLY_DETECT_S && baseline_samples_ >= BASELINE_AVG_S &&
        now_ms - last_evaluation_ms_ >= EVALUATE_EVERY_S * 1000u) {
      last_evaluation_ms_ = now_ms;
      evaluate(out.phase_s, out);
    }
  }

 private:
  // Smoothed cell voltage in 0.1 mV * 256
  static int32_t baseline_q8(uint32_t sum_q8, uint32_t samples) { return (int32_t)((sum_q8 + samples / 2) / samples); }

  static uint16_t to_mV_from_q8(int32_t q8) { return (uint16_t)((q8 + 1280) / 2560); }

  template <typename Value>
  static int32_t spread_q8(uint8_t cells, Value value) {
    int32_t lo = INT32_MAX, hi = 0;
    for (uint8_t i = 0; i < cells; i++) {
      lo = std::min(lo, value(i));
      hi = std::max(hi, value(i));
    }
    return hi - lo;
  }

  void take_baseline(uint32_t now_ms) {
    std::fill(baseline_sum_q8_, baseline_sum_q8_ + MAX_AMOUNT_CELLS, 0u);
    baseline_samples_ = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      current_q8_[i] = ema_q8_[i];
    }
    baseline_ms_ = now_ms;
    last_evaluation_ms_ = now_ms;
    measuring_ = true;
  }

  // Works out the verdict for the window so far from the current estimate against the baseline average
  void evaluate(uint32_t window_s, BalancingInference& out) {
    const uint32_t samples = baseline_samples_;
    auto base = [&](uint8_t i) {
      return baseline_q8(baseline_sum_q8_[i], samples);
    };
    auto cur = [&](uint8_t i) {
      return current_q8_[i];
    };
    int32_t sorted[MAX_AMOUNT_CELLS];  // Scratch: medians, then the change of each cell against the median
    for (uint8_t i = 0; i < cells_; i++) {
      sorted[i] = base(i);
    }
    std::nth_element(sorted, sorted + cells_ / 2, sorted + cells_);
    const int32_t base_med = sorted[cells_ / 2];
    for (uint8_t i = 0; i < cells_; i++) {
      sorted[i] = cur(i);
    }
    std::nth_element(sorted, sorted + cells_ / 2, sorted + cells_);
    const int32_t cur_med = sorted[cells_ / 2];

    double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
    int32_t high_sum = 0, high_count = 0;
    for (uint8_t i = 0; i < cells_; i++) {
      const double x = (double)(base(i) - base_med) / 2560.0;  // 0.1 mV
      const double y = (double)((cur(i) - cur_med) - (base(i) - base_med)) / 2560.0;
      sorted[i] = (cur(i) - cur_med) - (base(i) - base_med);  // Change against the median
      sx += x;
      sy += y;
      sxx += x * x;
      syy += y * y;
      sxy += x * y;
      if (base(i) - base_med >= 50 * 256) {  // High cells: 5.0 mV or more above the median, at the baseline
        high_sum += ((cur(i) - base(i)) - (cur_med - base_med)) / 256;
        high_count++;
      }
    }
    const double n = cells_;
    const double cov = sxy - sx * sy / n, var_x = sxx - sx * sx / n, var_y = syy - sy * sy / n;
    const float correlation = (var_x > 0 && var_y > 0) ? (float)(cov / sqrt(var_x * var_y)) : 0.0f;
    const float slope = var_x > 0 ? (float)(cov / var_x) : 0.0f;

    const int32_t spread_start_q8 = spread_q8(cells_, [&](uint8_t i) { return base(i); });
    const int32_t spread_end_q8 = spread_q8(cells_, [&](uint8_t i) { return cur(i); });
    out.window_s = window_s;
    out.spread_start_mV = to_mV_from_q8(spread_start_q8);
    out.spread_end_mV = to_mV_from_q8(spread_end_q8);
    out.median_dV_dmV = (int16_t)((cur_med - base_med) / 256);
    out.high_dV_dmV = high_count ? (int16_t)(high_sum / high_count + (cur_med - base_med) / 256) : 0;
    for (uint8_t k = 0; k < 3; k++) {  // The three cells that fell most against the median
      out.fastest[k] = 0;
      for (uint8_t i = 0; i < cells_; i++) {
        const bool taken = (k > 0 && out.fastest[0] == i + 1) || (k > 1 && out.fastest[1] == i + 1);
        if (!taken && sorted[i] < 0 && (out.fastest[k] == 0 || sorted[i] < sorted[out.fastest[k] - 1])) {
          out.fastest[k] = i + 1;
        }
      }
    }

    // The baseline is centered half the averaging time after its start, and the current estimate lags
    // a linear drift by about its time constant, so the median change covers this much time
    const int64_t elapsed_s = (int64_t)window_s - (int64_t)BASELINE_AVG_S / 2 - CELL_EMA_DIVISOR - CURRENT_EMA_TAU_S;
    const int32_t median_dmV = (cur_med - base_med) / 256;
    const bool median_sags = median_dmV < 0 && elapsed_s > 0 &&
                             (int64_t)(-median_dmV) * 3600 > (int64_t)MAX_MEDIAN_DROP_dmV_PER_H * elapsed_s;

    out.reason = BalancingInconclusive::None;
    BalancingVerdict verdict;
    BalancingInconclusive reason = BalancingInconclusive::None;
    if (spread_start_q8 < MIN_START_SPREAD_dmV * 256) {
      verdict = BalancingVerdict::Inconclusive;
      reason = BalancingInconclusive::SmallSpread;
    } else if (median_sags) {
      verdict = BalancingVerdict::Inconclusive;
      reason = BalancingInconclusive::MedianSag;
    } else if (slope <= slope_limit((uint16_t)(spread_start_q8 / 256)) && correlation <= MAX_CORRELATION) {
      verdict = BalancingVerdict::Detected;
    } else {
      verdict = BalancingVerdict::NotDetected;
    }

    // Before 60 minutes only a detection is reported; otherwise measuring goes on without a verdict
    if (window_s < MIN_MEASURE_S && verdict != BalancingVerdict::Detected) {
      return;
    }
    out.verdict = verdict;
    out.reason = reason;
    out.verdict_current = true;
  }

  void end_rest(BalancingInference& out) {
    if (measuring_ && !out.verdict_current) {  // Measured, but not for long enough
      out.verdict = BalancingVerdict::Inconclusive;
      out.reason = BalancingInconclusive::RestTooShort;
    }
    out.verdict_current = false;
    out.phase = BalancingRestPhase::NotAtRest;
    out.phase_s = 0;
    at_rest_ = false;
    measuring_ = false;
    baseline_samples_ = 0;
  }

  int32_t ema_q8_[MAX_AMOUNT_CELLS] = {};            // Smoothed cell voltage, 0.1 mV * 256
  uint32_t baseline_sum_q8_[MAX_AMOUNT_CELLS] = {};  // Sum of the smoothed cells over the baseline, 0.1 mV * 256
  int32_t current_q8_[MAX_AMOUNT_CELLS] = {};        // Current estimate, 0.1 mV * 256
  uint32_t rest_start_ms_ = 0;
  uint32_t baseline_ms_ = 0;
  uint32_t last_evaluation_ms_ = 0;
  uint32_t baseline_samples_ = 0;
  uint8_t cells_ = 0;
  bool at_rest_ = false;
  bool measuring_ = false;
  bool gate_open_ = false;  // The highest smoothed cell passed min_max_cell_mV
};

#endif
