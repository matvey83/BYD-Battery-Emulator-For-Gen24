#ifndef CELLMONITOR_JSON_H
#define CELLMONITOR_JSON_H

#include <stdint.h>
#include <stdio.h>
#include "../../datalayer/datalayer.h"

/* The cell monitor page's data, kept apart from the page so the host tests can check it.

   A pack can report its cell count late (Tesla after its first scan, which can take minutes). Until
   then the cells received so far are drawn: up to the last one that has a voltage. */
inline unsigned cellmonitor_cells_shown(const DATALAYER_BATTERY_TYPE& pack) {
  unsigned shown = pack.info.number_of_cells;
  if (shown == 0) {
    shown = MAX_AMOUNT_CELLS;
    while (shown > 0 && pack.status.cell_voltages_mV[shown - 1] == 0) {
      shown--;
    }
  }
  return shown;
}

// A cell not read yet never counts as balancing, whatever its flag says.
inline bool cellmonitor_cell_balancing(const DATALAYER_BATTERY_TYPE& pack, unsigned cell) {
  return pack.status.cell_voltages_mV[cell] != 0 && pack.status.cell_balancing_status.get(cell);
}

/* A 32-bit FNV-1a hash of everything cellmonitor_append_json writes apart from the hash itself. The
   page sends back the one it last got, and the poll answers 204 with no body while it still matches,
   so an idle pack costs a few header bytes per poll. A collision would only hold back one redraw:
   the next change to any cell gives a new value. */
inline uint32_t cellmonitor_data_tag(const DATALAYER_BATTERY_TYPE& pack) {
  uint32_t hash = 2166136261u;
  auto mix = [&hash](uint32_t value) {
    for (int byte = 0; byte < 4; byte++) {
      hash = (hash ^ (value & 0xffu)) * 16777619u;
      value >>= 8;
    }
  };
  const unsigned shown = cellmonitor_cells_shown(pack);
  mix(shown);
  for (unsigned i = 0u; i < shown; i++) {
    mix(pack.status.cell_voltages_mV[i] | (cellmonitor_cell_balancing(pack, i) ? 0x10000u : 0u));
  }
  mix(pack.info.number_of_cells);
  mix(pack.status.cell_min_voltage_mV);
  mix(pack.status.cell_max_voltage_mV);
  mix(pack.status.balancing_status);
  const BalancingInference& inf = pack.status.balancing_inference;
  mix((uint32_t)inf.phase | ((uint32_t)inf.verdict << 8) | ((uint32_t)inf.reason << 16) |
      ((uint32_t)inf.verdict_current << 24));
  mix(inf.phase_s);
  mix(inf.window_s);
  mix(inf.spread_start_mV | ((uint32_t)inf.spread_end_mV << 16));
  mix((uint16_t)inf.high_dV_dmV | ((uint32_t)(uint16_t)inf.median_dV_dmV << 16));
  mix(inf.fastest[0] | ((uint32_t)inf.fastest[1] << 8) | ((uint32_t)inf.fastest[2] << 16));
  mix(inf.min_max_cell_mV);
  mix(pack.info.module_grouping.module_count);
  for (uint8_t i = 0; i < pack.info.module_grouping.module_count; i++) {
    mix(pack.info.module_grouping.bricks_in_module[i]);
  }
  return hash;
}

/* Everything the page draws from, as JSON: d = cell millivolts (a cell not read yet is 0, so every
   cell keeps its place), b = the numbers (from 0) of the cells flagged for balancing, usually none
   or a few, n = cells configured, l and h = the min and max cell voltage the BMS reports (0 = not
   reported), a = the pack reports balancing active, p = the pack reports balancing pending. A BMS
   can flag cells for balancing long before it actually bleeds them; while the aggregate status
   reports that waiting state, the page labels the flagged bars as pending instead. m = bricks per
   module, left out unless the battery integration knows the grouping (see module_grouping.h).
   i = balancing inferred from a long rest (see BalancingInference), only for batteries that run the
   detector: phase, seconds in it, verdict, inconclusive reason, verdict is from the rest going on now
   (1/0), seconds measured, spread at start and end (mV), change of the high cells and of the median
   (0.1 mV), the three fastest falling cells, and the highest cell voltage detection needs (mV).
   v = cellmonitor_data_tag. The same text goes into the page and answers its polls. Out is
   anything with += (const char*), such as String or std::string. */
template <typename Out>
void cellmonitor_append_json(Out& out, const DATALAYER_BATTERY_TYPE& pack) {
  // Appending through a stack buffer keeps per-cell temporaries (and their allocations) out of the
  // loops that run once for every cell in the pack.
  char number[24];
  const unsigned shown = cellmonitor_cells_shown(pack);
  out += "{\"d\":[";
  for (unsigned i = 0u; i < shown; i++) {
    snprintf(number, sizeof(number), i ? ",%u" : "%u", (unsigned)pack.status.cell_voltages_mV[i]);
    out += number;
  }
  out += "],\"b\":[";
  const char* separator = "";
  for (unsigned i = 0u; i < shown; i++) {
    if (cellmonitor_cell_balancing(pack, i)) {
      snprintf(number, sizeof(number), "%s%u", separator, i);
      out += number;
      separator = ",";
    }
  }
  snprintf(number, sizeof(number), "],\"n\":%u", (unsigned)pack.info.number_of_cells);
  out += number;
  snprintf(number, sizeof(number), ",\"l\":%u", (unsigned)pack.status.cell_min_voltage_mV);
  out += number;
  snprintf(number, sizeof(number), ",\"h\":%u", (unsigned)pack.status.cell_max_voltage_mV);
  out += number;
  out += (pack.status.balancing_status == BALANCING_STATUS_ACTIVE) ? ",\"a\":1" : ",\"a\":0";
  out += (pack.status.balancing_status == BALANCING_STATUS_BLOCKED) ? ",\"p\":1" : ",\"p\":0";
  if (pack.info.module_grouping.known()) {
    out += ",\"m\":";
    pack.info.module_grouping.append_json(out);
  }
  const BalancingInference& r = pack.status.balancing_inference;
  if (r.phase != BalancingRestPhase::Unavailable) {
    char buffer[120];
    snprintf(buffer, sizeof(buffer), ",\"i\":[%u,%lu,%u,%u,%u,%lu,%u,%u,%d,%d,%u,%u,%u,%u]", (unsigned)r.phase,
             (unsigned long)r.phase_s, (unsigned)r.verdict, (unsigned)r.reason, r.verdict_current ? 1u : 0u,
             (unsigned long)r.window_s, r.spread_start_mV, r.spread_end_mV, r.high_dV_dmV, r.median_dV_dmV,
             r.fastest[0], r.fastest[1], r.fastest[2], r.min_max_cell_mV);
    out += buffer;
  }
  snprintf(number, sizeof(number), ",\"v\":%lu}", (unsigned long)cellmonitor_data_tag(pack));
  out += number;
}

#endif
