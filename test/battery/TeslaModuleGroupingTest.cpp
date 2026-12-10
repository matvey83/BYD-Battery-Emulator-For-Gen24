#include <gtest/gtest.h>

#include <array>
#include <string>
#include <vector>

#include "../../Software/src/battery/TESLA-MODULES.h"
#include "../../Software/src/datalayer/module_grouping.h"

namespace {

using Sizes = std::vector<uint8_t>;

Sizes SizesOf(const ModuleGrouping& g) {
  return Sizes(g.bricks_in_module, g.bricks_in_module + g.module_count);
}

const Sizes LR = {23, 25, 25, 23};  // Mid Range and Long Range 96
const Sizes SR = {24, 24, 24, 24};  // Standard Range 96

}  // namespace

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

TEST(TeslaModuleGroupingTest, Layouts) {
  struct Case {
    uint16_t bricks;
    bool sx_chassis;
    uint16_t energy_x10;
    Sizes sizes;
  };
  const std::vector<Case> cases = {
      {96, false, 0, {}},
      {96, false, 1, {}},
      {96, false, 199, {}},
      {96, false, 200, {}},
      {96, false, 449, {}},
      {96, false, 450, SR},
      {96, false, 600, SR},
      {96, false, 601, LR},
      {96, false, 821, LR},
      {96, false, 1000, LR},
      {96, false, 1001, {}},
      {96, false, 1023, {}},
      {96, true, 821, {}},
      {106, false, 0, {25, 28, 28, 25}},
      {106, false, 821, {25, 28, 28, 25}},
      {108, false, 0, {26, 28, 28, 26}},
      {108, true, 0, {}},
      {110, true, 0, Sizes(5, 22)},
      {110, false, 0, {}},
      {110, false, 821, {}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(testing::Message() << c.bricks << " bricks, " << c.energy_x10 << " x0.1 kWh, sx " << c.sx_chassis);
    ModuleGrouping g = tesla_module_grouping(c.bricks, c.sx_chassis, c.energy_x10);
    EXPECT_EQ(SizesOf(g), c.sizes);
    EXPECT_EQ(g.brick_total(), c.sizes.empty() ? 0 : c.bricks);
  }
}

TEST(TeslaModuleGroupingTest, OnlyTheExpectedCountsAreKnown) {
  for (unsigned bricks = 0; bricks <= 255; bricks++) {
    SCOPED_TRACE(bricks);
    EXPECT_EQ(tesla_module_grouping(bricks, false, 821).known(), bricks == 96 || bricks == 106 || bricks == 108);
    EXPECT_EQ(tesla_module_grouping(bricks, true, 821).known(), bricks == 110);
  }
}
