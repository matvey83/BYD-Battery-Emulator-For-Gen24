#ifndef REST_TIMER_H
#define REST_TIMER_H

#include <stdint.h>
#include <stdio.h>
#include "battery_aggregate.h"
#include "datalayer.h"

/* How long each pack has been at rest or not, for the label on the cell monitor page.

   A pack enters rest when its current drops under 1 A either way (|current_dA| < 10) and leaves
   rest only at 2 A or more (|current_dA| >= 20). Hysteresis is needed even when no charge or
   discharge is commanded because an idle pack with contactors closed still sees occasional brief
   1 s dips up to about -1.0 A (for example from inverter/HV-bus standby transients, PCS/LV load
   changes, or current-sense noise; the exact source is not confirmed), which would otherwise reset
   the timer. This holds whatever put the pack there: 0x221 mode changes play no part. Each
   pack (datalayer.battery, .battery2, .battery3) keeps its own timer, updated once a second from
   the shared 1 s loop right after the drivers' update_values(). pack_current_dA() selects the same
   current used elsewhere: the shunt for a single pack 1 while it replaces the battery current,
   otherwise each pack's own current.

   Nothing counts until the BMS has been seen: CAN_battery_still_alive starts at CAN_STILL_ALIVE - 1
   and only reaches CAN_STILL_ALIVE once a driver refreshes it, the same test the safety code uses to
   latch battery_detected. Before that, current_dA is still its default 0, which would look like rest.
   If the BMS later goes quiet (CAN_battery_still_alive reaches 0), the timer resets and shows
   "Waiting for current", so stale cell data cannot look settled. When the BMS returns, a new timer
   starts from its first reading; the unobserved time is not counted. */

enum RestTimerState : uint8_t {
  REST_TIMER_WAITING = 0,            // "Waiting for current"
  REST_TIMER_REST_AFTER_ACTIVE = 1,  // "At rest: X h Y min"
  REST_TIMER_REST_SINCE_BOOT = 2,    // "At rest: X h Y min (since boot)"
  REST_TIMER_ACTIVE_AFTER_REST = 3,  // "Not at rest: X h Y min since last rest"
  REST_TIMER_ACTIVE_SINCE_BOOT = 4,  // "Not at rest (since boot)"
};

// Internal per-pack state, written only by the battery tick.
struct RestTimer {
  uint32_t last_ms = 0;    // millis() at the last update
  uint32_t elapsed_s = 0;  // whole seconds in the current state
  uint16_t remainder_ms = 0;
  bool seen = false;  // the BMS has been seen at least once
  bool at_rest = false;
  bool was_active = false;  // left rest at least once since the first reading
  bool was_resting = false;
};

inline RestTimer rest_timers[3];

// Enter rest under 1 A, leave rest at 2 A or more (avoids resets from brief idle dips near +/-1 A).
constexpr int16_t REST_TIMER_ENTER_LIMIT_DA = 10;  // |current_dA| < 10: strictly under 1.0 A
constexpr int16_t REST_TIMER_EXIT_LIMIT_DA = 20;   // |current_dA| >= 20: 2.0 A or more

// A resting pack stays at rest until |current_dA| reaches 20; otherwise |current_dA| must be under 10.
// Compared as is, so INT16_MIN counts as not at rest.
inline bool rest_timer_current_is_rest(int16_t current_dA, bool currently_at_rest = false) {
  const int16_t limit_dA = currently_at_rest ? REST_TIMER_EXIT_LIMIT_DA : REST_TIMER_ENTER_LIMIT_DA;
  return current_dA > -limit_dA && current_dA < limit_dA;
}

/* The label's state and whole minutes, packed into one word: state in the low 3 bits, minutes
   above. The web task reads this word once, so it always gets a matching pair. A 32-bit aligned
   word is read and written in one go on the ESP32. The minutes are 0 for states whose label shows
   no duration, so the page's data tag does not change while such a label stays the same. */
inline uint32_t rest_timer_pack_view(RestTimerState state, uint32_t minutes) {
  if (state == REST_TIMER_WAITING || state == REST_TIMER_ACTIVE_SINCE_BOOT) {
    minutes = 0;
  }
  return (minutes << 3) | (uint32_t)state;
}

