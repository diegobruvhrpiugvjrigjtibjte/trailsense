#include "storage/ExperimentStorage.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "Config.h"
#include "sensors/Barometry.h"
#include "storage/CRC.h"
#include "storage/StorageManager.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace storage {
namespace {

constexpr const char* kTag = "EXP";
constexpr const char* kExtension = ".tse";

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

void copyBounded(char* dst, size_t capacity, const char* src) {
    std::memset(dst, 0, capacity);
    if (src == nullptr) {
        return;
    }
    size_t i = 0;
    while (i + 1 < capacity && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

}  // namespace

const char* referenceModeName(ReferenceMode mode) {
    switch (mode) {
        case ReferenceMode::AutoFromGps: return "Auto GPS";
        case ReferenceMode::ManualQnh:   return "Manuale";
        case ReferenceMode::Uncalibrated:
        default:                         return "Non calibr.";
    }
}

ExperimentStorage& ExperimentStorage::instance() {
    static ExperimentStorage inst;
    return inst;
}

void ExperimentStorage::buildPath(uint32_t id, char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    std::snprintf(out, outSize, "%s/%lu%s", config::PATH_EXPERIMENTS,
                  static_cast<unsigned long>(id), kExtension);
}

bool ExperimentStorage::begin() {
    if (!StorageManager::instance().isMounted()) {
        return false;
    }
    TS_LOGI(kTag, "%u experiment(s) on disk", experimentCount());
    return true;
}

// -----------------------------------------------------------------------------
// Codec
// -----------------------------------------------------------------------------

void ExperimentStorage::encodeMeasurement(const Measurement& in,
                                          MeasurementRecord& out) {
    std::memset(&out, 0, sizeof(out));

    out.timestampUtc    = in.timestampUtc;
    out.latE7           = saturate<int32_t>(in.latitude * 1e7, -900000000.0, 900000000.0);
    out.lonE7           = saturate<int32_t>(in.longitude * 1e7, -1800000000.0, 1800000000.0);
    out.pressurePa100   = saturate<uint32_t>(static_cast<double>(in.pressurePa) * 100.0,
                                             0.0, 4294967295.0);
    out.seaLevelPa100   = saturate<uint32_t>(static_cast<double>(in.seaLevelPa) * 100.0,
                                             0.0, 4294967295.0);
    out.altBaroCm       = saturate<int32_t>(static_cast<double>(in.altitudeBaroM) * 100.0,
                                            -2147483648.0, 2147483647.0);
    out.altGpsM         = saturate<int16_t>(in.altitudeGpsM, -32768.0, 32767.0);
    out.pressureStdPa10 = saturate<uint16_t>(static_cast<double>(in.pressureStdPa) * 10.0,
                                             0.0, 65535.0);
    out.tempC100        = saturate<int16_t>(static_cast<double>(in.temperatureC) * 100.0,
                                            -32768.0, 32767.0);
    out.humPct100       = saturate<uint16_t>(static_cast<double>(in.humidityPct) * 100.0,
                                             0.0, 65535.0);
    out.sampleCount     = in.sampleCount;
    out.satellites      = in.satellites;
    out.hdopX10         = saturate<uint8_t>(static_cast<double>(in.hdop) * 10.0, 0.0, 255.0);
    out.flags           = in.flags;
    out.index           = in.index;
    copyBounded(out.note, MEASUREMENT_NOTE_CAPACITY, in.note);
}

void ExperimentStorage::decodeMeasurement(const MeasurementRecord& in,
                                          Measurement& out) {
    out.timestampUtc  = in.timestampUtc;
    out.latitude      = static_cast<double>(in.latE7) / 1e7;
    out.longitude     = static_cast<double>(in.lonE7) / 1e7;
    out.pressurePa    = static_cast<float>(in.pressurePa100) / 100.0f;
    out.seaLevelPa    = static_cast<float>(in.seaLevelPa100) / 100.0f;
    out.altitudeBaroM = static_cast<float>(in.altBaroCm) / 100.0f;
    out.altitudeGpsM  = static_cast<float>(in.altGpsM);
    out.pressureStdPa = static_cast<float>(in.pressureStdPa10) / 10.0f;
    out.temperatureC  = static_cast<float>(in.tempC100) / 100.0f;
    out.humidityPct   = static_cast<float>(in.humPct100) / 100.0f;
    out.sampleCount   = in.sampleCount;
    out.satellites    = in.satellites;
    out.hdop          = static_cast<float>(in.hdopX10) / 10.0f;
    out.flags         = in.flags;
    out.index         = in.index;
    copyBounded(out.note, MEASUREMENT_NOTE_CAPACITY, in.note);
}

// -----------------------------------------------------------------------------
// Header I/O
// -----------------------------------------------------------------------------

bool ExperimentStorage::readHeader(const char* path, ExperimentHeader& out) {
    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    const size_t got = f.read(reinterpret_cast<uint8_t*>(&out), sizeof(out));
    f.close();

    if (got != sizeof(out)) {
        return false;
    }
    if (std::memcmp(out.magic, EXPERIMENT_MAGIC, sizeof(EXPERIMENT_MAGIC)) != 0) {
        return false;
    }
    if (out.version != EXPERIMENT_FORMAT_VERSION ||
        out.headerSize != sizeof(ExperimentHeader) ||
        out.measurementSize != sizeof(MeasurementRecord)) {
        return false;
    }
    // The name must terminate inside its buffer before anything treats it as
    // a C string.
    bool terminated = false;
    for (size_t i = 0; i < EXPERIMENT_NAME_CAPACITY; ++i) {
        if (out.name[i] == '\0') {
            terminated = true;
            break;
        }
    }
    if (!terminated) {
        return false;
    }

    const uint32_t expected =
        crc::crc32(&out, offsetof(ExperimentHeader, headerCrc32));
    return expected == out.headerCrc32;
}

bool ExperimentStorage::writeHeader(const char* path, ExperimentHeader& header) {
    header.headerCrc32 = crc::crc32(&header, offsetof(ExperimentHeader, headerCrc32));

    File f = LittleFS.open(path, "r+");
    if (!f) {
        return false;
    }
    f.seek(0);
    const size_t written =
        f.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    f.close();
    return written == sizeof(header);
}

bool ExperimentStorage::recomputePayloadCrc(const char* path,
                                            ExperimentHeader& header) {
    File f = LittleFS.open(path, "r");
    if (!f) {
        return false;
    }
    if (!f.seek(sizeof(ExperimentHeader))) {
        f.close();
        return false;
    }

    MeasurementRecord rec;
    uint32_t running = crc::CRC32_INIT;
    uint32_t counted = 0;

    while (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) == sizeof(rec)) {
        running = crc::crc32Update(running, &rec, sizeof(rec));
        ++counted;
    }
    f.close();

    header.measurementCount = counted;
    header.payloadCrc32     = crc::crc32Finalize(running);
    return true;
}

// -----------------------------------------------------------------------------
// Listing
// -----------------------------------------------------------------------------

uint8_t ExperimentStorage::listExperiments(ExperimentInfo* out, uint8_t maxEntries) {
    if (out == nullptr || maxEntries == 0) {
        return 0;
    }
    StorageManager::Lock lock;
    if (!lock.held() || !StorageManager::instance().isMounted()) {
        return 0;
    }

    File dir = LittleFS.open(config::PATH_EXPERIMENTS);
    if (!dir || !dir.isDirectory()) {
        return 0;
    }

    uint8_t count = 0;
    File entry = dir.openNextFile();
    while (entry && count < maxEntries) {
        const char* name = entry.name();
        const size_t nameLen = (name != nullptr) ? std::strlen(name) : 0;
        if (!entry.isDirectory() && nameLen > 4 &&
            std::strcmp(name + nameLen - 4, kExtension) == 0) {
            ExperimentHeader header;
            if (entry.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) ==
                sizeof(header)) {
                const uint32_t expected =
                    crc::crc32(&header, offsetof(ExperimentHeader, headerCrc32));
                if (std::memcmp(header.magic, EXPERIMENT_MAGIC, 4) == 0 &&
                    header.headerCrc32 == expected) {
                    ExperimentInfo& info = out[count];
                    info = ExperimentInfo{};
                    info.id = header.experimentId;
                    copyBounded(info.name, EXPERIMENT_NAME_CAPACITY, header.name);
                    info.createdUtc       = header.createdUtc;
                    info.measurementCount = header.measurementCount;
                    info.seaLevelPa = static_cast<float>(header.seaLevelPa100) / 100.0f;
                    info.referenceMode = static_cast<ReferenceMode>(header.referenceMode);
                    info.valid = true;
                    ++count;
                }
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();

    // Newest first.
    for (uint8_t i = 1; i < count; ++i) {
        ExperimentInfo key = out[i];
        int8_t j = static_cast<int8_t>(i) - 1;
        while (j >= 0 && out[j].createdUtc < key.createdUtc) {
            out[j + 1] = out[j];
            --j;
        }
        out[j + 1] = key;
    }
    return count;
}

uint8_t ExperimentStorage::experimentCount() {
    StorageManager::Lock lock;
    if (!lock.held() || !StorageManager::instance().isMounted()) {
        return 0;
    }
    File dir = LittleFS.open(config::PATH_EXPERIMENTS);
    if (!dir || !dir.isDirectory()) {
        return 0;
    }
    uint8_t count = 0;
    File entry = dir.openNextFile();
    while (entry && count < 255) {
        const char* name = entry.name();
        const size_t nameLen = (name != nullptr) ? std::strlen(name) : 0;
        if (!entry.isDirectory() && nameLen > 4 &&
            std::strcmp(name + nameLen - 4, kExtension) == 0) {
            ++count;
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    return count;
}

bool ExperimentStorage::findExperiment(uint32_t id, ExperimentInfo& out) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }
    ExperimentHeader header;
    if (!readHeader(path, header)) {
        return false;
    }

    out = ExperimentInfo{};
    out.id = header.experimentId;
    copyBounded(out.name, EXPERIMENT_NAME_CAPACITY, header.name);
    out.createdUtc       = header.createdUtc;
    out.measurementCount = header.measurementCount;
    out.seaLevelPa       = static_cast<float>(header.seaLevelPa100) / 100.0f;
    out.referenceMode    = static_cast<ReferenceMode>(header.referenceMode);
    out.valid            = true;
    return true;
}

// -----------------------------------------------------------------------------
// Session management
// -----------------------------------------------------------------------------

bool ExperimentStorage::create(const char* name, uint32_t& outId) {
    auto& sm = StorageManager::instance();
    if (!sm.isMounted() || !sm.hasFreeSpace(16 * 1024)) {
        TS_LOGE(kTag, "cannot create experiment: storage unavailable or full");
        return false;
    }

    outId = sm.nextTrackId();   // one shared id space keeps the two from colliding

    char path[40];
    buildPath(outId, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    ExperimentHeader header;
    std::memset(&header, 0, sizeof(header));
    std::memcpy(header.magic, EXPERIMENT_MAGIC, sizeof(header.magic));
    header.version         = EXPERIMENT_FORMAT_VERSION;
    header.headerSize      = static_cast<uint16_t>(sizeof(ExperimentHeader));
    header.measurementSize = static_cast<uint16_t>(sizeof(MeasurementRecord));
    header.experimentId    = outId;
    header.createdUtc      = static_cast<uint32_t>(timeutil::nowUtc());
    header.referenceMode   = static_cast<uint8_t>(ReferenceMode::Uncalibrated);
    header.payloadCrc32    = crc::crc32(nullptr, 0);
    copyBounded(header.name, EXPERIMENT_NAME_CAPACITY, name);
    header.headerCrc32 = crc::crc32(&header, offsetof(ExperimentHeader, headerCrc32));

    File f = LittleFS.open(path, "w");
    if (!f) {
        TS_LOGE(kTag, "cannot create %s", path);
        return false;
    }
    const size_t written =
        f.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    f.close();

    if (written != sizeof(header)) {
        LittleFS.remove(path);
        sm.noteWriteError();
        return false;
    }
    TS_LOGI(kTag, "created experiment %lu '%s'", static_cast<unsigned long>(outId),
            header.name);
    return true;
}

bool ExperimentStorage::deleteExperiment(uint32_t id) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held() || !LittleFS.exists(path)) {
        return false;
    }
    const bool ok = LittleFS.remove(path);
    if (ok) {
        TS_LOGW(kTag, "deleted experiment %lu", static_cast<unsigned long>(id));
    }
    return ok;
}

bool ExperimentStorage::renameExperiment(uint32_t id, const char* newName) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }
    ExperimentHeader header;
    if (!readHeader(path, header)) {
        return false;
    }
    copyBounded(header.name, EXPERIMENT_NAME_CAPACITY, newName);
    return writeHeader(path, header);
}

