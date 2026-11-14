#include "utils/MathUtils.h"

#include <cmath>

namespace ts {
namespace math {

float mapRange(float v, float inLo, float inHi, float outLo, float outHi) {
    const float span = inHi - inLo;
    if (std::fabs(span) < 1e-9f) {
        return outLo;  // degenerate input range: no meaningful mapping
    }
    return outLo + (v - inLo) * (outHi - outLo) / span;
}

bool isFiniteValue(float v) {
    return std::isfinite(v);
}

float mean(const float* values, size_t count) {
    if (values == nullptr || count == 0) {
        return 0.0f;
    }
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) {
        sum += static_cast<double>(values[i]);
    }
    return static_cast<float>(sum / static_cast<double>(count));
}

float standardDeviation(const float* values, size_t count) {
    if (values == nullptr || count < 2) {
        return 0.0f;
    }
    const double m = static_cast<double>(mean(values, count));
    double acc = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double d = static_cast<double>(values[i]) - m;
        acc += d * d;
    }
    return static_cast<float>(std::sqrt(acc / static_cast<double>(count - 1)));
}

LinearFit linearRegression(const float* x, const float* y, size_t count) {
    LinearFit fit;
    if (x == nullptr || y == nullptr || count < 2) {
        return fit;
    }

    double sx = 0.0, sy = 0.0;
    for (size_t i = 0; i < count; ++i) {
        sx += x[i];
        sy += y[i];
    }
    const double n  = static_cast<double>(count);
    const double mx = sx / n;
    const double my = sy / n;

    double sxx = 0.0, syy = 0.0, sxy = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double dx = static_cast<double>(x[i]) - mx;
        const double dy = static_cast<double>(y[i]) - my;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }

    if (sxx < 1e-12) {
        return fit;  // all x identical: the line is vertical, slope undefined
    }

    fit.slope     = static_cast<float>(sxy / sxx);
    fit.intercept = static_cast<float>(my - (sxy / sxx) * mx);
    const double denom = std::sqrt(sxx * syy);
    fit.r     = (denom < 1e-12) ? 0.0f : static_cast<float>(sxy / denom);
    fit.valid = true;
    return fit;
}

float lowPass(float previous, float sample, float alpha) {
    const float a = clamp(alpha, 0.0f, 1.0f);
    return previous + a * (sample - previous);
}

float roundTo(float v, int decimals) {
    if (!std::isfinite(v)) {
        return v;
    }
    const int d = clamp(decimals, 0, 6);
    double factor = 1.0;
    for (int i = 0; i < d; ++i) {
        factor *= 10.0;
    }
    return static_cast<float>(std::round(static_cast<double>(v) * factor) / factor);
}

}  // namespace math
}  // namespace ts
