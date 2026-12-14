#include <gtest/gtest.h>
#include <vector>

#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/inverter/SOLAX-CAN.h"

const std::vector<CAN_frame>& get_transmitted_frames();
void clear_transmitted_frames();

// A battery that leaves both cell limits at 0 used to divide by zero in the classic 0x1874 rescale.
TEST(SolaxClassic, CellLimitsBothZeroSendsRawCellVoltages) {
  const auto saved_info = datalayer.battery.info;
  datalayer.battery.info.max_cell_voltage_mV = 0;
  datalayer.battery.info.min_cell_voltage_mV = 0;
  datalayer.aggregate.cell_max_voltage_mV = 3700;
  datalayer.aggregate.cell_min_voltage_mV = 3600;
  SolaxInverter inverter{};
  inverter.update_values();
  datalayer.battery.info = saved_info;
  clear_transmitted_frames();
  CAN_frame poll = {.FD = false, .ext_ID = true, .DLC = 8, .ID = 0x1871, .data = {0x01}};
  inverter.map_can_frame_to_variable(poll);  // Announce: sends the 0x187x set
  CAN_frame sent = {};
  for (const CAN_frame& f : get_transmitted_frames()) {
    sent = (f.ID == 0x1874) ? f : sent;
  }
  ASSERT_EQ(sent.ID, 0x1874u);
  EXPECT_EQ(sent.data.u8[4] | (sent.data.u8[5] << 8), 37);  // Max cell, 0.1 V
  EXPECT_EQ(sent.data.u8[6] | (sent.data.u8[7] << 8), 36);  // Min cell, 0.1 V
}
