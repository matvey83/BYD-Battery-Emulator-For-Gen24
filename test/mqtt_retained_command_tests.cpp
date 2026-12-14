#include <gtest/gtest.h>

#include "../Software/src/devboard/mqtt/mqtt.h"

// A retained PAUSE, STOP or RESTART was carried out again on every reconnect and after every
// boot, and a retained RESUME cleared an equipment stop each time.
TEST(MqttRetainedCommandTest, RetainedCommandIsIgnored) {
  EXPECT_FALSE(mqtt_command_should_run(true));
}

TEST(MqttRetainedCommandTest, LiveCommandRuns) {
  EXPECT_TRUE(mqtt_command_should_run(false));
}
