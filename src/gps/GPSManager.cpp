#include "gps/GPSManager.h"

#include <Arduino.h>
#include <HardwareSerial.h>
#include <TinyGPS++.h>

#include "Config.h"
#include "board/BoardConfig.h"
#include "navigation/NavigationMath.h"
#include "utils/Logger.h"
#include "utils/MathUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace gps {
namespace {

constexpr const char* kTag = "GPS";

HardwareSerial gpsSerial(board::GPS_UART_NUM);
TinyGPSPlus    parser;

// GGA field 6 carries the fix quality and GSA field 2 the 2D/3D type; neither
// is exposed by TinyGPSPlus directly. A NEO-6M running GPS only emits the "GP"
// talker id, but some clones emit "GN", so both are registered.
TinyGPSCustom ggaQualityGp(parser, "GPGGA", 6);
TinyGPSCustom ggaQualityGn(parser, "GNGGA", 6);
TinyGPSCustom gsaFixTypeGp(parser, "GPGSA", 2);
TinyGPSCustom gsaFixTypeGn(parser, "GNGSA", 2);

/// Bytes consumed per poll(). At 9600 baud only ~20 bytes arrive per 20 ms
/// tick, so this ceiling is never reached in normal operation; it exists to
/// bound the worst case if the task was starved and the FIFO filled up.
constexpr size_t kMaxBytesPerPoll = 512;

uint8_t parseSmallInt(TinyGPSCustom& field, uint8_t fallback) {
    if (!field.isUpdated() && !field.isValid()) {
        return fallback;
    }
    const char* v = field.value();
    if (v == nullptr || v[0] == '\0') {
        return fallback;
    }
    const int parsed = atoi(v);
    return (parsed < 0 || parsed > 9) ? fallback : static_cast<uint8_t>(parsed);
}

}  // namespace

const char* gpsStatusName(GPSStatus status) {
    switch (status) {
        case GPSStatus::Fix3D:     return "3D";
        case GPSStatus::Fix2D:     return "2D";
        case GPSStatus::Searching: return "RICERCA";
        case GPSStatus::NoData:    return "NO DATI";
        case GPSStatus::NoModule:
        default:                   return "ASSENTE";
    }
}

// -----------------------------------------------------------------------------
// Bring-up
// -----------------------------------------------------------------------------

bool GPSManager::begin(uint32_t baud) {
    baud_ = (baud == 0) ? board::GPS_BAUD_DEFAULT : baud;

    // Enlarging the driver buffer before begin() is what makes the "never
    // blocks" promise safe: a late GPS task cannot lose a whole sentence.
    gpsSerial.setRxBufferSize(config::GPS_UART_RX_BUFFER);
    gpsSerial.begin(baud_, SERIAL_8N1, board::PIN_GPS_RX, board::PIN_GPS_TX);

    fix_    = GPSFix{};
    rawFix_ = GPSFix{};
    stats_  = GPSStats{};
    havePrevious_   = false;
    lastAcceptedMs_ = 0;
    updateRateHz_   = 1;
    ready_          = true;

    TS_LOGI(kTag, "UART%d up at %lu baud (RX=%d TX=%d)", board::GPS_UART_NUM,
            static_cast<unsigned long>(baud_), board::PIN_GPS_RX, board::PIN_GPS_TX);
    return true;
}

// -----------------------------------------------------------------------------
// Polling
// -----------------------------------------------------------------------------

