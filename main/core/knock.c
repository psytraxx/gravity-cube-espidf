#include "knock.h"

void knock_init(knock_t *k)
{
    *k = (knock_t){.since = KNOCK_PAIR + 1};
}

bool knock_update(knock_t *k, const imu_sample_t *samples, int n, float threshold, vec3_t *jolt)
{
    bool knocked = false;
    k->jump = 0.0f;
    for (int i = 0; i < n; i++) {
        const vec3_t a = samples[i].accel;
        const vec3_t before = k->last[0];
        if (k->since <= KNOCK_PAIR) {
            k->since++;
        }
        k->last[0] = k->last[1];
        k->last[1] = a;
        if (k->seen < 2) {
            k->seen++;
            continue;
        }
        const float jump = v3_len(v3_sub(a, before));
        k->jump = fmaxf(k->jump, jump);
        if (k->quiet > 0) {
            k->quiet--;
            continue;
        }
        if (k->left == 0) {
            if (jump <= threshold) {
                continue;
            }
            k->rest = before;
            k->sum = v3(0.0f, 0.0f, 0.0f);
            k->left = KNOCK_SAMPLES;
        }
        k->sum = v3_add(k->sum, v3_sub(a, k->rest));
        if (--k->left == 0) {
            *jolt = k->sum;
            k->quiet = KNOCK_QUIET;
            /* A third knock does not pair with the second again. */
            k->pair = k->since <= KNOCK_PAIR;
            k->since = k->pair ? KNOCK_PAIR + 1 : 0;
            knocked = true;
        }
    }
    return knocked;
}
