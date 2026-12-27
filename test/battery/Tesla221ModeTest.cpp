#include <gtest/gtest.h>

#include <vector>

#include "../../Software/src/battery/BATTERIES.h"
#include "../../Software/src/battery/TESLA-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"
#include "../../Software/src/devboard/utils/events.h"

// Host tests for the Tesla Model 3/Y 0x221 (VCFRONT_LVPowerState) mode test: the web UI can select
// Drive or Accessory while the contactors are allowed to close, and the shutdown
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

  // vehiclePowerState sits in bits 5-6 of byte 0: 0 OFF, 1 ACCESSORY, 2 ACCESSORY, 3 DRIVE.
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

  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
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
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  ExpectAll(Transmit(200), 3);
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 2);

  // During shutdown: the setter never touches the commanded mode, whatever the gate does between calls.
  datalayer.system.info.equipment_stop_active = true;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  pack_->update_values();
  pack_->update_values();
  const uint8_t before = pack_->get_221_commanded_mode();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // Drive
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // Accessory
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
  ExpectAll(Transmit(200), 2);
}

TEST_F(Tesla221ModeTest, AccessoryFrameUsesAccessoryPayloadAndValidChecksum) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  std::vector<CAN_frame> cond = Transmit(200);
  ASSERT_GE(cond.size(), 2u);

  bool seen[2] = {false, false};
  uint8_t last_counter[2] = {0, 0};
  bool have_counter[2] = {false, false};
  for (const CAN_frame& f : cond) {
    const uint8_t mux = Mux(f);
    seen[mux] = true;
    EXPECT_EQ(f.data.u8[0], mux ? 0x41 : 0x40);
    EXPECT_EQ(PowerState(f), 2);  // VEHICLE_POWER_STATE_ACCESSORY
    // Payload matches the existing shutdown ACCESSORY frames, apart from the counter and checksum.
    const uint8_t mux0[] = {0x40, 0x55, 0x55, 0x05, 0x54, 0x51};
    const uint8_t mux1[] = {0x41, 0x05, 0x55, 0x55, 0x01, 0x00};
    const uint8_t* expect = mux ? mux1 : mux0;
    for (int i = 0; i <= 5; i++) {
      EXPECT_EQ(f.data.u8[i], expect[i]) << "byte " << i;
    }
    EXPECT_EQ(f.data.u8[6] & 0x0F, mux ? 0x04 : 0x05);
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

TEST_F(Tesla221ModeTest, EquipmentStopOverridesAccessory) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ExpectAll(Transmit(200), 2);

  datalayer.system.info.equipment_stop_active = true;
  // A mode change requested while stopped is stored but does not change what is sent.
  ASSERT_TRUE(pack_->set_221_test_mode(0));
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  // The three shutdown steps are chained ifs, so a step can hand over within the same update_values()
  // call. What matters: the shutdown sequence runs (ACCESSORY, then GOING_DOWN, then OFF), never the
  // selected Accessory.
  std::vector<uint8_t> seq;
  for (int i = 0; i < 9; i++) {
    pack_->update_values();
    const uint8_t mode = pack_->get_221_commanded_mode();
    EXPECT_NE(mode, 2) << "step " << i;  // never Accessory while stopped
    if (seq.empty() || seq.back() != mode) {
      seq.push_back(mode);
    }
    std::vector<CAN_frame> frames = Transmit(100);
    ASSERT_GE(frames.size(), 2u);
    for (const CAN_frame& f : frames) {
      EXPECT_NE(PowerState(f), 3) << "step " << i;  // shutdown never sends DRIVE
      EXPECT_TRUE(ChecksumValid(f));
    }
  }
  EXPECT_EQ(seq, (std::vector<uint8_t>{1, 3, 4}));
  EXPECT_EQ(pack_->get_221_test_mode(), 2);  // selection kept

  // Closing allowed again: the selected test mode (Accessory) comes back.
  datalayer.system.info.equipment_stop_active = false;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  ExpectAll(Transmit(200), 2);
}

