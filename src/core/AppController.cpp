#include "core/AppController.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "ble/BleInputServer.h"
#include "board/BoardConfig.h"
#include "board/BoardDiagnostics.h"
#include "board/I2CBus.h"
#include "console/CommandConsole.h"
#include "core/EventBus.h"
#include "core/SystemState.h"
#include "display/DisplayManager.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "gps/GPSManager.h"
#include "input/ButtonManager.h"
#include "navigation/TrackNavigator.h"
#include "navigation/TrackRecorder.h"
#include "sensors/BME280Manager.h"
#include "sensors/BatteryManager.h"
#include "sensors/MPU6050Manager.h"
#include "sensors/SensorFusion.h"
#include "storage/ExperimentStorage.h"
#include "storage/SettingsStorage.h"
#include "storage/StorageManager.h"
#include "storage/TrackStorage.h"
#include "ui/CalibrationScreen.h"
#include "ui/DiagnosticsScreen.h"
#include "ui/ExperimentDetailScreen.h"
#include "ui/GPSScreen.h"
#include "ui/HomeScreen.h"
#include "ui/KeyboardScreen.h"
#include "ui/NavigationScreen.h"
#include "ui/PressureExperimentScreen.h"
#include "ui/ScreenManager.h"
#include "ui/ScriptScreen.h"
#include "ui/SensorScreen.h"
#include "ui/SettingsScreen.h"
#include "ui/SpeedScreen.h"
#include "ui/StatusBar.h"
#include "ui/TemperatureScreen.h"
#include "ui/TrackDetailScreen.h"
#include "ui/TrackListScreen.h"
#include "ui/TrackRecorderScreen.h"
#include "ui/WiFiScreen.h"
#include "utils/Logger.h"
#include "utils/MemoryUtils.h"
#include "utils/TimeUtils.h"
#include "web/LocalWebServer.h"
#include "wifi/TimeSyncManager.h"
#include "wifi/WiFiManager.h"

