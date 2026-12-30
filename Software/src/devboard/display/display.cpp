// A realtime display of battery status and events, using a I2C-connected 128x64
// OLED display based on the SSD1306 / SSD1309 driver.

#ifndef SMALL_FLASH_DEVICE

#include "../../battery/BATTERIES.h"
#include "../../battery/TESLA-BATTERY.h"
#include "../../datalayer/battery_aggregate.h"
#include "../../datalayer/datalayer.h"
#include "../../datalayer/datalayer_extended.h"
#include "../hal/hal.h"
#include "../hal/i2c_bus.h"
#ifdef HW_UNIFIED_S3
#include "../hal/board_config.h"
#endif
#include "../network/network_status.h"
#include "../utils/events.h"
#include "../utils/logging.h"
#include "../utils/version.h"
#include "display_modes.h"
#include "fonts.h"
#include "ssd130x_init.h"

#include "Arduino.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"

#define I2C_MASTER_FREQ_HZ 400000  // 400 kHz; reliable for SSD1306 and SSD1309

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

// Logger prefix is seconds.millis; t= is raw millis() so a syslog line still has it.
#define OLED_LOG(fmt, ...) logging.printf("OLED: t=%lu " fmt "\n", (unsigned long)millis(), ##__VA_ARGS__)

i2c_master_bus_handle_t bus_handle;
i2c_master_dev_handle_t dev_handle;
bool display_initialized = false;
unsigned long lastUpdateMillis = 0;
static std::vector<EventData> order_events;
int num_batteries = 1;

// Records ignored i2c_write results during the blank clear and the first paint.
// Off for every later frame. Does not change what is transmitted.
static bool oled_trace_on = false;
static unsigned oled_trace_failures = 0;
static esp_err_t oled_trace_first_err = ESP_OK;

static esp_err_t i2c_write(const uint8_t* data, size_t len) {
  esp_err_t err = i2c_master_transmit(dev_handle, data, len, 1000 / portTICK_PERIOD_MS);
  if (oled_trace_on && err != ESP_OK) {
    if (oled_trace_failures == 0) {
      oled_trace_first_err = err;
    }
    oled_trace_failures++;
  }
  return err;
}

static void i2c_data(const uint8_t* data, size_t len) {
  uint8_t write_buf[1025];
  write_buf[0] = 0x40;  // Control byte 0x40 for data
  memcpy(&write_buf[1], data, len);
  i2c_write(write_buf, len + 1);
}

static void set_ram_pointer(int x, int y) {
  uint8_t cmd[] = {
      0x80, (uint8_t)(0x00 | (x & 0x0F)),         // Set lower column address
      0x80, (uint8_t)(0x10 | ((x >> 4) & 0x0F)),  // Set higher column address
      0x00, (uint8_t)(0xB0 | (y & 0x0F)),         // Set page address
  };
  i2c_write(cmd, sizeof(cmd));
}

static void write_text(int x, int y, const char* str, bool invert) {
  set_ram_pointer(x, y);

  while (*str) {
    char c = *str++;
    if (c < ' ' || c > '~') {
      c = '!';  // Replace unsupported characters
    }

    uint8_t data[6];
    if (invert) {
      for (int i = 0; i < 6; i++) {
        data[i] = ~font6x8_basic[c - ' '][i];
      }
      i2c_data(data, 6);
    } else {
      i2c_data(font6x8_basic[c - ' '], 6);
    }
  }
}

/*
static void write_big_text(int x, int y, const char* str, bool invert) {
  for (int r = 0; r < 2; r++) {
    set_ram_pointer(x, y + r);

    char* ptr = (char*)str;
    while (*ptr) {
      char c = *ptr++;
      if (c < ' ' || c > '~') {
        c = '!';  // Replace unsupported characters
      }

      char slice[16];
      for (int col = 0; col < 6; col++) {
        uint8_t byte = font6x8_basic[c - ' '][col];

        byte = r == 0 ? (byte & 0xf) : (byte >> 4);
        byte = (byte | (byte << 2)) & 0x33;
        byte = (byte | (byte << 1)) & 0x55;
        byte *= 0x03;

        if(invert) {
          byte = ~byte;
        }

        slice[col * 2] = byte;
        slice[col * 2 + 1] = byte;
      }

      i2c_data((uint8_t*)slice, 12);
    }
  }
}
*/

