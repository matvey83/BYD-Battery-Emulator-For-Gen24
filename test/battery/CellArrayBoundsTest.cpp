#include <gtest/gtest.h>

#include "../../Software/src/battery/ENNOID-BMS.h"
#include "../../Software/src/battery/ORION-BMS.h"
#include "../../Software/src/datalayer/datalayer.h"

static CAN_frame frame(uint32_t id, uint8_t byte0) {
  return {.DLC = 8, .ID = id, .data = {.u8 = {byte0}}};
}

// Cell 200 or 255 was written past the array, and left a count of 200 no real cell could lower.
TEST(CellArrayBoundsTest, OrionDropsACellNumberPastTheArray) {
  for (uint8_t bad_id : {200, 255}) {
    OrionBms orion{};
    orion.handle_incoming_can_frame(frame(0x36, bad_id));
    orion.handle_incoming_can_frame(frame(0x36, 95));
    orion.update_values();
    EXPECT_EQ(datalayer.battery.info.number_of_cells, 95);
  }
}

// A count of 255 copied 255 cells from a 192-cell array into the 200-cell datalayer array.
TEST(CellArrayBoundsTest, EnnoidClampsTheCellCountToItsArray) {
  EnnoidBms ennoid;
  ennoid.handle_incoming_can_frame(frame(0x2a0, 255));
  ennoid.update_values();
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 192);
}