namespace ts {
namespace core {
namespace {

constexpr const char* kTag = "APP";

// --- Subsystems that live for the lifetime of the program --------------------
gps::GPSManager        g_gps;
sensors::SensorFusion  g_fusion;
input::ButtonManager   g_buttons;

// --- Screens: static storage, registered once --------------------------------
ui::HomeScreen               g_homeScreen;
ui::PressureExperimentScreen g_experimentListScreen;
ui::ExperimentDetailScreen   g_experimentDetailScreen;
ui::TemperatureScreen        g_temperatureScreen;
ui::GPSScreen                g_gpsScreen;
ui::SensorScreen             g_sensorScreen;
ui::TrackRecorderScreen      g_trackRecorderScreen;
ui::TrackListScreen          g_trackListScreen;
ui::TrackDetailScreen        g_trackDetailScreen;
ui::NavigationScreen         g_navigationScreen;
ui::SpeedScreen              g_speedScreen;
ui::WiFiScreen               g_wifiScreen;
ui::SettingsScreen           g_settingsScreen;
ui::CalibrationScreen        g_calibrationScreen;
ui::DiagnosticsScreen        g_diagnosticsScreen;
ui::KeyboardScreen           g_keyboardScreen;
ui::ScriptScreen             g_scriptScreen;

// --- Inter-task plumbing -----------------------------------------------------
QueueHandle_t g_inputQueue = nullptr;

/// Task handles, kept so the monitor can read their stack high-water marks.
struct TaskEntry {
    TaskHandle_t handle = nullptr;
    const char*  name   = "";
    uint32_t     stackBytes = 0;
};
TaskEntry g_tasks[MAX_TRACKED_TASKS];
uint8_t   g_taskCount = 0;

void registerTask(TaskHandle_t handle, const char* name, uint32_t stackBytes) {
    if (g_taskCount >= MAX_TRACKED_TASKS) {
        return;
    }
    g_tasks[g_taskCount].handle     = handle;
    g_tasks[g_taskCount].name       = name;
    g_tasks[g_taskCount].stackBytes = stackBytes;
    ++g_taskCount;
}

/// Was WiFi switched off automatically because a recording started?
bool g_wifiSuspendedForRecording = false;

}  // namespace

AppController& AppController::instance() {
    static AppController inst;
    return inst;
}

void AppController::injectInputEvent(const input::InputEvent& event) {
    if (g_inputQueue == nullptr) {
        return;   // called before initCore() has run; nothing to deliver to yet
    }
    // Never blocks, same reasoning as ButtonManager::emit(): a caller that
    // cannot enqueue right now should not be made to wait on the UI task.
    xQueueSend(g_inputQueue, &event, 0);
}

// -----------------------------------------------------------------------------
// Boot
// -----------------------------------------------------------------------------

void AppController::showBootScreen(const char* message, uint8_t percent) {
    auto& display = display::DisplayManager::instance();
    if (!display.isReady() || !display.hasCanvas()) {
        return;
    }

    LGFX_Sprite& g = display.canvas();
    const display::Palette& p = display::theme();

    display::widgets::clearBackground(g);

    g.setFont(display::fonts::body());
    g.setTextColor(p.accent);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.drawString("TrailSense", display::layout::SCREEN_W / 2, 40);

    g.setFont(display::fonts::tiny());
    g.setTextColor(p.textDisabled);
    g.drawString(config::FIRMWARE_VERSION, display::layout::SCREEN_W / 2, 62);

    display::widgets::drawCenteredTiny(g, 90, message, p.textSecondary);
    display::widgets::drawProgressBar(g, 10, 108, display::layout::SCREEN_W - 20, 6,
                                      percent, p.accent);

    display.present();
}

bool AppController::initCore() {
    log::init(115200);
    // The USB CDC port needs a moment before the host enumerates it; without
    // this the first log lines are written into the void.
    vTaskDelay(pdMS_TO_TICKS(300));

    TS_LOGI(kTag, "%s v%s starting", config::FIRMWARE_NAME, config::FIRMWARE_VERSION);

    mem::init();
    timeutil::init();

    if (!SystemState::instance().begin()) {
        TS_LOGE(kTag, "SystemState init failed");
        return false;
    }
    if (!EventBus::instance().begin()) {
        TS_LOGE(kTag, "EventBus init failed");
        return false;
    }

    board::BoardDiagnostics::collectSiliconInfo();

    g_inputQueue = xQueueCreate(config::QUEUE_INPUT_EVENTS, sizeof(input::InputEvent));
    if (g_inputQueue == nullptr) {
        TS_LOGE(kTag, "input queue allocation failed");
        return false;
    }

    return true;
}

bool AppController::initDisplay() {
    const bool ok = display::DisplayManager::instance().begin();
    board::BoardDiagnostics::report().displayOk = ok;
    if (!ok) {
        TS_LOGE(kTag, "display init failed - continuing headless");
    }
    return ok;
}

bool AppController::initStorage() {
    auto& storage = storage::StorageManager::instance();
    const bool mounted = storage.begin();
    board::BoardDiagnostics::collectFilesystemInfo();

    if (!mounted) {
        // Deliberately does NOT format. The user is told on the Diagnostics
        // screen and can format explicitly if they accept losing the data.
        EventBus::instance().publish(EventType::StorageError,
                                     static_cast<uint8_t>(SensorId::Storage));
        EventBus::instance().setAlert(kAlertStorageError, true);
        return false;
    }

    storage::SettingsStorage::instance().begin();
    storage::TrackStorage::instance().begin();
    storage::ExperimentStorage::instance().begin();
    return true;
}

void AppController::applySettings() {
    const storage::Settings& s = storage::SettingsStorage::instance().settings();

    display::setThemeMode(static_cast<display::ThemeMode>(s.themeMode));
    display::DisplayManager::instance().setUserBrightness(s.brightness);
    if (s.rotation != 0) {
        display::DisplayManager::instance().setRotation(s.rotation);
    }
    ui::StatusBar::invalidate();

    log::setRuntimeLevel(static_cast<log::Level>(s.logLevel));
    timeutil::setTimezone(s.timezone);
}

bool AppController::initSensors() {
    auto& caps = SystemState::instance().mutableCapabilities();

    if (!hw::I2CBus::instance().begin(board::PIN_I2C_SDA, board::PIN_I2C_SCL,
                                      board::I2C_FREQUENCY_HZ)) {
        TS_LOGE(kTag, "I2C bus failed - both sensors unavailable");
        caps.envSensor = false;
        caps.imu       = false;
        return false;
    }

    board::BoardDiagnostics::scanI2C();

    const storage::Settings& s = storage::SettingsStorage::instance().settings();

    // --- Environment ---------------------------------------------------------
    // A module switched off in Settings is never even probed: SystemState
    // reports it absent exactly as it would for one that failed to answer,
    // so the rest of the firmware needs no separate "disabled" code path.
    auto& bme = sensors::BME280Manager::instance();
    caps.envSensor = s.envEnabled && bme.begin();
    board::BoardDiagnostics::report().envOk = caps.envSensor;
    if (caps.envSensor) {
        board::BoardDiagnostics::report().envAddress = bme.address();
        std::snprintf(board::BoardDiagnostics::report().envChipName,
                      sizeof(board::BoardDiagnostics::report().envChipName), "%s",
                      (bme.chip() == sensors::EnvChip::BME280) ? "BME280" : "BMP280");

        bme.setTemperatureOffset(s.temperatureOffsetC);
        bme.setPressureOffset(s.pressureOffsetPa);
        if (s.seaLevelPa > 0.0f) {
            bme.setSeaLevelPressure(s.seaLevelPa);
        }
    } else if (s.envEnabled) {
        EventBus::instance().publish(EventType::SensorFault,
                                     static_cast<uint8_t>(SensorId::Environment));
    }

    // --- IMU -----------------------------------------------------------------
    auto& imu = sensors::MPU6050Manager::instance();
    caps.imu = s.imuEnabled && imu.begin();
    board::BoardDiagnostics::report().imuOk = caps.imu;
    if (caps.imu) {
        board::BoardDiagnostics::report().imuAddress = imu.address();
        imu.loadCalibration();

        if (s.imuAxisPreset < static_cast<uint8_t>(sensors::AxisPreset::Count)) {
            imu.setAxisPreset(static_cast<sensors::AxisPreset>(s.imuAxisPreset));
        }
    } else if (s.imuEnabled) {
        EventBus::instance().publish(EventType::SensorFault,
                                     static_cast<uint8_t>(SensorId::Imu));
    }

    // The fusion filter needs to know whether it has an IMU at all: without
    // one it falls back to GPS course and reports roll/pitch as unavailable
    // rather than as zero.
    g_fusion.setImuAvailable(caps.imu);
    g_fusion.setHeadingMinSpeedMs(s.headingMinSpeedMs);
    g_fusion.reset();

    // --- Battery ---------------------------------------------------------------
#if TS_ENABLE_BATTERY_MONITOR
    caps.battery = s.batteryEnabled && sensors::BatteryManager::instance().begin();
#else
    caps.battery = false;
#endif

    return caps.envSensor || caps.imu;
}

bool AppController::initGps() {
    const bool ok = g_gps.begin();
    board::BoardDiagnostics::report().gpsOk = ok;

    auto& caps = SystemState::instance().mutableCapabilities();
    caps.gps = ok;

    // The configured rate is only requested if it is not the default; the
    // driver refuses to claim a rate the module did not acknowledge.
    const storage::Settings& s = storage::SettingsStorage::instance().settings();
    if (ok && s.gpsUpdateRateHz > 1) {
        g_gps.trySetUpdateRate(s.gpsUpdateRateHz);
    }
    g_gps.setHeadingMinSpeedMs(s.headingMinSpeedMs);
    return ok;
}

bool AppController::initNavigation() {
    nav::TrackRecorder::instance().begin();
    const bool ok = nav::TrackNavigator::instance().begin();
    if (!ok) {
        TS_LOGE(kTag, "navigator buffers unavailable: track-back disabled");
    }
    return ok;
}

bool AppController::initNetwork() {
    auto& caps = SystemState::instance().mutableCapabilities();

#if TS_ENABLE_WIFI
    net::WiFiManager::instance().begin();
    net::TimeSyncManager::instance().begin();
    caps.wifi = true;

    const storage::Settings& s = storage::SettingsStorage::instance().settings();
    if (s.wifiEnabled) {
        net::WiFiManager::instance().enable();
        if (s.wifiAutoConnect) {
            net::WiFiManager::instance().autoConnect();
        }
    }
#else
    caps.wifi = false;
#endif

#if TS_ENABLE_CONSOLE
    console::CommandConsole::instance().begin();
#endif
    return caps.wifi;
}

void AppController::initBluetooth() {
    // Unconditional, unlike WiFi: this build has no physical buttons wired
    // (see BoardConfig.h), so BLE is the only way in and cannot wait for a
    // button press that will never come. See ble/BleInputServer.h.
    ble::BleInputServer::instance().begin();
}

void AppController::initScreens() {
    auto& screens = ui::ScreenManager::instance();
    screens.begin();

    screens.registerScreen(&g_homeScreen);
    screens.registerScreen(&g_experimentListScreen);
    screens.registerScreen(&g_experimentDetailScreen);
    screens.registerScreen(&g_temperatureScreen);
    screens.registerScreen(&g_gpsScreen);
    screens.registerScreen(&g_sensorScreen);
    screens.registerScreen(&g_trackRecorderScreen);
    screens.registerScreen(&g_trackListScreen);
    screens.registerScreen(&g_trackDetailScreen);
    screens.registerScreen(&g_navigationScreen);
    screens.registerScreen(&g_speedScreen);
    screens.registerScreen(&g_wifiScreen);
    screens.registerScreen(&g_settingsScreen);
    screens.registerScreen(&g_calibrationScreen);
    screens.registerScreen(&g_diagnosticsScreen);
    screens.registerScreen(&g_keyboardScreen);
    screens.registerScreen(&g_scriptScreen);

    screens.push(ui::ScreenId::Home);
}

bool AppController::begin() {
    if (!initCore()) {
        return false;
    }

    initDisplay();
    showBootScreen("avvio...", 10);

    showBootScreen("memoria", 25);
    const bool storageOk = initStorage();
    if (storageOk) {
        applySettings();
    }

    showBootScreen("sensori", 45);
    initSensors();

    showBootScreen("GPS", 60);
    initGps();

    showBootScreen("navigazione", 72);
    initNavigation();

    showBootScreen("rete", 82);
    initNetwork();

    showBootScreen("bluetooth", 88);
    initBluetooth();

    // Publish the final capability set. Written once, before any task runs.
    SystemState::Capabilities caps = SystemState::instance().capabilities();
    caps.display = board::BoardDiagnostics::report().displayOk;
    caps.storage = storageOk;
    caps.psram   = mem::psramAvailable();
    // caps.battery was already set in initSensors(), from the compile flag,
    // the Settings toggle and whether begin() actually found a plausible
    // reading - not repeated here.
    SystemState::instance().setCapabilities(caps);

    if (!caps.psram) {
        EventBus::instance().publish(EventType::PsramMissing);
        EventBus::instance().setAlert(kAlertNoPsram, true);
    }
    if (!timeutil::isValid()) {
        EventBus::instance().setAlert(kAlertTimeUnset, true);
    }

    showBootScreen("interfaccia", 95);
    g_buttons.begin(g_inputQueue);
    board::BoardDiagnostics::report().buttonsOk = true;

    initScreens();
    board::BoardDiagnostics::logSummary();

    EventBus::instance().publish(EventType::BootComplete);
    return true;
}

void AppController::shutdown() {
    TS_LOGW(kTag, "shutting down");
    nav::TrackRecorder::instance().flush();
    storage::SettingsStorage::instance().save();
}

// =============================================================================
// Tasks
// =============================================================================

void AppController::inputTask(void* arg) {
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_INPUT_MS);

