#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "../Software/src/datalayer/rest_timer.h"
#include "../Software/src/devboard/webserver/cellmonitor_json.h"

// The cell monitor's rest timer (rest_timer.h): per-pack rest / not at rest timing from the pack's
// current, the label it produces, and the page data tag that follows the label.

namespace {

constexpr uint32_t SECOND = 1000;

DATALAYER_BATTERY_TYPE unseen_pack() {
  DATALAYER_BATTERY_TYPE pack{};
  pack.status.CAN_battery_still_alive = CAN_STILL_ALIVE - 1;  // As at boot, before any BMS message
  return pack;
}

void bms_seen(DATALAYER_BATTERY_TYPE& pack) {
  pack.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
}

std::string label(const DATALAYER_BATTERY_TYPE& pack) {
  std::string out;
  rest_timer_append_label(out, pack.status.rest_timer_view);
  return out;
}

// Ticks once a second for the given number of seconds, starting one second after start_ms.
void run_seconds(RestTimer& timer, DATALAYER_BATTERY_TYPE& pack, uint32_t& now_ms, uint32_t seconds) {
  for (uint32_t i = 0; i < seconds; i++) {
    now_ms += SECOND;
    rest_timer_update(timer, pack, now_ms);
  }
}

// A pack whose BMS has been seen, with the given current, first ticked at start_ms.
void start(RestTimer& timer, DATALAYER_BATTERY_TYPE& pack, int16_t current_dA, uint32_t start_ms) {
  bms_seen(pack);
  pack.status.current_dA = current_dA;
  rest_timer_update(timer, pack, start_ms);
}

}  // namespace

TEST(RestTimer, WaitsForTheBmsBeforeCounting) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 5000;
  for (int i = 0; i < 120; i++) {
    rest_timer_update(timer, pack, now);
    now += SECOND;
    pack.status.CAN_battery_still_alive = 0;  // Counted down while nothing arrives
  }
  EXPECT_EQ(label(pack), "Waiting for current");
  EXPECT_EQ(rest_timer_view_state(pack.status.rest_timer_view), REST_TIMER_WAITING);

  // The first message: counting starts now, not from boot.
  start(timer, pack, 0, now);
  EXPECT_EQ(label(pack), "At rest: < 1 min (since boot)");
  run_seconds(timer, pack, now, 12 * 60);
  EXPECT_EQ(label(pack), "At rest: 12 min (since boot)");
}

TEST(RestTimer, RestFromBoot) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, -3, now);
  EXPECT_EQ(label(pack), "At rest: < 1 min (since boot)");
  run_seconds(timer, pack, now, 59);
  EXPECT_EQ(label(pack), "At rest: < 1 min (since boot)");
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "At rest: 1 min (since boot)");
  run_seconds(timer, pack, now, 11 * 60);
  EXPECT_EQ(label(pack), "At rest: 12 min (since boot)");
  run_seconds(timer, pack, now, 53 * 60);
  EXPECT_EQ(label(pack), "At rest: 1 h 5 min (since boot)");
}

TEST(RestTimer, ActiveFromBootKeepsTheTagWhileMinutesPass) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, 25, now);
  EXPECT_EQ(label(pack), "Not at rest (since boot)");
  const uint32_t tag = cellmonitor_data_tag(pack);
  const uint32_t view = pack.status.rest_timer_view;
  for (int minute = 0; minute < 130; minute++) {
    run_seconds(timer, pack, now, 60);
    EXPECT_EQ(label(pack), "Not at rest (since boot)");
    EXPECT_EQ(pack.status.rest_timer_view, view);
    EXPECT_EQ(cellmonitor_data_tag(pack), tag);
  }
}

TEST(RestTimer, RestThenActiveThenRest) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, 0, now);
  run_seconds(timer, pack, now, 3 * 3600);
  EXPECT_EQ(label(pack), "At rest: 3 h 0 min (since boot)");

  pack.status.current_dA = -50;  // Discharge starts
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "Not at rest: < 1 min since last rest");
  run_seconds(timer, pack, now, 12 * 60);
  EXPECT_EQ(label(pack), "Not at rest: 12 min since last rest");
  run_seconds(timer, pack, now, 113 * 60);
  EXPECT_EQ(label(pack), "Not at rest: 2 h 5 min since last rest");

  pack.status.current_dA = 9;  // Charging stopped, under 1 A
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "At rest: < 1 min");
  run_seconds(timer, pack, now, 12 * 60);
  EXPECT_EQ(label(pack), "At rest: 12 min");
  run_seconds(timer, pack, now, 53 * 60);
  EXPECT_EQ(label(pack), "At rest: 1 h 5 min");
}

