#include <gtest/gtest.h>

#include <vector>

#include "../../Software/src/battery/BATTERIES.h"
#include "../../Software/src/battery/TESLA-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/devboard/utils/events.h"

// Host tests for the Tesla Model 3/Y 0x221 (VCFRONT_LVPowerState) mode test: the web UI can select
// Drive, Accessory or Conditioning while the contactors are allowed to close, and the shutdown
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
    set_tesla_221_disable_charge_in_non_drive(true);
    pack_ = new TeslaBattery();
    pack_->setup();
    now_ = 0;
  }

  void TearDown() override {
    delete pack_;
    user_selected_battery_type = saved_type_;
    set_tesla_221_disable_charge_in_non_drive(true);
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

  ASSERT_TRUE(pack_->set_221_test_mode(1));  // Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  ExpectAll(Transmit(200), 2);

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

  ASSERT_TRUE(pack_->set_221_test_mode(1));  // Accessory
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 1);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);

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
  ASSERT_TRUE(pack_->set_221_test_mode(1));
  pack_->update_values();
  ExpectAll(Transmit(200), 2);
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
  ASSERT_TRUE(pack_->set_221_test_mode(1));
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

TEST_F(Tesla221ModeTest, FaultAndInverterBlockOverrideAccessory) {
  ASSERT_TRUE(pack_->set_221_test_mode(1));
  pack_->update_values();
  ExpectAll(Transmit(200), 2);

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
// 0 A charge limit guardrail: no charging while Accessory or Conditioning is selected or commanded on 0x221.
TEST_F(Tesla221ModeTest, ChargeLimitIsZeroInAccessoryAndConditioningAndRestoredInDrive) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;

  // Boot default is Drive: normal charging.
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  const uint32_t discharge_W = datalayer.battery.status.max_discharge_power_W;

  // Selected Accessory: charging stops right away, before the mode is commanded.
  ASSERT_TRUE(pack_->set_221_test_mode(1));
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 1);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);  // discharge untouched

  // Selected Conditioning.
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);

  // Back to Drive: still commanded Conditioning until the next update_values(), so charging stays off ...
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 2);
  // ... and is restored once Drive is commanded.
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);
}

TEST_F(Tesla221ModeTest, ChargeLimitStaysZeroWhileBalancingInAccessory) {
  datalayer.battery.status.override_charge_power_W = 5000;
  const bool saved_balancing = datalayer.battery_settings.user_requests_balancing;
  datalayer.battery_settings.user_requests_balancing = true;
  ASSERT_TRUE(pack_->set_221_test_mode(1));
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
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);

  datalayer.system.info.equipment_stop_active = false;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

// Auto full mode (setting T221FULL): switches the 0x221 mode test from Drive to Accessory or Conditioning after
// 10 s with |current| < 1 A once the pack is full (100 % real SOC, or top cell >= 3550 mV LFP / 4150 mV NMC/NCA),
// and back to Drive on >= 3 A charge or discharge for 5 s, a 2 % real SOC drop from entry, or shutdown.

void set_millis64(uint64_t time);

namespace {

// 0x132: voltage in centivolts, current as a signed 16-bit word in deciamperes (negative = discharge).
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

class Tesla221AutoFullTest : public ::testing::Test {
 protected:
  void SetUp() override {
    saved_type_ = user_selected_battery_type;
    user_selected_battery_type = BatteryType::TeslaModel3Y;
    datalayer.system.status.inverter_allows_contactor_closing = true;
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.info.equipment_stop_active = false;
    datalayer.battery.status.override_charge_power_W = kChargeW;
    set_tesla_221_auto_mode(0, false);
    set_tesla_221_disable_charge_in_non_drive(true);
    saved_chemistry_ = datalayer.battery.info.chemistry;
    datalayer.battery.info.chemistry = battery_chemistry_enum::NCA;
    time_ms_ = 1000000;
    set_millis64(time_ms_);
    pack_ = new TeslaBattery();
    pack_->setup();
  }

