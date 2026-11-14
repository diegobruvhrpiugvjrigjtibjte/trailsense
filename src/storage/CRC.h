/**
 * @file CRC.h
 * @brief CRC-32 used to detect truncated or corrupted stored data.
 *
 * Pure C++: covered by test/test_crc.
 *
 * Standard CRC-32/ISO-HDLC (the "zip" CRC): reflected polynomial 0xEDB88320,
 * initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF. Chosen because the values
 * can be verified against any desktop tool when debugging an exported file.
 *
 * The implementation uses a 16-entry nibble table rather than the usual
 * 256-entry byte table: 64 bytes of flash instead of 1 KB, at roughly half the
 * throughput. Track files are flushed in ~500 byte chunks a few times a minute,
 * so throughput is irrelevant here and the flash saving is not.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace crc {

/// Value a streaming CRC must start from.
constexpr uint32_t CRC32_INIT = 0xFFFFFFFFu;

/**
 * @brief Fold @p length bytes into a running CRC.
 * @param crc  Running value; pass CRC32_INIT for the first call.
 * @return The updated running value (still inverted - not the final CRC).
 *
 * A null @p data or zero @p length leaves the running value unchanged, so
 * streaming code does not need to special-case empty chunks.
 */
uint32_t crc32Update(uint32_t crc, const void* data, size_t length);

/// Convert a running value into the final CRC (applies the output XOR).
constexpr uint32_t crc32Finalize(uint32_t crc) { return crc ^ 0xFFFFFFFFu; }

/**
 * @brief One-shot CRC-32 of a buffer.
 *
 * crc32(nullptr, 0) and crc32(p, 0) both return 0, matching the CRC of an
 * empty message.
 */
uint32_t crc32(const void* data, size_t length);

}  // namespace crc
}  // namespace ts
