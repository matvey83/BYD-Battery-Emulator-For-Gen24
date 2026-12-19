#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "../Software/src/devboard/utils/events.h"

namespace {

EVENTS_STRUCT_TYPE make_event(EVENTS_STATE_TYPE state, uint64_t timestamp) {
  EVENTS_STRUCT_TYPE e{};
  e.state = state;
  e.timestamp = timestamp;
  e.occurences = 1;
  e.data = 7;
  return e;
}

EventData entry(EVENTS_ENUM_TYPE handle, const EVENTS_STRUCT_TYPE* e) {
  return {handle, e};
}

// Version of a single occurred event, as the web Events page computes it.
uint32_t version_of(const EVENTS_STRUCT_TYPE& e) {
  return mix_event_into_version(2166136261u, 3, &e);
}

}  // namespace

TEST(EventsWeb, IsEventActive) {
  const EVENTS_STRUCT_TYPE active = make_event(EVENT_STATE_ACTIVE, 100);
  const EVENTS_STRUCT_TYPE latched = make_event(EVENT_STATE_ACTIVE_LATCHED, 100);
  const EVENTS_STRUCT_TYPE inactive = make_event(EVENT_STATE_INACTIVE, 100);
  const EVENTS_STRUCT_TYPE pending = make_event(EVENT_STATE_PENDING, 100);
  EXPECT_TRUE(is_event_active(&active));
  EXPECT_TRUE(is_event_active(&latched));
  EXPECT_FALSE(is_event_active(&inactive));
  EXPECT_FALSE(is_event_active(&pending));
  EXPECT_FALSE(is_event_active(nullptr));
}

TEST(EventsWeb, ActiveEventsSortBeforePastOnesNewestFirstWithinEachGroup) {
  const EVENTS_STRUCT_TYPE past_new = make_event(EVENT_STATE_INACTIVE, 500);
  const EVENTS_STRUCT_TYPE active_old = make_event(EVENT_STATE_ACTIVE, 100);
  const EVENTS_STRUCT_TYPE past_old = make_event(EVENT_STATE_PENDING, 50);
  const EVENTS_STRUCT_TYPE latched_new = make_event(EVENT_STATE_ACTIVE_LATCHED, 300);
  const EVENTS_STRUCT_TYPE active_mid = make_event(EVENT_STATE_ACTIVE, 200);

  std::vector<EventData> events = {
      entry(EVENT_CANMCP2515_INIT_FAILURE, &past_new), entry(EVENT_CANMCP2515_INIT_FAILURE, &active_old),
      entry(EVENT_CANMCP2515_INIT_FAILURE, &past_old), entry(EVENT_CANMCP2515_INIT_FAILURE, &latched_new),
      entry(EVENT_CANMCP2515_INIT_FAILURE, &active_mid)};
  std::sort(events.begin(), events.end(), compareEventsActiveFirst);

  const EVENTS_STRUCT_TYPE* expected[] = {&latched_new, &active_mid, &active_old, &past_new, &past_old};
  ASSERT_EQ(events.size(), 5u);
  for (size_t i = 0; i < events.size(); i++) {
    EXPECT_EQ(events[i].event_pointer, expected[i]) << "position " << i;
  }
}

TEST(EventsWeb, VersionChangesWhenStateChanges) {
  EVENTS_STRUCT_TYPE e = make_event(EVENT_STATE_ACTIVE, 1000);
  const uint32_t active = version_of(e);
  EXPECT_EQ(version_of(e), active);

  e.state = EVENT_STATE_INACTIVE;
  const uint32_t inactive = version_of(e);
  EXPECT_NE(inactive, active);

  e.state = EVENT_STATE_ACTIVE_LATCHED;
  const uint32_t latched = version_of(e);
  EXPECT_NE(latched, active);
  EXPECT_NE(latched, inactive);

  e.state = EVENT_STATE_ACTIVE;
  EXPECT_EQ(version_of(e), active);
}
