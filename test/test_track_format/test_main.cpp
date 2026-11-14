/**
 * @file test_main.cpp
 * @brief Unit tests for the binary track file format and its codec.
 *
 * These tests protect the one thing the user cannot recreate: their recorded
 * data. They check that the layout is byte-stable, that encoding is lossless
 * to within the documented resolution, that out-of-range values saturate
 * instead of wrapping, and that corruption is always detected.
 */

#include <unity.h>

#include <cmath>
#include <cstring>

#include "storage/CRC.h"
#include "storage/TrackFormat.h"

using namespace ts;
using namespace ts::storage;

void setUp(void) {}
void tearDown(void) {}

// =============================================================================
// Layout
// =============================================================================

/// If these ever change, previously recorded files stop being readable.
static void test_binary_layout_is_stable(void) {
    TEST_ASSERT_EQUAL_UINT32(44u, static_cast<uint32_t>(sizeof(TrackPointRecord)));
    TEST_ASSERT_EQUAL_UINT32(96u, static_cast<uint32_t>(sizeof(TrackHeader)));
    TEST_ASSERT_EQUAL_UINT32(92u, static_cast<uint32_t>(offsetof(TrackHeader, headerCrc32)));
    TEST_ASSERT_EQUAL_UINT32(88u, static_cast<uint32_t>(offsetof(TrackHeader, payloadCrc32)));
    TEST_ASSERT_EQUAL_UINT32(60u, static_cast<uint32_t>(offsetof(TrackHeader, name)));
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(TRACK_FORMAT_VERSION));
}

static void test_point_offsets(void) {
    TEST_ASSERT_EQUAL_UINT32(96u, static_cast<uint32_t>(trackPointOffset(0)));
    TEST_ASSERT_EQUAL_UINT32(140u, static_cast<uint32_t>(trackPointOffset(1)));
    TEST_ASSERT_EQUAL_UINT32(96u + 44u * 100u,
                             static_cast<uint32_t>(trackPointOffset(100)));

    TEST_ASSERT_EQUAL_UINT32(0u, trackPointsInFile(0));
    TEST_ASSERT_EQUAL_UINT32(0u, trackPointsInFile(95));
    TEST_ASSERT_EQUAL_UINT32(0u, trackPointsInFile(96));
    TEST_ASSERT_EQUAL_UINT32(1u, trackPointsInFile(96 + 44));
    TEST_ASSERT_EQUAL_UINT32(1u, trackPointsInFile(96 + 44 + 20));  // torn write
    TEST_ASSERT_EQUAL_UINT32(10u, trackPointsInFile(96 + 44 * 10));
}

// =============================================================================
// Point codec
// =============================================================================

static TrackPoint samplePoint(void) {
    TrackPoint p;
    p.timestampUtc        = 1753600000u;
    p.latitude            = 42.1234567;
    p.longitude           = 13.7654321;
    p.altitudeGpsM        = 1432.0f;
    p.altitudeBaroM       = 1428.0f;
    p.speedMs             = 1.37f;
    p.courseDeg           = 217.4f;
    p.pressurePa          = 85321.45f;
    p.temperatureC        = 12.34f;
    p.humidityPct         = 61.25f;
    p.rollDeg             = -12.75f;
    p.pitchDeg            = 5.5f;
    p.headingDeg          = 218.9f;
    p.cumulativeDistanceM = 4321.6f;
    p.hdop                = 1.4f;
    p.satellites          = 9;
    p.flags               = kFlagFixValid | kFlagBaroValid | kFlagEnvValid;
    p.headingQuality      = 200;
    return p;
}

static void test_point_round_trip(void) {
    const TrackPoint in = samplePoint();

    TrackPointRecord rec;
    encodeTrackPoint(in, rec);

    TrackPoint out;
    decodeTrackPoint(rec, out);

    TEST_ASSERT_EQUAL_UINT32(in.timestampUtc, out.timestampUtc);
    // 1e-7 degrees resolution: better than 2 cm.
    TEST_ASSERT_TRUE(std::fabs(in.latitude - out.latitude) < 1e-7);
    TEST_ASSERT_TRUE(std::fabs(in.longitude - out.longitude) < 1e-7);
    TEST_ASSERT_FLOAT_WITHIN(0.5f,   in.altitudeGpsM,        out.altitudeGpsM);
    TEST_ASSERT_FLOAT_WITHIN(0.5f,   in.altitudeBaroM,       out.altitudeBaroM);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.speedMs,             out.speedMs);
    TEST_ASSERT_FLOAT_WITHIN(0.05f,  in.courseDeg,           out.courseDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.pressurePa,          out.pressurePa);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.temperatureC,        out.temperatureC);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.humidityPct,         out.humidityPct);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.rollDeg,             out.rollDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, in.pitchDeg,            out.pitchDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.05f,  in.headingDeg,          out.headingDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.05f,  in.cumulativeDistanceM, out.cumulativeDistanceM);
    TEST_ASSERT_FLOAT_WITHIN(0.05f,  in.hdop,                out.hdop);
    TEST_ASSERT_EQUAL_UINT8(in.satellites,     out.satellites);
    TEST_ASSERT_EQUAL_UINT8(in.flags,          out.flags);
    TEST_ASSERT_EQUAL_UINT8(in.headingQuality, out.headingQuality);
}