  void TearDown() override {
    set_tesla_221_auto_mode(0, false);
    set_tesla_221_disable_charge_in_non_drive(true);
    delete pack_;
    user_selected_battery_type = saved_type_;
    datalayer.battery.status.reported_soc = 0;
    datalayer.battery.info.chemistry = saved_chemistry_;
    datalayer.system.info.equipment_stop_active = false;
    datalayer.system.status.system_status = ACTIVE;
    datalayer.system.status.inverter_allows_contactor_closing = true;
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

  // Brings the pack to auto-active Accessory (setting 1) or Conditioning (setting 2).
  void EnterAuto(uint8_t setting) {
    set_tesla_221_auto_mode(setting, false);
    Run(10000, 0, 11);
    ASSERT_EQ(pack_->get_221_test_mode(), setting);
  }

  static constexpr uint32_t kChargeW = 5000;
  TeslaBattery* pack_ = nullptr;
  BatteryType saved_type_ = BatteryType::None;
  uint64_t time_ms_ = 0;
  int cell_max_mV_ = -1;  // >= 0: send a 0x332 mux 1 frame with this max cell voltage before each update
  battery_chemistry_enum saved_chemistry_ = battery_chemistry_enum::NCA;
};

TEST_F(Tesla221AutoFullTest, DefaultOffNeverAutoSwitches) {
  EXPECT_EQ(get_tesla_221_auto_mode(), 0);
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, SwitchesToAccessoryAfter10sAndBlocksCharging) {
  set_tesla_221_auto_mode(1, false);
  Run(10000, 9, 10);  // 0.9 A charge, t = 0 .. 9 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, -9);  // 0.9 A discharge, t = 10 s
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, SwitchesToConditioningAfter10sAndBlocksCharging) {
  set_tesla_221_auto_mode(2, false);
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, DwellResetsWhenCurrentReaches1A) {
  set_tesla_221_auto_mode(1, false);
  Run(10000, 0, 6);
  Step(10000, 9);   // 0.9 A charge: below 1 A, dwell continues
  Step(10000, 10);  // 1.0 A charge: resets the dwell
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);  // 10 s after the reset
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

TEST_F(Tesla221AutoFullTest, DwellResetsWhenSocDropsBelow100) {
  set_tesla_221_auto_mode(2, false);
  Run(10000, 0, 6);
  Step(9999, 0);
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, ReturnsToDriveAfter5sOfDischarge) {
  EnterAuto(1);
  Run(10000, -30, 5);  // 3.0 A discharge for 0 .. 4 s
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  Step(10000, -60);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, -60);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221AutoFullTest, DischargeDwellRestartsWhenDischargeStops) {
  EnterAuto(2);
  Run(10000, -60, 3);
  Step(10000, -29);  // below 3 A discharge: restarts the 5 s
  Run(10000, -60, 5);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, -60);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, ReturnsToDriveOn2PercentRealSocDropFromEntry) {
  EnterAuto(1);   // entered at 100.00 % real SOC
  Step(9810, 0);  // 1.90 % below entry (real SOC arrives in 0.1 % steps)
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  Step(9800, 0);  // exactly 2.00 % below entry
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, ManualDriveAtFullIsHeldUntilBelow98Percent) {
  EnterAuto(1);
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive
  Run(10000, 0, 120);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(9850, 0, 120);  // still >= 98 %
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9799, 0);  // released
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

TEST_F(Tesla221AutoFullTest, TogglingSettingReleasesManualDriveHold) {
  EnterAuto(1);
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  Run(10000, 0, 90);
  ASSERT_EQ(pack_->get_221_test_mode(), 0);
  set_tesla_221_auto_mode(0, false);
  Step(10000, 0);
  set_tesla_221_auto_mode(1, false);
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

TEST_F(Tesla221AutoFullTest, DisablingSettingWhileAutoActiveReturnsToDrive) {
  EnterAuto(2);
  set_tesla_221_auto_mode(0, false);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  Run(10000, 0, 120);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, ChangingSettingWhileAutoActiveSwitchesImmediately) {
  EnterAuto(1);
  set_tesla_221_auto_mode(2, false);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  set_tesla_221_auto_mode(1, false);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, ManualAccessoryClickEndsAutoControl) {
  EnterAuto(1);
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // user picks Conditioning
  Step(10000, -80);
  Run(10000, -80, 10);  // discharge would have returned auto mode to Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, ShutdownSuppressesAutoSwitch) {
  set_tesla_221_auto_mode(1, false);
  datalayer.system.info.equipment_stop_active = true;
  Run(10000, 0, 120);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.info.equipment_stop_active = false;
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);

  // The inverter blocking contactor closing suppresses it too.
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  Step(9799, 0);
  datalayer.system.status.inverter_allows_contactor_closing = false;
  Run(10000, 0, 120);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.status.inverter_allows_contactor_closing = true;
}

