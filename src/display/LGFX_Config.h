/**
 * @file LGFX_Config.h
 * @brief LovyanGFX device definition for the DollaTek 0.96" IPS panel.
 *
 * The panel is an 80x160 ST7735S. Two details about this exact module trip up
 * most first attempts:
 *
 *  1. The silkscreen labels the SPI pins "SCL" and "SDA". They are the SPI
 *     clock and data lines, not an I2C bus.
 *
 *  2. The visible 80x160 area does not start at the origin of the controller's
 *     132x162 frame memory. Without the column/row offsets below the image
 *     appears shifted with a coloured band down one edge. The offsets live in
 *     BoardConfig.h so they can be corrected without touching this file.
 *
 * The bus runs on SPI2 (FSPI) using its IO_MUX pins, which is what allows the
 * 40 MHz clock and the DMA path; routing the same signals through the GPIO
 * matrix would cap the usable clock much lower.
 */

#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board/BoardConfig.h"

namespace ts {
namespace display {

class LGFX : public lgfx::LGFX_Device {
public:
    LGFX() {
        {
            auto cfg = bus_.config();

            // ESP-IDF types this as an enum; BoardConfig keeps it a plain int
            // so that header stays free of any framework include.
            cfg.spi_host    = static_cast<spi_host_device_t>(board::TFT_SPI_HOST);
            cfg.spi_mode    = 0;
            cfg.freq_write  = board::TFT_SPI_FREQ_HZ;
            cfg.freq_read   = board::TFT_SPI_FREQ_READ;
            cfg.spi_3wire   = false;
            // The panel shares no bus with anything else, so LovyanGFX may keep
            // the transaction open across draw calls instead of re-acquiring it.
            cfg.use_lock    = true;
            // DMA off, deliberately - see the crash this caused: LovyanGFX's
            // Bus_SPI::addDMAQueue() calls heap_caps_malloc(..., MALLOC_CAP_DMA)
            // with no null check, and writes through the result unconditionally.
            // Caught on this exact board as a repeating boot-time crash loop -
            // "Guru Meditation Error: Core 1 panic'ed (StoreProhibited)",
            // EXCVADDR 0x0, backtrace through addDMAQueue <- Panel_LCD::writeImage
            // <- pushSprite <- ScreenManager::tick() - whenever that
            // DMA-capable allocation lost the race against WiFi/BLE init's own
            // allocations during boot, or just fragmented internal RAM enough
            // later on (PSRAM is off on this board - see platformio.ini - so
            // DMA-capable memory and everything else share the same 320 KB).
            // At 80x160 over 40 MHz SPI a full frame is ~25 KB, under 6 ms
            // blocking - trivial next to the crash it replaces. cfg.dma_channel
            // = 0 routes every push through Bus_SPI::writeBytes() instead,
            // which never touches this allocation at all.
            cfg.dma_channel = 0;
            cfg.pin_sclk    = board::PIN_TFT_SCLK;
            cfg.pin_mosi    = board::PIN_TFT_MOSI;
            cfg.pin_miso    = board::PIN_TFT_MISO;   // -1: write-only panel
            cfg.pin_dc      = board::PIN_TFT_DC;

            bus_.config(cfg);
            panel_.setBus(&bus_);
        }

        {
            auto cfg = panel_.config();

            cfg.pin_cs           = board::PIN_TFT_CS;
            cfg.pin_rst          = board::PIN_TFT_RST;
            cfg.pin_busy         = -1;

            cfg.panel_width      = board::PANEL_WIDTH;
            cfg.panel_height     = board::PANEL_HEIGHT;
            cfg.memory_width     = 132;   // ST7735S frame memory
            cfg.memory_height    = 162;
            cfg.offset_x         = board::PANEL_OFFSET_X;
            cfg.offset_y         = board::PANEL_OFFSET_Y;
            cfg.offset_rotation  = 0;

            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable         = false;  // no MISO wired
            cfg.invert           = board::PANEL_INVERT;
            cfg.rgb_order        = board::PANEL_RGB_ORDER_BGR;
            cfg.dlen_16bit       = false;
            cfg.bus_shared       = false;

            panel_.config(cfg);
        }

        {
            auto cfg = light_.config();

            cfg.pin_bl      = board::PIN_TFT_BLK;
            cfg.invert      = !board::TFT_BL_ACTIVE_HIGH;
            cfg.freq        = board::TFT_BL_PWM_FREQ_HZ;
            cfg.pwm_channel = board::TFT_BL_LEDC_CHANNEL;

            light_.config(cfg);
            panel_.setLight(&light_);
        }

        setPanel(&panel_);
    }

private:
    lgfx::Bus_SPI       bus_;
    lgfx::Panel_ST7735S panel_;
    lgfx::Light_PWM     light_;
};

}  // namespace display
}  // namespace ts
