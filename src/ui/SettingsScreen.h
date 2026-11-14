/**
 * @file SettingsScreen.h
 * @brief Scrollable settings list with in-place editing.
 *
 * One list, grouped by section headers rather than nested submenus: at four
 * visible rows a submenu tree would cost more presses than it saves.
 *
 * Editing model: UP/DOWN move between entries, OK enters edit mode on the
 * highlighted entry, then UP/DOWN change the value and OK confirms. The value
 * being edited is highlighted, so there is never any doubt about which mode
 * the buttons are in.
 *
 * Every change goes through SettingsStorage::markDirty(), which debounces the
 * write - holding DOWN on the brightness slider produces one flash write three
 * seconds after the user stops, not sixty during.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class SettingsScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Settings; }
    const char* title() const override { return "IMPOSTAZIONI"; }

    void onEnter(void* arg) override;
    void onExit() override;
    bool handleInput(const input::InputEvent& event) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;

private:
    /// The order of this enum is the order of the list.
    enum class Item : uint8_t {
        SectionDisplay = 0,
        Brightness,
        Theme,
        Rotation,
        DimTimeout,
        OffTimeout,

        SectionTime,
        ClockFormat,
        DateFormat,
        Timezone,

        SectionSensors,
        EnvEnabled,
        TempOffset,
        SeaLevel,
        ImuEnabled,
        BatteryEnabled,

        SectionGps,
        MinSatellites,
        MaxHdop,
        GpsRate,

        SectionRecording,
        TrackMinDistance,
        TrackMinInterval,

        SectionNavigation,
        MapOrientation,
        HeadingMinSpeed,

        SectionSystem,
        WifiEnabled,
        WifiOffRecording,
        LogLevel,
        ResetDefaults,

        /// Fixed connection info for the phone-keyboard/phone-speedometer
        /// hotspot (see web/LocalWebServer.h). Display only: activating them
        /// shows a reminder toast rather than entering edit mode, since there
        /// is nothing here to adjust.
        SectionWeb,
        WebSsid,
        WebPassword,
        WebUrl,

        Count,
    };

    static constexpr uint8_t VISIBLE_ROWS = 8;

    static bool isSection(Item item);
    static const char* label(Item item);

    /// Format the current value of @p item for display.
    void  valueText(Item item, char* out, size_t outSize) const;
    /// Apply a step of @p direction (+1 or -1) to @p item.
    void  adjust(Item item, int8_t direction);
    void  activate(Item item);
    void  moveSelection(int8_t direction);

    static void onTimezoneEntered(void* context, const char* text, bool accepted);

    uint8_t selected_     = 1;   ///< starts on the first non-section row
    uint8_t firstVisible_ = 0;
    bool    editing_      = false;
    bool    confirmReset_ = false;
    bool    confirmSelected_ = false;
};

}  // namespace ui
}  // namespace ts