    for (;;) {
        g_buttons.poll();
        vTaskDelayUntil(&wake, period);
    }
}

void AppController::imuTask(void* arg) {
    (void)arg;
    auto& imu = sensors::MPU6050Manager::instance();

    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_IMU_MS);

    for (;;) {
        if (imu.detected()) {
            // With the INT line wired the sample is taken when the chip says
            // it is ready, which removes the beat frequency between our tick
            // and the sensor's own 100 Hz output rate. The timeout means a
            // disconnected INT line degrades to plain polling rather than
            // stalling the task.
            if (imu.interruptActive()) {
                imu.waitForDataReady(config::PERIOD_IMU_MS * 2);
            }
            if (imu.read()) {
                const sensors::ImuSample sample = imu.sample();
                SystemState::instance().publishImu(sample);
                g_fusion.updateImu(sample);
                SystemState::instance().publishAttitude(g_fusion.attitude());
            }
        }
        vTaskDelayUntil(&wake, period);
    }
}

void AppController::gpsTask(void* arg) {
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_GPS_MS);

    bool hadFix = false;

    for (;;) {
        const bool newFix = g_gps.poll();

        const gps::GPSFix fix = g_gps.fix();
        SystemState::instance().publishGps(fix);
        SystemState::instance().publishGpsStats(g_gps.stats());

        if (newFix) {
            // Offer the fix to the fusion filter as a yaw reference. It applies
            // its own gates and will ignore this if the user is not moving.
            g_fusion.updateGps(fix);
            SystemState::instance().publishAttitude(g_fusion.attitude());

            if (!hadFix) {
                hadFix = true;
                EventBus::instance().publish(EventType::GpsFixAcquired);
            }
        } else if (hadFix && !fix.valid &&
                   g_gps.timeSinceFixMs() > config::GPS_FIX_MAX_AGE_MS * 2) {
            hadFix = false;
            EventBus::instance().publish(EventType::GpsFixLost);
        }

        vTaskDelayUntil(&wake, period);
    }
}

