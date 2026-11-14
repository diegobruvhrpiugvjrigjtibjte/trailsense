/**
 * @file BoardConfig.h
 * @brief Single source of truth for every physical pin of the TrailSense board.
 *
 * ---------------------------------------------------------------------------
 *  IMPORTANT - READ BEFORE CHANGING ANY PIN
 * ---------------------------------------------------------------------------
 *  This board is an ESP32-S3 N16R8: 16 MB flash (Quad IO) + 8 MB PSRAM
 *  (Octal / OPI). On that part the following GPIOs are NOT available:
 *
 *    GPIO26..GPIO32  -> SPI flash (SPICS1, SPIHD, SPIWP, SPICS0, SPICLK,
 *                       SPIQ, SPID). Never usable.
 *    GPIO33..GPIO37  -> Octal PSRAM data/DQS lines. Unusable on the R8
 *                       variant specifically (they are free on N16R2/N8R2).
 *    GPIO22..GPIO25  -> Do not exist on the ESP32-S3 package at all.
 *    GPIO0           -> Boot strapping pin (BOOT button). Do not load it.
 *    GPIO3           -> Strapping pin (JTAG source select). Avoid external
 *                       pull networks such as a battery divider.
 *    GPIO45          -> Strapping pin (VDD_SPI voltage select).
 *    GPIO46          -> Strapping pin (ROM message print), input-only.
 *    GPIO19/GPIO20   -> Native USB D-/D+. Reserved for the USB CDC console.
 *    GPIO43/GPIO44   -> UART0 TXD/RXD, kept free for a serial rescue console.
 *    GPIO39..GPIO42  -> JTAG (MTCK/MTDO/MTDI/MTMS). Usable as GPIO but doing
 *                       so disables hardware debugging; left unassigned here.
 *
 *  Everything assigned below is outside those groups. If you rewire the
 *  device, change ONLY this file - no pin number appears anywhere else in the
 *  firmware. After changing pins, re-read WIRING.md.
 * ---------------------------------------------------------------------------
 */

#pragma once

#include <cstdint>