static void test_negative_coordinates_round_trip(void) {
    TrackPoint in = samplePoint();
    in.latitude  = -33.8688197;
    in.longitude = -151.2092955;
    in.altitudeGpsM = -120.0f;
    in.temperatureC = -18.75f;
    in.rollDeg      = -179.5f;

    TrackPointRecord rec;
    encodeTrackPoint(in, rec);
    TrackPoint out;
    decodeTrackPoint(rec, out);

    TEST_ASSERT_TRUE(std::fabs(in.latitude - out.latitude) < 1e-7);
    TEST_ASSERT_TRUE(std::fabs(in.longitude - out.longitude) < 1e-7);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, -120.0f, out.altitudeGpsM);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, -18.75f, out.temperatureC);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, -179.5f, out.rollDeg);
}

/// Angles outside [0,360) must wrap, not saturate: a course of -10 is 350.
static void test_angle_encoding_wraps(void) {
    TrackPoint in;
    TrackPointRecord rec;
    TrackPoint out;

    in.courseDeg = 370.0f;
    in.headingDeg = -10.0f;
    encodeTrackPoint(in, rec);
    decodeTrackPoint(rec, out);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 10.0f, out.courseDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 350.0f, out.headingDeg);

    in.courseDeg = 359.99f;
    encodeTrackPoint(in, rec);
    TEST_ASSERT_TRUE(rec.courseDdeg <= 3599);

    in.courseDeg = NAN;
    encodeTrackPoint(in, rec);
    TEST_ASSERT_EQUAL_UINT16(0, rec.courseDdeg);
}

/// A glitching sensor must produce a clamped value, never a wrapped one: an
/// altitude of 40 000 m has to become 32 767, not -25 536.
static void test_out_of_range_values_saturate(void) {
    TrackPoint in;
    TrackPointRecord rec;

    in.altitudeGpsM = 40000.0f;
    in.altitudeBaroM = -40000.0f;
    in.speedMs = 5000.0f;         // 500 000 cm/s
    in.hdop = 99.0f;              // 990 > 255
    in.temperatureC = 500.0f;     // 50 000 > 32 767
    in.humidityPct = 900.0f;      // 90 000 > 65 535
    encodeTrackPoint(in, rec);

    TEST_ASSERT_EQUAL_INT16(32767, rec.altGpsM);
    TEST_ASSERT_EQUAL_INT16(-32768, rec.altBaroM);
    TEST_ASSERT_EQUAL_UINT16(65535, rec.speedCms);
    TEST_ASSERT_EQUAL_UINT8(255, rec.hdopX10);
    TEST_ASSERT_EQUAL_INT16(32767, rec.tempC100);
    TEST_ASSERT_EQUAL_UINT16(65535, rec.humPct100);
}

static void test_non_finite_values_become_zero(void) {
    TrackPoint in;
    in.altitudeGpsM = NAN;
    in.speedMs = INFINITY;
    in.pressurePa = -INFINITY;
    in.temperatureC = NAN;

    TrackPointRecord rec;
    encodeTrackPoint(in, rec);

    TEST_ASSERT_EQUAL_INT16(0, rec.altGpsM);
    TEST_ASSERT_EQUAL_UINT16(0, rec.speedCms);
    TEST_ASSERT_EQUAL_UINT32(0u, rec.pressurePa100);
    TEST_ASSERT_EQUAL_INT16(0, rec.tempC100);
}

static void test_reserved_field_is_zeroed(void) {
    TrackPointRecord rec;
    std::memset(&rec, 0xAB, sizeof(rec));
    TrackPoint in = samplePoint();
    encodeTrackPoint(in, rec);
    // encodeTrackPoint must fully initialise the record, otherwise stale bytes
    // would leak into the file and break the payload CRC across reboots.
    TEST_ASSERT_EQUAL_UINT16(0, rec.reserved);
}

static void test_point_flags(void) {
    TrackPoint p;
    TEST_ASSERT_FALSE(p.has(kFlagWaypoint));

    p.set(kFlagWaypoint, true);
    p.set(kFlagFixValid, true);
    TEST_ASSERT_TRUE(p.has(kFlagWaypoint));
    TEST_ASSERT_TRUE(p.has(kFlagFixValid));
    TEST_ASSERT_FALSE(p.has(kFlagSegmentStart));

    p.set(kFlagWaypoint, false);
    TEST_ASSERT_FALSE(p.has(kFlagWaypoint));
    TEST_ASSERT_TRUE(p.has(kFlagFixValid));   // clearing one must not clear all
}

