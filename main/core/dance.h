/* The sound preset: how the fluid follows what the microphone hears.
 *
 * Every beat throws the fluid up, against gravity, a little to one side.
 * More bass than usual turns its colour towards red, more treble towards
 * blue. While it is quiet the colour wanders and the fluid just flows. */
#pragma once

#include <stdint.h>

#include "sound.h"
#include "vec3.h"

typedef struct {
    float hue;   /* degrees, 0..360 */
    vec3_t push; /* in g */
    int left;    /* steps the push still lasts */
    int beats;   /* so far; also turns the side each beat leans to */
} dance_t;

void dance_start(dance_t *d, uint32_t hue);

/* One physics step. Returns the acceleration in g to add to the fluid's.
 * `hold` ignores beats, for when the cube is knocked or moved. */
vec3_t dance_step(dance_t *d, const sound_reading_t *r, vec3_t gravity, bool hold);
