#ifndef DISPLAY_MODES_H
#define DISPLAY_MODES_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../datalayer/module_grouping.h"

// OLED page selected in Settings. Stored as NVM uint8 DISPMODE.
// 0 Status (today's tall SOC and rotating pages), 1 Health, 2 Cell bars, 3 Cycle.
// A missing key or any other value is Status.
enum class DisplayMode : uint8_t { Status = 0, Health = 1, CellBars = 2, Cycle = 3 };

inline DisplayMode display_mode_from_raw(uint32_t raw) {
  return raw <= 3 ? static_cast<DisplayMode>(raw) : DisplayMode::Status;
}

// How long Cycle leaves each page up: Status, then Health, then Cell bars.
static constexpr uint32_t DISPLAY_CYCLE_PAGE_MS = 5000;

// Page for a Cycle run that has been going for elapsed_ms. Unsigned elapsed wraps safely.
// 0 Status, 5000 Health, 10000 Cell bars, 15000 Status again.
inline DisplayMode display_cycle_page(uint32_t elapsed_ms) {
  static constexpr DisplayMode pages[] = {DisplayMode::Status, DisplayMode::Health, DisplayMode::CellBars};
  const uint32_t index = (elapsed_ms / DISPLAY_CYCLE_PAGE_MS) % (sizeof(pages) / sizeof(pages[0]));
  return pages[index];
}

// Loaded from DISPMODE in init_stored_settings(). Default Status.
extern DisplayMode user_selected_display_mode;

// Last good reading stays on the glass this long after it stops being live, then the row is "--".
static constexpr uint32_t DISPLAY_VALUE_HOLD_MS = 30UL * 60UL * 1000UL;

// live updates the stamp. Otherwise the previous reading is kept until the hold expires.
inline bool display_hold_current(bool live, bool* known, uint32_t* stamp_ms, uint32_t now_ms) {
  if (live) {
    *known = true;
    *stamp_ms = now_ms;
    return true;
  }
  if (*known && (uint32_t)(now_ms - *stamp_ms) <= DISPLAY_VALUE_HOLD_MS) {
    return true;
  }
  *known = false;
  return false;
}

// Nonnegative half-up division. 3.2 Ah in tenths (32/10) is 3; 1.50 (150/100) is 2; 1.49 is 1.
inline uint32_t round_half_up(uint32_t numerator, uint32_t denominator) {
  return (numerator + denominator / 2u) / denominator;
}

// One health frame. Flags are independent: a missing CAC does not blank SOC.
// Capacity and the SOH operands are 0.1 kWh. CAC is 0.1 Ah. SOC is 0.01 %. Brick SOC is 0.1 %.
struct HealthInputs {
  bool soc = false;
  uint16_t soc_pptt = 0;
  bool capacity = false;
  uint16_t capacity_x10 = 0;
  bool soh = false;
  uint16_t soh_current_x10 = 0;
  uint16_t soh_new_x10 = 0;
  bool imbalance = false;
  uint16_t imbalance_mV = 0;
  bool cac = false;
  uint16_t cac_min_x10 = 0;
  uint16_t cac_max_x10 = 0;
  uint16_t cac_avg_x10 = 0;
  bool socimb = false;
  uint16_t soc_min_x10 = 0;
  uint16_t soc_max_x10 = 0;
};

struct HealthHold {
  bool soc_known = false;
  bool capacity_known = false;
  bool soh_known = false;
  bool imbalance_known = false;
  bool cac_known = false;
  bool socimb_known = false;
  uint32_t soc_ms = 0;
  uint32_t capacity_ms = 0;
  uint32_t soh_ms = 0;
  uint32_t imbalance_ms = 0;
  uint32_t cac_ms = 0;
  uint32_t socimb_ms = 0;
  HealthInputs saved{};
};

struct HealthRows {
  char line[8][22];
};

inline void health_pad(char dest[22], const char* text) {
  memset(dest, ' ', 21);
  dest[21] = '\0';
  size_t n = strlen(text);
  if (n > 21) {
    n = 21;
  }
  memcpy(dest, text, n);
}

