#include <gtest/gtest.h>

#include <vector>

#include "../../Software/src/battery/BATTERIES.h"
#include "../../Software/src/battery/TESLA-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/devboard/utils/events.h"

// Host tests for the Tesla Model 3/Y 0x221 (VCFRONT_LVPowerState) mode test: the web UI can select
// Drive or Conditioning while the contactors are allowed to close, and the shutdown
// sequence still overrides the selection.

extern void clear_transmitted_frames();
extern const std::vector<CAN_frame>& get_transmitted_frames();

namespace {

class Tesla221ModeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    saved_type_ = user_selected_battery_type;
    user_selected_battery_type = BatteryType::TeslaModel3Y;
    datalayer.system.status.inverter_allows_contactor_closing = true;
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.info.equipment_stop_active = false;
    pack_ = new TeslaBattery();
    pack_->setup();
    now_ = 0;
  }

  void TearDown() override {
    delete pack_;
    user_selected_battery_type = saved_type_;
  }

  // Runs the CAN transmit scheduler for ms milliseconds (called every 10 ms, as the CAN task does).
  std::vector<CAN_frame> Transmit(unsigned long ms) {
    clear_transmitted_frames();
    for (unsigned long end = now_ + ms; now_ < end;) {
      now_ += 10;
      pack_->transmit_can(now_);
    }
    std::vector<CAN_frame> frames;
    for (const CAN_frame& f : get_transmitted_frames()) {
      if (f.ID == 0x221) {
        frames.push_back(f);
      }
    }
    return frames;
  }

  // vehiclePowerState sits in bits 5-6 of byte 0: 0 OFF, 1 CONDITIONING, 2 ACCESSORY, 3 DRIVE.
  static uint8_t PowerState(const CAN_frame& f) { return (f.data.u8[0] >> 5) & 0x03; }
  static uint8_t Mux(const CAN_frame& f) { return f.data.u8[0] & 0x01; }

  static bool ChecksumValid(const CAN_frame& f) {
    uint8_t sum = uint8_t((f.ID & 0xFF) + ((f.ID >> 8) & 0xF));
    for (int i = 0; i < 7; i++) {
      sum = uint8_t(sum + f.data.u8[i]);
    }
    return sum == f.data.u8[7];
  }

  void ExpectAll(const std::vector<CAN_frame>& frames, uint8_t power_state) {
    ASSERT_GE(frames.size(), 2u);
    bool mux0 = false, mux1 = false;
    for (const CAN_frame& f : frames) {
      EXPECT_EQ(PowerState(f), power_state);
      EXPECT_TRUE(ChecksumValid(f));
      (Mux(f) ? mux1 : mux0) = true;
    }
    EXPECT_TRUE(mux0);
    EXPECT_TRUE(mux1);
  }

  TeslaBattery* pack_ = nullptr;
  BatteryType saved_type_ = BatteryType::None;
  unsigned long now_ = 0;
};

TEST_F(Tesla221ModeTest, DefaultsToDriveOnBoot) {
  EXPECT_TRUE(pack_->supports_221_mode_test());
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  ExpectAll(Transmit(500), 3);
}

TEST_F(Tesla221ModeTest, SwitchesTransmittedFramesOnNextUpdateValues) {
  pack_->update_values();
  ExpectAll(Transmit(200), 3);

  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 1);

  ASSERT_TRUE(pack_->set_221_test_mode(0));  // Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  ExpectAll(Transmit(200), 3);
}

TEST_F(Tesla221ModeTest, SetModeAloneDoesNotWriteCommandedMode) {
  pack_->update_values();
  ExpectAll(Transmit(200), 3);  // Drive

  // Normally (contactors allowed): the setter stores the selection, but the commanded mode and the
  // transmitted frames only change on the next update_values().
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  ExpectAll(Transmit(200), 3);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 1);

  // During shutdown: the setter never touches the commanded mode, whatever the gate does between calls.
  datalayer.system.info.equipment_stop_active = true;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  pack_->update_values();
  pack_->update_values();
  const uint8_t before = pack_->get_221_commanded_mode();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // Drive
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Conditioning
  EXPECT_EQ(pack_->get_221_commanded_mode(), before);
  ExpectAll(Transmit(200), before == 1 ? 2 : 0);

  // Gate flips to allowed and back before the next update_values(): still no change from the setter.
  datalayer.system.info.equipment_stop_active = false;
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  datalayer.system.info.equipment_stop_active = true;
  EXPECT_EQ(pack_->get_221_commanded_mode(), before);
}

TEST_F(Tesla221ModeTest, SelectionIsPickedUpByUpdateValues) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ExpectAll(Transmit(200), 1);
}

