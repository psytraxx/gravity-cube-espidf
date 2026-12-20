/* Finds knocks in the IMU samples, and which way they came from.
 *
 * When something hits the cube, the cube jolts away from it, and the
 * acceleration (which points the way the fluid falls, see
 * bmi160_decode.h) swings towards the face that was hit. The same goes
 * for a moving cube that hits something.
 *
 * A knock is a jump within two samples (10 ms). Carrying, tilting or
 * swinging a cube changes the acceleration more slowly. */
#pragma once

#include <stdbool.h>

#include "bmi160_decode.h"

/* Samples summed into the jolt, the first one included: the push itself,
 * before the cube rings or the hand pushes back. */
#define KNOCK_SAMPLES 3
/* Samples after a knock in which no other is reported. */
#define KNOCK_QUIET 40
/* Two knocks at most this many samples (375 ms) apart are a pair. */
#define KNOCK_PAIR 75

typedef struct {
    int left;  /* samples still to sum */
    int quiet; /* samples until the next knock counts */
    int since; /* samples since the last knock, up to KNOCK_PAIR + 1 */
    bool pair; /* the last knock came right after another */
    vec3_t sum;
    vec3_t rest;    /* the reading just before the knock */
    vec3_t last[2]; /* the last two samples, older first */
    int seen;       /* samples in `last` */
    float jump;     /* the largest jump in the last update, in g */
} knock_t;

void knock_init(knock_t *k);

/* Feed a frame's samples; `threshold` is the jump that counts, in g. True
 * once per knock, with `jolt` pointing at the face that was hit. */
bool knock_update(knock_t *k, const imu_sample_t *samples, int n, float threshold, vec3_t *jolt);
