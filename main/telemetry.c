#include "telemetry.h"

#include <stdio.h>

#include "freertos/FreeRTOS.h"

/* Written by the main loop on core 0, read by the web server on core 1. */
static telemetry_t s_ring[TELEMETRY_FRAMES];
static uint32_t s_last; /* number of the newest record; they start at 1 */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

void telemetry_add(telemetry_t *t)
{
    taskENTER_CRITICAL(&s_lock);
    t->seq = ++s_last;
    s_ring[t->seq % TELEMETRY_FRAMES] = *t;
    taskEXIT_CRITICAL(&s_lock);
}

bool telemetry_next(uint32_t after, telemetry_t *t)
{
    taskENTER_CRITICAL(&s_lock);
    const uint32_t oldest = s_last > TELEMETRY_FRAMES ? s_last - TELEMETRY_FRAMES + 1 : 1;
    const uint32_t seq = after + 1 > oldest ? after + 1 : oldest;
    const bool found = seq <= s_last;
    if (found) {
        *t = s_ring[seq % TELEMETRY_FRAMES];
    }
    taskEXIT_CRITICAL(&s_lock);
    return found;
}

size_t telemetry_format(const telemetry_t *t, char *buf, size_t size)
{
    const int n = snprintf(
        buf, size,
        "%lu,%lu,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%u,%u,%d,%d,%u,%u,%d,%u,%u,%u,%u,%u,%u,%d,%u,"
        "%u\n",
        (unsigned long)t->seq, (unsigned long)t->ms, t->accel[0], t->accel[1], t->accel[2],
        t->gravity[0], t->gravity[1], t->gravity[2], t->gyro[0], t->gyro[1], t->gyro[2], t->jump,
        t->jolt[0], t->jolt[1], t->jolt[2], t->flags, t->state, t->face, t->agree, t->open,
        t->packets, t->rssi, t->batch, t->particles, t->guests, t->physics_us, t->frame_us, t->hue,
        t->bass_db, t->bass, t->beat);
    return n < 0 ? 0 : (size_t)n < size ? (size_t)n : size - 1;
}
