/**
 * @file TimeUtils.h
 * @brief System clock, time sources and human-readable formatting.
 *
 * The device has no battery-backed RTC, so the clock is whatever the last
 * trusted source said, plus the time the ESP32's internal timer has counted
 * since. Three sources exist, in decreasing order of confidence:
 *
 *   NTP  - accurate to milliseconds, needs WiFi.
 *   GPS  - accurate to microseconds, needs a fix and clear sky.
 *   User - typed in by hand, or restored from the last value written to NVS
 *          before shutdown. Good enough to timestamp a file, no better.
 *
 * The active source is always shown on the Diagnostics screen, so a timestamp
 * is never presented as more trustworthy than it is.
 *
 * Everything stored on disk is UTC. The timezone is applied only for display.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

namespace ts {
namespace timeutil {

enum class TimeSource : uint8_t {
    None = 0,  ///< Never set: the clock reads 1970 and must not be trusted.
    User,      ///< Set by hand or restored from NVS at boot.
    GPS,       ///< From a valid GPS fix.
    NTP,       ///< From an NTP server over WiFi.
};

struct TimeStatus {
    TimeSource source        = TimeSource::None;
    uint32_t   lastSyncMs    = 0;      ///< millis() at the last successful set.
    time_t     lastSyncUtc   = 0;      ///< The UTC value that was set.
    bool       valid         = false;  ///< Has the clock ever been set?
};

/// Initialise the timezone and restore any previously saved wall-clock time.
void init();

/**
 * @brief Set the system clock.
 *
 * A lower-confidence source never overwrites a higher-confidence one within
 * the same session unless @p force is set, so a coarse GPS second cannot undo
 * a millisecond-accurate NTP sync.
 *
 * @return true if the clock was actually changed.
 */
bool setUtc(time_t utc, TimeSource source, bool force = false);

/// Compose a UTC timestamp from GPS date/time fields. Returns 0 if the fields
/// are outside the valid ranges (which a NEO-6M emits before it has a fix).
time_t fromGpsDateTime(uint16_t year, uint8_t month, uint8_t day,
                       uint8_t hour, uint8_t minute, uint8_t second);

/// Current UTC. Returns 0 when the clock has never been set.
time_t nowUtc();

/// True once any source has set the clock.
bool isValid();

TimeStatus status();

/// Short label for the current source: "NTP", "GPS", "Manuale", "--".
const char* sourceName(TimeSource source);

// --- Timezone ---------------------------------------------------------------

/**
 * @brief Apply a POSIX TZ string, e.g. "CET-1CEST,M3.5.0/2,M10.5.0/3".
 *
 * Using the POSIX form rather than a fixed offset is what makes daylight
 * saving change automatically and correctly.
 */
void setTimezone(const char* posixTz);

/// The currently applied TZ string. Never null.
/// Named with the "String" suffix on purpose: newlib's <time.h> defines
/// `timezone` as a macro for `_timezone` under some feature-test settings, and
/// a function called `timezone()` would be silently mangled by it.
const char* timezoneString();

/// Fill @p out with local broken-down time. False if the clock is unset.
bool localTime(struct tm& out);

/// Fill @p out with UTC broken-down time. False if the clock is unset.
bool utcTime(struct tm& out);

// --- Formatting -------------------------------------------------------------

/// "14:35" or "02:35 PM" depending on @p use24h. Writes "--:--" if unset.
void formatClock(char* out, size_t outSize, bool use24h, bool localTz = true);

/// "14:35:07". Writes "--:--:--" if unset.
void formatClockSeconds(char* out, size_t outSize, bool use24h, bool localTz = true);

/// Date format selector for the Settings screen.
enum class DateFormat : uint8_t { DMY = 0, MDY, YMD };

/// "27/07/2026", "07/27/2026" or "2026-07-27". Writes "--/--/----" if unset.
void formatDate(char* out, size_t outSize, DateFormat fmt, bool localTz = true);

/// ISO 8601 UTC, e.g. "2026-07-27T12:34:56Z". Used in CSV exports.
void formatIsoUtc(char* out, size_t outSize, time_t utc);

/**
 * @brief "27/07 14:35" - a stored timestamp in local time, compact enough for
 *        a list row on an 80 pixel wide panel.
 *
 * Every field is clamped to its legal range before formatting, so the output
 * width is bounded no matter what the stored value contains. Writes "--" for a
 * zero or unconvertible timestamp.
 */
void formatShortLocal(char* out, size_t outSize, time_t utc);

/// "1h 23m", "23m 04s" or "45s" depending on magnitude.
void formatDuration(char* out, size_t outSize, uint32_t seconds);

/// "01:23:45" - fixed width, for the recording screen.
void formatDurationClock(char* out, size_t outSize, uint32_t seconds);

}  // namespace timeutil
}  // namespace ts
