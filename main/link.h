#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "link_msg.h"
#include "portal.h"

/* Cube-to-cube link over ESP-NOW.
 *
 * Every cube broadcasts on its Wi-Fi channel and listens for the others,
 * with no pairing: a double tap on one cube sends its new preset, and every
 * other cube in range on the same channel takes it up. Knocks are broadcast
 * too, and two cubes that knocked together send each other their fluid
 * (core/portal.h). With Wi-Fi set up the cubes use the network's channel;
 * without it, the channel set in menuconfig. Messages are in
 * core/link_msg.h.
 *
 * The radio and its callbacks run on core 1 (ota.c starts the link once
 * the radio is up); the main loop on core 0 sends and polls. Both are
 * safe to call before the link is up: they do nothing. */

/* Brings ESP-NOW up on the running Wi-Fi interface. Called from ota.c. */
void link_start(void);

/* Tells the other cubes this cube's new hue, or PRESET_SOUND_HUE. */
void link_send_hue(uint32_t hue);

/* Tells the other cubes this cube was knocked (portal_knock_t). */
void link_send_knock(const int8_t knock[6]);

/* Sends a portal packet to one cube. */
void link_send_portal(const uint8_t mac[6], const uint8_t *buf, size_t len);

/* A message from another cube. */
typedef struct {
    link_type_t type;
    uint8_t mac[6];
    int rssi;                          /* received signal strength, dBm */
    uint16_t value;                    /* LINK_HUE: the hue */
    int8_t knock[6];                   /* LINK_KNOCK: a portal_knock_t */
    uint8_t packet[PORTAL_PACKET_MAX]; /* LINK_PORTAL */
    size_t len;
} link_event_t;

/* The next message from another cube, if one came in. */
bool link_poll(link_event_t *e);
