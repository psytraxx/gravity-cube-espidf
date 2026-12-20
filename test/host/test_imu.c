#include "imu.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Without samples: gravity towards z == 0, no rotation. */
static void test_starts_level_and_still(void)
{
    imu_batch_t b;
    imu_batch_init(&b);
    imu_batch(&b, NULL, 0, 0.005f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, -1.0f, b.accel.z);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, b.rotation.z);
}

/* The mean acceleration, the gyro integrated over the samples, the last
 * rate; a frame with no samples keeps the acceleration but stops the
 * rotation. */
static void test_folds_samples(void)
{
    imu_batch_t b;
    imu_batch_init(&b);
    const imu_sample_t s[2] = {
        {.accel = {1.0f, 0.0f, -1.0f}, .gyro = {0.0f, 0.0f, 2.0f}},
        {.accel = {0.0f, 0.0f, -1.0f}, .gyro = {0.0f, 0.0f, 4.0f}},
    };
    imu_batch(&b, s, 2, 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, b.accel.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, -1.0f, b.accel.z);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.06f, b.rotation.z);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 4.0f, b.rate.z);

    imu_batch(&b, s, 0, 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, b.accel.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, b.rotation.z);
}

/* Feeds `n` samples turning at `rate` plus a jitter; returns the last one
 * with the offset taken off. */
static float gyro_after(gyro_offset_t *g, int n, float rate, float jitter)
{
    imu_sample_t s = {0};
    for (int i = 0; i < n; i++) {
        s.gyro = v3(rate + (i % 2 ? jitter : -jitter), 0.0f, 0.0f);
        gyro_offset_apply(g, &s);
    }
    return s.gyro.x;
}

static void test_gyro_offset_is_measured_at_rest_only(void)
{
    gyro_offset_t g;
    gyro_offset_init(&g);
    /* Moved about, then turned steadily: no offset. */
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, gyro_after(&g, 301, 0.6f, 0.1f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, gyro_after(&g, 300, 0.5f, 0.0f));
    /* Put down with an offset of 0.04: gone once it was measured. */
    gyro_after(&g, 2 * GYRO_STILL_SAMPLES, 0.04f, 0.005f);
    TEST_ASSERT_FLOAT_WITHIN(0.006f, 0.0f, gyro_after(&g, 2, 0.04f, 0.005f));
    /* Picked up again: it stays. */
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.96f, gyro_after(&g, 10, 1.0f, 0.0f));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_starts_level_and_still);
    RUN_TEST(test_folds_samples);
    RUN_TEST(test_gyro_offset_is_measured_at_rest_only);
    return UNITY_END();
}
