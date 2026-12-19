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

// Set by safety.cpp, cleared here as inverter_alive_tests.cpp does (the holds are cleared in tests.cpp)
extern bool inverter_detected;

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
    // Default false in the datalayer; true here so a pack-2 or pack-3 hold shows
    datalayer.system.status.battery2_allowed_contactor_closing = true;
    datalayer.system.status.battery3_allowed_contactor_closing = true;
    for (DATALAYER_BATTERY_TYPE* pack : {&datalayer.battery, &datalayer.battery2, &datalayer.battery3}) {
      pack->info.min_cell_voltage_mV = MIN_CELL_MV;
      pack->info.max_cell_voltage_mV = MAX_CELL_MV;
      pack->status.cell_min_voltage_mV = 3700;
      pack->status.cell_max_voltage_mV = 3750;
    }
    set_millis64(AFTER_GRACE_MS);
  }

  void TearDown() override {
    battery2_detected = false;
    user_selected_inverter_long_CAN_timeout = false;
    set_millis64(0);
  }

  // n passes of the 1 s safety loop, each with the batteries (and optionally the inverter) still talking
  static void run_seconds(int n, bool inverter_talking = false, bool battery_talking = true) {
    for (int i = 0; i < n; i++) {
      if (inverter_talking) {
        datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
      }
      datalayer.battery.status.CAN_battery_still_alive = battery_talking ? CAN_STILL_ALIVE : 0;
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

  // A CAN inverter that is talking: seen, and its counter refreshed
  static void talking_inverter(InverterProtocolType type = InverterProtocolType::BydCan) {
    user_selected_inverter_protocol = type;
    setup_inverter();
    ASSERT_NE(inverter, nullptr);
    inverter_detected = true;
    datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  }

  static void add_pack2() {
    battery2 = new TestFakeBattery(&datalayer.battery2, CAN_Interface::CAN_NATIVE);
    battery2->battery_index = 2;
    battery2_detected = true;
  }
};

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

struct BootWait {
  InverterProtocolType protocol;
  bool long_can_timeout;
  int wait_s;
};

class NoInverterBootWaitTest : public NoInverterProtectionTest, public ::testing::WithParamInterface<BootWait> {};

TEST_P(NoInverterBootWaitTest, NothingHappensUntilTheInverterHadItsTime) {
  set_millis64(0);
  user_selected_inverter_long_CAN_timeout = GetParam().long_can_timeout;
  if (GetParam().protocol != InverterProtocolType::None) {
    silent_inverter(GetParam().protocol);
  }
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV;  // At the limit from boot on

  run_seconds(GetParam().wait_s);
  EXPECT_FALSE(held()) << "contactors close at boot as before, and a slow inverter is not cut off";
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);
  run_seconds(6);  // The first pass after the wait plus NO_INVERTER_TRIP_S more
  EXPECT_TRUE(held());
}

INSTANTIATE_TEST_SUITE_P(Waits, NoInverterBootWaitTest,
                         ::testing::Values(BootWait{InverterProtocolType::None, false, 60},      // No inverter
                                           BootWait{InverterProtocolType::SmaBydH, false, 300},  // Startup grace
                                           BootWait{InverterProtocolType::BydCan, true, 180},    // Long CAN timeout
                                           BootWait{InverterProtocolType::BydModbus, false,
                                                    5 * MODBUS_INV_WATCHDOG_DEFAULT_S}));  // Five watchdog periods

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
  add_pack2();
  run_seconds(6);
  EXPECT_TRUE(no_inverter_protection_holds_open(2));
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

struct Trip {
  uint16_t min_mV;
  uint16_t max_mV;
  bool battery_talking;
  int16_t event_data;  // The cell that tripped, 0 = no cell data
};

class NoInverterTripTest : public NoInverterProtectionTest, public ::testing::WithParamInterface<Trip> {};

TEST_P(NoInverterTripTest, OpensAfterAboutFiveSeconds) {
  datalayer.battery.status.cell_min_voltage_mV = GetParam().min_mV;
  datalayer.battery.status.cell_max_voltage_mV = GetParam().max_mV;

  run_seconds(5, false, GetParam().battery_talking);
  EXPECT_TRUE(allowed());
  run_seconds(1, false, GetParam().battery_talking);
  EXPECT_FALSE(allowed());
  EXPECT_TRUE(no_inverter_protection_holds_open(1));
  EXPECT_EQ(event_state(), EVENT_STATE_ACTIVE);
  EXPECT_EQ(get_event_pointer(EVENT_NO_INVERTER_CELL_LIMIT)->data, GetParam().event_data);
}