bool ExperimentStorage::setReference(uint32_t id, float seaLevelPa,
                                     ReferenceMode mode) {
    if (mode != ReferenceMode::Uncalibrated && !baro::isPlausiblePressure(seaLevelPa)) {
        TS_LOGW(kTag, "rejected reference %.0f Pa", static_cast<double>(seaLevelPa));
        return false;
    }

    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }
    ExperimentHeader header;
    if (!readHeader(path, header)) {
        return false;
    }
    header.seaLevelPa100 =
        saturate<uint32_t>(static_cast<double>(seaLevelPa) * 100.0, 0.0, 4294967295.0);
    header.referenceMode = static_cast<uint8_t>(mode);

    if (!writeHeader(path, header)) {
        return false;
    }
    TS_LOGI(kTag, "experiment %lu reference %.2f hPa (%s)",
            static_cast<unsigned long>(id), static_cast<double>(baro::paToHpa(seaLevelPa)),
            referenceModeName(mode));
    return true;
}

// -----------------------------------------------------------------------------
// Measurements
// -----------------------------------------------------------------------------

bool ExperimentStorage::addMeasurement(uint32_t id, const Measurement& m) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    ExperimentHeader header;
    if (!readHeader(path, header)) {
        TS_LOGE(kTag, "experiment %lu header unreadable",
                static_cast<unsigned long>(id));
        return false;
    }
    if (header.measurementCount >= EXPERIMENT_MAX_MEASUREMENTS) {
        TS_LOGW(kTag, "experiment %lu is full (%u measurements)",
                static_cast<unsigned long>(id), EXPERIMENT_MAX_MEASUREMENTS);
        return false;
    }

    Measurement stored = m;
    stored.index = static_cast<uint8_t>(header.measurementCount + 1);

    MeasurementRecord rec;
    encodeMeasurement(stored, rec);

    File f = LittleFS.open(path, "a");
    if (!f) {
        StorageManager::instance().noteWriteError();
        return false;
    }
    const size_t written = f.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
    f.close();

    if (written != sizeof(rec)) {
        StorageManager::instance().noteWriteError();
        TS_LOGE(kTag, "measurement write was short");
        return false;
    }

    // Recompute rather than incrementally update: the file is small, and a
    // recomputed CRC also catches anything that went wrong earlier.
    if (!recomputePayloadCrc(path, header)) {
        return false;
    }
    if (!writeHeader(path, header)) {
        return false;
    }

    TS_LOGI(kTag, "experiment %lu: measurement %u at %.2f hPa",
            static_cast<unsigned long>(id), stored.index,
            static_cast<double>(baro::paToHpa(stored.pressurePa)));
    return true;
}

