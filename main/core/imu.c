#include "imu.h"

void imu_batch_init(imu_batch_t *b)
{
    *b = (imu_batch_t){.accel = v3(0.0f, 0.0f, -1.0f)};
}

void imu_batch(imu_batch_t *b, const imu_sample_t *samples, int n, float dt)
{
    b->rotation = v3(0.0f, 0.0f, 0.0f);
    if (n <= 0) {
        return;
    }
    vec3_t sum = v3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < n; i++) {
        sum = v3_add(sum, samples[i].accel);
        b->rotation = v3_add(b->rotation, v3_scale(samples[i].gyro, dt));
    }
    b->accel = v3_scale(sum, 1.0f / (float)n);
    b->rate = samples[n - 1].gyro;
}

void gyro_offset_init(gyro_offset_t *g)
{
    *g = (gyro_offset_t){0};
}

void gyro_offset_apply(gyro_offset_t *g, imu_sample_t *s)
{
    const vec3_t r = s->gyro;
    if (g->n == 0) {
        g->min = g->max = r;
        g->sum = v3(0.0f, 0.0f, 0.0f);
    }
    g->min = v3(fminf(g->min.x, r.x), fminf(g->min.y, r.y), fminf(g->min.z, r.z));
    g->max = v3(fmaxf(g->max.x, r.x), fmaxf(g->max.y, r.y), fmaxf(g->max.z, r.z));
    g->sum = v3_add(g->sum, r);
    g->n++;
    const vec3_t spread = v3_sub(g->max, g->min);
    if (fmaxf(spread.x, fmaxf(spread.y, spread.z)) > GYRO_STILL_SPREAD) {
        g->n = 0;
    } else if (g->n == GYRO_STILL_SAMPLES) {
        const vec3_t mean = v3_scale(g->sum, 1.0f / GYRO_STILL_SAMPLES);
        if (v3_len(mean) < GYRO_OFFSET_MAX) {
            g->offset = mean;
        }
        g->n = 0;
    }
    s->gyro = v3_sub(r, g->offset);
}
