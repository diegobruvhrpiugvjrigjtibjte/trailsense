/**
 * @file ScriptScreen.h
 * @brief Runs a small user-supplied script (see src/script/) as a live
 *        screen: draw calls and sensor reads only, re-evaluated every tick.
 *
 * Where the script comes from: LittleFS, config::PATH_SCRIPT - written by
 * BleInputServer's SCRIPT characteristic (see its file comment) - so a
 * phone can push a new one without a firmware rebuild. No file yet, or the
 * file fails to parse, falls back to a small built-in demo script rather
 * than an empty screen, so opening this for the first time always shows
 * something working.
 *
 * The script is parsed once, on entry (or on demand via the reload
 * action), not every frame - only interp_.run() happens per tick, which is
 * cheap tree-walking, not lexing+parsing. See script/ScriptInterpreter.h
 * for why the interpreter itself starts every run() from a clean variable
 * table: nothing here tries to give a script memory across frames.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "script/ScriptAst.h"
#include "script/ScriptInterpreter.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class ScriptScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Script; }
    const char* title() const override { return "SCRIPT"; }

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint32_t tickIntervalMs() const override { return 200; }

private:
    void registerHostFunctions();
    /// (Re)loads from LittleFS, falling back to the built-in demo - see the
    /// file comment. Always leaves the screen with *something* runnable.
    void load();

    script::Interpreter interp_;
    script::NodePtr      program_;
    bool                 haveProgram_ = false;
    bool                 usingDemo_   = false;
    char                 statusLine_[48] = {0};   ///< Parse/run error, or empty.

    /// Set at the top of draw() so the draw_* host bindings (registered
    /// once, in onEnter) know which canvas to draw into this frame -
    /// see the file comment on why bindings are not re-registered per frame.
    LGFX_Sprite* canvas_ = nullptr;
    /// Current drawing colour, changed by the script's setcolor() calls and
    /// reset at the top of every draw() - a script cannot leave stray state
    /// that bleeds into the next frame's default.
    uint16_t drawColor_ = 0;

    uint32_t lastPaintMs_ = 0;
};

}  // namespace ui
}  // namespace ts
