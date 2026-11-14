#include "utils/TimeUtils.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>
#include <sys/time.h>

#include "Config.h"
#include "utils/Logger.h"

namespace ts {
namespace timeutil {
namespace {

constexpr const char* kTag = "TIME";

TimeStatus g_status;
char       g_tz[64] = {0};

/// Confidence ranking used to stop a weaker source clobbering a stronger one.
uint8_t rank(TimeSource s) {
    switch (s) {
        case TimeSource::NTP:  return 3;
        case TimeSource::GPS:  return 2;
        case TimeSource::User: return 1;
        default:               return 0;
    }
}

/// Sanity floor: 2024-01-01. Anything earlier means the clock is not really set.
constexpr time_t kMinPlausibleUtc = 1704067200;

/**
 * @brief Days since 1970-01-01 for a proleptic Gregorian date.
 *
 * ESP-IDF's newlib does not provide timegm(), and mktime() would apply the
 * display timezone - which would silently shift every GPS timestamp by the
 * local UTC offset. This is Howard Hinnant's civil-date algorithm: exact,
 * branch-light, and valid across the whole range we care about.
 *
 * @param y Full year, e.g. 2026.
 * @param m Month 1..12.
 * @param d Day 1..31.
 */
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const int      era = ((y >= 0) ? y : (y - 399)) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);              // 0..399
    const unsigned doy = (153U * (m + ((m > 2) ? -3U : 9U)) + 2U) / 5U + d - 1U;
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;          // 0..146096
    return static_cast<int64_t>(era) * 146097LL + static_cast<int64_t>(doe) - 719468LL;
}

}  // namespace

void init() {
    if (g_tz[0] == '\0') {
        setTimezone(config::DEFAULT_TZ_POSIX);
    }
    g_status = TimeStatus{};
}

void setTimezone(const char* posixTz) {
    if (posixTz == nullptr || posixTz[0] == '\0') {
        return;
    }
    std::strncpy(g_tz, posixTz, sizeof(g_tz) - 1);
    g_tz[sizeof(g_tz) - 1] = '\0';
    setenv("TZ", g_tz, 1);
    tzset();
}

const char* timezoneString() {
    return g_tz;
}

bool setUtc(time_t utc, TimeSource source, bool force) {
    if (utc < kMinPlausibleUtc) {
        return false;  // implausible: refuse rather than move the clock to 1970
    }
    // Never let a weaker source overwrite a stronger one during a session.
    if (!force && g_status.valid && rank(source) < rank(g_status.source)) {
        return false;
    }

    struct timeval tv;
    tv.tv_sec  = utc;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);

    g_status.source      = source;
    g_status.lastSyncMs  = millis();
    g_status.lastSyncUtc = utc;
    g_status.valid       = true;

    TS_LOGI(kTag, "clock set from %s (utc=%lld)", sourceName(source),
            static_cast<long long>(utc));
    return true;
}

time_t fromGpsDateTime(uint16_t year, uint8_t month, uint8_t day,
                       uint8_t hour, uint8_t minute, uint8_t second) {
    // A NEO-6M without a fix reports year 2000 / month 0 / day 0.
    if (year < 2024 || year > 2099) return 0;
    if (month < 1 || month > 12)    return 0;
    if (day < 1 || day > 31)        return 0;
    if (hour > 23 || minute > 59)   return 0;
    if (second > 60)                return 0;  // 60 is a legal leap second

    // GPS delivers UTC, so the conversion must ignore the display timezone.
    const int64_t days = daysFromCivil(static_cast<int>(year), month, day);
    const int64_t utc  = days * 86400LL +
                         static_cast<int64_t>(hour) * 3600LL +
                         static_cast<int64_t>(minute) * 60LL +
                         static_cast<int64_t>(second);

    return (utc < static_cast<int64_t>(kMinPlausibleUtc)) ? 0 : static_cast<time_t>(utc);
}

time_t nowUtc() {
    if (!g_status.valid) {
        return 0;
    }
    return time(nullptr);
}

bool isValid() {
    return g_status.valid;
}

TimeStatus status() {
    return g_status;
}

const char* sourceName(TimeSource source) {
    switch (source) {
        case TimeSource::NTP:  return "NTP";
        case TimeSource::GPS:  return "GPS";
        case TimeSource::User: return "Manuale";
        default:               return "--";
    }
}

bool localTime(struct tm& out) {
    if (!g_status.valid) {
        return false;
    }
    const time_t now = time(nullptr);
    return localtime_r(&now, &out) != nullptr;
}

