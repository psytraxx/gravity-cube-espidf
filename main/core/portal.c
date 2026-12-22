#include "portal.h"

#include <string.h>

#include "link_msg.h"

/* Knocks this close together are the two cubes hitting each other: a frame
 * or two, and the time on air. */
#define KNOCK_WINDOW_MS 100
/* The follower joins a portal only this soon after its own knock. */
#define JOIN_WINDOW_MS 500
/* Silence after which the other cube counts as out of reach. */
#define SILENCE_MS 1000
/* Gravity differing by more than 30 degrees for this long, or one cube
 * moving and the other still: no longer held together. */
#define AGREE_COS 0.866f
#define APART_MS  1000
#define ALONE_MS  600
/* Packets go on this long after closing, so the last batch gets its
 * acknowledgement. */
#define CLOSING_MS 500
/* Give up on sorting after this long. */
#define SORT_MS 10000

/* Sort alone if the other cube has been silent for this long. */
#define ANSWER_MS 3000

/* How well two jolts and gravities must fit a pair of faces: the cosines
 * between each jolt and its face, added up, and the one between the
 * gravities. The jolts are a rough guess, which pair.h corrects. Two cubes
 * jolted the same way, through the table they stand on, score about 0. */
#define JOLTS_COS   0.9f
#define GRAVITY_COS 0.85f

/* Particle encoding: positions on the face in 1/32 cell, depth beyond it in
 * 1/256, velocity in 1/127 cell per step, tint in 1/3 degree. */
#define POS_SCALE   32.0f
#define DEPTH_SCALE 256.0f
#define TINT_SCALE  3.0f
#define DIR_SCALE   100.0f

#define FLAG_SORTED  0x01
#define FLAG_CLOSING 0x02
#define FLAG_MOVING  0x04
#define FLAG_STILL   0x08

static void pack_dir(vec3_t v, int8_t out[3])
{
    const float len = v3_len(v);
    const vec3_t n = v3_scale(v, len > 0.0f ? DIR_SCALE / len : 0.0f);
    out[0] = (int8_t)lrintf(n.x);
    out[1] = (int8_t)lrintf(n.y);
    out[2] = (int8_t)lrintf(n.z);
}

static vec3_t unpack_dir(const int8_t in[3])
{
    return v3(in[0] / DIR_SCALE, in[1] / DIR_SCALE, in[2] / DIR_SCALE);
}

/* The leader's face and turn that fit both knocks best. With one cube on
 * top of the other, gravity does not tell the four turns about the
 * vertical apart; the first one is as good as any. */
static bool fit(const portal_knock_t *leader, const portal_knock_t *follower, int *face,
                uint8_t *number)
{
    const vec3_t jl = unpack_dir(leader->jolt), gl = unpack_dir(leader->gravity);
    const vec3_t jf = unpack_dir(follower->jolt), gf = unpack_dir(follower->gravity);
    float best = 0.0f;
    for (int i = 0; i < TURNS; i++) {
        turn_t t;
        if (!turn_number(i, &t)) {
            continue;
        }
        const float g = cosine(turn(&t, gl), gf);
        if (g < GRAVITY_COS) {
            continue;
        }
        for (int a = 0; a < 6; a++) {
            const float l = cosine(jl, face_normal(a));
            const float f = -cosine(jf, turn(&t, face_normal(a)));
            if (l + f > JOLTS_COS && l + f + g > best + 1e-4f) {
                best = l + f + g;
                *face = a;
                *number = (uint8_t)i;
            }
        }
    }
    return best > 0.0f;
}

/* --- States --- */

void portal_init(portal_t *p, const uint8_t mac[6])
{
    memset(p, 0, sizeof *p);
    memcpy(p->me, mac, 6);
    p->my_knock_ms = p->their_knock_ms = INT64_MIN / 2;
}

/* The touching faces and the turn between the cubes. */
static void set_geometry(portal_t *p, int leader_face, uint8_t number)
{
    turn_t to_follower;
    turn_number(number, &to_follower);
    p->turn = number;
    p->leader_face = leader_face;
    if (p->leader) {
        p->face = leader_face;
        p->to_me = turn_back(&to_follower);
    } else {
        p->face = face_across(&to_follower, leader_face);
        p->to_me = to_follower;
    }
}

