/* How far away the other cubes are, from Wi-Fi signal strength (RSSI) and
 * the IMUs of both cubes.
 *
 * RSSI alone is a poor ruler: one reading scatters by several dB, and
 * every 6 dB is a factor of two in distance. The IMUs help it in two ways.
 *
 * - Motion. Every cube broadcasts a beacon ten times a second saying
 *   whether it is moving. While neither cube moves, the distance cannot
 *   change, so the filter averages over many seconds and throws out the
 *   odd fade. When either one moves, the filter follows the new readings
 *   within a fraction of a second.
 * - Touch. Knocking two cubes together jolts both IMUs at the same moment.
 *   The bump is broadcast; a bump from the other cube within
 *   PROX_TOUCH_WINDOW_US of this cube's own is a touch. The cubes are then
 *   a known distance apart (PROX_CONTACT_M), and the RSSI while they stay
 *   together calibrates the signal-to-distance model.
 *
 * The model is the log-distance path loss law:
 *   rssi = rssi_1m - 10 * exponent * log10(distance / 1 m). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "bmi160_decode.h"

/* --- This cube's motion, from its IMU samples. --- */

/* A sample counts as quiet below both limits. */
#define ACTIVITY_GYRO_RAD_S 0.10f /* rotation rate */
#define ACTIVITY_ACCEL_G    0.05f /* acceleration besides gravity */
/* Physics steps without a loud sample before the cube counts as still. */
#define ACTIVITY_QUIET_STEPS 28
/* Acceleration besides gravity that counts as a bump, and the steps after
 * one in which no other bump is reported. */
#define ACTIVITY_BUMP_G      0.8f
#define ACTIVITY_BUMP_STEPS  12

typedef struct {
    int quiet_steps; /* steps since the last loud sample */
    int bump_hold;   /* steps until the next bump can be reported */
    bool moving;
    bool bump; /* this step brought a bump */
} activity_t;

void activity_init(activity_t *a);

/* One physics step's samples. Sets `moving` and `bump`. */
void activity_update(activity_t *a, const imu_sample_t *samples, int n);

/* --- Distance to each other cube, from its beacons. --- */

#define PROX_PEERS 4
#define PROX_CONTACT_M        0.10f   /* antenna to antenna, cubes touching */
#define PROX_TOUCH_WINDOW_US  100000  /* bumps closer than this are one touch */
#define PROX_GONE_US          3000000 /* no beacon for this long: out of range */
#define PROX_CALIB_READINGS   20      /* still readings averaged after a touch */
#define PROX_CALIB_TIMEOUT_US 5000000 /* time to collect them */

/* RSSI filter (a one-dimensional Kalman filter), in dB and seconds. */
#define PROX_NOISE_DB2     16.0f  /* variance of one reading (4 dB) */
#define PROX_DRIFT_STILL   0.01f  /* variance added per second, both still */
#define PROX_DRIFT_MOVING  25.0f  /* variance added per second, either moving */
#define PROX_OUTLIER_SIGMA 3.0f   /* still: readings further out are dropped */
#define PROX_OUTLIERS_MAX  5      /* ...unless this many come in a row */

typedef struct {
    bool used;
    uint8_t mac[6];
    bool primed;
    float rssi; /* filtered, dBm */
    float var;  /* its variance, dB^2 */
    int outliers;
    bool moving;       /* the peer's last beacon said it moves */
    int64_t seen_us;   /* last beacon */
    int64_t bump_us;   /* last bump it reported; 0 for none */
    int calib_left;    /* readings still to collect after a touch */
    float calib_sum;
    int calib_n;
    int64_t touch_us;
} prox_peer_t;

typedef struct {
    prox_peer_t peers[PROX_PEERS];
    int next;           /* slot reused when a fifth cube turns up */
    float rssi_1m;      /* model: RSSI at 1 m, dBm */
    float exponent;     /* model: path loss exponent */
    int64_t bump_us;    /* this cube's last bump; 0 for none */
} proximity_t;

typedef enum {
    PROX_UPDATED,    /* the distance estimate took the reading in */
    PROX_TOUCHED,    /* the reading carried a bump that matched ours */
    PROX_CALIBRATED, /* a touch calibration finished: rssi_1m is new */
} prox_event_t;

void proximity_init(proximity_t *p, float rssi_1m, float exponent);

/* A beacon from `mac` with its RSSI and flags, received at `now_us`.
 * `moving` is this cube's own state. Sets `*peer` to the sender. */
prox_event_t proximity_beacon(proximity_t *p, const uint8_t mac[6], int rssi, bool peer_moving,
                              bool peer_bump, bool moving, int64_t now_us, prox_peer_t **peer);

/* This cube bumped into something at `now_us`. Returns the cube it
 * touched, if that one reported a bump at the same time, else NULL. */
prox_peer_t *proximity_bump(proximity_t *p, int64_t now_us);

/* True while beacons keep coming from `peer`. */
bool proximity_present(const prox_peer_t *peer, int64_t now_us);

/* Distance in metres for an RSSI, by the current model. */
float proximity_distance(const proximity_t *p, float rssi);
