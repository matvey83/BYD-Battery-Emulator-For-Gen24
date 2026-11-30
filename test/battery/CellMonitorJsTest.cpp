#ifndef _WIN32  // popen and sys/wait.h
#include <gtest/gtest.h>

#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "../../Software/src/devboard/webserver/cellmonitor_js.h"

// Runs the pure helpers of the cell monitor page script (cellmonitor_js.h, the very text the page
// serves) under node with a few asserts. Skipped when node is not installed.

namespace {

// Appended to the page's helpers. Throws, and so exits non-zero, on the first failed assert.
const char js_checks[] = R"js(
const assert = require('assert');
const range = n => [...Array(n).keys()];
const gaps = q => q.map((c, i) => c < 0 ? i : -1).filter(i => i >= 0);
const cells = q => q.filter(c => c >= 0);

// The Modules row: exact text for a known grouping, nothing for an unknown one.
assert.strictEqual(modulesRow([23, 25, 25, 23]), '<br>Modules: 4');
assert.strictEqual(modulesRow(Array(16).fill(6)), '<br>Modules: 16');
assert.strictEqual(modulesRow(undefined), '');

// Gap columns at the boundaries, and every cell once, in order.
let q = columns(96, [23, 25, 25, 23]);
assert.strictEqual(q.length, 99);
assert.deepStrictEqual(gaps(q), [23, 49, 75]);
assert.deepStrictEqual(cells(q), range(96));

// No gaps when the grouping is unknown, a single module, or the sizes do not add up to the bars drawn.
assert.deepStrictEqual(columns(96, undefined), range(96));
assert.deepStrictEqual(columns(96, [96]), range(96));
assert.deepStrictEqual(columns(95, [23, 25, 25, 23]), range(95));
assert.deepStrictEqual(columns(97, [23, 25, 25, 23]), range(97));
assert.deepStrictEqual(columns(0, [23, 25, 25, 23]), []);

// Pointer lookup: columns map to cells, and a gap or a point outside the graph gives no cell.
assert.strictEqual(cellAt(q, 0), 0);
assert.strictEqual(cellAt(q, 22.5 / 99), 22);   // last bar of module 1
assert.strictEqual(cellAt(q, 23.5 / 99), -1);   // the gap
assert.strictEqual(cellAt(q, 24.5 / 99), 23);   // first bar of module 2, not 24
assert.strictEqual(cellAt(q, 98.5 / 99), 95);
assert.ok(!(cellAt(q, 1) >= 0));
assert.strictEqual(cellAt(columns(96, undefined), 0.5), 48);
)js";

bool node_available() {
  FILE* pipe = popen("node --version 2>&1", "r");
  if (!pipe) {
    return false;
  }
  char buffer[64];
  const bool printed = fgets(buffer, sizeof(buffer), pipe) != nullptr;
  const int status = pclose(pipe);
  return printed && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

}  // namespace

TEST(CellMonitorJsTest, ModulesRowGapColumnsAndPointerLookup) {
  if (!node_available()) {
    GTEST_SKIP() << "node is not installed";
  }

  const std::filesystem::path script =
      std::filesystem::temp_directory_path() / ("cellmonitor_js_test_" + std::to_string(getpid()) + ".js");
  {
    std::ofstream out(script);
    out << cellmonitor_logic_js << js_checks;
  }

  std::string output;
  FILE* pipe = popen(("node " + script.string() + " 2>&1").c_str(), "r");
  ASSERT_NE(pipe, nullptr);
  char buffer[256];
  while (fgets(buffer, sizeof(buffer), pipe)) {
    output += buffer;
  }
  const int status = pclose(pipe);
  std::filesystem::remove(script);

  EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << output;
}

// Groups, imbalance colour, and the fixed-gap pointer lookup.
const char js_group_checks[] = R"js(
const assert = require('assert');
const range = n => [...Array(n).keys()];

// 4-module Model 3/Y Long Range, and 16-module legacy Model S.
const m4 = [23, 25, 25, 23];
const m16 = Array(16).fill(6);
const g4 = moduleGroups(96, m4);
const g16 = moduleGroups(96, m16);
assert.strictEqual(g4.length, 4);
assert.deepStrictEqual(g4.map(g => [g.i0, g.i1, g.size, g.label]),
  [[0, 23, 23, 'M1'], [23, 48, 25, 'M2'], [48, 73, 25, 'M3'], [73, 96, 23, 'M4']]);
assert.strictEqual(g16.length, 16);
assert.strictEqual(g16[0].label, 'M1');
assert.deepStrictEqual([g16[0].i0, g16[0].i1], [0, 6]);
assert.deepStrictEqual([g16[15].i0, g16[15].i1, g16[15].label], [90, 96, 'M16']);

// Unknown, a single module, or a size mismatch: no groups, so the graph stays ungrouped.
assert.strictEqual(moduleGroups(96, undefined), null);
assert.strictEqual(moduleGroups(96, [96]), null);
assert.strictEqual(moduleGroups(95, m4), null);
assert.strictEqual(moduleGroups(97, m4), null);
assert.strictEqual(moduleGroups(0, m4), null);
assert.strictEqual(moduleGroups(96, Array(16).fill(6).concat([1])), null);

