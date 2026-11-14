#include "ui/DiagnosticsScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "board/BoardDiagnostics.h"
#include "board/I2CBus.h"
#include "core/EventBus.h"
#include "core/SystemState.h"
#include "display/DisplayManager.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "navigation/TrackRecorder.h"
#include "storage/StorageManager.h"
#include "storage/TrackStorage.h"
#include "ui/ScreenManager.h"
#include "utils/Logger.h"
#include "utils/MemoryUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 9;

const char* testLabel(uint8_t index) {
    switch (index) {
        case 0:  return "Scansione I2C";
        case 1:  return "Test schermo";
        case 2:  return "Test pulsanti";
        case 3:  return "Verifica memoria";
        case 4:  return "Log su USB";
        case 5:  return "FORMATTA memoria";
        default: return "-";
    }
}

}  // namespace

const char* DiagnosticsScreen::title() const {
    switch (page_) {
        case Page::Memory: return "MEMORIA";
        case Page::Tasks:  return "TASK";
        case Page::Tests:  return "TEST";
        case Page::Hardware:
        default:           return "HARDWARE";
    }
}

uint16_t DiagnosticsScreen::accentColor() const {
    return display::theme().success;
}

void DiagnosticsScreen::onEnter(void* arg) {
    (void)arg;
    buttonTestActive_ = false;
    confirmFormat_    = false;
    markDirty();
}

void DiagnosticsScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Tests
// -----------------------------------------------------------------------------

void DiagnosticsScreen::runTest(Test test) {
    auto& screens = ScreenManager::instance();
    const display::Palette& p = display::theme();

    switch (test) {
        case Test::ScanI2C: {
            const uint8_t found = board::BoardDiagnostics::scanI2C();
            std::snprintf(lastResult_, sizeof(lastResult_), "%u dispositivi I2C", found);
            screens.showToast(lastResult_, (found > 0) ? p.success : p.danger, 2500);
            break;
        }

        case Test::DisplayPattern:
            // Blocking on purpose and only from an explicit user action: the
            // whole point is to look at the panel while nothing else draws.
            display::DisplayManager::instance().runSelfTest();
            screens.requestRedraw();
            std::snprintf(lastResult_, sizeof(lastResult_), "Test schermo eseguito");
            break;

        case Test::ButtonTest:
            buttonTestActive_ = true;
            buttonsSeen_      = 0;
            for (size_t i = 0; i < static_cast<size_t>(input::Button::Count); ++i) {
                buttonsDown_[i] = false;
            }
            break;

        case Test::VerifyStorage: {
            auto& sm = storage::StorageManager::instance();
            if (!sm.isMounted()) {
                std::snprintf(lastResult_, sizeof(lastResult_), "FS non montato");
                screens.showToast(lastResult_, p.danger, 2500);
                break;
            }
            const uint8_t tracks = storage::TrackStorage::instance().trackCount();
            std::snprintf(lastResult_, sizeof(lastResult_), "%u percorsi, %u%% usato",
                          tracks, sm.usedPercent());
            screens.showToast(lastResult_, p.success, 2500);
            break;
        }

        case Test::DumpLog: {
            const size_t count = log::recentCount();
            char line[log::LINE_MAX_LENGTH];
            Serial.println();
            Serial.println("--- log ---");
            for (size_t i = 0; i < count; ++i) {
                if (log::recentLine(i, line, sizeof(line))) {
                    Serial.println(line);
                }
            }
            Serial.println("--- fine ---");
            std::snprintf(lastResult_, sizeof(lastResult_), "%u righe su USB",
                          static_cast<unsigned>(count));
            screens.showToast(lastResult_, p.info, 2500);
            break;
        }

        case Test::FormatStorage:
            // A recording writes through this exact filesystem on its own
            // task (see TrackRecorder::flush()); formatting out from under
            // it mid-write is far worse than the usual "storage busy" retry,
            // so this is refused outright rather than just contended for the
            // lock - matching CommandConsole's own refuseIfRecording() for
            // the same command over serial.
            if (nav::TrackRecorder::instance().isActive()) {
                screens.showToast("Ferma la registrazione prima di formattare",
                                  p.danger, 3000);
                break;
            }
            confirmFormat_   = true;
            confirmSelected_ = false;
            break;

        default:
            break;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool DiagnosticsScreen::handleInput(const input::InputEvent& event) {
    // The button test needs the raw press and release events, not just the
    // actionable ones, so it is handled before the usual filter.
    if (buttonTestActive_) {
        const size_t index = static_cast<size_t>(event.button);
        if (index < static_cast<size_t>(input::Button::Count)) {
            if (event.type == input::EventType::Press) {
                buttonsDown_[index] = true;
                buttonsSeen_ |= static_cast<uint8_t>(1U << index);
            } else if (event.type == input::EventType::Release) {
                buttonsDown_[index] = false;
            }
        }
        // Leaving the test needs a long LEFT, so that testing LEFT itself does
        // not immediately end the test.
        if (event.button == input::Button::Left &&
            event.type == input::EventType::LongPress) {
            buttonTestActive_ = false;
        }
        markDirty();
        return true;
    }

    if (!input::isActionable(event.type)) {
        return false;
    }

    if (confirmFormat_) {
        switch (event.button) {
            case input::Button::Up:
            case input::Button::Down:
                confirmSelected_ = !confirmSelected_;
                break;
            case input::Button::Ok:
                if (confirmSelected_) {
                    if (storage::StorageManager::instance().formatAndMount()) {
                        ScreenManager::instance().showToast("Memoria formattata",
                                                            display::theme().warning,
                                                            3000);
                    } else {
                        ScreenManager::instance().showToast("Formattazione fallita",
                                                            display::theme().danger,
                                                            3000);
                    }
                } else {
                    // OK on the default (safe) selection used to close the
                    // dialog with no feedback at all - indistinguishable from
                    // an OK that silently did nothing useful. Say so, so
                    // "nothing visibly happened" is never mistaken for "it
                    // formatted".
                    ScreenManager::instance().showToast("Formattazione annullata",
                                                        display::theme().info, 1500);
                }
                confirmFormat_ = false;
                break;
            case input::Button::Left:
                confirmFormat_ = false;
                break;
            default:
                break;
        }
        markDirty();
        return true;
    }

    const uint8_t pageCount = static_cast<uint8_t>(Page::Count);

    switch (event.button) {
        case input::Button::Right:
            page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) % pageCount);
            markDirty();
            return true;

        case input::Button::Up:
            if (page_ == Page::Tests) {
                testIndex_ = static_cast<uint8_t>(
                    (testIndex_ + static_cast<uint8_t>(Test::Count) - 1) %
                    static_cast<uint8_t>(Test::Count));
            } else {
                page_ = static_cast<Page>((static_cast<uint8_t>(page_) + pageCount - 1) %
                                          pageCount);
            }
            markDirty();
            return true;

        case input::Button::Down:
            if (page_ == Page::Tests) {
                testIndex_ = static_cast<uint8_t>(
                    (testIndex_ + 1) % static_cast<uint8_t>(Test::Count));
            } else {
                page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) % pageCount);
            }
            markDirty();
            return true;

        case input::Button::Ok:
            if (page_ == Page::Tests) {
                runTest(static_cast<Test>(testIndex_));
            } else {
                page_ = Page::Tests;
            }
            markDirty();
            return true;

        default:
            return false;
    }
}

