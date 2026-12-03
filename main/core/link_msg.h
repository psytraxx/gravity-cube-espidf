/* Messages between cubes, sent over ESP-NOW (main/link.c).
 *
 * A message is LINK_MSG_SIZE bytes: the tag "GC", a version, a type, a
 * sequence number and the payload. Every cube broadcasts; any cube in range
 * on the same channel picks the message up. Broadcasts are not
 * acknowledged, so each one goes out a few times with the same sequence
 * number, and the receiver drops the repeats.
 *
 *   LINK_HUE     the sender's fluid changed to this hue (a double tap)
 *   LINK_BEACON  ten times a second: the sender is here, and whether it
 *                moves or just bumped into something (LINK_MOVING,
 *                LINK_BUMP); its RSSI is a distance reading */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINK_MSG_SIZE 8
#define LINK_VERSION  1

typedef enum {
    LINK_HUE = 1,
    LINK_BEACON = 2,
} link_type_t;

/* LINK_BEACON flags */
#define LINK_MOVING 0x1
#define LINK_BUMP   0x2

typedef struct {
    link_type_t type;
    uint16_t seq;   /* the same for every repeat of one message */
    uint16_t value; /* LINK_HUE: hue in degrees, 0..359; LINK_BEACON: flags */
} link_msg_t;

/* Writes `m` to `buf` (at least LINK_MSG_SIZE bytes); returns the length. */
size_t link_encode(const link_msg_t *m, uint8_t buf[LINK_MSG_SIZE]);

/* Reads a message; false for anything that is not one of ours. */
bool link_decode(const uint8_t *buf, size_t len, link_msg_t *m);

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
