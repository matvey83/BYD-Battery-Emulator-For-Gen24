#include <gtest/gtest.h>

#include "../Software/src/battery/BATTERIES.h"
#include "../Software/src/battery/TEST-FAKE-BATTERY.h"
#include "../Software/src/communication/contactorcontrol/comm_contactorcontrol.h"
#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/devboard/safety/safety.h"
#include "../Software/src/devboard/utils/events.h"
#include "../Software/src/inverter/INVERTERS.h"

/* With no inverter detected, nothing tells an inverter that does not talk to the emulator to stop
   at the cell limits. After a boot wait (60 s, or longer for an inverter the emulator gives more
   time), a pack out of its cell limits (or without cell data) for about 5 s has its contactors opened, held open while no inverter is detected, and released
   only once an inverter is detected and every cell is within the critical limits. */

// Globals in safety.cpp with no reset of their own, cleared here as inverter_alive_tests.cpp does
extern bool inverter_detected;
extern bool no_inverter_hold[3];
extern uint8_t no_inverter_out_of_range_s[3];

namespace {

constexpr uint16_t MIN_CELL_MV = 3000;
constexpr uint16_t MAX_CELL_MV = 4200;
constexpr uint64_t AFTER_GRACE_MS = 100000;
constexpr uint16_t CELL_CRITICAL_MV = 100;  // As in safety.cpp

class NoInverterProtectionTest : public ::testing::Test {
 protected:
  void SetUp() override {
    // The global DataLayerResetListener has already reset the datalayer and events and deleted the
    // battery and inverter instances
    init_events();
    battery = new TestFakeBattery();
    datalayer.system.info.CPU_free_heap = 200000;  // Keep the low-heap check quiet
    emulator_pause_request_ON = false;
    emulator_pause_status = NORMAL;
    battery_detected = true;
    inverter_detected = false;
    clear_holds();
    for (DATALAYER_BATTERY_TYPE* pack : {&datalayer.battery, &datalayer.battery2, &datalayer.battery3}) {
      pack->info.min_cell_voltage_mV = MIN_CELL_MV;
      pack->info.max_cell_voltage_mV = MAX_CELL_MV;
      pack->status.cell_min_voltage_mV = 3700;
      pack->status.cell_max_voltage_mV = 3750;
    }
    set_millis64(AFTER_GRACE_MS);
  }

  void TearDown() override {
    clear_holds();
    set_millis64(0);
  }

  static void clear_holds() {
    for (uint8_t i = 0; i < 3; i++) {
      no_inverter_hold[i] = false;
      no_inverter_out_of_range_s[i] = 0;
    }
    apply_no_inverter_protection();  // Gives back the permission a test left held
    datalayer.system.status.inverter_allows_contactor_closing = true;
    datalayer.system.status.battery2_allowed_contactor_closing = true;
    datalayer.system.status.battery3_allowed_contactor_closing = true;
  }

  // n passes of the 1 s safety loop, each with the battery still talking
  static void run_seconds(int n) {
    for (int i = 0; i < n; i++) {
      datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
      datalayer.battery2.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
      datalayer.battery3.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
      update_machineryprotection((uint32_t)millis64());
      set_millis64(millis64() + 1000);
    }
  }

  static bool allowed() { return datalayer.system.status.inverter_allows_contactor_closing; }

  static EVENTS_STATE_TYPE event_state(uint8_t number = 1) {
    return get_event_pointer((EVENTS_ENUM_TYPE)(EVENT_NO_INVERTER_CELL_LIMIT + number - 1))->state;
  }

  // A CAN inverter that is talking: seen, and its counter refreshed every pass
  static void talking_can_inverter() {
    user_selected_inverter_protocol = InverterProtocolType::BydCan;
    setup_inverter();
    datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  }
};

TEST_F(NoInverterProtectionTest, NothingHappensDuringTheBootGrace) {
  set_millis64(0);
  datalayer.battery.status.cell_min_voltage_mV = 2900;  // Below the minimum from boot on

  run_seconds(60);  // 0 s to 59 s
  EXPECT_TRUE(allowed()) << "contactors close at boot as before, whatever the cells read";
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);

