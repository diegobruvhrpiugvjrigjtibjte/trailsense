#include "utils/Logger.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>

namespace ts {
namespace log {
namespace {

SemaphoreHandle_t   g_mutex = nullptr;
volatile Level      g_runtimeLevel = Level::Info;
bool                g_initialised = false;

char   g_ring[RING_CAPACITY][LINE_MAX_LENGTH];
size_t g_ringHead  = 0;   ///< next slot to write
size_t g_ringCount = 0;

/// How long a caller will wait for the log mutex. Logging must never be the
/// reason a sensor task misses its deadline, so a contended log line is
/// dropped rather than blocking indefinitely.
constexpr TickType_t kMutexWaitTicks = pdMS_TO_TICKS(20);

bool lock() {
    if (g_mutex == nullptr) {
        return false;
    }
    return xSemaphoreTake(g_mutex, kMutexWaitTicks) == pdTRUE;
}

void unlock() {
    if (g_mutex != nullptr) {
        xSemaphoreGive(g_mutex);
    }
}

void pushRing(const char* line) {
    std::strncpy(g_ring[g_ringHead], line, LINE_MAX_LENGTH - 1);
    g_ring[g_ringHead][LINE_MAX_LENGTH - 1] = '\0';
    g_ringHead = (g_ringHead + 1) % RING_CAPACITY;
    if (g_ringCount < RING_CAPACITY) {
        ++g_ringCount;
    }
}

}  // namespace

void init(uint32_t serialBaud) {
    if (g_initialised) {
        return;
    }
    Serial.begin(serialBaud);

    g_mutex = xSemaphoreCreateMutex();
    g_ringHead  = 0;
    g_ringCount = 0;
    g_initialised = true;
}

void setRuntimeLevel(Level level) {
    g_runtimeLevel = level;
}

Level runtimeLevel() {
    return g_runtimeLevel;
}

const char* levelTag(Level level) {
    switch (level) {
        case Level::Error:   return "E";
        case Level::Warn:    return "W";
        case Level::Info:    return "I";
        case Level::Debug:   return "D";
        case Level::Verbose: return "V";
        default:             return "?";
    }
}

void writeV(Level level, const char* module, const char* fmt, va_list args) {
    if (level == Level::None || static_cast<uint8_t>(level) >
                                static_cast<uint8_t>(g_runtimeLevel)) {
        return;
    }
    if (fmt == nullptr) {
        return;
    }

    // Formatting happens on the caller's stack. LINE_MAX_LENGTH is 120 bytes,
    // which every task stack in Config.h can absorb comfortably.
    char line[LINE_MAX_LENGTH];
    const uint32_t ms = millis();

    const int prefixLen = std::snprintf(line, sizeof(line), "[%6lu.%03lu] %s/%-5s ",
                                        static_cast<unsigned long>(ms / 1000U),
                                        static_cast<unsigned long>(ms % 1000U),
                                        levelTag(level),
                                        (module != nullptr) ? module : "-");
    if (prefixLen < 0 || static_cast<size_t>(prefixLen) >= sizeof(line)) {
        return;
    }

    // vsnprintf always NUL terminates and never writes past the bound, so an
    // over-long message is truncated rather than smashing the stack.
    std::vsnprintf(line + prefixLen, sizeof(line) - static_cast<size_t>(prefixLen),
                   fmt, args);

    if (!lock()) {
        // Could not take the mutex in time: still emit to the console so the
        // message is not lost, just skip the shared ring buffer.
        Serial.println(line);
        return;
    }
    Serial.println(line);
    pushRing(line);
    unlock();
}

void write(Level level, const char* module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    writeV(level, module, fmt, args);
    va_end(args);
}

size_t recentCount() {
    if (!lock()) {
        return 0;
    }
    const size_t n = g_ringCount;
    unlock();
    return n;
}

bool recentLine(size_t index, char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return false;
    }
    out[0] = '\0';

    if (!lock()) {
        return false;
    }
    bool ok = false;
    if (index < g_ringCount) {
        // Oldest entry sits `count` slots behind the head.
        const size_t slot = (g_ringHead + RING_CAPACITY - g_ringCount + index) % RING_CAPACITY;
        std::strncpy(out, g_ring[slot], outSize - 1);
        out[outSize - 1] = '\0';
        ok = true;
    }
    unlock();
    return ok;
}

void clearRecent() {
    if (!lock()) {
        return;
    }
    g_ringHead  = 0;
    g_ringCount = 0;
    unlock();
}

}  // namespace log
}  // namespace ts
