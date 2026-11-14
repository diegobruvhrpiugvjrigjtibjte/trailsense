/**
 * @file ExperimentDetailScreen.h
 * @brief Take measurements, review them and analyse the pressure/altitude law.
 *
 * ---------------------------------------------------------------------------
 *  HOW A MEASUREMENT IS TAKEN
 * ---------------------------------------------------------------------------
 *  Pressing OK on "Nuova misura" starts an integration window. Every fresh
 *  reading the environment task publishes during that window is collected;
 *  at the end the mean and the sample standard deviation are computed.
 *
 *  The standard deviation is the honest part. A hand cupped over the sensor, a
 *  gust, a door closing - all show up as a spread of several pascals, and the
 *  measurement is flagged unstable rather than silently averaged into
 *  something that looks precise. The user decides whether to keep it.
 *
 * ---------------------------------------------------------------------------
 *  THE TWO CALIBRATION MODES
 * ---------------------------------------------------------------------------
 *  A barometer cannot know its altitude without a reference. Both modes the
 *  specification asks for are implemented:
 *
 *   A. Automatic. On the first measurement with a usable GPS fix, the GPS
 *      altitude and the measured pressure give the sea-level equivalent
 *      pressure for the session. Fast, needs no knowledge, inherits the GPS
 *      vertical error (typically 5-15 m).
 *
 *   B. Manual. The user enters the local QNH, from an airfield or a weather
 *      station. More accurate if the value is current, and the only option
 *      indoors where there is no GPS.
 *
 *  Either way the reference is stored with the session, so every measurement
 *  in it is reduced against the same number and the differences between them
 *  are meaningful even if the absolute value is not.
 */

#pragma once

#include <cstdint>

#include "storage/ExperimentStorage.h"
#include "ui/Screen.h"

namespace ts {
namespace ui {

class ExperimentDetailScreen : public Screen {
public:
    ScreenId    id() const override { return ScreenId::ExperimentDetail; }
    const char* title() const override;

    /// @param arg Pointer to the storage::ExperimentInfo to open.
    void onEnter(void* arg) override;
    bool handleInput(const input::InputEvent& event) override;
    void update(uint32_t nowMs, float dtSeconds) override;
    void draw(LGFX_Sprite& g) override;

    uint16_t accentColor() const override;
    uint32_t tickIntervalMs() const override { return 250; }

private:
    enum class View : uint8_t { Measurements = 0, Graph, Stats, Count };

    enum class Modal : uint8_t {
        None = 0,
        Acquiring,        ///< Integration window running.
        ReviewSample,     ///< Averaged result waiting to be accepted.
        ConfirmDeletePoint,
        ConfirmDeleteAll,
        ChooseReference,
    };

    /// Room for a whole session in RAM; a session is tens of points, not
    /// thousands, so this is a few kilobytes and simplifies everything.
    static constexpr uint16_t MAX_LOADED = 64;
    /// Upper bound on samples in one integration window.
    static constexpr uint8_t  MAX_SAMPLES = 40;
    static constexpr uint8_t  MIN_SAMPLES = 4;

    static void onQnhEntered(void* context, const char* text, bool accepted);

    void reload();
    void startAcquisition();
    void finishAcquisition();
    void saveCurrentSample();
    void ensureReference(float gpsAltitude, bool gpsUsable);

    void drawMeasurements(LGFX_Sprite& g);
    void drawGraph(LGFX_Sprite& g);
    void drawStats(LGFX_Sprite& g);
    void drawAcquiring(LGFX_Sprite& g);
    void drawReview(LGFX_Sprite& g);

    storage::ExperimentInfo  info_{};
    storage::Measurement     items_[MAX_LOADED];
    uint16_t                 count_ = 0;
    storage::ExperimentStats stats_{};

    /// Plot arrays, rebuilt whenever the data changes.
    float plotAltitude_[MAX_LOADED] = {0};
    float plotPressure_[MAX_LOADED] = {0};

    View    view_        = View::Measurements;
    Modal   modal_       = Modal::None;
    uint8_t selected_    = 0;   ///< 0 = "new measurement", then 1..count_
    uint8_t firstVisible_ = 0;
    bool    modalConfirmSelected_ = false;
    uint8_t referenceChoice_ = 0;

    // Acquisition state
    uint32_t acquireStartMs_ = 0;
    uint32_t lastSampleMs_   = 0;
    float    samples_[MAX_SAMPLES] = {0};
    uint8_t  sampleCount_    = 0;
    float    sampleTempSum_  = 0.0f;
    float    sampleHumSum_   = 0.0f;

    storage::Measurement pending_{};
    bool                 pendingStable_ = false;
};

}  // namespace ui
}  // namespace ts