static void write_tall_text(int x, int y, const char* str, bool invert) {
  for (int r = 0; r < 2; r++) {
    set_ram_pointer(x, y + r);

    char* ptr = (char*)str;
    while (*ptr) {
      char c = *ptr++;
      if (c < ' ' || c > '9') {
        c = '!';  // Replace unsupported characters
      }

      char slice[8];
      for (int col = 0; col < 8; col++) {
        uint8_t byte = font8x8_basic[c - ' '][col];

        byte = r == 0 ? (byte & 0xf) : (byte >> 4);
        byte = (byte | (byte << 2)) & 0x33;
        byte = (byte | (byte << 1)) & 0x55;
        byte *= 0x03;

        if (invert) {
          byte = ~byte;
        }

        slice[col] = byte;
      }

      i2c_data((uint8_t*)slice, 8);
    }
  }
}

static void clear() {
  uint8_t blank[128] = {
      0,
  };
  for (int i = 0; i < 8; i++) {
    set_ram_pointer(0, i);
    i2c_data(blank, sizeof(blank));
  }
}

#ifdef HW_UNIFIED_S3
// The display's address: the one the board config gives, if a display answers
// there, or else the first of 0x3C and 0x3D that answers, as the other boards
// look. 0, having logged where it looked, when none does.
static uint16_t find_display_address() {
  const uint16_t configured = board_config.display_address;
  if (configured != 0) {
    if (i2c_master_probe(bus_handle, configured, 100) != ESP_OK) {
      logging.printf("Failed to find I2C Display at 0x%02X\n", configured);
      return 0;
    }
    return configured;
  }
  const bool ack_3c = i2c_master_probe(bus_handle, SSD130X_I2C_ADDR_PRIMARY, 100) == ESP_OK;
  const bool ack_3d = ack_3c ? false : (i2c_master_probe(bus_handle, SSD130X_I2C_ADDR_ALTERNATE, 100) == ESP_OK);
  const uint16_t addr = ssd130x_select_i2c_address(ack_3c, ack_3d);
  if (addr == 0) {
    logging.printf("Failed to find I2C Display at 0x3C/0x3D\n");
  }
  return addr;
}
#endif
static const char* oled_reset_name(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_UNKNOWN:
      return "UNKNOWN";
    case ESP_RST_POWERON:
      return "POWERON";
    case ESP_RST_EXT:
      return "EXT";
    case ESP_RST_SW:
      return "SW";
    case ESP_RST_PANIC:
      return "PANIC";
    case ESP_RST_INT_WDT:
      return "INT_WDT";
    case ESP_RST_TASK_WDT:
      return "TASK_WDT";
    case ESP_RST_WDT:
      return "WDT";
    case ESP_RST_DEEPSLEEP:
      return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
      return "BROWNOUT";
    case ESP_RST_SDIO:
      return "SDIO";
    case ESP_RST_USB:
      return "USB";
    case ESP_RST_JTAG:
      return "JTAG";
    case ESP_RST_EFUSE:
      return "EFUSE";
    case ESP_RST_PWR_GLITCH:
      return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP:
      return "CPU_LOCKUP";
    default:
      return "UNLISTED";
  }
}

static void oled_log_saved_option() {
#ifdef HW_LILYGO2CAN
  OLED_LOG("saved gpioopt1=%u (1=I2C display)", (unsigned)user_selected_gpioopt1);
#elif defined(HW_LILYGO)
  OLED_LOG("saved gpioopt4=%u (1=I2C display)", (unsigned)user_selected_gpioopt4);
#elif defined(HW_WAVESHARE)
  OLED_LOG("saved gpioopt6=%u (1=I2C display)", (unsigned)user_selected_gpioopt6);
#else
  OLED_LOG("saved display option unavailable on this board");
#endif
}

static void oled_log_err(const char* stage, esp_err_t err) {
  OLED_LOG("%s=%s err=%s(%d)", stage, err == ESP_OK ? "ok" : "err", esp_err_to_name(err), (int)err);
}

static void oled_trace_begin() {
  oled_trace_failures = 0;
  oled_trace_first_err = ESP_OK;
  oled_trace_on = true;
}

