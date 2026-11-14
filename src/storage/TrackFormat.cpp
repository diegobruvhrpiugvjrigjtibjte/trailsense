#include "storage/TrackFormat.h"

#include <cmath>
#include <cstring>

#include "storage/CRC.h"

namespace ts {
namespace storage {
namespace {

/// Round to nearest and clamp into the destination integer range.
/// Saturating (not wrapping) matters: a spurious 40000 m altitude must become
/// 32767, not -25536, because a wrapped value would silently corrupt statistics.
template <typename T>
T saturate(double value, double lo, double hi) {
    if (!std::isfinite(value)) {
        return static_cast<T>(0);
    }
    const double r = std::round(value);
    if (r < lo) return static_cast<T>(lo);
    if (r > hi) return static_cast<T>(hi);
    return static_cast<T>(r);
}

/// Wrap an angle into [0,360) then scale to tenths of a degree.
uint16_t encodeAngleDdeg(float deg) {
    if (!std::isfinite(deg)) {
        return 0;
    }
    float a = std::fmod(deg, 360.0f);
    if (a < 0.0f) {
        a += 360.0f;
    }
    uint16_t d = saturate<uint16_t>(static_cast<double>(a) * 10.0, 0.0, 3599.0);
    return d;
}

}  // namespace

// -----------------------------------------------------------------------------
// Codec
// -----------------------------------------------------------------------------

void encodeTrackPoint(const TrackPoint& in, TrackPointRecord& out) {
    std::memset(&out, 0, sizeof(out));

    out.timestampUtc  = in.timestampUtc;
    out.latE7         = saturate<int32_t>(in.latitude * 1e7, -900000000.0, 900000000.0);
    out.lonE7         = saturate<int32_t>(in.longitude * 1e7, -1800000000.0, 1800000000.0);
    out.pressurePa100 = saturate<uint32_t>(static_cast<double>(in.pressurePa) * 100.0,
                                           0.0, 4294967295.0);
    out.distanceDm    = saturate<uint32_t>(static_cast<double>(in.cumulativeDistanceM) * 10.0,
                                           0.0, 4294967295.0);
    out.altGpsM       = saturate<int16_t>(in.altitudeGpsM, -32768.0, 32767.0);
    out.altBaroM      = saturate<int16_t>(in.altitudeBaroM, -32768.0, 32767.0);
    out.speedCms      = saturate<uint16_t>(static_cast<double>(in.speedMs) * 100.0, 0.0, 65535.0);
    out.courseDdeg    = encodeAngleDdeg(in.courseDeg);
    out.tempC100      = saturate<int16_t>(static_cast<double>(in.temperatureC) * 100.0,
                                          -32768.0, 32767.0);
    out.humPct100     = saturate<uint16_t>(static_cast<double>(in.humidityPct) * 100.0,
                                           0.0, 65535.0);
    out.rollDeg100    = saturate<int16_t>(static_cast<double>(in.rollDeg) * 100.0,
                                          -32768.0, 32767.0);
    out.pitchDeg100   = saturate<int16_t>(static_cast<double>(in.pitchDeg) * 100.0,
                                          -32768.0, 32767.0);
    out.headingDdeg   = encodeAngleDdeg(in.headingDeg);
    out.satellites    = saturate<uint8_t>(in.satellites, 0.0, 255.0);
    out.hdopX10       = saturate<uint8_t>(static_cast<double>(in.hdop) * 10.0, 0.0, 255.0);
    out.flags         = in.flags;
    out.headingQuality = in.headingQuality;
    out.reserved      = 0;
}

void decodeTrackPoint(const TrackPointRecord& in, TrackPoint& out) {
    out.timestampUtc        = in.timestampUtc;
    out.latitude            = static_cast<double>(in.latE7) / 1e7;
    out.longitude           = static_cast<double>(in.lonE7) / 1e7;
    out.pressurePa          = static_cast<float>(in.pressurePa100) / 100.0f;
    out.cumulativeDistanceM = static_cast<float>(in.distanceDm) / 10.0f;
    out.altitudeGpsM        = static_cast<float>(in.altGpsM);
    out.altitudeBaroM       = static_cast<float>(in.altBaroM);
    out.speedMs             = static_cast<float>(in.speedCms) / 100.0f;
    out.courseDeg           = static_cast<float>(in.courseDdeg) / 10.0f;
    out.temperatureC        = static_cast<float>(in.tempC100) / 100.0f;
    out.humidityPct         = static_cast<float>(in.humPct100) / 100.0f;
    out.rollDeg             = static_cast<float>(in.rollDeg100) / 100.0f;
    out.pitchDeg            = static_cast<float>(in.pitchDeg100) / 100.0f;
    out.headingDeg          = static_cast<float>(in.headingDdeg) / 10.0f;
    out.satellites          = in.satellites;
    out.hdop                = static_cast<float>(in.hdopX10) / 10.0f;
    out.flags               = in.flags;
    out.headingQuality      = in.headingQuality;
}

// -----------------------------------------------------------------------------
// Header helpers
// -----------------------------------------------------------------------------

void setTrackName(TrackHeader& h, const char* name) {
    std::memset(h.name, 0, TRACK_NAME_CAPACITY);
    if (name == nullptr) {
        return;
    }
    size_t i = 0;
    while (i < TRACK_NAME_MAX_CHARS && name[i] != '\0') {
        h.name[i] = name[i];
        ++i;
    }
    h.name[i] = '\0';
}

void initTrackHeader(TrackHeader& h, uint32_t trackId, const char* name) {
    std::memset(&h, 0, sizeof(h));
    std::memcpy(h.magic, TRACK_MAGIC, sizeof(h.magic));
    h.formatVersion = TRACK_FORMAT_VERSION;
    h.headerSize    = static_cast<uint16_t>(sizeof(TrackHeader));
    h.pointSize     = static_cast<uint16_t>(sizeof(TrackPointRecord));
    h.trackId       = trackId;
    h.status        = static_cast<uint8_t>(TrackStatus::Incomplete);
    setTrackName(h, name);
    finalizeTrackHeader(h);
}

uint32_t computeHeaderCrc(const TrackHeader& h) {
    // Everything up to, but not including, headerCrc32. offsetof is exact here
    // because the static_asserts in the header guarantee there is no padding.
    return crc::crc32(&h, offsetof(TrackHeader, headerCrc32));
}

void finalizeTrackHeader(TrackHeader& h) {
    h.headerCrc32 = computeHeaderCrc(h);
}

bool validateTrackHeader(const TrackHeader& h) {
    if (std::memcmp(h.magic, TRACK_MAGIC, sizeof(TRACK_MAGIC)) != 0) {
        return false;
    }
    if (h.formatVersion != TRACK_FORMAT_VERSION) {
        return false;
    }
    if (h.headerSize != sizeof(TrackHeader)) {
        return false;
    }
    if (h.pointSize != sizeof(TrackPointRecord)) {
        return false;
    }
    if (h.status > static_cast<uint8_t>(TrackStatus::Recovered)) {
        return false;
    }
    // The name must be NUL terminated inside its buffer, otherwise any code
    // that treats it as a C string would run off the end of the struct.
    bool terminated = false;
    for (size_t i = 0; i < TRACK_NAME_CAPACITY; ++i) {
        if (h.name[i] == '\0') {
            terminated = true;
            break;
        }
    }
    if (!terminated) {
        return false;
    }
    return h.headerCrc32 == computeHeaderCrc(h);
}

uint32_t trackPointsInFile(size_t fileSize) {
    if (fileSize < sizeof(TrackHeader)) {
        return 0;
    }
    return static_cast<uint32_t>((fileSize - sizeof(TrackHeader)) / sizeof(TrackPointRecord));
}

}  // namespace storage
}  // namespace ts
