#include "ui/ExperimentDetailScreen.h"

#include <Arduino.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Config.h"
#include "core/EventBus.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "sensors/Barometry.h"
#include "ui/KeyboardScreen.h"
#include "ui/ScreenManager.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t ROW_H = 13;
constexpr uint8_t VISIBLE_ROWS = 7;

/// Length of the integration window.
constexpr uint32_t ACQUIRE_WINDOW_MS =
    static_cast<uint32_t>(config::EXPERIMENT_SAMPLE_COUNT) *
    config::EXPERIMENT_SAMPLE_PERIOD_MS;

}  // namespace

const char* ExperimentDetailScreen::title() const {
    switch (view_) {
        case View::Graph: return "GRAFICO";
        case View::Stats: return "ANALISI";
        case View::Measurements:
        default:          return "MISURE";
    }
}

uint16_t ExperimentDetailScreen::accentColor() const {
    return display::theme().info;
}

void ExperimentDetailScreen::onEnter(void* arg) {
    if (arg != nullptr) {
        info_ = *static_cast<storage::ExperimentInfo*>(arg);
    }
    modal_ = Modal::None;
    reload();
    markDirty();
}

void ExperimentDetailScreen::reload() {
    // Refresh the header too: the reference may have been set since the list
    // was built.
    storage::ExperimentInfo fresh;
    if (storage::ExperimentStorage::instance().findExperiment(info_.id, fresh)) {
        info_ = fresh;
    }

    count_ = storage::ExperimentStorage::instance().readMeasurements(info_.id, items_,
                                                                     MAX_LOADED);
    stats_ = storage::ExperimentStorage::computeStats(items_, count_);

    for (uint16_t i = 0; i < count_; ++i) {
        plotAltitude_[i] = items_[i].altitudeBaroM;
        plotPressure_[i] = baro::paToHpa(items_[i].pressurePa);
    }

    const uint16_t total = static_cast<uint16_t>(count_ + 1);
    if (selected_ >= total) {
        selected_ = static_cast<uint8_t>(total - 1);
    }
    if (selected_ < firstVisible_) {
        firstVisible_ = selected_;
    } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
        firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
    }
}

// -----------------------------------------------------------------------------
// Reference (calibration)
// -----------------------------------------------------------------------------

void ExperimentDetailScreen::onQnhEntered(void* context, const char* text,
                                          bool accepted) {
    auto* self = static_cast<ExperimentDetailScreen*>(context);
    if (self == nullptr || !accepted || text == nullptr) {
        return;
    }

    const double hpa = std::strtod(text, nullptr);
    const float pa = static_cast<float>(hpa * 100.0);
    if (!baro::isPlausiblePressure(pa)) {
        ScreenManager::instance().showToast("Valore non valido",
                                            display::theme().danger, 2500);
        return;
    }

    if (storage::ExperimentStorage::instance().setReference(
            self->info_.id, pa, storage::ReferenceMode::ManualQnh)) {
        self->reload();
        ScreenManager::instance().showToast("QNH impostato",
                                            display::theme().success);
    }
    self->markDirty();
}

void ExperimentDetailScreen::ensureReference(float gpsAltitude, bool gpsUsable) {
    if (info_.referenceMode != storage::ReferenceMode::Uncalibrated) {
        return;   // the session already has a reference; never change it midway
    }
    if (!gpsUsable) {
        return;   // mode A needs a GPS altitude; the user can still set mode B
    }

    const sensors::EnvironmentData env = core::SystemState::instance().environment();
    if (!env.valid) {
        return;
    }

    float qnh = 0.0f;
    if (!baro::seaLevelPressureFromAltitude(env.pressurePa, gpsAltitude, qnh)) {
        return;
    }
    if (storage::ExperimentStorage::instance().setReference(
            info_.id, qnh, storage::ReferenceMode::AutoFromGps)) {
        reload();
        ScreenManager::instance().showToast("Calibrato da GPS",
                                            display::theme().success, 2500);
    }
}