// Bus success is not a lit panel: nothing here reads the screen.
static void oled_trace_end(const char* stage) {
  oled_trace_on = false;
  if (oled_trace_failures == 0) {
    OLED_LOG("%s=ok fails=0 panel-lit=unavailable", stage);
  } else {
    OLED_LOG("%s=err fails=%u first=%s(%d) panel-lit=unavailable", stage, oled_trace_failures,
             esp_err_to_name(oled_trace_first_err), (int)oled_trace_first_err);
  }
}

void init_display() {
  auto display_sda = esp32hal->DISPLAY_SDA_PIN();
  auto display_scl = esp32hal->DISPLAY_SCL_PIN();

  const esp_reset_reason_t reset = esp_reset_reason();
  OLED_LOG("start build=%s", BUILD_VERSION);
  OLED_LOG("reset=%s(%d) board=%s", oled_reset_name(reset), (int)reset, esp32hal->name());
  oled_log_saved_option();
  // tx_ms is the value passed to i2c_master_transmit (parameter xfer_timeout_ms).
  // Non-unified boards probe with a 10 ms timeout, retrying every 100 ms up to 20 times (about 2 s).
  OLED_LOG("cfg sda=%d scl=%d clk_hz=%lu tx_ms=%d mode=status-pages display-on=after-first-paint", (int)display_sda,
           (int)display_scl, (unsigned long)I2C_MASTER_FREQ_HZ, 1000 / portTICK_PERIOD_MS);
#ifdef HW_UNIFIED_S3
  OLED_LOG("probe cfg=unified-s3 probe_ms=100 retries=none");
#else
  OLED_LOG("probe cfg=retry probe_ms=10 attempts=20 retry_delay_ms=100");
#endif
  OLED_LOG("driver=SSD1306/SSD1309-shared type-id=unavailable panel-reset-gpio=none");

  if (display_sda == GPIO_NUM_NC || display_scl == GPIO_NUM_NC) {
    OLED_LOG("decision=skip reason=pins-nc");
    return;
  }

  OLED_LOG("decision=init");

#ifdef HW_UNIFIED_S3
  // The board config may put other I2C devices on the display's pins, so the
  // display joins the bus they share instead of claiming the pins for its own.
  bus_handle = shared_i2c_bus(display_sda, display_scl);
  if (bus_handle == nullptr) {
    OLED_LOG("i2c-bus=err shared-bus");
    return;
  }
  OLED_LOG("i2c-bus=ok shared-bus");
#else
  if (!esp32hal->alloc_pins("I2C Display", display_sda, display_scl)) {
    OLED_LOG("pin-alloc=err sda=%d scl=%d", (int)display_sda, (int)display_scl);
    return;
  }
  OLED_LOG("pin-alloc=ok");

  i2c_master_bus_config_t bus_config = {
      .i2c_port = -1,  // autoselect
      .sda_io_num = display_sda,
      .scl_io_num = display_scl,
      .clk_source = I2C_CLK_SRC_DEFAULT,
      .glitch_ignore_cnt = 7,
      .intr_priority = 0,
      .trans_queue_depth = 0,
      .flags =
          {
              .enable_internal_pullup = true,
              .allow_pd = false,
          },
  };
  esp_err_t bus_err = i2c_new_master_bus(&bus_config, &bus_handle);
  oled_log_err("i2c-bus", bus_err);
  if (bus_err != ESP_OK) {
    return;
  }
#endif  // HW_UNIFIED_S3

#ifdef HW_UNIFIED_S3
  const uint16_t addr = find_display_address();
  if (addr == 0) {
    OLED_LOG("address=none result=err path=unified-s3");
    return;  // find_display_address() logged where it looked
  }
#else
  // Common OLED addresses: 0x3C default, 0x3D if the address jumper is set. The panel can miss
  // the first probe after power-on, so retry for about 2 s.
  uint16_t addr = 0;
  for (int attempt = 1; attempt <= 20 && addr == 0; attempt++) {
    if (attempt > 1) {
      delay(100);
    }
    const esp_err_t err_3c = i2c_master_probe(bus_handle, SSD130X_I2C_ADDR_PRIMARY, 10);
    const bool ack_3c = err_3c == ESP_OK;
    esp_err_t err_3d = ESP_OK;
    bool ack_3d = false;
    if (!ack_3c) {
      err_3d = i2c_master_probe(bus_handle, SSD130X_I2C_ADDR_ALTERNATE, 10);
      ack_3d = err_3d == ESP_OK;
    }
    addr = ssd130x_select_i2c_address(ack_3c, ack_3d);
    // Log the first attempt, the attempt that found the panel, and the last failed attempt.
    if (attempt == 1 || addr != 0 || attempt == 20) {
      if (ack_3c) {
        OLED_LOG("probe attempt=%d/20 0x3C=ok 0x3D=skipped", attempt);
      } else {
        OLED_LOG("probe attempt=%d/20 0x3C=err err=%s(%d) 0x3D=%s err=%s(%d)", attempt, esp_err_to_name(err_3c),
                 (int)err_3c, ack_3d ? "ok" : "err", esp_err_to_name(err_3d), (int)err_3d);
      }
    }
  }
  if (addr == 0) {
    OLED_LOG("address=none result=err");
    return;
  }
#endif
  OLED_LOG("address=0x%02X controller-id=unavailable", (unsigned)addr);

  i2c_device_config_t dev_config = {
      .dev_addr_length = I2C_ADDR_BIT_LEN_7,
      .device_address = addr,
#ifdef HW_UNIFIED_S3
      .scl_speed_hz = board_config.display_i2c_hz,
#else
      .scl_speed_hz = I2C_MASTER_FREQ_HZ,
#endif
      .scl_wait_us = 0,
      .flags = {},
  };
  esp_err_t add_err = i2c_master_bus_add_device(bus_handle, &dev_config, &dev_handle);
  oled_log_err("add-device", add_err);
  if (add_err != ESP_OK) {
    return;
  }

  // Init sequence shared by 128x64 SSD1306 and SSD1309 panels.
  // One transfer: display-off and setup. Display-on is sent after the first page. Per-command ACK is not exposed.
  uint8_t buf[sizeof(SSD130X_INIT_SEQUENCE) * 2];
  for (size_t i = 0; i < sizeof(SSD130X_INIT_SEQUENCE); i++) {
    buf[i * 2] = 0x80;  // Control byte for command
    buf[i * 2 + 1] = SSD130X_INIT_SEQUENCE[i];
  }
  esp_err_t init_err = i2c_write(buf, sizeof(buf));
  oled_log_err("init-cmd", init_err);
  OLED_LOG("init-cmd bytes=%u display-off per-cmd-ack=unavailable", (unsigned)sizeof(buf));
  if (init_err != ESP_OK) {
    return;
  }
#ifdef HW_UNIFIED_S3
  if (board_config.display_rotate_180) {
    // Undoes the init sequence's mirroring in both directions, which turns the
    // picture round for a panel mounted upside down.
    const uint8_t rotate[] = {0x80, 0xa0, 0x80, 0xc0};  // seg remap = 0, com scan = inc
    oled_log_err("rotate-180", i2c_write(rotate, sizeof(rotate)));
  }
#endif

  oled_trace_begin();
  clear();
  oled_trace_end("blank-clear");
  display_initialized = true;
  OLED_LOG("init-done initialized=1");

  // Count configured batteries
  if (battery2)
    num_batteries++;
  if (battery3)
    num_batteries++;
}

