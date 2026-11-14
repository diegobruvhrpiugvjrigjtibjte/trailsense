#include "ui/ScriptScreen.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cstdio>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "script/ScriptLexer.h"
#include "script/ScriptParser.h"
#include "storage/StorageManager.h"
#include "utils/Logger.h"

namespace ts {
namespace ui {
namespace {

constexpr const char* kTag = "SCRIPT";

/// Shown the first time this screen opens with nothing loaded yet, and
/// again any time a loaded script fails to parse - so the screen always has
/// something running rather than sitting blank. Exercises every binding
/// below at least once, which doubles as a smoke test.
constexpr const char* kDemoScript =
    "var t = chip_temp();\n"
    "var b = battery_pct();\n"
    "text(2, 18, \"Script demo\");\n"
    "setcolor(140, 140, 150);\n"
    "text(2, 32, \"Chip: \" + str(t) + \" C\");\n"
    "text(2, 44, \"Batt: \" + str(b) + \" %\");\n"
    "setcolor(70, 200, 130);\n"
    "rect(2, 58, 76, 22);\n"
    "text(6, 65, \"OK se vedi questo\");\n";

bool wantNumbers(const std::vector<script::Value>& args, size_t count) {
    if (args.size() != count) return false;
    for (const auto& a : args) {
        if (a.type != script::ValueType::Number) return false;
    }
    return true;
}

}  // namespace

void ScriptScreen::registerHostFunctions() {
    // --- Drawing --------------------------------------------------------
    // All of these silently no-op if called outside draw() (canvas_ is
    // only ever non-null for the duration of one draw() call) rather than
    // erroring - a script cannot control when the interpreter runs it, so
    // that is not a mistake worth failing the whole script over.

    interp_.registerFunction("text", [this](const std::vector<script::Value>& args) {
        if (args.size() != 3 || args[0].type != script::ValueType::Number ||
            args[1].type != script::ValueType::Number || args[2].type != script::ValueType::String) {
            return script::Value::ofError("text(x, y, msg) needs two numbers and a string");
        }
        if (canvas_ != nullptr) {
            canvas_->setFont(display::fonts::tiny());
            canvas_->setTextDatum(lgfx::textdatum_t::top_left);
            canvas_->setTextColor(drawColor_);
            canvas_->drawString(args[2].text.c_str(), static_cast<int32_t>(args[0].number),
                                static_cast<int32_t>(args[1].number));
        }
        return script::Value::ofVoid();
    });

    interp_.registerFunction("setcolor", [this](const std::vector<script::Value>& args) {
        if (!wantNumbers(args, 3)) {
            return script::Value::ofError("setcolor(r, g, b) needs three numbers, 0-255");
        }
        const auto clamp8 = [](double v) {
            return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
        };
        drawColor_ = (canvas_ != nullptr)
                        ? canvas_->color565(clamp8(args[0].number), clamp8(args[1].number),
                                           clamp8(args[2].number))
                        : drawColor_;
        return script::Value::ofVoid();
    });

    interp_.registerFunction("rect", [this](const std::vector<script::Value>& args) {
        if (!wantNumbers(args, 4)) return script::Value::ofError("rect(x, y, w, h) needs four numbers");
        if (canvas_ != nullptr) {
            canvas_->drawRect(static_cast<int32_t>(args[0].number), static_cast<int32_t>(args[1].number),
                              static_cast<int32_t>(args[2].number), static_cast<int32_t>(args[3].number),
                              drawColor_);
        }
        return script::Value::ofVoid();
    });

    interp_.registerFunction("fillrect", [this](const std::vector<script::Value>& args) {
        if (!wantNumbers(args, 4)) {
            return script::Value::ofError("fillrect(x, y, w, h) needs four numbers");
        }
        if (canvas_ != nullptr) {
            canvas_->fillRect(static_cast<int32_t>(args[0].number), static_cast<int32_t>(args[1].number),
                              static_cast<int32_t>(args[2].number), static_cast<int32_t>(args[3].number),
                              drawColor_);
        }
        return script::Value::ofVoid();
    });

    interp_.registerFunction("line", [this](const std::vector<script::Value>& args) {
        if (!wantNumbers(args, 4)) {
            return script::Value::ofError("line(x1, y1, x2, y2) needs four numbers");
        }
        if (canvas_ != nullptr) {
            canvas_->drawLine(static_cast<int32_t>(args[0].number), static_cast<int32_t>(args[1].number),
                              static_cast<int32_t>(args[2].number), static_cast<int32_t>(args[3].number),
                              drawColor_);
        }
        return script::Value::ofVoid();
    });

    interp_.registerFunction("circle", [this](const std::vector<script::Value>& args) {
        if (!wantNumbers(args, 3)) return script::Value::ofError("circle(x, y, r) needs three numbers");
        if (canvas_ != nullptr) {
            canvas_->drawCircle(static_cast<int32_t>(args[0].number), static_cast<int32_t>(args[1].number),
                                static_cast<int32_t>(args[2].number), drawColor_);
        }
        return script::Value::ofVoid();
    });

    // --- Conversion -------------------------------------------------------
    // The language itself never coerces number<->string (see
    // ScriptInterpreter.h) - this is the escape hatch a script needs to
    // build a display string out of a sensor reading at all.
    interp_.registerFunction("str", [](const std::vector<script::Value>& args) {
        if (args.size() != 1) return script::Value::ofError("str(x) needs exactly one argument");
        return script::Value::ofString(args[0].describe());
    });

    // --- Sensors ------------------------------------------------------------
    interp_.registerFunction("chip_temp", [](const std::vector<script::Value>&) {
        return script::Value::ofNumber(
            static_cast<double>(core::SystemState::instance().health().chipTemperatureC));
    });
    interp_.registerFunction("chip_temp_valid", [](const std::vector<script::Value>&) {
        return script::Value::ofBool(core::SystemState::instance().health().chipTemperatureValid);
    });
    interp_.registerFunction("battery_pct", [](const std::vector<script::Value>&) {
        const sensors::BatteryData batt = core::SystemState::instance().battery();
        return script::Value::ofNumber(batt.valid ? static_cast<double>(batt.percent) : -1.0);
    });
    interp_.registerFunction("gps_sats", [](const std::vector<script::Value>&) {
        return script::Value::ofNumber(core::SystemState::instance().gpsFix().satellites);
    });
    interp_.registerFunction("gps_valid", [](const std::vector<script::Value>&) {
        return script::Value::ofBool(core::SystemState::instance().gpsFix().valid);
    });
    interp_.registerFunction("speed_kmh", [](const std::vector<script::Value>&) {
        return script::Value::ofNumber(
            static_cast<double>(core::SystemState::instance().gpsFix().speedMs) * 3.6);
    });
    interp_.registerFunction("uptime_s", [](const std::vector<script::Value>&) {
        return script::Value::ofNumber(static_cast<double>(millis() / 1000U));
    });
}

void ScriptScreen::load() {
    program_.reset();
    haveProgram_ = false;
    usingDemo_   = false;
    statusLine_[0] = '\0';

    std::string source;
    {
        storage::StorageManager::Lock lock;
        if (lock.held() && LittleFS.exists(config::PATH_SCRIPT)) {
            File f = LittleFS.open(config::PATH_SCRIPT, "r");
            if (f) {
                source.reserve(f.size());
                while (f.available()) {
                    source += static_cast<char>(f.read());
                }
                f.close();
            }
        }
    }

    if (source.empty()) {
        source     = kDemoScript;
        usingDemo_ = true;
    }

    std::vector<script::Token> tokens = script::tokenize(source);
    script::Parser parser(std::move(tokens));
    program_ = parser.parseProgram();

    if (program_) {
        haveProgram_ = true;
        return;
    }

    // A saved script that fails to parse falls back to the demo too - a
    // broken custom script must never leave this screen just showing
    // nothing, or a mistake in the script would look like a screen crash.
    TS_LOGW(kTag, "script parse error: %s", parser.errorMessage().c_str());
    std::snprintf(statusLine_, sizeof(statusLine_), "riga %d: %s", parser.errorLine(),
                  parser.errorMessage().c_str());

    if (!usingDemo_) {
        script::Parser demoParser(script::tokenize(kDemoScript));
        program_     = demoParser.parseProgram();
        haveProgram_ = static_cast<bool>(program_);
        usingDemo_   = true;
    }
}

void ScriptScreen::onEnter(void* arg) {
    (void)arg;
    registerHostFunctions();
    load();
    markDirty();
}

bool ScriptScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    if (event.button == input::Button::Ok) {
        // Reload on demand - the natural "I just pushed a new one over BLE,
        // show it now" action without waiting to leave and re-enter.
        load();
        markDirty();
        return true;
    }
    return false;
}

void ScriptScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;
    if (nowMs - lastPaintMs_ >= tickIntervalMs()) {
        lastPaintMs_ = nowMs;
        markDirty();
    }
}

void ScriptScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    drawColor_ = p.textPrimary;
    canvas_    = &g;

    if (haveProgram_) {
        const script::Value result = interp_.run(*program_);
        if (result.isError()) {
            std::snprintf(statusLine_, sizeof(statusLine_), "%s", result.text.c_str());
        }
    }
    canvas_ = nullptr;

    if (statusLine_[0] != '\0') {
        display::widgets::drawCenteredTiny(g, display::layout::SCREEN_H - 10, statusLine_,
                                           p.danger);
    } else if (usingDemo_) {
        display::widgets::drawCenteredTiny(g, display::layout::SCREEN_H - 10, "demo (OK: ricarica)",
                                           p.textDisabled);
    }
}

}  // namespace ui
}  // namespace ts
