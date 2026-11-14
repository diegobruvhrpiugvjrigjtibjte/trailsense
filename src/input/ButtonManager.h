/**
 * @file ButtonManager.h
 * @brief Debouncing, long-press, auto-repeat and combination handling.
 *
 * Polled at 100 Hz by the input task. Polling rather than interrupts is the
 * right choice here: mechanical bounce would fire dozens of spurious
 * interrupts per press, and at 100 Hz the worst-case added latency is 10 ms,
 * far below the ~50 ms at which a human notices.
 *
 * ---------------------------------------------------------------------------
 *  EVENT MODEL
 * ---------------------------------------------------------------------------
 *  UP and DOWN repeat when held, and never emit LongPress - holding them means
 *  "keep scrolling", not "do something else".
 *  LEFT, RIGHT and OK emit LongPress and never repeat - holding them is a
 *  distinct command (long LEFT goes Home, long OK opens the context menu).
 *
 *  While two or more buttons are down, the per-button ShortPress on release is
 *  suppressed. Otherwise a deliberate two-button combination would also fire
 *  whatever the individual buttons do, which is the classic way a menu jumps
 *  somewhere unexpected.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "input/InputEvent.h"

namespace ts {
namespace input {

class ButtonManager {
public:
    ButtonManager() = default;

    /**
     * @brief Configure the GPIOs and attach the outgoing event queue.
     * @param eventQueue A FreeRTOS QueueHandle_t of InputEvent, kept opaque
     *        here so this header does not drag in FreeRTOS.
     */
    bool begin(void* eventQueue);

    /// Sample every button and emit any resulting events. Call at ~100 Hz.
    void poll();

    bool     isDown(Button b) const;
    uint32_t heldMs(Button b) const;

    /// True while any button is down. Used to hold off the backlight timeout.
    bool anyDown() const;

    /// Discard queued events, e.g. when entering a destructive confirmation so
    /// a stale click cannot answer it.
    void flushQueue();

    /// Total events pushed since boot, and how many the queue had to drop.
    uint32_t eventsEmitted() const { return eventsEmitted_; }
    uint32_t eventsDropped() const { return eventsDropped_; }

    /// Live GPIO levels, for the button test on the Diagnostics screen.
    void rawState(bool out[static_cast<size_t>(Button::Count)]) const;

private:
    struct ButtonState {
        bool     rawStable    = false;  ///< Debounced level: true == pressed.
        bool     rawLast      = false;  ///< Last sampled level.
        uint32_t lastChangeMs = 0;      ///< When rawLast last differed.
        uint32_t pressedAtMs  = 0;
        bool     longFired    = false;
        bool     repeating    = false;
        uint32_t nextRepeatMs = 0;
        uint16_t repeatIndex  = 0;
        bool     suppressed   = false;  ///< Part of a combination: no click.
    };

    void emit(Button b, EventType type, uint32_t heldMs, uint16_t repeatIndex);
    void emitCombo(Combo combo);
    void updateCombos(uint32_t now);
    static bool repeatsWhenHeld(Button b);

    ButtonState states_[static_cast<size_t>(Button::Count)];
    void*       queue_ = nullptr;
    bool        ready_ = false;

    uint8_t  downCount_       = 0;
    uint32_t comboStartMs_    = 0;
    bool     comboArmed_      = false;
    Combo    comboCandidate_  = Combo::None;
    bool     comboFired_      = false;

    uint32_t eventsEmitted_ = 0;
    uint32_t eventsDropped_ = 0;
};

}  // namespace input
}  // namespace ts