  run_seconds(5);  // 60 s to 64 s: the first pass after the grace plus 4 more
  EXPECT_TRUE(allowed()) << "still debouncing";

  run_seconds(1);  // 65 s
  EXPECT_FALSE(allowed()) << "5 s after the grace, the pack is opened";
}

// A selected inverter that has not been heard yet gets as long as the emulator gives it before
// reporting it missing. Until then only a cell beyond the critical limits opens the contactors.
static bool held() {
  return no_inverter_protection_holds_open(1);
}

static void silent_inverter(InverterProtocolType type) {
  user_selected_inverter_protocol = type;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);
}

TEST_F(NoInverterProtectionTest, AnSmaInverterGetsItsFiveMinuteStartupGrace) {
  set_millis64(0);
  silent_inverter(InverterProtocolType::SmaBydH);
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV;  // At the limit from boot on

  run_seconds(300);  // 0 s to 299 s
  EXPECT_FALSE(held()) << "a slow inverter is not cut off at boot";
  run_seconds(6);  // 300 s to 305 s
  EXPECT_TRUE(held());
}

TEST_F(NoInverterProtectionTest, TheLongCanTimeoutIsWaitedFor) {
  set_millis64(0);
  user_selected_inverter_long_CAN_timeout = true;
  silent_inverter(InverterProtocolType::BydCan);
  datalayer.battery.status.cell_max_voltage_mV = MAX_CELL_MV;

  run_seconds(180);
  EXPECT_FALSE(held());
  run_seconds(6);
  EXPECT_TRUE(held());
  user_selected_inverter_long_CAN_timeout = false;
}

TEST_F(NoInverterProtectionTest, BydModbusGetsFiveWatchdogPeriods) {
  set_millis64(0);
  silent_inverter(InverterProtocolType::BydModbus);
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV;

  run_seconds(5 * MODBUS_INV_WATCHDOG_DEFAULT_S);
  EXPECT_FALSE(held());
  run_seconds(6);
  EXPECT_TRUE(held());
}

TEST_F(NoInverterProtectionTest, BeyondTheCriticalLimitOpensWhileWaitingForTheInverter) {
  set_millis64(10000);
  silent_inverter(InverterProtocolType::SmaBydH);
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - CELL_CRITICAL_MV - 1;

  run_seconds(5);
  EXPECT_FALSE(held()) << "debounced like the trip after the wait";
  run_seconds(1);
  EXPECT_TRUE(held());
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, MIN_CELL_MV - CELL_CRITICAL_MV - 1);

  datalayer.battery2.status.cell_max_voltage_mV = MAX_CELL_MV + CELL_CRITICAL_MV + 1;  // Too high
  battery2 = new TestFakeBattery(&datalayer.battery2, CAN_Interface::CAN_NATIVE);
  battery2->battery_index = 2;
  battery2_detected = true;
  run_seconds(6);
  EXPECT_TRUE(no_inverter_protection_holds_open(2));
  battery2_detected = false;
}

TEST_F(NoInverterProtectionTest, AtTheCriticalLimitOrWithoutCellDataItWaitsForTheInverter) {
  set_millis64(10000);
  silent_inverter(InverterProtocolType::SmaBydH);
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - CELL_CRITICAL_MV;
  datalayer.battery.status.cell_max_voltage_mV = MAX_CELL_MV + CELL_CRITICAL_MV;
  run_seconds(30);
  EXPECT_FALSE(held());

  datalayer.battery.status.cell_min_voltage_mV = 0;  // The battery may still be starting up too
  datalayer.battery.status.cell_max_voltage_mV = 0;
  run_seconds(30);
  EXPECT_FALSE(held());
}