// =============================================================================
// Header
// =============================================================================

static void test_header_init_and_validate(void) {
    TrackHeader h;
    initTrackHeader(h, 42, "Monte Velino");

    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_UINT32(42u, h.trackId);
    TEST_ASSERT_EQUAL_STRING("Monte Velino", h.name);
    TEST_ASSERT_EQUAL_UINT16(TRACK_FORMAT_VERSION, h.formatVersion);
    TEST_ASSERT_EQUAL_UINT16(sizeof(TrackHeader), h.headerSize);
    TEST_ASSERT_EQUAL_UINT16(sizeof(TrackPointRecord), h.pointSize);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TrackStatus::Incomplete), h.status);
    TEST_ASSERT_EQUAL_MEMORY(TRACK_MAGIC, h.magic, 4);
}

static void test_header_crc_covers_every_field(void) {
    TrackHeader h;
    initTrackHeader(h, 7, "Salita");
    h.pointCount = 1234;
    h.distanceCm = 987654;
    h.status = static_cast<uint8_t>(TrackStatus::Complete);
    finalizeTrackHeader(h);
    TEST_ASSERT_TRUE(validateTrackHeader(h));

    // Flipping any single byte before the CRC field must invalidate the header.
    uint8_t* raw = reinterpret_cast<uint8_t*>(&h);
    for (size_t i = 0; i < offsetof(TrackHeader, headerCrc32); ++i) {
        const uint8_t original = raw[i];
        raw[i] = static_cast<uint8_t>(original ^ 0xFF);
        TEST_ASSERT_FALSE(validateTrackHeader(h));
        raw[i] = original;
    }
    TEST_ASSERT_TRUE(validateTrackHeader(h));
}

static void test_header_rejects_wrong_metadata(void) {
    TrackHeader h;

    initTrackHeader(h, 1, "x");
    h.magic[0] = 'X';
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    initTrackHeader(h, 1, "x");
    h.formatVersion = TRACK_FORMAT_VERSION + 1;
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    initTrackHeader(h, 1, "x");
    h.headerSize = 64;
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    initTrackHeader(h, 1, "x");
    h.pointSize = 32;
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    initTrackHeader(h, 1, "x");
    h.status = 99;
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    // An unterminated name would let string code run past the struct.
    initTrackHeader(h, 1, "x");
    std::memset(h.name, 'A', TRACK_NAME_CAPACITY);
    finalizeTrackHeader(h);
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    // A header of all zeroes (freshly erased flash) must not pass.
    std::memset(&h, 0, sizeof(h));
    TEST_ASSERT_FALSE(validateTrackHeader(h));

    // Nor should a header of all 0xFF (erased NOR flash).
    std::memset(&h, 0xFF, sizeof(h));
    TEST_ASSERT_FALSE(validateTrackHeader(h));
}

static void test_name_truncation_and_termination(void) {
    TrackHeader h;

    // Exactly at the limit.
    const char* exact = "abcdefghijklmnopqrstuvwxy";   // 25 chars
    initTrackHeader(h, 1, exact);
    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_STRING(exact, h.name);

    // Longer than the field: truncated, still terminated, still valid.
    const char* tooLong = "Esperimento pressione di luglio sul Monte Velino";
    initTrackHeader(h, 2, tooLong);
    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(TRACK_NAME_MAX_CHARS),
                             static_cast<uint32_t>(std::strlen(h.name)));
    TEST_ASSERT_EQUAL_MEMORY(tooLong, h.name, TRACK_NAME_MAX_CHARS);

    // Empty and null names are legal.
    initTrackHeader(h, 3, "");
    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_STRING("", h.name);

    initTrackHeader(h, 4, nullptr);
    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_STRING("", h.name);

    // Renaming must leave no trailing garbage from the previous, longer name.
    initTrackHeader(h, 5, "un nome molto lungo qui");
    setTrackName(h, "corto");
    TEST_ASSERT_EQUAL_STRING("corto", h.name);
    for (size_t i = 5; i < TRACK_NAME_CAPACITY; ++i) {
        TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(h.name[i]));
    }
}

