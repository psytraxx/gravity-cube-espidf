#include "knock.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static imu_sample_t sample(float x, float y, float z)
{
    return (imu_sample_t){.accel = v3(x, y, z)};
}

static void test_a_knock_points_at_the_face_hit(void)
{
    knock_t k;
    knock_init(&k);
    vec3_t jolt;
    /* The jolt runs over two frames, then rings the other way. */
    const imu_sample_t first[3] = {sample(0, 0, -1), sample(0, 0, -1.05f), sample(1.5f, 0.1f, -1)};
    const imu_sample_t second[3] = {sample(2.0f, 0, -1), sample(0.4f, 0, -1), sample(-1.5f, 0, -1)};
    TEST_ASSERT_FALSE(knock_update(&k, first, 3, 0.5f, &jolt));
    TEST_ASSERT_TRUE(knock_update(&k, second, 3, 0.5f, &jolt));
    TEST_ASSERT_GREATER_THAN_FLOAT(3.0f, jolt.x);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 0.0f, jolt.y);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 0.0f, jolt.z);
}

static void test_ringing_is_one_knock(void)
{
    knock_t k;
    knock_init(&k);
    vec3_t jolt;
    int knocks = 0;
    /* At rest for three samples, then ringing. */
    for (int i = 0; i < KNOCK_QUIET; i++) {
        const imu_sample_t s = sample(i < 3 ? 0.0f : i % 2 ? 2.0f : -2.0f, 0, -1);
        knocks += knock_update(&k, &s, 1, 0.5f, &jolt);
    }
    TEST_ASSERT_EQUAL(1, knocks);
}

static void test_rest_is_no_knock(void)
{
    knock_t k;
    knock_init(&k);
    vec3_t jolt;
    for (int i = 0; i < 100; i++) {
        const imu_sample_t s = sample(0.1f, -0.2f, -1.1f);
        TEST_ASSERT_FALSE(knock_update(&k, &s, 1, 0.5f, &jolt));
    }
}

/* Swung by hand: 1 g to and fro, twice a second. */
static void test_hand_movement_is_no_knock(void)
{
    knock_t k;
    knock_init(&k);
    vec3_t jolt;
    for (int i = 0; i < 400; i++) {
        const imu_sample_t s = sample(sinf(6.2832f * 2.0f * (float)i / 200.0f), 0, -1);
        TEST_ASSERT_FALSE(knock_update(&k, &s, 1, 0.5f, &jolt));
    }
}

/* Feeds `n` still samples, then a knock; true if it ends a pair. */
static bool knock_after(knock_t *k, int n)
{
    vec3_t jolt;
    for (int i = 0; i < n; i++) {
        const imu_sample_t s = sample(0, 0, -1);
        TEST_ASSERT_FALSE(knock_update(k, &s, 1, 0.5f, &jolt));
    }
    const imu_sample_t hit[KNOCK_SAMPLES] = {sample(2, 0, -1), sample(1, 0, -1), sample(0, 0, -1)};
    TEST_ASSERT_TRUE(knock_update(k, hit, KNOCK_SAMPLES, 0.5f, &jolt));
    return k->pair;
}

static void test_two_quick_knocks_are_a_pair(void)
{
    knock_t k;
    knock_init(&k);
    TEST_ASSERT_FALSE(knock_after(&k, 5));
    TEST_ASSERT_TRUE(knock_after(&k, KNOCK_QUIET + 4));
    /* The third belongs to no pair, but starts a new one. */
    TEST_ASSERT_FALSE(knock_after(&k, KNOCK_QUIET + 4));
}

static void test_slow_knocks_are_no_pair(void)
{
    knock_t k;
    knock_init(&k);
    TEST_ASSERT_FALSE(knock_after(&k, 5));
    TEST_ASSERT_FALSE(knock_after(&k, KNOCK_PAIR + 1));
    TEST_ASSERT_TRUE(knock_after(&k, KNOCK_PAIR - KNOCK_SAMPLES));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_knock_points_at_the_face_hit);
    RUN_TEST(test_ringing_is_one_knock);
    RUN_TEST(test_rest_is_no_knock);
    RUN_TEST(test_hand_movement_is_no_knock);
    RUN_TEST(test_two_quick_knocks_are_a_pair);
    RUN_TEST(test_slow_knocks_are_no_pair);
    return UNITY_END();
}
