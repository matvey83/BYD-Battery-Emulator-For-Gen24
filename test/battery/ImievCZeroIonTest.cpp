#include <gtest/gtest.h>

#include "../../Software/src/battery/IMIEV-CZERO-ION-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

// One CMU frame: three temperature bytes (raw - 50 = degC) and two valid cell voltages.
static CAN_frame cmu_frame(uint32_t id, uint8_t t1, uint8_t t2, uint8_t t3) {
  CAN_frame frame = {};
  frame.ID = id;
  frame.DLC = 8;
  uint8_t bytes[8] = {0x01, t1, t2, t3, 0x01, 0x00, 0x01, 0x00};  // CMU 1, cells 3.38 V
  for (int i = 0; i < 8; i++) {
    frame.data.u8[i] = bytes[i];
  }
  return frame;
}

// Each frame carries three sensors; all three must be read, and unmapped slots must not count as 0 degC.
TEST(ImievCZeroIon, ReadsAllThreeTemperatureBytes) {
  datalayer.battery.status = DATALAYER_BATTERY_STATUS_TYPE{};
  ImievCZeroIonBattery battery{};  // Zeroed, as the firmware's new ImievCZeroIonBattery() is
  battery.setup();
  battery.handle_incoming_can_frame(cmu_frame(0x6e1, 60, 70, 80));  // 10, 20, 30 degC
  battery.handle_incoming_can_frame(cmu_frame(0x6e2, 65, 75, 85));  // 15, 25, 35 degC
  battery.update_values();
  EXPECT_EQ(datalayer.battery.status.temperature_max_dC, 300);  // 30 degC from 0x6e1 byte 3
  EXPECT_EQ(datalayer.battery.status.temperature_min_dC, 150);  // 15 degC from 0x6e2 byte 1
}