bool ExperimentStorage::deleteMeasurement(uint32_t id, uint16_t index) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    ExperimentHeader header;
    if (!readHeader(path, header)) {
        return false;
    }
    if (index >= header.measurementCount) {
        return false;
    }

    // Rewrite the file without the deleted record, renumbering the rest so the
    // user-visible sequence stays 1..n with no gaps.
    File src = LittleFS.open(path, "r");
    File tmp = LittleFS.open("/exp/.rewrite", "w");
    if (!src || !tmp) {
        if (src) src.close();
        if (tmp) tmp.close();
        return false;
    }

    ExperimentHeader newHeader = header;
    tmp.write(reinterpret_cast<const uint8_t*>(&newHeader), sizeof(newHeader));
    src.seek(sizeof(ExperimentHeader));

    MeasurementRecord rec;
    uint16_t readIndex  = 0;
    uint16_t writeIndex = 0;
    bool ok = true;

    while (src.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) == sizeof(rec)) {
        if (readIndex != index) {
            ++writeIndex;
            rec.index = static_cast<uint8_t>(writeIndex);
            if (tmp.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec)) !=
                sizeof(rec)) {
                ok = false;
                break;
            }
        }
        ++readIndex;
    }

    src.close();
    tmp.close();

    if (!ok) {
        LittleFS.remove("/exp/.rewrite");
        StorageManager::instance().noteWriteError();
        return false;
    }

    LittleFS.remove(path);
    if (!LittleFS.rename("/exp/.rewrite", path)) {
        TS_LOGE(kTag, "rename failed while deleting measurement");
        return false;
    }

    if (!recomputePayloadCrc(path, newHeader) || !writeHeader(path, newHeader)) {
        return false;
    }

    TS_LOGW(kTag, "experiment %lu: measurement %u deleted, %u remain",
            static_cast<unsigned long>(id), index + 1, writeIndex);
    return true;
}

