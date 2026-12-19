#ifndef _COMM_CONTACTORCONTROL_H_
#define _COMM_CONTACTORCONTROL_H_

#include <algorithm>
#include <cstdint>
#include "../../datalayer/datalayer.h"
#include "../../devboard/utils/events.h"

#include <soc/gpio_num.h>

// Settings that can be changed at run-time
extern bool contactor_control_enabled;
extern bool contactor_control_inverted_logic;
extern bool contactor_control_enabled_double_battery;
extern bool contactor_control_enabled_triple_battery;
extern bool pwm_contactor_control;
extern bool periodic_bms_reset;
// Interval between periodic BMS resets, in hours. Only 24 and 48 are offered in the UI.
extern uint16_t periodic_bms_reset_interval_h;
// Guards for the periodic reset. Low SOC defers the reset until SOC recovers, balancing
// costs it a single period. Neither ever applies to a remote (MQTT) triggered reset.
extern bool periodic_bms_reset_defer_low_soc;
extern bool periodic_bms_reset_skip_balancing;
extern bool remote_bms_reset;
// Heartbeat for a fail-safe contactor supply relay, see handle_safety_heartbeat(). Off by default.
extern bool safety_heartbeat_enabled;
extern uint16_t precharge_time_ms;
// The precharge time as saved and loaded: 1..60000 ms. Above 65535 it wrapped in the 16-bit time, and a
// negative entry was saved as 4294967295 (loaded as 65535 ms).
inline uint16_t clamp_precharge_time_ms(int64_t ms) {
  return (uint16_t)std::clamp<int64_t>(ms, 1, 60000);
}
extern uint16_t pwm_frequency;
extern uint16_t pwm_hold_duty;
// millis() when the BMS power was last switched on: at boot by init_contactors(), then after each
// BMS reset. Stays 0 without BMS power control, the LBC then being powered from before boot.
extern uint32_t bms_power_on_ms;

/* Holds a pack's contactors open while the no-inverter protection asks for it (safety.cpp), through
   the permissions every contactor path already obeys. Called on every contactor tick and by the
   safety check itself. */
void apply_no_inverter_protection();

/**
 * @brief Handle BMS power output
 *
 * @param[in] void
 *
 * @return void
 */
void handle_BMSpower();

/**
 * @brief Start BMS reset sequence
 *
 * @param[in] void
 *
 * @return void
 */
void start_bms_reset();

/**
 * @brief Contactor initialization
 *
 * @param[in] cold_start true after a power-on reset, when the BMS power waits until shortly after boot
 *
 * @return true if contactor init was successful, false otherwise.
 */
bool init_contactors(bool cold_start = false);

/**
 * @brief Handle contactors
 *
 * @param[in] void
 *
 * @return void
 */
void handle_contactors();

/**
 * @brief Handle contactors of battery 2
 *
 * @param[in] void
 *
 * @return void
 */
void handle_contactors_battery2();

/**
 * @brief Handle contactors of battery 3
 *
 * @param[in] void
 *
 * @return void
 */
void handle_contactors_battery3();

/**
 * @brief Why the safety relay heartbeat is running or not
 */
enum class HeartbeatState : uint8_t {
  HEARTBEAT_DISABLED,               // Setting off, or the board has no heartbeat pin
  HEARTBEAT_RUNNING,                // Pin toggles, an external charge pump keeps the relay energized
  HEARTBEAT_BOOTING,                // Boot has not finished
  HEARTBEAT_FAULT,                  // An error level event is active
  HEARTBEAT_CONTACTORS_NOT_ALLOWED  // Inverter disallows closing, equipment stop active, or contactors latched open
};

// Pure decision behind the heartbeat: the pin only toggles while this returns RUNNING
HeartbeatState heartbeat_state(bool enabled, bool booted, bool fault, bool contactors_allowed);

/**
 * @brief Claim and drive low the heartbeat pin. Does nothing if disabled or the board has no pin.
 */
void init_safety_heartbeat();

/**
 * @brief Toggle the heartbeat pin once while healthy, otherwise hold it low. Call every 10 ms.
 */
void handle_safety_heartbeat();

// Current heartbeat state, for the web page
HeartbeatState safety_heartbeat_state();

// True when init_contactors() drives BMS_POWER (i.e. the pin is actively controlled).
bool bms_power_is_active();

// The CAN add-on is taking `pin`. If the periodic or remote BMS reset holds it as the BMS power (the
// T-CAN485's default BMS power pin 18 is the add-on's chip select), the add-on gets it and the reset is
// turned off with a warning, as without the add-on whatever is on it is never heard.
void yield_bms_power_pin_to_can(gpio_num_t pin);

// Latch/unlatch reset-hold pins (see Esp32Hal::reset_hold_pins()).
// hold: only pins currently driven by the firmware are latched.
// release: every candidate pin is released unconditionally (clears any stale hold).
void hold_pins_across_reset();
void release_pins_across_reset();

#endif
