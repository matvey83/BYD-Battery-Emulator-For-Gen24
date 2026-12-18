#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "../../Software/src/battery/TESLA-BATTERY.h"
#include "../../Software/src/battery/TESLA-LEGACY-BATTERY.h"
#include "../../Software/src/battery/TESLA-MODULES.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/datalayer/module_grouping.h"

// Bricks-per-module grouping: the generic structure, the Tesla layout table, and the
// two Tesla drivers filling the datalayer from CAN frames. An empty size list means
// "ungrouped".

namespace {

using Sizes = std::vector<uint8_t>;

Sizes SizesOf(const ModuleGrouping& g) {
  return Sizes(g.bricks_in_module, g.bricks_in_module + g.module_count);
}

const Sizes LR = {23, 25, 25, 23};  // Mid Range and Long Range 96
const Sizes SR = {24, 24, 24, 24};  // Standard Range 96

CAN_frame Frame(uint32_t id) {
  CAN_frame frame = {};
  frame.ID = id;
  frame.DLC = 8;
  return frame;
}

// 0x401 brick voltages. Status 0x2A is a full frame of three bricks, 0x02 the short
// last frame with one. The count comes from the status bytes, so the voltages stay 0.
CAN_frame BrickFrame(uint8_t mux, uint8_t flags) {
  CAN_frame frame = Frame(0x401);
  frame.data.u8[0] = mux;
  frame.data.u8[1] = flags;
  return frame;
}

// 0x392 mux 1: capacity when new is bits 40-49, 0.1 kWh.
CAN_frame EnergyWhenNewFrame(uint16_t energy_x10) {
  CAN_frame frame = Frame(0x392);
  frame.data.u8[0] = 1;
  frame.data.u8[5] = energy_x10 & 0xFF;
  frame.data.u8[6] = (energy_x10 >> 8) & 0x03;
  return frame;
}

// 0x6F2 frame carrying "present" non-zero bricks (0 to 4) out of its four slots.
CAN_frame LegacyCellFrame(uint8_t mux, int present) {
  uint16_t r[4];
  for (int i = 0; i < 4; i++) {
    r[i] = i < present ? 12000 : 0;  // about 3.66 V, any non-zero value will do
  }
  CAN_frame f = Frame(0x6F2);
  f.data.u8[0] = mux;
  f.data.u8[1] = r[0] & 0xFF;
  f.data.u8[2] = ((r[0] >> 8) & 0x3F) | ((r[1] & 0x03) << 6);
  f.data.u8[3] = (r[1] >> 2) & 0xFF;
  f.data.u8[4] = ((r[1] >> 10) & 0x0F) | ((r[2] & 0x0F) << 4);
  f.data.u8[5] = (r[2] >> 4) & 0xFF;
  f.data.u8[6] = ((r[2] >> 12) & 0x03) | ((r[3] & 0x3F) << 2);
  f.data.u8[7] = (r[3] >> 6) & 0xFF;
  return f;
}

// Two full mux cycles of a pack with "bricks" series bricks, then the mux 0 that closes the second.
void FeedLegacyPack(TeslaLegacyBattery& pack, uint16_t bricks) {
  for (auto& v : datalayer.battery.status.cell_voltages_mV) {
    v = 0;
  }
  for (int cycle = 0; cycle < 2; cycle++) {
    for (uint8_t mux = 0; mux < (bricks + 3) / 4; mux++) {
      pack.handle_incoming_can_frame(LegacyCellFrame(mux, std::min(4, bricks - mux * 4)));
    }
  }
  pack.handle_incoming_can_frame(LegacyCellFrame(0, 4));
}

class ModuleGroupingDriverTest : public ::testing::Test {
 protected:
  void SetUp() override {
    saved_chassis_ = user_selected_tesla_GTW_chassisType;
    saved_cells_ = datalayer.battery.info.number_of_cells;
    saved_grouping_ = datalayer.battery.info.module_grouping;
    user_selected_tesla_GTW_chassisType = 2;  // Model 3
    datalayer.battery.info.number_of_cells = 0;
    datalayer.battery.info.module_grouping = ModuleGrouping();
  }
  void TearDown() override {
    user_selected_tesla_GTW_chassisType = saved_chassis_;
    datalayer.battery.info.number_of_cells = saved_cells_;
    datalayer.battery.info.module_grouping = saved_grouping_;
  }
  Sizes grouping() { return SizesOf(datalayer.battery.info.module_grouping); }

