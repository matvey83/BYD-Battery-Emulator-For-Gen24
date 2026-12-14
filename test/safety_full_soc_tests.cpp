#include <gtest/gtest.h>

#include "../Software/src/battery/BATTERIES.h"
#include "../Software/src/battery/TEST-FAKE-BATTERY.h"
#include "../Software/src/datalayer/battery_aggregate.h"
#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/devboard/safety/safety.h"
#include "../Software/src/devboard/utils/events.h"

/* A SOC above 100.00% counts as full. Some BMSes report a little over 100% at the top of charge,
   and the check matched exactly 10000 only, so 100.01% and up kept the charge limit open and
   never raised EVENT_BATTERY_FULL. */

namespace {

class SafetyFullSocTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // The global DataLayerResetListener has already reset datalayer and events and deleted the packs.
    init_events();
    battery = new TestFakeBattery();
    datalayer.system.info.configured_batteries = 1;
    datalayer.system.info.CPU_free_heap = 200000;  // Keep the low-heap check quiet
    datalayer.battery_settings.soc_scaling_active = false;
    battery_detected = true;
    battery2_detected = false;
    battery3_detected = false;
    datalayer.battery.status.voltage_dV = 3700;
    datalayer.battery.status.cell_max_voltage_mV = 3700;
    datalayer.battery.status.cell_min_voltage_mV = 3690;
    run_cycle(5000);  // Clears a full flag another suite may have left behind
    reset_all_events();
  }

  // The drivers publish what the BMS allows, the packs are rolled up, the safety layer runs.
  static void run_cycle(uint16_t real_soc) {
    datalayer.battery.status.real_soc = real_soc;
    datalayer.battery.status.max_charge_power_W = 5000;
    datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
    update_aggregate_values();
    update_machineryprotection(1000);
  }
};

}  // namespace

TEST_F(SafetyFullSocTest, SocAbove100PercentIsFull) {
  run_cycle(10200);

  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(get_event_pointer(EVENT_BATTERY_FULL)->state, EVENT_STATE_ACTIVE);
}

TEST_F(SafetyFullSocTest, SocExactly100PercentIsFull) {
  run_cycle(10000);

  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(get_event_pointer(EVENT_BATTERY_FULL)->state, EVENT_STATE_ACTIVE);
}

TEST_F(SafetyFullSocTest, SocJustBelow100PercentIsNotFull) {
  run_cycle(9999);

  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 5000u);
  EXPECT_NE(get_event_pointer(EVENT_BATTERY_FULL)->state, EVENT_STATE_ACTIVE);
}
