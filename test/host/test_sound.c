#include <math.h>
#include <stdlib.h>

#include "sound.h"
#include "unity.h"

static sound_t s;
static long s_sample; /* since the start of the test */

void setUp(void)
{
    sound_init(&s);
    s_sample = 0;
    srand(1);
}
void tearDown(void) {}

/* What plays, as amplitudes (1 is full scale). */
typedef struct {
    float kick, bassline, treble, noise;
    float bpm;
    float rolling; /* bass notes on the three sixteenths between kicks */
} music_t;

static float tone(float hz, float t)
{
    return sinf(6.2831853f * fmodf(hz * t, 1.0f));
}

/* The bassline of psychedelic trance, `since` seconds after a kick. */
static float rolling_bass(float since, float bpm)
{
    const float sixteenth = 15.0f / bpm;
    const float t = fmodf(since, sixteenth);
    if (bpm <= 0.0f || since < sixteenth || t > 0.08f) {
        return 0.0f;
    }
    const float note = tone(50, t) + 0.4f * tone(100, t) + 0.2f * tone(150, t);
    return note * fminf(1.0f, fminf(t, 0.08f - t) / 0.004f);
}

typedef struct {
    int beats, on_time, quiet_hops, hops; /* on time: within 90 ms of a kick */
    float strongest, bass_low, bass_high;
} heard_t;

/* Play for some seconds. */
static heard_t play(music_t m, float seconds)
{
    heard_t h = {.strongest = -1.0f, .bass_low = 1.0f};
    const int hops = (int)(seconds * SOUND_RATE_HZ / SOUND_HOP);
    for (int hop = 0; hop < hops; hop++) {
        int32_t slots[2 * SOUND_HOP] = {0};
        for (int i = 0; i < SOUND_HOP; i++, s_sample++) {
            const float t = (float)(s_sample % (SOUND_RATE_HZ * 60)) / SOUND_RATE_HZ;
            const float since = m.bpm > 0.0f ? fmodf(t, 60.0f / m.bpm) : 1.0f;
            const float white = 2.0f * (float)rand() / (float)RAND_MAX - 1.0f;
            /* The microphone's own noise and offset are always there. */
            const float x = 0.01f + 2e-5f * white +
                            m.kick * expf(-since / 0.08f) * tone(60, since) +
                            m.bassline * tone(90, t) + m.treble * tone(5000, t) + m.noise * white +
                            m.rolling * rolling_bass(since, m.bpm);
            slots[2 * i] = (int32_t)(x * 8388607.0f) * 256;
        }
        const sound_reading_t r = sound_add(&s, slots);
        h.beats += r.beat >= 0.0f;
        const float now = (float)(s_sample % (SOUND_RATE_HZ * 60)) / SOUND_RATE_HZ;
        h.on_time += r.beat >= 0.0f && m.bpm > 0.0f && fmodf(now, 60.0f / m.bpm) < 0.09f;
        h.strongest = fmaxf(h.strongest, r.beat);
        h.quiet_hops += r.quiet;
        h.hops++;
        h.bass_low = fminf(h.bass_low, r.bass);
        h.bass_high = fmaxf(h.bass_high, r.bass);
    }
    return h;
}

/* Two beats a second, from very soft to loud: every one is found once. */
static void test_finds_every_beat_at_any_volume(void)
{
    const float volumes[] = {0.003f, 0.03f, 0.3f};
    for (int i = 0; i < 3; i++) {
        setUp();
        const float v = volumes[i];
        const music_t m = {.kick = v, .bassline = 0.15f * v, .treble = 0.1f * v, .bpm = 120};
        play(m, 4);
        const heard_t h = play(m, 20);
        TEST_ASSERT_INT_WITHIN(2, 40, h.beats);
        TEST_ASSERT_TRUE(h.strongest > 0.2f);
        TEST_ASSERT_EQUAL_INT(0, h.quiet_hops);
    }
}

static void test_other_tempos(void)
{
    const float tempos[] = {75, 100, 174};
    for (int i = 0; i < 3; i++) {
        setUp();
        const music_t m = {.kick = 0.05f, .bassline = 0.005f, .bpm = tempos[i]};
        play(m, 4);
        TEST_ASSERT_INT_WITHIN(3, (int)(tempos[i] / 3), play(m, 20).beats);
    }
}

