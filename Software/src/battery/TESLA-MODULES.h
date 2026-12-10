#ifndef TESLA_MODULES_H
#define TESLA_MODULES_H

#include "../datalayer/module_grouping.h"

// Capacity when new from 0x392 mux 1 or 0x292 bits 40-49, in 0.1 kWh.
// 0, 0.1 kWh, 10-bit SNA (1023), and values outside 20.0-100.0 kWh are not used for grouping.
inline bool tesla_energy_when_new_plausible_x10(uint16_t energy_x10) {
  return energy_x10 >= 200 && energy_x10 <= 1000;
}

// Bricks per module for Model 3/Y packs (smaller modules at the ends).
// Returns unknown unless the brick count matches a confirmed layout, or for 2021+ Model S/X chassis.
inline ModuleGrouping tesla_module_grouping(uint16_t bricks, bool sx_chassis = false,
                                            uint16_t energy_when_new_x10 = 0) {
  static constexpr uint8_t SIZES_96_LR[] = {23, 25, 25, 23};
  static constexpr uint8_t SIZES_96_SR[] = {24, 24, 24, 24};
  static constexpr uint8_t SIZES_106[] = {25, 28, 28, 25};
  static constexpr uint8_t SIZES_108[] = {26, 28, 28, 26};

  if (sx_chassis) {
    if (bricks == 110) {
      return ModuleGrouping::from_equal(5, 22, bricks);
    }
    return ModuleGrouping();
  }
  switch (bricks) {
    case 96:
      if (!tesla_energy_when_new_plausible_x10(energy_when_new_x10)) {
        return ModuleGrouping();
      }
      if (energy_when_new_x10 >= 450 && energy_when_new_x10 <= 600) {
        return ModuleGrouping::from_sizes(SIZES_96_SR, sizeof(SIZES_96_SR), bricks);
      }
      if (energy_when_new_x10 >= 601) {
        return ModuleGrouping::from_sizes(SIZES_96_LR, sizeof(SIZES_96_LR), bricks);
      }
      return ModuleGrouping();
    case 106:
      return ModuleGrouping::from_sizes(SIZES_106, sizeof(SIZES_106), bricks);
    case 108:
      return ModuleGrouping::from_sizes(SIZES_108, sizeof(SIZES_108), bricks);
    default:
      return ModuleGrouping();
  }
}

#endif