bool utcTime(struct tm& out) {
    if (!g_status.valid) {
        return false;
    }
    const time_t now = time(nullptr);
    return gmtime_r(&now, &out) != nullptr;
}

void formatClock(char* out, size_t outSize, bool use24h, bool localTz) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    struct tm t;
    const bool ok = localTz ? localTime(t) : utcTime(t);
    if (!ok) {
        std::snprintf(out, outSize, "--:--");
        return;
    }
    if (use24h) {
        std::snprintf(out, outSize, "%02d:%02d", t.tm_hour, t.tm_min);
    } else {
        int h = t.tm_hour % 12;
        if (h == 0) {
            h = 12;
        }
        std::snprintf(out, outSize, "%02d:%02d %s", h, t.tm_min,
                      (t.tm_hour < 12) ? "AM" : "PM");
    }
}

void formatClockSeconds(char* out, size_t outSize, bool use24h, bool localTz) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    struct tm t;
    const bool ok = localTz ? localTime(t) : utcTime(t);
    if (!ok) {
        std::snprintf(out, outSize, "--:--:--");
        return;
    }
    if (use24h) {
        std::snprintf(out, outSize, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    } else {
        int h = t.tm_hour % 12;
        if (h == 0) {
            h = 12;
        }
        std::snprintf(out, outSize, "%02d:%02d:%02d %s", h, t.tm_min, t.tm_sec,
                      (t.tm_hour < 12) ? "AM" : "PM");
    }
}

void formatDate(char* out, size_t outSize, DateFormat fmt, bool localTz) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    struct tm t;
    const bool ok = localTz ? localTime(t) : utcTime(t);
    if (!ok) {
        std::snprintf(out, outSize, "--/--/----");
        return;
    }
    const int year  = t.tm_year + 1900;
    const int month = t.tm_mon + 1;
    switch (fmt) {
        case DateFormat::MDY:
            std::snprintf(out, outSize, "%02d/%02d/%04d", month, t.tm_mday, year);
            break;
        case DateFormat::YMD:
            std::snprintf(out, outSize, "%04d-%02d-%02d", year, month, t.tm_mday);
            break;
        case DateFormat::DMY:
        default:
            std::snprintf(out, outSize, "%02d/%02d/%04d", t.tm_mday, month, year);
            break;
    }
}

void formatIsoUtc(char* out, size_t outSize, time_t utc) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    struct tm t;
    if (utc <= 0 || gmtime_r(&utc, &t) == nullptr) {
        out[0] = '\0';
        return;
    }
    std::snprintf(out, outSize, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
}

void formatShortLocal(char* out, size_t outSize, time_t utc) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    struct tm t;
    if (utc <= 0 || localtime_r(&utc, &t) == nullptr) {
        std::snprintf(out, outSize, "--");
        return;
    }
    // Clamping keeps every conversion two digits wide, which makes the output
    // length provable rather than merely likely.
    const int day    = (t.tm_mday < 1) ? 1 : ((t.tm_mday > 31) ? 31 : t.tm_mday);
    const int month  = (t.tm_mon < 0) ? 1 : ((t.tm_mon > 11) ? 12 : t.tm_mon + 1);
    const int hour   = (t.tm_hour < 0) ? 0 : ((t.tm_hour > 23) ? 23 : t.tm_hour);
    const int minute = (t.tm_min < 0) ? 0 : ((t.tm_min > 59) ? 59 : t.tm_min);
    std::snprintf(out, outSize, "%02d/%02d %02d:%02d", day, month, hour, minute);
}

void formatDuration(char* out, size_t outSize, uint32_t seconds) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    const uint32_t h = seconds / 3600U;
    const uint32_t m = (seconds % 3600U) / 60U;
    const uint32_t s = seconds % 60U;

    if (h > 0) {
        std::snprintf(out, outSize, "%luh %02lum",
                      static_cast<unsigned long>(h), static_cast<unsigned long>(m));
    } else if (m > 0) {
        std::snprintf(out, outSize, "%lum %02lus",
                      static_cast<unsigned long>(m), static_cast<unsigned long>(s));
    } else {
        std::snprintf(out, outSize, "%lus", static_cast<unsigned long>(s));
    }
}

void formatDurationClock(char* out, size_t outSize, uint32_t seconds) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    const uint32_t h = seconds / 3600U;
    const uint32_t m = (seconds % 3600U) / 60U;
    const uint32_t s = seconds % 60U;
    std::snprintf(out, outSize, "%02lu:%02lu:%02lu",
                  static_cast<unsigned long>(h),
                  static_cast<unsigned long>(m),
                  static_cast<unsigned long>(s));
}

}  // namespace timeutil
}  // namespace ts
