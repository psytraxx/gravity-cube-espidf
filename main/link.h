#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "link_msg.h"

/* Cube-to-cube link over ESP-NOW.
 *
 * Every cube broadcasts on its Wi-Fi channel and listens for the others,
 * with no pairing: a double tap on one cube sends its new hue, and every
 * other cube in range on the same channel takes it up. Beacons ten times a
 * second carry each cube's motion, and their signal strength tells the
 * others how far away it is (core/proximity.h). With Wi-Fi set up
 * the cubes use the network's channel; without it, the channel set in
 * menuconfig. Messages are in core/link_msg.h.
 *
 * The radio and its callbacks run on core 1 (ota.c starts the link once
 * the radio is up); the main loop on core 0 sends and polls. Both are
 * safe to call before the link is up: they do nothing. */

/* Brings ESP-NOW up on the running Wi-Fi interface. Called from ota.c. */
void link_start(void);

/* Tells the other cubes this cube's new hue. */
void link_send_hue(uint32_t hue);

/* Tells the other cubes this cube is here, whether it moves, and whether
 * it just bumped into something. */
void link_send_beacon(bool moving, bool bump);

/* A message from another cube. */
typedef struct {
    link_type_t type;
    uint16_t value;  /* as in link_msg_t */
    int rssi;        /* received signal strength, dBm */
    uint8_t mac[6];  /* the sender */
    int64_t time_us; /* arrival, esp_timer time */
} link_event_t;

/* The next message from another cube, if one came in. */
bool link_poll(link_event_t *e);
