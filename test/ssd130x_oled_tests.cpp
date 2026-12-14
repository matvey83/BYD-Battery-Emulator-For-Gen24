#include <gtest/gtest.h>

#include <fstream>
#include <string>

#include "../Software/src/devboard/display/ssd130x_init.h"

/* Host-side checks for the shared SSD1306/SSD1309 I2C OLED init used on the
   Configurable port (e.g. LilyGo T-2CAN + HiLetgo 2.42" SSD1309). */

TEST(Ssd130xOledTests, PrefersPrimaryAddressThenAlternate) {
  EXPECT_EQ(ssd130x_select_i2c_address(true, false), SSD130X_I2C_ADDR_PRIMARY);
  EXPECT_EQ(ssd130x_select_i2c_address(true, true), SSD130X_I2C_ADDR_PRIMARY);
  EXPECT_EQ(ssd130x_select_i2c_address(false, true), SSD130X_I2C_ADDR_ALTERNATE);
  EXPECT_EQ(ssd130x_select_i2c_address(false, false), 0);
}

TEST(Ssd130xOledTests, InitSequenceHasSsd1309Essentials) {
  EXPECT_TRUE(ssd130x_init_has_cmd_arg(0x8d, 0x14));   // charge pump on
  EXPECT_TRUE(ssd130x_init_has_cmd_arg(0xda, 0x12));   // COM pins
  EXPECT_TRUE(ssd130x_init_has_cmd_arg(0x81, 0xcf));   // contrast
  EXPECT_TRUE(ssd130x_init_has_cmd(0xd9));             // pre-charge
  EXPECT_TRUE(ssd130x_init_has_cmd(0xdb));             // VCOMH
  EXPECT_FALSE(ssd130x_init_has_cmd(0xaf));            // display on only after the first page
  EXPECT_FALSE(ssd130x_init_has_cmd_arg(0x81, 0x0f));  // old too-dark contrast
}

/* The init sequence leaves the panel off, so display.cpp has to turn it on
   itself after the first page. If that write goes missing the panel stays
   blank. display.cpp is not built on the host, so this reads its source. */
namespace {
std::string display_cpp_without_line_comments() {
  const std::string self = __FILE__;
  std::ifstream src(self.substr(0, self.find_last_of('/')) + "/../Software/src/devboard/display/display.cpp");
  EXPECT_TRUE(src.is_open());
  std::string line, out;
  while (std::getline(src, line)) {
    out += line.substr(0, line.find("//")) + "\n";
  }
  return out;
}
}  // namespace

TEST(Ssd130xOledTests, DisplayOnIsStillSentAfterTheFirstPage) {
  EXPECT_EQ(SSD130X_DISPLAY_ON, 0xaf);
  const std::string src = display_cpp_without_line_comments();
  const size_t at = src.find("{0x80, SSD130X_DISPLAY_ON}");
  ASSERT_NE(at, std::string::npos) << "display.cpp no longer sends the display-on command";
  // A failed write is retried on the next update.
  EXPECT_NE(src.find("turned_on = i2c_write(", at), std::string::npos);
}