inline HealthInputs health_hold_step(HealthHold& hold, const HealthInputs& live, uint32_t now_ms) {
  if (live.soc) {
    hold.saved.soc_pptt = live.soc_pptt;
  }
  if (live.capacity) {
    hold.saved.capacity_x10 = live.capacity_x10;
  }
  if (live.soh) {
    hold.saved.soh_current_x10 = live.soh_current_x10;
    hold.saved.soh_new_x10 = live.soh_new_x10;
  }
  if (live.imbalance) {
    hold.saved.imbalance_mV = live.imbalance_mV;
  }
  if (live.cac) {
    hold.saved.cac_min_x10 = live.cac_min_x10;
    hold.saved.cac_max_x10 = live.cac_max_x10;
    hold.saved.cac_avg_x10 = live.cac_avg_x10;
  }
  if (live.socimb) {
    hold.saved.soc_min_x10 = live.soc_min_x10;
    hold.saved.soc_max_x10 = live.soc_max_x10;
  }

  HealthInputs shown = hold.saved;
  shown.soc = display_hold_current(live.soc, &hold.soc_known, &hold.soc_ms, now_ms);
  shown.capacity = display_hold_current(live.capacity, &hold.capacity_known, &hold.capacity_ms, now_ms);
  shown.soh = display_hold_current(live.soh, &hold.soh_known, &hold.soh_ms, now_ms);
  shown.imbalance = display_hold_current(live.imbalance, &hold.imbalance_known, &hold.imbalance_ms, now_ms);
  shown.cac = display_hold_current(live.cac, &hold.cac_known, &hold.cac_ms, now_ms);
  shown.socimb = display_hold_current(live.socimb, &hold.socimb_known, &hold.socimb_ms, now_ms);
  return shown;
}

inline void format_kwh_token(char* dest, size_t n, uint16_t x10) {
  if ((x10 % 10u) == 0) {
    snprintf(dest, n, "%u", (unsigned)(x10 / 10u));
  } else {
    snprintf(dest, n, "%u.%u", (unsigned)(x10 / 10u), (unsigned)(x10 % 10u));
  }
}

