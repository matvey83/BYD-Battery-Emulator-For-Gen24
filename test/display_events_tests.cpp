#include <gtest/gtest.h>

#include <cstring>

#include "../Software/src/devboard/display/display_events.h"

/* The OLED event list shows only events that still need attention, plus the reset cause.
   Cleared events stay on the web Events page. */

static EVENTS_STRUCT_TYPE make_entry(EVENTS_STATE_TYPE state, EVENTS_LEVEL_TYPE level = EVENT_LEVEL_WARNING) {
  EVENTS_STRUCT_TYPE entry = {};
  entry.occurences = 1;
  entry.level = level;
  entry.state = state;
  return entry;
}

TEST(DisplayEventsTests, ShowsActiveAndLatchedEvents) {
  EXPECT_TRUE(oled_shows_event(EVENT_CAN_INVERTER_MISSING, make_entry(EVENT_STATE_ACTIVE)));
  EXPECT_TRUE(oled_shows_event(EVENT_CAN_INVERTER_MISSING, make_entry(EVENT_STATE_ACTIVE_LATCHED)));
}

TEST(DisplayEventsTests, HidesClearedAndPendingEvents) {
  EXPECT_FALSE(oled_shows_event(EVENT_CAN_INVERTER_MISSING, make_entry(EVENT_STATE_INACTIVE)));
  EXPECT_FALSE(oled_shows_event(EVENT_CAN_INVERTER_MISSING, make_entry(EVENT_STATE_PENDING)));
}

TEST(DisplayEventsTests, HidesInfoLevelAndNeverSetEvents) {
  EXPECT_FALSE(oled_shows_event(EVENT_CAN_INVERTER_DETECTED, make_entry(EVENT_STATE_ACTIVE, EVENT_LEVEL_INFO)));

  EVENTS_STRUCT_TYPE never_set = make_entry(EVENT_STATE_ACTIVE);
  never_set.occurences = 0;
  EXPECT_FALSE(oled_shows_event(EVENT_CAN_INVERTER_MISSING, never_set));
}

TEST(DisplayEventsTests, AlwaysShowsResetCause) {
  EXPECT_TRUE(oled_shows_event(EVENT_RESET_PANIC, make_entry(EVENT_STATE_ACTIVE)));
  EXPECT_TRUE(oled_shows_event(EVENT_RESET_PANIC, make_entry(EVENT_STATE_INACTIVE)));
  // A power-on reset is info level, so it stays hidden as before
  EXPECT_FALSE(oled_shows_event(EVENT_RESET_POWERON, make_entry(EVENT_STATE_ACTIVE, EVENT_LEVEL_INFO)));
}

TEST(DisplayEventsTests, ResetCauseRangeHoldsOnlyResetEvents) {
  for (int i = 0; i < EVENT_NOF_EVENTS; i++) {
    const EVENTS_ENUM_TYPE event = static_cast<EVENTS_ENUM_TYPE>(i);
    EXPECT_EQ(is_reset_cause_event(event), strncmp(get_event_enum_string(event), "RESET_", 6) == 0)
        << get_event_enum_string(event);
  }
}