static void printn(char* buf, int value, int digits) {
  bool neg = value < 0;
  if (neg)
    value = -value;
  for (int i = digits - 1; i >= 0; i--) {
    buf[i] = '0' + (value % 10);
    if (value < 10) {
      if (neg && i > 0)
        buf[i - 1] = '-';
      break;
    }
    value = value / 10;
  }
}

inline void print2(char* buf, int value) {
  printn(buf, value, 2);
}

inline void print3(char* buf, int value) {
  printn(buf, value, 3);
}

static void print3d1(char* buf, int value) {
  print3(buf, value / 10);

  buf[3] = '.';
  buf[4] = '0' + (abs(value) % 10);
}

static void print_interval(char* buf, uint64_t elapsed) {
  if (elapsed < 100000) {
    print2(buf, int(elapsed / 1000));
    buf[2] = 's';
  } else if (elapsed < 6000000) {
    print2(buf, int(elapsed / 60000));
    buf[2] = 'm';
  } else if (elapsed < 360000000) {
    print2(buf, int(elapsed / 3600000));
    buf[2] = 'h';
  } else {
    print2(buf, MIN(99, int(elapsed / 86400000)));
    buf[2] = 'd';
  }
}

static void cpy(char* dst, const char* src) {
  while (*src && *dst) {
    *dst++ = *src++;
  }
}