TEST_F(Tesla221ModeTest, ConditioningFrameKeepsDriveLvRailsAndValidChecksum) {
  pack_->update_values();
  std::vector<CAN_frame> drive = Transmit(200);
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  std::vector<CAN_frame> cond = Transmit(200);
  ASSERT_GE(drive.size(), 2u);
  ASSERT_GE(cond.size(), 2u);

  bool seen[2] = {false, false};
  uint8_t last_counter[2] = {0, 0};
  bool have_counter[2] = {false, false};
  for (const CAN_frame& f : cond) {
    const uint8_t mux = Mux(f);
    seen[mux] = true;
    EXPECT_EQ(f.data.u8[0], mux ? 0x21 : 0x20);
    EXPECT_EQ(PowerState(f), 1);
    // Same LV-rail bytes as the DRIVE frame of the same mux (bytes 1-5 and the high nibble of byte 6).
    const CAN_frame* d = nullptr;
    for (const CAN_frame& g : drive) {
      if (Mux(g) == mux) {
        d = &g;
        break;
      }
    }
    ASSERT_NE(d, nullptr);
    for (int i = 1; i <= 5; i++) {
      EXPECT_EQ(f.data.u8[i], d->data.u8[i]) << "byte " << i;
    }
    EXPECT_EQ(f.data.u8[6] & 0x0F, d->data.u8[6] & 0x0F);
    EXPECT_TRUE(ChecksumValid(f));
    const uint8_t counter = f.data.u8[6] >> 4;  // counter in bits 52-55
    if (have_counter[mux]) {
      EXPECT_EQ(counter, uint8_t((last_counter[mux] + 2) & 0x0F));
    }
    last_counter[mux] = counter;
    have_counter[mux] = true;
  }
  EXPECT_TRUE(seen[0]);
  EXPECT_TRUE(seen[1]);
}

TEST_F(Tesla221ModeTest, RejectsInvalidModeAndUnsupportedBatteries) {
  EXPECT_FALSE(pack_->set_221_test_mode(3));
  EXPECT_FALSE(pack_->set_221_test_mode(1));  // Accessory is no longer offered
  EXPECT_EQ(pack_->get_221_test_mode(), 0);

  user_selected_battery_type = BatteryType::TeslaModelSX;
  TeslaBattery sx;
  sx.setup();
  EXPECT_FALSE(sx.supports_221_mode_test());
  EXPECT_FALSE(sx.set_221_test_mode(2));
  sx.update_values();
  EXPECT_EQ(sx.get_221_commanded_mode(), 0);
}

TEST_F(Tesla221ModeTest, EquipmentStopOverridesConditioning) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ExpectAll(Transmit(200), 1);

  datalayer.system.info.equipment_stop_active = true;
  // A mode change requested while stopped is stored but does not change what is sent.
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  // The three shutdown steps are chained ifs, so a step can hand over within the same update_values()
  // call. What matters: the shutdown sequence runs (ACCESSORY, then GOING_DOWN, then OFF), never the
  // selected Conditioning.
  std::vector<uint8_t> seq;
  for (int i = 0; i < 9; i++) {
    pack_->update_values();
    const uint8_t mode = pack_->get_221_commanded_mode();
    EXPECT_NE(mode, 2) << "step " << i;  // never Conditioning while stopped
    if (seq.empty() || seq.back() != mode) {
      seq.push_back(mode);
    }
    std::vector<CAN_frame> frames = Transmit(100);
    ASSERT_GE(frames.size(), 2u);
    for (const CAN_frame& f : frames) {
      EXPECT_NE(PowerState(f), 1) << "step " << i;
      EXPECT_TRUE(ChecksumValid(f));
    }
  }
  EXPECT_EQ(seq, (std::vector<uint8_t>{1, 3, 4}));
  EXPECT_EQ(pack_->get_221_test_mode(), 2);  // selection kept

  // Closing allowed again: the selected test mode (Conditioning) comes back.
  datalayer.system.info.equipment_stop_active = false;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 1);
}

TEST_F(Tesla221ModeTest, FaultAndInverterBlockOverrideConditioning) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ExpectAll(Transmit(200), 1);

  datalayer.system.status.system_status = FAULT;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // stored, not applied while faulted
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  datalayer.system.status.system_status = ACTIVE;

  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ExpectAll(Transmit(200), 1);

  datalayer.system.status.inverter_allows_contactor_closing = false;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  for (int i = 0; i < 3; i++) {
    pack_->update_values();
  }
  EXPECT_EQ(pack_->get_221_commanded_mode(), 3);  // GOING_DOWN
}

}  // namespace
// 0 W charge limit guardrail: no charging while Conditioning is selected or commanded on 0x221.
TEST_F(Tesla221ModeTest, ChargeLimitIsZeroInConditioningAndRestoredInDrive) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;

  // Boot default is Drive: normal charging.
  pack_->update_values();
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  const uint32_t discharge_W = datalayer.battery.status.max_discharge_power_W;

  // Selected Conditioning: charging stops right away, before the mode is commanded.
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);  // discharge untouched

  // Back to Drive: still commanded Conditioning until the next update_values(), so charging stays off ...
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  // ... and is restored once Drive is commanded.
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);
}

TEST_F(Tesla221ModeTest, ChargeLimitStaysZeroWhileBalancingInConditioning) {
  datalayer.battery.status.override_charge_power_W = 5000;
  const bool saved_balancing = datalayer.battery_settings.user_requests_balancing;
  datalayer.battery_settings.user_requests_balancing = true;
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  datalayer.battery_settings.user_requests_balancing = saved_balancing;
}

TEST_F(Tesla221ModeTest, ChargeLimitIsZeroDuringShutdownAccessoryWithDriveSelected) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_test_mode(), 0);

  datalayer.system.info.equipment_stop_active = true;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);

  datalayer.system.info.equipment_stop_active = false;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

