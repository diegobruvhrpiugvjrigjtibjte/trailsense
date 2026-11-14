/**
 * @file TrackFormat.h
 * @brief On-disk binary format for recorded tracks, and its codec.
 *
 * Pure C++: covered by test/test_track_format.
 *
 * ---------------------------------------------------------------------------
 *  FILE LAYOUT  (<name>.tsk in /tracks)
 * ---------------------------------------------------------------------------
 *      [ TrackHeader  : 96 bytes ]
 *      [ TrackPointRecord * pointCount : 44 bytes each ]
 *
 *  A one-hour walk logged at roughly 1 Hz is about 3600 points = 158 KB, so
 *  the 7.8 MB filesystem holds around 50 hours of recording. The same data as
 *  JSON would be over 1 MB, which is why the format is binary.
 *
 * ---------------------------------------------------------------------------
 *  WHY THE STRUCTS ARE NOT PACKED
 * ---------------------------------------------------------------------------
 *  Both structs are laid out by hand so that natural alignment introduces zero
 *  padding, and static_asserts below enforce that at compile time on every
 *  toolchain. This gives a byte-identical layout on the ESP32 and on the host
 *  test machine without __attribute__((packed)), which on Xtensa would force
 *  slow byte-by-byte access to every field.
 *
 *  Both platforms are little-endian, so a .tsk file copied off the device can
 *  be parsed directly by a desktop program.
 *
 * ---------------------------------------------------------------------------
 *  INTEGRITY
 * ---------------------------------------------------------------------------
 *  headerCrc32  covers the header up to (not including) itself.
 *  payloadCrc32 covers all point records.
 *
 *  A recording in progress has status == Incomplete and a payload CRC of 0.
 *  If power is lost the file survives with that marker; on the next boot the
 *  recovery pass truncates it to a whole number of points, recomputes the
 *  statistics and CRC, and re-marks it Recovered. Nothing is silently deleted.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace storage {

/// 'T','S','T','K' - TrailSense TracK.
constexpr char     TRACK_MAGIC[4]      = {'T', 'S', 'T', 'K'};
constexpr uint16_t TRACK_FORMAT_VERSION = 1;

/// Bytes reserved for the name, including the terminating NUL.
constexpr size_t TRACK_NAME_CAPACITY = 28;
/// Longest storable name in characters.
constexpr size_t TRACK_NAME_MAX_CHARS = TRACK_NAME_CAPACITY - 1;

/// Lifecycle marker stored in TrackHeader::status.
enum class TrackStatus : uint8_t {
    Incomplete = 0,  ///< Recording in progress or interrupted by power loss.
    Complete   = 1,  ///< Cleanly stopped; statistics and CRC are final.
    Recovered  = 2,  ///< Was Incomplete, repaired by the startup recovery pass.
};

/// Per-point boolean state, stored in TrackPointRecord::flags.
enum PointFlag : uint8_t {
    kFlagFixValid        = 0x01,  ///< GPS fix passed every validity gate.
    kFlagBaroValid       = 0x02,  ///< Barometric altitude is calibrated.
    kFlagEnvValid        = 0x04,  ///< Temperature / humidity are trustworthy.
    kFlagImuValid        = 0x08,  ///< Roll / pitch come from a working IMU.
    kFlagHeadingReliable = 0x10,  ///< Fused heading was GPS-disciplined.
    kFlagWaypoint        = 0x20,  ///< User pressed "mark waypoint" here.
    kFlagSegmentStart    = 0x40,  ///< First point after a pause: do not draw a
                                  ///< line from the previous point.
    kFlagReserved        = 0x80,
};

// -----------------------------------------------------------------------------
// On-disk records
// -----------------------------------------------------------------------------

/**
 * @brief One logged trackpoint, 44 bytes.
 *
 * Every field is a fixed-point integer. The scale factors are chosen so that
 * the quantisation is always finer than the sensor noise:
 *   - 1e-7 degrees is about 1.1 cm of latitude, far below GPS error;
 *   - 1 cm/s of speed, 0.1 deg of course, 0.01 degC, 0.01 %RH, 0.01 hPa.
 */
struct TrackPointRecord {
    uint32_t timestampUtc;    ///< Unix epoch seconds, UTC.
    int32_t  latE7;           ///< Latitude  * 1e7, degrees.
    int32_t  lonE7;           ///< Longitude * 1e7, degrees.
    uint32_t pressurePa100;   ///< Absolute pressure * 100, pascals.
    uint32_t distanceDm;      ///< Cumulative distance from start, decimetres.
    int16_t  altGpsM;         ///< GPS altitude, metres (MSL).
    int16_t  altBaroM;        ///< Barometric altitude, metres.
    uint16_t speedCms;        ///< Ground speed, cm/s.
    uint16_t courseDdeg;      ///< GPS course over ground, 0.1 deg, 0..3599.
    int16_t  tempC100;        ///< Air temperature * 100, degC.
    uint16_t humPct100;       ///< Relative humidity * 100, percent.
    int16_t  rollDeg100;      ///< Fused roll  * 100, degrees.
    int16_t  pitchDeg100;     ///< Fused pitch * 100, degrees.
    uint16_t headingDdeg;     ///< Fused heading, 0.1 deg, 0..3599.
    uint8_t  satellites;      ///< Satellites used in the fix.
    uint8_t  hdopX10;         ///< HDOP * 10, saturated at 25.5.
    uint8_t  flags;           ///< Bitwise OR of PointFlag.
    uint8_t  headingQuality;  ///< 0 = unusable ... 255 = fully disciplined.
    uint16_t reserved;        ///< Zero. Keeps the record 4-byte aligned.
};