void AppController::environmentTask(void* arg) {
    (void)arg;
    auto& bme = sensors::BME280Manager::instance();

    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_ENV_MS);
    uint32_t lastBatteryMs = 0;

    for (;;) {
        if (bme.detected()) {
            if (bme.read()) {
                SystemState::instance().publishEnvironment(bme.data());
            } else {
                sensors::EnvironmentData data = bme.data();
                data.valid = false;
                SystemState::instance().publishEnvironment(data);
            }
        }

        // Battery on its own, much slower cadence (PERIOD_BATTERY_MS), timed
        // by hand rather than given its own task: one more always-running
        // task would outweigh what a 15 s poll actually needs.
        if (SystemState::instance().capabilities().battery) {
            const uint32_t now = millis();
            if (now - lastBatteryMs >= config::PERIOD_BATTERY_MS) {
                lastBatteryMs = now;
                auto& battery = sensors::BatteryManager::instance();
                if (battery.read()) {
                    SystemState::instance().publishBattery(battery.data());
                } else {
                    sensors::BatteryData data = battery.data();
                    data.valid = false;
                    SystemState::instance().publishBattery(data);
                }
            }
        }

        vTaskDelayUntil(&wake, period);
    }
}

void AppController::navigationTask(void* arg) {
    (void)arg;
    auto& recorder  = nav::TrackRecorder::instance();
    auto& navigator = nav::TrackNavigator::instance();
    auto& state     = SystemState::instance();

    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_NAV_MS);
    const float dtSeconds = static_cast<float>(config::PERIOD_NAV_MS) / 1000.0f;

    for (;;) {
        const gps::GPSFix fix = state.gpsFix();
        const sensors::EnvironmentData env = state.environment();
        const sensors::AttitudeData att = state.attitude();

        // The rate-limited heading used for drawing is advanced here, from one
        // place with a known dt, rather than from each screen with its own.
        g_fusion.updateDisplayHeading(dtSeconds);

        // GPSManager::resetJumpFilter() exists specifically so the jump
        // filter does not reject a recording's very first fix just because
        // the device sat idle beforehand (see its own doc comment), but
        // nothing was actually calling it - detect the WaitingFix->Recording
        // edge here, the one place with access to both g_gps and the
        // recorder's state.
        const nav::RecordingState prevRecState = recorder.status().state;
        recorder.update(fix, env, att);
        if (prevRecState == nav::RecordingState::WaitingFix &&
            recorder.status().state == nav::RecordingState::Recording) {
            g_gps.resetJumpFilter();
        }
        state.publishRecording(recorder.status());

        // Runs the actual track load requested by requestLoad(), if any -
        // see TrackNavigator.h for why this must happen here and not on the
        // UI task that made the request.
        navigator.processPendingLoad();
        navigator.update(fix, att);
        state.publishNavigation(navigator.status());

        vTaskDelayUntil(&wake, period);
    }
}