TEST(RestTimer, ActiveThenRestThenActive) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, 100, now);
  run_seconds(timer, pack, now, 600);
  EXPECT_EQ(label(pack), "Not at rest (since boot)");
  pack.status.current_dA = 0;
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "At rest: < 1 min");
  pack.status.current_dA = 10;  // 1.0 A is inside the hysteresis band, so the pack stays at rest
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "At rest: < 1 min");
  pack.status.current_dA = 20;  // 2.0 A leaves rest
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "Not at rest: < 1 min since last rest");
}

TEST(RestTimer, OneAmpBoundary) {
  for (int16_t current : {(int16_t)-9, (int16_t)0, (int16_t)9}) {
    EXPECT_TRUE(rest_timer_current_is_rest(current)) << current;
  }
  for (int16_t current : {(int16_t)-10, (int16_t)10, (int16_t)INT16_MIN, (int16_t)INT16_MAX}) {
    EXPECT_FALSE(rest_timer_current_is_rest(current)) << current;
  }

  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, -9, now);
  EXPECT_EQ(label(pack), "At rest: < 1 min (since boot)");
  pack.status.current_dA = 9;
  run_seconds(timer, pack, now, 60);
  EXPECT_EQ(label(pack), "At rest: 1 min (since boot)");
  pack.status.current_dA = INT16_MIN;
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "Not at rest: < 1 min since last rest");
  pack.status.current_dA = -10;
  run_seconds(timer, pack, now, 60);
  EXPECT_EQ(label(pack), "Not at rest: 1 min since last rest");
}

TEST(RestTimer, HysteresisBand) {
  // First reading, or not resting: rest only strictly under 1.0 A.
  for (int16_t current : {(int16_t)-9, (int16_t)0, (int16_t)9}) {
    EXPECT_TRUE(rest_timer_current_is_rest(current)) << current;
    EXPECT_TRUE(rest_timer_current_is_rest(current, false)) << current;
  }
  for (int16_t current : {(int16_t)-19, (int16_t)-10, (int16_t)10, (int16_t)19, (int16_t)-20, (int16_t)20,
                          (int16_t)INT16_MIN, (int16_t)INT16_MAX}) {
    EXPECT_FALSE(rest_timer_current_is_rest(current, false)) << current;
  }
  for (int16_t current : {(int16_t)-10, (int16_t)10, (int16_t)INT16_MIN, (int16_t)INT16_MAX}) {
    RestTimer timer;
    DATALAYER_BATTERY_TYPE pack = unseen_pack();
    start(timer, pack, current, 1000);
    EXPECT_EQ(label(pack), "Not at rest (since boot)") << current;
  }

  // Already resting: stays at rest until 2.0 A or more.
  for (int16_t current : {(int16_t)-19, (int16_t)-10, (int16_t)0, (int16_t)10, (int16_t)19}) {
    EXPECT_TRUE(rest_timer_current_is_rest(current, true)) << current;
  }
  for (int16_t current : {(int16_t)-20, (int16_t)20, (int16_t)INT16_MIN, (int16_t)INT16_MAX}) {
    EXPECT_FALSE(rest_timer_current_is_rest(current, true)) << current;
  }
  for (int16_t current : {(int16_t)-19, (int16_t)-10, (int16_t)10, (int16_t)19}) {
    RestTimer timer;
    DATALAYER_BATTERY_TYPE pack = unseen_pack();
    uint32_t now = 1000;
    start(timer, pack, 0, now);
    run_seconds(timer, pack, now, 5 * 60);
    pack.status.current_dA = current;
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(label(pack), "At rest: 5 min (since boot)") << current;
  }
  for (int16_t current : {(int16_t)-20, (int16_t)20, (int16_t)INT16_MIN, (int16_t)INT16_MAX}) {
    RestTimer timer;
    DATALAYER_BATTERY_TYPE pack = unseen_pack();
    uint32_t now = 1000;
    start(timer, pack, 0, now);
    run_seconds(timer, pack, now, 5 * 60);
    pack.status.current_dA = current;
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(label(pack), "Not at rest: < 1 min since last rest") << current;
  }

  // Back to rest from active: 1.0 A stays active, under 1.0 A enters rest.
  for (int16_t current : {(int16_t)-10, (int16_t)10}) {
    RestTimer timer;
    DATALAYER_BATTERY_TYPE pack = unseen_pack();
    uint32_t now = 1000;
    start(timer, pack, 50, now);
    run_seconds(timer, pack, now, 5 * 60);
    pack.status.current_dA = current;
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(label(pack), "Not at rest (since boot)") << current;
  }
  for (int16_t current : {(int16_t)-9, (int16_t)9}) {
    RestTimer timer;
    DATALAYER_BATTERY_TYPE pack = unseen_pack();
    uint32_t now = 1000;
    start(timer, pack, 50, now);
    run_seconds(timer, pack, now, 5 * 60);
    pack.status.current_dA = current;
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(label(pack), "At rest: < 1 min") << current;
  }
}