/* A held bass note under the kicks does not hide them. */
static void test_loud_bassline(void)
{
    const float basslines[] = {0.3f, 0.5f, 0.7f};
    for (int i = 0; i < 3; i++) {
        setUp();
        const music_t m = {
            .kick = 0.05f, .bassline = 0.05f * basslines[i], .noise = 0.002f, .bpm = 120};
        play(m, 6);
        const heard_t h = play(m, 30);
        TEST_ASSERT_INT_WITHIN(2, 60, h.beats);
        TEST_ASSERT_EQUAL_INT(0, h.quiet_hops);
    }
}

/* Psychedelic trance: the bass notes between the kicks are not beats. With
 * bass as loud as the kick (from 0.6: its overtones add up) one of them may
 * be taken for it, but the tempo stays right. */
static void test_fast_trance(void)
{
    const float tempos[] = {138, 140, 145, 150};
    for (int i = 0; i < 4; i++) {
        for (float bass = 0.3f; bass < 0.75f; bass += 0.1f) {
            setUp();
            const music_t m = {.kick = 0.05f, .rolling = 0.05f * bass, .treble = 0.003f,
                               .noise = 0.001f, .bpm = tempos[i]};
            play(m, 8);
            const heard_t h = play(m, 30);
            TEST_ASSERT_INT_WITHIN(2, (int)(tempos[i] / 2), h.beats);
            if (bass < 0.55f) {
                TEST_ASSERT_EQUAL_INT(h.beats, h.on_time);
            }
        }
    }
}

/* Silence, a fan and a steady hum hold no beats, and count as quiet. */
static void test_steady_sounds_are_quiet(void)
{
    const music_t steady[] = {{0}, {.noise = 0.02f}, {.bassline = 0.02f}};
    for (int i = 0; i < 3; i++) {
        setUp();
        const heard_t h = play(steady[i], 60);
        TEST_ASSERT_EQUAL_INT(0, h.beats);
        TEST_ASSERT_EQUAL_INT(h.hops, h.quiet_hops);
    }
}

static void test_quiet_again_after_the_music(void)
{
    const music_t m = {.kick = 0.05f, .bpm = 120};
    TEST_ASSERT_TRUE(play(m, 10).beats > 10);
    play((music_t){0}, 10);
    const heard_t h = play((music_t){0}, 5);
    TEST_ASSERT_EQUAL_INT(0, h.beats);
    TEST_ASSERT_EQUAL_INT(h.hops, h.quiet_hops);
}

/* Hands on the cube are far louder than the music. Two seconds later the
 * bass level and the beats are back. */
static void test_recovers_from_handling(void)
{
    const music_t m = {.kick = 0.01f, .rolling = 0.004f, .bpm = 140};
    play(m, 10);
    for (int i = 0; i < 3; i++) {
        play((music_t){.kick = 0.5f, .bpm = 60}, 0.3f);
        play(m, 0.4f);
    }
    play(m, 2);
    const heard_t h = play(m, 6);
    TEST_ASSERT_TRUE(h.bass_high > 0.8f);
    TEST_ASSERT_INT_WITHIN(3, 14, h.beats);
}

/* The bass level swings with every kick, at any volume. */
static void test_bass_level_follows_the_kick(void)
{
    const float volumes[] = {0.003f, 0.3f};
    for (int i = 0; i < 2; i++) {
        setUp();
        const music_t m = {.kick = volumes[i], .rolling = 0.4f * volumes[i], .bpm = 140};
        play(m, 8);
        const heard_t h = play(m, 10);
        TEST_ASSERT_TRUE(h.bass_high > 0.9f);
        TEST_ASSERT_TRUE(h.bass_low < 0.2f);
    }
    setUp();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, play((music_t){.noise = 0.02f}, 10).bass_high);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_finds_every_beat_at_any_volume);
    RUN_TEST(test_other_tempos);
    RUN_TEST(test_loud_bassline);
    RUN_TEST(test_fast_trance);
    RUN_TEST(test_steady_sounds_are_quiet);
    RUN_TEST(test_quiet_again_after_the_music);
    RUN_TEST(test_recovers_from_handling);
    RUN_TEST(test_bass_level_follows_the_kick);
    return UNITY_END();
}