void AppController::storageTask(void* arg) {
    (void)arg;
    auto& settings = storage::SettingsStorage::instance();
    auto& recorder = nav::TrackRecorder::instance();

    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(1000);

    for (;;) {
        // Deferred settings write, if the debounce has expired.
        settings.tick();

        // Safety-net flush: the recorder flushes on its own schedule, but if
        // it has been sitting on buffered points for a long time - a very slow
        // walk - this bounds the exposure to a power loss.
        const nav::RecordingStatus status = recorder.status();
        if (status.state == nav::RecordingState::Recording &&
            status.pointsBuffered > 0 &&
            (millis() - status.lastPointMs) > config::TRACK_FLUSH_INTERVAL_MS * 2) {
            recorder.flush();
        }

        vTaskDelayUntil(&wake, period);
    }
}

void AppController::handleCombo(uint8_t combo) {
    auto& display = display::DisplayManager::instance();
    auto& settings = storage::SettingsStorage::instance();

    switch (static_cast<input::Combo>(combo)) {
        case input::Combo::BacklightCycle: {
            // Step through a few useful levels rather than a continuous ramp:
            // this is meant to be usable with gloves and without looking.
            static const uint8_t kLevels[4] = {100, 70, 35, 10};
            const uint8_t current = display.userBrightness();
            uint8_t next = kLevels[0];
            for (uint8_t i = 0; i < 4; ++i) {
                if (kLevels[i] < current) {
                    next = kLevels[i];
                    break;
                }
            }
            display.setUserBrightness(next);
            settings.mutableSettings().brightness = next;
            settings.markDirty();
            ui::ScreenManager::instance().showToast("Luminosita",
                                                    display::theme().accent, 1200);
            break;
        }

        case input::Combo::ForceReboot:
            TS_LOGW(kTag, "reboot requested by button combination");
            ui::ScreenManager::instance().showToast("Riavvio...",
                                                    display::theme().danger, 800);
            AppController::instance().shutdown();
            vTaskDelay(pdMS_TO_TICKS(400));
            ESP.restart();
            break;

        default:
            break;
    }
}

