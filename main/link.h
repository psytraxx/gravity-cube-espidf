#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Cube-to-cube link over ESP-NOW.
 *
 * Every cube broadcasts on its Wi-Fi channel and listens for the others,
 * with no pairing: a double tap on one cube sends its new hue, and every
 * other cube in range on the same channel takes it up. With Wi-Fi set up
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

/* A hue from another cube, if one came in since the last call; `rssi` is
 * its received signal strength in dBm. */
bool link_poll_hue(uint32_t *hue, int *rssi);
