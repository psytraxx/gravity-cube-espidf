#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One record per frame, kept for the last TELEMETRY_FRAMES frames, for
 * GET /telemetry (ota.c). tools/telemetry.py records it. Units are in the
 * column names of TELEMETRY_COLUMNS. */
#define TELEMETRY_FRAMES 400

enum {
    TELEMETRY_IMU = 0x01,    /* the motion sensor answers */
    TELEMETRY_MOVING = 0x02, /* this cube is being moved */
    TELEMETRY_STILL = 0x04,  /* this cube lies still */
    TELEMETRY_KNOCK = 0x08,  /* knocked; `jolt` says where */
    TELEMETRY_HEARD = 0x10,  /* another cube broadcast a knock */
    TELEMETRY_DOUBLE_TAP = 0x20,
    TELEMETRY_LEADER = 0x40, /* leads the portal */
    TELEMETRY_SORTING = 0x80,
};

typedef struct {
    uint32_t seq, ms;
    int16_t accel[3], gravity[3], gyro[3]; /* mg, mg, mrad/s */
    int16_t jump;                          /* largest jump in two samples, mg */
    int16_t jolt[3];                       /* of a knock, mg */
    uint8_t flags;
    uint8_t state;   /* portal_state_t */
    int8_t face;     /* portal face, -1 for none */
    int8_t agree;    /* cosine between both cubes' gravity, percent */
    uint8_t open;    /* open cells of the face */
    uint8_t packets; /* portal packets that came in */
    int8_t rssi;     /* of the last one, dBm */
    uint8_t batch;   /* particles on their way out */
    uint16_t particles, guests;
    uint16_t physics_us, frame_us;
    uint16_t hue;
    int8_t bass_db; /* sound preset: level, dB */
    uint8_t bass;   /* against the loudest lately, percent */
    uint8_t beat;   /* strength of a beat in percent, plus 1; 0: none */
} telemetry_t;

#define TELEMETRY_COLUMNS                                                                          \
    "seq,ms,ax_mg,ay_mg,az_mg,gx_mg,gy_mg,gz_mg,rx_mrad,ry_mrad,rz_mrad,jump_mg,jx_mg,jy_mg,"      \
    "jz_mg,flags,state,face,agree_pct,open,packets,rssi,batch,particles,guests,physics_us,"        \
    "frame_us,hue,bass_db,bass_pct,beat\n"

/* Keeps a record and numbers it. Main loop only. */
void telemetry_add(telemetry_t *t);

/* The first record with a number above `after`; false if there is none. */
bool telemetry_next(uint32_t after, telemetry_t *t);

/* Writes a record as a line of CSV; returns its length. */
size_t telemetry_format(const telemetry_t *t, char *buf, size_t size);
