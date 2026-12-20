/* How two cubes held together touch, found from how they move.
 *
 * The turn. Both cubes feel the same gravity. Standing upright, four turns
 * about the vertical fit equally well; as the pair tilts, only the right
 * one keeps fitting.
 *
 * The face. Where the pair rotates, the other cube's sensor, about 9 cm
 * away, feels a different acceleration than this one's: with d the way to
 * it, w the rotation rate and w' its change, the difference is
 * w' x d + w x (w x d). The face whose d explains the differences best,
 * over all the time the cubes are together, is the touching one. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "turn.h"

/* Frames per block: half a second. */
#define PAIR_SAMPLES 24

typedef struct {
    vec3_t accel, rate;
    int64_t ms;
} pair_motion_t;

typedef struct {
    vec3_t rate, change; /* rad/s and rad/s^2 */
    vec3_t mine, theirs; /* accelerations in g, each in its cube's axes */
} pair_sample_t;

typedef struct {
    bool started;
    float fit[TURNS];     /* smoothed cosine between the gravities */
    bool possible[TURNS]; /* has fitted ever since the start */
    pair_motion_t last[2];
    int n_last;
    pair_sample_t sample[PAIR_SAMPLES];
    int n;
    float misfit[6]; /* for the other cube beyond each face */
} pair_t;

void pair_init(pair_t *p);

/* Feed one frame of both cubes' motion; `turn_no` leads from this cube's
 * axes to the other's, `face` is this cube's. True if either was wrong and
 * has been corrected. */
bool pair_update(pair_t *p, vec3_t accel, vec3_t rate, vec3_t gravity, vec3_t their_accel,
                 vec3_t their_gravity, int64_t now_ms, uint8_t *turn_no, int *face);