TEST_F(Tesla221ModeTest, FaultAndInverterBlockOverrideAccessory) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));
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
  ExpectAll(Transmit(200), 2);

  datalayer.system.status.inverter_allows_contactor_closing = false;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  for (int i = 0; i < 3; i++) {
    pack_->update_values();
  }
  EXPECT_EQ(pack_->get_221_commanded_mode(), 3);  // GOING_DOWN
}

}  // namespace
// Accessory (manual or automatic) no longer blocks charging; the shutdown ACCESSORY step still does.
TEST_F(Tesla221ModeTest, ChargingStaysAllowedInAccessory) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;

  pack_->update_values();
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  const uint32_t discharge_W = datalayer.battery.status.max_discharge_power_W;

  ASSERT_TRUE(pack_->set_221_test_mode(2));
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_EQ(datalayer.battery.status.max_discharge_power_W, discharge_W);  // discharge untouched

  ASSERT_TRUE(pack_->set_221_test_mode(0));
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221ModeTest, ChargingStaysAllowedWhileBalancingInAccessory) {
  datalayer.battery.status.override_charge_power_W = 5000;
  const bool saved_balancing = datalayer.battery_settings.user_requests_balancing;
  datalayer.battery_settings.user_requests_balancing = true;
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  // Accessory does not zero charging; forced balancing still applies its own float power.
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, datalayer.battery_settings.balancing_float_power_W);
  EXPECT_GT(datalayer.battery.status.max_charge_power_W, 0u);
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

TEST_F(Tesla221ModeTest, ChargeLimitIsZeroDuringShutdownAccessoryWithAccessorySelected) {
  constexpr uint32_t kChargeW = 5000;
  datalayer.battery.status.override_charge_power_W = kChargeW;
  ASSERT_TRUE(pack_->set_221_test_mode(2));
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 2);

  datalayer.system.info.equipment_stop_active = true;
  pack_->update_values();
  ASSERT_EQ(pack_->get_221_commanded_mode(), 1);  // shutdown ACCESSORY
  EXPECT_TRUE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, 0u);
  datalayer.system.info.equipment_stop_active = false;
}

// Auto Accessory (setting T221FULL): at any SOC, switches 0x221 from Drive to Accessory after 3 min with
// |current| < 1 A. Returns to Drive immediately on |current| >= 2 A, after 30 min continuous BMS_balanceState == IDLE
// (setting done), or on fault, shutdown, forced balancing, or CAN loss. After done or a manual Drive, |current| >= 2 A
// re-arms entry.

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

  // Brings the pack to auto-active Accessory (setting 2) after 180 s rest.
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

TEST_F(Tesla221AutoFullTest, SwitchesToAccessoryAfter3MinAtRestAndKeepsChargingAllowed) {
  tesla_221_auto_mode = 2;
  Run(10000, 0, 180);  // t = 0..179 s, 50 % SOC
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");
  Step(10000, 0);  // t = 180 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_FALSE(pack_->get_221_charge_blocked());
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Accessory");
}

