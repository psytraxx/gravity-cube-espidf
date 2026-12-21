#include <math.h>
#include <stdio.h>

#include "color.h"
#include "dance.h"
#include "fluid.h"
#include "preset.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const sound_reading_t QUIET = {.beat = -1.0f, .quiet = true};

static sound_reading_t playing(float beat, float balance)
{
    return (sound_reading_t){.beat = beat, .balance = balance};
}

/* Mean height of the fluid above the floor `gravity` points at. */
static float height(const fluid_t *f, vec3_t gravity)
{
    float sum = 0.0f;
    for (int i = 0; i < f->n; i++) {
        const vec3_t r = v3_sub(f->p[i].pos, v3(4.0f, 4.0f, 4.0f));
        sum += 4.0f - v3_dot(r, gravity);
    }
    return sum / (float)f->n;
}

/* How far a beat lifts the settled fluid; checks that it settles again. */
static float jump(float beat, vec3_t gravity)
{
    static fluid_t f;
    fluid_init(&f);
    fluid_populate(&f, FLUID_PARTICLES);
    for (int i = 0; i < 300; i++) {
        fluid_step(&f, gravity);
    }
    const float rest = height(&f, gravity);
    dance_t d;
    dance_start(&d, 0);
    float top = rest;
    for (int i = 0; i < 300; i++) {
        const sound_reading_t r = i == 0 ? playing(beat, 0.0f) : QUIET;
        fluid_step(&f, v3_add(gravity, dance_step(&d, &r, gravity, false)));
        top = fmaxf(top, height(&f, gravity));
    }
    TEST_ASSERT_FLOAT_WITHIN(0.3f, rest, height(&f, gravity));
    return top - rest;
}

static void test_beats_throw_the_fluid_up(void)
{
    const vec3_t ways[] = {{0, 0, -1}, {1, 0, 0}, {0, -1, 0}, {0, 0, 1}};
    for (int i = 0; i < 4; i++) {
        const float soft = jump(0.0f, ways[i]), hard = jump(1.0f, ways[i]);
        printf("jump: soft %.2f, hard %.2f voxels\n", soft, hard);
        TEST_ASSERT_TRUE(soft > 0.3f);
        TEST_ASSERT_TRUE(hard > soft + 0.5f);
        TEST_ASSERT_TRUE(hard < 3.8f); /* short of the ceiling */
    }
}

/* At 140 beats a minute the fluid jumps on every one and lands in between. */
static void test_fast_music_bounces(void)
{
    const vec3_t down = {0, 0, -1};
    static fluid_t f;
    fluid_init(&f);
    fluid_populate(&f, FLUID_PARTICLES);
    for (int i = 0; i < 300; i++) {
        fluid_step(&f, down);
    }
    const float rest = height(&f, down);
    dance_t d;
    dance_start(&d, 0);
    for (int beat = 0; beat < 40; beat++) {
        float low = 8.0f, high = 0.0f;
        for (int i = 0; i < 24; i++) { /* 432 ms */
            const sound_reading_t r = playing(i == 0 ? 0.0f : -1.0f, 0.0f);
            fluid_step(&f, v3_add(down, dance_step(&d, &r, down, false)));
            low = fminf(low, height(&f, down));
            high = fmaxf(high, height(&f, down));
        }
        /* Fluid at rest takes two beats to get going. */
        TEST_ASSERT_TRUE(high - low > (beat < 2 ? 0.3f : 1.0f));
        TEST_ASSERT_TRUE(low < rest + 0.3f);
    }
}

static void test_no_push_while_quiet_or_held(void)
{
    dance_t d;
    dance_start(&d, 0);
    const vec3_t down = {0, 0, -1};
    const sound_reading_t beat = playing(1.0f, 0.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v3_len(dance_step(&d, &QUIET, down, false)));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v3_len(dance_step(&d, &beat, down, true)));
    TEST_ASSERT_TRUE(v3_len(dance_step(&d, &beat, down, false)) > 1.0f);
    /* Picked up in the middle of a push. */
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v3_len(dance_step(&d, &QUIET, down, true)));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v3_len(dance_step(&d, &QUIET, down, false)));
    /* Weightless: there is no up. */
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v3_len(dance_step(&d, &beat, v3(0, 0, 0), false)));
}

static float hue_after(float start, float balance, int steps)
{
    dance_t d;
    dance_start(&d, (uint32_t)start);
    const sound_reading_t r = playing(-1.0f, balance);
    for (int i = 0; i < steps; i++) {
        dance_step(&d, &r, v3(0, 0, -1), false);
        TEST_ASSERT_TRUE(d.hue >= 0.0f && d.hue < 360.0f);
    }
    return d.hue;
}

static void test_colour_follows_the_sound(void)
{
    const float red = hue_after(120, -1.0f, 200);
    TEST_ASSERT_TRUE(red < 2.0f || red > 358.0f);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 120.0f, hue_after(300, 0.0f, 200));
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 240.0f, hue_after(0, 1.0f, 200));
    /* Smoothly: no more than a few degrees a step. */
    TEST_ASSERT_FLOAT_WITHIN(7.0f, 120.0f, hue_after(120, 1.0f, 1));

    dance_t d;
    dance_start(&d, 350);
    for (int i = 0; i < 200; i++) {
        dance_step(&d, &QUIET, v3(0, 0, -1), false);
    }
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 12.0f, d.hue); /* wandered on, past 360 */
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
            const float gap = remainderf((float)preset_hue(a) - (float)preset_hue(b), 360.0f);
            TEST_ASSERT_TRUE(fabsf(gap) >= 45.0f);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_beats_throw_the_fluid_up);
    RUN_TEST(test_fast_music_bounces);
    RUN_TEST(test_no_push_while_quiet_or_held);
    RUN_TEST(test_colour_follows_the_sound);
    RUN_TEST(test_presets);
    return UNITY_END();
}