// Auto full mode (setting T221FULL): once the pack tops out (99 % scaled or real SOC, top cell >= max - 100 mV,
// or per-pack OV event), switches 0x221 from Drive to Conditioning after 3 min with |current| < 1 A.
// Exits to Drive on 30 min continuous BMS_balanceState == IDLE (setting done), immediately on |current| >= 2 A,
// on >= 2 % real SOC drop from entry, or on fault, shutdown, forced balancing, or CAN loss.

void set_millis64(uint64_t time);

namespace {

// 0x132: voltage in centivolts, current as a signed 16-bit word in deciamperes (positive = charge, negative = discharge).
CAN_frame AutoFullCurrent(int16_t current_dA) {
  CAN_frame frame = {};
  frame.ID = 0x132;
  frame.DLC = 8;
  const uint16_t volts = 37030;
  const uint16_t bits = (uint16_t)current_dA;
  frame.data.u8[0] = (uint8_t)(volts & 0xFF);
  frame.data.u8[1] = (uint8_t)(volts >> 8);
  frame.data.u8[2] = (uint8_t)(bits & 0xFF);
  frame.data.u8[3] = (uint8_t)(bits >> 8);
  return frame;
}

// 0x292 UI SOC, 10 bits from bit 10, in 0.1 percent. update_values() turns it into real_soc (0.01 %).
CAN_frame AutoFullRealSoc(uint16_t real_soc) {
  const uint16_t raw = real_soc / 10;
  CAN_frame frame = {};
  frame.ID = 0x292;
  frame.DLC = 8;
  frame.data.u8[1] = (uint8_t)((raw & 0x3F) << 2);
  frame.data.u8[2] = (uint8_t)((raw >> 6) & 0x0F);
  return frame;
}

// 0x332 mux 1: max cell voltage starts at bit 2 (12 bits, 2 mV), min cell voltage is the next 12 bits.
CAN_frame AutoFullCells(uint16_t max_mV, uint16_t min_mV) {
  const uint16_t max_raw = max_mV / 2;
  const uint16_t min_raw = min_mV / 2;
  CAN_frame frame = {};
  frame.ID = 0x332;
  frame.DLC = 8;
  frame.data.u8[0] = (uint8_t)(((max_raw & 0x3F) << 2) | 0x01);
  frame.data.u8[1] = (uint8_t)((max_raw >> 6) & 0x3F);
  frame.data.u8[2] = (uint8_t)(min_raw & 0xFF);
  frame.data.u8[3] = (uint8_t)((min_raw >> 8) & 0x0F);
  return frame;
}

// 0x372 mux 3: BMS_balanceState in low 4 bits of byte 1 (0 = IDLE, 1 = BALANCING, 12 = VSH_TEST).
CAN_frame AutoFullBalanceState(uint8_t state) {
  CAN_frame frame = {};
  frame.ID = 0x372;
  frame.DLC = 8;
  frame.data.u8[0] = 3;
  frame.data.u8[1] = state & 0x0F;
  return frame;
}

class Tesla221AutoFullTest : public ::testing::Test {
 protected:
  void SetUp() override {
    saved_type_ = user_selected_battery_type;
    user_selected_battery_type = BatteryType::TeslaModel3Y;
    datalayer.system.status.inverter_allows_contactor_closing = true;
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.info.equipment_stop_active = false;
    datalayer.battery_settings.user_requests_balancing = false;
    datalayer.battery.status.override_charge_power_W = kChargeW;
    datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
    datalayer_extended.tesla.BMS_balanceState = 0;
    datalayer_extended.tesla.BMS_balanceState_seen = false;
    datalayer_extended.tesla.auto_221_status = 0;
    datalayer_extended.tesla_2.BMS_balanceState = 0;
    datalayer_extended.tesla_2.BMS_balanceState_seen = false;
    datalayer_extended.tesla_2.auto_221_status = 0;
    reset_all_events();
    tesla_221_auto_mode = 0;
    saved_chemistry_ = datalayer.battery.info.chemistry;
    datalayer.battery.info.chemistry = battery_chemistry_enum::NCA;
    time_ms_ = 1000000;
    set_millis64(time_ms_);
    pack_ = new TeslaBattery();
    pack_->setup();
  }

  void TearDown() override {
    tesla_221_auto_mode = 0;
    delete pack_;
    user_selected_battery_type = saved_type_;
    datalayer.battery.status.reported_soc = 0;
    datalayer.battery.info.chemistry = saved_chemistry_;
    datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
    datalayer.battery_settings.user_requests_balancing = false;
    datalayer.system.info.equipment_stop_active = false;
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.status.inverter_allows_contactor_closing = true;
    datalayer_extended.tesla.BMS_balanceState_seen = false;
    datalayer_extended.tesla.auto_221_status = 0;
    datalayer_extended.tesla_2.BMS_balanceState_seen = false;
    datalayer_extended.tesla_2.auto_221_status = 0;
    reset_all_events();
  }