// -----------------------------------------------------------------------------
// Pages
// -----------------------------------------------------------------------------

void DiagnosticsScreen::drawHardware(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const board::BootReport& r = board::BoardDiagnostics::report();
    const auto& caps = core::SystemState::instance().capabilities();
    const core::SystemHealth h = core::SystemState::instance().health();

    int16_t y = BODY_Y + 1;
    char buf[20];

    display::widgets::drawKeyValue(g, y, "Chip", r.chipModel);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u @ %lu MHz", r.chipCores,
                  static_cast<unsigned long>(r.cpuFreqMhz));
    display::widgets::drawKeyValue(g, y, "Core", buf);
    y += ROW_H;

    if (h.chipTemperatureValid) {
        // Explicitly labelled "chip": it is the die, not the air - see
        // BoardDiagnostics::readChipTemperature().
        std::snprintf(buf, sizeof(buf), "%.0f C", static_cast<double>(h.chipTemperatureC));
        display::widgets::drawKeyValueColored(
            g, y, "T chip", buf, (h.chipTemperatureC >= 85.0f) ? p.warning : p.textPrimary);
        y += ROW_H;
    }

    display::widgets::drawKeyValue(g, y, "FW", r.firmwareVersion);
    y += ROW_H + 2;

    display::widgets::drawKeyValueColored(g, y, "Schermo", caps.display ? "OK" : "KO",
                                          caps.display ? p.success : p.danger);
    y += ROW_H;

    if (caps.envSensor) {
        std::snprintf(buf, sizeof(buf), "0x%02X", r.envAddress);
        display::widgets::drawKeyValueColored(g, y, r.envChipName, buf, p.success);
    } else {
        display::widgets::drawKeyValueColored(g, y, "BME280", "assente", p.danger);
    }
    y += ROW_H;

    if (caps.imu) {
        std::snprintf(buf, sizeof(buf), "0x%02X", r.imuAddress);
        display::widgets::drawKeyValueColored(g, y, "MPU6050", buf, p.success);
    } else {
        display::widgets::drawKeyValueColored(g, y, "MPU6050", "assente", p.danger);
    }
    y += ROW_H;

    display::widgets::drawKeyValueColored(g, y, "GPS", caps.gps ? "UART ok" : "KO",
                                          caps.gps ? p.success : p.danger);
    y += ROW_H;

    display::widgets::drawKeyValueColored(g, y, "Memoria",
                                          caps.storage ? "montata" : "KO",
                                          caps.storage ? p.success : p.danger);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%u trovati", r.i2cDeviceCount);
    display::widgets::drawKeyValue(g, y, "I2C", buf);
    y += ROW_H;

    // The battery statement, in full words because there is room here.
    if (caps.battery) {
        const sensors::BatteryData batt = core::SystemState::instance().battery();
        if (batt.valid) {
            std::snprintf(buf, sizeof(buf), "%.2f V  %d%%",
                          static_cast<double>(batt.voltage), batt.percent);
            display::widgets::drawKeyValueColored(g, y, "Batteria", buf, p.textPrimary);
        } else {
            display::widgets::drawKeyValueColored(g, y, "Batteria", "in lettura...",
                                                  p.warning);
        }
    } else {
        display::widgets::drawKeyValueColored(g, y, "Batteria", "BAT --", p.textDisabled);
    }
    y += ROW_H;
    if (!caps.battery) {
        g.setFont(display::fonts::tiny());
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(p.textDisabled);
        g.drawString("nessun partitore:", 3, y);
        y += 8;
        g.drawString("livello non misurabile", 3, y);
        y += 10;
    }

    display::widgets::drawKeyValueColored(
        g, y, "Reset", r.resetReasonName,
        r.resetWasAbnormal ? p.warning : p.textSecondary);
}

