#include <gtest/gtest.h>

#include <Arduino.h>  // Emul: set_millis64(), get_pin_writes()

#include "../Software/src/communication/contactorcontrol/comm_contactorcontrol.h"
#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/devboard/hal/hal.h"
#include "../Software/src/devboard/hal/hw_lilygo.h"
#include "../Software/src/devboard/utils/events.h"

// The safety relay heartbeat toggles its pin only while the emulator is healthy, and holds it low otherwise.

namespace {
constexpr gpio_num_t kHeartbeatPin = GPIO_NUM_36;  // Any pin the host LilyGo HAL does not otherwise use

// The host LilyGo HAL has no heartbeat pin, so give it one
class HeartbeatTestHal : public LilyGoHal {
 public:
  virtual gpio_num_t SAFETY_HEARTBEAT_PIN() { return kHeartbeatPin; }
};
}  // namespace

TEST(SafetyHeartbeatTest, StateFollowsEveryCondition) {
  EXPECT_EQ(heartbeat_state(false, true, false, true), HeartbeatState::HEARTBEAT_DISABLED);
  EXPECT_EQ(heartbeat_state(true, false, false, true), HeartbeatState::HEARTBEAT_BOOTING);
  EXPECT_EQ(heartbeat_state(true, true, true, true), HeartbeatState::HEARTBEAT_FAULT);
  EXPECT_EQ(heartbeat_state(true, true, false, false), HeartbeatState::HEARTBEAT_CONTACTORS_NOT_ALLOWED);
  EXPECT_EQ(heartbeat_state(true, true, false, true), HeartbeatState::HEARTBEAT_RUNNING);
}

class SafetyHeartbeatPinTest : public ::testing::Test {
 protected:
  void SetUp() override {
    datalayer = DataLayer();
    init_events();  // Event levels are only assigned here
    reset_all_events();
    esp32hal = new HeartbeatTestHal();
    set_millis64(10000);  // Past BOOTUP_TIME
    safety_heartbeat_enabled = true;
    clear_pin_writes();
  }

  void TearDown() override {
    safety_heartbeat_enabled = false;
    delete esp32hal;
    init_hal();
    reset_all_events();
    set_millis64(0);
  }

  // Number of level changes over n 10 ms calls, starting from the level the pin had before them
  static int toggles_over(int n) {
    uint8_t before = last_level();
    clear_pin_writes();
    for (int i = 0; i < n; i++) {
      handle_safety_heartbeat();
    }
    int toggles = 0;
    uint8_t last = before;
    for (const auto& w : get_pin_writes()) {
      if (w.pin == kHeartbeatPin && w.value != last) {
        toggles++;
      }
      if (w.pin == kHeartbeatPin) {
        last = w.value;
      }
    }
    return toggles;
  }

  static uint8_t last_level() {
    uint8_t level = LOW;  // init_safety_heartbeat() drives the pin low
    for (const auto& w : get_pin_writes()) {
      if (w.pin == kHeartbeatPin) {
        level = w.value;
      }
    }
    return level;
  }
};

TEST_F(SafetyHeartbeatPinTest, TogglesEveryCallWhileHealthy) {
  init_safety_heartbeat();
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_BOOTING);
  EXPECT_EQ(toggles_over(10), 10);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_RUNNING);
}

TEST_F(SafetyHeartbeatPinTest, HeldLowWhenNotHealthy) {
  init_safety_heartbeat();
  EXPECT_EQ(toggles_over(3), 3);

  datalayer.system.status.system_status = FAULT;
  toggles_over(2);
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_EQ(last_level(), LOW);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_FAULT);

  datalayer.system.status.system_status = ACTIVE;
  datalayer.system.status.inverter_allows_contactor_closing = false;
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_EQ(last_level(), LOW);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_CONTACTORS_NOT_ALLOWED);

  datalayer.system.status.inverter_allows_contactor_closing = true;
  EXPECT_GT(toggles_over(10), 0);
}

TEST_F(SafetyHeartbeatPinTest, HeldLowBeforeBootFinished) {
  set_millis64(10);
  init_safety_heartbeat();
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_BOOTING);
}

TEST_F(SafetyHeartbeatPinTest, SettingOffLeavesPinAlone) {
  safety_heartbeat_enabled = false;
  init_safety_heartbeat();
  handle_safety_heartbeat();
  EXPECT_TRUE(get_pin_writes().empty());
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_DISABLED);
}

TEST_F(SafetyHeartbeatPinTest, HeldLowOnEquipmentStop) {
  init_safety_heartbeat();
  EXPECT_EQ(toggles_over(3), 3);

  datalayer.system.info.equipment_stop_active = true;
  toggles_over(2);
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_EQ(last_level(), LOW);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_CONTACTORS_NOT_ALLOWED);

  datalayer.system.info.equipment_stop_active = false;
  EXPECT_EQ(toggles_over(10), 10);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_RUNNING);
}

TEST_F(SafetyHeartbeatPinTest, HeldLowOnErrorLevelEvent) {
  init_safety_heartbeat();
  EXPECT_EQ(toggles_over(3), 3);

  set_event(EVENT_TASK_OVERRUN, 0);  // Not an error: heartbeat keeps running
  EXPECT_EQ(toggles_over(10), 10);

  set_event(EVENT_GPIO_CONFLICT, 0);  // Error level
  ASSERT_EQ(get_event_level(), EVENT_LEVEL_ERROR);
  toggles_over(2);
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_EQ(last_level(), LOW);
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_FAULT);
}

TEST_F(SafetyHeartbeatPinTest, InitDrivesPinLow) {
  init_safety_heartbeat();
  bool saw_init_low = false;
  for (const auto& w : get_pin_writes()) {
    if (w.pin == kHeartbeatPin) {
      EXPECT_EQ(w.value, LOW);
      saw_init_low = true;
    }
  }
  EXPECT_TRUE(saw_init_low);
}

TEST_F(SafetyHeartbeatPinTest, StaysOffWhenPinAlreadyClaimed) {
  ASSERT_TRUE(esp32hal->alloc_pins("Other function", kHeartbeatPin));
  init_safety_heartbeat();
  clear_pin_writes();
  EXPECT_EQ(toggles_over(10), 0);
  EXPECT_TRUE(get_pin_writes().empty());
  EXPECT_EQ(safety_heartbeat_state(), HeartbeatState::HEARTBEAT_DISABLED);
}

TEST(SafetyHeartbeatTest, NoPinOnHostLilyGoBoard) {
  LilyGoHal hal;
  EXPECT_EQ(hal.SAFETY_HEARTBEAT_PIN(), GPIO_NUM_NC);
}