// Entry needs real SOC >= 70 %. Below that, rest current does not start auto Accessory.
// No isolation test yet: entry needs scaled SOC >= 99 %, regardless of real SOC.
TEST_F(Tesla221AutoFullTest, WithoutRecentIsolationTestEntersOnlyAt99PercentScaledSoc) {
  tesla_221_auto_mode = 2;
  Run(9000, 0, 240, 8000);  // real 80 %, scaled 90 %
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  Run(9900, 0, 181, 8000);  // scaled 99 %
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

static void SendBmsState(TeslaBattery* pack, uint8_t bms_state) {
  CAN_frame frame = {};
  frame.ID = 0x212;
  frame.DLC = 8;
  frame.data.u8[4] = bms_state & 0x0F;
  pack->handle_incoming_can_frame(frame);
}

// Isolation test within the last 4 h: entry needs real SOC >= 70 %.
TEST_F(Tesla221AutoFullTest, RecentIsolationTestEntersAt70PercentRealSoc) {
  tesla_221_auto_mode = 2;
  SendBmsState(pack_, 4);
  SendBmsState(pack_, 1);
  time_ms_ += (3 * 3600 + 59 * 60) * 1000ULL - 181 * 1000ULL;  // about 3 h 59 m ago when the dwell completes
  set_millis64(time_ms_);

  Run(7000, 0, 181, 7000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(7000, 25, 7000);
  ASSERT_EQ(pack_->get_221_test_mode(), 0);

  Run(9950, 0, 5, 6990);  // real 69.9 %, scaled 99.5 %, still within 4 h of the isolation test
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

// Isolation test 4 h or more ago: entry needs scaled SOC >= 99 % again.
TEST_F(Tesla221AutoFullTest, OldIsolationTestEntersOnlyAt99PercentScaledSoc) {
  tesla_221_auto_mode = 2;
  SendBmsState(pack_, 4);
  SendBmsState(pack_, 1);
  time_ms_ += (4 * 3600 + 60) * 1000ULL;  // 4 h 01 m after the test ended
  set_millis64(time_ms_);

  Run(8500, 0, 240, 8000);  // real 80 %, scaled 85 %
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  Run(9900, 0, 181, 8000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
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

// Immediate exit (0 s) on |current| >= 2.0 A symmetric (both discharge and charge); +/-1.9 A stays active.
TEST_F(Tesla221AutoFullTest, ImmediateExitAt2ASymmetricAndStaysAt1Point9A) {
  EnterAuto();
  Run(10000, 19, 30);  // +1.9 A charge: stays in Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, -19, 30);  // -1.9 A discharge: stays in Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);

  Step(10000, -20);  // -2.0 A discharge exits immediately and does NOT set done
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Waiting for rest");

  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  Step(10000, 20);  // +2.0 A charge also exits immediately
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
}

// BMS_balanceState == IDLE continuously for 30 min exits to Drive and sets done.
// BALANCING, VSH_TEST, invalid/unknown values, and unseen state reset the 30 min timer.
TEST_F(Tesla221AutoFullTest, BalanceStateIdleExitsAfter30MinAndResetsOnOtherStates) {
  EnterAuto();

  Run(10000, 0, 1900);  // unseen balance state never exits
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  for (uint8_t other : {1, 7, 12}) {  // BALANCING, unknown, VSH_TEST
    pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
    Run(10000, 0, 100);
    EXPECT_EQ(pack_->get_221_test_mode(), 2);
    pack_->handle_incoming_can_frame(AutoFullBalanceState(other));
    Step(10000, 0);
    EXPECT_EQ(pack_->get_221_test_mode(), 2);
  }

  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 1800);                                        // t = 0..1799 s
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 0);  // t = 1800 s
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

  // Done prevents re-entry while resting > 3 min.
  Run(10000, 0, 240);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");
}

// Done stays while |current| < 2.0 A, clears on >= 2.0 A in either direction, then re-enters after the next rest dwell.
TEST_F(Tesla221AutoFullTest, DoneStaysBelow2AAndReArmsOn2AEitherDirection) {
  for (int16_t rearm : {20, -20, 35, -35}) {
    tesla_221_auto_mode = 2;
    EnterAuto();
    pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
    Run(10000, 0, 1801);
    ASSERT_STREQ(pack_->get_221_auto_status_text(), "Done");

    Run(10000, 19, 60);
    Run(10000, -19, 60);
    Run(10000, 0, 240);
    EXPECT_EQ(pack_->get_221_test_mode(), 0) << "rearm " << rearm;
    EXPECT_STREQ(pack_->get_221_auto_status_text(), "Done");

    Step(10000, rearm);  // >= 2.0 A clears Done
    EXPECT_STRNE(pack_->get_221_auto_status_text(), "Done") << "rearm " << rearm;
    Run(10000, rearm, 200);
    EXPECT_EQ(pack_->get_221_test_mode(), 0);  // still >= 1 A, no entry
    Run(10000, 0, 180);
    EXPECT_EQ(pack_->get_221_test_mode(), 0);
    Step(10000, 0);
    EXPECT_EQ(pack_->get_221_test_mode(), 2) << "rearm " << rearm;

    // Reset for the next direction: leave Accessory and finish balancing.
    Step(10000, 25);
    ASSERT_EQ(pack_->get_221_test_mode(), 0);
    ASSERT_TRUE(pack_->set_221_test_mode(0));
    Step(10000, 25);
  }
}

// A SOC drop no longer exits Accessory.
TEST_F(Tesla221AutoFullTest, SocDropDoesNotExitAccessory) {
  // A drop below 70 % real SOC while auto Accessory is active does not exit it.
  EnterAuto();
  Run(2000, 0, 300, 2000);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, ManualDriveIsHeldUntil2ASeen) {
  EnterAuto();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive
  Run(10000, 0, 240);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 19, 30);
  Run(10000, -19, 30);
  Run(10000, 0, 240);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);  // < 2 A does not release the hold

  Step(10000, -20);  // >= 2 A discharge releases the hold
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, ManualAccessoryIsNotExitedByIdleOrCurrent) {
  tesla_221_auto_mode = 2;
  ASSERT_TRUE(pack_->set_221_test_mode(2));                   // manual Accessory
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));  // IDLE
  Run(10000, 0, 1900);                                        // > 30 min IDLE must not exit manual Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 60, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, -60, 10);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221AutoFullTest, FaultShutdownAndForcedBalancingGuardAndExit) {
  tesla_221_auto_mode = 2;
  datalayer.system.info.equipment_stop_active = true;
  Run(10000, 0, 200);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.info.equipment_stop_active = false;
  Run(10000, 0, 180);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);

  datalayer.system.status.system_status = FAULT;
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  datalayer.system.status.system_status = ACTIVE;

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

