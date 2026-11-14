/**
 * @file InputEvent.h
 * @brief The vocabulary of the five-button interface.
 *
 * Every screen reacts to these events and nothing else: no screen ever reads a
 * GPIO. That keeps the debouncing, the repeat logic and the combination
 * handling in exactly one place, and makes screens testable in principle
 * without any hardware.
 */

#pragma once

#include <cstdint>

namespace ts {
namespace input {

enum class Button : uint8_t {
    Up = 0,
    Down,
    Left,    ///< Also BACK
    Right,   ///< Also NEXT
    Ok,      ///< Also SELECT
    Count,
    None = 0xFF,
};

/// Multi-button shortcuts. Deliberately few: each one is a chance to fire
/// something unintended with cold hands.
enum class Combo : uint8_t {
    None = 0,
    BacklightCycle,  ///< UP + DOWN: step through brightness levels.
    ForceReboot,     ///< LEFT + RIGHT held: flush storage and restart.
};

enum class EventType : uint8_t {
    /// Button went down. Emitted immediately after debouncing, for feedback.
    Press = 0,
    /// Released before the long-press threshold. This is the normal "click".
    ShortPress,
    /// Held past the threshold. Emitted once, while the button is still down.
    LongPress,
    /// Auto-repeat tick while UP or DOWN is held.
    Repeat,
    /// Button went up. Always emitted last, whatever came before.
    Release,
    /// A recognised multi-button shortcut fired; see InputEvent::combo.
    ComboFired,
};

struct InputEvent {
    Button    button      = Button::None;
    EventType type        = EventType::Press;
    Combo     combo       = Combo::None;
    uint32_t  timestampMs = 0;
    /// How long the button had been held when the event was generated.
    uint32_t  heldMs      = 0;
    /// Index within the current auto-repeat burst; 0 for non-repeat events.
    uint16_t  repeatIndex = 0;
};

const char* buttonName(Button b);
const char* eventTypeName(EventType t);

/// True for the events a menu should treat as "the user chose to move/act".
/// ShortPress, LongPress and Repeat qualify; Press and Release do not, so a
/// screen does not act twice on one physical click.
constexpr bool isActionable(EventType t) {
    return t == EventType::ShortPress || t == EventType::LongPress ||
           t == EventType::Repeat;
}

}  // namespace input
}  // namespace ts