  // One 1 Hz update_values() pass at the current time, with the given scaled SOC and current, then +1 s.
  // The real SOC defaults to the scaled SOC (no SOC scaling); pass it to simulate SOC scaling.
  void Step(uint16_t soc, int16_t current_dA, int real_soc = -1) {
    datalayer.battery.status.reported_soc = soc;
    if (cell_max_mV_ >= 0) {
      pack_->handle_incoming_can_frame(AutoFullCells((uint16_t)cell_max_mV_, (uint16_t)(cell_max_mV_ - 20)));
    }
    pack_->handle_incoming_can_frame(AutoFullRealSoc(real_soc < 0 ? soc : (uint16_t)real_soc));
    pack_->handle_incoming_can_frame(AutoFullCurrent(current_dA));
    pack_->update_values();
    time_ms_ += 1000;
    set_millis64(time_ms_);
  }

  // Steps for the given number of seconds.
  void Run(uint16_t soc, int16_t current_dA, int seconds, int real_soc = -1) {
    for (int i = 0; i < seconds; i++) {
      Step(soc, current_dA, real_soc);
    }
  }

  // Brings the pack to auto-active Conditioning (setting 2) after 180 s rest.
  void EnterAuto() {
    tesla_221_auto_mode = 2;
    Run(10000, 0, 181);
    ASSERT_EQ(pack_->get_221_test_mode(), 2);
  }

  static constexpr uint32_t kChargeW = 5000;
  TeslaBattery* pack_ = nullptr;
  BatteryType saved_type_ = BatteryType::None;
  uint64_t time_ms_ = 0;
  int cell_max_mV_ = -1;  // >= 0: send a 0x332 mux 1 frame with this max cell voltage before each update
  battery_chemistry_enum saved_chemistry_ = battery_chemistry_enum::NCA;
};

TEST_F(Tesla221AutoFullTest, DefaultOffNeverAutoSwitches) {
  EXPECT_EQ(tesla_221_auto_mode, 0);
  Run(10000, 0, 240);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
}

TEST_F(Tesla221AutoFullTest, SwitchesToConditioningAfter3MinAndBlocksCharging) {
  tesla_221_auto_mode = 2;
  Run(10000, 0, 180);  // t = 0..179 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(10000, 0);  // t = 180 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Conditioning");
}

TEST_F(Tesla221AutoFullTest, DwellResetsWhenCurrentReaches1A) {
  tesla_221_auto_mode = 2;
  Run(10000, 0, 100);
  Step(10000, 9);   // 0.9 A charge: below 1 A, dwell continues
  Step(10000, 10);  // 1.0 A charge: resets the 3 min dwell
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);  // 180 s after the reset
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, EntryNeedsCurrentBelow1A) {
  tesla_221_auto_mode = 2;
  Run(10000, 10, 200);  // 1.0 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, -10, 200);  // 1.0 A discharge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 9, 180);  // 0.9 A charge for 0..179 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 9);  // 180 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Topped-out latch: scaled 100 % SOC latches topped_out even when real SOC is below 100 %.
TEST_F(Tesla221AutoFullTest, ScaledSoc100LatchesToppedOutBelowFullRealSoc) {
  tesla_221_auto_mode = 2;
  Run(10000, 0, 180, 9600);  // 100.00 % scaled, 96.00 % real
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(10000, 0, 9600);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Conditioning");
}

// Topped-out latch: real 100 % SOC latches topped_out even when scaled SOC and top cell are below threshold.
TEST_F(Tesla221AutoFullTest, RealSoc100EntersWithTopCellBelowThreshold) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3500;
  Run(9000, 0, 180, 10000);  // 90 % scaled, 100 % real
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9000, 0, 10000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// 99.00 % SOC latches topped_out: 99.00 % scaled (real below) and 99.00 % real (scaled below) both enter.
TEST_F(Tesla221AutoFullTest, Soc99LatchesToppedOut) {
  tesla_221_auto_mode = 2;
  Run(9900, 0, 180, 9600);  // 99.00 % scaled, 96.00 % real
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(9900, 0, 9600);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, RealSoc99LatchesToppedOut) {
  tesla_221_auto_mode = 2;
  Run(9000, 0, 180, 9900);  // 90.00 % scaled, 99.00 % real
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9000, 0, 9900);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// 98.90 % SOC does not latch topped_out, and topped_out latched at 99.00 % survives down to 98.00 %.
TEST_F(Tesla221AutoFullTest, Soc9890DoesNotLatchAndReleaseHysteresisHolds) {
  tesla_221_auto_mode = 2;
  Run(9890, 0, 240, 9890);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");

  Step(9900, 0, 9900);  // latches topped_out
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Run(9800, 0, 179, 9800);  // 98.00 %: 1.00 % below entry, topped_out stays latched (t = 180 s)
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(9800, 0, 9800);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Countdown to automatic Conditioning: 0 unless the 3 min rest dwell timer is running.
TEST_F(Tesla221AutoFullTest, CountdownZeroWhenIdleWaitingForRestOrConditioning) {
  tesla_221_auto_mode = 2;
  Step(5000, 0);  // idle, not full
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);

  Run(9900, 10, 5);  // topped out, but 1.0 A charge: waiting for rest, dwell not running
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);

  Run(9900, 0, 181);  // dwell runs and Conditioning enters
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
}

TEST_F(Tesla221AutoFullTest, CountdownZeroWhenSettingOff) {
  Run(9900, 0, 10);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
}

