#include "storage/CRC.h"

namespace ts {
namespace crc {
namespace {

/// Nibble-wise table for the reflected polynomial 0xEDB88320.
const uint32_t kNibbleTable[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
};

}  // namespace

uint32_t crc32Update(uint32_t crc, const void* data, size_t length) {
    if (data == nullptr || length == 0) {
        return crc;
    }

    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < length; ++i) {
        crc ^= p[i];
        // Low nibble first: the algorithm is reflected.
        crc = (crc >> 4) ^ kNibbleTable[crc & 0x0Fu];
        crc = (crc >> 4) ^ kNibbleTable[crc & 0x0Fu];
    }
    return crc;
}

uint32_t crc32(const void* data, size_t length) {
    return crc32Finalize(crc32Update(CRC32_INIT, data, length));
}

}  // namespace crc
}  // namespace ts
