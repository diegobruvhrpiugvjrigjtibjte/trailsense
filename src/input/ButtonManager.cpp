#include "input/ButtonManager.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "Config.h"
#include "board/BoardConfig.h"
#include "utils/Logger.h"

namespace ts {
namespace input {
namespace {

constexpr const char* kTag = "BTN";

constexpr size_t kButtonCount = static_cast<size_t>(Button::Count);

/// GPIO for each Button, in enum order.
const int kPins[kButtonCount] = {
    board::PIN_BTN_UP,
    board::PIN_BTN_DOWN,
    board::PIN_BTN_LEFT,
    board::PIN_BTN_RIGHT,
    board::PIN_BTN_OK,
};

/// How long LEFT+RIGHT must be held together before the reboot combo fires.
constexpr uint32_t kComboRebootHoldMs = 3000;
/// How close together two presses must start to count as deliberate.
constexpr uint32_t kComboWindowMs = 250;

/// Read one pin and translate the electrical level into "pressed".
bool readPressed(int pin) {
    const int level = digitalRead(pin);
    return board::BUTTON_ACTIVE_LOW ? (level == LOW) : (level == HIGH);
}

}  // namespace

const char* buttonName(Button b) {
    switch (b) {
        case Button::Up:    return "UP";
        case Button::Down:  return "DOWN";
        case Button::Left:  return "LEFT";
        case Button::Right: return "RIGHT";
        case Button::Ok:    return "OK";
        default:            return "-";
    }
}

const char* eventTypeName(EventType t) {
    switch (t) {
        case EventType::Press:      return "PRESS";
        case EventType::ShortPress: return "SHORT";
        case EventType::LongPress:  return "LONG";
        case EventType::Repeat:     return "REPEAT";
        case EventType::Release:    return "RELEASE";
        case EventType::ComboFired: return "COMBO";
        default:                    return "?";
    }
}

bool ButtonManager::repeatsWhenHeld(Button b) {
    // Only the two navigation buttons repeat. See the header for why.
    return b == Button::Up || b == Button::Down;
}

bool ButtonManager::begin(void* eventQueue) {
    queue_ = eventQueue;

    for (size_t i = 0; i < kButtonCount; ++i) {
        if (kPins[i] < 0) {
            TS_LOGE(kTag, "%s has no pin assigned", buttonName(static_cast<Button>(i)));
            continue;
        }
        pinMode(kPins[i], board::BUTTON_USE_PULLUP ? INPUT_PULLUP : INPUT);
        states_[i] = ButtonState{};
    }

    // Let the pull-ups settle, then take the initial reading so a button that
    // happens to be held at boot does not register as a fresh press.
    vTaskDelay(pdMS_TO_TICKS(5));
    const uint32_t now = millis();
    for (size_t i = 0; i < kButtonCount; ++i) {
        if (kPins[i] < 0) {
            continue;
        }
        const bool pressed = readPressed(kPins[i]);
        states_[i].rawStable    = pressed;
        states_[i].rawLast      = pressed;
        states_[i].lastChangeMs = now;
        states_[i].pressedAtMs  = pressed ? now : 0;
        states_[i].suppressed   = pressed;   // held at boot: ignore until released
    }

    ready_ = true;
    TS_LOGI(kTag, "buttons up: UP=%d DOWN=%d LEFT=%d RIGHT=%d OK=%d (active %s)",
            board::PIN_BTN_UP, board::PIN_BTN_DOWN, board::PIN_BTN_LEFT,
            board::PIN_BTN_RIGHT, board::PIN_BTN_OK,
            board::BUTTON_ACTIVE_LOW ? "low" : "high");
    return true;
}

void ButtonManager::emit(Button b, EventType type, uint32_t heldMs,
                         uint16_t repeatIndex) {
    if (queue_ == nullptr) {
        return;
    }
    InputEvent ev;
    ev.button      = b;
    ev.type        = type;
    ev.combo       = Combo::None;
    ev.timestampMs = millis();
    ev.heldMs      = heldMs;
    ev.repeatIndex = repeatIndex;

    // Never block: the input task must keep sampling even if the UI task is
    // busy. A dropped event is counted and visible on the Diagnostics screen.
    if (xQueueSend(static_cast<QueueHandle_t>(queue_), &ev, 0) == pdTRUE) {
        ++eventsEmitted_;
    } else {
        ++eventsDropped_;
    }
}

void ButtonManager::emitCombo(Combo combo) {
    if (queue_ == nullptr) {
        return;
    }
    InputEvent ev;
    ev.button      = Button::None;
    ev.type        = EventType::ComboFired;
    ev.combo       = combo;
    ev.timestampMs = millis();

    if (xQueueSend(static_cast<QueueHandle_t>(queue_), &ev, 0) == pdTRUE) {
        ++eventsEmitted_;
    } else {
        ++eventsDropped_;
    }
}

void ButtonManager::poll() {
    if (!ready_) {
        return;
    }
    const uint32_t now = millis();

    // --- Debounce and per-button state machine ------------------------------
    uint8_t downNow = 0;
    for (size_t i = 0; i < kButtonCount; ++i) {
        if (kPins[i] < 0) {
            continue;
        }
        ButtonState& s = states_[i];
        const Button b = static_cast<Button>(i);
        const bool raw = readPressed(kPins[i]);

        if (raw != s.rawLast) {
            s.rawLast      = raw;
            s.lastChangeMs = now;
            continue;   // wait for the level to hold still
        }

        // The level has been steady long enough to be believed.
        if (raw != s.rawStable && (now - s.lastChangeMs) >= config::BTN_DEBOUNCE_MS) {
            s.rawStable = raw;

            if (raw) {
                s.pressedAtMs  = now;
                s.longFired    = false;
                s.repeating    = false;
                s.repeatIndex  = 0;
                s.nextRepeatMs = now + config::BTN_REPEAT_DELAY_MS;
                s.suppressed   = false;
                emit(b, EventType::Press, 0, 0);
            } else {
                const uint32_t held = now - s.pressedAtMs;
                // A click only counts if it was not part of a combination and
                // no long-press or repeat has already acted on this hold.
                if (!s.suppressed && !s.longFired && !s.repeating &&
                    held >= config::BTN_DEBOUNCE_MS) {
                    emit(b, EventType::ShortPress, held, 0);
                }
                emit(b, EventType::Release, held, 0);
                s.pressedAtMs = 0;
                s.longFired   = false;
                s.repeating   = false;
                s.suppressed  = false;
            }
        }

        if (!s.rawStable) {
            continue;
        }
        ++downNow;

        const uint32_t held = now - s.pressedAtMs;

        if (repeatsWhenHeld(b)) {
            // Auto-repeat, accelerating once the user has clearly committed to
            // scrolling a long way.
            if (!s.suppressed && now >= s.nextRepeatMs) {
                s.repeating = true;
                ++s.repeatIndex;
                emit(b, EventType::Repeat, held, s.repeatIndex);

                const uint32_t period = (held >= config::BTN_REPEAT_FAST_AFTER_MS)
                                            ? config::BTN_REPEAT_FAST_PERIOD_MS
                                            : config::BTN_REPEAT_PERIOD_MS;
                s.nextRepeatMs = now + period;
            }
        } else {
            if (!s.suppressed && !s.longFired && held >= config::BTN_LONG_PRESS_MS) {
                s.longFired = true;
                emit(b, EventType::LongPress, held, 0);
            }
        }
    }

    downCount_ = downNow;
    updateCombos(now);
}

void ButtonManager::updateCombos(uint32_t now) {
    const bool up    = states_[static_cast<size_t>(Button::Up)].rawStable;
    const bool down  = states_[static_cast<size_t>(Button::Down)].rawStable;
    const bool left  = states_[static_cast<size_t>(Button::Left)].rawStable;
    const bool right = states_[static_cast<size_t>(Button::Right)].rawStable;

    Combo candidate = Combo::None;
    if (left && right && downCount_ == 2) {
        candidate = Combo::ForceReboot;
    } else if (up && down && downCount_ == 2) {
        candidate = Combo::BacklightCycle;
    }

    if (candidate == Combo::None) {
        comboArmed_     = false;
        comboFired_     = false;
        comboCandidate_ = Combo::None;
        return;
    }

    // Both buttons must have gone down close together. Rolling a thumb from
    // one button to the next is not a combination.
    if (!comboArmed_) {
        uint32_t newestPress = 0;
        uint32_t oldestPress = UINT32_MAX;
        for (size_t i = 0; i < kButtonCount; ++i) {
            if (!states_[i].rawStable) {
                continue;
            }
            const uint32_t at = states_[i].pressedAtMs;
            if (at > newestPress) newestPress = at;
            if (at < oldestPress) oldestPress = at;
        }
        if (newestPress - oldestPress > kComboWindowMs) {
            return;   // too far apart: treat as two separate presses
        }

        comboArmed_     = true;
        comboFired_     = false;
        comboCandidate_ = candidate;
        comboStartMs_   = now;

        // Suppress the individual clicks for every button in the combination.
        for (size_t i = 0; i < kButtonCount; ++i) {
            if (states_[i].rawStable) {
                states_[i].suppressed = true;
            }
        }
    }

    if (comboFired_ || comboCandidate_ != candidate) {
        return;
    }

    if (candidate == Combo::BacklightCycle) {
        comboFired_ = true;
        emitCombo(candidate);
    } else if (candidate == Combo::ForceReboot &&
               (now - comboStartMs_) >= kComboRebootHoldMs) {
        // Deliberately slow: this one throws away the current UI state, so it
        // must be impossible to trigger by fumbling.
        comboFired_ = true;
        TS_LOGW(kTag, "reboot combination held for %lu ms",
                static_cast<unsigned long>(now - comboStartMs_));
        emitCombo(candidate);
    }
}

bool ButtonManager::isDown(Button b) const {
    const size_t i = static_cast<size_t>(b);
    return (i < kButtonCount) && states_[i].rawStable;
}

uint32_t ButtonManager::heldMs(Button b) const {
    const size_t i = static_cast<size_t>(b);
    if (i >= kButtonCount || !states_[i].rawStable) {
        return 0;
    }
    return millis() - states_[i].pressedAtMs;
}

bool ButtonManager::anyDown() const {
    return downCount_ > 0;
}

void ButtonManager::flushQueue() {
    if (queue_ != nullptr) {
        xQueueReset(static_cast<QueueHandle_t>(queue_));
    }
}

void ButtonManager::rawState(bool out[kButtonCount]) const {
    for (size_t i = 0; i < kButtonCount; ++i) {
        out[i] = states_[i].rawStable;
    }
}

}  // namespace input
}  // namespace ts
