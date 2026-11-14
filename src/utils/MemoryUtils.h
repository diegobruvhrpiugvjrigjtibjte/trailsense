/**
 * @file MemoryUtils.h
 * @brief Memory accounting and PSRAM-aware allocation helpers.
 *
 * The ESP32-S3 N16R8 has two very different pools:
 *
 *   ~320 KB usable internal SRAM - fast, DMA-capable, and the only memory a
 *      task stack or an ISR may touch. Scarce: this is what runs out first.
 *   8 MB external PSRAM - plentiful but slower (it goes through the cache) and
 *      not usable from an ISR. Right for big, cold buffers.
 *
 * The rule this firmware follows: task stacks, queues and driver buffers live
 * in internal RAM; framebuffers, track point caches and export buffers live in
 * PSRAM. If PSRAM turns out to be absent, allocations fall back to internal RAM
 * with reduced sizes and the UI says so - the device degrades, it does not die.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace mem {

/// One snapshot of the memory situation, as shown on the Diagnostics screen.
struct MemoryStats {
    uint32_t heapTotal        = 0;  ///< Total internal heap, bytes.
    uint32_t heapFree         = 0;  ///< Free internal heap now.
    uint32_t heapMinFree      = 0;  ///< Lowest internal free ever seen.
    uint32_t heapLargestBlock = 0;  ///< Largest single internal allocation left.

    uint32_t psramTotal   = 0;
    uint32_t psramFree    = 0;
    uint32_t psramMinFree = 0;
    uint32_t psramLargestBlock = 0;

    uint32_t flashSize        = 0;  ///< Physical flash chip size.
    uint32_t sketchSize       = 0;  ///< Bytes used by the running firmware.
    uint32_t freeSketchSpace  = 0;  ///< Space left in the OTA slot.

    bool psramPresent = false;
};

/// Probe PSRAM once at boot. Must be called before psramAvailable().
void init();

/// True if PSRAM was detected and successfully initialised.
bool psramAvailable();

/// Total PSRAM in bytes, or 0 when absent.
uint32_t psramSize();

/**
 * @brief Take a fresh snapshot. Cheap enough to call at 1 Hz.
 *
 * The heap/PSRAM fields are read live - genuinely cheap. flashSize/
 * sketchSize/freeSketchSpace are not: the Arduino core computes them by
 * re-verifying the whole running image against its stored hash, so those
 * three are read once in init() and just copied here, not recomputed.
 */
MemoryStats snapshot();

/**
 * @brief Fragmentation of the internal heap, 0..100 percent.
 *
 * Defined as 100 * (1 - largestBlock / freeTotal). A high value means the heap
 * has plenty of bytes left but no contiguous run big enough to be useful,
 * which is the failure mode that actually bites long-running firmware.
 */
uint8_t heapFragmentationPercent(const MemoryStats& stats);

/**
 * @brief Allocate from PSRAM, falling back to internal RAM.
 *
 * @param size            Bytes requested.
 * @param allowFallback   If false, returns nullptr when PSRAM is unavailable
 *                        instead of consuming precious internal RAM.
 * @return nullptr on failure. Free with mem::free().
 */
void* alloc(size_t size, bool allowFallback = true);

/// Allocate and zero. Same semantics as alloc().
void* allocZeroed(size_t size, bool allowFallback = true);

/// Release a block returned by alloc()/allocZeroed(). Null is a no-op.
void free(void* ptr);

/**
 * @brief Allocate DMA-capable internal memory (for SPI transfers).
 * Never satisfied from PSRAM, because the SPI DMA engine cannot reach it.
 */
void* allocDma(size_t size);

/// "1.2 MB", "345 kB", "912 B" - writes at most @p outSize bytes.
void formatBytes(char* out, size_t outSize, uint64_t bytes);

}  // namespace mem
}  // namespace ts