inline RestTimerState rest_timer_view_state(uint32_t view) {
  return (RestTimerState)(view & 7u);
}

inline uint32_t rest_timer_view_minutes(uint32_t view) {
  return view >> 3;
}

inline RestTimerState rest_timer_state(const RestTimer& timer) {
  if (!timer.seen) {
    return REST_TIMER_WAITING;
  }
  if (timer.at_rest) {
    return timer.was_active ? REST_TIMER_REST_AFTER_ACTIVE : REST_TIMER_REST_SINCE_BOOT;
  }
  return timer.was_resting ? REST_TIMER_ACTIVE_AFTER_REST : REST_TIMER_ACTIVE_SINCE_BOOT;
}

// Advances one pack's timer. now_ms is millis(); the unsigned difference stays right across its wrap.
inline void rest_timer_update(RestTimer& timer, DATALAYER_BATTERY_TYPE& pack, uint32_t now_ms) {
  if (timer.seen && pack.status.CAN_battery_still_alive == 0) {
    timer = RestTimer{};
    pack.status.rest_timer_view = rest_timer_pack_view(REST_TIMER_WAITING, 0);
    return;
  }
  if (!timer.seen) {
    if (pack.status.CAN_battery_still_alive < CAN_STILL_ALIVE) {
      pack.status.rest_timer_view = rest_timer_pack_view(REST_TIMER_WAITING, 0);
      return;
    }
    timer.seen = true;
    timer.at_rest = rest_timer_current_is_rest(pack_current_dA(pack.status));
    timer.was_active = !timer.at_rest;
    timer.was_resting = timer.at_rest;
    timer.elapsed_s = 0;
    timer.remainder_ms = 0;
  } else {
    const uint32_t delta_ms = now_ms - timer.last_ms;
    const uint64_t total_ms = (uint64_t)timer.remainder_ms + delta_ms;  // A gap near 49.7 days plus the remainder
    timer.elapsed_s += (uint32_t)(total_ms / 1000u);
    timer.remainder_ms = (uint16_t)(total_ms % 1000u);
    const bool at_rest = rest_timer_current_is_rest(pack_current_dA(pack.status), timer.at_rest);
    if (at_rest != timer.at_rest) {
      timer.at_rest = at_rest;
      timer.was_active = timer.was_active || !at_rest;
      timer.was_resting = timer.was_resting || at_rest;
      timer.elapsed_s = 0;
      timer.remainder_ms = 0;
    }
  }
  timer.last_ms = now_ms;
  pack.status.rest_timer_view = rest_timer_pack_view(rest_timer_state(timer), timer.elapsed_s / 60u);
}

// "X h Y min", "Y min" under an hour, "< 1 min" under a minute. Out is anything with += (const char*).
template <typename Out>
void rest_timer_append_duration(Out& out, uint32_t minutes) {
  if (minutes == 0) {
    out += "< 1 min";
    return;
  }
  char number[16];
  if (minutes >= 60) {
    snprintf(number, sizeof(number), "%lu h ", (unsigned long)(minutes / 60));
    out += number;
  }
  snprintf(number, sizeof(number), "%lu min", (unsigned long)(minutes % 60));
  out += number;
}

// The label text for a packed view. Out is anything with += (const char*).
template <typename Out>
void rest_timer_append_label(Out& out, uint32_t view) {
  const uint32_t minutes = rest_timer_view_minutes(view);
  switch (rest_timer_view_state(view)) {
    case REST_TIMER_REST_AFTER_ACTIVE:
      out += "At rest: ";
      rest_timer_append_duration(out, minutes);
      break;
    case REST_TIMER_REST_SINCE_BOOT:
      out += "At rest: ";
      rest_timer_append_duration(out, minutes);
      out += " (since boot)";
      break;
    case REST_TIMER_ACTIVE_AFTER_REST:
      out += "Not at rest: ";
      rest_timer_append_duration(out, minutes);
      out += " since last rest";
      break;
    case REST_TIMER_ACTIVE_SINCE_BOOT:
      out += "Not at rest (since boot)";
      break;
    default:
      out += "Waiting for current";
      break;
  }
}

#endif
