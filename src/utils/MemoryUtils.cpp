#include "utils/MemoryUtils.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstring>

#include "utils/Logger.h"

namespace ts {
namespace mem {
namespace {

constexpr const char* kTag = "MEM";

bool     g_psramPresent = false;
uint32_t g_psramSize    = 0;

// ESP.getSketchSize()/getFreeSketchSpace() are not the cheap accessors their
// names suggest: underneath, the core's sketchSize() calls esp_image_verify()
// on the *entire* running partition on every single call - a full re-hash of
// the firmware image, not a stored field. A compiled binary's own size never
// changes at runtime, so there is nothing to gain from redoing that on every
// 1 Hz monitor tick - only a large flash re-read competing with normal
// execution, which is exactly what was producing a spurious "Image hash
// failed" every second once the firmware crossed a size where that re-read
// took long enough to matter. Read once here, cached from then on.
uint32_t g_flashSize       = 0;
uint32_t g_sketchSize      = 0;
uint32_t g_freeSketchSpace = 0;

}  // namespace

void init() {
    // ESP.getPsramSize() reports a non-zero value only when the OPI PSRAM was
    // found and mapped by the bootloader. A wrong board_build.arduino.memory_type
    // in platformio.ini is the usual reason this reads zero on an N16R8.
    g_psramSize    = static_cast<uint32_t>(ESP.getPsramSize());
    g_psramPresent = (g_psramSize > 0);

    if (g_psramPresent) {
        TS_LOGI(kTag, "PSRAM %lu KB detected",
                static_cast<unsigned long>(g_psramSize / 1024U));
    } else {
        TS_LOGW(kTag, "no PSRAM: running in reduced mode");
    }

    g_flashSize       = static_cast<uint32_t>(ESP.getFlashChipSize());
    g_sketchSize      = static_cast<uint32_t>(ESP.getSketchSize());
    g_freeSketchSpace = static_cast<uint32_t>(ESP.getFreeSketchSpace());
}

bool psramAvailable() {
    return g_psramPresent;
}

uint32_t psramSize() {
    return g_psramSize;
}

MemoryStats snapshot() {
    MemoryStats s;

    s.heapTotal        = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    s.heapFree         = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    s.heapMinFree      = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    s.heapLargestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

    s.psramPresent = g_psramPresent;
    if (g_psramPresent) {
        s.psramTotal        = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        s.psramFree         = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        s.psramMinFree      = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
        s.psramLargestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    }

    s.flashSize       = g_flashSize;
    s.sketchSize      = g_sketchSize;
    s.freeSketchSpace = g_freeSketchSpace;

    return s;
}

uint8_t heapFragmentationPercent(const MemoryStats& stats) {
    if (stats.heapFree == 0) {
        return 0;
    }
    if (stats.heapLargestBlock >= stats.heapFree) {
        return 0;
    }
    const uint32_t pct = 100U - (stats.heapLargestBlock * 100U / stats.heapFree);
    return static_cast<uint8_t>((pct > 100U) ? 100U : pct);
}

void* alloc(size_t size, bool allowFallback) {
    if (size == 0) {
        return nullptr;
    }
    if (g_psramPresent) {
        void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p != nullptr) {
            return p;
        }
        TS_LOGW(kTag, "PSRAM alloc of %u B failed", static_cast<unsigned>(size));
    }
    if (!allowFallback) {
        return nullptr;
    }
    return heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void* allocZeroed(size_t size, bool allowFallback) {
    void* p = alloc(size, allowFallback);
    if (p != nullptr) {
        std::memset(p, 0, size);
    }
    return p;
}

void free(void* ptr) {
    if (ptr != nullptr) {
        heap_caps_free(ptr);
    }
}

void* allocDma(size_t size) {
    if (size == 0) {
        return nullptr;
    }
    // MALLOC_CAP_DMA implies internal memory: the SPI DMA engine cannot read
    // from the external PSRAM address range.
    return heap_caps_malloc(size, MALLOC_CAP_DMA);
}

void formatBytes(char* out, size_t outSize, uint64_t bytes) {
    if (out == nullptr || outSize == 0) {
        return;
    }
    if (bytes >= 1024ULL * 1024ULL) {
        const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
        std::snprintf(out, outSize, "%.1f MB", mb);
    } else if (bytes >= 1024ULL) {
        const double kb = static_cast<double>(bytes) / 1024.0;
        std::snprintf(out, outSize, "%.0f kB", kb);
    } else {
        std::snprintf(out, outSize, "%lu B", static_cast<unsigned long>(bytes));
    }
}

}  // namespace mem
}  // namespace ts