uint16_t ExperimentStorage::readMeasurements(uint32_t id, Measurement* out,
                                             uint16_t maxEntries) {
    if (out == nullptr || maxEntries == 0) {
        return 0;
    }
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return 0;
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
        return 0;
    }
    if (!f.seek(sizeof(ExperimentHeader))) {
        f.close();
        return 0;
    }

    MeasurementRecord rec;
    uint16_t count = 0;
    while (count < maxEntries &&
           f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) == sizeof(rec)) {
        decodeMeasurement(rec, out[count]);
        ++count;
    }
    f.close();
    return count;
}

// -----------------------------------------------------------------------------
// Statistics
// -----------------------------------------------------------------------------

ExperimentStats ExperimentStorage::computeStats(const Measurement* items,
                                                uint16_t count) {
    ExperimentStats stats;
    if (items == nullptr || count == 0) {
        return stats;
    }

    stats.count = count;
    stats.pressureMinPa = items[0].pressurePa;
    stats.pressureMaxPa = items[0].pressurePa;
    stats.altitudeMinM  = items[0].altitudeBaroM;
    stats.altitudeMaxM  = items[0].altitudeBaroM;

    double pressureSum = 0.0;
    double altitudeSum = 0.0;

    for (uint16_t i = 0; i < count; ++i) {
        const float p = items[i].pressurePa;
        const float a = items[i].altitudeBaroM;

        if (p < stats.pressureMinPa) stats.pressureMinPa = p;
        if (p > stats.pressureMaxPa) stats.pressureMaxPa = p;
        if (a < stats.altitudeMinM)  stats.altitudeMinM = a;
        if (a > stats.altitudeMaxM)  stats.altitudeMaxM = a;

        pressureSum += p;
        altitudeSum += a;
    }

    stats.pressureMeanPa  = static_cast<float>(pressureSum / count);
    stats.altitudeMeanM   = static_cast<float>(altitudeSum / count);
    stats.deltaPressurePa = stats.pressureMaxPa - stats.pressureMinPa;
    stats.deltaAltitudeM  = stats.altitudeMaxM - stats.altitudeMinM;

    // A straight line needs at least two points with different altitudes.
    // Below that the fit is meaningless and is reported as invalid rather
    // than as a slope of zero.
    if (count < 2) {
        return stats;
    }

    // The regression runs on a bounded stack array; long sessions are trimmed
    // to the most recent points rather than allocating.
    constexpr uint16_t kMaxFitPoints = 64;
    float xs[kMaxFitPoints];
    float ys[kMaxFitPoints];
    const uint16_t n = (count > kMaxFitPoints) ? kMaxFitPoints : count;
    const uint16_t offset = count - n;

    for (uint16_t i = 0; i < n; ++i) {
        xs[i] = items[offset + i].altitudeBaroM;
        ys[i] = baro::paToHpa(items[offset + i].pressurePa);
    }

    const math::LinearFit fit = math::linearRegression(xs, ys, n);
    stats.fitValid     = fit.valid;
    stats.slopeHpaPerM = fit.slope;
    stats.interceptHpa = fit.intercept;
    stats.correlation  = fit.r;
    return stats;
}

