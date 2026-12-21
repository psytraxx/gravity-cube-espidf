/* The sound preset's colours: a plasma of hues that flows through the cube
 * and follows the bass.
 *
 * Two waves of hue run through the cube, one out of a point that wanders
 * around inside it, one along an axis that keeps turning. Bass makes them
 * run faster and spread over more colours, and every beat swings all of
 * them on to other colours. While it is quiet they drift slowly. */
#pragma once

#include <stdint.h>

#include "particle.h"
#include "sound.h"
#include "vec3.h"

typedef struct {
    float hue;       /* degrees, 0..360: the middle of the colours */
    float swing;     /* degrees still to go after a beat */
    float spread;    /* degrees either side of the middle */
    float bass;      /* 0..1, follows the reading but falls slower */
    float flow;      /* how far the waves have run, radians */
    float wander;    /* the same for the point and the axis */
    vec3_t from, along;
    int beats; /* so far */
} palette_t;

void palette_start(palette_t *p, uint32_t hue);

/* One physics step. */
void palette_step(palette_t *p, const sound_reading_t *r);

/* What to add to the hue at a voxel, in degrees. */
float palette_offset(const palette_t *p, cell_t c);
