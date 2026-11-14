/**
 * @file main.cpp
 * @brief Entry point.
 *
 * Everything of substance lives in AppController. This file exists only to
 * satisfy the Arduino framework's setup()/loop() contract and to keep the
 * failure path at the top level obvious.
 *
 * loop() runs on the Arduino "loopTask", which is one FreeRTOS task among ten.
 * It has nothing to do once the real tasks are running, so it sleeps rather
 * than spinning: a busy loop() here would consume a whole core's worth of
 * scheduling slots for nothing.
 */

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "Config.h"
#include "core/AppController.h"
#include "display/DisplayManager.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "utils/Logger.h"

namespace {

/// Last-resort display for a boot that could not complete. Uses the panel
/// directly because the normal UI stack may be exactly what failed.
void showFatalScreen(const char* reason) {
    auto& display = ts::display::DisplayManager::instance();
    if (!display.isReady()) {
        return;
    }

    auto& lcd = display.panel();
    const ts::display::Palette& p = ts::display::theme();

    lcd.fillScreen(p.background);
    lcd.setFont(ts::display::fonts::tiny());
    lcd.setTextDatum(lgfx::textdatum_t::top_center);

    lcd.setTextColor(p.danger);
    lcd.drawString("AVVIO FALLITO", ts::display::layout::SCREEN_W / 2, 40);

    lcd.setTextColor(p.textSecondary);
    lcd.drawString(reason, ts::display::layout::SCREEN_W / 2, 60);
    lcd.drawString("collega USB", ts::display::layout::SCREEN_W / 2, 80);
    lcd.drawString("per i log", ts::display::layout::SCREEN_W / 2, 90);
}

}  // namespace

void setup() {
    auto& app = ts::core::AppController::instance();

    if (!app.begin()) {
        TS_LOGE("MAIN", "boot failed");
        showFatalScreen("init di sistema");
        // Deliberately does not reboot in a loop: a reboot cycle would make
        // the USB console unusable, which is exactly what is needed to work
        // out why the boot failed.
        return;
    }

    if (!app.startTasks()) {
        TS_LOGE("MAIN", "one or more tasks could not be created");
        showFatalScreen("creazione task");
        return;
    }

    TS_LOGI("MAIN", "%s v%s ready", ts::config::FIRMWARE_NAME,
            ts::config::FIRMWARE_VERSION);
}

void loop() {
    // Nothing to do here: the ten application tasks own the device. Sleeping a
    // full second keeps this task out of the scheduler's way entirely.
    vTaskDelay(pdMS_TO_TICKS(1000));
}
