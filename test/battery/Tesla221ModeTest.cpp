#include <gtest/gtest.h>

#include <vector>

#include "../../Software/src/battery/BATTERIES.h"
#include "../../Software/src/battery/TESLA-BATTERY.h"
#include "../../Software/src/datalayer/datalayer.h"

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