static void open_portal(portal_t *p, const uint8_t peer[6], uint16_t session, int leader_face,
                        uint8_t number, int64_t now_ms)
{
    memcpy(p->peer, peer, 6);
    p->state = PORTAL_OPEN;
    p->leader = memcmp(p->me, peer, 6) < 0;
    p->session = session;
    set_geometry(p, leader_face, number);
    pair_init(&p->pair);
    p->since_ms = p->heard_ms = p->level_ms = p->together_ms = now_ms;
    p->their_moving = p->their_still = false;
    p->agree = 1.0f;
    p->heard = p->fresh = false;
    p->their_free = 0;
    p->their_sorted = p->their_closing = false;
    p->batch_n = 0;
    p->batch_seq = p->taken_seq = 0;
    p->sort_id = 0;
    p->sorting = p->restore = p->parted = false;
}

static bool mixed(const fluid_t *f)
{
    return f->n != FLUID_PARTICLES || fluid_guest_count(f) > 0;
}

static void shut(portal_t *p, fluid_t *f)
{
    /* Whatever is still here never arrived, as far as this cube knows. */
    for (int i = 0; i < p->batch_n; i++) {
        fluid_add(f, p->batch[i]);
    }
    for (int i = 0; i < f->n_out; i++) {
        fluid_add(f, f->out[i]);
    }
    p->batch_n = f->n_out = 0;
    p->state = PORTAL_APART;
    f->face = FLUID_NO_FACE;
    f->sort = false;
    /* A sort ends with each cube as it started, whatever the other cube
     * could not send back. */
    if ((p->sorting || p->restore) && mixed(f)) {
        fluid_init(f);
        fluid_populate(f, FLUID_PARTICLES);
    }
    p->sorting = p->restore = false;
}

/* Free for a new portal: there is none, or its other cube is out of reach,
 * perhaps because it restarted. */
static bool available(const portal_t *p, int64_t now_ms)
{
    return p->state == PORTAL_APART || now_ms - p->heard_ms > SILENCE_MS;
}

static void match_knocks(portal_t *p, fluid_t *f, uint16_t random, int64_t now_ms)
{
    const int64_t gap = p->my_knock_ms - p->their_knock_ms;
    if (!available(p, now_ms) || gap > KNOCK_WINDOW_MS || gap < -KNOCK_WINDOW_MS ||
        memcmp(p->me, p->their_mac, 6) > 0) {
        return; /* the follower waits for the leader's packet */
    }
    int face = 0;
    uint8_t number = 0;
    if (fit(&p->my_knock, &p->their_knock, &face, &number)) {
        shut(p, f);
        open_portal(p, p->their_mac, random, face, number, now_ms);
    }
}

void portal_knocked(portal_t *p, fluid_t *f, vec3_t jolt, vec3_t gravity, uint16_t random, int64_t now_ms,
                    portal_knock_t *k)
{
    pack_dir(jolt, k->jolt);
    pack_dir(gravity, k->gravity);
    p->my_knock = *k;
    p->my_knock_ms = now_ms;
    match_knocks(p, f, random, now_ms);
}

void portal_heard_knock(portal_t *p, fluid_t *f, const uint8_t mac[6], const portal_knock_t *k, uint16_t random,
                        int64_t now_ms)
{
    p->their_knock = *k;
    p->their_knock_ms = now_ms;
    memcpy(p->their_mac, mac, 6);
    match_knocks(p, f, random, now_ms);
}

void portal_set_motion(portal_t *p, bool moving, bool still, vec3_t accel, vec3_t rate)
{
    p->moving = moving;
    p->still = still;
    p->accel = accel;
    p->rate = rate;
}

static void start_sort(portal_t *p, int64_t now_ms)
{
    p->sorting = true;
    p->their_sorted = false;
    p->sort_ms = now_ms;
}

void portal_sort(portal_t *p, int64_t now_ms)
{
    if (p->state == PORTAL_OPEN && !p->sorting) {
        p->sort_id++;
        start_sort(p, now_ms);
    }
}

static void start_closing(portal_t *p, int64_t now_ms)
{
    p->state = PORTAL_CLOSING;
    p->since_ms = now_ms;
    p->restore = p->restore || p->sorting;
    p->sorting = false;
}

/* The leader learns from the two cubes' motion how they really touch. */
static void correct_geometry(portal_t *p, int64_t now_ms)
{
    uint8_t number = p->turn;
    int face = p->face;
    if (pair_update(&p->pair, p->accel, p->rate, p->gravity, p->their_accel, p->their_gravity,
                    now_ms, &number, &face)) {
        set_geometry(p, face, number);
        p->level_ms = now_ms;
    }
}

