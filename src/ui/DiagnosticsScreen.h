/**
 * @file DiagnosticsScreen.h
 * @brief Hardware inventory, live health, self-tests and recovery actions.
 *
 * Four pages:
 *   1. Hardware - what was found at boot, at which address, and what was not
 *   2. Memory   - SRAM, PSRAM, flash, filesystem, fragmentation
 *   3. Tasks    - stack headroom per task, plus the error counters
 *   4. Tests    - I2C rescan, display pattern, button test, log dump, and the
 *                 filesystem format (behind a confirmation)
 *
 * This is also where the battery statement lives in full words: with no
 * measuring circuit fitted the level is reported as "BAT --", not as a
 * plausible-looking number.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "input/InputEvent.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class DiagnosticsScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Diagnostics; }
    const char* title() const override;

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 500; }

private:
    enum class Page : uint8_t { Hardware = 0, Memory, Tasks, Tests, Count };

    enum class Test : uint8_t {
        ScanI2C = 0,
        DisplayPattern,
        ButtonTest,
        VerifyStorage,
        DumpLog,
        FormatStorage,
        Count,
    };

    void drawHardware(LGFX_Sprite& g);
    void drawMemory(LGFX_Sprite& g);
    void drawTasks(LGFX_Sprite& g);
    void drawTests(LGFX_Sprite& g);
    void drawButtonTest(LGFX_Sprite& g);
    void drawPageDots(LGFX_Sprite& g);

    void runTest(Test test);

    Page    page_      = Page::Hardware;
    uint8_t testIndex_ = 0;

    bool buttonTestActive_ = false;
    /// Bit per button, set the first time each one is seen pressed.
    uint8_t buttonsSeen_ = 0;
    bool    buttonsDown_[static_cast<size_t>(input::Button::Count)] = {false};

    bool confirmFormat_   = false;
    bool confirmSelected_ = false;

    char lastResult_[28] = {0};
    uint32_t lastPaintMs_ = 0;
};

}  // namespace ui
}  // namespace ts