inline void format_health(const HealthInputs& in, HealthRows& rows) {
  char tmp[40];

  if (!in.soc || in.soc_pptt > 10000) {
    health_pad(rows.line[0], "SOC --");
  } else {
    snprintf(tmp, sizeof tmp, "SOC %u%%", (unsigned)round_half_up(in.soc_pptt, 100));
    health_pad(rows.line[0], tmp);
  }

  if (!in.capacity) {
    health_pad(rows.line[1], "CAPACITY --");
  } else {
    snprintf(tmp, sizeof tmp, "CAPACITY %u.%ukWh", (unsigned)(in.capacity_x10 / 10u),
             (unsigned)(in.capacity_x10 % 10u));
    health_pad(rows.line[1], strlen(tmp) <= 21 ? tmp : "CAPACITY --");
  }

  if (!in.soh || in.soh_current_x10 == 0 || in.soh_new_x10 == 0) {
    health_pad(rows.line[2], "SOH --");
  } else {
    char current_kwh[8];
    char new_kwh[8];
    format_kwh_token(current_kwh, sizeof current_kwh, in.soh_current_x10);
    format_kwh_token(new_kwh, sizeof new_kwh, in.soh_new_x10);
    const unsigned pct = (unsigned)round_half_up((uint32_t)in.soh_current_x10 * 100u, in.soh_new_x10);
    snprintf(tmp, sizeof tmp, "SOH %u%% (%s/%skWh)", pct, current_kwh, new_kwh);
    if (strlen(tmp) > 21) {
      snprintf(tmp, sizeof tmp, "SOH %u%% %s/%s", pct, current_kwh, new_kwh);
    }
    if (strlen(tmp) > 21) {
      snprintf(tmp, sizeof tmp, "SOH %u%% %u/%u", pct, (unsigned)round_half_up(in.soh_current_x10, 10),
               (unsigned)round_half_up(in.soh_new_x10, 10));
    }
    health_pad(rows.line[2], strlen(tmp) <= 21 ? tmp : "SOH --");
  }

  if (!in.imbalance) {
    health_pad(rows.line[3], "CELL IMBAL --");
  } else {
    snprintf(tmp, sizeof tmp, "CELL IMBAL %umV", (unsigned)in.imbalance_mV);
    health_pad(rows.line[3], strlen(tmp) <= 21 ? tmp : "CELL IMBAL --");
  }

  if (!in.cac || in.cac_max_x10 < in.cac_min_x10) {
    health_pad(rows.line[4], "CAC --");
    health_pad(rows.line[5], "CAC IMBAL --");
  } else {
    const unsigned lo = (unsigned)round_half_up(in.cac_min_x10, 10);
    const unsigned hi = (unsigned)round_half_up(in.cac_max_x10, 10);
    snprintf(tmp, sizeof tmp, "CAC %u - %uAh", lo, hi);
    health_pad(rows.line[4], strlen(tmp) <= 21 ? tmp : "CAC --");

    const uint32_t delta_x10 = (uint32_t)in.cac_max_x10 - in.cac_min_x10;
    const unsigned delta_ah = (unsigned)round_half_up(delta_x10, 10);
    if (in.cac_avg_x10 == 0) {
      snprintf(tmp, sizeof tmp, "CAC IMBAL %uAh --%%", delta_ah);
    } else {
      const unsigned pct = (unsigned)round_half_up(delta_x10 * 100u, in.cac_avg_x10);
      snprintf(tmp, sizeof tmp, "CAC IMBAL %uAh  %u%%", delta_ah, pct);
    }
    health_pad(rows.line[5], strlen(tmp) <= 21 ? tmp : "CAC IMBAL --");
  }

  if (!in.socimb || in.soc_max_x10 < in.soc_min_x10 || in.soc_max_x10 > 1000) {
    health_pad(rows.line[6], "SOC IMBAL --");
  } else {
    const unsigned pct = (unsigned)round_half_up((uint32_t)in.soc_max_x10 - in.soc_min_x10, 10);
    snprintf(tmp, sizeof tmp, "SOC IMBAL %u%%", pct);
    health_pad(rows.line[6], strlen(tmp) <= 21 ? tmp : "SOC IMBAL --");
  }

  health_pad(rows.line[7], "");
}

// Cell bars. One column per cell on the 56px under the text row, centered in 128.
// Same scale as the web cell monitor (cellmonitor_html.cpp): bottom = lowest cell - 20 mV,
// top = highest cell + 20 mV, linear, plus a 10% floor. Heights round to the nearest pixel.
// A missing cell (0 mV) is a 1px dot, never a bar.
// 1px gaps come from ModuleGrouping (the same tables as the web cell monitor),
// and only when the brick count matches a known layout. If bars plus gaps would
// exceed 128px, the gaps are dropped and the cells stay packed.
// When those gaps are drawn, each module also gets a floor bracket: bars stop
// at y=60, y=61 stays empty, y=62 lights only the group's first and last
// columns, and y=63 is a solid line across the group's cells. Without grouping
// the bars still use the full 56px down to y=63.
static constexpr uint16_t CELL_BAR_PAD_MV = 20;
static constexpr uint8_t CELL_BAR_PX = 56;
static constexpr uint8_t CELL_BAR_BRACKET_ROWS = 3;
static constexpr uint8_t CELL_BAR_LINE_Y = 63;
static constexpr uint8_t CELL_BAR_TICK_Y = CELL_BAR_LINE_Y - 1;
static constexpr uint8_t CELL_BAR_DOT_PX = 1;
static constexpr uint16_t CELL_BAR_MAX_CELLS = 128;
static constexpr uint8_t CELL_BAR_NO_CELL = 0xFF;

struct CellScale {
  bool have = false;
  uint16_t min_mV = 0;
  uint16_t max_mV = 0;
  uint32_t span_mV = 2u * CELL_BAR_PAD_MV;
};

