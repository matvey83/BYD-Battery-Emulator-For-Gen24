#include <gtest/gtest.h>

#include <vector>

#include "../Software/src/inverter/PYLON-LV-CAN.h"
#include "../Software/src/inverter/SOL-ARK-LV-CAN.h"

void clear_transmitted_frames();
const std::vector<CAN_frame>& get_transmitted_frames();

namespace {

// 0x35C byte 0 as sent: bit 7 charge enable, bit 6 discharge enable, bit 5 force charge request
int sent_35c(CanInverterProtocol& inverter) {
  inverter.update_values();
  clear_transmitted_frames();
  inverter.transmit_can(1000);
  for (const CAN_frame& frame : get_transmitted_frames()) {
    if (frame.ID == 0x35C) {
      return frame.data.u8[0];
    }
  }
  return -1;
}

// Below the minimum SOC the inverter is asked to charge immediately, even when the BMS allows no
// charge at all (a cold pack). The flags now follow the limits.
void at_min_soc_with_no_charge_allowed() {
  datalayer.system.status.system_status = ACTIVE;
  datalayer.battery_settings.user_set_voltage_limits_active = false;
  datalayer.aggregate.voltage_dV = 520;
  datalayer.aggregate.min_design_voltage_dV = 400;
  datalayer.aggregate.max_design_voltage_dV = 580;
  datalayer.aggregate.real_soc = 0;
  datalayer.aggregate.max_charge_current_dA = 0;
  datalayer.aggregate.max_discharge_current_dA = 500;
}

TEST(PylonLvChargeFlagsTest, PylonLvAsksForNoChargeWithAZeroChargeLimit) {
  at_min_soc_with_no_charge_allowed();
  PylonLvInverter inverter;
  EXPECT_EQ(sent_35c(inverter) & 0xA0, 0);
}

TEST(PylonLvChargeFlagsTest, SolArkLvAsksForNoChargeWithAZeroChargeLimit) {
  at_min_soc_with_no_charge_allowed();
  SolArkLvInverter inverter;
  EXPECT_EQ(sent_35c(inverter) & 0xA0, 0);
}

}  // namespace