// Countdown runs from 180 s while the dwell timer is active, follows millis() between updates, and
// returns to 0 when current interrupts the dwell or Conditioning enters.
TEST_F(Tesla221AutoFullTest, CountdownDecrementsWhileDwellRuns) {
  tesla_221_auto_mode = 2;
  Step(9900, 0);                                      // dwell starts at this update
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);  // Step() advanced the clock by 1 s afterwards

  Run(9900, 0, 106);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 73);
  time_ms_ += 500;  // between 1 Hz updates: rounds up to whole seconds
  set_millis64(time_ms_);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 73);
  time_ms_ += 500;
  set_millis64(time_ms_);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 72);

  Step(9900, 10);  // 1.0 A charge interrupts the dwell
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);

  Step(9900, 0);  // dwell restarts
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);
  Run(9900, 0, 179);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 1);
  Step(9900, 0);  // 180 s after the restart: Conditioning enters
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
}

// Label next to the Conditioning button: waiting states while auto Conditioning is enabled and in Drive.
TEST_F(Tesla221AutoFullTest, LabelShowsWaitingStatesAndCountdown) {
  tesla_221_auto_mode = 2;
  Step(5000, 0);                              // not full yet
  EXPECT_EQ(pack_->get_221_auto_label(), 3);  // waiting for 99 % SOC

  Run(9900, 10, 3);                           // topped out, 1.0 A charge
  EXPECT_EQ(pack_->get_221_auto_label(), 2);  // waiting for current under 1 A
  Run(9900, -15, 3);                          // 1.5 A discharge
  EXPECT_EQ(pack_->get_221_auto_label(), 2);

  Step(9900, 0);  // at rest: dwell countdown
  EXPECT_EQ(pack_->get_221_auto_label(), 1);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);
  Run(9900, 0, 180);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);  // Conditioning: hidden
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

