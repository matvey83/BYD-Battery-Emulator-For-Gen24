# Plan: open PRs and planned work (matvey83)

Last updated: Dec 11, 2026. Most planned items are scheduled for **after Monday Dec 14, 2026, 7 PM ET**.

## Rules for anyone working on this

- Work by matvey83 only. Commit author: `Matvey Adzhigirey <1546013+matvey83@users.noreply.github.com>` (never a work email).
- Upstream PRs (dalathegreat/Battery-Emulator) are filed as **drafts**. Never merge PRs; the owner merges.
- Never force-push `main`. Force-push PR branches only with the owner's OK, after tagging a backup, using `--force-with-lease`.
- Propose a numbered plan for each item and get the owner's approval before coding. Control-path changes need explicit approval.
- No flashing hardware and no HV work without authorization.
- Before pushing: clang-format, unit tests, and `pio run -e lilygo_2CAN_330` (never two pio builds at once). One code review per PR stack.
- PR descriptions are brief, with the rationale first. Keep the diff small, but correctness comes first.
- After a PR is posted, merge it into the fork's `all_my_open_prs` testing branch.

## Open PRs

Testing branch with all of them merged: [`all_my_open_prs`](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/tree/all_my_open_prs).

### Fork (matvey83/BYD-Battery-Emulator-For-Gen24)