/* The free cells the other cube reported, which are numbered along its own
 * axes, as cells of this cube's face. */
static uint64_t free_cells_here(const portal_t *p)
{
    const turn_t to_them = turn_back(&p->to_me);
    const int theirs = face_across(&to_them, p->face) / 2, mine = p->face / 2;
    const float middle = (CUBE_SIZE - 1) / 2.0f;
    uint64_t cells = 0;
    for (int v = 0; v < CUBE_SIZE; v++) {
        for (int u = 0; u < CUBE_SIZE; u++) {
            if (!(p->their_free & FLUID_FACE_CELL(u, v))) {
                continue;
            }
            float in[3] = {0.0f, 0.0f, 0.0f};
            in[theirs == 0 ? 1 : 0] = (float)u - middle;
            in[theirs == 2 ? 1 : 2] = (float)v - middle;
            const vec3_t c = turn(&p->to_me, v3(in[0], in[1], in[2]));
            const float out[3] = {c.x, c.y, c.z};
            cells |= FLUID_FACE_CELL((int)(out[mine == 0 ? 1 : 0] + middle),
                                     (int)(out[mine == 2 ? 1 : 2] + middle));
        }
    }
    return cells;
}

void portal_update(portal_t *p, fluid_t *f, vec3_t gravity, int64_t now_ms)
{
    p->gravity = gravity;
    if (p->state == PORTAL_APART) {
        return;
    }
    const int64_t silent_ms = now_ms - p->heard_ms;
    if (silent_ms > (p->state == PORTAL_CLOSING ? SILENCE_MS : ANSWER_MS) &&
        (p->state == PORTAL_CLOSING || p->sorting)) {
        shut(p, f);
        return;
    }

    if (p->fresh && p->leader && !p->parted && p->state == PORTAL_OPEN && !p->sorting) {
        correct_geometry(p, now_ms);
    }
    p->fresh = false;
    if (p->heard) {
        p->agree = cosine(turn(&p->to_me, p->their_gravity), gravity);
    }
    if (p->agree > AGREE_COS) {
        p->level_ms = now_ms;
    }
    if (!(p->moving && p->their_still) && !(p->still && p->their_moving)) {
        p->together_ms = now_ms;
    }
    if (now_ms - p->level_ms > APART_MS || now_ms - p->together_ms > ALONE_MS) {
        p->parted = true;
    }
    if (p->state == PORTAL_OPEN && p->sorting) {
        const bool sorted =
            p->their_sorted && fluid_guest_count(f) == 0 && f->n_out == 0 && p->batch_n == 0;
        if (sorted || now_ms - p->sort_ms > SORT_MS) {
            start_closing(p, now_ms);
        }
    }
    if (p->state == PORTAL_OPEN && p->their_closing) {
        /* It only closes after a sort, so this cube is done too. */
        p->restore = true;
        start_closing(p, now_ms);
    }
    if (p->state == PORTAL_CLOSING) {
        f->face = FLUID_NO_FACE;
        f->sort = false;
        if (now_ms - p->since_ms > CLOSING_MS && p->batch_n == 0 && f->n_out == 0) {
            shut(p, f);
        }
        return;
    }

    f->face = p->face;
    f->sort = p->sorting;
    /* Out of reach, the face is a wall until the other cube is heard again;
     * the batch on its way waits. */
    f->open = silent_ms > SILENCE_MS ? 0 : free_cells_here(p);
}

/* --- Packets ---
 *
 *  0 'G' 'C' version, 3 LINK_PORTAL,
 *  4 session (2), 6 sender's face, 7 turn number, 8 flags, 9 sort id,
 * 10 hue (2), 12 gravity (3), 15 free cells (8), 23 batch number,
 * 24 last batch taken in, 25 particles, 26 acceleration in mg (6), 32 the particles:
 *    u, v, depth, velocity (3), tint, guest */

static uint8_t clamp_u8(float v)
{
    return (uint8_t)lrintf(clampf(v, 0.0f, 255.0f));
}

static int8_t clamp_i8(float v)
{
    return (int8_t)lrintf(clampf(v, -127.0f, 127.0f));
}