INSTANTIATE_TEST_SUITE_P(Cells, NoInverterTripTest,
                         ::testing::Values(Trip{MIN_CELL_MV, 3750, true, MIN_CELL_MV},  // At the minimum counts
                                           Trip{3700, MAX_CELL_MV, true, MAX_CELL_MV},  // At the maximum counts
                                           Trip{0, 0, true, 0},                         // No cell data
                                           Trip{3700, 3750, false, 0}));  // In range, but the battery went silent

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

  talking_inverter();
  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - 101;  // Beyond the critical limit
  run_seconds(1, true);
  EXPECT_FALSE(allowed()) << "an inverter alone is not enough";

  datalayer.battery.status.cell_min_voltage_mV = MIN_CELL_MV - 100;  // Within it
  run_seconds(1, true);
  EXPECT_TRUE(allowed());
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
}

struct Release {
  InverterProtocolType protocol;
  bool sets_permission;  // The integration grants the permission itself (Kostal, Solax)
  bool permission_before;
  bool withdrawn_while_held;
  bool expected;
};

class NoInverterReleaseTest : public NoInverterProtectionTest, public ::testing::WithParamInterface<Release> {};

// The release gives back what the integration last set, and never a permission it could not be seen
// to withdraw behind the forced false
TEST_P(NoInverterReleaseTest, ReleaseKeepsTheIntegrationsPermission) {
  datalayer.system.status.inverter_allows_contactor_closing = GetParam().permission_before;
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  ASSERT_TRUE(no_inverter_protection_holds_open(1));
  ASSERT_FALSE(allowed());

  talking_inverter(GetParam().protocol);
  ASSERT_EQ(inverter->sets_contactor_permission(), GetParam().sets_permission);
  if (GetParam().withdrawn_while_held) {  // On a timeout or an open request, written over the forced false
    datalayer.system.status.inverter_allows_contactor_closing = false;
  }
  datalayer.battery.status.cell_min_voltage_mV = 3200;
  run_seconds(1);
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_EQ(allowed(), GetParam().expected);
}

INSTANTIATE_TEST_SUITE_P(Permissions, NoInverterReleaseTest,
                         ::testing::Values(Release{InverterProtocolType::BydCan, false, false, false, false},
                                           Release{InverterProtocolType::Solax, true, true, true, false},
                                           Release{InverterProtocolType::BydCan, false, true, false, true}));

TEST_F(NoInverterProtectionTest, NoChangeWithAnInverterPresent) {
  talking_inverter();
  datalayer.battery.status.cell_min_voltage_mV = 2800;
  datalayer.battery.status.cell_max_voltage_mV = 4300;

  run_seconds(60, true);
  EXPECT_TRUE(allowed());
  EXPECT_FALSE(no_inverter_protection_holds_open(1));
  EXPECT_EQ(event_state(), EVENT_STATE_INACTIVE);

  // And an inverter that withdraws its permission keeps it withdrawn
  datalayer.system.status.inverter_allows_contactor_closing = false;
  run_seconds(1, true);
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, AMissingInverterCountsAsNone) {
  EXPECT_FALSE(inverter_is_alive()) << "no inverter selected";
  talking_inverter();
  run_seconds(1);
  ASSERT_TRUE(inverter_is_alive());

  datalayer.system.status.CAN_inverter_still_alive = 0;  // Gone quiet for a full minute
  EXPECT_FALSE(inverter_is_alive());

  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  EXPECT_FALSE(allowed());
}

TEST_F(NoInverterProtectionTest, OnlyTheOutOfRangePackIsOpened) {
  add_pack2();
  datalayer.battery2.status.cell_min_voltage_mV = 2950;

  run_seconds(6);
  EXPECT_TRUE(allowed()) << "pack 1 is in range";
  EXPECT_TRUE(no_inverter_protection_holds_open(2));
  EXPECT_FALSE(datalayer.system.status.battery2_allowed_contactor_closing);
  EXPECT_EQ(event_state(2), EVENT_STATE_ACTIVE);
  EXPECT_EQ(event_state(1), EVENT_STATE_INACTIVE);
}

TEST_F(NoInverterProtectionTest, KeepsWorkingAfterTheMillisWrap) {
  // 49.7 days in, millis() has wrapped back to a few seconds: the grace must not start over
  set_millis64((1ULL << 32) + 1000);
  datalayer.battery.status.cell_min_voltage_mV = 2950;
  run_seconds(6);
  EXPECT_FALSE(allowed());
}

TEST(NoInverterDetectionTests, BydModbusIsNotAliveBeforeRegister401Changes) {
  user_selected_inverter_protocol = InverterProtocolType::BydModbus;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);
  EXPECT_FALSE(inverter_is_alive());
}

}  // namespace
