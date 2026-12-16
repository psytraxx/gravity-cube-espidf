/* Sound level of the two I2S slots the microphone can answer in, and what
 * that says about its wiring.
 *
 * The INMP441 sends in one slot (left with its L/R pin at GND, right with
 * it at 3.3 V) and lets go of the data line in the other. A working
 * microphone never sends a constant value: its own noise moves the lowest
 * bits even in a silent room. */
#pragma once

#include <stdint.h>

/* One slot's samples so far. */
typedef struct {
    int64_t sum;
    int64_t sum_sq;
    int32_t min, max;
    int32_t count;
} mic_slot_t;

typedef struct {
    mic_slot_t left, right;
} mic_level_t;

typedef enum {
    MIC_OK,       /* the left slot carries a signal */
    MIC_RIGHT,    /* only the right slot does: L/R is not at GND */
    MIC_LOW,      /* the data line stays low */
    MIC_HIGH,     /* the data line stays high */
    MIC_CONSTANT, /* one value over and over */
} mic_verdict_t;

/* Level of a slot with no signal at all, in dBFS. */
#define MIC_SILENCE_DB (-140.0f)

void mic_level_init(mic_level_t *m);

/* Add `frames` pairs of 32-bit slots, left first. The sample is the upper
 * 24 bits. Good for a few seconds of sound between two inits. */
void mic_level_add(mic_level_t *m, const int32_t *slots, int frames);

/* RMS level in dB below a full-scale sample, without the DC offset. */
float mic_slot_db(const mic_slot_t *s);

mic_verdict_t mic_level_verdict(const mic_level_t *m);

/* What to tell the user, e.g. which wire to check. */
const char *mic_verdict_text(mic_verdict_t v);