TEST(RestTimer, OneSecondOneAmpBlipKeepsTheRestTimer) {
  // A single 1 s reading of -1.0 A during a long rest does not reset the timer.
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  start(timer, pack, 0, now);
  run_seconds(timer, pack, now, 2 * 3600);
  EXPECT_EQ(label(pack), "At rest: 2 h 0 min (since boot)");
  pack.status.current_dA = -10;
  run_seconds(timer, pack, now, 1);
  EXPECT_EQ(label(pack), "At rest: 2 h 0 min (since boot)");
  pack.status.current_dA = 0;
  run_seconds(timer, pack, now, 600);
  EXPECT_EQ(label(pack), "At rest: 2 h 10 min (since boot)");
}

TEST(RestTimer, SurvivesMillisWrap) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = UINT32_MAX - 30 * SECOND;  // 30 s before the wrap
  start(timer, pack, 0, now);
  run_seconds(timer, pack, now, 65 * 60);  // Crosses UINT32_MAX
  EXPECT_LT(now, 65u * 60u * SECOND);
  EXPECT_EQ(label(pack), "At rest: 1 h 5 min (since boot)");

  // Ticks that come late, with sub-second remainders, add up without losing time.
  pack.status.current_dA = 40;
  now += 1500;
  rest_timer_update(timer, pack, now);
  EXPECT_EQ(label(pack), "Not at rest: < 1 min since last rest");
  for (int i = 0; i < 60; i++) {
    now += 14500;  // 14.5 s apart
    rest_timer_update(timer, pack, now);
  }
  EXPECT_EQ(label(pack), "Not at rest: 14 min since last rest");  // 1.5 + 870 = 871.5 s
}

TEST(RestTimer, KeepsCountingPastFortyNineDays) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 0;
  start(timer, pack, 0, now);
  // Hourly steps for 60 days: each step's millis difference is right, the seconds add up past 2^32 ms.
  for (int hour = 0; hour < 60 * 24; hour++) {
    now += 3600u * SECOND;
    rest_timer_update(timer, pack, now);
  }
  EXPECT_EQ(label(pack), "At rest: 1440 h 0 min (since boot)");
}

TEST(RestTimer, TagChangesOnlyWithStateOrDisplayedMinute) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  uint32_t now = 1000;
  const uint32_t waiting_tag = cellmonitor_data_tag(pack);
  start(timer, pack, 0, now);
  const uint32_t first_tag = cellmonitor_data_tag(pack);
  EXPECT_NE(first_tag, waiting_tag);
  for (int s = 0; s < 59; s++) {
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(cellmonitor_data_tag(pack), first_tag) << s;
  }
  run_seconds(timer, pack, now, 1);
  const uint32_t one_minute_tag = cellmonitor_data_tag(pack);
  EXPECT_NE(one_minute_tag, first_tag);
  for (int s = 0; s < 59; s++) {
    run_seconds(timer, pack, now, 1);
    EXPECT_EQ(cellmonitor_data_tag(pack), one_minute_tag) << s;
  }
  // Leaving rest changes the state, so the tag changes too.
  pack.status.current_dA = 30;
  run_seconds(timer, pack, now, 1);
  EXPECT_NE(cellmonitor_data_tag(pack), one_minute_tag);
}

