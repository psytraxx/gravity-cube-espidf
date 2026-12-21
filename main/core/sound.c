#include "sound.h"

#include <math.h>
#include <string.h>

#include "vec3.h"

/* One-pole filter coefficients, 1 - exp(-2 pi f / rate). */
#define COEF_30HZ  0.0117f
#define COEF_150HZ 0.0572f
#define COEF_2KHZ  0.5441f

/* Shares of a new value per hop, 1 - exp(-8 ms / time). */
#define SMOOTH_30MS   0.234f
#define SMOOTH_300MS  0.0263f
#define SMOOTH_1500MS 0.0053f
#define SMOOTH_15S    0.00053f

/* Hops until the averages mean something. */
#define WARM_UP 40

/* Without a steady rhythm a beat is this far above the bass's average, and
 * the next one counts
 * once the bass has fallen to within REARM_DB of it. */
#define BEAT_DB  6.0f
#define REARM_DB 3.0f
/* A beat this much above the least one is as strong as they get. */
#define BEAT_RANGE_DB 9.0f
/* At most four beats a second. */
#define BEAT_GAP 31
/* Bass and sound below this is the microphone's own noise, or as good as. */
#define SILENCE_DB (-70.0f)

/* Quiet is no beat for four seconds, and a level that swings by less than
 * this, as with a fan. */
#define QUIET_HOPS     500
#define QUIET_SWING_DB 7.0f
#define PEAK_FALL_DB   0.04f  /* per hop: 5 dB a second */
#define FLOOR_RISE_DB  0.004f /* per hop: 0.5 dB a second */

/* The rhythm is steady once the rises of the bass repeat this well (1 is
 * exactly) after some lag. Noise stays below 0.4, music is above 0.8. */
#define RHYTHM_STEADY 0.5f
#define SMOOTH_3S     0.0027f
#define SMOOTH_2S     0.0040f
/* Rises are added up over the beats before, each counting this much less
 * than the next, and a beat comes close to the largest sum of the last
 * lag. The kick comes out on top of a bassline almost as loud. */
#define FOLD_KEEP  0.9f
#define FOLD_BEAT  0.92f
#define FOLD_REARM 0.6f
/* And it has to be a real rise: against the largest lately, and against
 * the bass's average amplitude. */
#define RISE_OF_PEAK 0.3f
#define RISE_OF_MEAN 0.12f
#define RISE_FALL    0.997f /* of the largest, per hop */

/* A tilt this far from its average is all bass or all treble. */
#define BALANCE_DB 8.0f

static float decibels(float energy)
{
    return 10.0f * log10f(energy + 1e-13f);
}

static float at(const float ring[SOUND_RING], int hop)
{
    return ring[hop & (SOUND_RING - 1)];
}

/* Follow the rhythm by one hop. True if this hop is a beat of it;
 * s->rhythm says how steady it is. */
static bool rhythm_step(sound_t *s)
{
    const float amp = sqrtf(s->bass);
    float low = amp;
    for (int i = 0; i < SOUND_RISE; i++) {
        low = fminf(low, s->amps[i]);
    }
    const int n = ++s->hop;
    s->amps[n % SOUND_RISE] = amp;
    const float rise = amp - low;
    s->amp_mean += SMOOTH_1500MS * (amp - s->amp_mean);
    s->rise_peak = fmaxf(rise, RISE_FALL * s->rise_peak);

    /* How well the rises match themselves one lag earlier, for every lag
     * a beat can have. */
    s->rise_mean += SMOOTH_2S * (rise - s->rise_mean);
    const float v = rise - s->rise_mean;
    s->rises[n & (SOUND_RING - 1)] = v;
    s->power += SMOOTH_3S * (v * v - s->power);
    int lag = 0;
    for (int i = 0; i < SOUND_LAGS; i++) {
        s->match[i] += SMOOTH_3S * (v * at(s->rises, n - SOUND_LAG_MIN - i) - s->match[i]);
        if (s->match[i] > s->match[lag]) {
            lag = i;
        }
    }
    s->rhythm = s->match[lag] / (s->power + 1e-16f);
    lag += SOUND_LAG_MIN;

    /* A beat seldom falls on a whole hop, so look at the neighbours too. */
    const float before =
        fmaxf(at(s->fold, n - lag), fmaxf(at(s->fold, n - lag - 1), at(s->fold, n - lag + 1)));
    float top = 0.0f;
    for (int i = 1; i <= lag; i++) {
        top = fmaxf(top, at(s->fold, n - i));
    }
    const float sum = rise + FOLD_KEEP * before;
    s->fold[n & (SOUND_RING - 1)] = sum;
    if (sum < FOLD_REARM * top) {
        s->fold_armed = true;
    }
    return s->fold_armed && sum > FOLD_BEAT * top && rise > RISE_OF_PEAK * s->rise_peak &&
           rise > RISE_OF_MEAN * s->amp_mean;
}