void AppController::uiTask(void* arg) {
    (void)arg;
    auto& screens = ui::ScreenManager::instance();
    auto& display = display::DisplayManager::instance();
    auto& bus = EventBus::instance();

    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        // --- Input ----------------------------------------------------------
        input::InputEvent event;
        while (xQueueReceive(g_inputQueue, &event, 0) == pdTRUE) {
            // Any button wakes the backlight; the event is still delivered, so
            // the first press after a dim does something rather than being
            // swallowed. Users hate the alternative.
            display.noteActivity();

            if (event.type == input::EventType::ComboFired) {
                handleCombo(static_cast<uint8_t>(event.combo));
                continue;
            }
            screens.handleInput(event);
        }

        // --- System events become toasts -------------------------------------
        SystemEvent sysEvent;
        while (bus.receive(sysEvent, 0)) {
            if (!isUserVisible(sysEvent.type)) {
                continue;
            }
            const char* text = (sysEvent.message[0] != '\0') ? sysEvent.message
                                                             : eventText(sysEvent.type);
            uint16_t color = display::theme().info;
            switch (sysEvent.type) {
                case EventType::SensorFault:
                case EventType::StorageError:
                case EventType::RecordingFailed:
                case EventType::GpsFixLost:
                case EventType::NavigationOffTrack:
                    color = display::theme().danger;
                    break;
                case EventType::GpsWeak:
                case EventType::StorageFull:
                case EventType::HeadingUnreliable:
                case EventType::MeasurementRejected:
                    color = display::theme().warning;
                    break;
                case EventType::GpsFixAcquired:
                case EventType::RecordingStopped:
                case EventType::NavigationArrived:
                case EventType::WifiConnected:
                case EventType::TimeSynced:
                case EventType::MeasurementSaved:
                case EventType::CalibrationComplete:
                    color = display::theme().success;
                    break;
                default:
                    break;
            }
            screens.showToast(text, color, 2200);
        }

        // --- BLE remote: delete requests and TRACKS refresh -------------------
        // Must happen here, on this task's own generous stack, never inside a
        // BLE callback - see ble/BleInputServer.h for why.
        ble::BleInputServer::instance().tick();

        // --- Render ----------------------------------------------------------
        screens.tick();

        // --- Backlight -------------------------------------------------------
        const storage::Settings& settings =
            storage::SettingsStorage::instance().settings();
        // The screen must not blank while the user is walking a route by it.
        const bool keepAwake = nav::TrackRecorder::instance().isRecording() ||
                               nav::TrackNavigator::instance().isActive();
        display.updatePowerSaving(keepAwake ? 0 : settings.dimAfterMs,
                                  keepAwake ? 0 : settings.offAfterMs);

        // This loop always paces at UI_TICK_MS: input handling, BLE, toasts
        // and transition animations all need that responsiveness regardless
        // of which screen is showing. A screen's tickIntervalMs() still
        // matters - ScreenManager::tick() uses it to throttle just that
        // screen's own update() calls - but it must never gate the whole
        // loop the way it used to, or every button press and every in-flight
        // slide animation stalls for however slowly the current screen's
        // sensors need refreshing (500 ms on Home, for example).
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(config::UI_TICK_MS));
    }
}