  uint16_t saved_chassis_ = 0;
  uint8_t saved_cells_ = 0;
  ModuleGrouping saved_grouping_;
};

// One 0x401 scan of a pack: full pages 0..pages-1, then the short last page if "short_last".
void Scan(TeslaBattery& pack, uint8_t pages, bool short_last = false) {
  for (uint8_t mux = 0; mux < pages; mux++) {
    pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
  }
  if (short_last) {
    pack.handle_incoming_can_frame(BrickFrame(pages, 0x02));
  }
}

// A pack whose bricks arrive late or a few modules at a time must still be counted and grouped
// once all of its bricks have been reported.
TEST_F(ModuleGroupingDriverTest, Tesla3YLateAndStagedBricks) {
  struct Case {
    uint16_t bricks;
    uint8_t pages;  // full 0x401 pages in a complete scan
    Sizes sizes;
  };
  for (const Case& c : std::vector<Case>{{96, 32, LR}, {108, 36, {26, 28, 28, 26}}}) {
    SCOPED_TRACE(c.bricks);
    TeslaBattery pack;
    pack.setup();
    pack.handle_incoming_can_frame(EnergyWhenNewFrame(821));
    Scan(pack, 4);  // the first two scans carry only the first modules
    Scan(pack, 4);
    Scan(pack, 12);
    Scan(pack, 20);
    Scan(pack, c.pages);  // complete scan
    Scan(pack, c.pages);
    EXPECT_EQ(datalayer.battery.info.number_of_cells, c.bricks);
    EXPECT_EQ(grouping(), c.sizes);
  }

  // A stable 106-brick LFP pack keeps its count and grouping after further scans.
  TeslaBattery lfp;
  lfp.setup();
  for (int scan = 0; scan < 4; scan++) {
    Scan(lfp, 35, true);
    if (scan >= 1) {
      EXPECT_EQ(datalayer.battery.info.number_of_cells, 106);
      EXPECT_EQ(grouping(), (Sizes{25, 28, 28, 25}));
    }
  }
}

// 0x292: capacity when new is bits 40-49, 0.1 kWh (the legacy source).
CAN_frame LegacyEnergyWhenNewFrame(uint16_t energy_x10) {
  CAN_frame frame = Frame(0x292);
  frame.data.u8[5] = energy_x10 & 0xFF;
  frame.data.u8[6] = (energy_x10 >> 8) & 0x03;
  return frame;
}

}  // namespace

// ---- The generic structure ----

TEST(ModuleGroupingTest, FromSizesAndFromEqual) {
  struct Case {
    Sizes sizes;
    uint16_t bricks;
    bool known;
  };
  const std::vector<Case> cases = {
      {{10, 20, 30}, 60, true}, {{10, 20, 30}, 0, false}, {{10, 20, 30}, 59, false}, {{10, 20, 30}, 61, false},
      {{10, 0, 20}, 30, false}, {{}, 0, false},           {Sizes(16, 1), 16, true},  {Sizes(17, 1), 17, false},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.sizes.size() * 1000 + c.bricks);
    ModuleGrouping g = ModuleGrouping::from_sizes(c.sizes.data(), c.sizes.size(), c.bricks);
    EXPECT_EQ(g.known(), c.known);
    EXPECT_EQ(SizesOf(g), c.known ? c.sizes : Sizes());
    EXPECT_EQ(g.brick_total(), c.known ? c.bricks : 0);
  }
  EXPECT_FALSE(ModuleGrouping::from_sizes(nullptr, 3, 60).known());

  EXPECT_EQ(SizesOf(ModuleGrouping::from_equal(16, 6, 96)), Sizes(16, 6));
  EXPECT_EQ(SizesOf(ModuleGrouping::from_equal(14, 6, 84)), Sizes(14, 6));
  for (auto [modules, each, total] : std::vector<std::array<unsigned, 3>>{
           {16, 6, 84}, {14, 6, 96}, {0, 6, 0}, {4, 0, 0}, {ModuleGrouping::MAX_MODULES + 1, 1, 17}}) {
    EXPECT_FALSE(ModuleGrouping::from_equal(modules, each, total).known());
  }
}

