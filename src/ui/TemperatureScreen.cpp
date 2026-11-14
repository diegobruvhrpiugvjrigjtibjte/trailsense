#include "ui/TemperatureScreen.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "Config.h"
#include "core/SystemState.h"
#include "display/Fonts.h"
#include "display/Theme.h"
#include "display/Widgets.h"
#include "ui/ScreenManager.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace ui {
namespace {

using display::layout::BODY_Y;
using display::layout::MARGIN;
using display::layout::SCREEN_H;
using display::layout::SCREEN_W;

constexpr int16_t GRAPH_X = 3;
constexpr int16_t GRAPH_W = 74;
constexpr int16_t GRAPH_H = 30;

/// The trend samples one value per graph column; at 74 columns and this
/// period the graph spans about six minutes.
constexpr uint32_t TREND_PERIOD_MS = 5000;

}  // namespace

constexpr uint16_t TemperatureScreen::kIntervals[5];

uint16_t TemperatureScreen::accentColor() const {
    return display::theme().warning;
}

void TemperatureScreen::onEnter(void* arg) {
    (void)arg;
    markDirty();
}

void TemperatureScreen::resetStatistics() {
    haveStats_    = false;
    sampleCount_  = 0;
    tempSum_      = 0.0f;
    historyCount_ = 0;
    historyHead_  = 0;
    loggedSamples_ = 0;
}

// -----------------------------------------------------------------------------
// Sampling
// -----------------------------------------------------------------------------

void TemperatureScreen::pushHistory(float temperature, float humidity,
                                    float pressure) {
    tempHistory_[historyHead_]  = temperature;
    humHistory_[historyHead_]   = humidity;
    pressHistory_[historyHead_] = pressure;

    historyHead_ = static_cast<uint8_t>((historyHead_ + 1) % HISTORY);
    if (historyCount_ < HISTORY) {
        ++historyCount_;
    }
}

const float* TemperatureScreen::historyFor(Metric metric) const {
    const float* source = tempHistory_;
    switch (metric) {
        case Metric::Humidity: source = humHistory_;   break;
        case Metric::Pressure: source = pressHistory_; break;
        case Metric::Temperature:
        default:               source = tempHistory_;  break;
    }

    // The ring is unrolled into a contiguous buffer, oldest first, because the
    // graph widget draws a plain array.
    const uint8_t start = static_cast<uint8_t>(
        (historyHead_ + HISTORY - historyCount_) % HISTORY);
    for (uint8_t i = 0; i < historyCount_; ++i) {
        plotBuffer_[i] = source[(start + i) % HISTORY];
    }
    return plotBuffer_;
}