// -----------------------------------------------------------------------------
// Export
// -----------------------------------------------------------------------------

bool ExperimentStorage::exportCsv(uint32_t id, Print& out) {
    char path[40];
    buildPath(id, path, sizeof(path));

    StorageManager::Lock lock;
    if (!lock.held()) {
        return false;
    }

    ExperimentHeader header;
    if (!readHeader(path, header)) {
        return false;
    }

    File f = LittleFS.open(path, "r");
    if (!f || !f.seek(sizeof(ExperimentHeader))) {
        if (f) f.close();
        return false;
    }

    out.printf("# TrailSense experiment export v%u\r\n", EXPERIMENT_FORMAT_VERSION);
    out.printf("# id=%lu name=%s measurements=%lu\r\n",
               static_cast<unsigned long>(header.experimentId), header.name,
               static_cast<unsigned long>(header.measurementCount));
    out.printf("# sea_level_reference_hpa=%.2f mode=%s\r\n",
               static_cast<double>(header.seaLevelPa100) / 10000.0,
               referenceModeName(static_cast<ReferenceMode>(header.referenceMode)));
    out.print("index,utc_iso,unix_utc,latitude,longitude,alt_gps_m,alt_baro_m,"
              "pressure_pa,pressure_hpa,pressure_std_pa,sea_level_pa,"
              "temperature_c,humidity_pct,samples,satellites,hdop,stable,note\r\n");

    MeasurementRecord rec;
    char isoBuf[24];
    uint32_t rows = 0;

    while (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) == sizeof(rec)) {
        Measurement m;
        decodeMeasurement(rec, m);
        timeutil::formatIsoUtc(isoBuf, sizeof(isoBuf),
                               static_cast<time_t>(m.timestampUtc));

        out.printf("%u,%s,%lu,%.7f,%.7f,%.1f,%.2f,%.2f,%.4f,%.2f,%.2f,"
                   "%.2f,%.2f,%u,%u,%.1f,%u,%s\r\n",
                   m.index, isoBuf, static_cast<unsigned long>(m.timestampUtc),
                   m.latitude, m.longitude,
                   static_cast<double>(m.altitudeGpsM),
                   static_cast<double>(m.altitudeBaroM),
                   static_cast<double>(m.pressurePa),
                   static_cast<double>(baro::paToHpa(m.pressurePa)),
                   static_cast<double>(m.pressureStdPa),
                   static_cast<double>(m.seaLevelPa),
                   static_cast<double>(m.temperatureC),
                   static_cast<double>(m.humidityPct),
                   m.sampleCount, m.satellites,
                   static_cast<double>(m.hdop),
                   m.has(kMeasStable) ? 1U : 0U,
                   m.note);
        ++rows;
    }

    f.close();
    out.printf("# end, %lu rows\r\n", static_cast<unsigned long>(rows));
    return true;
}

}  // namespace storage
}  // namespace ts