TEST(ModuleGroupingTest, AppendJson) {
  std::string out;
  ModuleGrouping().append_json(out);
  EXPECT_EQ(out, "[]");
  out.clear();
  ModuleGrouping::from_sizes(LR.data(), LR.size(), 96).append_json(out);
  EXPECT_EQ(out, "[23,25,25,23]");
}

// ---- The Tesla layouts ----

TEST(TeslaModuleGroupingTest, Layouts) {
  struct Case {
    TeslaPackFamily family;
    uint16_t bricks;
    bool sx_chassis;
    uint16_t energy_x10;  // capacity when new, 0.1 kWh
    Sizes sizes;
  };
  const auto M3Y = TeslaPackFamily::Model3YClass;
  const auto SX = TeslaPackFamily::LegacySX;
  const std::vector<Case> cases = {
      // 96 bricks: SR 45.0-60.0 kWh, LR/MR from 60.1, else (missing, implausible, below 45.0) ungrouped
      {M3Y, 96, false, 0, {}},
      {M3Y, 96, false, 1, {}},
      {M3Y, 96, false, 199, {}},
      {M3Y, 96, false, 200, {}},
      {M3Y, 96, false, 449, {}},
      {M3Y, 96, false, 450, SR},
      {M3Y, 96, false, 600, SR},
      {M3Y, 96, false, 601, LR},
      {M3Y, 96, false, 821, LR},
      {M3Y, 96, false, 1000, LR},
      {M3Y, 96, false, 1001, {}},
      {M3Y, 96, false, 1023, {}},
      {M3Y, 96, true, 821, {}},  // 2021+ S/X chassis is not grouped
      // LFP, from the brick count alone (capacity is not used)
      {M3Y, 106, false, 0, {25, 28, 28, 25}},
      {M3Y, 106, false, 821, {25, 28, 28, 25}},
      {M3Y, 108, false, 0, {26, 28, 28, 26}},
      {M3Y, 108, true, 0, {}},
      // 2021+ S/X Plaid/Palladium 5x22, on the S/X chassis only
      {M3Y, 110, true, 0, Sizes(5, 22)},
      {M3Y, 110, false, 0, {}},
      {M3Y, 110, false, 821, {}},
      // Legacy S/X 2012-2020, from the brick count alone
      {SX, 96, false, 0, Sizes(16, 6)},
      {SX, 96, false, 821, Sizes(16, 6)},
      {SX, 84, false, 0, Sizes(14, 6)},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(testing::Message() << c.bricks << " bricks, " << c.energy_x10 << " x0.1 kWh, sx " << c.sx_chassis);
    ModuleGrouping g = tesla_module_grouping(c.family, c.bricks, c.sx_chassis, c.energy_x10);
    EXPECT_EQ(SizesOf(g), c.sizes);
    EXPECT_EQ(g.brick_total(), c.sizes.empty() ? 0 : c.bricks);
  }
}

