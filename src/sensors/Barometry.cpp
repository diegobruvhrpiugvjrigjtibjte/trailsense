#include "sensors/Barometry.h"

#include <cmath>

namespace ts {
namespace baro {
namespace {

/// Absolute bounds of a believable surface pressure reading, pascals.
/// 30 kPa is roughly the summit of Everest, 110 kPa a strong anticyclone at
/// sea level. Anything outside is a sensor fault, not weather.
constexpr float PRESSURE_MIN_PA = 30000.0f;
constexpr float PRESSURE_MAX_PA = 110000.0f;

}  // namespace

bool isPlausiblePressure(float pressurePa) {
    return std::isfinite(pressurePa) &&
           pressurePa >= PRESSURE_MIN_PA &&
           pressurePa <= PRESSURE_MAX_PA;
}

bool seaLevelPressureFromAltitude(float pressurePa, float altitudeM,
                                  float& outSeaLevelPa) {
    if (!std::isfinite(pressurePa) || !std::isfinite(altitudeM)) {
        return false;
    }
    if (pressurePa <= 0.0f) {
        return false;
    }
    // Below -500 m the device is in a mine, above 20 km it is on a balloon;
    // both are outside the domain this firmware claims to support.
    if (altitudeM < -500.0f || altitudeM > ISA_MAX_ALTITUDE_M) {
        return false;
    }

    const float base = 1.0f - (altitudeM / ISA_SCALE_M);
    if (base <= 1e-4f) {
        return false;  // would divide by (nearly) zero
    }

    const float p0 = pressurePa / std::pow(base, ISA_EXPONENT);
    if (!std::isfinite(p0) || p0 <= 0.0f) {
        return false;
    }

    outSeaLevelPa = p0;
    return true;
}

bool altitudeFromPressure(float pressurePa, float seaLevelPa,
                          float& outAltitudeM) {
    if (!std::isfinite(pressurePa) || !std::isfinite(seaLevelPa)) {
        return false;
    }
    if (pressurePa <= 0.0f || seaLevelPa <= 0.0f) {
        return false;
    }

    const float ratio = pressurePa / seaLevelPa;
    const float h = ISA_SCALE_M * (1.0f - std::pow(ratio, 1.0f / ISA_EXPONENT));
    if (!std::isfinite(h)) {
        return false;
    }

    outAltitudeM = h;
    return true;
}

bool pressureAtAltitude(float seaLevelPa, float altitudeM,
                        float& outPressurePa) {
    if (!std::isfinite(seaLevelPa) || !std::isfinite(altitudeM)) {
        return false;
    }
    if (seaLevelPa <= 0.0f) {
        return false;
    }
    if (altitudeM < -500.0f || altitudeM > ISA_MAX_ALTITUDE_M) {
        return false;
    }

    const float base = 1.0f - (altitudeM / ISA_SCALE_M);
    if (base <= 1e-4f) {
        return false;
    }

    const float p = seaLevelPa * std::pow(base, ISA_EXPONENT);
    if (!std::isfinite(p) || p <= 0.0f) {
        return false;
    }

    outPressurePa = p;
    return true;
}

}  // namespace baro
}  // namespace ts
