/**
 * @file ExperimentStorage.h
 * @brief Storage for pressure/altitude experiment sessions.
 *
 * An experiment is a named series of deliberate, averaged measurements - not a
 * continuous log. A session typically holds ten to fifty points (one per floor
 * of a building, or one per switchback of a climb), so the file is small and
 * individual measurements can be deleted by rewriting it.
 *
 * File layout: /exp/<id>.tse
 *      [ ExperimentHeader     : 64 bytes ]
 *      [ MeasurementRecord * n: 64 bytes each ]
 *
 * The same integrity approach as tracks: magic, version, header CRC and
 * payload CRC, all verified on read.
 */

#pragma once

#include <cstddef>
#include <cstdint>

class Print;

namespace ts {
namespace storage {

constexpr char     EXPERIMENT_MAGIC[4]      = {'T', 'S', 'E', 'X'};
constexpr uint16_t EXPERIMENT_FORMAT_VERSION = 1;
constexpr size_t   EXPERIMENT_NAME_CAPACITY  = 28;
constexpr size_t   MEASUREMENT_NOTE_CAPACITY = 24;
constexpr uint16_t EXPERIMENT_MAX_MEASUREMENTS = 200;

/// How the sea-level reference for this session was obtained.
enum class ReferenceMode : uint8_t {
    Uncalibrated = 0,  ///< No reference yet: altitude cannot be computed.
    AutoFromGps  = 1,  ///< Derived once from GPS altitude (mode A).
    ManualQnh    = 2,  ///< Typed in by the user (mode B).
};

const char* referenceModeName(ReferenceMode mode);

/// Per-measurement state bits.
enum MeasurementFlag : uint8_t {
    kMeasGpsValid  = 0x01,  ///< Position came from a fix that passed the gates.
    kMeasStable    = 0x02,  ///< Pressure standard deviation within tolerance.
    kMeasHasAlt    = 0x04,  ///< Barometric altitude is meaningful.
    kMeasHasHum    = 0x08,
};

// -----------------------------------------------------------------------------
// On-disk records
// -----------------------------------------------------------------------------

struct ExperimentHeader {
    char     magic[4];
    uint16_t version;
    uint16_t headerSize;
    uint32_t experimentId;
    uint32_t createdUtc;
    uint32_t measurementCount;
    uint32_t seaLevelPa100;    ///< Session reference * 100, pascals.
    uint16_t measurementSize;
    uint8_t  referenceMode;    ///< ReferenceMode
    uint8_t  reserved0;
    char     name[EXPERIMENT_NAME_CAPACITY];
    uint32_t payloadCrc32;
    uint32_t headerCrc32;
};

static_assert(sizeof(ExperimentHeader) == 64,
              "ExperimentHeader must be exactly 64 bytes");
static_assert(offsetof(ExperimentHeader, headerCrc32) == 60,
              "headerCrc32 must be the final field");

struct MeasurementRecord {
    uint32_t timestampUtc;
    int32_t  latE7;
    int32_t  lonE7;
    uint32_t pressurePa100;     ///< Mean of the averaged samples.
    uint32_t seaLevelPa100;     ///< Reference in force when it was taken.
    int32_t  altBaroCm;         ///< Barometric altitude, centimetres.
    int16_t  altGpsM;
    uint16_t pressureStdPa10;   ///< Standard deviation * 10, pascals.
    int16_t  tempC100;
    uint16_t humPct100;
    uint16_t sampleCount;       ///< Raw readings that went into the mean.
    uint8_t  satellites;
    uint8_t  hdopX10;
    uint8_t  flags;
    uint8_t  index;             ///< 1-based sequence number shown to the user.
    uint16_t reserved;
    char     note[MEASUREMENT_NOTE_CAPACITY];
};

static_assert(sizeof(MeasurementRecord) == 64,
              "MeasurementRecord must be exactly 64 bytes");

// -----------------------------------------------------------------------------
// Runtime representation
// -----------------------------------------------------------------------------

struct Measurement {
    uint32_t timestampUtc = 0;
    double   latitude     = 0.0;
    double   longitude    = 0.0;
    float    pressurePa   = 0.0f;
    float    pressureStdPa = 0.0f;
    float    seaLevelPa   = 0.0f;
    float    altitudeBaroM = 0.0f;
    float    altitudeGpsM  = 0.0f;
    float    temperatureC  = 0.0f;
    float    humidityPct   = 0.0f;
    uint16_t sampleCount   = 0;
    uint8_t  satellites    = 0;
    float    hdop          = 0.0f;
    uint8_t  flags         = 0;
    uint8_t  index         = 0;
    char     note[MEASUREMENT_NOTE_CAPACITY] = {0};

    bool has(MeasurementFlag f) const { return (flags & static_cast<uint8_t>(f)) != 0; }
};

/// Summary shown in the experiment list.
struct ExperimentInfo {
    uint32_t      id = 0;
    char          name[EXPERIMENT_NAME_CAPACITY] = {0};
    uint32_t      createdUtc       = 0;
    uint32_t      measurementCount = 0;
    float         seaLevelPa       = 0.0f;
    ReferenceMode referenceMode    = ReferenceMode::Uncalibrated;
    bool          valid            = false;
};

/// Derived statistics over a set of measurements, for the analysis screen.
struct ExperimentStats {
    float pressureMinPa = 0.0f;
    float pressureMaxPa = 0.0f;
    float pressureMeanPa = 0.0f;
    float altitudeMinM  = 0.0f;
    float altitudeMaxM  = 0.0f;
    float altitudeMeanM = 0.0f;
    float deltaPressurePa = 0.0f;
    float deltaAltitudeM  = 0.0f;
    /// Least-squares fit of pressure (hPa) against altitude (m).
    float slopeHpaPerM   = 0.0f;
    float interceptHpa   = 0.0f;
    float correlation    = 0.0f;
    bool  fitValid       = false;
    uint16_t count       = 0;
};

class ExperimentStorage {
public:
    static ExperimentStorage& instance();

    bool begin();

    uint8_t listExperiments(ExperimentInfo* out, uint8_t maxEntries);
    uint8_t experimentCount();
    bool    findExperiment(uint32_t id, ExperimentInfo& out);

    /// Create a new, empty session. @p outId receives the assigned id.
    bool create(const char* name, uint32_t& outId);

    bool deleteExperiment(uint32_t id);
    bool renameExperiment(uint32_t id, const char* newName);

    /// Store the session's sea-level reference.
    bool setReference(uint32_t id, float seaLevelPa, ReferenceMode mode);

    /// Append one measurement. Fails once EXPERIMENT_MAX_MEASUREMENTS is hit.
    bool addMeasurement(uint32_t id, const Measurement& m);

    /// Remove measurement @p index (0-based) by rewriting the file.
    bool deleteMeasurement(uint32_t id, uint16_t index);

    uint16_t readMeasurements(uint32_t id, Measurement* out, uint16_t maxEntries);

    /// Compute statistics and the regression line over a measurement array.
    static ExperimentStats computeStats(const Measurement* items, uint16_t count);

    bool exportCsv(uint32_t id, Print& out);

    static void buildPath(uint32_t id, char* out, size_t outSize);

private:
    ExperimentStorage() = default;

    bool readHeader(const char* path, ExperimentHeader& out);
    bool writeHeader(const char* path, ExperimentHeader& header);
    bool recomputePayloadCrc(const char* path, ExperimentHeader& header);

    static void encodeMeasurement(const Measurement& in, MeasurementRecord& out);
    static void decodeMeasurement(const MeasurementRecord& in, Measurement& out);
};

}  // namespace storage
}  // namespace ts