// -----------------------------------------------------------------------------
// Acquisition
// -----------------------------------------------------------------------------

void ExperimentDetailScreen::startAcquisition() {
    const sensors::EnvironmentData env = core::SystemState::instance().environment();
    if (!env.valid) {
        ScreenManager::instance().showToast("Sensore non pronto",
                                            display::theme().danger, 2500);
        return;
    }
    if (count_ >= MAX_LOADED) {
        ScreenManager::instance().showToast("Sessione piena",
                                            display::theme().warning, 2500);
        return;
    }

    sampleCount_    = 0;
    sampleTempSum_  = 0.0f;
    sampleHumSum_   = 0.0f;
    acquireStartMs_ = millis();
    lastSampleMs_   = 0;
    modal_          = Modal::Acquiring;
    markDirty();
}

void ExperimentDetailScreen::finishAcquisition() {
    if (sampleCount_ < MIN_SAMPLES) {
        modal_ = Modal::None;
        ScreenManager::instance().showToast("Troppi pochi campioni",
                                            display::theme().danger, 2500);
        core::EventBus::instance().publish(core::EventType::MeasurementRejected);
        return;
    }

    auto& state = core::SystemState::instance();
    const gps::GPSFix fix = state.gpsFix();
    const sensors::EnvironmentData env = state.environment();

    const float mean = math::mean(samples_, sampleCount_);
    const float sd   = math::standardDeviation(samples_, sampleCount_);

    // Establish the session reference on the first measurement if it can be
    // done automatically.
    ensureReference(fix.altitudeM, fix.valid && fix.hasAltitude);

    pending_ = storage::Measurement{};
    pending_.timestampUtc  = static_cast<uint32_t>(timeutil::nowUtc());
    pending_.pressurePa    = mean;
    pending_.pressureStdPa = sd;
    pending_.temperatureC  = sampleTempSum_ / static_cast<float>(sampleCount_);
    pending_.humidityPct   = sampleHumSum_ / static_cast<float>(sampleCount_);
    pending_.sampleCount   = sampleCount_;
    pending_.seaLevelPa    = info_.seaLevelPa;

    if (fix.valid) {
        pending_.latitude     = fix.latitude;
        pending_.longitude    = fix.longitude;
        pending_.altitudeGpsM = fix.altitudeM;
        pending_.satellites   = fix.satellites;
        pending_.hdop         = fix.hdop;
        pending_.flags |= storage::kMeasGpsValid;
    }
    if (env.hasHumidity) {
        pending_.flags |= storage::kMeasHasHum;
    }

    // Barometric altitude, computed only if the session has a reference.
    if (info_.referenceMode != storage::ReferenceMode::Uncalibrated &&
        info_.seaLevelPa > 0.0f) {
        float altitude = 0.0f;
        if (baro::altitudeFromPressure(mean, info_.seaLevelPa, altitude)) {
            pending_.altitudeBaroM = altitude;
            pending_.seaLevelPa    = info_.seaLevelPa;
            pending_.flags |= storage::kMeasHasAlt;
        }
    }

    pendingStable_ = (sd <= config::EXPERIMENT_MAX_STDDEV_PA);
    if (pendingStable_) {
        pending_.flags |= storage::kMeasStable;
    }

    // Explicit, not left over from whatever a previous, unrelated modal
    // (e.g. ConfirmDeletePoint, which defaults this same shared field to
    // false) happened to leave modalConfirmSelected_ at. A just-acquired
    // sample defaults to SALVA - the user spent the acquisition time on
    // purpose, so keeping it is the expected outcome, not the one that
    // needs a deliberate press.
    modalConfirmSelected_ = true;
    modal_ = Modal::ReviewSample;
    markDirty();
}

void ExperimentDetailScreen::saveCurrentSample() {
    if (storage::ExperimentStorage::instance().addMeasurement(info_.id, pending_)) {
        reload();
        selected_ = static_cast<uint8_t>(count_);   // highlight the new point
        ScreenManager::instance().showToast("Misura salvata",
                                            display::theme().success);
        core::EventBus::instance().publish(core::EventType::MeasurementSaved);
    } else {
        ScreenManager::instance().showToast("Salvataggio fallito",
                                            display::theme().danger, 3000);
    }
    modal_ = Modal::None;
    markDirty();
}

void ExperimentDetailScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;

    if (modal_ != Modal::Acquiring) {
        return;
    }

    const sensors::EnvironmentData env = core::SystemState::instance().environment();

    // Collect each genuinely new publication. Sampling the same cached reading
    // repeatedly would shrink the standard deviation towards zero and make an
    // unstable measurement look precise.
    if (env.valid && env.timestampMs != lastSampleMs_ && sampleCount_ < MAX_SAMPLES) {
        lastSampleMs_ = env.timestampMs;
        samples_[sampleCount_] = env.pressurePa;
        sampleTempSum_ += env.temperatureC;
        sampleHumSum_  += env.humidityPct;
        ++sampleCount_;
        markDirty();
    }

    if (nowMs - acquireStartMs_ >= ACQUIRE_WINDOW_MS) {
        finishAcquisition();
        return;
    }
    markDirty();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool ExperimentDetailScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }
    auto& screens = ScreenManager::instance();

    switch (modal_) {
        case Modal::Acquiring:
            // Only cancelling is possible while integrating.
            if (event.button == input::Button::Left ||
                event.button == input::Button::Ok) {
                modal_ = Modal::None;
                screens.showToast("Misura annullata", display::theme().warning);
                markDirty();
            }
            return true;

        case Modal::ReviewSample:
            switch (event.button) {
                case input::Button::Up:
                case input::Button::Down:
                    modalConfirmSelected_ = !modalConfirmSelected_;
                    break;
                case input::Button::Ok:
                    if (modalConfirmSelected_) {
                        saveCurrentSample();
                    } else {
                        modal_ = Modal::None;
                        core::EventBus::instance().publish(
                            core::EventType::MeasurementRejected);
                    }
                    break;
                case input::Button::Left:
                    modal_ = Modal::None;
                    break;
                default:
                    break;
            }
            markDirty();
            return true;

        case Modal::ConfirmDeletePoint:
            switch (event.button) {
                case input::Button::Up:
                case input::Button::Down:
                    modalConfirmSelected_ = !modalConfirmSelected_;
                    break;
                case input::Button::Ok:
                    if (modalConfirmSelected_ && selected_ > 0) {
                        if (storage::ExperimentStorage::instance().deleteMeasurement(
                                info_.id, static_cast<uint16_t>(selected_ - 1))) {
                            reload();
                            screens.showToast("Misura eliminata",
                                              display::theme().warning);
                        }
                    }
                    modal_ = Modal::None;
                    break;
                case input::Button::Left:
                    modal_ = Modal::None;
                    break;
                default:
                    break;
            }
            markDirty();
            return true;

        case Modal::ChooseReference:
            switch (event.button) {
                case input::Button::Up:
                case input::Button::Down:
                    referenceChoice_ = static_cast<uint8_t>((referenceChoice_ + 1) % 2);
                    break;
                case input::Button::Ok: {
                    modal_ = Modal::None;
                    if (referenceChoice_ == 0) {
                        const gps::GPSFix fix = core::SystemState::instance().gpsFix();
                        if (fix.valid && fix.hasAltitude) {
                            // Force a recalibration: clear then re-derive.
                            storage::ExperimentStorage::instance().setReference(
                                info_.id, 0.0f, storage::ReferenceMode::Uncalibrated);
                            reload();
                            ensureReference(fix.altitudeM, true);
                        } else {
                            screens.showToast("GPS non disponibile",
                                              display::theme().warning, 2500);
                        }
                    } else {
                        char initial[12];
                        std::snprintf(initial, sizeof(initial), "%.1f",
                                      static_cast<double>(
                                          (info_.seaLevelPa > 0.0f)
                                              ? baro::paToHpa(info_.seaLevelPa)
                                              : baro::paToHpa(baro::ISA_SEA_LEVEL_PA)));
                        KeyboardRequest request;
                        request.title     = "QNH in hPa";
                        request.initial   = initial;
                        request.maxLength = 8;
                        request.callback  = &ExperimentDetailScreen::onQnhEntered;
                        request.context   = this;
                        KeyboardScreen::configure(request);
                        screens.push(ScreenId::Keyboard);
                    }
                    break;
                }
                case input::Button::Left:
                    modal_ = Modal::None;
                    break;
                default:
                    break;
            }
            markDirty();
            return true;

        default:
            break;
    }

    // --- No modal ------------------------------------------------------------
    const uint16_t total = static_cast<uint16_t>(count_ + 1);

    switch (event.button) {
        case input::Button::Up:
            if (view_ == View::Measurements) {
                selected_ = static_cast<uint8_t>((selected_ + total - 1) % total);
                if (selected_ < firstVisible_) {
                    firstVisible_ = selected_;
                } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
                    firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
                }
            }
            markDirty();
            return true;

        case input::Button::Down:
            if (view_ == View::Measurements) {
                selected_ = static_cast<uint8_t>((selected_ + 1) % total);
                if (selected_ < firstVisible_) {
                    firstVisible_ = selected_;
                } else if (selected_ >= firstVisible_ + VISIBLE_ROWS) {
                    firstVisible_ = static_cast<uint8_t>(selected_ - VISIBLE_ROWS + 1);
                }
            }
            markDirty();
            return true;

        case input::Button::Right:
            view_ = static_cast<View>((static_cast<uint8_t>(view_) + 1) %
                                      static_cast<uint8_t>(View::Count));
            markDirty();
            return true;

        case input::Button::Ok:
            if (event.type == input::EventType::LongPress) {
                if (view_ == View::Measurements && selected_ > 0) {
                    modal_ = Modal::ConfirmDeletePoint;
                    modalConfirmSelected_ = false;
                } else {
                    modal_ = Modal::ChooseReference;
                    referenceChoice_ = 0;
                }
            } else if (view_ == View::Measurements && selected_ == 0) {
                startAcquisition();
            } else if (view_ != View::Measurements) {
                startAcquisition();
            }
            markDirty();
            return true;

        default:
            return false;
    }
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void ExperimentDetailScreen::drawAcquiring(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    const uint32_t elapsed = millis() - acquireStartMs_;
    const uint8_t percent = static_cast<uint8_t>(
        math::minOf<uint32_t>((elapsed * 100U) / ACQUIRE_WINDOW_MS, 100U));

    char line1[24];
    char line2[24];
    std::snprintf(line1, sizeof(line1), "%u campioni", sampleCount_);

    // A live standard deviation, so the user can see the reading settle and
    // knows to stop breathing on the sensor.
    if (sampleCount_ >= 2) {
        std::snprintf(line2, sizeof(line2), "dev %.1f Pa",
                      static_cast<double>(math::standardDeviation(samples_, sampleCount_)));
    } else {
        std::snprintf(line2, sizeof(line2), "tieni fermo");
    }

    display::widgets::drawMessageBox(g, "MISURAZIONE", line1, line2);
    display::widgets::drawProgressBar(g, 10, SCREEN_H / 2 + 22, SCREEN_W - 20, 6,
                                      percent, p.accent);
}

