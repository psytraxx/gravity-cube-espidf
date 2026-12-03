#include "proximity.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

void activity_init(activity_t *a)
{
    memset(a, 0, sizeof(*a));
    a->quiet_steps = ACTIVITY_QUIET_STEPS;
}

void activity_update(activity_t *a, const imu_sample_t *samples, int n)
{
    float peak = 0.0f; /* largest acceleration besides gravity */
    bool loud = false;
    for (int i = 0; i < n; i++) {
        const float extra = fabsf(v3_len(samples[i].accel) - 1.0f);
        if (extra > peak) {
            peak = extra;
        }
        if (extra > ACTIVITY_ACCEL_G || v3_len(samples[i].gyro) > ACTIVITY_GYRO_RAD_S) {
            loud = true;
        }
    }
    if (loud) {
        a->quiet_steps = 0;
    } else if (a->quiet_steps < ACTIVITY_QUIET_STEPS) {
        a->quiet_steps++;
    }
    a->moving = a->quiet_steps < ACTIVITY_QUIET_STEPS;

    if (a->bump_hold > 0) {
        a->bump_hold--;
    }
    a->bump = peak > ACTIVITY_BUMP_G && a->bump_hold == 0;
    if (a->bump) {
        a->bump_hold = ACTIVITY_BUMP_STEPS;
    }
}

void proximity_init(proximity_t *p, float rssi_1m, float exponent)
{
    memset(p, 0, sizeof(*p));
    p->rssi_1m = rssi_1m;
    p->exponent = exponent;
}

static prox_peer_t *find_peer(proximity_t *p, const uint8_t mac[6])
{
    for (int i = 0; i < PROX_PEERS; i++) {
        if (p->peers[i].used && memcmp(p->peers[i].mac, mac, 6) == 0) {
            return &p->peers[i];
        }
    }
    prox_peer_t *peer = &p->peers[p->next];
    p->next = (p->next + 1) % PROX_PEERS;
    memset(peer, 0, sizeof(*peer));
    peer->used = true;
    memcpy(peer->mac, mac, 6);
    return peer;
}

static bool close_in_time(int64_t a, int64_t b)
{
    const int64_t d = a > b ? a - b : b - a;
    return a != 0 && b != 0 && d <= PROX_TOUCH_WINDOW_US;
}

/* The cubes touch now: start over from the reading at contact and
 * collect still readings for the calibration. */
static void touch(proximity_t *p, prox_peer_t *peer, int64_t now_us)
{
    p->bump_us = 0;
    peer->bump_us = 0;
    peer->primed = false;
    peer->calib_left = PROX_CALIB_READINGS;
    peer->calib_sum = 0.0f;
    peer->calib_n = 0;
    peer->touch_us = now_us;
}

static void filter(prox_peer_t *peer, float rssi, bool moving, int64_t now_us)
{
    if (!peer->primed) {
        peer->primed = true;
        peer->rssi = rssi;
        peer->var = PROX_NOISE_DB2;
        peer->outliers = 0;
        return;
    }
    float dt = (float)(now_us - peer->seen_us) / 1e6f;
    dt = dt < 0.0f ? 0.0f : (dt > 1.0f ? 1.0f : dt);
    peer->var += (moving ? PROX_DRIFT_MOVING : PROX_DRIFT_STILL) * dt;

    const float innovation = rssi - peer->rssi;
    const float spread = peer->var + PROX_NOISE_DB2;
    if (!moving && innovation * innovation > PROX_OUTLIER_SIGMA * PROX_OUTLIER_SIGMA * spread) {
        if (++peer->outliers <= PROX_OUTLIERS_MAX) {
            return; /* a fade or a reflection, most likely */
        }
        /* Too many in a row: something changed after all (a person walked
         * in between, say). Let the filter move. */
        peer->var += PROX_NOISE_DB2;
    }
    peer->outliers = 0;
    const float gain = peer->var / (peer->var + PROX_NOISE_DB2);
    peer->rssi += gain * innovation;
    peer->var *= 1.0f - gain;
}

prox_event_t proximity_beacon(proximity_t *p, const uint8_t mac[6], int rssi, bool peer_moving,
                              bool peer_bump, bool moving, int64_t now_us, prox_peer_t **out)
{
    prox_peer_t *peer = find_peer(p, mac);
    *out = peer;
    prox_event_t event = PROX_UPDATED;

    if (peer_bump) {
        peer->bump_us = now_us;
        if (close_in_time(p->bump_us, now_us)) {
            touch(p, peer, now_us);
            event = PROX_TOUCHED;
        }
    }
    peer->moving = peer_moving;
    const bool either = moving || peer_moving;
    filter(peer, (float)rssi, either, now_us);
    peer->seen_us = now_us;

    if (peer->calib_left > 0) {
        if (now_us - peer->touch_us > PROX_CALIB_TIMEOUT_US) {
            peer->calib_left = 0; /* pulled apart before it finished */
        } else if (!either) {
            peer->calib_sum += (float)rssi;
            peer->calib_n++;
            if (--peer->calib_left == 0) {
                const float at_contact = peer->calib_sum / (float)peer->calib_n;
                p->rssi_1m = at_contact + 10.0f * p->exponent * log10f(PROX_CONTACT_M);
                event = PROX_CALIBRATED;
            }
        }
    }
    return event;
}

prox_peer_t *proximity_bump(proximity_t *p, int64_t now_us)
{
    p->bump_us = now_us;
    for (int i = 0; i < PROX_PEERS; i++) {
        prox_peer_t *peer = &p->peers[i];
        if (peer->used && close_in_time(peer->bump_us, now_us)) {
            touch(p, peer, now_us);
            return peer;
        }
    }
    return NULL;
}

bool proximity_present(const prox_peer_t *peer, int64_t now_us)
{
    return peer->used && peer->primed && now_us - peer->seen_us < PROX_GONE_US;
}

float proximity_distance(const proximity_t *p, float rssi)
{
    return powf(10.0f, (p->rssi_1m - rssi) / (10.0f * p->exponent));
}
