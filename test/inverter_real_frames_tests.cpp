#include <Arduino.h>
#include <HardwareSerial.h>
#include <gtest/gtest.h>

#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/devboard/safety/safety.h"
#include "../Software/src/devboard/utils/events.h"
#include "../Software/src/inverter/INVERTERS.h"
#include "../Software/src/inverter/PYLON-LV-RS485.h"
#include "../Software/src/inverter/SOFAR-CAN.h"
#include "../Software/src/inverter/VCU-CAN.h"

// Only the inverter's own frames count as the inverter being there.

extern bool inverter_detected;

namespace {

TEST(InverterRealFramesTests, SofarCountsOnlyTheInvertersOwnInquiries) {
  inverter_detected = false;
  set_millis64(10000);
  user_selected_inverter_protocol = InverterProtocolType::Sofar;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);

  // update_values() feeds the shared counter without any frame, so detection fires on it alone
  inverter->update_values();
  datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE;
  inverter_detected = true;
  EXPECT_FALSE(inverter_is_alive()) << "no inquiry from the inverter yet";

  CAN_frame inquiry = {.FD = false, .ext_ID = true, .DLC = 8, .ID = 0x605, .data = {}};
  static_cast<SofarInverter*>(inverter)->map_can_frame_to_variable(inquiry);
  EXPECT_TRUE(inverter_is_alive());

  set_millis64(10000 + 121000);  // Past the 120 s the inquiries refresh the counter for
  EXPECT_FALSE(inverter_is_alive());
  set_millis64(0);
  inverter_detected = false;
}

TEST(InverterRealFramesTests, VcuCountsOnlyTheVcusOwnFrames) {
  inverter_detected = false;
  set_millis64(10000);
  user_selected_inverter_protocol = InverterProtocolType::VCU;
  setup_inverter();
  ASSERT_NE(inverter, nullptr);

  inverter->update_values();  // Feeds CAN_STILL_ALIVE - 1 every second, without a frame
  inverter_detected = true;
  EXPECT_FALSE(inverter_is_alive());

  CAN_frame frame = {.FD = false, .ext_ID = false, .DLC = 8, .ID = 0x1F2, .data = {}};
  static_cast<VCUInverter*>(inverter)->map_can_frame_to_variable(frame);
  EXPECT_TRUE(inverter_is_alive());

  set_millis64(10000 + 61000);
  datalayer.system.status.CAN_inverter_still_alive = CAN_STILL_ALIVE - 1;  // Still fed
  EXPECT_FALSE(inverter_is_alive());
  set_millis64(0);
  inverter_detected = false;
}

TEST(InverterRealFramesTests, PylonLvRs485CountsOnlyWholeRequests) {
  PylonLV485InverterProtocol pylon;
  Serial2.rx_buffer = "~20\r";  // A fragment or line noise
  pylon.receive();
  EXPECT_FALSE(pylon.heard_from_inverter());

  Serial2.rx_buffer = "~200246630000FDA9\r";  // A whole request
  pylon.receive();
  EXPECT_TRUE(pylon.heard_from_inverter());
  Serial2.rx_buffer.clear();
  Serial2.tx_buffer.clear();
}

}  // namespace