void ExperimentDetailScreen::drawReview(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    char line1[24];
    char line2[24];
    std::snprintf(line1, sizeof(line1), "%.2f hPa",
                  static_cast<double>(baro::paToHpa(pending_.pressurePa)));
    if (pendingStable_) {
        std::snprintf(line2, sizeof(line2), "dev %.1f Pa OK",
                      static_cast<double>(pending_.pressureStdPa));
    } else {
        std::snprintf(line2, sizeof(line2), "INSTABILE %.1f Pa",
                      static_cast<double>(pending_.pressureStdPa));
    }

    display::widgets::drawConfirmDialog(g, "SALVARE?", line1, line2, "SALVA", "SCARTA",
                                        modalConfirmSelected_, false);

    if (!pendingStable_) {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 12, "lettura poco stabile",
                                           p.warning);
    }
}

void ExperimentDetailScreen::drawMeasurements(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    int16_t y = BODY_Y + 1;
    char secondary[12];
    char label[20];

    const uint16_t total = static_cast<uint16_t>(count_ + 1);

    for (uint8_t slot = 0; slot < VISIBLE_ROWS; ++slot) {
        const uint16_t index = static_cast<uint16_t>(firstVisible_ + slot);
        if (index >= total) {
            break;
        }
        const int16_t rowY = static_cast<int16_t>(y + slot * ROW_H);
        if (rowY + ROW_H > SCREEN_H - 20) {
            break;
        }

        if (index == 0) {
            display::widgets::drawListRow(g, rowY, ROW_H - 1, "+ Nuova misura", nullptr,
                                          index == selected_, p.success);
            continue;
        }

        const storage::Measurement& m = items_[index - 1];
        std::snprintf(label, sizeof(label), "%u  %.1f hPa", m.index,
                      static_cast<double>(baro::paToHpa(m.pressurePa)));
        if (m.has(storage::kMeasHasAlt)) {
            std::snprintf(secondary, sizeof(secondary), "%.0fm",
                          static_cast<double>(m.altitudeBaroM));
        } else {
            std::snprintf(secondary, sizeof(secondary), "--");
        }
        display::widgets::drawListRow(g, rowY, ROW_H - 1, label, secondary,
                                      index == selected_,
                                      m.has(storage::kMeasStable) ? accentColor()
                                                                  : p.warning);
    }

    display::widgets::drawScrollbar(g, SCREEN_W - display::layout::SCROLLBAR_W - 1, y,
                                    SCREEN_H - y - 20, total, VISIBLE_ROWS,
                                    firstVisible_);

    // Reference state: the single most important thing to know about a session.
    char footer[26];
    if (info_.referenceMode == storage::ReferenceMode::Uncalibrated) {
        display::widgets::drawCenteredTiny(g, SCREEN_H - 19, "NON CALIBRATO", p.warning);
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK lungo per QNH",
                                           p.textDisabled);
    } else {
        std::snprintf(footer, sizeof(footer), "%s %.1f",
                      storage::referenceModeName(info_.referenceMode),
                      static_cast<double>(baro::paToHpa(info_.seaLevelPa)));
        display::widgets::drawCenteredTiny(g, SCREEN_H - 19, footer, p.textSecondary);
        std::snprintf(footer, sizeof(footer), "%u misure", count_);
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, footer, p.textDisabled);
    }
}

