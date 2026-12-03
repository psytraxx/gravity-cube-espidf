#include <math.h>
#include <stdlib.h>

#include "proximity.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const uint8_t A[6] = {1, 2, 3, 4, 5, 6};
static const uint8_t B[6] = {6, 5, 4, 3, 2, 1};

#define BEACON_US 100000 /* ten a second */

/* Repeatable noise: roughly normal, standard deviation `sd`. */
static float noise(float sd)
{
    float sum = 0.0f;
    for (int i = 0; i < 12; i++) {
        sum += (float)rand() / (float)RAND_MAX;
    }
    return (sum - 6.0f) * sd;
}

/* `count` beacons from A at `rssi` plus noise, starting at `*t`. */
static prox_peer_t *beacons(proximity_t *p, int64_t *t, int count, float rssi, float sd,
                            bool moving)
{
    prox_peer_t *peer = NULL;
    for (int i = 0; i < count; i++) {
        *t += BEACON_US;
        proximity_beacon(p, A, (int)lroundf(rssi + noise(sd)), moving, false, false, *t, &peer);
    }
    return peer;
}

static void still_samples(imu_sample_t *s, int n)
{
    for (int i = 0; i < n; i++) {
        s[i] = (imu_sample_t){.accel = v3(0, 0, 1), .gyro = v3(0, 0, 0)};
    }
}

static void test_activity_settles_and_reports_bumps_once(void)
{
    activity_t a;
    activity_init(&a);
    imu_sample_t s[4];
    still_samples(s, 4);
    activity_update(&a, s, 4);
    TEST_ASSERT_FALSE(a.moving);
    TEST_ASSERT_FALSE(a.bump);

    s[2].accel = v3(0, 0, 2.5f); /* a knock */
    activity_update(&a, s, 4);
    TEST_ASSERT_TRUE(a.moving);
    TEST_ASSERT_TRUE(a.bump);
    activity_update(&a, s, 4); /* the same knock ringing on */
    TEST_ASSERT_FALSE(a.bump);

    still_samples(s, 4);
    for (int i = 0; i < ACTIVITY_QUIET_STEPS - 1; i++) {
        activity_update(&a, s, 4);
        TEST_ASSERT_TRUE(a.moving);
    }
    activity_update(&a, s, 4);
    TEST_ASSERT_FALSE(a.moving);

    s[0].gyro = v3(0, 0.5f, 0); /* turned by hand */
    activity_update(&a, s, 4);
    TEST_ASSERT_TRUE(a.moving);
}

static void test_distance_model(void)
{
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, proximity_distance(&p, -50.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f, proximity_distance(&p, -75.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.1f, proximity_distance(&p, -25.0f));
}

/* Still cubes: noisy readings with the odd deep fade average out. */
static void test_still_cubes_average_out_noise_and_fades(void)
{
    srand(1);
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    int64_t t = 0;
    prox_peer_t *peer = NULL;
    for (int i = 0; i < 200; i++) {
        t += BEACON_US;
        const float fade = i % 17 == 5 ? -20.0f : 0.0f;
        proximity_beacon(&p, A, (int)lroundf(-60.0f + noise(4.0f) + fade), false, false, false, t,
                         &peer);
    }
    TEST_ASSERT_FLOAT_WITHIN(1.0f, -60.0f, peer->rssi);
    TEST_ASSERT_TRUE(sqrtf(peer->var) < 1.0f);
    /* 1.0 dB at 2.5 is 10 % in distance. */
    TEST_ASSERT_FLOAT_WITHIN(0.25f, 2.51f, proximity_distance(&p, peer->rssi));
}

/* A cube carried away: the estimate follows within a second or two. */
static void test_moving_cube_is_followed(void)
{
    srand(2);
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    int64_t t = 0;
    beacons(&p, &t, 100, -50.0f, 4.0f, false);
    prox_peer_t *peer = beacons(&p, &t, 15, -70.0f, 4.0f, true);
    TEST_ASSERT_FLOAT_WITHIN(4.0f, -70.0f, peer->rssi);
}

/* Without motion the same jump is first taken for fades, then accepted
 * once it keeps up. */
static void test_lasting_change_while_still_gets_through(void)
{
    srand(3);
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    int64_t t = 0;
    prox_peer_t *peer = beacons(&p, &t, 100, -50.0f, 1.0f, false);
    beacons(&p, &t, PROX_OUTLIERS_MAX, -75.0f, 0.0f, false);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, -50.0f, peer->rssi);
    beacons(&p, &t, 60, -75.0f, 1.0f, false);
    TEST_ASSERT_FLOAT_WITHIN(3.0f, -75.0f, peer->rssi);
}

