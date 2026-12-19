#include <gtest/gtest.h>

#include <vector>

#include "../Software/src/inverter/FERROAMP-CAN.h"
#include "../Software/src/inverter/GROWATT-LV-CAN.h"

void clear_transmitted_frames();
const std::vector<CAN_frame>& get_transmitted_frames();

namespace {

// Byte of the frame with this ID sent in reply to the inverter's request
int reply_byte(CanInverterProtocol& inverter, CAN_frame request, uint32_t id, int byte) {
  inverter.update_values();
  clear_transmitted_frames();
  inverter.map_can_frame_to_variable(request);
  for (const CAN_frame& frame : get_transmitted_frames()) {
    if (frame.ID == id) {
      return frame.data.u8[byte];
    }
  }
  return -1;
}

// A 0 A limit (cold or full pack) also clears that direction's enable flag, not only a FAULT
TEST(InverterEnableFlagsTest, GrowattLvChargeEnableFollowsTheLimit) {
  datalayer.system.status.system_status = ACTIVE;
  datalayer.aggregate.max_charge_current_dA = 0;
  datalayer.aggregate.max_discharge_current_dA = 500;
  GrowattLvInverter inverter;
  CAN_frame request = {.DLC = 8, .ID = 0x301};
  EXPECT_EQ(reply_byte(inverter, request, 0x319, 0), 0x40);  // Discharge only
}

TEST(InverterEnableFlagsTest, FerroampChargeForbiddenFollowsTheLimit) {
  datalayer.system.status.system_status = ACTIVE;
  datalayer.aggregate.max_charge_current_dA = 0;
  datalayer.aggregate.max_discharge_current_dA = 500;
  FerroampCanInverter inverter;
  CAN_frame request = {.DLC = 8, .ID = 0x4200};
  EXPECT_EQ(reply_byte(inverter, request, 0x4281, 0), 0xAA);  // Charge forbidden
  EXPECT_EQ(reply_byte(inverter, request, 0x4281, 1), 0x00);  // Discharge allowed
}

}  // namespace