TEST_F(Tesla221AutoFullTest, ShutdownWhileAutoActiveReturnsToDriveAndNeedsFreshDwell) {
  EnterAuto(1);
  datalayer.system.info.equipment_stop_active = true;
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);  // automatic Accessory dropped
  Run(10000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);

  // Contactors allowed again: still full and idle, but a fresh 10 s dwell is needed.
  datalayer.system.info.equipment_stop_active = false;
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, ShutdownKeepsManuallySelectedAccessory) {
  ASSERT_TRUE(pack_->set_221_test_mode(1));  // manual, not automatic
  pack_->update_values();
  set_tesla_221_auto_mode(1, false);
  datalayer.system.info.equipment_stop_active = true;
  Step(9900, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);  // manual selection kept through shutdown
  datalayer.system.info.equipment_stop_active = false;
}

TEST_F(Tesla221AutoFullTest, ModelSXIsNotAffected) {
  user_selected_battery_type = BatteryType::TeslaModelSX;
  TeslaBattery sx;
  sx.setup();
  set_tesla_221_auto_mode(1, false);
  for (int i = 0; i < 120; i++) {
    datalayer.battery.status.reported_soc = 10000;
    sx.update_values();
    time_ms_ += 1000;
    set_millis64(time_ms_);
  }
  EXPECT_EQ(sx.get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, DwellSurvivesMillisWraparound) {
  time_ms_ = 0xFFFFFFFFull - 5000;  // the 10 s dwell crosses the millis wraparound
  set_millis64(time_ms_);
  set_tesla_221_auto_mode(1, false);
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

// Scaled SOC at 100 % while the real SOC is below 100 % (SOC scaling upper bound below 100 %): no auto full mode.
TEST_F(Tesla221AutoFullTest, ScaledFullWithRealSocBelow100DoesNotSwitch) {
  set_tesla_221_auto_mode(2, false);
  Run(10000, 0, 120, 9890);  // 100.00 % scaled, 98.90 % real
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.real_soc, 9890);

  // Real SOC reaching 100 % starts the dwell.
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// The real SOC dropping below 100 % during the dwell restarts it, even while the scaled SOC stays at 100 %.
TEST_F(Tesla221AutoFullTest, DwellResetsWhenRealSocDropsBelow100) {
  set_tesla_221_auto_mode(1, false);
  Run(10000, 0, 6);
  Step(10000, 0, 9990);
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

// Entry needs |current| < 1.0 A for the whole 10 s dwell.
TEST_F(Tesla221AutoFullTest, EntryNeedsCurrentBelow1A) {
  set_tesla_221_auto_mode(2, false);
  Run(10000, 10, 120);  // 1.0 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 15, 120);  // 1.5 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, -10, 120);  // 1.0 A discharge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 9, 10);  // 0.9 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 9);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// LFP: top cell >= 3550 mV counts as full even below 100 % real SOC.
TEST_F(Tesla221AutoFullTest, LfpTopCell3550mVEntersBelowFullRealSoc) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  set_tesla_221_auto_mode(2, false);
  cell_max_mV_ = 3548;
  Run(9500, 0, 120, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3550;
  Run(9500, 0, 10, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// NMC/NCA: top cell threshold is 4150 mV; 3550 mV is not full for NMC.
TEST_F(Tesla221AutoFullTest, NmcTopCell4150mVEntersBelowFullRealSoc) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::NCA;
  set_tesla_221_auto_mode(1, false);
  cell_max_mV_ = 3560;
  Run(9500, 0, 120, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 4148;
  Run(9500, 0, 120, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 4150;
  Run(9500, 0, 10, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
}

// 100 % real SOC still counts as full when the top cell is below the threshold. Scaled SOC is not required.
TEST_F(Tesla221AutoFullTest, RealSoc100EntersWithTopCellBelowThreshold) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  set_tesla_221_auto_mode(2, false);
  cell_max_mV_ = 3500;
  Run(9000, 0, 10, 10000);  // 90 % scaled, 100 % real
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9000, 0, 10000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Imbalanced LFP pack: enters at 95 % real SOC with the top cell at 3560 mV and does not exit right away.
TEST_F(Tesla221AutoFullTest, ImbalancedLfpEntersAndStaysActive) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  set_tesla_221_auto_mode(2, false);
  cell_max_mV_ = 3560;
  Run(9500, 0, 10, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(9500, 0, 600, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(9310, 0, 600, 9310);  // 1.90 % below entry: still active
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  Step(9300, 0, 9300);  // 2.00 % below entry
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

// Without any 0x332 cell voltage frame the top cell is unknown: no top-cell trigger, even for LFP.
TEST_F(Tesla221AutoFullTest, NoTopCellTriggerBeforeFirstCellVoltageFrame) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  set_tesla_221_auto_mode(2, false);
  datalayer.battery.status.cell_max_voltage_mV = 3700;  // datalayer default before any frame
  Run(9500, 0, 120, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

// Manual Drive while full (top cell high, real SOC below 98 %) holds off until real SOC < 98 % AND the top cell
// is below threshold - 50 mV.
TEST_F(Tesla221AutoFullTest, ManualDriveHoldReleasesOnlyWhenSocAndTopCellBothLow) {
  datalayer.battery.info.chemistry = battery_chemistry_enum::LFP;
  set_tesla_221_auto_mode(2, false);
  cell_max_mV_ = 3560;
  Run(9500, 0, 11, 9500);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive while full
  Run(9500, 0, 60, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3560;
  Run(9700, 0, 60, 9700);  // real SOC < 98 %, top cell still high: hold stays
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3490;
  Run(9850, 0, 60, 9850);  // top cell low, real SOC >= 98 %: hold stays
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3500;  // threshold - 50 mV: not below it
  Run(9700, 0, 60, 9700);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  cell_max_mV_ = 3498;  // below threshold - 50 mV and real SOC < 98 %: released
  Run(9700, 0, 30, 9700);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);  // not full any more, so no re-entry
  cell_max_mV_ = 3560;
  Run(9500, 0, 10, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(9500, 0, 9500);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

// Session-only testing toggle "Disable charging in ACCESSORY / CONDITIONING" (default on, not persisted).
TEST_F(Tesla221ModeTest, DisableChargeToggleDefaultsToOn) {
  EXPECT_TRUE(get_tesla_221_disable_charge_in_non_drive());
}

TEST_F(Tesla221ModeTest, ChargeToggleOffKeepsNormalChargeLimitInAccessoryAndConditioning) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;
  set_tesla_221_disable_charge_in_non_drive(false);

  ASSERT_TRUE(pack_->set_221_test_mode(1));
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 1);  // mode still reported for the card note
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  const uint32_t discharge_W = datalayer.battery.status.max_discharge_power_W;

  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);

  // Toggling back on re-enables the 0 W block in the same mode.
  set_tesla_221_disable_charge_in_non_drive(true);
  pack_->update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  set_tesla_221_disable_charge_in_non_drive(false);
  pack_->update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);

  // Drive is unaffected by the toggle.
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  set_tesla_221_disable_charge_in_non_drive(true);
  pack_->update_values();
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221ModeTest, ChargeToggleOffKeepsNormalChargeLimitDuringShutdownAccessory) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;
  set_tesla_221_disable_charge_in_non_drive(false);
  pack_->update_values();

  datalayer.system.info.equipment_stop_active = true;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  datalayer.system.info.equipment_stop_active = false;
}

TEST_F(Tesla221AutoFullTest, ChargeToggleOffAlsoAppliesToAutoEnteredMode) {
  set_tesla_221_disable_charge_in_non_drive(false);
  EnterAuto(1);
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 1);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  set_tesla_221_disable_charge_in_non_drive(true);
  Step(10000, 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221AutoFullTest, ReturnsToDriveAfter5sOfCharge) {
  EnterAuto(2);
  Run(10000, 30, 5);  // 3.0 A charge for 0 .. 4 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 40);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 40);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221AutoFullTest, StaysActiveBelow3AInEitherDirection) {
  EnterAuto(1);
  Run(10000, 29, 30);  // 2.9 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  Run(10000, -29, 30);  // 2.9 A discharge
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);
}

TEST_F(Tesla221AutoFullTest, CurrentExitDwellRestartsWhenCurrentDropsBelow3A) {
  EnterAuto(1);
  Run(10000, 50, 3);
  Step(10000, 29);
  Run(10000, 50, 5);
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  Step(10000, 50);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
}

TEST_F(Tesla221AutoFullTest, ManualAccessoryAndConditioningDoNotReturnOnCurrent) {
  set_tesla_221_auto_mode(1, false);
  ASSERT_TRUE(pack_->set_221_test_mode(1));  // manual Accessory
  Run(10000, 60, 20);                        // >= 3 A charge
  EXPECT_EQ(pack_->get_221_test_mode(), 1);
  Run(10000, -60, 20);  // >= 3 A discharge
  EXPECT_EQ(pack_->get_221_test_mode(), 1);

  set_tesla_221_auto_mode(2, false);
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // manual Conditioning
  Run(10000, 60, 20);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, -60, 20);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
}

// Persisted manual 0x221 mode (setting T221MODE): the last manual /tesla221Mode selection seeds test_221_mode
// when the Tesla packs are constructed at boot. NVS itself is not available in host tests, so these tests drive
// the RAM side of the same helpers comm_nvm.cpp (load, with the > 2 fallback) and /tesla221Mode (save) use.

TEST(Tesla221ManualModePersist, DefaultIsDriveAndInvalidValuesAreIgnored) {
  set_tesla_221_manual_mode(0, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  set_tesla_221_manual_mode(2, false);
  set_tesla_221_manual_mode(3, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
  set_tesla_221_manual_mode(99, false);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
  // comm_nvm.cpp loads: value <= 2 ? value : 0, so a stored 3 or 99 boots as Drive.
  for (uint32_t stored : {3u, 99u, 0xFFFFFFFFu}) {
    set_tesla_221_manual_mode(stored <= 2 ? (uint8_t)stored : 0, false);
    EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  }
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
  for (uint8_t mode : {2, 1, 0}) {
    // What the /tesla221Mode handler does for a manual click (the NVS write is skipped in host tests).
    ASSERT_TRUE(pack_->set_221_test_mode(mode));
    set_tesla_221_manual_mode(mode, true);
    Reboot();
    EXPECT_EQ(pack_->get_221_test_mode(), mode);
    pack_->update_values();
    EXPECT_EQ(pack_->get_221_commanded_mode(), mode);
  }
}

TEST_F(Tesla221ManualModeBootTest, SecondPackIsSeededToo) {
  set_tesla_221_manual_mode(1, false);
  TeslaBattery second(&datalayer.battery2, &datalayer_extended.tesla_2, can_config.battery);
  EXPECT_EQ(second.get_221_test_mode(), 1);
}

TEST_F(Tesla221ManualModeBootTest, ModelSXIsNotSeeded) {
  set_tesla_221_manual_mode(2, false);
  user_selected_battery_type = BatteryType::TeslaModelSX;
  TeslaBattery sx;
  EXPECT_EQ(sx.get_221_test_mode(), 0);
}

TEST_F(Tesla221ManualModeBootTest, AutoFullTransitionsDoNotChangeSavedManualMode) {
  // Pack starts in Drive (saved manual Drive); no click, so no manual Drive hold-off.
  set_tesla_221_manual_mode(0, true);  // user last picked Drive
  EnterAuto(2);                        // automation switches to Conditioning
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  Run(10000, 50, 6);  // >= 3 A for 5 s: automation returns to Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);

  set_tesla_221_manual_mode(1, true);  // user last picked Accessory
  EnterAuto(2);
  set_tesla_221_auto_mode(0, false);  // automation turned off: returns to Drive
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(get_tesla_221_manual_mode(), 1);
}

TEST_F(Tesla221ManualModeBootTest, BootConditioningWithAutoFullOffStaysConditioning) {
  set_tesla_221_manual_mode(2, false);
  set_tesla_221_auto_mode(0, false);
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(5000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 30);  // full and idle, but automation is off
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_TRUE(get_tesla_221_disable_charge_in_non_drive());
  EXPECT_EQ(pack_->get_221_charge_block_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
}

TEST_F(Tesla221ManualModeBootTest, BootConditioningWithAutoFullConditioningStaysConditioning) {
  set_tesla_221_manual_mode(2, false);
  set_tesla_221_auto_mode(2, false);
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(5000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 60);  // full and idle: stays Conditioning (manual, not auto-active)
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 50, 10);  // >= 3 A charge does not return a manual Conditioning to Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, BootDriveWithAutoFullStillAutoSwitchesWhenFull) {
  set_tesla_221_manual_mode(0, false);
  set_tesla_221_auto_mode(2, false);
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 0, 11);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
}

}  // namespace
