#include <gtest/gtest.h>

#include "../Software/src/datalayer/datalayer.h"
#include "../Software/src/inverter/BYD-CAN.h"
#include "../Software/src/inverter/INVERTERS.h"
#include "../Software/src/inverter/InverterProtocol.h"

/* BYD-CAN with the Deye/Sunsynk workaround sends 100% or 0% SOC in BYD_150 instead of the
   reported SOC while a current limit is 0 A. soc_override_pptt() is the single place that
   decides this, for both the CAN frame and the web page indicator. */
namespace {

// A protocol that does not override the SOC
class PlainInverter : public InverterProtocol {
 public:
  const char* name() override { return "Plain"; }
  const char* interface_name() override { return "None"; }
  InverterInterfaceType interface_type() override { return InverterInterfaceType::Can; }
  void update_values() override {}
};

class BydCanDeyeSocOverrideTest : public ::testing::Test {
 protected:
  void SetUp() override {
    saved_workaround_ = user_selected_inverter_deye_workaround;
    user_selected_inverter_deye_workaround = true;
  }

  void TearDown() override { user_selected_inverter_deye_workaround = saved_workaround_; }

  static void set_limits(uint16_t charge_dA, uint16_t discharge_dA) {
    datalayer.aggregate.max_charge_current_dA = charge_dA;
    datalayer.aggregate.max_discharge_current_dA = discharge_dA;
  }

  // Constructing a CAN inverter registers it as a transmitter and CAN receiver. Create it once,
  // inside a test (after startup), and keep it alive so the registered pointer stays valid.
  static BydCanInverter& byd_can() {
    static BydCanInverter* instance = new BydCanInverter();
    return *instance;
  }

 private:
  bool saved_workaround_ = false;
};

TEST_F(BydCanDeyeSocOverrideTest, ForcesFullWhenChargeLimitIsZero) {
  set_limits(0, 500);
  EXPECT_EQ(byd_can().soc_override_pptt(), 10000);
}

TEST_F(BydCanDeyeSocOverrideTest, ForcesEmptyWhenDischargeLimitIsZero) {
  set_limits(500, 0);
  EXPECT_EQ(byd_can().soc_override_pptt(), 0);
}

// The discharge check runs after the charge check, so 0% wins
TEST_F(BydCanDeyeSocOverrideTest, DischargeLimitWinsWhenBothLimitsAreZero) {
  set_limits(0, 0);
  EXPECT_EQ(byd_can().soc_override_pptt(), 0);
}

TEST_F(BydCanDeyeSocOverrideTest, NoOverrideWhileBothLimitsAreAboveZero) {
  set_limits(1, 1);
  EXPECT_EQ(byd_can().soc_override_pptt(), -1);
}

TEST_F(BydCanDeyeSocOverrideTest, NoOverrideWhenWorkaroundIsDisabled) {
  user_selected_inverter_deye_workaround = false;
  set_limits(0, 500);
  EXPECT_EQ(byd_can().soc_override_pptt(), -1);
  set_limits(500, 0);
  EXPECT_EQ(byd_can().soc_override_pptt(), -1);
  set_limits(0, 0);
  EXPECT_EQ(byd_can().soc_override_pptt(), -1);
}

TEST_F(BydCanDeyeSocOverrideTest, NoOverrideForProtocolsWithoutAnOverride) {
  PlainInverter plain;
  set_limits(0, 500);
  EXPECT_EQ(plain.soc_override_pptt(), -1);
  set_limits(500, 0);
  EXPECT_EQ(plain.soc_override_pptt(), -1);
}

}  // namespace