void AppController::wifiTask(void* arg) {
    (void)arg;
#if TS_ENABLE_WIFI
    auto& wifi = net::WiFiManager::instance();
    auto& sync = net::TimeSyncManager::instance();

    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(100);

    bool wasConnected = false;

    for (;;) {
        wifi.tick();
        sync.tick();

        net::WiFiStatus status = wifi.status();
        status.ntpSynced  = sync.isSynced();
        status.lastSyncUtc = sync.lastSyncUtc();
        status.timeSource = timeutil::status().source;
        SystemState::instance().publishWiFi(status);

        // Sync the clock automatically the first time a connection comes up.
        if (status.isConnected() && !wasConnected) {
            wasConnected = true;
            sync.requestSync();
        } else if (!status.isConnected()) {
            wasConnected = false;
        }

        // Turn the radio off while recording, unless the user opted out.
        // 80 mA of scanning during a four-hour walk is a real cost.
        const storage::Settings& settings =
            storage::SettingsStorage::instance().settings();
        const bool recording = nav::TrackRecorder::instance().isRecording();

        if (settings.wifiOffWhileRecording && recording && wifi.isEnabled()) {
            TS_LOGI(kTag, "recording started: turning WiFi off to save power");
            wifi.disable();
            g_wifiSuspendedForRecording = true;
        } else if (g_wifiSuspendedForRecording && !recording) {
            g_wifiSuspendedForRecording = false;
            if (settings.wifiEnabled) {
                wifi.enable();
                if (settings.wifiAutoConnect) {
                    wifi.autoConnect();
                }
            }
        }

        vTaskDelayUntil(&wake, period);
    }
#else
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
#endif
}

void AppController::updateAlerts() {
    auto& bus = EventBus::instance();
    auto& state = SystemState::instance();

    const gps::GPSFix fix = state.gpsFix();
    const sensors::AttitudeData att = state.attitude();
    const auto& caps = state.capabilities();

    // GPS: "weak" means we have a fix but a poor one; "lost" means we had one
    // and no longer do. Both only apply once the receiver has spoken at all.
    const bool gpsPresent = (fix.status != gps::GPSStatus::NoModule);
    bus.setAlert(kAlertGpsWeak,
                 gpsPresent && fix.hasPosition && !fix.valid);
    bus.setAlert(kAlertGpsLost,
                 gpsPresent && (fix.status == gps::GPSStatus::NoData));

    bus.setAlert(kAlertStorageLow, storage::StorageManager::instance().isLowOnSpace());

    const sensors::EnvironmentData env = state.environment();
    const sensors::ImuSample imu = state.imu();
    const bool sensorFault = (caps.envSensor && env.status == sensors::SensorStatus::Fault) ||
                             (caps.imu && imu.status == sensors::SensorStatus::Fault);
    bus.setAlert(kAlertSensorFault, sensorFault);

    // Only complain about a stale heading when something actually depends on
    // it; on the temperature screen it would be noise.
    const bool headingMatters = nav::TrackNavigator::instance().isActive();
    bus.setAlert(kAlertHeadingStale,
                 headingMatters && att.quality == sensors::HeadingQuality::Stale);

    bus.setAlert(kAlertTimeUnset, !timeutil::isValid());
}

void AppController::systemMonitorTask(void* arg) {
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_MONITOR_MS);

    for (;;) {
        SystemHealth health;
        health.memory        = mem::snapshot();
        health.uptimeSeconds = millis() / 1000U;
        health.cpuFreqMhz    = ESP.getCpuFreqMHz();
        health.fps           = ui::ScreenManager::instance().fps();
        health.framePresentMicros =
            display::DisplayManager::instance().lastPresentMicros();

        health.i2cErrors     = hw::I2CBus::instance().errorCount();
        health.storageErrors = storage::StorageManager::instance().writeErrors();
        health.inputDropped  = g_buttons.eventsDropped();
        health.storageUsedPct   = storage::StorageManager::instance().usedPercent();
        health.storageFreeBytes = storage::StorageManager::instance().freeBytes();

        float chipTemp = 0.0f;
        health.chipTemperatureValid =
            board::BoardDiagnostics::readChipTemperature(chipTemp);
        health.chipTemperatureC = chipTemp;

        // Stack high-water marks. uxTaskGetStackHighWaterMark returns the
        // minimum free stack ever seen, in words on this port.
        health.taskCount = g_taskCount;
        for (uint8_t i = 0; i < g_taskCount && i < MAX_TRACKED_TASKS; ++i) {
            TaskHealth& t = health.tasks[i];
            std::strncpy(t.name, g_tasks[i].name, sizeof(t.name) - 1);
            t.name[sizeof(t.name) - 1] = '\0';
            t.stackSizeBytes = g_tasks[i].stackBytes;

            if (g_tasks[i].handle != nullptr) {
                const UBaseType_t words =
                    uxTaskGetStackHighWaterMark(g_tasks[i].handle);
                t.stackFreeBytes = static_cast<uint32_t>(words) * sizeof(StackType_t);
                t.alive = true;

                if (t.stackFreeBytes < config::TASK_STACK_WARN_BYTES) {
                    TS_LOGW(kTag, "task %s has only %lu bytes of stack left", t.name,
                            static_cast<unsigned long>(t.stackFreeBytes));
                }
            }
        }

        SystemState::instance().publishHealth(health);
        updateAlerts();

        // A heap that has fallen this low is heading for an allocation failure;
        // better to see it in the log than to debug the crash afterwards.
        if (health.memory.heapFree < 25000U) {
            TS_LOGW(kTag, "internal heap low: %lu bytes free",
                    static_cast<unsigned long>(health.memory.heapFree));
        }

        vTaskDelayUntil(&wake, period);
    }
}