/// Simulates the full write/read cycle against a byte buffer, the way
/// TrackStorage does against a file.
static void test_serialised_file_round_trip(void) {
    constexpr uint32_t kPoints = 25;
    uint8_t file[sizeof(TrackHeader) + kPoints * sizeof(TrackPointRecord)];
    std::memset(file, 0, sizeof(file));

    TrackHeader h;
    initTrackHeader(h, 1001, "Piani del palazzo");

    // Write the points.
    for (uint32_t i = 0; i < kPoints; ++i) {
        TrackPoint p = samplePoint();
        p.timestampUtc = 1753600000u + i;
        p.latitude  = 42.0 + i * 0.0001;
        p.longitude = 13.0 + i * 0.00015;
        p.cumulativeDistanceM = static_cast<float>(i) * 12.5f;
        p.set(kFlagWaypoint, (i % 7) == 0);

        TrackPointRecord rec;
        encodeTrackPoint(p, rec);
        std::memcpy(file + trackPointOffset(i), &rec, sizeof(rec));
    }

    // Finalise the header over the payload.
    h.pointCount   = kPoints;
    h.status       = static_cast<uint8_t>(TrackStatus::Complete);
    h.payloadCrc32 = crc::crc32(file + sizeof(TrackHeader),
                                kPoints * sizeof(TrackPointRecord));
    finalizeTrackHeader(h);
    std::memcpy(file, &h, sizeof(h));

    // --- read back -------------------------------------------------------
    TrackHeader readHeader;
    std::memcpy(&readHeader, file, sizeof(readHeader));
    TEST_ASSERT_TRUE(validateTrackHeader(readHeader));
    TEST_ASSERT_EQUAL_UINT32(kPoints, readHeader.pointCount);
    TEST_ASSERT_EQUAL_UINT32(kPoints, trackPointsInFile(sizeof(file)));
    TEST_ASSERT_EQUAL_STRING("Piani del palazzo", readHeader.name);

    const uint32_t payloadCrc = crc::crc32(file + sizeof(TrackHeader),
                                           kPoints * sizeof(TrackPointRecord));
    TEST_ASSERT_EQUAL_UINT32(readHeader.payloadCrc32, payloadCrc);

    for (uint32_t i = 0; i < kPoints; ++i) {
        TrackPointRecord rec;
        std::memcpy(&rec, file + trackPointOffset(i), sizeof(rec));
        TrackPoint p;
        decodeTrackPoint(rec, p);

        TEST_ASSERT_EQUAL_UINT32(1753600000u + i, p.timestampUtc);
        TEST_ASSERT_TRUE(std::fabs(p.latitude - (42.0 + i * 0.0001)) < 1e-7);
        TEST_ASSERT_FLOAT_WITHIN(0.05f, static_cast<float>(i) * 12.5f,
                                 p.cumulativeDistanceM);
        TEST_ASSERT_EQUAL_INT((i % 7) == 0 ? 1 : 0, p.has(kFlagWaypoint) ? 1 : 0);
    }

    // Corrupting one payload byte must be caught by the payload CRC.
    file[sizeof(TrackHeader) + 5] ^= 0x01;
    TEST_ASSERT_TRUE(readHeader.payloadCrc32 !=
                     crc::crc32(file + sizeof(TrackHeader),
                                kPoints * sizeof(TrackPointRecord)));
}

/// The recovery path: an interrupted file has a trailing partial record and an
/// Incomplete status. It must be repairable to a whole number of points.
static void test_truncated_file_recovery_shape(void) {
    constexpr uint32_t kWhole = 12;
    const size_t tornSize = sizeof(TrackHeader) +
                            kWhole * sizeof(TrackPointRecord) + 17;

    TEST_ASSERT_EQUAL_UINT32(kWhole, trackPointsInFile(tornSize));

    TrackHeader h;
    initTrackHeader(h, 5, "Interrotto");
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TrackStatus::Incomplete), h.status);
    TEST_ASSERT_EQUAL_UINT32(0u, h.payloadCrc32);
    TEST_ASSERT_TRUE(validateTrackHeader(h));

    // After repair the header stays valid with the recovered marker.
    h.pointCount = kWhole;
    h.status = static_cast<uint8_t>(TrackStatus::Recovered);
    finalizeTrackHeader(h);
    TEST_ASSERT_TRUE(validateTrackHeader(h));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TrackStatus::Recovered), h.status);
}

int main(int, char**) {
    UNITY_BEGIN();

    RUN_TEST(test_binary_layout_is_stable);
    RUN_TEST(test_point_offsets);

    RUN_TEST(test_point_round_trip);
    RUN_TEST(test_negative_coordinates_round_trip);
    RUN_TEST(test_angle_encoding_wraps);
    RUN_TEST(test_out_of_range_values_saturate);
    RUN_TEST(test_non_finite_values_become_zero);
    RUN_TEST(test_reserved_field_is_zeroed);
    RUN_TEST(test_point_flags);

    RUN_TEST(test_header_init_and_validate);
    RUN_TEST(test_header_crc_covers_every_field);
    RUN_TEST(test_header_rejects_wrong_metadata);
    RUN_TEST(test_name_truncation_and_termination);
    RUN_TEST(test_serialised_file_round_trip);
    RUN_TEST(test_truncated_file_recovery_shape);

    return UNITY_END();
}
