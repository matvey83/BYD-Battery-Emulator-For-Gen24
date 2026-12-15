#include <gtest/gtest.h>

#include "../Software/src/devboard/wifi/ap_window.h"

TEST(ApWindow, DefaultPasswordAlwaysTimesOut) {
  EXPECT_TRUE(ap_window_applies(true, false, false));
  EXPECT_TRUE(ap_window_applies(true, true, true));
}

TEST(ApWindow, CustomPasswordTimesOutOnlyWhenOptedInAndConnected) {
  EXPECT_FALSE(ap_window_applies(false, false, true));
  EXPECT_FALSE(ap_window_applies(false, true, false)) << "the AP must stay up while it is the only way in";
  EXPECT_TRUE(ap_window_applies(false, true, true));
}

TEST(ApWindow, OnlyADefaultPasswordTimeoutKeepsTheApOff) {
  EXPECT_TRUE(ap_may_restart(false, true));
  EXPECT_FALSE(ap_may_restart(true, true));
  EXPECT_TRUE(ap_may_restart(true, false)) << "auto-off must not lock the user out when the network is lost";
}