static void pack_particle(const particle_t *q, int face, uint8_t *out)
{
    const int a = face / 2;
    const float pos[3] = {q->pos.x, q->pos.y, q->pos.z};
    out[0] = clamp_u8(pos[a == 0 ? 1 : 0] * POS_SCALE);
    out[1] = clamp_u8(pos[a == 2 ? 1 : 2] * POS_SCALE);
    out[2] = clamp_u8((face & 1 ? pos[a] - CUBE_SIZE : -pos[a]) * DEPTH_SCALE);
    out[3] = (uint8_t)clamp_i8(q->vel.x * 127.0f);
    out[4] = (uint8_t)clamp_i8(q->vel.y * 127.0f);
    out[5] = (uint8_t)clamp_i8(q->vel.z * 127.0f);
    out[6] = (uint8_t)clamp_i8(q->tint * TINT_SCALE);
    out[7] = q->guest;
}

/* A particle of the other cube, in this cube's axes. What was a guest
 * there belongs here, and the other way round. */
static particle_t unpack_particle(const portal_t *p, const uint8_t *in)
{
    const vec3_t mine = v3_scale(face_normal(p->face), -1.0f);
    const turn_t to_them = turn_back(&p->to_me);
    const int face = face_of(turn(&to_them, mine)); /* the other cube's face */
    const int a = face / 2;
    float pos[3];
    pos[a == 0 ? 1 : 0] = in[0] / POS_SCALE;
    pos[a == 2 ? 1 : 2] = in[1] / POS_SCALE;
    /* Beyond its face by `depth` is past this cube's face by as much. */
    const float depth = in[2] / DEPTH_SCALE;
    pos[a] = face & 1 ? depth : CUBE_SIZE - depth;
    const vec3_t center = v3(CUBE_SIZE / 2.0f, CUBE_SIZE / 2.0f, CUBE_SIZE / 2.0f);
    const vec3_t vel = v3((int8_t)in[3] / 127.0f, (int8_t)in[4] / 127.0f, (int8_t)in[5] / 127.0f);
    return (particle_t){
        .pos = v3_add(turn(&p->to_me, v3_sub(v3(pos[0], pos[1], pos[2]), center)), center),
        .vel = turn(&p->to_me, vel),
        .tint = (int8_t)in[6] / TINT_SCALE,
        .guest = !in[7],
    };
}

size_t portal_send(portal_t *p, fluid_t *f, uint32_t hue, uint8_t buf[PORTAL_PACKET_MAX])
{
    if (p->state == PORTAL_APART) {
        return 0;
    }
    if (p->batch_n == 0 && f->n_out > 0) {
        p->batch_n = f->n_out < PORTAL_BATCH ? f->n_out : PORTAL_BATCH;
        memcpy(p->batch, f->out, (size_t)p->batch_n * sizeof p->batch[0]);
        f->n_out -= p->batch_n;
        memmove(f->out, f->out + p->batch_n, (size_t)f->n_out * sizeof f->out[0]);
        p->batch_seq++;
    }

    const bool open = p->state == PORTAL_OPEN && !p->sorting;
    const uint64_t free_cells = open ? fluid_free_cells(f, p->face) : 0;
    const bool sorted = fluid_guest_count(f) == 0 && p->batch_n == 0;

    memset(buf, 0, PORTAL_HEADER);
    buf[0] = 'G';
    buf[1] = 'C';
    buf[2] = LINK_VERSION;
    buf[3] = LINK_PORTAL;
    buf[4] = (uint8_t)p->session;
    buf[5] = (uint8_t)(p->session >> 8);
    buf[6] = (uint8_t)p->face;
    buf[7] = p->turn;
    buf[8] =
        (uint8_t)((sorted ? FLAG_SORTED : 0) | (p->state == PORTAL_CLOSING ? FLAG_CLOSING : 0) |
                  (p->moving ? FLAG_MOVING : 0) | (p->still ? FLAG_STILL : 0));
    buf[9] = p->sort_id;
    buf[10] = (uint8_t)hue;
    buf[11] = (uint8_t)(hue >> 8);
    int8_t gravity[3];
    pack_dir(p->gravity, gravity);
    memcpy(buf + 12, gravity, 3);
    for (int i = 0; i < 8; i++) {
        buf[15 + i] = (uint8_t)(free_cells >> (8 * i));
    }
    buf[23] = p->batch_seq;
    buf[24] = p->taken_seq;
    buf[25] = (uint8_t)p->batch_n;
    const float accel[3] = {p->accel.x, p->accel.y, p->accel.z};
    for (int i = 0; i < 3; i++) {
        const int16_t mg = (int16_t)lrintf(clampf(accel[i], -32.0f, 32.0f) * 1000.0f);
        buf[26 + 2 * i] = (uint8_t)mg;
        buf[27 + 2 * i] = (uint8_t)((uint16_t)mg >> 8);
    }
    for (int i = 0; i < p->batch_n; i++) {
        pack_particle(&p->batch[i], p->face, buf + PORTAL_HEADER + i * PORTAL_PARTICLE);
    }
    return PORTAL_HEADER + (size_t)p->batch_n * PORTAL_PARTICLE;
}