// Thresholds: equal to the limit stays on the quieter side.
assert.strictEqual(IMBALANCE_YELLOW_MV, 10);
assert.strictEqual(IMBALANCE_RED_MV, 30);
assert.strictEqual(imbalanceClass(0), '');
assert.strictEqual(imbalanceClass(10), '');
assert.strictEqual(imbalanceClass(11), 'yellow');
assert.strictEqual(imbalanceClass(30), 'yellow');
assert.strictEqual(imbalanceClass(31), 'red');

// max-min of the cells in one group, 0 when the span is empty.
const d4 = Array(96).fill(3900);
d4[0] = 3900; d4[22] = 3910;                 // M1: 10 mV, normal
d4[23] = 3900; d4[24] = 3911;                 // M2: 11 mV, yellow
d4[48] = 3900; d4[49] = 3930;                 // M3: 30 mV, yellow
d4[73] = 3900; d4[74] = 3931;                 // M4: 31 mV, red
assert.strictEqual(moduleImbalance(d4, g4[0]), 10);
assert.strictEqual(moduleImbalance(d4, g4[1]), 11);
assert.strictEqual(moduleImbalance(d4, g4[2]), 30);
assert.strictEqual(moduleImbalance(d4, g4[3]), 31);
assert.strictEqual(imbalanceClass(moduleImbalance(d4, g4[0])), '');
assert.strictEqual(imbalanceClass(moduleImbalance(d4, g4[1])), 'yellow');
assert.strictEqual(imbalanceClass(moduleImbalance(d4, g4[2])), 'yellow');
assert.strictEqual(imbalanceClass(moduleImbalance(d4, g4[3])), 'red');
assert.strictEqual(moduleImbalance([], {i0: 0, i1: 0}), 0);

// Pointer: 5px per cell, 10px gaps. 4-module width = 96*5 + 3*10 = 510.
const w4 = 96 * 5 + 3 * MODULE_GAP_PX;
assert.strictEqual(MODULE_GAP_PX, 10);
assert.strictEqual(cellAtGrouped(96, m4, w4, 0, MODULE_GAP_PX), 0);
assert.strictEqual(cellAtGrouped(96, m4, w4, 23 * 5 - 1, MODULE_GAP_PX), 22); // last of M1
assert.strictEqual(cellAtGrouped(96, m4, w4, 23 * 5, MODULE_GAP_PX), -1);     // first px of the gap
assert.strictEqual(cellAtGrouped(96, m4, w4, 23 * 5 + 9, MODULE_GAP_PX), -1); // last px of the gap
assert.strictEqual(cellAtGrouped(96, m4, w4, 23 * 5 + 10, MODULE_GAP_PX), 23); // first of M2
assert.strictEqual(cellAtGrouped(96, m4, w4, w4 - 1, MODULE_GAP_PX), 95);
assert.strictEqual(cellAtGrouped(96, m4, w4, w4, MODULE_GAP_PX), -1);
assert.strictEqual(cellAtGrouped(96, m4, w4, -1, MODULE_GAP_PX), -1);

// 16-module width = 96*5 + 15*10 = 630. First cell of M16 sits after 15 groups and 15 gaps.
const w16 = 96 * 5 + 15 * MODULE_GAP_PX;
const m16start = 15 * 6 * 5 + 15 * MODULE_GAP_PX;
assert.strictEqual(cellAtGrouped(96, m16, w16, 0, MODULE_GAP_PX), 0);
assert.strictEqual(cellAtGrouped(96, m16, w16, m16start - 1, MODULE_GAP_PX), -1); // last gap
assert.strictEqual(cellAtGrouped(96, m16, w16, m16start, MODULE_GAP_PX), 90);
assert.strictEqual(cellAtGrouped(96, m16, w16, w16 - 1, MODULE_GAP_PX), 95);

// Without a grouping the width is split equally, the same as a simple fraction.
assert.strictEqual(cellAtGrouped(96, undefined, 960, 0, MODULE_GAP_PX), 0);
assert.strictEqual(cellAtGrouped(96, undefined, 960, 480, MODULE_GAP_PX), 48);
assert.strictEqual(cellAtGrouped(96, undefined, 960, 959, MODULE_GAP_PX), 95);
assert.strictEqual(cellAtGrouped(96, undefined, 960, 960, MODULE_GAP_PX), -1);
)js";

TEST(CellMonitorJsTest, ModuleGroupsImbalanceAndGroupedPointer) {
  if (!node_available()) {
    GTEST_SKIP() << "node is not installed";
  }

  const std::filesystem::path script =
      std::filesystem::temp_directory_path() / ("cellmonitor_js_groups_" + std::to_string(getpid()) + ".js");
  {
    std::ofstream out(script);
    out << cellmonitor_logic_js << js_group_checks;
  }

  std::string output;
  FILE* pipe = popen(("node " + script.string() + " 2>&1").c_str(), "r");
  ASSERT_NE(pipe, nullptr);
  char buffer[256];
  while (fgets(buffer, sizeof(buffer), pipe)) {
    output += buffer;
  }
  const int status = pclose(pipe);
  std::filesystem::remove(script);

  EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << output;
}

#endif