// The top two rows, the same on every page: tall SOC, amps and watts, then one rotating line
static void print_battery_status(int row, DATALAYER_BATTERY_TYPE& battery, int num, StatusPage page) {
  DATALAYER_BATTERY_STATUS_TYPE& status = battery.status;
  char buf[22];
  memset(buf, ' ', sizeof(buf));

  print3(buf, status.reported_soc / 100);
  buf[3] = '%';
  buf[4] = '\0';
  write_tall_text(0, row, buf, false);

  // Top row: signed amps and watts, with the pack number when there are several
  char field[STATUS_FIELD_COLS + 1];
  format_power_row(field, pack_current_dA(status), pack_power_W(status), num_batteries > 1);
  if (num_batteries > 1) {
    // The pack number is drawn as a small digit cut out of a white box
    uint8_t label[PACK_LABEL_PX];
    pack_label_columns(label, (uint8_t)num);
    set_ram_pointer(6 * 6, row);
    i2c_data(label, sizeof(label));
    write_text((6 + STATUS_PACK_LABEL_COLS) * 6, row++, field + STATUS_PACK_LABEL_COLS, false);
  } else {
    write_text(6 * 6, row++, field, false);
  }
  memset(buf, ' ', sizeof(buf));
  buf[21] = '\0';

  if (page == StatusPage::VoltageEnergy) {
    print3d1(buf + 6, status.voltage_dV);
    buf[11] = 'V';

    print3d1(buf + 13, status.remaining_capacity_Wh / 100);
    buf[18] = 'k';
    buf[19] = 'W';
    buf[20] = 'h';
  } else if (page == StatusPage::CellRange) {
    format_cell_range(field, status.cell_min_voltage_mV, status.cell_max_voltage_mV);
    memcpy(buf + 6, field, STATUS_FIELD_COLS);
  } else if (page == StatusPage::Temperature) {
    print3d1(buf + 6, status.temperature_min_dC);
    buf[11] = 'c';
    buf[13] = '/';
    print3d1(buf + 15, status.temperature_max_dC);
    buf[20] = 'c';
  } else {
    // System-wide, so shown once per round rather than for each pack
    format_limits(field, datalayer.aggregate.max_charge_current_dA, datalayer.aggregate.max_discharge_current_dA);
    memcpy(buf + 6, field, STATUS_FIELD_COLS);
  }

  write_text(6 * 6, row, buf + 6, false);
}

static const int PRE_SCROLL = 4;   // How long to wait before scrolling
static const int POST_SCROLL = 4;  // How long to wait after scrolling
int scroll_x = 0;

static void print_events(int row, int count) {
  char buf[22];

  // Collect the events that are still active, plus the reset cause
  order_events.clear();
  for (int i = 0; i < EVENT_NOF_EVENTS; i++) {
    auto event_pointer = get_event_pointer((EVENTS_ENUM_TYPE)i);
    // Reset causes are set once at boot and never cleared, so they stay listed
    if (event_pointer->level > EVENT_LEVEL_INFO && is_event_active(event_pointer)) {
      order_events.push_back({static_cast<EVENTS_ENUM_TYPE>(i), event_pointer});
    }
  }
  // Sort events by timestamp
  std::sort(order_events.begin(), order_events.end(), compareEventsByTimestampDesc);
  uint64_t current_timestamp = millis64();
  int longest_event_str = 0;

  int i;
  for (i = 0; i < order_events.size() && i < count; i++) {
    memset(buf, ' ', sizeof(buf));

    auto ev = order_events[i];
    uint64_t elapsed = MAX((int64_t)(current_timestamp - ev.event_pointer->timestamp), 0);
    print_interval(buf, elapsed);

    const char* event_str = get_event_enum_string(ev.event_handle);
    int event_str_len = strlen(event_str);
    longest_event_str = MAX(longest_event_str, event_str_len);

    buf[21] = '\0';
    cpy(buf + 4, event_str + MIN(MAX(scroll_x - PRE_SCROLL, 0), MAX(event_str_len - 17, 0)));

    // Error-level events are highlighted
    write_text(0, i + row, buf, get_event_level() == EVENT_LEVEL_ERROR && ev.event_pointer->level == EVENT_LEVEL_ERROR);
  }

  // Clear remaining lines
  memset(buf, ' ', sizeof(buf));
  buf[21] = '\0';
  for (; i < count; i++) {
    write_text(0, i + row, buf, false);
  }

  // Update scrolling (if event names are too long)
  if (longest_event_str > 17) {
    scroll_x++;
    if (scroll_x > longest_event_str - 17 + PRE_SCROLL + POST_SCROLL) {
      scroll_x = 0;
    }
  } else {
    scroll_x = 0;
  }
}

