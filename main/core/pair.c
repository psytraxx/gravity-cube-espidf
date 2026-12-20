#include "pair.h"

#include <math.h>
#include <string.h>

/* Share of a new frame in the smoothed fit of a turn. */
#define FIT_BLEND 0.1f
/* A turn that ever fits worse than this is out. */
#define POSSIBLE_COS 0.85f
/* Another turn takes over if it fits at least this well, and better than
 * the present one by this much. */
#define TAKEOVER_COS  0.95f
#define TAKEOVER_MORE 0.08f

/* Frames with both accelerations this close to 1 g count; knocks do not. */
#define CALM_G 0.35f
/* Distance between the sensors of two cubes that touch. */
#define AWAY_M 0.09f
/* Usual error of the difference, in g; a frame's counts up to ERROR_MAX
 * times as much, so outliers do not rule. */
#define USUAL_ERROR_G 0.03f
#define ERROR_MAX     3.0f
/* What is kept of the old misfits with each new block, and by how much the
 * best face must beat the present one. */
#define KEEP        0.9f
#define BETTER_FACE 10.0f

#define G 9.81f

void pair_init(pair_t *p)
{
    memset(p, 0, sizeof *p);
}

static bool find_turn(pair_t *p, vec3_t gravity, vec3_t their_gravity, uint8_t *turn_no)
{
    int best = *turn_no;
    for (int i = 0; i < TURNS; i++) {
        turn_t t;
        if (!turn_number(i, &t)) {
            continue;
        }
        const float c = cosine(turn(&t, gravity), their_gravity);
        p->fit[i] = p->started ? p->fit[i] + FIT_BLEND * (c - p->fit[i]) : c;
        p->possible[i] = (p->possible[i] || !p->started) && p->fit[i] > POSSIBLE_COS;
        if (p->possible[i] && p->fit[i] > p->fit[best]) {
            best = i;
        }
    }
    p->started = true;
    if (p->fit[best] < TAKEOVER_COS || p->fit[best] < p->fit[*turn_no] + TAKEOVER_MORE) {
        return false;
    }
    *turn_no = (uint8_t)best;
    return true;
}

static void add_sample(pair_t *p, vec3_t accel, vec3_t rate, vec3_t theirs, int64_t now_ms)
{
    /* The other cube's frame took a frame to get here, so it goes with the
     * one before this; the rate's change is taken across that one too. */
    if (p->n_last == 2 && p->n < PAIR_SAMPLES) {
        const pair_motion_t *mid = &p->last[1];
        const float dt = (float)(now_ms - p->last[0].ms) / 1000.0f;
        if (dt > 0.0f && dt < 0.1f && fabsf(v3_len(mid->accel) - 1.0f) < CALM_G &&
            fabsf(v3_len(theirs) - 1.0f) < CALM_G) {
            p->sample[p->n] = (pair_sample_t){
                .rate = mid->rate,
                .change = v3_scale(v3_sub(rate, p->last[0].rate), 1.0f / dt),
                .mine = mid->accel,
                .theirs = theirs,
            };
            p->n++;
        }
    }
    p->last[0] = p->last[1];
    p->last[1] = (pair_motion_t){accel, rate, now_ms};
    p->n_last += p->n_last < 2;
}

/* The rows of -(w' x d + w x (w x d)) / G as a matrix on d. The sensors read
 * the way the fluid falls, which is opposite to the acceleration. */
static void lever(const pair_sample_t *s, float m[3][3])
{
    const float w[3] = {s->rate.x, s->rate.y, s->rate.z};
    const float c[3] = {s->change.x, s->change.y, s->change.z};
    const float ww = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
    const float cross[3][3] = {{0, -c[2], c[1]}, {c[2], 0, -c[0]}, {-c[1], c[0], 0}};
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) {
            m[i][k] = -(cross[i][k] + w[i] * w[k] - (i == k ? ww : 0.0f)) / G;
        }
    }
}

/* How badly the last block of frames fits the other cube being beyond each
 * face. The offset between the sensors is left out: each block's mean. */
static void add_misfits(pair_t *p, const turn_t *to_mine)
{
    vec3_t off[6][PAIR_SAMPLES], mean[6] = {0};
    for (int s = 0; s < p->n; s++) {
        float m[3][3];
        lever(&p->sample[s], m);
        const vec3_t diff = v3_sub(turn(to_mine, p->sample[s].theirs), p->sample[s].mine);
        for (int face = 0; face < 6; face++) {
            const int a = face / 2;
            const float d = face & 1 ? AWAY_M : -AWAY_M;
            off[face][s] = v3_sub(diff, v3_scale(v3(m[0][a], m[1][a], m[2][a]), d));
            mean[face] = v3_add(mean[face], v3_scale(off[face][s], 1.0f / (float)p->n));
        }
    }
    for (int face = 0; face < 6; face++) {
        float sum = 0.0f;
        for (int s = 0; s < p->n; s++) {
            const float e = v3_len(v3_sub(off[face][s], mean[face])) / USUAL_ERROR_G;
            sum += fminf(e * e, ERROR_MAX);
        }
        p->misfit[face] = KEEP * p->misfit[face] + sum;
    }
}

bool pair_update(pair_t *p, vec3_t accel, vec3_t rate, vec3_t gravity, vec3_t their_accel,
                 vec3_t their_gravity, int64_t now_ms, uint8_t *turn_no, int *face)
{
    turn_t to_other;
    const bool turned = find_turn(p, gravity, their_gravity, turn_no);
    turn_number(*turn_no, &to_other);
    if (turned) {
        /* Worked out with the wrong turn. */
        memset(p->misfit, 0, sizeof p->misfit);
    }
    add_sample(p, accel, rate, their_accel, now_ms);
    if (p->n < PAIR_SAMPLES) {
        return turned;
    }
    const turn_t to_mine = turn_back(&to_other);
    add_misfits(p, &to_mine);
    p->n = 0;
    int best = *face;
    for (int i = 0; i < 6; i++) {
        if (p->misfit[i] < p->misfit[best]) {
            best = i;
        }
    }
    if (p->misfit[best] > p->misfit[*face] - BETTER_FACE) {
        return turned;
    }
    *face = best;
    return true;
}