TEST_F(Tesla221AutoFullTest, ShutdownKeepsManuallySelectedAccessory) {
  ASSERT_TRUE(pack_->set_221_test_mode(2));  // manual, not automatic
  pack_->update_values();
  tesla_221_auto_mode = 2;
  datalayer.system.info.equipment_stop_active = true;
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);  // manual selection kept through shutdown
  datalayer.system.info.equipment_stop_active = false;
}

TEST_F(Tesla221AutoFullTest, CanLossClearsStateAndExitsAutoAccessory) {
  EnterAuto();
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(10000, 0, 60);

  // CAN loss: clears BMS_balanceState_seen, done and timers, and drops auto Accessory.
  datalayer.battery.status.CAN_battery_still_alive = 0;
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_FALSE(datalayer_extended.tesla.BMS_balanceState_seen);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Idle");
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  // CAN returns: at rest, auto Accessory enters again after 3 min.
  datalayer.battery.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
  Run(10000, 0, 181);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
}

TEST_F(Tesla221AutoFullTest, PerPackIsolation) {
  tesla_221_auto_mode = 2;
  datalayer.battery2.info.chemistry = battery_chemistry_enum::NCA;
  datalayer.battery2.status.override_charge_power_W = kChargeW;
  datalayer.battery2.status.CAN_battery_still_alive = CAN_STILL_ALIVE;
  TeslaBattery pack2(&datalayer.battery2, &datalayer_extended.tesla_2, can_config.battery);
  pack2.battery_index = 2;
  pack2.setup();

  for (int i = 0; i < 181; i++) {
    datalayer.battery.status.reported_soc = 10000;
    pack_->handle_incoming_can_frame(AutoFullRealSoc(10000));
    pack_->handle_incoming_can_frame(AutoFullCurrent(0));  // pack 1 at rest
    pack_->update_values();

    datalayer.battery2.status.reported_soc = 10000;
    pack2.handle_incoming_can_frame(AutoFullRealSoc(10000));
    pack2.handle_incoming_can_frame(AutoFullCurrent(30));  // pack 2 charging at 3 A
    pack2.update_values();

    time_ms_ += 1000;
    set_millis64(time_ms_);
  }

  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_STREQ(pack_->get_221_auto_status_text(), "Accessory");
  EXPECT_EQ(pack2.get_221_test_mode(), 0);
  EXPECT_STREQ(pack2.get_221_auto_status_text(), "Waiting for rest");
}

// Label next to the Accessory button.
TEST_F(Tesla221AutoFullTest, LabelShowsWaitingForCurrentAndCountdown) {
  tesla_221_auto_mode = 2;
  Run(10000, 10, 3);  // 1.0 A charge
  EXPECT_EQ(pack_->get_221_auto_label(), 2);
  Run(10000, -15, 3);  // 1.5 A discharge
  EXPECT_EQ(pack_->get_221_auto_label(), 2);

  Step(10000, 0);  // at rest: dwell countdown
  EXPECT_EQ(pack_->get_221_auto_label(), 1);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);
  Run(10000, 0, 180);
  ASSERT_EQ(pack_->get_221_test_mode(), 2);  // Accessory: hidden
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
}

TEST_F(Tesla221AutoFullTest, CountdownZeroWhenSettingOff) {
  Run(10000, 0, 10);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

TEST_F(Tesla221AutoFullTest, CountdownDecrementsWhileDwellRuns) {
  tesla_221_auto_mode = 2;
  Step(10000, 0);                                     // dwell starts at this update
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);  // Step() advanced the clock by 1 s afterwards

  Run(10000, 0, 106);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 73);
  time_ms_ += 500;  // between 1 Hz updates: rounds up to whole seconds
  set_millis64(time_ms_);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 73);
  time_ms_ += 500;
  set_millis64(time_ms_);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 72);

  Step(10000, 10);  // 1.0 A charge interrupts the dwell
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 2);

  Step(10000, 0);  // dwell restarts
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 179);
  Run(10000, 0, 179);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 1);
  Step(10000, 0);  // 180 s after the restart: Accessory enters
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_auto_countdown_s(), 0);
}