static void test_bumps_at_the_same_time_are_a_touch(void)
{
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    prox_peer_t *peer;
    TEST_ASSERT_EQUAL(PROX_UPDATED, proximity_beacon(&p, A, -40, false, false, false, 1000000, &peer));
    TEST_ASSERT_EQUAL(PROX_UPDATED, proximity_beacon(&p, B, -60, false, false, false, 1000000, &peer));

    /* Ours first, then A's. */
    TEST_ASSERT_NULL(proximity_bump(&p, 2000000));
    TEST_ASSERT_EQUAL(PROX_TOUCHED,
                      proximity_beacon(&p, A, -30, true, true, true, 2000000 + 60000, &peer));
    TEST_ASSERT_EQUAL_MEMORY(A, peer->mac, 6);

    /* B's first, then ours. */
    proximity_beacon(&p, B, -30, true, true, false, 3000000, &peer);
    TEST_ASSERT_EQUAL_PTR(peer, proximity_bump(&p, 3000000 + 40000));

    /* Too far apart in time: two separate knocks. */
    proximity_beacon(&p, A, -30, true, true, false, 4000000, &peer);
    TEST_ASSERT_NULL(proximity_bump(&p, 4000000 + PROX_TOUCH_WINDOW_US + 1));
}

/* A touch, then the cubes stay together: the RSSI there sets the model. */
static void test_touch_calibrates(void)
{
    srand(4);
    const float exponent = 2.5f;
    proximity_t p;
    proximity_init(&p, -50.0f, exponent);
    int64_t t = 1000000;
    prox_peer_t *peer;
    proximity_beacon(&p, A, -70, false, false, false, t, &peer);
    proximity_bump(&p, t);
    t += 20000;
    TEST_ASSERT_EQUAL(PROX_TOUCHED, proximity_beacon(&p, A, -32, true, true, true, t, &peer));

    /* Settling down: readings while moving don't count. */
    beacons(&p, &t, 5, -32.0f, 2.0f, true);
    TEST_ASSERT_EQUAL(-50.0f, p.rssi_1m);

    prox_event_t last = PROX_UPDATED;
    for (int i = 0; i < PROX_CALIB_READINGS; i++) {
        t += BEACON_US;
        last = proximity_beacon(&p, A, (int)lroundf(-32.0f + noise(2.0f)), false, false, false, t,
                                &peer);
    }
    TEST_ASSERT_EQUAL(PROX_CALIBRATED, last);
    /* -32 dBm at 0.1 m is -57 dBm at 1 m with exponent 2.5. */
    TEST_ASSERT_FLOAT_WITHIN(1.5f, -57.0f, p.rssi_1m);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, PROX_CONTACT_M, proximity_distance(&p, peer->rssi));
}

static void test_touch_without_staying_together_is_not_used(void)
{
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    int64_t t = 1000000;
    prox_peer_t *peer;
    proximity_bump(&p, t);
    proximity_beacon(&p, A, -32, true, true, true, t, &peer);
    beacons(&p, &t, 60, -60.0f, 0.0f, true); /* carried away at once */
    beacons(&p, &t, PROX_CALIB_READINGS, -60.0f, 0.0f, false);
    TEST_ASSERT_EQUAL(-50.0f, p.rssi_1m);
}

static void test_peers_come_and_go(void)
{
    proximity_t p;
    proximity_init(&p, -50.0f, 2.5f);
    prox_peer_t *a, *b;
    proximity_beacon(&p, A, -40, false, false, false, 1000000, &a);
    proximity_beacon(&p, B, -60, false, false, false, 1000000, &b);
    TEST_ASSERT_TRUE(a != b);
    TEST_ASSERT_TRUE(proximity_present(a, 1000000 + PROX_GONE_US - 1));
    TEST_ASSERT_FALSE(proximity_present(a, 1000000 + PROX_GONE_US));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_activity_settles_and_reports_bumps_once);
    RUN_TEST(test_distance_model);
    RUN_TEST(test_still_cubes_average_out_noise_and_fades);
    RUN_TEST(test_moving_cube_is_followed);
    RUN_TEST(test_lasting_change_while_still_gets_through);
    RUN_TEST(test_bumps_at_the_same_time_are_a_touch);
    RUN_TEST(test_touch_calibrates);
    RUN_TEST(test_touch_without_staying_together_is_not_used);
    RUN_TEST(test_peers_come_and_go);
    return UNITY_END();
}