static DATALAYER_BATTERY_TYPE& oled_pack(uint8_t index) {
  return index == 0 ? datalayer.battery : (index == 1 ? datalayer.battery2 : datalayer.battery3);
}

struct BusLive {
  bool inited = false;
  bool seen = false;
  uint8_t last = 0;
};

static bool oled_bus_live(BusLive& bus, uint8_t alive) {
  // The counter is CAN_STILL_ALIVE - 1 before any frame, then set to CAN_STILL_ALIVE on each one
  // and counted down once a second. A rise, or a full count, is a frame. Until then the datalayer
  // still holds boot defaults, which must not be drawn as a pack.
  if (!bus.inited) {
    bus.last = alive;
    bus.inited = true;
    return false;
  }
  if (alive > bus.last || alive >= CAN_STILL_ALIVE) {
    bus.seen = true;
  }
  bus.last = alive;
  return bus.seen && alive > 0;
}

// Each pack's bus is watched on every frame, whichever pack is on screen, so a rise is not missed
static bool pack_live[3] = {};
static void update_pack_live() {
  static BusLive bus[3];
  for (uint8_t i = 0; i < 3; i++) {
    pack_live[i] = i < num_batteries && oled_bus_live(bus[i], oled_pack(i).status.CAN_battery_still_alive);
  }
}

static bool oled_tesla_pack() {
  return user_selected_battery_type == BatteryType::TeslaModel3Y ||
         user_selected_battery_type == BatteryType::TeslaModelSX ||
         user_selected_battery_type == BatteryType::TeslaLegacy;
}

static HealthInputs collect_health(uint8_t index) {
  HealthInputs in{};
  const bool live = pack_live[index];
  const auto& info = oled_pack(index).info;

  if (oled_tesla_pack() && live) {
    // Packs 1 and 2 have their own Tesla extended data. Without it nothing here is known: on a
    // Tesla, info.total_capacity_Wh is the capacity when new, or a nameplate, not the pack's own.
    const DATALAYER_INFO_TESLA* tesla =
        index == 0 ? &datalayer_extended.tesla : (index == 1 ? &datalayer_extended.tesla_2 : nullptr);
    if (tesla != nullptr) {
      // nominal_full_held_x10 is the current full-pack energy (0.1 kWh), 0 when it is not known.
      if (TeslaBattery::energy_x10_plausible(tesla->nominal_full_held_x10)) {
        in.capacity = true;
        in.capacity_x10 = tesla->nominal_full_held_x10;
      }
      // Legacy S/X uses the hardware-id nameplate as the SOH denominator. That is not the pack's
      // own capacity when new, so the SOH row stays unavailable there. 3/Y and new S/X publish both
      // operands from the pack, and soh_estimate_known means the estimate was actually calculated.
      const bool pack_soh = user_selected_battery_type != BatteryType::TeslaLegacy && tesla->soh_estimate_known &&
                            TeslaBattery::energy_x10_plausible(tesla->battery_beginning_of_life);
      if (in.capacity && pack_soh) {
        in.soh = true;
        in.soh_current_x10 = tesla->nominal_full_held_x10;
        in.soh_new_x10 = tesla->battery_beginning_of_life;
      }
      if (tesla->cac_valid && tesla_cac_plausible(tesla->cac_min_x10, tesla->cac_avg_x10, tesla->cac_max_x10)) {
        in.cac = true;
        in.cac_min_x10 = tesla->cac_min_x10;
        in.cac_max_x10 = tesla->cac_max_x10;
        in.cac_avg_x10 = tesla->cac_avg_x10;
      }
      if (tesla->battery_soc_max > 0 && tesla->battery_soc_max <= 1000 &&
          tesla->battery_soc_min <= tesla->battery_soc_max) {
        in.socimb = true;
        in.soc_min_x10 = (uint16_t)tesla->battery_soc_min;
        in.soc_max_x10 = (uint16_t)tesla->battery_soc_max;
      }
    }
  }
  // The pack's real (unscaled) SOC, once its bus has been seen. A real 0% is a valid reading.
  if (live && oled_pack(index).status.real_soc <= 10000) {
    in.soc = true;
    in.real_soc = oled_pack(index).status.real_soc;
  }
  if (!oled_tesla_pack() && live && oled_pack(index).status.voltage_dV > 0 && info.total_capacity_Wh > 0) {
    const uint32_t x10 = (info.total_capacity_Wh + 50u) / 100u;
    if (x10 > 0 && x10 <= 65535u) {
      in.capacity = true;
      in.capacity_x10 = (uint16_t)x10;
    }
  }
  return in;
}

