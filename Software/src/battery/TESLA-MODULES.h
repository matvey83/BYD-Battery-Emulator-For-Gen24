#ifndef TESLA_MODULES_H
#define TESLA_MODULES_H

#include "../datalayer/module_grouping.h"

// Bricks per module for the Tesla packs. Returns unknown unless the brick count
// is exactly one of the layouts below, so a partly counted pack gets no grouping.
//
// On Teslas the smaller modules are at the ends (confirmed). The tables put the
// smaller end modules first and last. Order does not matter when every module is
// the same size (SR 4x24, legacy S/X all 6, Plaid/Palladium 5x22).
enum class TeslaPackFamily : uint8_t {
  Model3YClass,  // TeslaBattery: Model 3/Y. The 2021+ Model S/X on the same BMS is not supported.
  LegacySX,      // TeslaLegacyBattery: Model S/X 2012-2020
};

// Capacity when new from 0x392 mux 1 bits 40-49, in 0.1 kWh. 0, 0.1 kWh, 10-bit
// SNA (1023), and values outside 20.0-100.0 kWh are not used for grouping.
inline bool tesla_energy_when_new_plausible_x10(uint16_t energy_x10) {
  return energy_x10 >= 200 && energy_x10 <= 1000;
}

inline ModuleGrouping tesla_module_grouping(TeslaPackFamily family, uint16_t bricks, bool sx_chassis = false,
                                            uint16_t energy_when_new_x10 = 0) {
  // Long Range / Performance NCA 96s46p, and Mid Range (~62 kWh). 23+25+25+23,
  // smaller modules at the ends (confirmed).
  static constexpr uint8_t SIZES_96_LR[] = {23, 25, 25, 23};
  // Standard Range NCA 96s31p. SR 55 kWh packs are 4x24 (confirmed).
  // Used only when capacity when new is in the SR band.
  static constexpr uint8_t SIZES_96_SR[] = {24, 24, 24, 24};
  // LFP 106. 25+28+28+25, smaller modules at the ends (confirmed).
  static constexpr uint8_t SIZES_106[] = {25, 28, 28, 25};
  // LFP 108. 26/28/28/26, confirmed.
  static constexpr uint8_t SIZES_108[] = {26, 28, 28, 26};
  // Legacy S/X 96 bricks is 16 modules of 6, confirmed. Order does not matter (all 6).
  static constexpr uint8_t SIZES_LEGACY_96[] = {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6};
  // Legacy S/X 84 bricks is 14 modules of 6, confirmed. Order does not matter.
  static constexpr uint8_t SIZES_LEGACY_84[] = {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6};

  if (family == TeslaPackFamily::LegacySX) {
    if (bricks == 96) {
      return ModuleGrouping::from_sizes(SIZES_LEGACY_96, sizeof(SIZES_LEGACY_96), bricks);
    }
    if (bricks == 84) {
      return ModuleGrouping::from_sizes(SIZES_LEGACY_84, sizeof(SIZES_LEGACY_84), bricks);
    }
    return ModuleGrouping();
  }

  // Model3YClass. 2021+ Model S/X Plaid and Palladium are the same: grouping is
  // 22/22/22/22/22 (5 modules of 22, 110 bricks), confirmed. Grouping is
  // intentionally not enabled yet: the brick count logic cannot report 110.
  // So a Model S/X chassis gets no grouping, and the 106/108 tables are for 3/Y LFP.
  //
  // 96-brick 3/Y: brick count cannot tell Long Range NCA 96s46p (23+25+25+23) from
  // Standard Range NCA 96s31p (4x24; SR 55 kWh packs are 4x24). Mid Range (~62 kWh)
  // grouping is 23+25+25+23, the same as Long Range, with smaller modules at the
  // ends (confirmed). Capacity when new (0x392 mux 1 bits 40-49, 0.1 kWh) is the
  // discriminator: 45.0-60.0 kWh is SR, 60.1 kWh and up (through the plausible
  // max 100.0 kWh) is the 23+25+25+23 layout (Mid Range ~62 and Long Range >=65).
  // Below 45.0 kWh that is still plausible, and implausible or missing values,
  // stay ungrouped. 0x292 is not used; on some firmware that field is 0 or 0.1 kWh.
  // TODO: derive module grouping from the part number instead of capacity when new and cell count.
  if (sx_chassis) {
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
