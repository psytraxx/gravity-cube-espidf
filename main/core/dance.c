#include "dance.h"

/* A push lasts this many steps. PUSH_G over them lifts settled fluid by about
 * half a voxel on average, with PUSH_BEAT_G on top (the strongest beat) by one
 * to two. It is down again in time for the next beat at 140 a minute. */
#define PUSH_STEPS  3
#define PUSH_G      2.2f
#define PUSH_BEAT_G 1.6f
/* Share of the push that goes sideways, and how far round from beat to
 * beat (the golden angle, so no two in a row look alike). */
#define PUSH_LEAN 0.3f
#define LEAN_TURN 2.39996f

/* Per step: 360 degrees a minute while quiet; share of the way to the
 * colour of the sound. */
#define HUE_DRIFT  0.11f
#define HUE_FOLLOW 0.05f

void dance_start(dance_t *d, uint32_t hue)
{
    *d = (dance_t){.hue = (float)(hue % 360)};
}

static vec3_t push(const dance_t *d, float beat, vec3_t gravity)
{
    const float g = v3_len(gravity);
    if (g < 0.1f) {
        return v3(0.0f, 0.0f, 0.0f);
    }
    const vec3_t up = v3_scale(gravity, -1.0f / g);
    /* Two directions across gravity. */
    const vec3_t any = fabsf(up.x) < 0.7f ? v3(1.0f, 0.0f, 0.0f) : v3(0.0f, 1.0f, 0.0f);
    vec3_t side = v3_cross(up, any);
    side = v3_scale(side, 1.0f / v3_len(side));
    const vec3_t lean = v3_rotate(side, v3_scale(up, LEAN_TURN * (float)(d->beats % 100)));
    return v3_scale(v3_add(up, v3_scale(lean, PUSH_LEAN)), PUSH_G + PUSH_BEAT_G * beat);
}

vec3_t dance_step(dance_t *d, const sound_reading_t *r, vec3_t gravity, bool hold)
{
    if (r->quiet) {
        d->hue += HUE_DRIFT;
    } else {
        /* Red, green and blue at -1, 0 and 1; the short way round. */
        const float target = 120.0f + 120.0f * r->balance;
        d->hue += HUE_FOLLOW * remainderf(target - d->hue, 360.0f);
    }
    d->hue = fmodf(d->hue + 360.0f, 360.0f);

    if (hold) {
        d->left = 0;
    } else if (r->beat >= 0.0f) {
        d->beats++;
        d->push = push(d, r->beat, gravity);
        d->left = PUSH_STEPS;
    }
    if (d->left == 0) {
        return v3(0.0f, 0.0f, 0.0f);
    }
    d->left--;
    return d->push;
}
