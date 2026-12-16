#include <math.h>
#include <string.h>

#include "mic_level.h"
#include "unity.h"

#define FRAMES 1600

static int32_t s_slots[FRAMES * 2];
static mic_level_t s_level;

void setUp(void)
{
    memset(s_slots, 0, sizeof s_slots);
    mic_level_init(&s_level);
}
void tearDown(void) {}

/* A sine of the given 24-bit amplitude and offset in one slot (0 left). */
static void fill_sine(int slot, double amplitude, double offset)
{
    for (int i = 0; i < FRAMES; i++) {
        const double v = offset + amplitude * sin(2.0 * 3.14159265358979 * i / 16.0);
        s_slots[2 * i + slot] = (int32_t)lround(v) * 256;
    }
}

static void fill(int32_t value)
{
    for (int i = 0; i < FRAMES * 2; i++) {
        s_slots[i] = value;
    }
}

static mic_verdict_t verdict(void)
{
    mic_level_add(&s_level, s_slots, FRAMES);
    return mic_level_verdict(&s_level);
}

static void test_level_ignores_the_offset(void)
{
    /* A tenth of full scale is -20 dB, its RMS 3 dB less. */
    fill_sine(0, 838860.8, -50000);
    TEST_ASSERT_EQUAL(MIC_OK, verdict());
    TEST_ASSERT_FLOAT_WITHIN(0.05f, -23.01f, mic_slot_db(&s_level.left));
    TEST_ASSERT_EQUAL_FLOAT(MIC_SILENCE_DB, mic_slot_db(&s_level.right));
}

static void test_level_over_several_adds(void)
{
    fill_sine(0, 838860.8, 0);
    for (int i = 0; i < 10; i++) {
        mic_level_add(&s_level, s_slots, FRAMES);
    }
    TEST_ASSERT_EQUAL_INT32(FRAMES * 10, s_level.left.count);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, -23.01f, mic_slot_db(&s_level.left));
}

static void test_full_scale_does_not_overflow(void)
{
    /* Two seconds of a full-scale square wave: 0 dB. */
    for (int i = 0; i < FRAMES; i++) {
        s_slots[2 * i] = i % 2 ? INT32_MAX : INT32_MIN;
    }
    for (int i = 0; i < 20; i++) {
        mic_level_add(&s_level, s_slots, FRAMES);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mic_slot_db(&s_level.left));
}

static void test_right_slot_only(void)
{
    fill_sine(1, 1000, 0);
    TEST_ASSERT_EQUAL(MIC_RIGHT, verdict());
}

static void test_stuck_line(void)
{
    TEST_ASSERT_EQUAL(MIC_LOW, verdict());

    mic_level_init(&s_level);
    fill(-1);
    TEST_ASSERT_EQUAL(MIC_HIGH, verdict());

    mic_level_init(&s_level);
    fill(0x123456 * 256);
    TEST_ASSERT_EQUAL(MIC_CONSTANT, verdict());
    TEST_ASSERT_EQUAL_FLOAT(MIC_SILENCE_DB, mic_slot_db(&s_level.left));
}

static void test_no_samples(void)
{
    TEST_ASSERT_EQUAL(MIC_LOW, mic_level_verdict(&s_level));
    TEST_ASSERT_EQUAL_FLOAT(MIC_SILENCE_DB, mic_slot_db(&s_level.left));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_level_ignores_the_offset);
    RUN_TEST(test_level_over_several_adds);
    RUN_TEST(test_full_scale_does_not_overflow);
    RUN_TEST(test_right_slot_only);
    RUN_TEST(test_stuck_line);
    RUN_TEST(test_no_samples);
    return UNITY_END();
}