bool GPSManager::poll() {
    if (!ready_) {
        return false;
    }

    size_t consumed = 0;
    bool   sawData  = false;

    while (gpsSerial.available() > 0 && consumed < kMaxBytesPerPoll) {
        const int c = gpsSerial.read();
        if (c < 0) {
            break;
        }
        parser.encode(static_cast<char>(c));
        ++consumed;
        sawData = true;
    }

    // More bytes still waiting than we were willing to take means the task is
    // falling behind; worth knowing about on the diagnostics screen.
    if (consumed >= kMaxBytesPerPoll && gpsSerial.available() > 0) {
        ++stats_.bufferOverruns;
    }

    if (sawData) {
        stats_.lastDataMs = millis();
    }
    stats_.charsProcessed   = parser.charsProcessed();
    stats_.sentencesWithFix = parser.sentencesWithFix();
    stats_.checksumErrors   = parser.failedChecksum();

    // A complete position only exists once the location fields updated.
    if (!parser.location.isUpdated()) {
        return false;
    }

    GPSFix candidate;
    if (!buildFixFromParser(candidate)) {
        return false;
    }

    rawFix_ = candidate;

    if (!passesGates(candidate)) {
        ++stats_.fixesRejected;
        return false;
    }
    if (!isPlausibleJump(candidate)) {
        ++stats_.jumpsRejected;
        ++stats_.fixesRejected;
        TS_LOGW(kTag, "rejected implausible jump");
        return false;
    }

    // Smooth and floor the speed here, once, on an already-accepted fix -
    // not the raw candidate, so a jump-rejected reading never pollutes the
    // filter's history. Every screen that reads fix.speedMs benefits, not
    // only the ones (SpeedScreen) that also happen to smooth it themselves.
    const float rawSpeedMs = candidate.speedMs;
    const float smoothedSpeedMs = haveSpeedFilter_
                                      ? math::lowPass(filteredSpeedMs_, rawSpeedMs,
                                                      config::GPS_SPEED_FILTER_ALPHA)
                                      : rawSpeedMs;
    haveSpeedFilter_ = true;
    filteredSpeedMs_ =
        (smoothedSpeedMs < config::GPS_SPEED_DEADZONE_MS) ? 0.0f : smoothedSpeedMs;
    candidate.speedMs = filteredSpeedMs_;

    candidate.valid = true;
    fix_            = candidate;
    lastAcceptedMs_ = candidate.timestampMs;
    havePrevious_   = true;
    ++stats_.fixesAccepted;

    // Discipline the system clock from GPS. TimeUtils refuses to let this
    // overwrite a more accurate NTP sync.
    if (candidate.hasTime && candidate.utc > 0) {
        timeutil::setUtc(candidate.utc, timeutil::TimeSource::GPS);
    }

    return true;
}

bool GPSManager::buildFixFromParser(GPSFix& out) {
    out = GPSFix{};
    out.timestampMs = millis();

    if (!parser.location.isValid()) {
        return false;
    }

    out.latitude    = parser.location.lat();
    out.longitude   = parser.location.lng();
    out.hasPosition = true;
    out.ageMs       = parser.location.age();

    if (parser.altitude.isValid()) {
        out.altitudeM   = static_cast<float>(parser.altitude.meters());
        out.hasAltitude = true;
    }
    if (parser.speed.isValid()) {
        out.speedMs = static_cast<float>(parser.speed.mps());
    }
    if (parser.course.isValid()) {
        out.courseDeg = nav::normalizeAngle360(static_cast<float>(parser.course.deg()));
    }
    if (parser.satellites.isValid()) {
        const uint32_t sats = parser.satellites.value();
        out.satellites = static_cast<uint8_t>((sats > 255U) ? 255U : sats);
    }
    if (parser.hdop.isValid()) {
        // value() is in hundredths in every 1.0.x release; hdop() only exists
        // in the newer ones, so the division keeps this version-agnostic.
        out.hdop = static_cast<float>(parser.hdop.value()) / 100.0f;
        if (out.hdop <= 0.0f) {
            out.hdop = 99.9f;
        }
    }

    out.fixQuality = parseSmallInt(ggaQualityGp.isValid() ? ggaQualityGp : ggaQualityGn, 0);
    out.fixType    = parseSmallInt(gsaFixTypeGp.isValid() ? gsaFixTypeGp : gsaFixTypeGn, 1);

    if (parser.date.isValid() && parser.time.isValid()) {
        const time_t utc = timeutil::fromGpsDateTime(
            static_cast<uint16_t>(parser.date.year()), parser.date.month(),
            parser.date.day(), parser.time.hour(), parser.time.minute(),
            parser.time.second());
        if (utc > 0) {
            out.utc     = utc;
            out.hasTime = true;
        }
    }

    // Course over ground is only meaningful above a walking-pace threshold.
    // Below it the receiver reports essentially random directions. The
    // threshold is user-adjustable (Settings::headingMinSpeedMs); this member
    // starts at the compiled-in default and is overridden at boot.
    out.courseValid = parser.course.isValid() &&
                      out.speedMs >= headingMinSpeedMs_;

    out.status = (out.fixType >= 3) ? GPSStatus::Fix3D : GPSStatus::Fix2D;
    return true;
}

