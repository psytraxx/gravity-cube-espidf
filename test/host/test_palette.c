#include <math.h>

#include "config.h"
#include "palette.h"
#include "preset.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const sound_reading_t QUIET = {.beat = -1.0f, .quiet = true};

static float hue_gap(float a, float b)
{
    return fabsf(remainderf(a - b, 360.0f));
}

static float widest(const palette_t *p)
{
    float most = 0.0f;
    for (uint8_t i = 0; i < CUBE_SIZE; i++) {
        for (uint8_t j = 0; j < CUBE_SIZE; j++) {
            for (uint8_t k = 0; k < CUBE_SIZE; k++) {
                most = fmaxf(most, fabsf(palette_offset(p, (cell_t){i, j, k})));
            }
        }
    }
    return most;
}

/* Two seconds without a beat barely move the middle hue; a beat moves it
 * far within 100 ms. */
static void test_a_beat_swings_the_colours(void)
{
    palette_t p;
    palette_start(&p, 350);
    for (int i = 0; i < 110; i++) {
        palette_step(&p, &QUIET);
    }
    TEST_ASSERT_TRUE(hue_gap(p.hue, 350.0f) < 10.0f);
    const float before = p.hue;
    const sound_reading_t beat = {.beat = 0.0f, .bass = 1.0f};
    palette_step(&p, &beat);
    for (int i = 0; i < 5; i++) {
        palette_step(&p, &QUIET);
    }
    TEST_ASSERT_TRUE(hue_gap(p.hue, before) > 100.0f);
    TEST_ASSERT_EQUAL_INT(1, p.beats);
}

/* Bass spreads the colours, and they come back together after it. */
static void test_bass_spreads_the_colours(void)
{
    palette_t p;
    palette_start(&p, 0);
    palette_step(&p, &QUIET);
    const float quiet = widest(&p);
    const sound_reading_t bass = {.beat = -1.0f, .bass = 1.0f};
    palette_step(&p, &bass);
    TEST_ASSERT_TRUE(widest(&p) > 2.0f * quiet);
    TEST_ASSERT_TRUE(widest(&p) <= 180.0f);
    for (int i = 0; i < 60; i++) {
        palette_step(&p, &QUIET);
    }
    TEST_ASSERT_TRUE(widest(&p) < 1.3f * quiet);
}

/* An hour of music, without a jump between steps beyond what a beat makes,
 * nor a hue out of range. */
static void test_flows_smoothly_for_an_hour(void)
{
    palette_t p;
    palette_start(&p, 120);
    const cell_t c = {7, 2, 5};
    float last = palette_offset(&p, c);
    for (int i = 0; i < 200000; i++) {
        const sound_reading_t r = {.beat = i % 24 ? -1.0f : 0.5f, .bass = 0.5f};
        palette_step(&p, &r);
        const float now = palette_offset(&p, c);
        TEST_ASSERT_TRUE(i == 0 || fabsf(now - last) < 40.0f);
        TEST_ASSERT_TRUE(p.hue >= 0.0f && p.hue < 360.0f);
        last = now;
    }
}

static void test_presets(void)
{
    int p = 0;
    for (int i = 0; i < PRESET_COUNT; i++) {
        TEST_ASSERT_EQUAL_INT(i, p);
        TEST_ASSERT_EQUAL_INT(p, preset_find(preset_hue(p)));
        p = preset_next(p, true);
    }
    TEST_ASSERT_EQUAL_INT(0, p);
    TEST_ASSERT_EQUAL_INT(PRESET_SOUND, preset_find(PRESET_SOUND_HUE));
    TEST_ASSERT_EQUAL_INT(0, preset_next(PRESET_SOUND - 1, false)); /* no microphone */
    TEST_ASSERT_EQUAL_INT(PRESET_OTHER, preset_find(77));
    TEST_ASSERT_EQUAL_INT(0, preset_next(PRESET_OTHER, true));
    /* Neighbours are easy to tell apart, whatever the order. */
    for (int a = 0; a < PRESET_SOUND; a++) {
        for (int b = 0; b < a; b++) {
            TEST_ASSERT_TRUE(hue_gap((float)preset_hue(a), (float)preset_hue(b)) >= 45.0f);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_beat_swings_the_colours);
    RUN_TEST(test_bass_spreads_the_colours);
    RUN_TEST(test_flows_smoothly_for_an_hour);
    RUN_TEST(test_presets);
    return UNITY_END();
}
