#include <gtest/gtest.h>

#include <vector>

#include "../../Software/src/battery/MEB-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/devboard/utils/events.h"
#include "../emul/Arduino.h"

void clear_transmitted_frames();
const std::vector<CAN_frame>& get_transmitted_frames();

namespace {

// HV target the emulator last sent in HVK_01 (0x503), byte 3; -1 if no HVK_01 went out
int sent_hv_target(MebBattery& battery, unsigned long now) {
  set_millis64(now);
  CAN_frame from_bms = {.ID = 0x123};
  battery.handle_incoming_can_frame(from_bms);  // the BMS is talking
  clear_transmitted_frames();
  battery.transmit_can(now);
  int target = -1;
  for (const CAN_frame& frame : get_transmitted_frames()) {
    if (frame.ID == 0x503) {
      target = frame.data.u8[3];
    }
  }
  return target;
}

TEST(MebFaultTest, EmulatorFaultWithdrawsTheHvRequest) {
  init_events();
  reset_all_events();
  datalayer.system.info.equipment_stop_active = false;
  datalayer.system.status.inverter_allows_contactor_closing = true;
  datalayer.system.status.system_status = ACTIVE;
  datalayer.battery.status.real_bms_status = BMS_ACTIVE;

  MebBattery battery;
  EXPECT_EQ(sent_hv_target(battery, 1000), 4);  // AC charging: contactors closed

  datalayer.system.status.system_status = FAULT;
  datalayer.battery.status.real_bms_status = BMS_ACTIVE;
  EXPECT_EQ(sent_hv_target(battery, 2000), 0);  // HV off

  datalayer.system.status.system_status = ACTIVE;
}

}  // namespace
