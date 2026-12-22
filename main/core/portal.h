/* A portal between two cubes: the faces they touch with become one
 * opening, and fluid flows from cube to cube.
 *
 * Opening. Knocking the cubes together jolts both at once. Each cube
 * broadcasts its jolt and its gravity; the leader (the lower MAC address)
 * works out from the two which faces touch and how the cubes are turned
 * against each other, and tells the other, the follower. One knock is only
 * a guess: as long as the cubes are held together the leader compares how
 * both move (pair.h), and corrects the faces and the turn.
 *
 * Open. Every frame each cube sends the other a packet: the cells along
 * its face with room for fluid, its gravity, and a batch of particles that
 * left through the face. A batch is repeated until the other cube
 * acknowledges it and is taken in only once, so lost packets lose and
 * double no fluid. Fluid only leaves where the other cube has room;
 * elsewhere the face stays a wall, so fluid at the same level in both
 * cubes rests.
 *
 * The portal stays open wherever the cubes go, until a sort. Out of radio
 * reach the face is a wall, and the flow goes on once they are back.
 *
 * Sorting. Every particle knows whether it is a guest. portal_sort sends
 * the guests of both cubes home, and closes the portal once they are there;
 * the next knock opens it again. Each cube ends up as it started: with
 * FLUID_PARTICLES of its own. What the other cube could not send back, it
 * fills up itself.
 *
 * No ESP-IDF here: the caller moves the packets and tells the time. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fluid.h"
#include "pair.h"
#include "turn.h"

/* Particles per packet, and packet sizes. */
#define PORTAL_BATCH      96
#define PORTAL_HEADER     32
#define PORTAL_PARTICLE   8
#define PORTAL_PACKET_MAX (PORTAL_HEADER + PORTAL_BATCH * PORTAL_PARTICLE)

/* A knock as both cubes see it: directions scaled to a length of 100. */
#define PORTAL_KNOCK_SIZE 6
typedef struct {
    int8_t jolt[3];
    int8_t gravity[3];
} portal_knock_t;

typedef enum {
    PORTAL_APART,
    PORTAL_OPEN,
    PORTAL_CLOSING, /* shut; the last batches are still on their way */
} portal_state_t;

typedef struct {
    uint8_t me[6], peer[6];
    portal_state_t state;
    bool leader;
    uint16_t session;
    int face;     /* this cube's touching face, as in fluid.h */
    int leader_face;
    uint8_t turn; /* turn number, leader's axes to follower's */
    turn_t to_me; /* the other cube's axes to this one's */
    int64_t since_ms, heard_ms; /* in this state; last packet */

    /* Last knock of this cube, and of another. */
    portal_knock_t my_knock, their_knock;
    int64_t my_knock_ms, their_knock_ms;
    uint8_t their_mac[6];

    /* From the other cube's last packet. */
    bool heard, fresh; /* ever in this portal, and since the last update */
    uint64_t their_free; /* cells of its face, along its own axes */
    vec3_t their_gravity, their_accel; /* in its own axes */
    bool their_sorted, their_closing;

    vec3_t gravity, accel, rate;
    pair_t pair;
    int64_t level_ms; /* when both gravities last agreed */
    float agree;      /* cosine between both gravities */
    bool moving, still, their_moving, their_still;
    int64_t together_ms; /* when it last was not one moving, one still */
    bool parted;         /* they have been moved apart since it opened */

    /* The batch on its way, and the last one taken in. */
    particle_t batch[PORTAL_BATCH];
    int batch_n;
    uint8_t batch_seq, taken_seq;

    uint8_t sort_id;
    bool sorting;
    bool restore; /* a sort ended: put right what is missing once closed */
    int64_t sort_ms;
} portal_t;

void portal_init(portal_t *p, const uint8_t mac[6]);

/* This cube was knocked. Fills in `k` to broadcast. `random` numbers the
 * session if this opens a portal. */
void portal_knocked(portal_t *p, fluid_t *f, vec3_t jolt, vec3_t gravity, uint16_t random, int64_t now_ms,
                    portal_knock_t *k);

/* Another cube broadcast a knock. */
void portal_heard_knock(portal_t *p, fluid_t *f, const uint8_t mac[6], const portal_knock_t *k, uint16_t random,
                        int64_t now_ms);

/* A packet from another cube: takes its particles into the fluid. The
 * follower takes over the colour opposite the leader's in `hue`. */
void portal_receive(portal_t *p, fluid_t *f, const uint8_t mac[6], const uint8_t *buf, size_t len,
                    uint32_t *hue, int64_t now_ms);

/* Once a frame before fluid_step: opens or shuts the face. */
void portal_update(portal_t *p, fluid_t *f, vec3_t gravity, int64_t now_ms);

/* Once a frame after fluid_step: the packet for p->peer. Returns its
 * length, 0 if there is none to send. */
size_t portal_send(portal_t *p, fluid_t *f, uint32_t hue, uint8_t buf[PORTAL_PACKET_MAX]);

/* How this cube moves, for the next packets: clearly moved about, lying
 * still, or neither; its mean acceleration over the last frame in g, and
 * its rotation rate in rad/s. */
void portal_set_motion(portal_t *p, bool moving, bool still, vec3_t accel, vec3_t rate);

/* Send every guest home, in both cubes, then close the portal. */
void portal_sort(portal_t *p, int64_t now_ms);

/* "Left", "Back", ... for a face number as in fluid.h. */
const char *portal_face_name(int face);