| PR | Title | Base |
|---|---|---|
| [#23](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/23) | Read 110-brick 2021+ S/X packs and group them as 5x22 | #22 |
| [#22](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/22) | Show the Tesla module grouping on the cell monitor page | #21 |
| [#21](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/21) | Tesla module grouping data | main |
| [#20](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/20) | Web view: show SOC with the decimals each battery really has | main |
| [#18](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/18) | OLED cell bars: show Tesla module gaps (builds on upstream #3245) | #21 |
| [#15](https://github.com/matvey83/BYD-Battery-Emulator-For-Gen24/pull/15) | Log OLED startup stages for intermittent blank panels | main |

Open item: one code review pass for the #21-#23 stack (awaiting the owner's go-ahead).

### Upstream (dalathegreat/Battery-Emulator)

| PR | Title |
|---|---|
| [#3358](https://github.com/dalathegreat/Battery-Emulator/pull/3358) | Fix intermittent OLED blank and startup flash |
| [#3351](https://github.com/dalathegreat/Battery-Emulator/pull/3351) | Fix Tesla pack capacity scaling by using current capacity instead of capacity when new |
| [#3297](https://github.com/dalathegreat/Battery-Emulator/pull/3297) | Tesla: drive alerts from one packed bit table |
| [#3296](https://github.com/dalathegreat/Battery-Emulator/pull/3296) | Tesla 3/Y: report pack voltage while the contactors are open |
| [#3247](https://github.com/dalathegreat/Battery-Emulator/pull/3247) | Build /firmware-info JSON with snprintf (saves 1.3 KB flash) |
| [#3246](https://github.com/dalathegreat/Battery-Emulator/pull/3246) | Gzip the settings page JS (saves 9.9 KB flash) |
| [#3245](https://github.com/dalathegreat/Battery-Emulator/pull/3245) | OLED: add Health and Cell bars pages |

## Planned work

Box paths below are on the shared box (`/workspace/...`).

### 1. Suppress Tesla undervoltage event during precharge (upstream draft PR)

- Bug: on Tesla 3/Y, `EVENT_BATTERY_UNDERVOLTAGE` fires briefly during precharge/contactor closing.
- Cause: `tesla_reported_voltage_dV()` (`TESLA-BATTERY.cpp`, around line 844) reports the HVP stack voltage only when `battery_contactor == ContactorOpen`. In other states (precharge) it reports the 0x132 DC link voltage, which ramps from ~0 and dips below `MIN_PACK_VOLTAGE_3Y_NCMA` (2850 dV). `check_pack_voltage()` in `safety.cpp` then raises the event.
- Related: upstream #3296 fixes only the open-contactor case. Either add the fix as a commit on #3296 (fewest lines, same root cause) or as a small follow-up PR on top of it.
- Requirements: upstream draft PR, minimal line changes, a simple unit test, include the OLED photo (`/workspace/be-plan-assets/oled_precharge_undervoltage.jpg`), then merge into `all_my_open_prs`.

### 2. OLED shows only active events (upstream draft PR)

- Problem: `print_events()` in `Software/src/devboard/display/display.cpp` lists every event that occurred since boot, so already-cleared alerts stay on screen. Photo: `/workspace/be-plan-assets/oled_stale_events.jpg`.
- Approved approach:
  1. OLED shows only events in `EVENT_STATE_ACTIVE` or `EVENT_STATE_ACTIVE_LATCHED` (`events.h`).
  2. The web Events page keeps the full history (unchanged).
  3. Always show reset-cause events like `EVENT_RESET_PANIC`.
- Rejected: clearing all events on contactor close.
- OLED-only, small diff. A rebase against item 4 is fine.

### 3. OLED cell bars use the web view's scale (fix on upstream #3245)

- Decision (Dec 11): keep the web cell monitor unchanged and make the OLED use the same scale as the web: bottom = lowest cell - 20 mV, top = highest cell + 20 mV, linear, 10% floor, mapped to the OLED bar area (53 px with module gaps, 56 px without).
- Replace the `compute_cell_scale` / `cell_bar_height` logic in `display_modes.h` (currently `CELL_BAR_MIN_SPAN_MV=20`, `CELL_BAR_PX=56`, `CELL_BAR_MIN_PX=2`; added in `cc6cfd0fd`). Web formula is in `cellmonitor_html.cpp` around lines 169-179.
- Steps: fix commit on #3245 with unit tests, rebase fork #18, re-merge into `all_my_open_prs`.
- Mockups: `/workspace/mockups/cell-scale/v2/`.
- Rejected: scaling bars from the battery's min to max cell-voltage limits (bars became nearly flat).

### 4. OLED SOC page: current, power, limits, imbalance

Approved mockups: `/workspace/oled-mock/pages6.png` (renderer `render4.py`) and the limits page in `pages7.png`.

- Top row next to the big SOC: signed amps and signed watts, e.g. `+30.5A  +11250W`. Amps start at column 7, watts right-aligned. `+` = charging, `-` = discharging (datalayer convention). With multiple batteries (`BatN` label), amps become integers.
- Second-row status pages:
  - Cell range and imbalance merged into one page: `3912-3924 12mV` when the delta is under 100 mV; at 100 mV or more drop the `V`: `3812-3924 112m`, `2900-3924 1024m` (always fits 15 columns).
  - Remove current from the old page 1 (now shown on the top row).
  - Limits page, shown once per cycle (system-wide, not per battery), from `datalayer.aggregate.max_charge_current_dA` / `max_discharge_current_dA`: `Chg:30A Dis:30A`, `Chg:30A Dis150A`, `Chg150A Dis150A` (colon only when under 100 A).
- Bottom row unchanged: station IP (`WiFi.localIP`, not the AP IP) plus RSSI.
- Cycle timing: Status dwell = number of status pages x 3 s x number of batteries (computed, not hardcoded), and reset the status phase to 0 when entering Status so every page shows in full. Health and Cell bars stay 5 s. Update the `display_cycle_page` unit tests.

### 5. Stale-data warning on the emulator web page (separate PR)

- When the page becomes visible again (`visibilitychange`, `pageshow` with `persisted`, `focus`), fetch a lightweight endpoint with a short timeout.
- Success: refresh the data. Failure: gray out the page, show a banner "Can't connect to the emulator" with the last-updated time, a Retry button, and auto-retry.
- Troubleshooting tips in the banner: 1) confirm the phone/computer is on the same Wi-Fi as the emulator; 2) check the emulator's IP address (it may have changed); 3) power-cycle the emulator.

### 6. Flash-size review of open PRs (Monday 7 PM, if usage allows)

- For each open PR, measure the flash delta of the `lilygo_2CAN_330` build against its base.
- For the PRs that grow flash, suggest reductions as numbered lists. No code changes in this step.

## Future work (after the Monday Dec 14 freeze)

### 7. Safety: protect battery from over/under-discharge when no inverter is detected (upstream draft PR)

- Why: an inverter that doesn't talk to the emulator (e.g. an off-grid/V2L inverter charging a car from a Tesla pack) gets no limits, so the pack can be over-discharged, overcharged or overheated.
- Generic for all batteries and inverter types, always on, no setting, per battery.
- Grace period: new constant `NO_INVERTER_SAFETY_GRACE_MS 60000` (use `millis64()`). Contactors close at boot as today; the checks marked "after grace" start after it.
- Debounce: ~5 s unless noted. Opening goes through the existing contactor-closing permission in `comm_contactorcontrol.cpp`. Raise an event for each trip (one new event, or one per cause, implementer's choice).

#### 7a. Checks that run always (inverter detected or not) - separate PR

Ship 7a as its own small upstream draft PR ("Safety: overheat hysteresis"), independent of 7b/7c; it doesn't depend on inverter detection.

1. Over-temperature hysteresis (low priority, small): keep the existing open at max temperature > 50.0 C (`BATTERY_MAXTEMPERATURE`, `EVENT_BATTERY_OVERHEAT` -> FAULT), but only clear it once the max temperature drops to 45.0 C (new constant). Not latched across reboot. Implement as a per-pack static latch in `check_battery_temperatures()`, the same shape as the cell-voltage latches from upstream #3324, so the style matches.

#### 7b. Checks that run only when no inverter is detected

"No inverter detected" includes no inverter selected and a selected inverter that's missing. With an inverter detected, these do nothing.

1. Cell voltage limits, after grace: don't compare cell voltages again. Reuse the per-pack latches in `check_cell_voltages()` (`overvoltage_charge_blocked` and, since upstream #3324, `undervoltage_discharge_blocked`, which set at the limit and release `CELL_HYSTERESIS_MV` = 20 mV inside it). Expose them per pack (e.g. a small getter or datalayer flag) and open the contactors when either stays set for ~5 s. One source of truth, same hysteresis.
2. Optional (implement last, drop if it causes false trips): the battery's allowed discharge power (`max_discharge_power_W`) is 0 for ~5 s after grace: open. Catches the pack's own stop reasons. Overlaps with 7b.1: since #3324 the under-voltage latch zeroes `max_discharge_power_W` too, so a cell at its floor would satisfy both; report it as one trip (cell under-voltage takes precedence) rather than raising two events.
3. Hold for 1-2: stay open while no inverter is detected (no cycling on voltage rebound). Clear only when an inverter is detected AND both cell latches from 7b.1 are released, or on reboot.

#### Dropped (Dec 11 review)

- No cell data check: the existing battery-missing event (error level, 60 s) already opens the contactors; the 60 s grace covers 0 mV at boot.
- No valid / frozen temperature checks: would need per-driver "temperature seen/updated" plumbing across 40+ batteries for a rare case; battery-missing covers a silent battery.

#### Later (Dec 12)

- Discharge only (block charging) when no inverter is detected: charge current above ~2 A for ~3 s opens the contactors. Not needed for now; revisit later, together with a charger exemption for setups that use the emulator's charger support.

#### 7c. Settings label (not advertised as a feature)

1. Keep the inverter choice labeled "None" for now; the "(discharge only)" suffix comes with the Later item that blocks charging.
2. When it's selected, show a short note under the dropdown, e.g. "Without inverter communication the emulator applies extra safety checks: contactors open when a cell voltage limit is reached." No wiki/README promotion of non-communicating inverters.

- Inverter detection: all 22 CAN protocols set `CAN_inverter_still_alive` (use the existing `inverter_detected` logic in `safety.cpp`); BYD-MODBUS, KOSTAL-RS485 and PYLON-LV-RS485 each have a missing event. Build one shared "inverter alive" helper; no inverter selected = not detected.
- Unit tests for every check above, the grace period, the hysteresis, the hold and its clear, and no change in 7b with an inverter present.

### 8. Heartbeat output for a fail-safe contactor-supply relay

- Why: if the emulator hangs, Tesla pack contactors stay closed (owner's experience), and a plain on/off GPIO can freeze high. A relay in the contactor 12 V supply must drop on power loss, crash, hang, reboot, or fault.
- Firmware:
  1. New user setting: enable "Safety relay heartbeat" and choose the GPIO (per board; not a strapping pin, not one latched across reset like `BMS_POWER`).
  2. Toggle the pin in software from the main control/safety loop (e.g. every 10 ms, ~50 Hz). Do NOT use LEDC/hardware PWM: it keeps running when the CPU hangs.
  3. Toggle only while healthy: no `EVENT_LEVEL_ERROR` fault, the safety checks (including item 7) allow contactors, and boot has finished. Otherwise hold the pin low and the relay drops.
  4. Status on the web page (heartbeat on/off and why it stopped). Optional later: a readback input to confirm the relay state.
- Hardware (owner builds):
  1. AC-coupled charge pump: GPIO -> 100 nF -> two-diode pump -> RC (~100 ms drop-out) -> gate of a logic-level N-MOSFET with a 100k gate pulldown. Steady high, low, or floating gives 0 V on the gate.
  2. Alternatives: a retriggerable monostable (74HC123) or an external watchdog IC driving the MOSFET.
  3. MOSFET drives a normally-open 12 V relay coil (flyback diode) in series with the contactor 12 V supply. Energized = closed, so any failure opens it.
- Trade-offs: opening under load as a last resort wears contactors; an OTA update or reboot drops the pack; one GPIO needed.
- Pending: pick GPIO per board; check that the main loop toggles fast enough under Wi-Fi/web load.