TEST_F(NoInverterProtectionTest, LowCellOpensAfterAboutFiveSeconds) {
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV;  // At the minimum counts

  run_seconds(5);
  EXPECT_TRUE(allowed());
  run_seconds(1);
  EXPECT_FALSE(allowed());
  EXPECT_EQ(event_state(), EVENT_STATE_ACTIVE);
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, MIN_CELL_MV);
  EXPECT_TRUE(no_inverter_protection_holds_open(1));
}

TEST_F(NoInverterProtectionTest, HighCellOpensAfterAboutFiveSeconds) {
  datalayer.battery.status.cell_max_voltage_mV = MAX_CELL_MV;  // At the maximum counts

  run_seconds(5);
  EXPECT_TRUE(allowed());
  run_seconds(1);
  EXPECT_FALSE(allowed());
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, MAX_CELL_MV);
}

TEST_F(NoInverterProtectionTest, ShortExcursionDoesNotOpen) {
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(5);
  datalayer.battery.status.cell_min_voltage_mV = 3100;  // Back in range for one pass
  run_seconds(1);
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(5);

  EXPECT_TRUE(allowed()) << "the debounce starts over once the cells are back in range";
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);
}

TEST_F(NoInverterProtectionTest, InRangeCellsNeverOpen) {
  run_seconds(120);
  EXPECT_TRUE(allowed());
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);
}

TEST_F(NoInverterProtectionTest, NoCellDataOpens) {
  datalayer.battery.status.cell_min_voltage_mV = 0;
  datalayer.battery.status.cell_max_voltage_mV = 0;

  run_seconds(6);
  EXPECT_FALSE(allowed());
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, 0) << "0 = no cell data";
}

TEST_F(NoInverterProtectionTest, SilentBatteryOpens) {
  // Cells still read in range, but the battery stopped talking
  for (int i = 0; i < 6; i++) {
    datalayer.battery.status.CAN_battery_still_alive = 0;
    update_machineryprotection((uint32_t)millis64());
    set_millis64(millis64() + 1000);
  }
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, HeldOpenWhileNoInverterEvenAfterTheRebound) {
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_FALSE(allowed());

  datalayer.battery.status.cell_min_voltage_mV = 3300;  // Rebound once the load is gone
  run_seconds(300);
  EXPECT_FALSE(allowed()) << "no close/open cycling on the rebound";
  EXPECT_EQ(event_state(), EVENT_STATE_ACTIVE);

  reset_all_events();  // Clearing the events on the web page does not hide why it is held
  run_seconds(1);
  EXPECT_EQ(event_state(), EVENT_STATE_ACTIVE);
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, 2950);

  // Every contactor tick holds it too, whatever wrote the permission in between
  datalayer.system.status.inverter_allows_contactor_closing = true;
  apply_no_inverter_protection();
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, ReleasedOnlyWithAnInverterAndCellsWithinCriticalLimits) {
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_FALSE(allowed());

  talking_can_inverter();
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - 101;  // Beyond the critical limit
  run_seconds(1);
  EXPECT_FALSE(allowed()) << "an inverter alone is not enough";

  datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - 100;  // Within it
  run_seconds(1);
  EXPECT_TRUE(allowed());
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
}

TEST_F(NoInverterProtectionTest, NotReleasedByCellsAloneWithoutAnInverter) {
  datalayer.battery.status.cell_max_voltage_mV = 4250;
  run_seconds(6);
  ASSERT_FALSE(allowed());

  datalayer.battery.status.cell_max_voltage_mV = 4000;
  run_seconds(10);
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, ReleaseGivesBackWhatTheInverterIntegrationLastSet) {
  // An integration that grants the permission itself (Kostal, Solax) had withdrawn it
  datalayer.system.status.inverter_allows_contactor_closing = false;
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_TRUE(no_inverter_protection_holds_open(1));

  talking_can_inverter();
  datalayer.battery.status.cell_min_voltage_mV = 3200;
  run_seconds(1);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_FALSE(allowed()) << "the release must not grant what the integration had not";
}

