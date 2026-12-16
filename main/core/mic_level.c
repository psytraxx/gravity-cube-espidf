#include "mic_level.h"

#include <math.h>
#include <stdbool.h>

#define FULL_SCALE 8388608.0 /* 2^23 */

static void slot_init(mic_slot_t *s)
{
    *s = (mic_slot_t){.min = INT32_MAX, .max = INT32_MIN};
}

static void slot_add(mic_slot_t *s, int32_t slot)
{
    const int32_t v = slot >> 8;
    s->sum += v;
    s->sum_sq += (int64_t)v * v;
    s->min = v < s->min ? v : s->min;
    s->max = v > s->max ? v : s->max;
    s->count++;
}

static bool slot_varies(const mic_slot_t *s)
{
    return s->count > 0 && s->min != s->max;
}

void mic_level_init(mic_level_t *m)
{
    slot_init(&m->left);
    slot_init(&m->right);
}

void mic_level_add(mic_level_t *m, const int32_t *slots, int frames)
{
    for (int i = 0; i < frames; i++) {
        slot_add(&m->left, slots[2 * i]);
        slot_add(&m->right, slots[2 * i + 1]);
    }
}

float mic_slot_db(const mic_slot_t *s)
{
    if (!slot_varies(s)) {
        return MIC_SILENCE_DB;
    }
    const double mean = (double)s->sum / s->count;
    const double var = (double)s->sum_sq / s->count - mean * mean;
    if (var <= 0) {
        return MIC_SILENCE_DB;
    }
    const float db = (float)(10.0 * log10(var / (FULL_SCALE * FULL_SCALE)));
    return db > MIC_SILENCE_DB ? db : MIC_SILENCE_DB;
}

mic_verdict_t mic_level_verdict(const mic_level_t *m)
{
    if (slot_varies(&m->left)) {
        return MIC_OK;
    }
    if (slot_varies(&m->right)) {
        return MIC_RIGHT;
    }
    if (m->left.count == 0 || m->left.max == 0) {
        return MIC_LOW;
    }
    return m->left.max == -1 ? MIC_HIGH : MIC_CONSTANT;
}

const char *mic_verdict_text(mic_verdict_t v)
{
    switch (v) {
    case MIC_OK:
        return "data on the left channel, clap: the level should jump";
    case MIC_RIGHT:
        return "data on the right channel only: check that L/R is at GND";
    case MIC_LOW:
        return "no data, line stays low: check VDD, GND, SCK, WS and SD";
    case MIC_HIGH:
        return "no data, line stays high: check SD for a short to 3V3";
    case MIC_CONSTANT:
        return "the same value over and over: check SCK and WS";
    }
    return "";
}
