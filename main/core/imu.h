/* A frame's worth of IMU samples, folded into one reading. */
#pragma once

#include "bmi160_decode.h"

typedef struct {
    vec3_t accel;    /* mean acceleration over the samples, in g */
    vec3_t rotation; /* how far the cube turned over them (axis times radians) */
    vec3_t rate;     /* the last sample's rotation rate, in rad/s */
} imu_batch_t;

/* The gyro's zero-rate offset, measured whenever the cube lies still. */
#define GYRO_STILL_SAMPLES 100   /* half a second at 200 Hz */
#define GYRO_STILL_SPREAD  0.03f /* rad/s between the readings of a still gyro */
#define GYRO_OFFSET_MAX    0.1f  /* rad/s; the BMI160's is 0.05 at most, typically */

typedef struct {
    vec3_t offset;
    vec3_t min, max, sum; /* of the readings so far */
    int n;
} gyro_offset_t;

void gyro_offset_init(gyro_offset_t *g);

/* Take the offset off one sample, and measure it from a run of
 * GYRO_STILL_SAMPLES samples that barely differ. A steady turn is told
 * apart by its rate, above GYRO_OFFSET_MAX. */
void gyro_offset_apply(gyro_offset_t *g, imu_sample_t *s);

/* Start with gravity towards z == 0 and no rotation. */
void imu_batch_init(imu_batch_t *b);

/* Fold `n` samples taken `dt` seconds apart into `b`. With none, the
 * acceleration and rate keep their values and the rotation is zero. */
void imu_batch(imu_batch_t *b, const imu_sample_t *samples, int n, float dt);