bool GPSManager::passesGates(const GPSFix& candidate) const {
    if (!nav::isValidCoordinate(candidate.latitude, candidate.longitude)) {
        return false;
    }
    if (candidate.satellites < config::GPS_MIN_SATELLITES) {
        return false;
    }
    if (candidate.hdop > config::GPS_MAX_HDOP) {
        return false;
    }
    if (candidate.ageMs > config::GPS_FIX_MAX_AGE_MS) {
        return false;
    }
    // Quality 0 means "no fix" in the GGA sentence, whatever else it contains.
    if (candidate.fixQuality == 0) {
        return false;
    }
    return true;
}

bool GPSManager::isPlausibleJump(const GPSFix& candidate) const {
    if (!havePrevious_) {
        return true;   // nothing to compare against
    }

    const uint32_t dtMs = candidate.timestampMs - lastAcceptedMs_;
    if (dtMs == 0) {
        return true;
    }
    // After a long gap (tunnel, backpack, power cycle) any position is
    // legitimate, so do not apply the speed test.
    if (dtMs > 30000U) {
        return true;
    }

    const double distance = nav::haversineDistance(fix_.latitude, fix_.longitude,
                                                   candidate.latitude,
                                                   candidate.longitude);
    const double impliedSpeed = distance / (static_cast<double>(dtMs) / 1000.0);
    return impliedSpeed <= static_cast<double>(config::GPS_MAX_PLAUSIBLE_SPEED_MS);
}

// -----------------------------------------------------------------------------
// Accessors
// -----------------------------------------------------------------------------

GPSFix GPSManager::fix() const {
    GPSFix out = fix_;
    if (out.valid) {
        const uint32_t elapsed = millis() - out.timestampMs;
        out.ageMs = out.ageMs + elapsed;
        // A fix that has gone stale stops being valid, without needing anyone
        // to poll: consumers see the transition the moment they read it.
        if (out.ageMs > config::GPS_FIX_MAX_AGE_MS) {
            out.valid = false;
        }
    }
    out.status = status();
    return out;
}

GPSFix GPSManager::lastRawFix() const {
    GPSFix out = rawFix_;
    out.status = status();
    return out;
}

GPSStatus GPSManager::status() const {
    if (!ready_ || stats_.charsProcessed == 0) {
        return GPSStatus::NoModule;
    }
    if (!hasSerialActivity()) {
        return GPSStatus::NoData;
    }
    if (!fix_.valid && !havePrevious_) {
        return GPSStatus::Searching;
    }
    if (millis() - lastAcceptedMs_ > config::GPS_FIX_MAX_AGE_MS) {
        return GPSStatus::Searching;
    }
    return (fix_.fixType >= 3) ? GPSStatus::Fix3D : GPSStatus::Fix2D;
}

bool GPSManager::hasSerialActivity() const {
    if (stats_.lastDataMs == 0) {
        return false;
    }
    return (millis() - stats_.lastDataMs) < config::GPS_NO_DATA_TIMEOUT_MS;
}

uint32_t GPSManager::timeSinceFixMs() const {
    if (!havePrevious_) {
        return UINT32_MAX;
    }
    return millis() - lastAcceptedMs_;
}