void portal_receive(portal_t *p, fluid_t *f, const uint8_t mac[6], const uint8_t *buf, size_t len,
                    uint32_t *hue, int64_t now_ms)
{
    if (len < PORTAL_HEADER || link_type(buf, len) != LINK_PORTAL || buf[25] > PORTAL_BATCH ||
        len != PORTAL_HEADER + (size_t)buf[25] * PORTAL_PARTICLE) {
        return;
    }
    const uint16_t session = (uint16_t)(buf[4] | buf[5] << 8);
    turn_t t;
    if (buf[6] > 5 || buf[7] >= TURNS || !turn_number(buf[7], &t)) {
        return;
    }
    const bool from_leader = memcmp(mac, p->me, 6) < 0;
    /* Right after a knock the peer's new session counts even if it was just
     * heard in the old one: it may have matched the knock a little later. */
    if (session != p->session && (available(p, now_ms) || memcmp(mac, p->peer, 6) == 0)) {
        /* Only the leader, the lower address, opens a portal this way. */
        if (!from_leader || now_ms - p->my_knock_ms > JOIN_WINDOW_MS || (buf[8] & FLAG_CLOSING)) {
            return;
        }
        shut(p, f);
        open_portal(p, mac, session, buf[6], buf[7], now_ms);
    }
    if (p->state == PORTAL_APART) {
        return;
    }
    if (session != p->session || memcmp(mac, p->peer, 6) != 0) {
        return;
    }

    if (!p->leader && (buf[6] != p->leader_face || buf[7] != p->turn)) {
        set_geometry(p, buf[6], buf[7]);
    }
    p->heard = p->fresh = true;
    p->heard_ms = now_ms;
    p->their_closing = buf[8] & FLAG_CLOSING;
    p->their_moving = buf[8] & FLAG_MOVING;
    p->their_still = buf[8] & FLAG_STILL;
    if (!p->leader) {
        *hue = (uint32_t)((buf[10] | buf[11] << 8) + 180) % 360;
    }
    int8_t gravity[3];
    memcpy(gravity, buf + 12, 3);
    p->their_gravity = unpack_dir(gravity);
    float accel[3];
    for (int i = 0; i < 3; i++) {
        accel[i] = (int16_t)(buf[26 + 2 * i] | buf[27 + 2 * i] << 8) / 1000.0f;
    }
    p->their_accel = v3(accel[0], accel[1], accel[2]);
    p->their_free = 0;
    for (int i = 0; i < 8; i++) {
        p->their_free |= (uint64_t)buf[15 + i] << (8 * i);
    }
    if (p->state == PORTAL_OPEN && (int8_t)(buf[9] - p->sort_id) > 0) {
        p->sort_id = buf[9];
        start_sort(p, now_ms);
    }
    /* "No guests" only counts once the other cube knows of this sort. */
    p->their_sorted = buf[9] == p->sort_id && (buf[8] & FLAG_SORTED);

    if (buf[24] == p->batch_seq) {
        p->batch_n = 0;
    }
    /* Without room for all of it, leave the batch unacknowledged: it
     * comes again. */
    if (buf[25] > 0 && buf[23] == (uint8_t)(p->taken_seq + 1) && f->n + buf[25] <= FLUID_CAPACITY) {
        for (int i = 0; i < buf[25]; i++) {
            fluid_add(f, unpack_particle(p, buf + PORTAL_HEADER + i * PORTAL_PARTICLE));
        }
        p->taken_seq = buf[23];
    }
}

const char *portal_face_name(int face)
{
    static const char *const NAMES[6] = {"Left", "Right", "Back", "Front", "Bottom", "Top"};
    return NAMES[face];
}