// Every other brick count stays ungrouped.
TEST(TeslaModuleGroupingTest, OnlyTheExpectedCountsAreKnown) {
  for (unsigned bricks = 0; bricks <= 255; bricks++) {
    SCOPED_TRACE(bricks);
    EXPECT_EQ(tesla_module_grouping(TeslaPackFamily::Model3YClass, bricks, false, 821).known(),
              bricks == 96 || bricks == 106 || bricks == 108);
    EXPECT_EQ(tesla_module_grouping(TeslaPackFamily::Model3YClass, bricks, true, 821).known(), bricks == 110);
    EXPECT_EQ(tesla_module_grouping(TeslaPackFamily::LegacySX, bricks).known(), bricks == 96 || bricks == 84);
  }
}

// ---- TeslaBattery (3/Y) ----

TEST_F(ModuleGroupingDriverTest, Tesla3YFromCanFrames) {
  struct Case {
    uint16_t chassis;     // user_selected_tesla_GTW_chassisType: 0 S, 1 X, 2 Model 3, 3 Model Y
    uint8_t last_mux;     // last 0x401 page
    uint8_t last_flags;   // status of the last page: 0x2A 3 bricks, 0x02 1 brick, 0x0A 2 bricks
    uint16_t energy_x10;  // 0x392 capacity when new, 0 = not sent
    uint8_t cells;
    Sizes sizes;
  };
  const std::vector<Case> cases = {
      {2, 31, 0x2A, 0, 96, {}},
      {2, 31, 0x2A, 821, 96, LR},
      {3, 31, 0x2A, 821, 96, LR},
      {2, 31, 0x2A, 620, 96, LR},
      {2, 31, 0x2A, 500, 96, SR},
      {2, 31, 0x2A, 1023, 96, {}},
      {2, 35, 0x02, 0, 106, {25, 28, 28, 25}},
      {2, 35, 0x2A, 0, 108, {26, 28, 28, 26}},
      {2, 36, 0x02, 0, 109, {}},
      {2, 36, 0x2A, 0, 111, {}},
      {0, 31, 0x2A, 821, 96, {}},
      {1, 35, 0x2A, 821, 108, {}},  // 2021+ S/X: only 110 is grouped
      {0, 36, 0x0A, 0, 110, Sizes(5, 22)},
      {1, 36, 0x0A, 821, 110, Sizes(5, 22)},
      {2, 36, 0x0A, 0, 110, {}},  // 110 on a 3/Y chassis is not grouped
      {0, 35, 0x0A, 0, 0, {}},    // a 2-brick frame anywhere but mux 36 is ignored
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(testing::Message() << "chassis " << c.chassis << ", " << int(c.cells) << " bricks, " << c.energy_x10);
    user_selected_tesla_GTW_chassisType = c.chassis;
    datalayer.battery.info.number_of_cells = 0;
    TeslaBattery pack;
    pack.setup();
    const bool full = c.last_flags == 0x2A;
    for (uint8_t mux = 0; mux < c.last_mux || (mux == c.last_mux && full); mux++) {
      pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
    }
    // A full scan then the second mux-0 frame publishes the count; a partial last frame publishes it directly.
    pack.handle_incoming_can_frame(full ? BrickFrame(0, 0x2A) : BrickFrame(c.last_mux, c.last_flags));
    if (c.energy_x10) {
      pack.handle_incoming_can_frame(EnergyWhenNewFrame(c.energy_x10));
    }
    EXPECT_EQ(datalayer.battery.info.number_of_cells, c.cells);
    EXPECT_EQ(grouping(), c.sizes);
  }
}

