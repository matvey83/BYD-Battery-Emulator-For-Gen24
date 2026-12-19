#ifndef MODULE_GROUPING_H
#define MODULE_GROUPING_H

#include <stdint.h>
#include <stdio.h>

// Bricks per module (in cell_voltages_mV order). module_count == 0 means unknown.
// Filled via from_sizes() or from_equal(), which fail closed unless sizes sum to brick_count.
struct ModuleGrouping {
  // Capped at 16: from_sizes and from_equal fail closed above that. Legacy S/X
  // 96-brick packs use all 16. Do not raise this unless a pack needs more.
  static constexpr uint8_t MAX_MODULES = 16;

  uint8_t module_count = 0;
  uint8_t bricks_in_module[MAX_MODULES] = {};

  bool known() const { return module_count > 0; }

  uint16_t brick_total() const {
    uint16_t total = 0;
    for (uint8_t i = 0; i < module_count; i++) {
      total += bricks_in_module[i];
    }
    return total;
  }

  static ModuleGrouping from_sizes(const uint8_t* sizes, uint8_t count, uint16_t brick_count) {
    ModuleGrouping g;
    if (sizes == nullptr || count == 0 || count > MAX_MODULES) {
      return g;
    }
    uint16_t total = 0;
    for (uint8_t i = 0; i < count; i++) {
      if (sizes[i] == 0) {
        return g;
      }
      total += sizes[i];
    }
    if (total != brick_count) {
      return g;
    }
    g.module_count = count;
    for (uint8_t i = 0; i < count; i++) {
      g.bricks_in_module[i] = sizes[i];
    }
    return g;
  }

  // N modules of the same size. Unknown if the product does not match
  // total_bricks, if bricks_each is 0, or if module_count is 0 or over MAX_MODULES.
  static ModuleGrouping from_equal(uint8_t module_count, uint8_t bricks_each, uint16_t total_bricks) {
    if (module_count == 0 || module_count > MAX_MODULES || bricks_each == 0) {
      return ModuleGrouping();
    }
    uint8_t sizes[MAX_MODULES];
    for (uint8_t i = 0; i < module_count; i++) {
      sizes[i] = bricks_each;
    }
    return from_sizes(sizes, module_count, total_bricks);
  }

  // Appends the sizes as a JSON array, for example [23,25,25,23]. Out is
  // anything with += (const char*), such as String or std::string.
  template <typename Out>
  void append_json(Out& out) const {
    out += "[";
    for (uint8_t i = 0; i < module_count; i++) {
      char num[8];
      snprintf(num, sizeof(num), i ? ",%u" : "%u", (unsigned)bricks_in_module[i]);
      out += num;
    }
    out += "]";
  }
};

#endif
