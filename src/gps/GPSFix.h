/**
 * @file GPSFix.h
 * @brief One immutable GPS solution, plus the receiver's health.
 */

#pragma once

#include <cstdint>
#include <ctime>

namespace ts {
namespace gps {

/// What the receiver is doing right now.
enum class GPSStatus : uint8_t {
    NoModule = 0,  ///< No NMEA has ever arrived: check wiring and power.
    NoData,        ///< Was talking, has gone silent.
    Searching,     ///< Talking, but no position yet.
    Fix2D,         ///< Position without a trustworthy altitude.
    Fix3D,         ///< Full solution.
};

const char* gpsStatusName(GPSStatus status);

struct GPSFix {
    double latitude  = 0.0;
    double longitude = 0.0;
    float  altitudeM = 0.0f;   ///< Above mean sea level, metres.
    float  speedMs   = 0.0f;   ///< Ground speed.
    float  courseDeg = 0.0f;   ///< Course over ground, 0..360 from true north.
    float  hdop      = 99.9f;  ///< Horizontal dilution of precision.

    uint8_t satellites = 0;
    uint8_t fixQuality = 0;    ///< GGA field 6: 0 none, 1 GPS, 2 DGPS.
    uint8_t fixType    = 1;    ///< GSA field 2: 1 none, 2 2D, 3 3D.

    time_t   utc          = 0;  ///< 0 when the receiver has no time yet.
    uint32_t timestampMs  = 0;  ///< millis() when this fix was completed.
    uint32_t ageMs        = 0;  ///< How stale it is, filled in on read.

    /**
     * True only when every gate passed: plausible coordinates, enough
     * satellites, HDOP within limits, fix not stale, and no impossible jump
     * from the previous fix. Nothing in the firmware records or navigates on a
     * fix where this is false.
     */
    bool valid = false;

    bool hasPosition = false;  ///< Coordinates parsed, gates not necessarily met.
    bool hasTime     = false;
    bool hasAltitude = false;

    /**
     * True when the speed is high enough for courseDeg to mean anything.
     * A stationary receiver reports a random course, so this is what stops the
     * UI from claiming a direction the user is not travelling in.
     */
    bool courseValid = false;

    GPSStatus status = GPSStatus::NoModule;
};

/// Live counters for the diagnostics screen.
struct GPSStats {
    uint32_t charsProcessed   = 0;
    uint32_t sentencesWithFix = 0;
    uint32_t checksumErrors   = 0;
    uint32_t fixesAccepted    = 0;
    uint32_t fixesRejected    = 0;
    uint32_t jumpsRejected    = 0;   ///< Fixes discarded as physically impossible.
    uint32_t lastDataMs       = 0;   ///< millis() of the last byte received.
    uint32_t bufferOverruns   = 0;
};

}  // namespace gps
}  // namespace ts
