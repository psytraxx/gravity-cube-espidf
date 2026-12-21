/* What the microphone hears: beats, and the balance of bass and treble.
 *
 * Two filters split the sound into bass (below about 150 Hz) and treble
 * (above about 2 kHz). A beat is the bass rising well above its own average
 * of the last second or two, so loud and soft music work alike. Once the
 * rises repeat steadily, as in dance music, a beat is the strongest one of
 * each repeat, so a kick stands out from a loud, fast bassline. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SOUND_RATE_HZ 16000
/* Samples per update: 8 ms. */
#define SOUND_HOP 128

/* Lags searched for a rhythm, in hops: 60 to 187 beats a minute. */
#define SOUND_LAG_MIN 40
#define SOUND_LAGS    86
#define SOUND_RING    128 /* hops kept; a power of two above the longest lag */
#define SOUND_RISE    8   /* hops a rise is measured over */

typedef struct {
    float bass_db, treble_db; /* levels in dB below full scale */
    float balance;            /* -1 more bass than usual .. 1 more treble */
    float beat;               /* strength 0..1 of a new beat, negative: none */
    bool quiet;               /* nothing but steady noise */
} sound_reading_t;

typedef struct {
    float dc, low[2], high[2]; /* filter states */
    float bass, treble, all;   /* smoothed energies */
    float bass_mean_db;
    float tilt, tilt_mean; /* treble against bass, in dB */
    float peak_db, floor_db;
    int hops;       /* since the start, up to the end of the warm-up */
    int since_beat; /* hops */
    bool armed;     /* the bass fell back since the last beat */

    /* The rhythm of the bass, all in amplitudes. */
    float amps[SOUND_RISE], amp_mean;
    float rises[SOUND_RING], rise_mean, rise_peak, power;
    float match[SOUND_LAGS]; /* of the rises with those one lag earlier */
    float fold[SOUND_RING];  /* rises added up over the beats before */
    float rhythm;            /* how steady, up to 1 */
    int hop;
    bool fold_armed;
} sound_t;

void sound_init(sound_t *s);

/* Feed SOUND_HOP pairs of 32-bit slots, left first (inmp441.h); the
 * microphone is the left one. */
sound_reading_t sound_add(sound_t *s, const int32_t slots[2 * SOUND_HOP]);
