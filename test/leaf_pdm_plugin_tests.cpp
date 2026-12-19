#include <gtest/gtest.h>

#include "../Software/src/charger/NISSAN-LEAF-CHARGER.h"

// Plugging in the cable makes the PDM start out at 400 V, which is more than many packs allow
TEST(LeafPdmPluginTest, PlugInTargetIsCappedAtThePackMaximum) {
  NissanLeafCharger charger;
  CAN_frame plugged_in = {.DLC = 8, .ID = 0x679};
  datalayer.battery.info.max_design_voltage_dV = 3580;  // 358.0 V
  charger.map_can_frame_to_variable(plugged_in);
  EXPECT_EQ(datalayer.charger.charger_setpoint_HV_VDC, 358);

  datalayer.battery.info.max_design_voltage_dV = 4500;
  charger.map_can_frame_to_variable(plugged_in);
  EXPECT_EQ(datalayer.charger.charger_setpoint_HV_VDC, 400);  // Unchanged for a pack above 400 V
}
