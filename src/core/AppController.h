/**
 * @file AppController.h
 * @brief Boot sequence, task creation and the glue between every subsystem.
 *
 * ---------------------------------------------------------------------------
 *  BOOT ORDER, AND WHY IT IS THAT ORDER
 * ---------------------------------------------------------------------------
 *   1. Logger      - so that everything after it can report failure.
 *   2. Memory      - PSRAM probe, needed before any large allocation.
 *   3. SystemState / EventBus - the mutexes and queues everything publishes to.
 *   4. Display     - so a failure in step 5 onwards can be shown to the user.
 *   5. Storage     - settings must be loaded before they can be applied.
 *   6. Settings    - applied to the display, the theme, the log level.
 *   7. I2C + sensors - each optional; absence is recorded, never fatal.
 *   8. GPS, WiFi, navigation, console.
 *   9. Screens registered, tasks created, scheduler takes over.
 *
 *  Every step records its result in SystemState::Capabilities. Nothing in this
 *  sequence aborts the boot: a device with a dead barometer is still a working
 *  GPS logger, and it says so on the Diagnostics screen rather than refusing
 *  to start.
 *
 * ---------------------------------------------------------------------------
 *  TASKS
 * ---------------------------------------------------------------------------
 *  Eleven tasks, pinned deliberately. Core 0 carries the WiFi stack, so the
 *  latency-sensitive sensor tasks and the UI live on core 1; only the network,
 *  monitoring, console and web tasks share core 0 with the radio.
 *
 *  Every loop uses vTaskDelayUntil where the rate matters, so a slow iteration
 *  does not push the whole cadence out. No task ever calls delay().
 */

#pragma once

#include <cstdint>

#include "input/InputEvent.h"

namespace ts {
namespace core {

class AppController {
public:
    static AppController& instance();

    /// Run the whole boot sequence. Returns false only if the system is so
    /// broken that no UI could be shown.
    bool begin();

    /// Create the FreeRTOS tasks. Called once, after begin().
    bool startTasks();

    /// Flush everything that must survive a reboot. Called before restarting.
    void shutdown();

    bool isRunning() const { return running_; }

    /**
     * @brief Push a synthetic button event into the same queue the physical
     *        buttons feed, so it reaches every screen exactly like a real
     *        press. Safe to call from any task context, including a BLE
     *        stack callback - see ble/BleInputServer.h, the only caller.
     */
    static void injectInputEvent(const input::InputEvent& event);

private:
    AppController() = default;

    // --- Boot steps ---------------------------------------------------------
    bool initCore();
    bool initDisplay();
    bool initStorage();
    void applySettings();
    bool initSensors();
    bool initGps();
    bool initNavigation();
    bool initNetwork();
    void initBluetooth();
    void initScreens();
    void showBootScreen(const char* message, uint8_t percent);

    // --- Task entry points --------------------------------------------------
    static void inputTask(void* arg);
    static void imuTask(void* arg);
    static void gpsTask(void* arg);
    static void environmentTask(void* arg);
    static void navigationTask(void* arg);
    static void storageTask(void* arg);
    static void uiTask(void* arg);
    static void wifiTask(void* arg);
    static void systemMonitorTask(void* arg);
    static void consoleTask(void* arg);
    static void webTask(void* arg);

    /// Handle a combination event from the input layer.
    static void handleCombo(uint8_t combo);

    /// Recompute the latched alerts from the current state. Runs at 1 Hz.
    static void updateAlerts();

    bool running_ = false;
};

}  // namespace core
}  // namespace ts
