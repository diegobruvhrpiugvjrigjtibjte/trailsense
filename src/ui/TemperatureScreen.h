/**
 * @file TemperatureScreen.h
 * @brief Environment monitor: temperature, humidity, pressure and their trend.
 *
 * Designed for the device sitting on a bedside table or a windowsill as much
 * as for the trail: the current temperature is the headline, with humidity and
 * pressure beneath it and a rolling graph of the last few minutes.
 *
 * A logging session can be started here at a chosen interval. Long intervals
 * exist for a reason: a sample every second for eight hours is 28 800 records,
 * which is both pointless for a room that changes over minutes and needless
 * flash wear.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "ui/Screen.h"

namespace ts {
namespace ui {

class TemperatureScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::Temperature; }
    const char* title() const override { return "AMBIENTE"; }

    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 500; }

private:
    /// Which value the graph and the headline are showing.
    enum class Metric : uint8_t { Temperature = 0, Humidity, Pressure, Count };

    /// Selectable logging intervals, in seconds.
    static constexpr uint16_t kIntervals[5] = {1, 5, 30, 60, 300};
    static constexpr uint8_t  kIntervalCount = 5;

    /// Samples kept for the on-screen trend. 74 is the plot width in pixels,
    /// so one sample per column and no resampling.
    static constexpr uint8_t HISTORY = 74;

    void pushHistory(float temperature, float humidity, float pressure);
    void resetStatistics();
    const float* historyFor(Metric metric) const;

    Metric metric_ = Metric::Temperature;

    float tempHistory_[HISTORY]  = {0};
    float humHistory_[HISTORY]   = {0};
    float pressHistory_[HISTORY] = {0};
    uint8_t historyCount_ = 0;
    uint8_t historyHead_  = 0;

    /// Contiguous copy handed to the graph widget, oldest first.
    mutable float plotBuffer_[HISTORY] = {0};

    float tempMin_ = 0.0f, tempMax_ = 0.0f, tempSum_ = 0.0f;
    float humMin_ = 0.0f, humMax_ = 0.0f;
    float pressMin_ = 0.0f, pressMax_ = 0.0f;
    uint32_t sampleCount_ = 0;
    bool     haveStats_   = false;

    uint32_t lastSampleMs_ = 0;
    uint32_t lastReadingMs_ = 0;

    // Logging session
    bool     logging_        = false;
    uint8_t  intervalIndex_  = 1;   ///< default 5 s
    uint32_t loggedSamples_  = 0;
    uint32_t lastLogMs_      = 0;
    bool     showIntervalEditor_ = false;
};

}  // namespace ui
}  // namespace ts
