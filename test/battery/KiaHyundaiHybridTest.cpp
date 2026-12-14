#include <gtest/gtest.h>

#include "../../Software/src/battery/KIA-HYUNDAI-HYBRID-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/devboard/utils/events.h"

// 0x5AE carries the HVIL (interlock missing) flag in bit 1 of byte 1.
static CAN_frame kia_hybrid_5ae_frame(uint8_t byte1) {
  CAN_frame frame = {.DLC = 8, .ID = 0x5AE};
  frame.data.u8[1] = byte1;
  return frame;
}

TEST(KiaHyundaiHybridTest, InterlockBitRaisesAndClearsHvilFailure) {
  auto saved = datalayer.battery;  // The datalayer is shared by every test
  KiaHyundaiHybridBattery battery;
  battery.handle_incoming_can_frame(kia_hybrid_5ae_frame(0x02));
  battery.update_values();
  EXPECT_EQ(get_event_pointer(EVENT_HVIL_FAILURE)->state, EVENT_STATE_ACTIVE);

  battery.handle_incoming_can_frame(kia_hybrid_5ae_frame(0xFD));  // Every bit but the HVIL one
  battery.update_values();
  EXPECT_NE(get_event_pointer(EVENT_HVIL_FAILURE)->state, EVENT_STATE_ACTIVE);
  datalayer.battery = saved;
}