namespace ts {
namespace board {

// -----------------------------------------------------------------------------
// I2C bus - shared by BME280 (env sensor) and MPU6050 (IMU)
// -----------------------------------------------------------------------------
// Both modules are 3.3 V tolerant AZDelivery/GY breakouts that already carry
// 4.7 kOhm pull-ups. If you stack both modules the parallel pull-up becomes
// ~2.35 kOhm which is still legal at 3.3 V / 400 kHz.
constexpr int      PIN_I2C_SDA      = 8;
constexpr int      PIN_I2C_SCL      = 9;
constexpr uint32_t I2C_FREQUENCY_HZ = 400000;   ///< 400 kHz fast mode.
constexpr int      I2C_PORT_NUM     = 0;        ///< Wire (I2C port 0).

// MPU6050 data-ready interrupt line (GY-521 "INT" pad).
// Push-pull, active high by default; we reconfigure it to active-low open
// drain in MPU6050Manager so an unconnected pin simply idles high.
constexpr int PIN_MPU_INT = 2;

/// Set to false if you did not wire the GY-521 INT pad. The IMU task then
/// falls back to fixed-rate polling instead of interrupt-paced sampling.
constexpr bool MPU_INT_CONNECTED = true;

// -----------------------------------------------------------------------------
// Display - DollaTek 0.96" IPS 80x160, ST7735S controller, SPI
// -----------------------------------------------------------------------------
// NOTE: the silkscreen on this module says "SCL" and "SDA". They are NOT I2C.
//       SCL == SPI clock (SCLK), SDA == SPI data in (MOSI). There is no MISO;
//       the panel is write-only, so the SPI MISO pin is left unassigned.
//
// GPIO10..13 are the IO_MUX pins of SPI2 (FSPI) on the ESP32-S3. Using them
// lets LovyanGFX drive the bus at 80 MHz through the fast path instead of
// going through the slower GPIO matrix.
constexpr int PIN_TFT_CS   = 10;   ///< FSPICS0
constexpr int PIN_TFT_MOSI = 11;   ///< FSPID  <- module "SDA"
constexpr int PIN_TFT_SCLK = 12;   ///< FSPICLK<- module "SCL"
constexpr int PIN_TFT_DC   = 13;   ///< Data/Command select
constexpr int PIN_TFT_RST  = 14;   ///< Hardware reset ("RES")
constexpr int PIN_TFT_BLK  = 21;   ///< Backlight, driven by LEDC PWM
constexpr int PIN_TFT_MISO = -1;   ///< Not connected (write-only panel)

constexpr int      TFT_SPI_HOST      = 1;         ///< 1 == SPI2_HOST / FSPI
constexpr uint32_t TFT_SPI_FREQ_HZ   = 40000000;  ///< 40 MHz: safe on dupont wires
constexpr uint32_t TFT_SPI_FREQ_READ = 16000000;

// Physical panel geometry. The 0.96" 80x160 ST7735S panel does not start at
// the origin of the controller's 132x162 frame memory: the visible window is
// offset. These are the offsets for the common "green tab 80x160" variant.
// If your display shows a shifted image or a coloured border, adjust here.
constexpr int PANEL_WIDTH    = 80;
constexpr int PANEL_HEIGHT   = 160;
constexpr int PANEL_OFFSET_X = 26;
constexpr int PANEL_OFFSET_Y = 1;
constexpr bool PANEL_INVERT  = true;   ///< ST7735S IPS panels are inverted.
constexpr bool PANEL_RGB_ORDER_BGR = false;

/// Default rotation (0 = portrait, USB connector at the bottom).
/// User-selectable at runtime; this is only the factory default.
constexpr uint8_t PANEL_DEFAULT_ROTATION = 0;

// Backlight PWM
constexpr int      TFT_BL_LEDC_CHANNEL = 0;
constexpr uint32_t TFT_BL_PWM_FREQ_HZ  = 20000;  ///< above audible range
constexpr uint8_t  TFT_BL_PWM_BITS     = 8;
constexpr bool     TFT_BL_ACTIVE_HIGH  = true;

// -----------------------------------------------------------------------------
// GPS - GY-NEO6MV2 (u-blox NEO-6M) on a dedicated hardware UART
// -----------------------------------------------------------------------------
// Cross-over wiring: the ESP32 RX pin listens to the GPS TX pad.
//
// Moved from GPIO17/18 to GPIO47/48: on some DevKitC-1 board layouts 17/18
// sit under other headers and are hard to reach with a soldering iron. This
// is safe to do freely - unlike the display's SPI pins, a 9600 baud UART has
// no reason to need the dedicated IO_MUX pins; the GPIO matrix routes it to
// any free pin with no measurable penalty at this speed. GPIO48 may drive an
// onboard RGB LED on some DevKitC-1 clones - if so it will flicker with GPS
// traffic, which is cosmetic only and does not affect the data.
constexpr int      PIN_GPS_RX       = 47;      ///< ESP32 RX  <- GPS TX pad
constexpr int      PIN_GPS_TX       = 48;      ///< ESP32 TX  -> GPS RX pad
constexpr int      GPS_UART_NUM     = 1;       ///< Serial1
constexpr uint32_t GPS_BAUD_DEFAULT = 9600;    ///< NEO-6M factory default

// -----------------------------------------------------------------------------
// Buttons - 5 momentary switches to GND, internal pull-ups enabled
// -----------------------------------------------------------------------------
// Active low: pressed == LOW. Wire one side of each switch to the GPIO and the
// other side to GND. No external resistors or capacitors are required; the
// debouncing is done in software (see ButtonManager).
//
// Moved from GPIO4/5/6/7/15 to GPIO38/39/40/41/42: same reachability problem
// as the GPS pins. GPIO39-42 are also the JTAG pins (MTCK/MTDO/MTDI/MTMS),
// so wiring buttons here means giving up hardware debugging over JTAG - for
// five plain digital inputs that costs nothing real, nothing here needs a
// debugger. GPIO38 has no ADC, so it was never a candidate for the battery
// divider, but a button only needs a digital read - it is otherwise
// unassigned and outside every forbidden range (not flash, not PSRAM, not
// USB, not JTAG). On some DevKitC-1 variants it drives the onboard RGB LED;
// if so it will blink with button presses, cosmetic only.
constexpr int PIN_BTN_UP    = 38;
constexpr int PIN_BTN_DOWN  = 39;
constexpr int PIN_BTN_LEFT  = 40;   ///< also BACK
constexpr int PIN_BTN_RIGHT = 41;   ///< also NEXT
constexpr int PIN_BTN_OK    = 42;   ///< also SELECT

constexpr bool BUTTON_ACTIVE_LOW  = true;
constexpr bool BUTTON_USE_PULLUP  = true;

// -----------------------------------------------------------------------------
// Battery monitoring - see sensors/BatteryManager.h and WIRING.md
// -----------------------------------------------------------------------------
// Fit a divider from BAT+ to GND and tap the midpoint into PIN_BATTERY_ADC:
// two 100 kOhm resistors (ratio 2.0) plus a 100 nF cap to ground at the ADC
// pin. GPIO1 is ADC1_CH0, which keeps working while WiFi is on (ADC2 does
// not). Without the divider wired, readings simply fall outside
// BATTERY_MIN_VALID_V/BATTERY_MAX_VALID_V (Config.h) and the UI keeps
// showing "BAT --" - never an invented percentage.
//
// BATTERY_DIVIDER_RATIO assumes both resistors are equal. If yours are 5%
// generic ones rather than 1%, measure them and use the real ratio here.
constexpr int   PIN_BATTERY_ADC       = 1;
constexpr float BATTERY_DIVIDER_RATIO = 2.0f;
constexpr float BATTERY_ADC_VREF      = 3.3f;

// -----------------------------------------------------------------------------
// Unassigned / reserved for expansion
// -----------------------------------------------------------------------------
// Free and safe to use: GPIO16, plus GPIO39..42 if you give up JTAG.
// (GPIO47/48 used to be in this list; they now carry the GPS UART - see above.)

}  // namespace board
}  // namespace ts