// A pack already mid-sequence at startup is grouped (display only) at its first wrap, one scan before the
// count is set, and the count itself, which chemistry_pending depends on, still waits for the second.
TEST_F(ModuleGroupingDriverTest, Tesla3YGroupsAtFirstWrapWhenStartedMidSequence) {
  TeslaBattery pack;
  pack.setup();
  pack.handle_incoming_can_frame(EnergyWhenNewFrame(821));
  for (uint8_t mux = 4; mux < 32; mux++) {
    pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
  }
  EXPECT_EQ(grouping(), Sizes{});
  pack.handle_incoming_can_frame(BrickFrame(0, 0x2A));  // first wrap
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 0);
  EXPECT_EQ(grouping(), LR);
  pack.handle_incoming_can_frame(EnergyWhenNewFrame(821));  // a capacity update keeps it
  EXPECT_EQ(grouping(), LR);
  for (uint8_t mux = 1; mux < 32; mux++) {
    pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
  }
  pack.handle_incoming_can_frame(BrickFrame(0, 0x2A));  // second wrap sets the count
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 96);
  EXPECT_EQ(grouping(), LR);
}

// A pack seen from its first page is not grouped before the count is set.
TEST_F(ModuleGroupingDriverTest, Tesla3YNotGroupedEarlyWhenStartedAtFirstPage) {
  TeslaBattery pack;
  pack.setup();
  pack.handle_incoming_can_frame(EnergyWhenNewFrame(821));
  Scan(pack, 32);
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 0);
  EXPECT_EQ(grouping(), Sizes{});
}

// Brick voltages land in the right slots for each frame type; unknown status bytes change nothing.
TEST_F(ModuleGroupingDriverTest, TeslaBrickVoltageFrames) {
  auto frame = [](uint8_t mux, uint8_t flags, uint16_t a, uint16_t b, uint16_t c) {
    CAN_frame f = BrickFrame(mux, flags);
    const uint16_t raw[3] = {a, b, c};
    for (int i = 0; i < 3; i++) {
      f.data.u8[2 + 2 * i] = raw[i] & 0xFF;
      f.data.u8[3 + 2 * i] = raw[i] >> 8;
    }
    return f;
  };
  auto& mV = datalayer.battery.status.cell_voltages_mV;
  for (auto& v : mV) {
    v = 0;
  }
  user_selected_tesla_GTW_chassisType = 0;
  TeslaBattery pack;
  pack.setup();
  pack.handle_incoming_can_frame(frame(5, 0x2A, 36000, 36010, 36020));  // 3 bricks, 0.1 mV raw
  EXPECT_EQ(mV[15], 3600);
  EXPECT_EQ(mV[16], 3601);
  EXPECT_EQ(mV[17], 3602);
  pack.handle_incoming_can_frame(frame(35, 0x02, 37000, 37010, 37020));  // 1 brick
  EXPECT_EQ(mV[105], 3700);
  EXPECT_EQ(mV[106], 0);
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 106);
  for (uint8_t flags : {0x00, 0x08, 0x0B, 0x2B, 0xFF}) {  // unknown status: ignored
    pack.handle_incoming_can_frame(frame(36, flags, 38000, 38010, 38020));
  }
  pack.handle_incoming_can_frame(frame(35, 0x0A, 38000, 38010, 38020));  // 2 bricks, but not mux 36
  EXPECT_EQ(mV[106], 0);
  EXPECT_EQ(mV[108], 0);
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 106);
  pack.handle_incoming_can_frame(frame(36, 0x0A, 39000, 39010, 39020));  // 2 bricks
  EXPECT_EQ(mV[108], 3900);
  EXPECT_EQ(mV[109], 3901);
  EXPECT_EQ(mV[110], 0);
  EXPECT_EQ(datalayer.battery.info.number_of_cells, 110);
  EXPECT_EQ(grouping(), Sizes(5, 22));
}

