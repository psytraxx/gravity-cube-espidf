/* The 24 ways one cube can be turned against another by right angles. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "vec3.h"

/* Axis-aligned turn from one cube's axes to another's:
 * out[i] = sign[i] * in[axis[i]]. */
typedef struct {
    uint8_t axis[3];
    int8_t sign[3];
} turn_t;

/* Turn numbers: 6 axis orders times 8 sign patterns. */
#define TURNS 48

/* The turn with this number; false for the half that are mirror images. */
bool turn_number(int number, turn_t *t);

vec3_t turn(const turn_t *t, vec3_t v);
turn_t turn_back(const turn_t *t);

/* Outward normal of a face numbered as in fluid.h, and the face a normal
 * belongs to. */
vec3_t face_normal(int face);
int face_of(vec3_t normal);

/* The other cube's face that touches this cube's `face`. */
int face_across(const turn_t *to_other, int face);

/* Cosine of the angle between two vectors, 0 if either has no length. */
float cosine(vec3_t a, vec3_t b);
