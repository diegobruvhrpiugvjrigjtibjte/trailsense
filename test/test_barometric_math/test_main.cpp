/**
 * @file test_main.cpp
 * @brief Unit tests for the barometric altimetry maths.
 *
 * Reference values come from the International Standard Atmosphere table,
 * which is what the pressure/altitude experiment is teaching.
 */

#include <unity.h>

#include <cmath>

#include "sensors/Barometry.h"

using namespace ts;

void setUp(void) {}
void tearDown(void) {}

static void test_sea_level_reference_gives_zero_altitude(void) {
    float h = -1.0f;
    TEST_ASSERT_TRUE(baro::altitudeFromPressure(baro::ISA_SEA_LEVEL_PA,
                                                baro::ISA_SEA_LEVEL_PA, h));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, h);
}

static void test_pressure_at_zero_altitude_is_reference(void) {
    float p = 0.0f;
    TEST_ASSERT_TRUE(baro::pressureAtAltitude(baro::ISA_SEA_LEVEL_PA, 0.0f, p));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, baro::ISA_SEA_LEVEL_PA, p);
}

/// ISA gives 89 875 Pa at 1000 m and 79 495 Pa at 2000 m. The 44330/5.255
/// approximation should land within a few pascals of those.
static void test_matches_isa_table(void) {
    float p = 0.0f;

    TEST_ASSERT_TRUE(baro::pressureAtAltitude(baro::ISA_SEA_LEVEL_PA, 1000.0f, p));
    TEST_ASSERT_FLOAT_WITHIN(30.0f, 89875.0f, p);

    TEST_ASSERT_TRUE(baro::pressureAtAltitude(baro::ISA_SEA_LEVEL_PA, 2000.0f, p));
    TEST_ASSERT_FLOAT_WITHIN(40.0f, 79495.0f, p);

    float h = 0.0f;
    TEST_ASSERT_TRUE(baro::altitudeFromPressure(89875.0f, baro::ISA_SEA_LEVEL_PA, h));
    TEST_ASSERT_FLOAT_WITHIN(1.5f, 1000.0f, h);
}

/// Pressure must fall as altitude rises - a sign error here would invert the
/// whole experiment graph.
static void test_pressure_decreases_with_altitude(void) {
    float previous = 1e9f;
    for (float h = 0.0f; h <= 4000.0f; h += 250.0f) {
        float p = 0.0f;
        TEST_ASSERT_TRUE(baro::pressureAtAltitude(baro::ISA_SEA_LEVEL_PA, h, p));
        TEST_ASSERT_TRUE(p < previous);
        previous = p;
    }
}

/// Calibrate against a known altitude, then read that altitude back.
/// This is exactly the mode-A workflow of the pressure experiment.
static void test_calibration_round_trip(void) {
    const float trueAltitude = 1450.0f;

    // What the sensor would read at that altitude under a 1008 hPa air mass.
    const float qnh = 100800.0f;
    float measured = 0.0f;
    TEST_ASSERT_TRUE(baro::pressureAtAltitude(qnh, trueAltitude, measured));

    // Recover the sea-level reference from pressure + GPS altitude...
    float recoveredQnh = 0.0f;
    TEST_ASSERT_TRUE(baro::seaLevelPressureFromAltitude(measured, trueAltitude,
                                                        recoveredQnh));
    TEST_ASSERT_FLOAT_WITHIN(1.0f, qnh, recoveredQnh);

    // ...and then the altitude from pressure + reference.
    float recoveredAltitude = 0.0f;
    TEST_ASSERT_TRUE(baro::altitudeFromPressure(measured, recoveredQnh,
                                                recoveredAltitude));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, trueAltitude, recoveredAltitude);
}

/// A pressure above the reference means the device is below sea level.
static void test_below_sea_level_is_negative(void) {
    float h = 0.0f;
    TEST_ASSERT_TRUE(baro::altitudeFromPressure(103000.0f,
                                                baro::ISA_SEA_LEVEL_PA, h));
    TEST_ASSERT_TRUE(h < 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(30.0f, -140.0f, h);
}

static void test_rejects_invalid_inputs(void) {
    float out = 12345.0f;

    TEST_ASSERT_FALSE(baro::altitudeFromPressure(0.0f, 101325.0f, out));
    TEST_ASSERT_FALSE(baro::altitudeFromPressure(-5.0f, 101325.0f, out));
    TEST_ASSERT_FALSE(baro::altitudeFromPressure(90000.0f, 0.0f, out));
    TEST_ASSERT_FALSE(baro::altitudeFromPressure(NAN, 101325.0f, out));
    TEST_ASSERT_FALSE(baro::altitudeFromPressure(90000.0f, INFINITY, out));

    TEST_ASSERT_FALSE(baro::seaLevelPressureFromAltitude(0.0f, 100.0f, out));
    TEST_ASSERT_FALSE(baro::seaLevelPressureFromAltitude(90000.0f, 60000.0f, out));
    TEST_ASSERT_FALSE(baro::seaLevelPressureFromAltitude(90000.0f, -900.0f, out));
    TEST_ASSERT_FALSE(baro::seaLevelPressureFromAltitude(90000.0f, NAN, out));

    TEST_ASSERT_FALSE(baro::pressureAtAltitude(0.0f, 100.0f, out));
    TEST_ASSERT_FALSE(baro::pressureAtAltitude(101325.0f, 99000.0f, out));

    // Every rejected call must leave the output untouched.
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 12345.0f, out);
}

static void test_plausibility_gate(void) {
    TEST_ASSERT_TRUE(baro::isPlausiblePressure(101325.0f));
    TEST_ASSERT_TRUE(baro::isPlausiblePressure(75000.0f));
    TEST_ASSERT_FALSE(baro::isPlausiblePressure(0.0f));
    TEST_ASSERT_FALSE(baro::isPlausiblePressure(-1.0f));
    TEST_ASSERT_FALSE(baro::isPlausiblePressure(200000.0f));
    TEST_ASSERT_FALSE(baro::isPlausiblePressure(NAN));
    TEST_ASSERT_FALSE(baro::isPlausiblePressure(INFINITY));
}

static void test_unit_conversions(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1013.25f, baro::paToHpa(101325.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 101325.0f, baro::hPaToPa(1013.25f));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_sea_level_reference_gives_zero_altitude);
    RUN_TEST(test_pressure_at_zero_altitude_is_reference);
    RUN_TEST(test_matches_isa_table);
    RUN_TEST(test_pressure_decreases_with_altitude);
    RUN_TEST(test_calibration_round_trip);
    RUN_TEST(test_below_sea_level_is_negative);
    RUN_TEST(test_rejects_invalid_inputs);
    RUN_TEST(test_plausibility_gate);
    RUN_TEST(test_unit_conversions);
    return UNITY_END();
}