TEST(RestTimer, PacksAreIndependent) {
  RestTimer timers[3];
  DATALAYER_BATTERY_TYPE packs[3] = {unseen_pack(), unseen_pack(), unseen_pack()};
  uint32_t now = 1000;
  start(timers[0], packs[0], 0, now);
  start(timers[1], packs[1], 80, now);
  // Pack 3 is never seen.
  for (int s = 0; s < 12 * 60; s++) {
    now += SECOND;
    for (int i = 0; i < 3; i++) {
      rest_timer_update(timers[i], packs[i], now);
    }
    if (s == 5 * 60) {
      packs[1].status.current_dA = 0;  // Pack 2 stops charging
    }
  }
  EXPECT_EQ(label(packs[0]), "At rest: 12 min (since boot)");
  EXPECT_EQ(label(packs[1]), "At rest: 6 min");
  EXPECT_EQ(label(packs[2]), "Waiting for current");
}

TEST(RestTimer, JsonCarriesTheLabel) {
  RestTimer timer;
  DATALAYER_BATTERY_TYPE pack = unseen_pack();
  std::string json;
  cellmonitor_append_json(json, pack);
  EXPECT_NE(json.find(",\"rt\":\"Waiting for current\""), std::string::npos) << json;

  uint32_t now = 1000;
  start(timer, pack, 0, now);
  run_seconds(timer, pack, now, 65 * 60);
  json.clear();
  cellmonitor_append_json(json, pack);
  EXPECT_NE(json.find(",\"rt\":\"At rest: 1 h 5 min (since boot)\""), std::string::npos) << json;
  EXPECT_NE(json.find(",\"v\":" + std::to_string(cellmonitor_data_tag(pack)) + "}"), std::string::npos) << json;
}

TEST(RestTimer, ResetsWhenBmsDataBecomesStale) {
  RestTimer timers[3];
  DATALAYER_BATTERY_TYPE packs[3] = {unseen_pack(), unseen_pack(), unseen_pack()};
  uint32_t now = 1000;
  const uint32_t waiting_tag = cellmonitor_data_tag(packs[0]);
  start(timers[0], packs[0], 30, now);
  start(timers[1], packs[1], 0, now);
  start(timers[2], packs[2], 30, now);
  packs[0].status.current_dA = 0;

  // Existing timeout: a countdown that has not reached zero still counts as alive.
  for (int counter = CAN_STILL_ALIVE - 1; counter >= 1; counter--) {
    now += SECOND;
    for (int i = 0; i < 3; i++) {
      packs[i].status.CAN_battery_still_alive = (uint8_t)counter;
      rest_timer_update(timers[i], packs[i], now);
    }
  }
  EXPECT_EQ(label(packs[0]), "At rest: < 1 min");
  EXPECT_EQ(label(packs[1]), "At rest: < 1 min (since boot)");
  run_seconds(timers[1], packs[1], now, 1);
  EXPECT_EQ(label(packs[1]), "At rest: 1 min (since boot)");

  packs[0].status.CAN_battery_still_alive = 0;
  packs[2].status.CAN_battery_still_alive = 0;
  bms_seen(packs[1]);
  for (int s = 0; s < 10 * 60; s++) {
    now += SECOND;
    for (int i = 0; i < 3; i++) {
      rest_timer_update(timers[i], packs[i], now);
    }
    ASSERT_EQ(packs[0].status.rest_timer_view, 0u);
    ASSERT_EQ(packs[2].status.rest_timer_view, 0u);
  }
  EXPECT_EQ(label(packs[0]), "Waiting for current");
  EXPECT_EQ(cellmonitor_data_tag(packs[0]), waiting_tag);
  EXPECT_EQ(label(packs[1]), "At rest: 11 min (since boot)");

  // After the gap, the first reading uses the entry threshold, not the previous hysteresis.
  bms_seen(packs[0]);
  packs[0].status.current_dA = 15;
  now += SECOND;
  rest_timer_update(timers[0], packs[0], now);
  EXPECT_EQ(label(packs[0]), "Not at rest (since boot)");
  bms_seen(packs[2]);
  packs[2].status.current_dA = 0;
  rest_timer_update(timers[2], packs[2], now);
  EXPECT_EQ(label(packs[2]), "At rest: < 1 min (since boot)");
  run_seconds(timers[2], packs[2], now, 60);
  EXPECT_EQ(label(packs[2]), "At rest: 1 min (since boot)");
}

