#ifndef BYD_CAN_DEYE_SOC_H
#define BYD_CAN_DEYE_SOC_H

#include <cstdint>

/* The SOC (in 0.01%) that BYD-CAN sends in BYD_150 instead of the reported SOC while the
   Deye/Sunsynk workaround is active, or -1 when no override applies. Mirrors the two
   consecutive ifs in BydCanInverter::update_values(): a 0 A discharge limit is applied last
   and wins when both limits are 0 A. Only BYD-CAN applies this workaround. */
inline int byd_can_deye_soc_override(bool byd_can_inverter, bool deye_workaround, uint16_t max_charge_current_dA,
                                     uint16_t max_discharge_current_dA) {
  if (!byd_can_inverter || !deye_workaround) {
    return -1;
  }
  int override_soc = -1;
  if (max_charge_current_dA == 0) {
    override_soc = 10000;
  }
  if (max_discharge_current_dA == 0) {
    override_soc = 0;
  }
  return override_soc;
}

#endif