void DiagnosticsScreen::drawMemory(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const core::SystemHealth h = core::SystemState::instance().health();
    auto& sm = storage::StorageManager::instance();

    int16_t y = BODY_Y + 1;
    char buf[20];

    display::widgets::drawSectionHeader(g, y, "SRAM INTERNA");
    y += 11;

    mem::formatBytes(buf, sizeof(buf), h.memory.heapFree);
    display::widgets::drawKeyValue(g, y, "Libera", buf);
    y += ROW_H;
    mem::formatBytes(buf, sizeof(buf), h.memory.heapMinFree);
    display::widgets::drawKeyValueColored(
        g, y, "Minimo", buf, (h.memory.heapMinFree > 20000U) ? p.textPrimary : p.warning);
    y += ROW_H;
    mem::formatBytes(buf, sizeof(buf), h.memory.heapLargestBlock);
    display::widgets::drawKeyValue(g, y, "Blocco max", buf);
    y += ROW_H;
    std::snprintf(buf, sizeof(buf), "%u %%", mem::heapFragmentationPercent(h.memory));
    display::widgets::drawKeyValue(g, y, "Framment.", buf);
    y += ROW_H + 2;

    display::widgets::drawSectionHeader(g, y, "PSRAM");
    y += 11;
    if (h.memory.psramPresent) {
        mem::formatBytes(buf, sizeof(buf), h.memory.psramTotal);
        display::widgets::drawKeyValueColored(g, y, "Totale", buf, p.success);
        y += ROW_H;
        mem::formatBytes(buf, sizeof(buf), h.memory.psramFree);
        display::widgets::drawKeyValue(g, y, "Libera", buf);
        y += ROW_H;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Stato", "ASSENTE", p.danger);
        y += ROW_H;
        g.setFont(display::fonts::tiny());
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(p.textDisabled);
        g.drawString("modo ridotto attivo", 3, y);
        y += 10;
    }
    y += 2;

    display::widgets::drawSectionHeader(g, y, "MEMORIA FILE");
    y += 11;
    if (sm.isMounted()) {
        mem::formatBytes(buf, sizeof(buf), sm.totalBytes());
        display::widgets::drawKeyValue(g, y, "Totale", buf);
        y += ROW_H;
        mem::formatBytes(buf, sizeof(buf), sm.freeBytes());
        display::widgets::drawKeyValueColored(
            g, y, "Libera", buf, sm.isLowOnSpace() ? p.danger : p.textPrimary);
        y += ROW_H;
        display::widgets::drawProgressBar(g, 3, y + 1, SCREEN_W - 6, 6,
                                          sm.usedPercent(),
                                          (sm.usedPercent() > 90) ? p.danger : p.accent);
        y += 10;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Stato", "NON MONTATA", p.danger);
        y += ROW_H;
    }

    mem::formatBytes(buf, sizeof(buf), h.memory.sketchSize);
    display::widgets::drawKeyValue(g, y, "Firmware", buf);
}

