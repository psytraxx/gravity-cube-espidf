#include "palette.h"

#include <math.h>

#include "config.h"

#define TWO_PI 6.2831853f

/* A beat swings the colours on by this: the golden angle, so they do not
 * repeat for many beats. A share of what is left is done each step, most
 * of it within 100 ms. */
#define BEAT_SWING  137.5f
#define SWING_SHARE 0.3f

/* Per step: a turn of the colour wheel in two minutes. */
#define HUE_DRIFT 0.054f

/* Degrees either side, in silence and what full bass adds. */
#define SPREAD_QUIET 45.0f
#define SPREAD_BASS  95.0f

/* Radians a step: a wave takes about 6 s to pass in silence and well under
 * a second at full bass. */
#define FLOW_QUIET 0.02f
#define FLOW_BASS  0.22f
#define WANDER     0.006f
#define WANDER_WRAP (100.0f * TWO_PI)

/* The bass falls to half in about 80 ms. */
#define BASS_KEEP 0.86f

/* Radians per voxel, along the ring wave and the straight one. */
#define RING_WAVE  0.75f
#define PLANE_WAVE 0.45f

static void place(palette_t *p)
{
    /* All rates are hundredths, so WANDER_WRAP is a whole number of turns. */
    const float t = p->wander, half = CUBE_SIZE / 2.0f;
    p->from = v3(half + 2.5f * sinf(t), half + 2.5f * sinf(1.31f * t + 2.0f),
                 half + 2.5f * sinf(0.77f * t + 4.0f));
    const vec3_t a = {sinf(0.9f * t), cosf(0.7f * t), 0.6f + 0.4f * sinf(0.43f * t)};
    p->along = v3_scale(a, PLANE_WAVE / v3_len(a));
}

void palette_start(palette_t *p, uint32_t hue)
{
    *p = (palette_t){.hue = (float)(hue % 360), .spread = SPREAD_QUIET};
    place(p);
}

void palette_step(palette_t *p, const sound_reading_t *r)
{
    p->bass = fmaxf(r->bass, BASS_KEEP * p->bass);
    if (r->beat >= 0.0f) {
        p->beats++;
        p->swing += BEAT_SWING;
    }
    const float step = SWING_SHARE * p->swing;
    p->swing -= step;
    p->hue = fmodf(p->hue + step + HUE_DRIFT, 360.0f);
    p->spread = SPREAD_QUIET + SPREAD_BASS * p->bass;
    /* The ring wave runs at twice the rate of the straight one, so both
     * wrap without a jump. */
    p->flow = fmodf(p->flow + FLOW_QUIET + FLOW_BASS * p->bass, TWO_PI);
    p->wander = fmodf(p->wander + WANDER, WANDER_WRAP);
    place(p);
}

float palette_offset(const palette_t *p, cell_t c)
{
    const vec3_t at = {c.x + 0.5f, c.y + 0.5f, c.z + 0.5f};
    const float ring = sinf(RING_WAVE * v3_len(v3_sub(at, p->from)) - 2.0f * p->flow);
    const float plane = sinf(v3_dot(at, p->along) + p->flow);
    return p->spread * (0.6f * ring + 0.4f * plane);
}
