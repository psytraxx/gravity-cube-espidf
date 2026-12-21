/* Messages between cubes, sent over ESP-NOW (main/link.c).
 *
 * A message starts with the tag "GC", a version and a type.
 *
 *   LINK_HUE     the sender changed to this hue, or to the sound preset
 *                (a double tap)
 *   LINK_KNOCK   the sender was knocked: its jolt and gravity
 *   LINK_PORTAL  fluid and state between two cubes, laid out in portal.c
 *
 * Hues and knocks are broadcast: a sequence number and the payload follow,
 * and any cube in range on the same channel picks them up. Broadcasts are
 * not acknowledged, so each one goes out a few times with the same
 * sequence number, and the receiver drops the repeats. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINK_MSG_SIZE   8
#define LINK_KNOCK_SIZE 12
#define LINK_VERSION    1

typedef enum {
    LINK_NONE = 0,
    LINK_HUE = 1,
    LINK_KNOCK = 2,
    LINK_PORTAL = 3,
} link_type_t;

typedef struct {
    link_type_t type;
    uint16_t seq;   /* the same for every repeat of one message */
    uint16_t value; /* LINK_HUE: hue in degrees, 0..359, or PRESET_SOUND_HUE */
} link_msg_t;

/* The type of a packet, LINK_NONE for anything that is not one of ours. */
link_type_t link_type(const uint8_t *buf, size_t len);

/* Writes `m` to `buf` (at least LINK_MSG_SIZE bytes); returns the length. */
size_t link_encode(const link_msg_t *m, uint8_t buf[LINK_MSG_SIZE]);

/* Reads a message; false for anything that is not one of ours. */
bool link_decode(const uint8_t *buf, size_t len, link_msg_t *m);

/* A knock, in the six bytes of portal_knock_t (portal.h). */
size_t link_encode_knock(uint16_t seq, const int8_t knock[6], uint8_t buf[LINK_KNOCK_SIZE]);
bool link_decode_knock(const uint8_t *buf, size_t len, uint16_t *seq, int8_t knock[6]);

/* Drops repeats: remembers the last sequence number per sender. */
typedef struct {
    bool seen;
    uint8_t mac[6];
    uint16_t seq;
} link_last_t;

#define LINK_SENDERS 4

typedef struct {
    link_last_t from[LINK_SENDERS];
    int next; /* slot reused when a fifth sender turns up */
} link_dedup_t;

void link_dedup_init(link_dedup_t *d);

/* True the first time a sender's sequence number turns up. A sender that
 * restarts begins at a random number, so it is not mistaken for a repeat. */
bool link_dedup_is_new(link_dedup_t *d, const uint8_t mac[6], uint16_t seq);