TEST_F(NoInverterProtectionTest, ReleaseDoesNotRestoreAPermissionASelfGrantingInverterWithdrewWhileHeld) {
  // Solax grants the permission itself and sets it false again on a timeout or an open request. Behind the
  // forced false that withdrawal cannot be seen, so the release must not put back the saved true.
  user_selected_inverter_protocol = InverterProtocolType::Solax;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);
  ASSERT_TRUE(inverter->sets_contactor_permission());
  datalayer.system.status.inverter_allows_contactor_closing = true;
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_TRUE(no_inverter_protection_holds_open(1));
  ASSERT_FALSE(allowed());

  // The integration withdraws (writes false over the forced false), then the hold ends
  datalayer.system.status.inverter_allows_contactor_closing = false;
  datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  inverter_detected = true;
  datalayer.battery.status.cell_min_voltage_mV = 3200;
  run_seconds(1);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_FALSE(allowed()) << "the release must not bring back a permission the inverter had withdrawn";
}

TEST_F(NoInverterProtectionTest, ReleaseRestoresThePermissionForAnInverterThatDoesNotSetIt) {
  datalayer.system.status.inverter_allows_contactor_closing = true;
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_TRUE(no_inverter_protection_holds_open(1));
  talking_can_inverter();
  ASSERT_FALSE(inverter->sets_contactor_permission());
  datalayer.battery.status.cell_min_voltage_mV = 3200;
  run_seconds(1);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_TRUE(allowed());
}

TEST_F(NoInverterProtectionTest, NoChangeWithAnInverterPresent) {
  talking_can_inverter();
  datalayer.battery.status.cell_min_voltage_mV = 2800;
  datalayer.battery.status.cell_max_voltage_mV = 4300;

  for (int i = 0; i < 60; i++) {
    datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
    run_seconds(1);
  }
  EXPECT_TRUE(allowed());
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);

  // And an inverter that withdraws its permission keeps it withdrawn
  datalayer.system.status.inverter_allows_contactor_closing = false;
  datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  run_seconds(1);
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, AMissingInverterCountsAsNone) {
  talking_can_inverter();
  run_seconds(1);
  ASSERT_TRUE(inverter_is_alive());

  datalayer.system.status.CAN_inverter_still_alive = 0;  // Gone quiet for a full minute
  EXPECT_FALSE(inverter_is_alive());

  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, OnlyTheOutOfRangePackIsOpened) {
  battery2 = new TestFakeBattery(&datalayer.battery2, CAN_Interface::CAN_NATIVE);
  battery2->battery_index = 2;
  battery2_detected = true;
  datalayer.battery2.status.cell_min_voltage_mV = 2950;

  run_seconds(6);
  EXPECT_TRUE(allowed()) << "pack 1 is in range";
  EXPECT_TRUE(no_inverter_protection_holds_open(2));
  EXPECT_FALSE(datalayer.system.status.battery2_allowed_contactor_closing);
  EXPECT_EQ(event_state(2), EVENT_STATE_ACTIVE);
  EXPECT_EQ(event_state(1), EVENT_STATE_INACTIVE);
  battery2_detected = false;
}

TEST_F(NoInverterProtectionTest, KeepsWorkingAfterTheMillisWrap) {
  // 49.7 days in, millis() has wrapped back to a few seconds: the grace must not start over
  set_millis64((1ULL << 32) + 1000);
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  EXPECT_FALSE(allowed());
}

TEST(NoInverterDetectionTests, NoInverterSelectedIsNotAlive) {
  EXPECT_EQ(inverter, nullptr);
  EXPECT_FALSE(inverter_is_alive());
}

TEST(NoInverterDetectionTests, BydModbusIsNotAliveBeforeRegister401Changes) {
  user_selected_inverter_protocol = InverterProtocolType::BydModbus;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);
  EXPECT_FALSE(inverter_is_alive());
}

}  // namespace