static_assert(sizeof(TrackPointRecord) == 44,
              "TrackPointRecord must be exactly 44 bytes with no padding");
static_assert(alignof(TrackPointRecord) == 4,
              "TrackPointRecord must be 4-byte aligned");

/**
 * @brief File header, 96 bytes. Written twice: once when the recording starts
 *        (status Incomplete) and once when it is finalised.
 */
struct TrackHeader {
    char     magic[4];                    ///< TRACK_MAGIC, not NUL terminated.
    uint16_t formatVersion;               ///< TRACK_FORMAT_VERSION.
    uint16_t headerSize;                  ///< sizeof(TrackHeader).
    uint32_t trackId;                     ///< Unique, monotonic per device.
    uint32_t startTimeUtc;                ///< Unix epoch seconds.
    uint32_t endTimeUtc;                  ///< Unix epoch seconds.
    uint32_t pointCount;                  ///< Records following the header.
    uint32_t durationSec;                 ///< Moving + stopped wall time.
    uint32_t distanceCm;                  ///< Total path length, centimetres.
    int32_t  startLatE7;
    int32_t  startLonE7;
    int32_t  endLatE7;
    int32_t  endLonE7;
    int16_t  altMinM;                     ///< Minimum altitude, metres.
    int16_t  altMaxM;                     ///< Maximum altitude, metres.
    uint16_t speedAvgCms;                 ///< Average speed, cm/s.
    uint16_t speedMaxCms;                 ///< Peak speed, cm/s.
    uint16_t pointSize;                   ///< sizeof(TrackPointRecord).
    uint8_t  status;                      ///< TrackStatus.
    uint8_t  reserved0;                   ///< Zero.
    char     name[TRACK_NAME_CAPACITY];   ///< NUL terminated, UTF-8.
    uint32_t payloadCrc32;                ///< CRC-32 of all point records.
    uint32_t headerCrc32;                 ///< CRC-32 of the 92 bytes above.
};

static_assert(sizeof(TrackHeader) == 96,
              "TrackHeader must be exactly 96 bytes with no padding");
static_assert(offsetof(TrackHeader, headerCrc32) == 92,
              "headerCrc32 must be the final field of TrackHeader");
static_assert(alignof(TrackHeader) == 4, "TrackHeader must be 4-byte aligned");

// -----------------------------------------------------------------------------
// Runtime representation
// -----------------------------------------------------------------------------

/**
 * @brief A trackpoint in natural units, as the rest of the firmware sees it.
 *
 * encodeTrackPoint()/decodeTrackPoint() convert between this and the on-disk
 * record, saturating rather than wrapping when a value exceeds its field.
 */
struct TrackPoint {
    uint32_t timestampUtc        = 0;
    double   latitude            = 0.0;   ///< degrees
    double   longitude           = 0.0;   ///< degrees
    float    altitudeGpsM        = 0.0f;
    float    altitudeBaroM       = 0.0f;
    float    speedMs             = 0.0f;
    float    courseDeg           = 0.0f;  ///< 0..360
    float    pressurePa          = 0.0f;
    float    temperatureC        = 0.0f;
    float    humidityPct         = 0.0f;
    float    rollDeg             = 0.0f;
    float    pitchDeg            = 0.0f;
    float    headingDeg          = 0.0f;  ///< 0..360
    float    cumulativeDistanceM = 0.0f;
    float    hdop                = 0.0f;
    uint8_t  satellites          = 0;
    uint8_t  flags               = 0;
    uint8_t  headingQuality      = 0;

    bool has(PointFlag f) const { return (flags & static_cast<uint8_t>(f)) != 0; }
    void set(PointFlag f, bool on) {
        if (on) {
            flags |= static_cast<uint8_t>(f);
        } else {
            flags &= static_cast<uint8_t>(~static_cast<uint8_t>(f));
        }
    }
};

// -----------------------------------------------------------------------------
// Codec
// -----------------------------------------------------------------------------

/// Natural units -> on-disk record. Out-of-range values saturate.
void encodeTrackPoint(const TrackPoint& in, TrackPointRecord& out);

/// On-disk record -> natural units.
void decodeTrackPoint(const TrackPointRecord& in, TrackPoint& out);

// -----------------------------------------------------------------------------
// Header helpers
// -----------------------------------------------------------------------------

/// Zero the header and fill in magic, versions, sizes, id, name and status.
void initTrackHeader(TrackHeader& h, uint32_t trackId, const char* name);

/// Copy @p name into @p h, truncating safely and always NUL terminating.
void setTrackName(TrackHeader& h, const char* name);

/// CRC-32 of the header excluding its own headerCrc32 field.
uint32_t computeHeaderCrc(const TrackHeader& h);

/// Recompute and store headerCrc32. Call last, after every other field is set.
void finalizeTrackHeader(TrackHeader& h);

/**
 * @brief Check magic, version, declared sizes, name termination and header CRC.
 * @return true only if the header can be trusted to describe the payload.
 */
bool validateTrackHeader(const TrackHeader& h);

/// Byte offset of point @p index within the file.
constexpr size_t trackPointOffset(uint32_t index) {
    return sizeof(TrackHeader) + static_cast<size_t>(index) * sizeof(TrackPointRecord);
}

/// Number of whole point records that fit in a file of @p fileSize bytes.
/// Returns 0 if the file is too short to even hold a header.
uint32_t trackPointsInFile(size_t fileSize);

}  // namespace storage
}  // namespace ts
