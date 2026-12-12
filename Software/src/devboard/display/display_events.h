#ifndef DISPLAY_EVENTS_H
#define DISPLAY_EVENTS_H

#include "../utils/events.h"

// The reset-cause events are one contiguous block of the enum (BYD-MODBUS.cpp relies on this too)
inline bool is_reset_cause_event(EVENTS_ENUM_TYPE event) {
  return event >= EVENT_RESET_UNKNOWN && event <= EVENT_RESET_CPU_LOCKUP;
}

// The OLED lists only what needs attention now: events that are still active (or latched),
// plus the reason for the last reboot. The web Events page keeps the full history.
inline bool oled_shows_event(EVENTS_ENUM_TYPE event, const EVENTS_STRUCT_TYPE& entry) {
  if (entry.occurences == 0 || entry.level <= EVENT_LEVEL_INFO) {
    return false;
  }
  return entry.state == EVENT_STATE_ACTIVE || entry.state == EVENT_STATE_ACTIVE_LATCHED || is_reset_cause_event(event);
}

#endif
