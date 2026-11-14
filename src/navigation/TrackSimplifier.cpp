#include "navigation/TrackSimplifier.h"

#include <cmath>

namespace ts {
namespace nav {
namespace {

struct Range {
    size_t first;
    size_t last;
};

/// Perpendicular distance from @p p to the infinite line through a and b.
/// For a degenerate segment this collapses to the distance to the point.
float perpendicularDistance(Vec2 p, Vec2 a, Vec2 b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-12f) {
        return distance(p, a);
    }
    const float cross = std::fabs(dx * (p.y - a.y) - dy * (p.x - a.x));
    return cross / std::sqrt(lenSq);
}

}  // namespace

size_t simplifyPolyline(const Vec2* points, size_t count, float epsilon,
                        uint8_t* keepScratch, uint16_t* outIndices,
                        size_t outCapacity) {
    if (outIndices == nullptr || outCapacity == 0) {
        return 0;
    }
    if (points == nullptr || count == 0) {
        return 0;
    }
    if (count == 1) {
        outIndices[0] = 0;
        return 1;
    }
    if (keepScratch == nullptr || outCapacity == 1) {
        // The decimate-to-fit path below always writes both endpoints
        // (outIndices[0] and outIndices[n++] = count - 1), which overflows
        // a capacity-1 buffer by one uint16_t regardless of how many points
        // survive simplification - decimateUniform() already handles this
        // capacity correctly (a single index, count-1 discarded rather than
        // written out of bounds).
        return decimateUniform(count, outIndices, outCapacity);
    }

    // Start by dropping everything except the endpoints.
    for (size_t i = 0; i < count; ++i) {
        keepScratch[i] = 0;
    }
    keepScratch[0] = 1;
    keepScratch[count - 1] = 1;

    if (epsilon > 0.0f) {
        Range stack[SIMPLIFY_MAX_STACK];
        size_t sp = 0;
        stack[sp++] = Range{0, count - 1};

        while (sp > 0) {
            const Range r = stack[--sp];
            if (r.last <= r.first + 1) {
                continue;  // nothing between the endpoints
            }

            float maxDist = 0.0f;
            size_t maxIdx = r.first;
            for (size_t i = r.first + 1; i < r.last; ++i) {
                const float d = perpendicularDistance(points[i], points[r.first],
                                                      points[r.last]);
                if (d > maxDist) {
                    maxDist = d;
                    maxIdx = i;
                }
            }

            if (maxDist <= epsilon) {
                continue;  // the whole range is within tolerance of the chord
            }

            keepScratch[maxIdx] = 1;

            // Two sub-ranges to process. If the stack cannot hold both, stop
            // subdividing this branch: the output stays correct, just coarser.
            if (sp + 2 <= SIMPLIFY_MAX_STACK) {
                stack[sp++] = Range{r.first, maxIdx};
                stack[sp++] = Range{maxIdx, r.last};
            }
        }
    } else {
        // Non-positive tolerance means "keep every point".
        for (size_t i = 0; i < count; ++i) {
            keepScratch[i] = 1;
        }
    }

    // Collect the survivors.
    size_t kept = 0;
    for (size_t i = 0; i < count; ++i) {
        if (keepScratch[i]) {
            ++kept;
        }
    }

    if (kept <= outCapacity) {
        size_t n = 0;
        for (size_t i = 0; i < count && n < outCapacity; ++i) {
            if (keepScratch[i]) {
                outIndices[n++] = static_cast<uint16_t>(i);
            }
        }
        return n;
    }

    // Still too many for the output buffer: decimate the survivors evenly,
    // forcing the two endpoints to stay.
    size_t n = 0;
    outIndices[n++] = 0;
    const size_t interior = outCapacity - 2;
    if (interior > 0 && kept > 2) {
        size_t seen = 0;
        size_t emitted = 0;
        for (size_t i = 1; i + 1 < count; ++i) {
            if (!keepScratch[i]) {
                continue;
            }
            // Emit the survivor whenever it crosses the next evenly spaced slot.
            const size_t slot = (seen * interior) / (kept - 2);
            if (slot >= emitted && n + 1 < outCapacity) {
                outIndices[n++] = static_cast<uint16_t>(i);
                ++emitted;
            }
            ++seen;
        }
    }
    outIndices[n++] = static_cast<uint16_t>(count - 1);
    return n;
}

size_t decimateUniform(size_t count, uint16_t* outIndices, size_t outCapacity) {
    if (outIndices == nullptr || outCapacity == 0 || count == 0) {
        return 0;
    }
    if (count <= outCapacity) {
        for (size_t i = 0; i < count; ++i) {
            outIndices[i] = static_cast<uint16_t>(i);
        }
        return count;
    }
    if (outCapacity == 1) {
        outIndices[0] = 0;
        return 1;
    }

    // Spread outCapacity samples across [0, count-1] inclusive, so both
    // endpoints are always present.
    for (size_t i = 0; i < outCapacity; ++i) {
        const size_t idx = (i * (count - 1)) / (outCapacity - 1);
        outIndices[i] = static_cast<uint16_t>(idx);
    }
    return outCapacity;
}

float polylineLength(const Vec2* points, size_t count) {
    if (points == nullptr || count < 2) {
        return 0.0f;
    }
    float total = 0.0f;
    for (size_t i = 1; i < count; ++i) {
        total += distance(points[i - 1], points[i]);
    }
    return total;
}

}  // namespace nav
}  // namespace ts