TEST_F(Tesla221AutoFullTest, LabelHiddenWhenDisabledDoneOverriddenOrShutdown) {
  Run(5000, 0, 3);  // setting off
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  Run(9900, 0, 3);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  tesla_221_auto_mode = 2;
  Step(5000, 0);
  ASSERT_EQ(pack_->get_221_auto_label(), 3);
  datalayer.system.status.system_status = FAULT;  // shutdown
  Step(5000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  datalayer.system.status.system_status = ACTIVE;
  datalayer.battery_settings.user_requests_balancing = true;  // forced balancing
  Step(5000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  datalayer.battery_settings.user_requests_balancing = false;
  Step(5000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 3);

  ASSERT_TRUE(pack_->set_221_test_mode(2));  // manual Conditioning
  Step(5000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  Step(5000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 3);
}

TEST_F(Tesla221AutoFullTest, LabelHiddenAfterManualDriveWhileFullAndWhenDone) {
  EnterAuto();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive while full: manual override
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

// LFP: top cell >= 3550 mV latches topped_out below 100 % SOC; 3548 mV does not.
TEST_F(Tesla221AutoFullTest, LfpTopCell3550mVEntersBelowFullRealSoc) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3548;
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3550;
  Run(9500, 0, 180, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// NMC/NCA: top cell threshold is 4150 mV; 3560 mV and 4148 mV do not latch.
TEST_F(Tesla221AutoFullTest, NmcTopCell4150mVEntersBelowFullRealSoc) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::NCA;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 4148;
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 4150;
  Run(9500, 0, 180, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Once latched, topped_out survives cell voltage relaxation downward during the 3 min rest window.
TEST_F(Tesla221AutoFullTest, ToppedOutLatchSurvivesCellVoltageRelaxation) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Step(9500, 0, 9500);  // latches topped_out at t = 0
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");

  // Cell voltage relaxes well below 3550 mV while waiting at rest.
  cell_max_mV_ = 3380;
  Run(9500, 0, 179, 9500);  // t = 1..179 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(9500, 0, 9500);  // t = 180 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Conditioning");
}

// Without any 0x332 cell voltage frame the top cell is unknown: no top-cell trigger, even for LFP.
TEST_F(Tesla221AutoFullTest, NoTopCellTriggerBeforeFirstCellVoltageFrame) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  datalayer.battery.status.cell_max_voltage_mV = 3700;  // datalayer default before any frame
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

// Per-pack OV events latch topped_out for that pack.
TEST_F(Tesla221AutoFullTest, OverVoltageEventsLatchToppedOut) {
  tesla_221_auto_mode = 2;
  set_event(EVENT_CELL_OVER_VOLTAGE, 0, 1);
  Step(9200, 0, 9200);
  clear_event(EVENT_CELL_OVER_VOLTAGE, 1);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Run(9200, 0, 179, 9200);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9200, 0, 9200);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // Drop SOC by 2 % to exit and clear topped_out, then test EVENT_BATTERY_OVERVOLTAGE.
  Step(9000, 0, 9000);
  ASSERT_EQ(pack_->get_221_test_mode(), 0);
  set_event(EVENT_BATTERY_OVERVOLTAGE, 0, 1);
  Step(9000, 0, 9000);
  clear_event(EVENT_BATTERY_OVERVOLTAGE, 1);
  Run(9000, 0, 179, 9000);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9000, 0, 9000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Immediate exit (0 s) on |current| >= 2.0 A symmetric (both discharge and charge); +/-1.9 A stays active.
TEST_F(Tesla221AutoFullTest, ImmediateExitAt2ASymmetricAndStaysAt1Point9A) {
  EnterAuto();
  Run(10000, 19, 30);  // +1.9 A charge: stays in Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, -19, 30);  // -1.9 A discharge: stays in Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);

  // Single update at -2.0 A discharge exits immediately (0 s dwell) and does NOT set done.
  Step(10000, -20);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");

  // Because done was not set, resting 3 min re-enters Conditioning.
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // Single update at +2.0 A charge also exits immediately (0 s dwell).
  Step(10000, 20);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

// BMS_balanceState == IDLE continuously for 30 min exits to Drive and sets done.
// BALANCING, VSH_TEST, invalid/unknown values, and unseen state reset the 30 min timer.
TEST_F(Tesla221AutoFullTest, BalanceStateIdleExitsAfter30MinAndResetsOnOtherStates) {
  EnterAuto();

  // Unseen balance state never exits.
  Run(10000, 0, 1900);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // IDLE for 100 s, then BALANCING resets the timer.
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 100);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  pack_->handle_incoming_can_frame(AutoFullBalanceState(1));  // BALANCING
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // IDLE for 100 s, then unknown state 7 resets the timer.
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 100);
  pack_->handle_incoming_can_frame(AutoFullBalanceState(7));  // unknown
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // IDLE for 100 s, then VSH_TEST (12) resets the timer.
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 100);
  pack_->handle_incoming_can_frame(AutoFullBalanceState(12));  // VSH_TEST
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // Continuous IDLE for 1799 s stays in Conditioning; 1800 s exits and sets Done.
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 1800);                                        // t = 0..1799 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 0);  // t = 1800 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // Done prevents re-entry even while topped out and resting > 3 min.
  Run(10000, 0, 240);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");
}

// Done + topped_out clear on >= 2 % real SOC drop from entry.
TEST_F(Tesla221AutoFullTest, DoneAndToppedOutClearOn2PercentRealSocDrop) {
  EnterAuto();  // entered at 100.00 % real SOC
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(10000, 0, 1801);
  ASSERT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // 1.90 % drop keeps Done.
  Step(9810, 0, 9810);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // 2.00 % drop clears both Done and topped_out -> Idle.
  Step(9800, 0, 9800);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");

  // Stays Idle at 98 % because topped_out was cleared too.
  Run(9800, 0, 200, 9800);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");

  // Topping out again re-arms and enters after 3 min rest.
  Run(10000, 0, 181);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Done + topped_out clear on >= 2.0 A charge for 30 s; 1.9 A for 30 s and 2.0 A for 29 s do not clear.
TEST_F(Tesla221AutoFullTest, DoneAndToppedOutClearOn2AChargeFor30s) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 181, 9500);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);

  // Relax cell voltage so we can observe topped_out clearing cleanly to Idle.
  cell_max_mV_ = 3450;
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(9500, 0, 1801, 9500);
  ASSERT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // 1.9 A charge for 40 s does NOT clear Done.
  Run(9500, 19, 40, 9500);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // 2.0 A charge for 0..29 s does NOT clear Done.
  Run(9500, 20, 30, 9500);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // 30 s of >= 2.0 A charge clears both Done and topped_out -> Idle.
  Step(9500, 20, 9500);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

// Continuous +2.0 A charge starting while in Conditioning exits immediately to Drive and clears topped_out at 30 s total.
TEST_F(Tesla221AutoFullTest, Continuous2AChargeAcrossImmediateExitClearsToppedOutAt30s) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 181, 9500);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  cell_max_mV_ = 3450;

  // t = 0: +2.0 A immediately exits Conditioning -> Drive (still Waiting for rest because topped_out is latched).
  Step(9500, 20, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");

  // t = 1..29 s: still latched.
  Run(9500, 20, 29, 9500);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");

  // t = 30 s: sustained 30 s charge clears topped_out -> Idle.
  Step(9500, 20, 9500);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
}

TEST_F(Tesla221AutoFullTest, ReturnsToDriveOn2PercentRealSocDropFromEntry) {
  EnterAuto();    // entered at 100.00 % real SOC
  Step(9810, 0);  // 1.90 % below entry
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(9800, 0);  // exactly 2.00 % below entry
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
}