void sound_init(sound_t *s)
{
    memset(s, 0, sizeof *s);
}

sound_reading_t sound_add(sound_t *s, const int32_t slots[2 * SOUND_HOP])
{
    float bass = 0.0f, treble = 0.0f, all = 0.0f;
    for (int i = 0; i < SOUND_HOP; i++) {
        const float raw = (float)(slots[2 * i] >> 8) / 8388608.0f;
        s->dc += COEF_30HZ * (raw - s->dc);
        const float x = raw - s->dc;
        s->low[0] += COEF_150HZ * (x - s->low[0]);
        s->low[1] += COEF_150HZ * (s->low[0] - s->low[1]);
        s->high[0] += COEF_2KHZ * (x - s->high[0]);
        const float h = x - s->high[0];
        s->high[1] += COEF_2KHZ * (h - s->high[1]);
        const float t = h - s->high[1];
        bass += s->low[1] * s->low[1];
        treble += t * t;
        all += x * x;
    }
    s->bass += SMOOTH_30MS * (bass / SOUND_HOP - s->bass);
    s->treble += SMOOTH_30MS * (treble / SOUND_HOP - s->treble);
    s->all += SMOOTH_30MS * (all / SOUND_HOP - s->all);

    const float bass_db = decibels(s->bass), treble_db = decibels(s->treble);
    const float all_db = decibels(s->all), tilt = treble_db - bass_db;
    sound_reading_t r = {.bass_db = bass_db, .treble_db = treble_db, .beat = -1.0f, .quiet = true};
    if (s->hops < WARM_UP) {
        s->hops++;
        s->bass_mean_db = bass_db;
        s->tilt = s->tilt_mean = tilt;
        s->peak_db = s->floor_db = all_db;
        s->since_beat = QUIET_HOPS;
        s->armed = true;
        const float amp = sqrtf(s->bass);
        s->amp_mean = amp;
        for (int i = 0; i < SOUND_RISE; i++) {
            s->amps[i] = amp;
        }
        return r;
    }

    s->peak_db = fmaxf(all_db, s->peak_db - PEAK_FALL_DB);
    s->floor_db = fminf(all_db, s->floor_db + FLOOR_RISE_DB);

    const float above = bass_db - s->bass_mean_db;
    s->bass_mean_db += SMOOTH_1500MS * above;
    s->since_beat++;
    if (above < REARM_DB) {
        s->armed = true;
    }
    const bool on_rhythm = rhythm_step(s);
    const bool steady = s->rhythm > RHYTHM_STEADY;
    const bool beat = steady ? on_rhythm : s->armed && above > BEAT_DB;
    if (beat && bass_db > SILENCE_DB && s->since_beat >= BEAT_GAP) {
        /* The smoothed bass is still on its way up; this hop's own level
         * tells a hard beat from a soft one. */
        const float over = decibels(bass / SOUND_HOP) - s->bass_mean_db;
        r.beat = clampf((steady ? over : over - BEAT_DB) / BEAT_RANGE_DB, 0.0f, 1.0f);
        s->since_beat = 0;
        s->armed = s->fold_armed = false;
    }

    r.quiet = s->peak_db < SILENCE_DB ||
              (s->since_beat > QUIET_HOPS && s->peak_db - s->floor_db < QUIET_SWING_DB);
    if (!r.quiet) {
        s->tilt += SMOOTH_300MS * (tilt - s->tilt);
        s->tilt_mean += SMOOTH_15S * (s->tilt - s->tilt_mean);
    }
    r.balance = clampf((s->tilt - s->tilt_mean) / BALANCE_DB, -1.0f, 1.0f);
    return r;
}
