/**
 * @file test_main.cpp
 * @brief Unit tests for the CRC-32 implementation.
 *
 * The point of these tests is not "does the code run" but "does it produce the
 * same numbers as every other CRC-32/ISO-HDLC implementation on Earth", so a
 * .tsk file can be verified with a desktop tool.
 */

#include <unity.h>

#include <cstring>

#include "storage/CRC.h"

using namespace ts;

void setUp(void) {}
void tearDown(void) {}

/// The canonical check value for CRC-32/ISO-HDLC.
static void test_known_check_vector(void) {
    const char* msg = "123456789";
    TEST_ASSERT_EQUAL_UINT32(0xCBF43926u, crc::crc32(msg, std::strlen(msg)));
}

static void test_empty_input_is_zero(void) {
    TEST_ASSERT_EQUAL_UINT32(0u, crc::crc32(nullptr, 0));
    TEST_ASSERT_EQUAL_UINT32(0u, crc::crc32("", 0));
}

static void test_second_known_vector(void) {
    // CRC-32 of the single character 'a'.
    const char a = 'a';
    TEST_ASSERT_EQUAL_UINT32(0xE8B7BE43u, crc::crc32(&a, 1));

    const char* abc = "abc";
    TEST_ASSERT_EQUAL_UINT32(0x352441C2u, crc::crc32(abc, 3));
}

/// Streaming in arbitrary chunks must equal the one-shot result: this is what
/// lets TrackStorage CRC a file as it flushes, without buffering it all.
static void test_streaming_matches_one_shot(void) {
    const char* msg = "The quick brown fox jumps over the lazy dog";
    const size_t len = std::strlen(msg);
    const uint32_t oneShot = crc::crc32(msg, len);

    for (size_t chunk = 1; chunk <= len; ++chunk) {
        uint32_t running = crc::CRC32_INIT;
        for (size_t off = 0; off < len; off += chunk) {
            const size_t n = (off + chunk > len) ? (len - off) : chunk;
            running = crc::crc32Update(running, msg + off, n);
        }
        TEST_ASSERT_EQUAL_UINT32(oneShot, crc::crc32Finalize(running));
    }
}

static void test_empty_chunks_are_neutral(void) {
    const char* msg = "payload";
    uint32_t running = crc::CRC32_INIT;
    running = crc::crc32Update(running, nullptr, 0);
    running = crc::crc32Update(running, msg, std::strlen(msg));
    running = crc::crc32Update(running, msg, 0);
    TEST_ASSERT_EQUAL_UINT32(crc::crc32(msg, std::strlen(msg)),
                             crc::crc32Finalize(running));
}

/// A single flipped bit anywhere must change the CRC. This is the property the
/// firmware relies on to notice a half-written track file.
static void test_single_bit_flip_detected(void) {
    uint8_t buffer[64];
    for (size_t i = 0; i < sizeof(buffer); ++i) {
        buffer[i] = static_cast<uint8_t>(i * 7 + 3);
    }
    const uint32_t base = crc::crc32(buffer, sizeof(buffer));

    for (size_t byte = 0; byte < sizeof(buffer); ++byte) {
        for (int bit = 0; bit < 8; ++bit) {
            buffer[byte] ^= static_cast<uint8_t>(1u << bit);
            TEST_ASSERT_TRUE(base != crc::crc32(buffer, sizeof(buffer)));
            buffer[byte] ^= static_cast<uint8_t>(1u << bit);
        }
    }
    TEST_ASSERT_EQUAL_UINT32(base, crc::crc32(buffer, sizeof(buffer)));
}

/// Truncation must be detectable, otherwise a power loss mid-write would look
/// like a valid shorter file.
static void test_truncation_changes_crc(void) {
    const char* msg = "0123456789ABCDEF";
    const uint32_t full = crc::crc32(msg, 16);
    for (size_t n = 0; n < 16; ++n) {
        TEST_ASSERT_TRUE(full != crc::crc32(msg, n));
    }
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_known_check_vector);
    RUN_TEST(test_empty_input_is_zero);
    RUN_TEST(test_second_known_vector);
    RUN_TEST(test_streaming_matches_one_shot);
    RUN_TEST(test_empty_chunks_are_neutral);
    RUN_TEST(test_single_bit_flip_detected);
    RUN_TEST(test_truncation_changes_crc);
    return UNITY_END();
}