// Imbalanced LFP pack: enters at 95 % real SOC with the top cell at 3560 mV and exits on 2 % real SOC drop.
TEST_F(Tesla221AutoFullTest, ImbalancedLfpEntersAndStaysActive) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 180, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(9500, 0, 300, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(9310, 0, 300, 9310);  // 1.90 % below entry: still active
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  Step(9300, 0, 9300);  // 2.00 % below entry
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, ManualDriveAtFullIsHeldUntilBelow98Percent) {
  EnterAuto();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive
  Run(10000, 0, 200);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(9850, 0, 200);  // still >= 98 %
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9799, 0);  // released
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Manual Drive while full (top cell high, real SOC below 98 %) holds off until real SOC < 98 % AND the top cell
// is below threshold - 50 mV.
TEST_F(Tesla221AutoFullTest, ManualDriveHoldReleasesOnlyWhenSocAndTopCellBothLow) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 181, 9500);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive while full
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3560;
  Run(9700, 0, 200, 9700);  // real SOC < 98 %, top cell still high: hold stays
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3490;
  Run(9850, 0, 200, 9850);  // top cell low, real SOC >= 98 %: hold stays
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3500;  // threshold - 50 mV: not below it
  Run(9700, 0, 200, 9700);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3498;  // below threshold - 50 mV and real SOC < 98 %: released
  Run(9700, 0, 30, 9700);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);  // not full any more, so no re-entry
  cell_max_mV_ = 3560;
  Run(9500, 0, 180, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, ManualConditioningIsNotExitedByIdleOrCurrent) {
  tesla_221_auto_mode = 2;
  ASSERT_TRUE(pack_->set_221_test_mode(2));                   // manual Conditioning
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 1900);                                        // > 30 min IDLE must not exit manual Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 60, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, -60, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, FaultShutdownAndForcedBalancingGuardAndExit) {
  // Shutdown (equipment stop) suppresses entry.
  tesla_221_auto_mode = 2;
  datalayer.system.info.equipment_stop_active = true;
  Run(10000, 0, 200);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.info.equipment_stop_active = false;
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  // FAULT exits auto Conditioning to Drive.
  datalayer.system.status.system_status = FAULT;
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.status.system_status = ACTIVE;

  // Forced balancing suppresses entry and exits active Conditioning.
  datalayer.battery_settings.user_requests_balancing = true;
  Run(10000, 0, 200);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.battery_settings.user_requests_balancing = false;
  Run(10000, 0, 181);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  datalayer.battery_settings.user_requests_balancing = true;
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.battery_settings.user_requests_balancing = false;
}

TEST_F(Tesla221AutoFullTest, ShutdownKeepsManuallySelectedConditioning) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // manual, not automatic
  pack_->update_values();
  tesla_221_auto_mode = 2;
  datalayer.system.info.equipment_stop_active = true;
  Step(9900, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);  // manual selection kept through shutdown
  datalayer.system.info.equipment_stop_active = false;
}

TEST_F(Tesla221AutoFullTest, CanLossClearsStateAndExitsAutoConditioning) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  tesla_221_auto_mode = 2;
  cell_max_mV_ = 3560;
  Run(9500, 0, 181, 9500);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(9500, 0, 60, 9500);

  // CAN loss: clears cellvoltagesRead, BMS_balanceState_seen, topped_out, done, timers, and drops auto Conditioning.
  datalayer.battery.status.CAN_battery_still_alive = 0;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_FALSE(datalayer_extended.tesla.BMS_balanceState_seen);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");

  // CAN returns without any new 0x332 frame: stale cell voltage does NOT re-trigger topped_out.
  datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
  cell_max_mV_ = -1;
  Run(9500, 0, 200, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
}

TEST_F(Tesla221AutoFullTest, PerPackIsolationForStateAndOverVoltageEvents) {
  tesla_221_auto_mode = 2;
  datalayer.battery2.info.chemistry = battery_chemistry_enum::NCA;
  datalayer.battery2.status.override_charge_power_W = kChargeW;
  datalayer.battery2.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
  TeslaBattery pack2(&datalayer.battery2, &datalayer_extended.tesla_2, can_config.battery);
  pack2.battery_index = 2;
  pack2.setup();

  // Trigger OV on pack 1 only; pack 2 stays at 80 % SOC.
  set_event(EVENT_CELL_OVER_VOLTAGE, 0, 1);
  for (int i = 0; i < 181; i++) {
    datalayer.battery.status.reported_soc = 9200;
    pack_->handle_incoming_can_frame(AutoFullRealSoc(9200));
    pack_->handle_incoming_can_frame(AutoFullCurrent(0));
    pack_->update_values();

    datalayer.battery2.status.reported_soc = 8000;
    pack2.handle_incoming_can_frame(AutoFullRealSoc(8000));
    pack2.handle_incoming_can_frame(AutoFullCurrent(0));
    pack2.update_values();

    time_ms_ += 1000;
    set_millis64(time_ms_);
  }
  clear_event(EVENT_CELL_OVER_VOLTAGE, 1);

  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Conditioning");
  EXPECT_EQ(pack2.get_221_test_mode(), 0);
  EXPECT_STREQ(pack2.get_221_auto_status_text(), "Idle");
}

TEST_F(Tesla221AutoFullTest, AdvancedHtmlRendersAutoConditioningStatusPerPack) {
  static char manufacture_date[] = "";
  datalayer_extended.tesla.battery_manufactureDate = manufacture_date;
  auto has_text = [&](const char* needle) {
    const String html = pack_->get_status_renderer().get_status_html();
    return std::string(html.c_str()).find(needle) != std::string::npos;
  };
  tesla_221_auto_mode = 2;
  Step(5000, 0, 5000);
  EXPECT_TRUE(has_text("Auto Conditioning: Idle"));

  Run(10000, 0, 10);
  EXPECT_TRUE(has_text("Auto Conditioning: Waiting for rest"));

  Run(10000, 0, 171);
  EXPECT_TRUE(has_text("Auto Conditioning: Conditioning"));

  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(10000, 0, 1801);
  EXPECT_TRUE(has_text("Auto Conditioning: Done"));
}