void AppController::consoleTask(void* arg) {
    (void)arg;
#if TS_ENABLE_CONSOLE
    auto& console = console::CommandConsole::instance();
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_CONSOLE_MS);

    for (;;) {
        console.tick();
        vTaskDelayUntil(&wake, period);
    }
#else
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
#endif
}

void AppController::webTask(void* arg) {
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config::PERIOD_WEB_MS);

    // Idle almost all the time: the phone-keyboard and phone-speedometer
    // hotspot only exists while KeyboardScreen or SpeedScreen have switched
    // it on, see web/LocalWebServer.h.
    for (;;) {
        if (web::LocalWebServer::instance().isActive()) {
            web::LocalWebServer::instance().tick();
        }
        vTaskDelayUntil(&wake, period);
    }
}

// -----------------------------------------------------------------------------
// Task creation
// -----------------------------------------------------------------------------

bool AppController::startTasks() {
    TaskHandle_t handle = nullptr;
    bool ok = true;

    struct Spec {
        TaskFunction_t fn;
        const char*    name;
        uint32_t       stack;
        uint32_t       priority;
        int            core;
    };

    const Spec specs[] = {
        {&AppController::inputTask,        "Input",   config::STACK_INPUT,
         config::PRIO_INPUT,   config::CORE_SENSORS},
        {&AppController::imuTask,          "IMU",     config::STACK_IMU,
         config::PRIO_IMU,     config::CORE_SENSORS},
        {&AppController::gpsTask,          "GPS",     config::STACK_GPS,
         config::PRIO_GPS,     config::CORE_SENSORS},
        {&AppController::environmentTask,  "Env",     config::STACK_ENV,
         config::PRIO_ENV,     config::CORE_SENSORS},
        {&AppController::navigationTask,   "Nav",     config::STACK_NAV,
         config::PRIO_NAV,     config::CORE_SENSORS},
        {&AppController::storageTask,      "Storage", config::STACK_STORAGE,
         config::PRIO_STORAGE, config::CORE_SYSTEM},
        {&AppController::uiTask,           "UI",      config::STACK_UI,
         config::PRIO_UI,      config::CORE_UI},
        {&AppController::wifiTask,         "WiFi",    config::STACK_WIFI,
         config::PRIO_WIFI,    config::CORE_SYSTEM},
        {&AppController::systemMonitorTask, "Monitor", config::STACK_MONITOR,
         config::PRIO_MONITOR, config::CORE_SYSTEM},
        {&AppController::consoleTask,      "Console", config::STACK_CONSOLE,
         config::PRIO_CONSOLE, config::CORE_SYSTEM},
        {&AppController::webTask,          "Web",     config::STACK_WEB,
         config::PRIO_WEB,     config::CORE_SYSTEM},
    };

    for (const Spec& spec : specs) {
        const BaseType_t result = xTaskCreatePinnedToCore(
            spec.fn, spec.name, spec.stack, nullptr, spec.priority, &handle, spec.core);
        if (result != pdPASS) {
            TS_LOGE(kTag, "could not create task %s", spec.name);
            ok = false;
            continue;
        }
        registerTask(handle, spec.name, spec.stack);
        TS_LOGD(kTag, "task %s started: %lu B stack, prio %lu, core %d", spec.name,
                static_cast<unsigned long>(spec.stack),
                static_cast<unsigned long>(spec.priority), spec.core);
    }

    running_ = ok;
    TS_LOGI(kTag, "%u task(s) running", g_taskCount);
    return ok;
}

}  // namespace core
}  // namespace ts