TEST_F(Tesla221AutoFullTest, LabelHiddenWhenDisabledDoneOverriddenOrShutdown) {
  Run(10000, 15, 3);  // setting off
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  tesla_221_auto_mode = 2;
  Step(10000, 15);
  ASSERT_EQ(pack_->get_221_auto_label(), 2);
  datalayer.system.status.system_status = FAULT;  // shutdown
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  datalayer.system.status.system_status = ACTIVE;
  datalayer.battery_settings.user_requests_balancing = true;  // forced balancing
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  datalayer.battery_settings.user_requests_balancing = false;
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_auto_label(), 2);

  ASSERT_TRUE(pack_->set_221_test_mode(2));  // manual Accessory
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

TEST_F(Tesla221AutoFullTest, LabelHiddenAfterManualDriveAndWhenDone) {
  EnterAuto();
  ASSERT_TRUE(pack_->set_221_test_mode(0));  // user clicks Drive: manual override
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);

  Step(10000, 25);  // re-arm
  EnterAuto();
  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(10000, 0, 1801);
  ASSERT_STREQ(pack_->get_221_auto_status_text(), "Done");
  Step(10000, 15);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
  Step(10000, 0);
  EXPECT_EQ(pack_->get_221_auto_label(), 0);
}

TEST_F(Tesla221AutoFullTest, AdvancedHtmlRendersAutoAccessoryStatusPerPack) {
  static char manufacture_date[] = "";
  datalayer_extended.tesla.battery_manufactureDate = manufacture_date;
  auto has_text = [&](const char* needle) {
    const String html = pack_->get_status_renderer().get_status_html();
    return std::string(html.c_str()).find(needle) != std::string::npos;
  };
  tesla_221_auto_mode = 2;
  Step(10000, 15);
  EXPECT_TRUE(has_text("Auto Accessory: Waiting for rest"));

  Run(10000, 0, 10);
  EXPECT_TRUE(has_text("Auto Accessory: Waiting for rest"));

  Run(10000, 0, 171);
  EXPECT_TRUE(has_text("Auto Accessory: Accessory"));

  pack_->handle_incoming_can_frame(AutoFullBalanceState(0));
  Run(10000, 0, 1801);
  EXPECT_TRUE(has_text("Auto Accessory: Done"));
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
  EnterAuto();                         // automation switches to Accessory
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
  Step(10000, 20);  // >= 2 A charge: automation returns to Drive immediately
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);

  ASSERT_TRUE(pack_->set_221_test_mode(2));
  set_tesla_221_manual_mode(2, true);  // user last picked Accessory
  pack_->update_values();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, BootAccessoryWithAutoFullOffStaysAccessory) {
  set_tesla_221_manual_mode(2, false);
  tesla_221_auto_mode = 0;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 30);  // full and idle, but automation is off
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_FALSE(pack_->get_221_charge_blocked());  // Accessory does not block charging
  EXPECT_EQ(datalayer.battery.status.max_charge_power_W, kChargeW);
}

TEST_F(Tesla221ManualModeBootTest, BootAccessoryWithAutoFullAccessoryStaysAccessory) {
  set_tesla_221_manual_mode(2, false);
  tesla_221_auto_mode = 2;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 30);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 0, 60);  // full and idle: stays Accessory (manual, not auto-active)
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  Run(10000, 50, 10);  // >= 2 A charge does not return a manual Accessory to Drive
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(pack_->get_221_commanded_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 2);
}

TEST_F(Tesla221ManualModeBootTest, BootDriveWithAutoFullStillAutoSwitchesAtRest) {
  set_tesla_221_manual_mode(0, false);
  tesla_221_auto_mode = 2;
  Reboot();
  EXPECT_EQ(pack_->get_221_test_mode(), 0);
  Run(10000, 0, 181);
  EXPECT_EQ(pack_->get_221_test_mode(), 2);
  EXPECT_EQ(get_tesla_221_manual_mode(), 0);
}

