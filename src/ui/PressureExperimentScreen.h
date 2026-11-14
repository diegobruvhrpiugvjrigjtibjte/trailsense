/**
 * @file PressureExperimentScreen.h
 * @brief List of pressure/altitude experiment sessions, and creation of new ones.
 *
 * An experiment is a named series of deliberate measurements - one per floor
 * of a building, one per switchback of a climb. This screen manages the
 * sessions; ExperimentDetailScreen is where measurements are taken and
 * analysed.
 *
 * Everything needed is on the device: the barometer measures, the GPS supplies
 * the one altitude needed to calibrate, and the maths runs here. No phone app
 * and no website are involved at any point.
 */

#pragma once

#include <cstdint>

#include "storage/ExperimentStorage.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class PressureExperimentScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::PressureExperiment; }
    const char* title() const override { return "PRESSIONE"; }

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 500; }

    /// The session the user opened, read by ExperimentDetailScreen.
    static storage::ExperimentInfo* selectedExperiment();

private:
    static constexpr uint8_t MAX_LISTED   = 32;
    static constexpr uint8_t VISIBLE_ROWS = 5;

    static void onNameEntered(void* context, const char* text, bool accepted);

    void reload();
    void startCreation();
    void createExperiment(const char* name);

    storage::ExperimentInfo items_[MAX_LISTED];
    uint8_t count_        = 0;
    /// Index 0 is the "new experiment" entry, so the list starts at 1.
    uint8_t selected_     = 0;
    uint8_t firstVisible_ = 0;

    float    lastPressurePa_ = 0.0f;
};

}  // namespace ui
}  // namespace ts