void ExperimentDetailScreen::drawGraph(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();

    // Axes: altitude on x, pressure on y, exactly as the specification asks.
    display::widgets::GraphFit fit;
    fit.valid     = stats_.fitValid;
    fit.slope     = stats_.slopeHpaPerM;
    fit.intercept = stats_.interceptHpa;

    const int16_t graphY = BODY_Y + 12;
    const int16_t graphH = 80;

    g.setFont(display::fonts::tiny());
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setTextColor(p.textSecondary);
    g.drawString("hPa", 3, BODY_Y + 2);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString("quota m", SCREEN_W - 3, graphY + graphH + 2);

    display::widgets::drawScatterGraph(g, 3, graphY, SCREEN_W - 6, graphH,
                                       plotAltitude_, plotPressure_, count_,
                                       p.graphLine, true, fit);

    char buf[26];
    int16_t y = static_cast<int16_t>(graphY + graphH + 12);

    if (count_ == 0) {
        display::widgets::drawCenteredTiny(g, y, "nessuna misura", p.textDisabled);
        return;
    }

    std::snprintf(buf, sizeof(buf), "P %.1f-%.1f",
                  static_cast<double>(baro::paToHpa(stats_.pressureMinPa)),
                  static_cast<double>(baro::paToHpa(stats_.pressureMaxPa)));
    display::widgets::drawCenteredTiny(g, y, buf, p.textSecondary);
    y += 9;

    std::snprintf(buf, sizeof(buf), "H %.0f-%.0f m",
                  static_cast<double>(stats_.altitudeMinM),
                  static_cast<double>(stats_.altitudeMaxM));
    display::widgets::drawCenteredTiny(g, y, buf, p.textSecondary);
    y += 9;

    if (stats_.fitValid) {
        std::snprintf(buf, sizeof(buf), "r=%.3f", static_cast<double>(stats_.correlation));
        display::widgets::drawCenteredTiny(g, y, buf, p.accent);
    }
}

