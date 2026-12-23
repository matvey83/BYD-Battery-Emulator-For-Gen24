#include <gtest/gtest.h>

#include <string>

#include "../Software/src/devboard/webserver/cellmonitor_json.h"

// The cell monitor page's data (cellmonitor_json.h): the JSON it draws from and the tag its polls
// send back, which lets the emulator answer an unchanged poll with no body.

namespace {

std::string json_of(const DATALAYER_BATTERY_TYPE& pack) {
  std::string out;
  cellmonitor_append_json(out, pack);
  return out;
}

std::string tag_field(const DATALAYER_BATTERY_TYPE& pack) {
  return ",\"v\":" + std::to_string(cellmonitor_data_tag(pack)) + "}";
}

// Four cells configured and read, none balancing, as a steady pack reports them.
DATALAYER_BATTERY_TYPE four_cell_pack() {
  DATALAYER_BATTERY_TYPE pack{};
  pack.info.number_of_cells = 4;
  pack.status.cell_voltages_mV[0] = 3301;
  pack.status.cell_voltages_mV[1] = 3302;
  pack.status.cell_voltages_mV[2] = 3299;
  pack.status.cell_voltages_mV[3] = 3300;
  pack.status.cell_min_voltage_mV = 3299;
  pack.status.cell_max_voltage_mV = 3302;
  pack.status.balancing_status = BALANCING_STATUS_READY;
  return pack;
}

}  // namespace

TEST(CellMonitorJson, ListsTheVoltagesAndTheBalancingCellsByNumber) {
  DATALAYER_BATTERY_TYPE pack = four_cell_pack();
  pack.status.cell_balancing_status.set(1, true);
  pack.status.cell_balancing_status.set(3, true);
  pack.status.balancing_status = BALANCING_STATUS_ACTIVE;

  EXPECT_EQ(json_of(pack),
            "{\"d\":[3301,3302,3299,3300],\"b\":[1,3],\"n\":4,\"l\":3299,\"h\":3302,\"a\":1,\"p\":0,\"rt\":\"Waiting "
            "for current\"" +
                tag_field(pack));
}

TEST(CellMonitorJson, NoBalancingCellsGiveAnEmptyList) {
  const DATALAYER_BATTERY_TYPE pack = four_cell_pack();

  EXPECT_EQ(json_of(pack),
            "{\"d\":[3301,3302,3299,3300],\"b\":[],\"n\":4,\"l\":3299,\"h\":3302,\"a\":0,\"p\":0,\"rt\":\"Waiting for "
            "current\"" +
                tag_field(pack));
}

TEST(CellMonitorJson, CellNotReadYetIsNeverListedAsBalancing) {
  DATALAYER_BATTERY_TYPE pack = four_cell_pack();
  pack.status.cell_voltages_mV[2] = 0;
  pack.status.cell_balancing_status.set(2, true);
  pack.status.balancing_status = BALANCING_STATUS_BLOCKED;

  EXPECT_EQ(json_of(pack),
            "{\"d\":[3301,3302,0,3300],\"b\":[],\"n\":4,\"l\":3299,\"h\":3302,\"a\":0,\"p\":1,\"rt\":\"Waiting for "
            "current\"" +
                tag_field(pack));
}

TEST(CellMonitorJson, UnknownCountShowsCellsUpToTheLastOneRead) {
  DATALAYER_BATTERY_TYPE pack{};
  pack.status.cell_voltages_mV[0] = 3500;
  pack.status.cell_voltages_mV[2] = 3510;
  pack.status.cell_min_voltage_mV = 0;
  pack.status.cell_max_voltage_mV = 0;

  EXPECT_EQ(json_of(pack),
            "{\"d\":[3500,0,3510],\"b\":[],\"n\":0,\"l\":0,\"h\":0,\"a\":0,\"p\":0,\"rt\":\"Waiting for current\"" +
                tag_field(pack));
}

TEST(CellMonitorJson, NothingReadGivesNoCells) {
  DATALAYER_BATTERY_TYPE pack{};
  pack.status.cell_min_voltage_mV = 0;
  pack.status.cell_max_voltage_mV = 0;

  EXPECT_EQ(json_of(pack), "{\"d\":[],\"b\":[],\"n\":0,\"l\":0,\"h\":0,\"a\":0,\"p\":0,\"rt\":\"Waiting for current\"" +
                               tag_field(pack));
}

TEST(CellMonitorJson, ModuleGroupingIsAddedWhenKnown) {
  DATALAYER_BATTERY_TYPE pack = four_cell_pack();
  pack.info.module_grouping = ModuleGrouping::from_equal(2, 2, 4);

  EXPECT_EQ(json_of(pack),
            "{\"d\":[3301,3302,3299,3300],\"b\":[],\"n\":4,\"l\":3299,\"h\":3302,\"a\":0,\"p\":0,\"rt\":\"Waiting for "
            "current\","
            "\"m\":[2,2]" +
                tag_field(pack));
}

TEST(CellMonitorJsonTag, SameDataGivesTheSameTag) {
  EXPECT_EQ(cellmonitor_data_tag(four_cell_pack()), cellmonitor_data_tag(four_cell_pack()));
}

TEST(CellMonitorJsonTag, AnyChangeToWhatThePageDrawsChangesTheTag) {
  const uint32_t steady = cellmonitor_data_tag(four_cell_pack());

  DATALAYER_BATTERY_TYPE pack = four_cell_pack();
  pack.status.cell_voltages_mV[3] = 3301;
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "a cell voltage";

  pack = four_cell_pack();
  pack.status.cell_balancing_status.set(0, true);
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "a balancing flag";

  pack = four_cell_pack();
  pack.info.number_of_cells = 5;
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "the cell count";

  pack = four_cell_pack();
  pack.status.cell_min_voltage_mV = 3298;
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "the BMS min";

  pack = four_cell_pack();
  pack.status.cell_max_voltage_mV = 3303;
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "the BMS max";

  pack = four_cell_pack();
  pack.status.balancing_status = BALANCING_STATUS_ACTIVE;
  EXPECT_NE(cellmonitor_data_tag(pack), steady) << "the pack's balancing status";

  pack = four_cell_pack();
  pack.info.module_grouping = ModuleGrouping::from_equal(2, 2, 4);
  const uint32_t two_by_two = cellmonitor_data_tag(pack);
  EXPECT_NE(two_by_two, steady) << "a module grouping";
  const uint8_t one_and_three[] = {1, 3};
  pack.info.module_grouping = ModuleGrouping::from_sizes(one_and_three, 2, 4);
  EXPECT_NE(cellmonitor_data_tag(pack), two_by_two) << "the module sizes";
}

TEST(CellMonitorJsonTag, FlagOnACellNotReadYetLeavesTheTagAlone) {
  DATALAYER_BATTERY_TYPE pack = four_cell_pack();
  pack.status.cell_voltages_mV[2] = 0;
  const uint32_t before = cellmonitor_data_tag(pack);

  pack.status.cell_balancing_status.set(2, true);

  EXPECT_EQ(cellmonitor_data_tag(pack), before);
}