inline CellScale cell_voltage_scale(const uint16_t* mv, uint16_t count) {
  CellScale scale;
  if (mv == nullptr || count == 0) {
    return scale;
  }
  const uint16_t n = count > CELL_BAR_MAX_CELLS ? CELL_BAR_MAX_CELLS : count;
  bool any = false;
  uint16_t min_mV = 0;
  uint16_t max_mV = 0;
  for (uint16_t i = 0; i < n; i++) {
    if (mv[i] == 0) {
      continue;
    }
    if (!any || mv[i] < min_mV) {
      min_mV = mv[i];
    }
    if (!any || mv[i] > max_mV) {
      max_mV = mv[i];
    }
    any = true;
  }
  if (!any) {
    return scale;
  }
  scale.have = true;
  scale.min_mV = min_mV;
  scale.max_mV = max_mV;
  scale.span_mV = (uint32_t)(max_mV - min_mV) + 2u * CELL_BAR_PAD_MV;
  return scale;
}

// Web: (mV - bottom) * 180 / span + 20 of 200px. Here: max_px * (span + 9 * above) / (10 * span), rounded.
inline uint8_t cell_bar_height(uint16_t mv, const CellScale& scale, uint8_t max_px = CELL_BAR_PX) {
  if (!scale.have || mv == 0) {
    return CELL_BAR_DOT_PX;
  }
  const uint32_t lifted_mV = (uint32_t)mv + CELL_BAR_PAD_MV;
  uint32_t above = lifted_mV > scale.min_mV ? lifted_mV - scale.min_mV : 0;
  if (above > scale.span_mV) {
    above = scale.span_mV;
  }
  const uint32_t den = 10u * scale.span_mV;
  return (uint8_t)(((uint32_t)max_px * (scale.span_mV + 9u * above) + den / 2u) / den);
}

// column[x] is 0 (side padding or a 1px module gap), 1 (missing cell) or a bar of up to bar_max_px.
// Brackets are filled only when 1px module gaps are actually drawn.
struct CellBarSpan {
  uint8_t x0;
  uint8_t x1;
};

struct CellBarLayout {
  uint8_t column[128];
  uint8_t bar_max_px;
  uint8_t bar_base_y;
  bool brackets;
  uint8_t bracket_count;
  CellBarSpan bracket[ModuleGrouping::MAX_MODULES];
  // Cell drawn in each screen column, CELL_BAR_NO_CELL for side padding and module gaps.
  uint8_t cell_at[128];
};

// False when there is no valid cell to scale against.
inline bool layout_cell_bars(const ModuleGrouping& grouping, const uint16_t* mv, uint16_t count, CellBarLayout& out) {
  memset(&out, 0, sizeof(out));
  memset(out.cell_at, CELL_BAR_NO_CELL, sizeof(out.cell_at));
  out.bar_max_px = CELL_BAR_PX;
  out.bar_base_y = CELL_BAR_LINE_Y;
  if (mv == nullptr || count == 0) {
    return false;
  }
  const uint16_t n = count > CELL_BAR_MAX_CELLS ? CELL_BAR_MAX_CELLS : count;
  const CellScale scale = cell_voltage_scale(mv, n);
  if (!scale.have) {
    return false;
  }

  uint16_t gaps = 0;
  const bool grouped =
      count <= CELL_BAR_MAX_CELLS && grouping.known() && grouping.module_count >= 2 && grouping.brick_total() == n;
  if (grouped) {
    gaps = (uint16_t)(grouping.module_count - 1);
    if ((uint16_t)(n + gaps) > 128) {
      gaps = 0;
    }
  }
  if (gaps != 0) {
    out.brackets = true;
    out.bar_max_px = CELL_BAR_PX - CELL_BAR_BRACKET_ROWS;
    out.bar_base_y = CELL_BAR_LINE_Y - CELL_BAR_BRACKET_ROWS;
  }

  uint16_t x = (uint16_t)((128u - (n + gaps)) / 2u);
  uint8_t module_i = 0;
  uint8_t taken = 0;
  uint8_t span_x0 = (uint8_t)x;
  for (uint16_t i = 0; i < n; i++) {
    if (gaps != 0 && taken == grouping.bricks_in_module[module_i]) {
      out.bracket[out.bracket_count++] = CellBarSpan{span_x0, (uint8_t)(x - 1)};
      x++;
      module_i++;
      taken = 0;
      span_x0 = (uint8_t)x;
    }
    out.column[x] = mv[i] == 0 ? CELL_BAR_DOT_PX : cell_bar_height(mv[i], scale, out.bar_max_px);
    out.cell_at[x] = (uint8_t)i;
    x++;
    taken++;
  }
  if (gaps != 0) {
    out.bracket[out.bracket_count++] = CellBarSpan{span_x0, (uint8_t)(x - 1)};
  }
  return true;
}