TEST(RestTimer, UsesShuntCurrentForSinglePackAndPackCurrentOtherwise) {
#ifndef SMALL_FLASH_DEVICE
  const auto saved_battery = datalayer.battery;
  const auto saved_battery2 = datalayer.battery2;
  const auto saved_battery3 = datalayer.battery3;
  const auto saved_shunt = datalayer.shunt;
  const auto saved_count = datalayer.system.info.configured_batteries;
  datalayer.system.info.configured_batteries = 1;
  datalayer.shunt.replaces_battery_current = true;
  datalayer.shunt.available = true;
  datalayer.shunt.measured_amperage_mA = 300;

  RestTimer timer;
  uint32_t now = 1000;
  start(timer, datalayer.battery, -50, now);  // Shunt says resting, BMS does not
  EXPECT_EQ(label(datalayer.battery), "At rest: < 1 min (since boot)");

  datalayer.shunt.measured_amperage_mA = 1500;
  run_seconds(timer, datalayer.battery, now, 60);
  EXPECT_EQ(label(datalayer.battery), "At rest: 1 min (since boot)");

  datalayer.battery.status.current_dA = 0;
  datalayer.shunt.measured_amperage_mA = -2000;
  run_seconds(timer, datalayer.battery, now, 1);
  EXPECT_EQ(label(datalayer.battery), "Not at rest: < 1 min since last rest");

  // Unavailable shunt: fall back to the battery's own current.
  datalayer.shunt.available = false;
  run_seconds(timer, datalayer.battery, now, 1);
  EXPECT_EQ(label(datalayer.battery), "At rest: < 1 min");

  datalayer.shunt.available = true;
  datalayer.shunt.replaces_battery_current = false;
  run_seconds(timer, datalayer.battery, now, 60);
  EXPECT_EQ(label(datalayer.battery), "At rest: 1 min");

  // With several packs the shunt measures their sum, so each pack uses its own current.
  datalayer.shunt.replaces_battery_current = true;
  datalayer.system.info.configured_batteries = 3;
  RestTimer timers[3];
  start(timers[0], datalayer.battery, 0, now);
  start(timers[1], datalayer.battery2, 0, now);
  start(timers[2], datalayer.battery3, 40, now);
  datalayer.shunt.measured_amperage_mA = 4000;
  now += 60 * SECOND;
  rest_timer_update(timers[0], datalayer.battery, now);
  rest_timer_update(timers[1], datalayer.battery2, now);
  rest_timer_update(timers[2], datalayer.battery3, now);
  EXPECT_EQ(label(datalayer.battery), "At rest: 1 min (since boot)");
  EXPECT_EQ(label(datalayer.battery2), "At rest: 1 min (since boot)");
  EXPECT_EQ(label(datalayer.battery3), "Not at rest (since boot)");

  datalayer.shunt.measured_amperage_mA = 0;
  now += SECOND;
  rest_timer_update(timers[2], datalayer.battery3, now);
  EXPECT_EQ(label(datalayer.battery3), "Not at rest (since boot)");
  datalayer.battery3.status.current_dA = 0;
  now += SECOND;
  rest_timer_update(timers[2], datalayer.battery3, now);
  EXPECT_EQ(label(datalayer.battery3), "At rest: < 1 min");

  datalayer.battery = saved_battery;
  datalayer.battery2 = saved_battery2;
  datalayer.battery3 = saved_battery3;
  datalayer.shunt = saved_shunt;
  datalayer.system.info.configured_batteries = saved_count;
#endif
}
