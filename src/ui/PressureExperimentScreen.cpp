#include "ui/PressureExperimentScreen.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "sensors/Barometry.h"
#include "ui/KeyboardScreen.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 15;

storage::ExperimentInfo g_selectedExperiment;

}  // namespace

storage::ExperimentInfo* PressureExperimentScreen::selectedExperiment() {
    return &g_selectedExperiment;
}

uint16_t PressureExperimentScreen::accentColor() const {
    return display::theme().info;
}

void PressureExperimentScreen::onEnter(void* arg) {
    (void)arg;
    reload();
    markDirty();
}

void PressureExperimentScreen::reload() {
    count_ = storage::ExperimentStorage::instance().listExperiments(items_, MAX_LISTED);

    const uint8_t total = static_cast<uint8_t>(count_ + 1);   // +1 for "new"
    if (selected_ >= total) {
        selected_ = static_cast<uint8_t>(total - 1);
    }
    if (selected_ < firstVisible_) {
        firstVisible_ = selected_;
    } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
    }
    if (total <= VISIBLE_ROWS) {
        firstVisible_ = 0;
    }
}

void PressureExperimentScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)nowMs;
    (void)dtSeconds;
    const sensors::EnvironmentData env = core::SystemState::instance().environment();
    // Repaint when the live pressure readout would change by a whole hPa.
    if (std::fabs(env.pressurePa - lastPressurePa_) >= 100.0f) {
        lastPressurePa_ = env.pressurePa;
        markDirty();
    }
}

// -----------------------------------------------------------------------------
// Creation
// -----------------------------------------------------------------------------

void PressureExperimentScreen::onNameEntered(void* context, const char* text,
                                             bool accepted) {
    auto* self = static_cast<PressureExperimentScreen*>(context);
    if (self == nullptr || !accepted) {
        return;
    }
    self->createExperiment((text != nullptr && text[0] != '\0') ? text : "Esperimento");
}

void PressureExperimentScreen::startCreation() {
    char suggestion[24];
    struct tm t;
    if (timeutil::localTime(t)) {
        std::snprintf(suggestion, sizeof(suggestion), "Esp %02d-%02d", t.tm_mday,
                      t.tm_mon + 1);
    } else {
        std::snprintf(suggestion, sizeof(suggestion), "Esperimento");
    }

    KeyboardRequest request;
    request.title     = "NOME ESPERIM.";
    request.initial   = suggestion;
    request.maxLength = storage::EXPERIMENT_NAME_CAPACITY - 1;
    request.callback  = &PressureExperimentScreen::onNameEntered;
    request.context   = this;

    KeyboardScreen::configure(request);
    ScreenManager::instance().push(ScreenId::Keyboard);
}

void PressureExperimentScreen::createExperiment(const char* name) {
    // Named newId, not `id`, so it does not shadow Screen::id().
    uint32_t newId = 0;
    if (!storage::ExperimentStorage::instance().create(name, newId)) {
        ScreenManager::instance().showToast("Creazione fallita",
                                            display::theme().danger, 3000);
        return;
    }
    reload();

    // Open the new session straight away: creating one and then having to find
    // it in the list would be a pointless extra step.
    if (storage::ExperimentStorage::instance().findExperiment(newId,
                                                              g_selectedExperiment)) {
        ScreenManager::instance().push(ScreenId::ExperimentDetail,
                                       &g_selectedExperiment);
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool PressureExperimentScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    const uint8_t total = static_cast<uint8_t>(count_ + 1);

    switch (event.button) {
        case input::Button::Up:
            selected_ = static_cast<uint8_t>((selected_ + total - 1) % total);
            break;
        case input::Button::Down:
            selected_ = static_cast<uint8_t>((selected_ + 1) % total);
            break;
        case input::Button::Ok:
        case input::Button::Right:
            if (selected_ == 0) {
                startCreation();
            } else {
                g_selectedExperiment = items_[selected_ - 1];
                ScreenManager::instance().push(ScreenId::ExperimentDetail,
                                               &g_selectedExperiment);
            }
            return true;
        default:
            return false;
    }

    if (selected_ < firstVisible_) {
        firstVisible_ = selected_;
    } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
    }
    markDirty();
    return true;
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void PressureExperimentScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const sensors::EnvironmentData env = core::SystemState::instance().environment();

    display::widgets::drawTitle(g, title(), accentColor());

    // --- Live pressure readout ----------------------------------------------
    int16_t y = BODY_Y + 2;
    char buf[24];
    if (env.valid) {
        std::snprintf(buf, sizeof(buf), "%.2f hPa",
                      static_cast<double>(baro::paToHpa(env.pressurePa)));
        display::widgets::drawCenteredTiny(g, y, buf, p.textPrimary);
    } else {
        display::widgets::drawCenteredTiny(g, y, "sensore n.d.", p.danger);
    }
    y += 11;

    // --- Session list --------------------------------------------------------
    const uint8_t total = static_cast<uint8_t>(count_ + 1);
    char secondary[10];

    for (uint8_t slot = 0; slot < VISIBLE_ROWS; ++slot) {
        const uint8_t index = static_cast<uint8_t>(firstVisible_ + slot);
        if (index >= total) {
            break;
        }
        const int16_t rowY = static_cast<int16_t>(y + slot * ROW_H);
        if (rowY + ROW_H > SCREEN_H - 12) {
            break;
        }

        if (index == 0) {
            display::widgets::drawListRow(g, rowY, ROW_H - 1, "+ Nuovo esperimento",
                                          nullptr, index == selected_, p.success);
        } else {
            const storage::ExperimentInfo& e = items_[index - 1];
            std::snprintf(secondary, sizeof(secondary), "%lu",
                          static_cast<unsigned long>(e.measurementCount));
            display::widgets::drawListRow(g, rowY, ROW_H - 1, e.name, secondary,
                                          index == selected_, accentColor());
        }
    }

    display::widgets::drawScrollbar(g, SCREEN_W - display::layout::SCROLLBAR_W - 1, y,
                                    SCREEN_H - y - 12, total, VISIBLE_ROWS,
                                    firstVisible_);

    // --- Footer --------------------------------------------------------------
    if (count_ == 0) {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "crea il primo",
                                           p.textDisabled);
    } else {
        std::snprintf(buf, sizeof(buf), "%u esperimenti", count_);
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, buf, p.textSecondary);
    }
}

}  // namespace ui
}  // namespace ts