void DiagnosticsScreen::drawTasks(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const core::SystemHealth h = core::SystemState::instance().health();

    int16_t y = BODY_Y + 1;
    char buf[16];

    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setTextColor(p.textSecondary);
    g.drawString("task", 3, y);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString("stack lib", SCREEN_W - 3, y);
    y += ROW_H + 1;

    for (uint8_t i = 0; i < h.taskCount && i < core::MAX_TRACKED_TASKS; ++i) {
        if (y + ROW_H > SCREEN_H - 34) {
            break;
        }
        const core::TaskHealth& t = h.tasks[i];
        mem::formatBytes(buf, sizeof(buf), t.stackFreeBytes);
        // Amber below the warning threshold: a task that has come this close to
        // its stack limit will overflow on the day something takes longer.
        const uint16_t color =
            (t.stackFreeBytes < config::TASK_STACK_WARN_BYTES) ? p.danger
                                                               : p.textPrimary;
        display::widgets::drawKeyValueColored(g, y, t.name, buf, color);
        y += ROW_H;
    }

    y += 2;
    display::widgets::drawSectionHeader(g, y, "ERRORI");
    y += 11;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(h.i2cErrors));
    display::widgets::drawKeyValueColored(g, y, "I2C", buf,
                                          (h.i2cErrors > 0) ? p.warning : p.textPrimary);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(h.storageErrors));
    display::widgets::drawKeyValueColored(
        g, y, "Memoria", buf, (h.storageErrors > 0) ? p.danger : p.textPrimary);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(h.inputDropped));
    display::widgets::drawKeyValue(g, y, "Input persi", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(h.fps));
    display::widgets::drawKeyValue(g, y, "FPS", buf);
    y += ROW_H;

    std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(h.uptimeSeconds));
    display::widgets::drawKeyValue(g, y, "Uptime", buf);
}

void DiagnosticsScreen::drawButtonTest(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    display::widgets::drawCenteredTiny(g, BODY_Y + 4, "premi ogni tasto",
                                       p.textSecondary);

    static const char* kNames[5] = {"SU", "GIU", "SIN", "DES", "OK"};
    int16_t y = BODY_Y + 18;

    for (uint8_t i = 0; i < 5; ++i) {
        const bool seen = (buttonsSeen_ & (1U << i)) != 0;
        const bool down = buttonsDown_[i];

        uint16_t color = p.textDisabled;
        const char* state = "-";
        if (down) {
            color = p.accent;
            state = "PREMUTO";
        } else if (seen) {
            color = p.success;
            state = "OK";
        }
        display::widgets::drawKeyValueColored(g, y, kNames[i], state, color);
        y += 13;
    }

    const bool allSeen = (buttonsSeen_ & 0x1F) == 0x1F;
    display::widgets::drawCenteredTiny(g, y + 6,
                                       allSeen ? "tutti funzionanti" : "in attesa",
                                       allSeen ? p.success : p.warning);

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "SIN lungo per uscire",
                                       p.textDisabled);
}

void DiagnosticsScreen::drawTests(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    if (buttonTestActive_) {
        drawButtonTest(g);
        return;
    }

    int16_t y = BODY_Y + 2;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Test::Count); ++i) {
        const bool destructive = (i == static_cast<uint8_t>(Test::FormatStorage));
        display::widgets::drawListRow(g, y, 15, testLabel(i), nullptr, i == testIndex_,
                                      destructive ? p.danger : accentColor());
        y += 16;
    }

    if (lastResult_[0] != '\0') {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 20, lastResult_,
                                           p.textSecondary);
    }
    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per eseguire",
                                       p.textDisabled);
}

void DiagnosticsScreen::drawPageDots(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const uint8_t count = static_cast<uint8_t>(Page::Count);
    const int16_t cx = SCREEN_W / 2;
    for (uint8_t i = 0; i < count; ++i) {
        const int16_t x = static_cast<int16_t>(cx - (count - 1) * 4 + i * 8);
        g.fillCircle(x, SCREEN_H - 3, 1,
                     (i == static_cast<uint8_t>(page_)) ? p.accent : p.textDisabled);
    }
}

void DiagnosticsScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    switch (page_) {
        case Page::Memory: drawMemory(g);   break;
        case Page::Tasks:  drawTasks(g);    break;
        case Page::Tests:  drawTests(g);    break;
        case Page::Hardware:
        default:           drawHardware(g); break;
    }

    if (!buttonTestActive_) {
        drawPageDots(g);
    }

    if (confirmFormat_) {
        display::widgets::drawConfirmDialog(g, "FORMATTARE?", "Cancella TUTTI",
                                            "percorsi e dati", "FORMATTA", "ANNULLA",
                                            confirmSelected_, true);
    }
}

}  // namespace ui
}  // namespace ts