// 0x212 BMS_status: BMS_state is 4 bits at bit 32 (low nibble of byte 4).
// 4 = FEIM, the periodic isolation check.
TEST_F(Tesla221ModeTest, IsolationTestEventLogsEachFeimStart) {
  auto send_state = [&](uint8_t bms_state) {
    CAN_frame frame = {};
    frame.ID = 0x212;
    frame.DLC = 8;
    frame.data.u8[4] = bms_state & 0x0F;
    pack_->handle_incoming_can_frame(frame);
  };
  const EVENTS_STRUCT_TYPE* ev = get_event_pointer(EVENT_BMS_ISOLATION_TEST);
  ASSERT_NE(ev, nullptr);
  reset_all_events();
  EXPECT_EQ(get_event_level(EVENT_BMS_ISOLATION_TEST), EVENT_LEVEL_INFO);

  send_state(2);  // SUPPORT
  EXPECT_NE(ev->state, EVENT_STATE_ACTIVE);
  EXPECT_EQ(ev->occurences, 0);

  send_state(4);  // FEIM starts
  EXPECT_EQ(pack_->get_tesla_bms_state(), 4);
  EXPECT_EQ(ev->state, EVENT_STATE_ACTIVE);
  EXPECT_EQ(ev->occurences, 1);

  send_state(4);  // still FEIM: no extra count
  EXPECT_EQ(ev->occurences, 1);

  send_state(1);  // FEIM ends
  EXPECT_EQ(ev->state, EVENT_STATE_INACTIVE);

  send_state(4);  // next isolation test
  EXPECT_EQ(ev->state, EVENT_STATE_ACTIVE);
  EXPECT_EQ(ev->occurences, 2);
  reset_all_events();
}

// 0x212 byte 7: BMS_conditioningRequest is bit 56 (byte 7 bit 0), BMS_smStateRequest is bits 57-60.
TEST_F(Tesla221ModeTest, DecodesSmStateRequestAndConditioningRequest) {
  auto send = [&](uint8_t byte7, uint8_t bms_state) {
    CAN_frame frame = {};
    frame.ID = 0x212;
    frame.DLC = 8;
    frame.data.u8[4] = bms_state & 0x0F;
    frame.data.u8[7] = byte7;
    pack_->handle_incoming_can_frame(frame);
  };
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 0);
  EXPECT_FALSE(pack_->get_tesla_bms_conditioning_request());

  send(0x00, 1);  // request STANDBY, conditioning No
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 0);
  EXPECT_FALSE(pack_->get_tesla_bms_conditioning_request());
  EXPECT_EQ(pack_->get_tesla_bms_state(), 1);

  send(0x01, 1);  // conditioning Yes, request STANDBY
  EXPECT_TRUE(pack_->get_tesla_bms_conditioning_request());
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 0);

  send(uint8_t(4 << 1), 2);  // request FEIM, conditioning No
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 4);
  EXPECT_FALSE(pack_->get_tesla_bms_conditioning_request());
  EXPECT_EQ(pack_->get_tesla_bms_state(), 2);

  send(uint8_t((2 << 1) | 1), 2);  // request SUPPORT, conditioning Yes
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 2);
  EXPECT_TRUE(pack_->get_tesla_bms_conditioning_request());

  send(uint8_t((1 << 1) | 0xE0), 2);  // bits 61-63 set: request DRIVE, conditioning No
  EXPECT_EQ(pack_->get_tesla_bms_sm_state_request(), 1);
  EXPECT_FALSE(pack_->get_tesla_bms_conditioning_request());
}

TEST_F(Tesla221ModeTest, LastIsolationTestLabelTracksFeim) {
  auto send_state = [&](uint8_t bms_state) {
    CAN_frame frame = {};
    frame.ID = 0x212;
    frame.DLC = 8;
    frame.data.u8[4] = bms_state & 0x0F;
    pack_->handle_incoming_can_frame(frame);
  };
  EXPECT_FALSE(pack_->iso_test_has_been_seen());
  EXPECT_FALSE(pack_->iso_test_is_active());
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "None");

  send_state(2);
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "None");

  send_state(4);
  EXPECT_TRUE(pack_->iso_test_has_been_seen());
  EXPECT_TRUE(pack_->iso_test_is_active());
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "Running");

  const uint64_t during = 1000000;
  set_millis64(during + 30000);
  send_state(4);  // still running: end time follows the test
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "Running");

  set_millis64(during + 40000);
  send_state(1);  // FEIM ends
  EXPECT_TRUE(pack_->iso_test_has_been_seen());
  EXPECT_FALSE(pack_->iso_test_is_active());
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "0s ago");

  set_millis64(during + 40000 + 45000);
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "45s ago");

  set_millis64(during + 40000 + 12 * 60000);
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "12m ago");

  set_millis64(during + 40000 + (2 * 3600 + 15 * 60) * 1000ULL);
  EXPECT_STREQ(pack_->get_tesla_last_iso_test_label().c_str(), "2h 15m ago");
}

}  // namespace
