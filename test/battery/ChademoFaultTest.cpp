#include <gtest/gtest.h>

#include "../../Software/src/battery/CHADEMO-BATTERY.h"
#include "../../Software/src/datalayer/datalayer_extended.h"

extern float (*get_measured_current_ptr)();
extern float (*get_measured_voltage_ptr)();

namespace {

float twenty() {  // Current still flowing, so a stop stays in CHADEMO_STOP instead of tearing down to idle
  return 20.0f;
}

// One x102 frame from the vehicle with these fault (byte 4) and status (byte 5) bits, then the session state
uint8_t state_after_x102(uint8_t fault_bits, uint8_t status_bits) {
  get_measured_current_ptr = twenty;
  get_measured_voltage_ptr = twenty;
  datalayer_extended.chademo.UserRequestRestart = false;  // Left over by other suites, it would restart to idle
  datalayer_extended.chademo.UserRequestStop = false;
  ChademoBattery battery;
  CAN_frame x102 = {.DLC = 8, .ID = 0x102, .data = {2, 0x90, 0x01, 10, fault_bits, status_bits, 50, 0}};
  battery.handle_incoming_can_frame(x102);
  battery.update_values();
  return datalayer_extended.chademo.CHADEMO_Status;
}

TEST(ChademoFaultTest, HighBatteryTemperatureStopsTheSession) {
  EXPECT_NE(state_after_x102(0, 0), CHADEMO_STOP);
  EXPECT_EQ(state_after_x102(1 << 3, 0), CHADEMO_STOP);  // Battery over-temperature fault
}

TEST(ChademoFaultTest, VehicleChargingSystemErrorStopsTheSession) {
  EXPECT_EQ(state_after_x102(0, 1 << 2), CHADEMO_STOP);
}

}  // namespace