void GPSManager::resetJumpFilter() {
    havePrevious_ = false;
    // A speed average carried over across a long gap (this is called when a
    // recording starts) is stale, not a real measurement of anything.
    haveSpeedFilter_ = false;
}

// -----------------------------------------------------------------------------
// UBX configuration
// -----------------------------------------------------------------------------

void GPSManager::sendUbx(uint8_t classId, uint8_t msgId, const uint8_t* payload,
                         uint16_t length) {
    uint8_t header[6] = {0xB5, 0x62, classId, msgId,
                         static_cast<uint8_t>(length & 0xFF),
                         static_cast<uint8_t>(length >> 8)};
    gpsSerial.write(header, sizeof(header));
    if (payload != nullptr && length > 0) {
        gpsSerial.write(payload, length);
    }

    // 8-bit Fletcher checksum over everything after the two sync bytes.
    uint8_t ckA = 0;
    uint8_t ckB = 0;
    for (size_t i = 2; i < sizeof(header); ++i) {
        ckA = static_cast<uint8_t>(ckA + header[i]);
        ckB = static_cast<uint8_t>(ckB + ckA);
    }
    for (uint16_t i = 0; i < length; ++i) {
        ckA = static_cast<uint8_t>(ckA + payload[i]);
        ckB = static_cast<uint8_t>(ckB + ckA);
    }
    const uint8_t trailer[2] = {ckA, ckB};
    gpsSerial.write(trailer, sizeof(trailer));
    gpsSerial.flush();
}

bool GPSManager::waitForUbxAck(uint8_t classId, uint8_t msgId, uint32_t timeoutMs) {
    // Minimal UBX-ACK-ACK recogniser: B5 62 05 01 02 00 <cls> <id> ck ck.
    const uint8_t expected[8] = {0xB5, 0x62, 0x05, 0x01, 0x02, 0x00, classId, msgId};
    size_t matched = 0;
    const uint32_t deadline = millis() + timeoutMs;

    while (millis() < deadline) {
        while (gpsSerial.available() > 0) {
            const int c = gpsSerial.read();
            if (c < 0) {
                break;
            }
            const uint8_t byte = static_cast<uint8_t>(c);

            if (byte == expected[matched]) {
                ++matched;
                if (matched == sizeof(expected)) {
                    return true;
                }
            } else {
                // Restart, but allow this byte to begin a new match.
                matched = (byte == expected[0]) ? 1 : 0;
            }

            // Keep feeding the NMEA parser so a failed configuration attempt
            // does not also blind us to the position stream.
            parser.encode(static_cast<char>(c));
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return false;
}

bool GPSManager::trySetUpdateRate(uint8_t hz) {
    if (!ready_) {
        return false;
    }
    if (hz != 1 && hz != 2 && hz != 5) {
        TS_LOGW(kTag, "refusing update rate %u Hz", hz);
        return false;
    }
    if (hz == updateRateHz_) {
        return true;
    }

    const uint16_t measRateMs = static_cast<uint16_t>(1000U / hz);
    const uint8_t payload[6] = {
        static_cast<uint8_t>(measRateMs & 0xFF),
        static_cast<uint8_t>(measRateMs >> 8),
        0x01, 0x00,   // navRate: one nav solution per measurement
        0x01, 0x00,   // timeRef: GPS time
    };

    sendUbx(0x06, 0x08, payload, sizeof(payload));   // CFG-RATE

    if (!waitForUbxAck(0x06, 0x08, 1200)) {
        // The module ignored us. Leaving updateRateHz_ alone is the whole
        // point: the firmware must not claim a rate it did not get.
        TS_LOGW(kTag, "no ACK for %u Hz, staying at %u Hz", hz, updateRateHz_);
        return false;
    }

    updateRateHz_ = hz;
    TS_LOGI(kTag, "update rate acknowledged at %u Hz", hz);
    return true;
}

}  // namespace gps
}  // namespace ts
