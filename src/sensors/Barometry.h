/**
 * @file Barometry.h
 * @brief Barometric altimetry maths (International Standard Atmosphere).
 *
 * Pure C++: covered by test/test_barometric_math.
 *
 * A barometer alone cannot know its absolute altitude. It measures pressure,
 * and pressure depends on both altitude and the weather. To turn pressure into
 * altitude you need a reference: the pressure that the current air mass would
 * have at sea level (QNH). The firmware obtains that reference either by
 * calibrating once against a GPS altitude, or from a value the user types in.
 *
 * All functions use the ISA barometric approximation:
 *     h  = 44330 * (1 - (p / p0) ^ (1 / 5.255))
 *     p0 = p / (1 - h / 44330) ^ 5.255
 * which assumes a standard temperature lapse rate. It is accurate to a few
 * metres in the first couple of kilometres of altitude - far better than the
 * GPS vertical error, which is exactly why the barometer is worth having.
 */

#pragma once

namespace ts {
namespace baro {

/// Scale height of the ISA approximation, metres.
constexpr float ISA_SCALE_M = 44330.0f;
/// ISA exponent.
constexpr float ISA_EXPONENT = 5.255f;
/// Standard sea-level pressure, pascals.
constexpr float ISA_SEA_LEVEL_PA = 101325.0f;

/// Highest altitude the ISA approximation is allowed to be used at. Beyond
/// this the formula degenerates (the base of the power term approaches zero).
constexpr float ISA_MAX_ALTITUDE_M = 20000.0f;

/**
 * @brief Estimate sea-level equivalent pressure from a measured pressure and
 *        a known altitude. This is the session calibration (mode A).
 *
 * @param pressurePa Measured absolute pressure, pascals.
 * @param altitudeM  Known altitude of the measurement, metres (typically GPS).
 * @param outSeaLevelPa Receives the QNH estimate, pascals.
 * @return false and leaves the output untouched if the inputs are outside the
 *         physically meaningful domain.
 */
bool seaLevelPressureFromAltitude(float pressurePa, float altitudeM,
                                  float& outSeaLevelPa);

/**
 * @brief Convert a measured pressure to altitude given a sea-level reference.
 *
 * @param pressurePa   Measured absolute pressure, pascals.
 * @param seaLevelPa   Reference sea-level pressure (QNH), pascals.
 * @param outAltitudeM Receives the barometric altitude, metres.
 * @return false if either input is non-positive or non-finite.
 */
bool altitudeFromPressure(float pressurePa, float seaLevelPa,
                          float& outAltitudeM);

/**
 * @brief Forward model: pressure expected at a given altitude.
 *
 * Inverse of altitudeFromPressure(); used to draw the theoretical curve behind
 * the measured points on the experiment graph.
 */
bool pressureAtAltitude(float seaLevelPa, float altitudeM,
                        float& outPressurePa);

/// Pascals -> hectopascals (millibars).
constexpr float paToHpa(float pa) { return pa * 0.01f; }

/// Hectopascals -> pascals.
constexpr float hPaToPa(float hpa) { return hpa * 100.0f; }

/**
 * @brief True if @p pressurePa is a physically plausible surface pressure.
 *
 * Rejects the 0 and 0xFFFF style values a failing I2C sensor produces.
 */
bool isPlausiblePressure(float pressurePa);

}  // namespace baro
}  // namespace ts