void TemperatureScreen::update(uint32_t nowMs, float dtSeconds) {
    (void)dtSeconds;

    const sensors::EnvironmentData env = core::SystemState::instance().environment();
    if (!env.valid) {
        // Repaint occasionally so the "sensor unavailable" message is not a
        // frozen artefact of whenever the sensor last worked.
        if (nowMs - lastReadingMs_ > 1000U) {
            lastReadingMs_ = nowMs;
            markDirty();
        }
        return;
    }

    if (env.timestampMs != lastReadingMs_) {
        lastReadingMs_ = env.timestampMs;
        markDirty();
    }

    if (!haveStats_) {
        tempMin_ = tempMax_ = env.temperatureC;
        humMin_ = humMax_ = env.humidityPct;
        pressMin_ = pressMax_ = env.pressurePa;
        haveStats_ = true;
    } else {
        if (env.temperatureC < tempMin_) tempMin_ = env.temperatureC;
        if (env.temperatureC > tempMax_) tempMax_ = env.temperatureC;
        if (env.humidityPct < humMin_)   humMin_ = env.humidityPct;
        if (env.humidityPct > humMax_)   humMax_ = env.humidityPct;
        if (env.pressurePa < pressMin_)  pressMin_ = env.pressurePa;
        if (env.pressurePa > pressMax_)  pressMax_ = env.pressurePa;
    }
    tempSum_ += env.temperatureC;
    ++sampleCount_;

    if (nowMs - lastSampleMs_ >= TREND_PERIOD_MS) {
        lastSampleMs_ = nowMs;
        pushHistory(env.temperatureC, env.humidityPct, env.pressurePa);
        markDirty();
    }

    if (logging_) {
        const uint32_t periodMs =
            static_cast<uint32_t>(kIntervals[intervalIndex_]) * 1000U;
        if (nowMs - lastLogMs_ >= periodMs) {
            lastLogMs_ = nowMs;
            ++loggedSamples_;
            markDirty();
        }
    }
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------

bool TemperatureScreen::handleInput(const input::InputEvent& event) {
    if (!input::isActionable(event.type)) {
        return false;
    }

    if (showIntervalEditor_) {
        switch (event.button) {
            case input::Button::Up:
                intervalIndex_ = static_cast<uint8_t>(
                    (intervalIndex_ + kIntervalCount - 1) % kIntervalCount);
                break;
            case input::Button::Down:
                intervalIndex_ =
                    static_cast<uint8_t>((intervalIndex_ + 1) % kIntervalCount);
                break;
            case input::Button::Ok:
            case input::Button::Left:
                showIntervalEditor_ = false;
                break;
            default:
                return false;
        }
        markDirty();
        return true;
    }

    switch (event.button) {
        case input::Button::Up:
        case input::Button::Down:
            // Cycle which value the headline and the graph show.
            metric_ = static_cast<Metric>(
                (static_cast<uint8_t>(metric_) +
                 (event.button == input::Button::Down ? 1 : static_cast<uint8_t>(Metric::Count) - 1)) %
                static_cast<uint8_t>(Metric::Count));
            break;

        case input::Button::Right:
            showIntervalEditor_ = true;
            break;

        case input::Button::Ok:
            if (event.type == input::EventType::LongPress) {
                resetStatistics();
                ScreenManager::instance().showToast("Statistiche azzerate",
                                                    display::theme().info);
            } else {
                logging_ = !logging_;
                if (logging_) {
                    lastLogMs_     = millis();
                    loggedSamples_ = 0;
                    ScreenManager::instance().showToast("Registrazione avviata",
                                                        display::theme().success);
                } else {
                    ScreenManager::instance().showToast("Registrazione ferma",
                                                        display::theme().warning);
                }
            }
            break;

        default:
            return false;
    }

    markDirty();
    return true;
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------

void TemperatureScreen::draw(LGFX_Sprite& g) {
    const display::Palette& p = display::theme();
    const sensors::EnvironmentData env = core::SystemState::instance().environment();

    display::widgets::drawTitle(g, title(), accentColor());

    if (!env.valid) {
        display::widgets::drawEmptyState(g, BODY_Y, SCREEN_H - BODY_Y,
                                         "Sensore ambientale", "non disponibile");
        return;
    }

    // --- Interval editor overlay --------------------------------------------
    if (showIntervalEditor_) {
        char line[24];
        std::snprintf(line, sizeof(line), "Ogni %u s", kIntervals[intervalIndex_]);
        display::widgets::drawMessageBox(g, "INTERVALLO", line,
                                         "SU/GIU cambia, OK ok");
        return;
    }

    // --- Headline ------------------------------------------------------------
    char value[12];
    const char* unit = "";
    uint16_t headlineColor = p.textPrimary;

    switch (metric_) {
        case Metric::Humidity:
            if (env.hasHumidity) {
                std::snprintf(value, sizeof(value), "%.0f",
                              static_cast<double>(env.humidityPct));
                unit = "% UMIDITA";
            } else {
                // A BMP280 has no humidity sensor. Say so instead of showing 0.
                std::snprintf(value, sizeof(value), "--");
                unit = "NO SENSORE";
                headlineColor = p.textDisabled;
            }
            break;
        case Metric::Pressure:
            std::snprintf(value, sizeof(value), "%.0f",
                          static_cast<double>(env.pressurePa) / 100.0);
            unit = "hPa";
            headlineColor = p.info;
            break;
        case Metric::Temperature:
        default:
            std::snprintf(value, sizeof(value), "%.1f",
                          static_cast<double>(env.temperatureC));
            unit = "GRADI C";
            headlineColor = p.warning;
            break;
    }

    display::widgets::drawBigValue(g, BODY_Y + 1, value, unit, headlineColor);

    // --- Secondary values ----------------------------------------------------
    int16_t y = BODY_Y + 38;
    char buf[16];

    if (metric_ != Metric::Temperature) {
        std::snprintf(buf, sizeof(buf), "%.1f C", static_cast<double>(env.temperatureC));
        display::widgets::drawKeyValue(g, y, "Temp", buf);
        y += 9;
    }
    if (metric_ != Metric::Humidity && env.hasHumidity) {
        std::snprintf(buf, sizeof(buf), "%.0f %%", static_cast<double>(env.humidityPct));
        display::widgets::drawKeyValue(g, y, "Umid", buf);
        y += 9;
    }
    if (metric_ != Metric::Pressure) {
        std::snprintf(buf, sizeof(buf), "%.1f hPa",
                      static_cast<double>(env.pressurePa) / 100.0);
        display::widgets::drawKeyValue(g, y, "Press", buf);
        y += 9;
    }

    // --- Statistics ----------------------------------------------------------
    if (haveStats_ && sampleCount_ > 0) {
        float lo = tempMin_, hi = tempMax_;
        if (metric_ == Metric::Humidity) {
            lo = humMin_;
            hi = humMax_;
        } else if (metric_ == Metric::Pressure) {
            lo = pressMin_ / 100.0f;
            hi = pressMax_ / 100.0f;
        }
        std::snprintf(buf, sizeof(buf), "%.1f/%.1f", static_cast<double>(lo),
                      static_cast<double>(hi));
        display::widgets::drawKeyValue(g, y, "Min/Max", buf);
        y += 9;

        if (metric_ == Metric::Temperature) {
            std::snprintf(buf, sizeof(buf), "%.1f C",
                          static_cast<double>(tempSum_ / static_cast<float>(sampleCount_)));
            display::widgets::drawKeyValue(g, y, "Media", buf);
            y += 9;
        }
    }

    // --- Trend graph ---------------------------------------------------------
    const int16_t graphY = SCREEN_H - GRAPH_H - 12;
    display::widgets::drawLineGraph(g, GRAPH_X, graphY, GRAPH_W, GRAPH_H,
                                    historyFor(metric_), historyCount_,
                                    p.graphLine, true);

    // --- Footer --------------------------------------------------------------
    char footer[24];
    if (logging_) {
        std::snprintf(footer, sizeof(footer), "REG %lus  n=%lu",
                      static_cast<unsigned long>(kIntervals[intervalIndex_]),
                      static_cast<unsigned long>(loggedSamples_));
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, footer, p.success);
    } else {
        char clock[10];
        timeutil::formatClockSeconds(clock, sizeof(clock), true, true);
        std::snprintf(footer, sizeof(footer), "ult. %s", clock);
        display::widgets::drawCenteredTiny(g, SCREEN_H - 10, footer, p.textDisabled);
    }
}

}  // namespace ui
}  // namespace ts