TEST_F(Tesla221AutoFullTest, ModelSXIsNotAffected) {
  user_selected_battery_type = BatteryType::TeslaModelSX;
  TeslaBattery sx;
  sx.setup();
  tesla_221_auto_mode = 2;
  for (int i = 0; i < 200; i++) {
    datalayer.battery.status.reported_soc = 10000;
    sx.update_values();
    time_ms_ += 1000;
    set_millis64(time_ms_);
  }
  EXPECT_EQ(sx.get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, DwellSurvivesMillisWraparound) {
  time_ms_ = 0xFFFFFFFFull - 90000;  // the 180 s dwell crosses the 32-bit millis wraparound
  set_millis64(time_ms_);
  tesla_221_auto_mode = 2;
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Persisted manual 0x221 mode (setting T221MODE): the last manual /tesla221Mode selection seeds test_221_mode
// when the Tesla packs are constructed at boot. NVS itself is not available in host tests, so these tests drive
// the RAM side of the same helpers comm_nvm.cpp and /tesla221Mode use.

TEST(Tesla221ManualModePersist, DefaultIsDriveAndInvalidValuesAreIgnored) {
  set_tesla_221_manual_mode(0, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  set_tesla_221_manual_mode(2, false);
  set_tesla_221_manual_mode(1, false);  // Accessory is no longer offered: never stored
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
  set_tesla_221_manual_mode(3, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
  set_tesla_221_manual_mode(99, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
  // comm_nvm.cpp loads: value == 2 ? 2 : 0, so a legacy stored 1 (Accessory), 3 or 99 boots as Drive.
  for (uint32_t stored : {1u, 3u, 99u, 0xFFFFFFFFu}) {
    set_tesla_221_manual_mode(stored == 2 ? 2 : 0, false);
    EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  }
}

TEST(Tesla221ManualModePersist, AutoFullSettingClampsStoredValues) {
  EXPECT_EQ(normalize_tesla_221_auto_mode(0), 0);
  EXPECT_EQ(normalize_tesla_221_auto_mode(1), 0);
  EXPECT_EQ(normalize_tesla_221_auto_mode(2), 2);
  EXPECT_EQ(normalize_tesla_221_auto_mode(3), 0);
  EXPECT_EQ(normalize_tesla_221_auto_mode(UINT32_MAX), 0);
  tesla_221_auto_mode = 0;
}

class Tesla221ManualModeBootTest : public Tesla221AutoFullTest {
 protected:
  void TearDown() override {
    set_tesla_221_manual_mode(0, false);
    Tesla221AutoFullTest::TearDown();
  }

  // Simulated reboot: drop the pack and construct a new one, as setup_battery() does after the settings load.
  void Reboot() {
    delete pack_;
    pack_ = new TeslaBattery();
    pack_->setup();
  }
};

TEST_F(Tesla221ManualModeBootTest, SavedManualSelectionSeedsModeOnReboot) {
  for (uint8_t mode : {2, 0}) {
    ASSERT_TRUE(pack_->set_221_test_mode(mode));
    set_tesla_221_manual_mode(mode, true);
    Reboot();
    EXPECT_EQ(pack_->get_221_test_mode(), mode);
    pack_->update_values();
    EXPECT_EQ(pack_->get_221_commanded_mode(), mode);
  }
}

TEST_F(Tesla221ManualModeBootTest, SecondPackIsSeededToo) {
  set_tesla_221_manual_mode(2, false);
  TeslaBattery second(&datalayer.battery2, &datalayer_extended.tesla_2, can_config.battery);
  EXPECT_EQ(second.get_221_test_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, LegacyStoredAccessoryBootsAsDrive) {
  set_tesla_221_manual_mode(1u == 2 ? 2 : 0, false);
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
}

TEST_F(Tesla221ManualModeBootTest, ModelSXIsNotSeeded) {
  set_tesla_221_manual_mode(2, false);
  user_selected_battery_type = BatteryType::TeslaModelSX;
  TeslaBattery sx;
  EXPECT_EQ(sx.get_221_test_mode(), 0);
}

TEST_F(Tesla221ManualModeBootTest, AutoFullTransitionsDoNotChangeSavedManualMode) {
  set_tesla_221_manual_mode(0, true);  // user last picked Drive
  EnterAuto();                         // automation switches to Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  Step(10000, 20);  // >= 2 A charge: automation returns to Drive immediately
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);

  ASSERT_TRUE(pack_->set_221_test_mode(2));
  set_tesla_221_manual_mode(2, true);  // user last picked Conditioning
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, BootConditioningWithAutoFullOffStaysConditioning) {
  set_tesla_221_manual_mode(2, false);
  tesla_221_auto_mode = 0;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(5000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 30);  // full and idle, but automation is off
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221ManualModeBootTest, BootConditioningWithAutoFullConditioningStaysConditioning) {
  set_tesla_221_manual_mode(2, false);
  tesla_221_auto_mode = 2;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(5000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 60);  // full and idle: stays Conditioning (manual, not auto-active)
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 50, 10);  // >= 2 A charge does not return a manual Conditioning to Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, BootDriveWithAutoFullStillAutoSwitchesWhenFull) {
  set_tesla_221_manual_mode(0, false);
  tesla_221_auto_mode = 2;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 0, 181);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
}

}  // namespace