static void framebuffer_text(uint8_t* frame, int x, const char* str) {
  while (*str && x < 128) {
    char c = *str++;
    if (c < ' ' || c > '~') {
      c = '!';
    }
    const uint8_t* glyph = font6x8_basic[c - ' '];
    for (int col = 0; col < 6 && x < 128; col++, x++) {
      frame[x] = glyph[col];
    }
  }
}

// Sends pages 2 to 7, under the top two rows, one 128-byte page at a time, so no 1 KB frame is
// kept. Bars rise from layout->bar_base_y, and the module brackets (when shown) are a tick on each
// end of a group plus a solid line under it. A null layout leaves pages 2 to 7 dark except for
// text, which says why.
static void write_cell_bars(const char* text, const CellBarLayout* layout) {
  for (int page = 2; page < 8; page++) {
    uint8_t buf[128] = {0};
    if (layout == nullptr) {
      if (page == 4) {
        framebuffer_text(buf, 0, text);
      }
    } else {
      for (int x = 0; x < 128; x++) {
        for (int bit = 0; bit < 8; bit++) {
          const int y = page * 8 + bit;
          bool on = layout->column[x] != 0 && y <= layout->bar_base_y && y > layout->bar_base_y - layout->column[x];
          if (layout->brackets) {
            for (uint8_t k = 0; k < layout->bracket_count && !on; k++) {
              const CellBarSpan span = layout->bracket[k];
              if (y == CELL_BAR_TICK_Y) {
                on = (x == span.x0 || x == span.x1);
              }
              if (!on && y == CELL_BAR_LINE_Y) {
                on = (x >= span.x0 && x <= span.x1);
              }
            }
          }
          if (on) {
            buf[x] |= (uint8_t)(1u << bit);
          }
        }
      }
    }
    set_ram_pointer(0, page);
    i2c_data(buf, sizeof(buf));
  }
}

static void print_cell_bars(uint8_t index) {
  static CellHold hold[3];
  const auto& pack = oled_pack(index);
  uint16_t count = cell_count_to_show(pack.status.cell_voltages_mV, pack.info.number_of_cells, MAX_AMOUNT_CELLS);
  if (count > MAX_AMOUNT_CELLS) {
    count = MAX_AMOUNT_CELLS;
  }
  const bool draw = cell_hold_step(hold[index], pack_live[index], pack.status.cell_voltages_mV, count, millis());

  CellBarLayout layout;
  if (!draw || !layout_cell_bars(pack.info.module_grouping, hold[index].mv, hold[index].count, layout)) {
    write_cell_bars("no cell data", nullptr);
    return;
  }
  if (cell_bar_blink_off(millis())) {
    hide_balancing_cell_bars(
        hold[index].mv, hold[index].count,
        [&pack](uint16_t cell) { return pack.status.cell_balancing_status.get(cell); }, layout);
  }
  write_cell_bars(nullptr, &layout);
}

static void print_battery_health(uint8_t index) {
  static HealthHold hold[3];
  const HealthInputs shown = health_hold_step(hold[index], collect_health(index), millis());
  HealthRows rows;
  format_health(shown, rows);
  write_text(0, 2, "---------------------", false);
  for (int row = 0; row < HEALTH_ROWS; row++) {
    write_text(0, 3 + row, rows.line[row], false);
  }
}