TEST_F(ModuleGroupingDriverTest, Tesla3YGroupingFollowsCapacityAndCount) {
  TeslaBattery pack;
  pack.setup();
  EXPECT_EQ(grouping(), Sizes());  // nothing received yet
  for (uint8_t mux = 0; mux <= 31; mux++) {
    pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
  }
  pack.handle_incoming_can_frame(BrickFrame(0, 0x2A));
  for (auto [energy_x10, sizes] : std::vector<std::pair<uint16_t, Sizes>>{{500, SR}, {821, LR}, {1, {}}}) {
    pack.handle_incoming_can_frame(EnergyWhenNewFrame(energy_x10));
    EXPECT_EQ(grouping(), sizes);
  }
  pack.handle_incoming_can_frame(EnergyWhenNewFrame(821));
  pack.handle_incoming_can_frame(BrickFrame(36, 0x02));  // the count moves to 109
  EXPECT_EQ(grouping(), Sizes());

  datalayer.battery.info.module_grouping = ModuleGrouping::from_equal(4, 24, 96);
  TeslaBattery fresh;
  fresh.setup();  // setup drops a grouping left by an earlier pack
  EXPECT_EQ(grouping(), Sizes());
}

// A 96-brick pack whose 0x392 mux 1 is missing or implausible still groups from the capacity when
// new in 0x292, the value the SOH estimate falls back to. A plausible 0x392 mux 1 wins over 0x292.
TEST_F(ModuleGroupingDriverTest, Tesla3YGroupingFromLegacyCapacityWhenNew) {
  auto scan96 = [](TeslaBattery& pack) {
    for (uint8_t mux = 0; mux <= 31; mux++) {
      pack.handle_incoming_can_frame(BrickFrame(mux, 0x2A));
    }
    pack.handle_incoming_can_frame(BrickFrame(0, 0x2A));
  };
  {  // no 0x392 at all, 0x292 reports 77.8 kWh after the bricks
    TeslaBattery pack;
    pack.setup();
    scan96(pack);
    EXPECT_EQ(grouping(), Sizes());
    pack.handle_incoming_can_frame(LegacyEnergyWhenNewFrame(778));
    EXPECT_EQ(datalayer.battery.info.number_of_cells, 96);
    EXPECT_EQ(grouping(), LR);
  }
  {  // 0x392 mux 1 implausible (0.1 kWh), 0x292 reports 77.8 kWh before the bricks
    TeslaBattery pack;
    pack.setup();
    pack.handle_incoming_can_frame(LegacyEnergyWhenNewFrame(778));
    pack.handle_incoming_can_frame(EnergyWhenNewFrame(1));
    scan96(pack);
    EXPECT_EQ(grouping(), LR);
  }
  {  // plausible 0x392 mux 1 wins: SR from 0x392, LR capacity in 0x292
    TeslaBattery pack;
    pack.setup();
    pack.handle_incoming_can_frame(LegacyEnergyWhenNewFrame(778));
    pack.handle_incoming_can_frame(EnergyWhenNewFrame(500));
    scan96(pack);
    EXPECT_EQ(grouping(), SR);
    pack.handle_incoming_can_frame(LegacyEnergyWhenNewFrame(778));
    EXPECT_EQ(grouping(), SR);
  }
  {  // 0x292 reads 0.1 kWh on some firmware: stays ungrouped
    TeslaBattery pack;
    pack.setup();
    pack.handle_incoming_can_frame(LegacyEnergyWhenNewFrame(1));
    scan96(pack);
    EXPECT_EQ(grouping(), Sizes());
  }
}

// ---- TeslaLegacyBattery (S/X 2012-2020) ----

TEST_F(ModuleGroupingDriverTest, LegacyFromCanFrames) {
  for (auto [bricks, sizes] :
       std::vector<std::pair<uint16_t, Sizes>>{{96, Sizes(16, 6)}, {84, Sizes(14, 6)}, {4, {}}, {83, {}}, {95, {}}}) {
    SCOPED_TRACE(bricks);
    TeslaLegacyBattery pack;
    pack.setup();
    EXPECT_EQ(grouping(), Sizes());  // the placeholder count of 14 is not 14 bricks
    FeedLegacyPack(pack, bricks);
    EXPECT_EQ(datalayer.battery.info.number_of_cells, bricks);
    EXPECT_EQ(grouping(), sizes);
  }
}
