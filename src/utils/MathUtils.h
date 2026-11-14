/**
 * @file MathUtils.h
 * @brief Small numeric helpers shared across the firmware.
 *
 * Pure C++: no Arduino, no FreeRTOS. Compiled by both the firmware and the
 * host unit-test environment.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace math {

/// Clamp @p v into [lo, hi]. Behaviour is undefined if lo > hi.
template <typename T>
constexpr T clamp(T v, T lo, T hi) {
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

template <typename T>
constexpr T minOf(T a, T b) { return (a < b) ? a : b; }

template <typename T>
constexpr T maxOf(T a, T b) { return (a > b) ? a : b; }

/// Linear interpolation; @p t is not clamped.
constexpr float lerp(float a, float b, float t) { return a + (b - a) * t; }

/**
 * @brief Remap @p v from [inLo,inHi] to [outLo,outHi].
 *
 * Returns @p outLo when the input range is degenerate, so callers never have
 * to guard against a zero-width source range.
 */
float mapRange(float v, float inLo, float inHi, float outLo, float outHi);

/// True if @p v is neither NaN nor infinite.
bool isFiniteValue(float v);

/// Arithmetic mean. Returns 0 for an empty array.
float mean(const float* values, size_t count);

/**
 * @brief Sample standard deviation (Bessel-corrected, divides by n-1).
 *
 * Returns 0 for fewer than 2 samples, which is the meaningful answer for a
 * single measurement rather than a NaN that would poison the UI.
 */
float standardDeviation(const float* values, size_t count);

/// Result of a least-squares fit y = slope * x + intercept.
struct LinearFit {
    float slope     = 0.0f;
    float intercept = 0.0f;
    float r         = 0.0f;  ///< Pearson correlation coefficient, -1..1
    bool  valid     = false; ///< false if fewer than 2 points or x is constant
};

/**
 * @brief Least-squares straight-line fit through paired samples.
 *
 * @param count Number of valid entries in both arrays.
 * @return A fit with valid=false when the data cannot define a line
 *         (fewer than two points, or zero variance in x).
 */
LinearFit linearRegression(const float* x, const float* y, size_t count);

/**
 * @brief One-pole low-pass filter step: out = out + alpha * (in - out).
 * @param alpha Smoothing factor in [0,1]; clamped internally.
 */
float lowPass(float previous, float sample, float alpha);

/**
 * @brief Round @p v to @p decimals decimal places.
 * Used before persisting values so stored data does not carry noise digits.
 */
float roundTo(float v, int decimals);

}  // namespace math
}  // namespace ts