static void print_network_status(int row) {
  char buf[22];
  memset(buf, ' ', sizeof(buf));
  buf[21] = '\0';

  if (network_connected()) {
    cpy(buf, network_localIP().toString().c_str());
    print3(buf + 16, WiFi.RSSI());
    buf[19] = 'd';
    buf[20] = 'B';
  }

  write_text(0, row, buf, false);
}

static void print_events_page() {
  write_text(0, 2, "---------------------", false);

  // Print the events below
  print_events(3, 3);

  write_text(0, 6, "---------------------", false);

  // Then IP/RSSI at the bottom
  print_network_status(7);
}

void update_display() {
  if (!display_initialized) {
    static bool logged_skip = false;
    if (!logged_skip) {
      logged_skip = true;
      OLED_LOG("update=skipped reason=not-initialized");
    }
    return;
  }

  // Every page has the same top two rows, and under them Status, except that a checked Cell bars
  // or Health view shows with that pack's cell range or temperature line. The whole screen
  // shows the pack on the top row. A millis difference picks the page, so a change does not wait
  // out the previous page's period and does not block the task.
  auto currentMillis = millis();
  const bool health = user_selected_display_health;
  const bool cell_bars = user_selected_display_cell_bars;

  // A new setting starts from the first line of the first pack, so each line gets its full time,
  // and a new line is drawn when its time comes rather than on the next tick.
  static bool health_painted = false;
  static bool cell_bars_painted = false;
  static bool have_painted = false;
  static uint32_t origin_ms = 0;
  const bool selected_changed = health != health_painted || cell_bars != cell_bars_painted;
  if (!have_painted || selected_changed) {
    origin_ms = currentMillis;
  }
  const uint32_t elapsed_ms = (uint32_t)(currentMillis - origin_ms);
  const StatusSlot slot = status_page_slot(elapsed_ms, (uint32_t)num_batteries, health, cell_bars);
  const DisplayMode lower = slot.lower;
  const uint32_t slot_index = slot.index;

  static DisplayMode lower_painted = DisplayMode::Status;
  static uint32_t slot_painted = 0;
  const bool page_changed = have_painted && lower != lower_painted;
  const bool slot_changed = have_painted && slot_index != slot_painted;

  // Events scroll on the 500 ms cadence. Health and cell bars refresh at 1 Hz.
  const uint32_t period_ms = lower == DisplayMode::Status ? 500 : 1000;
  if (have_painted && !page_changed && !slot_changed && !selected_changed &&
      (uint32_t)(currentMillis - lastUpdateMillis) < period_ms) {
    return;
  }

  static bool first_paint = true;
  if (first_paint) {
    OLED_LOG("first-paint begin path=display-mode");
    oled_trace_begin();
  }

  // A mode change has to wipe the previous page. Status itself is not cleared between frames.
  if (page_changed) {
    clear();
  }
  health_painted = health;
  cell_bars_painted = cell_bars;
  lower_painted = lower;
  slot_painted = slot_index;
  have_painted = true;

  update_pack_live();
  print_battery_status(0, oled_pack(slot.battery), slot.battery + 1, slot.page);

  if (lower == DisplayMode::Health) {
    print_battery_health(slot.battery);
  } else if (lower == DisplayMode::CellBars) {
    print_cell_bars(slot.battery);
  } else {
    print_events_page();
  }
  lastUpdateMillis = currentMillis;

  // The init sequence leaves the panel off; turn it on once the first page is drawn.
  static bool turned_on = false;
  static bool display_on_failed = false;
  if (!turned_on) {
    const uint8_t display_on[] = {0x80, SSD130X_DISPLAY_ON};
    const esp_err_t on_err = i2c_write(display_on, sizeof(display_on));
    turned_on = on_err == ESP_OK;
    // Retried every update until it succeeds; log the first try, the first failure, and a later success only.
    if (first_paint || (!turned_on && !display_on_failed) || (turned_on && display_on_failed)) {
      oled_log_err("display-on", on_err);
    }
    if (!turned_on) {
      display_on_failed = true;
    }
  }
  if (first_paint) {
    first_paint = false;
    oled_trace_end("first-paint");
  }
}

#endif  // SMALL_FLASH_DEVICE