void ExperimentDetailScreen::drawStats(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    int16_t y = BODY_Y + 2;
    char buf[20];

    if (count_ == 0) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y, "Nessuna misura",
                                         "da analizzare");
        return;
    }

    std::snprintf(buf, sizeof(buf), "%u", count_);
    display::widgets::drawKeyValue(g, y, "Misure", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                baro::paToHpa(stats_.pressureMinPa)));
    display::widgets::drawKeyValue(g, y, "P min", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                baro::paToHpa(stats_.pressureMaxPa)));
    display::widgets::drawKeyValue(g, y, "P max", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                baro::paToHpa(stats_.pressureMeanPa)));
    display::widgets::drawKeyValue(g, y, "P media", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(
                                                baro::paToHpa(stats_.deltaPressurePa)));
    display::widgets::drawKeyValue(g, y, "Delta P", buf);
    y += 12;

    std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(stats_.altitudeMinM));
    display::widgets::drawKeyValue(g, y, "H min", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(stats_.altitudeMaxM));
    display::widgets::drawKeyValue(g, y, "H max", buf);
    y += 10;

    std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(stats_.deltaAltitudeM));
    display::widgets::drawKeyValue(g, y, "Dislivello", buf);
    y += 12;

    if (stats_.fitValid) {
        // The physically meaningful number: how much the pressure falls per
        // metre climbed. Near sea level this is about -0.12 hPa/m.
        std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(stats_.slopeHpaPerM));
        display::widgets::drawKeyValue(g, y, "hPa/m", buf);
        y += 10;

        std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(stats_.correlation));
        display::widgets::drawKeyValueColored(
            g, y, "Correl.", buf,
            (std::fabs(stats_.correlation) > 0.9f) ? p.success : p.warning);
        y += 10;
    } else {
        display::widgets::drawKeyValueColored(g, y, "Retta", "n.d.", p.textDisabled);
        y += 10;
        display::widgets::drawCenteredTiny(g, y, "servono 2 quote", p.textDisabled);
        y += 10;
    }

    display::widgets::drawCenteredTiny(g, SCREEN_H - 10, "OK per misurare", p.accent);
}

void ExperimentDetailScreen::draw(LGFX_Sprite& g) {
    display::widgets::drawTitle(g, title(), accentColor());

    switch (view_) {
        case View::Graph: drawGraph(g); break;
        case View::Stats: drawStats(g); break;
        case View::Measurements:
        default:          drawMeasurements(g); break;
    }

    switch (modal_) {
        case Modal::Acquiring:
            drawAcquiring(g);
            break;
        case Modal::ReviewSample:
            drawReview(g);
            break;
        case Modal::ConfirmDeletePoint:
            display::widgets::drawConfirmDialog(g, "ELIMINARE?", "questa misura",
                                                "non recuperabile", "ELIMINA",
                                                "ANNULLA", modalConfirmSelected_, true);
            break;
        case Modal::ChooseReference:
            display::widgets::drawConfirmDialog(
                g, "RIFERIMENTO", "Come calibrare", "la quota?",
                (referenceChoice_ == 0) ? "DA GPS" : "da GPS",
                (referenceChoice_ == 1) ? "QNH MANUALE" : "QNH manuale",
                referenceChoice_ == 0, false);
            break;
        default:
            break;
    }
}

}  // namespace ui
}  // namespace ts
