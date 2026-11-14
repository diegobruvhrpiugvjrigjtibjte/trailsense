/**
 * @file Logger.h
 * @brief Levelled, thread-safe logging over the USB CDC console.
 *
 * Two independent filters:
 *  - Compile time (TS_LOG_LEVEL in Config.h): anything above the configured
 *    level is removed by the preprocessor, so its format strings and arguments
 *    do not even reach the binary.
 *  - Run time (setRuntimeLevel): can be lowered further from the Settings
 *    screen without reflashing.
 *
 * The last few lines are also kept in a small RAM ring buffer so the
 * Diagnostics screen can show what happened without a PC attached.
 *
 * NEVER log secrets. WiFiManager logs SSIDs but never passwords; there is a
 * deliberate absence of any "log the credentials" helper here.
 */

#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>

#include "Config.h"

namespace ts {
namespace log {

enum class Level : uint8_t {
    None    = 0,
    Error   = 1,
    Warn    = 2,
    Info    = 3,
    Debug   = 4,
    Verbose = 5,
};

/// Lines kept in the in-RAM ring buffer for the Diagnostics screen.
constexpr size_t RING_CAPACITY   = 24;
/// Longest single line; longer messages are truncated, never overflowed.
constexpr size_t LINE_MAX_LENGTH = 120;

/**
 * @brief Start the logger. Safe to call before the scheduler is running.
 * @param serialBaud Ignored when the console is native USB CDC, but kept so a
 *        UART0 fallback build does not need a different call site.
 */
void init(uint32_t serialBaud = 115200);

void  setRuntimeLevel(Level level);
Level runtimeLevel();

/// Human-readable one-letter tag for a level ("E", "W", "I", "D", "V").
const char* levelTag(Level level);

/**
 * @brief Emit one line. Prefer the TS_LOG* macros, which add the compile-time
 *        filter and the module tag automatically.
 *
 * Format is: "[  12.345] I/GPS  message"
 * where the number is seconds since boot.
 */
void write(Level level, const char* module, const char* fmt, ...)
    __attribute__((format(printf, 3, 4)));

void writeV(Level level, const char* module, const char* fmt, va_list args);

// --- Ring buffer access (for DiagnosticsScreen) ------------------------------

/// Number of lines currently buffered (0..RING_CAPACITY).
size_t recentCount();

/**
 * @brief Copy buffered line @p index (0 = oldest) into @p out.
 * @return false if @p index is out of range or @p out is null.
 */
bool recentLine(size_t index, char* out, size_t outSize);

/// Discard the buffered history.
void clearRecent();

}  // namespace log
}  // namespace ts

// -----------------------------------------------------------------------------
// Macros
//
// The do/while(0) wrapper keeps `if (x) TS_LOGI(...); else ...` legal.
// When a level is compiled out the arguments are not evaluated at all, so
// expensive expressions inside a TS_LOGV cost nothing in a release build.
// -----------------------------------------------------------------------------

#if TS_LOG_LEVEL >= 1
#define TS_LOGE(module, ...) ::ts::log::write(::ts::log::Level::Error, module, __VA_ARGS__)
#else
#define TS_LOGE(module, ...) do { } while (0)
#endif

#if TS_LOG_LEVEL >= 2
#define TS_LOGW(module, ...) ::ts::log::write(::ts::log::Level::Warn, module, __VA_ARGS__)
#else
#define TS_LOGW(module, ...) do { } while (0)
#endif

#if TS_LOG_LEVEL >= 3
#define TS_LOGI(module, ...) ::ts::log::write(::ts::log::Level::Info, module, __VA_ARGS__)
#else
#define TS_LOGI(module, ...) do { } while (0)
#endif

#if TS_LOG_LEVEL >= 4
#define TS_LOGD(module, ...) ::ts::log::write(::ts::log::Level::Debug, module, __VA_ARGS__)
#else
#define TS_LOGD(module, ...) do { } while (0)
#endif

#if TS_LOG_LEVEL >= 5
#define TS_LOGV(module, ...) ::ts::log::write(::ts::log::Level::Verbose, module, __VA_ARGS__)
#else
#define TS_LOGV(module, ...) do { } while (0)
#endif