inline bool layout_cell_bars(const ModuleGrouping& grouping, const uint16_t* mv, uint16_t count, uint8_t column[128]) {
  CellBarLayout layout;
  if (!layout_cell_bars(grouping, mv, count, layout)) {
    memset(column, 0, 128);
    return false;
  }
  memcpy(column, layout.column, 128);
  return true;
}

inline bool format_cell_header(char dest[22], uint16_t min_mV, uint16_t max_mV) {
  if (max_mV < min_mV) {
    return false;
  }
  const unsigned delta = (unsigned)(max_mV - min_mV);
  int n = snprintf(dest, 22, "%u.%03u-%u.%03uV  %umV", (unsigned)(min_mV / 1000u), (unsigned)(min_mV % 1000u),
                   (unsigned)(max_mV / 1000u), (unsigned)(max_mV % 1000u), delta);
  if (n < 0 || n > 21) {
    n = snprintf(dest, 22, "%u.%03u-%u.%03uV %umV", (unsigned)(min_mV / 1000u), (unsigned)(min_mV % 1000u),
                 (unsigned)(max_mV / 1000u), (unsigned)(max_mV % 1000u), delta);
  }
  return n >= 0 && n <= 21;
}

// Tesla reports number_of_cells only after its first scan, which can take minutes. Until then the
// cells received so far are shown: up to the last non-zero voltage. A reported count is used as is.
inline uint16_t cell_count_to_show(const uint16_t* mv, uint16_t reported, uint16_t max) {
  if (reported != 0 || mv == nullptr) {
    return reported;
  }
  uint16_t n = max;
  while (n > 0 && mv[n - 1] == 0) {
    n--;
  }
  return n;
}

// Balancing bars blink: shown for one second, hidden for the next. The Cell bars page redraws at 1 Hz,
// so each redraw is the other phase.
inline bool cell_bar_blink_off(uint32_t now_ms) {
  return ((now_ms / 1000u) & 1u) != 0;
}

// Blanks the bar of every cell that is balancing, so only those bars blink. Gaps, brackets and the
// other bars stay. A cell not read yet (0 mV) is left as its dot. balancing(cell) tells which cells
// are balancing; with no balancing data it is false for every cell and nothing blinks.
template <typename Balancing>
inline void hide_balancing_cell_bars(const uint16_t* mv, uint16_t count, Balancing balancing, CellBarLayout& layout) {
  for (uint16_t x = 0; x < 128; x++) {
    const uint8_t cell = layout.cell_at[x];
    if (cell != CELL_BAR_NO_CELL && cell < count && mv[cell] != 0 && balancing(cell)) {
      layout.column[x] = 0;
    }
  }
}

struct CellHold {
  bool known = false;
  uint32_t ms = 0;
  uint16_t count = 0;
  uint16_t mv[CELL_BAR_MAX_CELLS]{};
};

// A live sample needs one non-zero cell. After that the same columns stay up for 30 minutes.
inline bool cell_hold_step(CellHold& hold, bool live, const uint16_t* mv, uint16_t count, uint32_t now_ms) {
  const uint16_t n = count > CELL_BAR_MAX_CELLS ? CELL_BAR_MAX_CELLS : count;
  bool sample = false;
  if (live && mv != nullptr && n > 0) {
    for (uint16_t i = 0; i < n; i++) {
      if (mv[i] != 0) {
        sample = true;
        break;
      }
    }
  }
  if (sample) {
    hold.known = true;
    hold.ms = now_ms;
    hold.count = n;
    memcpy(hold.mv, mv, n * sizeof(uint16_t));
    return true;
  }
  if (hold.known && (uint32_t)(now_ms - hold.ms) <= DISPLAY_VALUE_HOLD_MS) {
    return true;
  }
  hold.known = false;
  hold.count = 0;
  return false;
}

#endif  // DISPLAY_MODES_H
