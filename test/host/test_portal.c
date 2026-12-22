/* Two whole cubes side by side, with a radio between them that loses
 * packets. World axes are cube A's; cube B is turned against it. */
#include <stdlib.h>
#include <string.h>

#include "portal.h"
#include "unity.h"

#define FRAME_MS 18
#define TOTAL    (2 * FLUID_PARTICLES)

static const vec3_t DOWN = {0.0f, 0.0f, -1.0f};

typedef struct {
    fluid_t f;
    portal_t p;
    uint32_t hue;
    uint8_t air[PORTAL_PACKET_MAX]; /* its packet on the way */
    size_t air_len;
} cube_t;

static cube_t a, b;
static int64_t now;
static int loss; /* percent of packets lost */
static int roll; /* quarter turns of B about the line between the cubes */

/* B is turned by 90 degrees: its y axis is A's -x axis. So A's Right face
 * meets B's Front. It stands upright unless rolled. */
static vec3_t to_b(vec3_t v)
{
    for (int i = 0; i < roll; i++) {
        v = v3(v.x, v.z, -v.y);
    }
    return v3(v.y, -v.x, v.z);
}

static const uint8_t MAC_A[6] = {1, 1, 1, 1, 1, 1};
static const uint8_t MAC_B[6] = {2, 2, 2, 2, 2, 2};

static void cube_init(cube_t *c, const uint8_t mac[6])
{
    memset(c, 0, sizeof *c);
    fluid_init(&c->f);
    fluid_populate(&c->f, FLUID_PARTICLES);
    portal_init(&c->p, mac);
    c->hue = 120;
}

void setUp(void)
{
    srand(1);
    now = 100000;
    loss = 0;
    roll = 0;
    cube_init(&a, MAC_A);
    cube_init(&b, MAC_B);
}

void tearDown(void) {}

static void deliver(cube_t *from, const uint8_t mac[6], cube_t *to)
{
    if (from->air_len > 0 && rand() % 100 >= loss) {
        portal_receive(&to->p, &to->f, mac, from->air, from->air_len, &to->hue, now);
    }
}

static void cube_step(cube_t *c, vec3_t gravity)
{
    portal_update(&c->p, &c->f, gravity, now);
    fluid_step(&c->f, gravity);
    c->air_len = portal_send(&c->p, &c->f, c->hue, c->air);
}

/* Each cube's gravity, in world axes. */
static void run_apart(int steps, vec3_t ga, vec3_t gb)
{
    for (int i = 0; i < steps; i++) {
        now += FRAME_MS;
        deliver(&a, MAC_A, &b);
        deliver(&b, MAC_B, &a);
        cube_step(&a, ga);
        cube_step(&b, to_b(gb));
    }
}

static void run(int steps, vec3_t gravity)
{
    run_apart(steps, gravity, gravity);
}

/* A's Right face hits B. */
static void knock(void)
{
    static uint16_t session = 77;
    session++;
    portal_knock_t ka, kb;
    portal_knocked(&a.p, &a.f, v3(3.0f, 0.5f, -0.3f), DOWN, session, now, &ka);
    portal_knocked(&b.p, &b.f, to_b(v3(-2.0f, 0.2f, 0.4f)), to_b(DOWN), 88, now + 20, &kb);
    portal_heard_knock(&b.p, &b.f, MAC_A, &ka, 88, now + 25);
    portal_heard_knock(&a.p, &a.f, MAC_B, &kb, session, now + 25);
}

/* Fluid in both cubes and on the way. A batch that has arrived counts once. */
static int total(void)
{
    const bool a_there = a.p.batch_n > 0 && b.p.taken_seq == a.p.batch_seq;
    const bool b_there = b.p.batch_n > 0 && a.p.taken_seq == b.p.batch_seq;
    return a.f.n + a.f.n_out + (a_there ? 0 : a.p.batch_n) + b.f.n + b.f.n_out +
           (b_there ? 0 : b.p.batch_n);
}

static void test_knock_opens_the_touching_faces(void)
{
    knock();
    run(3, DOWN);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, b.p.state);
    TEST_ASSERT_EQUAL_STRING("Right", portal_face_name(a.p.face));
    TEST_ASSERT_EQUAL_STRING("Front", portal_face_name(b.p.face));
    /* Both know how the other is turned. */
    TEST_ASSERT_EQUAL(120, a.hue);
    TEST_ASSERT_EQUAL(300, b.hue);
}

static void test_other_knocks_open_nothing(void)
{
    portal_knock_t ka, kb;
    /* Too long between them. */
    portal_knocked(&a.p, &a.f, v3(3, 0, 0), DOWN, 77, now, &ka);
    portal_knocked(&b.p, &b.f, to_b(v3(-3, 0, 0)), to_b(DOWN), 88, now + 300, &kb);
    portal_heard_knock(&a.p, &a.f, MAC_B, &kb, 77, now + 300);
    run(3, DOWN);
    TEST_ASSERT_EQUAL(PORTAL_APART, a.p.state);
    /* Both jolted from below, through the table. */
    now += 1000;
    portal_knocked(&a.p, &a.f, v3(0.3f, 0, -3), DOWN, 77, now, &ka);
    portal_knocked(&b.p, &b.f, to_b(v3(-0.3f, 0.2f, -2)), to_b(DOWN), 88, now, &kb);
    portal_heard_knock(&a.p, &a.f, MAC_B, &kb, 77, now);
    run(3, DOWN);
    TEST_ASSERT_EQUAL(PORTAL_APART, a.p.state);
    TEST_ASSERT_EQUAL(PORTAL_APART, b.p.state);
}

/* Level cubes: the fluid rests, with little going to and fro. */
static void test_level_fluid_rests(void)
{
    knock();
    run(600, DOWN);
    TEST_ASSERT_EQUAL(TOTAL, total());
    TEST_ASSERT_INT_WITHIN(FLUID_PARTICLES / 8, FLUID_PARTICLES, a.f.n);
    TEST_ASSERT_LESS_THAN(FLUID_PARTICLES / 4, fluid_guest_count(&a.f));
}

/* Tipped towards B, A runs dry, whatever the radio loses; tipped back, the
 * fluid returns. */
/* Level fluid rests whichever side B lies on, though the cells along the
 * touching faces then run along different axes. */
static void test_level_fluid_rests_in_a_rolled_cube(void)
{
    for (int r = 0; r < 4; r++) {
        setUp();
        roll = r;
        for (int i = 0; i < 300; i++) {
            fluid_step(&a.f, DOWN);
            fluid_step(&b.f, to_b(DOWN));
        }
        knock();
        int crossed = 0;
        for (int i = 0; i < 300; i++) {
            const uint8_t seq_a = a.p.batch_seq, seq_b = b.p.batch_seq;
            run(1, DOWN);
            crossed += a.p.batch_seq != seq_a ? a.p.batch_n : 0;
            crossed += b.p.batch_seq != seq_b ? b.p.batch_n : 0;
        }
        TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
        TEST_ASSERT_LESS_THAN(FLUID_PARTICLES, crossed);
        TEST_ASSERT_EQUAL(TOTAL, total());
    }
}

static void test_pours_and_keeps_every_particle(void)
{
    loss = 30;
    knock();
    for (int i = 0; i < 400; i++) {
        run(1, v3(0.8f, 0.0f, -0.6f));
        TEST_ASSERT_EQUAL(TOTAL, total());
    }
    TEST_ASSERT_LESS_THAN(FLUID_PARTICLES / 4, a.f.n);
    for (int i = 0; i < 400; i++) {
        run(1, v3(-0.8f, 0.0f, -0.6f));
        TEST_ASSERT_EQUAL(TOTAL, total());
    }
    TEST_ASSERT_GREATER_THAN(TOTAL - FLUID_PARTICLES / 3, a.f.n);
}

/* What leaves A at some place along the face turns up there in B. */
static void test_particles_arrive_where_they_left(void)
{
    knock();
    run(3, DOWN);
    a.f.n = b.f.n = 0;
    a.f.out[0] =
        (particle_t){.pos = v3(8.5f, 2.0f, 6.0f), .vel = v3(0.5f, 0.1f, -0.2f), .tint = 12.0f};
    a.f.n_out = 1;
    a.air_len = portal_send(&a.p, &a.f, a.hue, a.air);
    deliver(&a, MAC_A, &b);
    TEST_ASSERT_EQUAL(1, b.f.n);
    const particle_t q = b.f.p[0];
    /* Half a cell into B, which looks back at A along its +y axis. */
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.0f, q.pos.x);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 7.5f, q.pos.y);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 6.0f, q.pos.z);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.1f, q.vel.x);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, -0.5f, q.vel.y);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, -0.2f, q.vel.z);
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 12.0f, q.tint);
    TEST_ASSERT_TRUE(q.guest);
}

static void test_sorting_sends_everyone_home(void)
{
    loss = 10;
    const vec3_t tipped = v3(0.8f, 0.0f, -0.6f);
    knock();
    run(300, tipped);
    run(100, v3(-0.8f, 0.0f, -0.6f));
    run(150, tipped);
    TEST_ASSERT_GREATER_THAN(FLUID_PARTICLES / 2, fluid_guest_count(&b.f));
    portal_sort(&b.p, now);
    int steps = 0;
    do {
        run(1, tipped);
        steps++;
        TEST_ASSERT_EQUAL(TOTAL, total());
    } while (!(a.p.state == PORTAL_APART && b.p.state == PORTAL_APART) && steps < 600);
    TEST_ASSERT_LESS_THAN(10000 / FRAME_MS, steps);
    TEST_ASSERT_EQUAL(FLUID_PARTICLES, a.f.n);
    TEST_ASSERT_EQUAL(FLUID_PARTICLES, b.f.n);
    TEST_ASSERT_EQUAL(0, fluid_guest_count(&a.f) + fluid_guest_count(&b.f));

    /* It stays sorted, until the next knock. */
    run(200, v3(-0.8f, 0.0f, -0.6f));
    TEST_ASSERT_EQUAL(FLUID_PARTICLES, a.f.n);
    knock();
    run(300, v3(-0.8f, 0.0f, -0.6f));
    TEST_ASSERT_GREATER_THAN(FLUID_PARTICLES * 3 / 2, a.f.n);
}

static void set_motion(cube_t *c, bool moving, bool still)
{
    portal_set_motion(&c->p, moving, still, DOWN, v3(0, 0, 0));
}

/* Tilted apart, and one moving while the other lies still: connected all
 * the same, and A pours into B through the faces that touched. */
static void test_stays_open_apart(void)
{
    loss = 10;
    knock();
    run(10, DOWN);
    set_motion(&a, true, false);
    set_motion(&b, false, true);
    for (int i = 0; i < 400; i++) {
        run_apart(1, v3(0.8f, 0.0f, -0.6f), DOWN);
        TEST_ASSERT_EQUAL(TOTAL, total());
    }
    TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, b.p.state);
    TEST_ASSERT_EQUAL_STRING("Right", portal_face_name(a.p.face));
    TEST_ASSERT_LESS_THAN(FLUID_PARTICLES * 2 / 3, a.f.n);
}

/* Out of reach nothing flows and nothing is lost; then it goes on. */
static void test_out_of_reach_waits(void)
{
    const vec3_t to_b = v3(0.8f, 0.0f, -0.6f), to_a = v3(-0.8f, 0.0f, -0.6f);
    knock();
    run(150, to_b);
    loss = 100;
    run(100, to_a);
    const int n = a.f.n;
    run(300, to_a);
    TEST_ASSERT_EQUAL(n, a.f.n);
    TEST_ASSERT_EQUAL(TOTAL, total());
    TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
    loss = 0;
    run(400, to_a);
    TEST_ASSERT_EQUAL(TOTAL, total());
    TEST_ASSERT_GREATER_THAN(n + FLUID_PARTICLES / 2, a.f.n);
}

static void test_bad_packets_change_nothing(void)
{
    knock();
    run(3, DOWN);
    uint8_t buf[PORTAL_PACKET_MAX];
    memcpy(buf, a.air, a.air_len);
    const int n = b.f.n;
    buf[25] = 5; /* more particles than the length holds */
    portal_receive(&b.p, &b.f, MAC_A, buf, PORTAL_HEADER, &b.hue, now);
    buf[25] = 1;
    buf[23] = (uint8_t)(b.p.taken_seq + 1);
    buf[4] ^= 1; /* another session, long after the knock */
    now += 1000;
    portal_receive(&b.p, &b.f, MAC_A, buf, PORTAL_HEADER + PORTAL_PARTICLE, &b.hue, now);
    TEST_ASSERT_EQUAL(n, b.f.n);
}

/* One step of the pair turning about a level axis to and fro, as held by
 * hand, with B's centre 9 cm from A's through A's Right face. */
static void run_held(int steps, float *angle)
{
    const float dt = FRAME_MS / 1000.0f;
    static vec3_t last_rate;
    for (int i = 0; i < steps; i++) {
        now += FRAME_MS;
        const float t = (float)(now - 100000) / 1000.0f;
        const vec3_t rate = v3(0.8f * sinf(3.0f * t), 2.0f * cosf(4.0f * t), 0.5f * sinf(5.0f * t));
        const vec3_t change = v3_scale(v3_sub(rate, last_rate), 1.0f / dt);
        last_rate = rate;
        *angle += rate.y * dt;
        const vec3_t g = v3(sinf(*angle), 0.0f, -cosf(*angle));
        const vec3_t d = v3(0.09f, 0.0f, 0.0f);
        const vec3_t pull =
            v3_add(v3_cross(change, d), v3_cross(rate, v3_cross(rate, d)));
        deliver(&a, MAC_A, &b);
        deliver(&b, MAC_B, &a);
        portal_set_motion(&a.p, true, false, g, rate);
        portal_set_motion(&b.p, true, false, to_b(v3_sub(g, v3_scale(pull, 1.0f / 9.81f))),
                          to_b(rate));
        cube_step(&a, g);
        cube_step(&b, to_b(g));
    }
}

/* B felt the knock from the wrong side, so the first guess is wrong;
 * turning the pair shows how the cubes really touch. */
static void test_motion_corrects_a_wrong_guess(void)
{
    portal_knock_t ka, kb;
    portal_knocked(&a.p, &a.f, v3(0.5f, 3.0f, 0.0f), DOWN, 500, now, &ka);
    portal_knocked(&b.p, &b.f, v3(3.0f, 0.2f, 0.0f), to_b(DOWN), 88, now, &kb);
    portal_heard_knock(&a.p, &a.f, MAC_B, &kb, 500, now);
    float angle = 0.0f;
    run_held(3, &angle);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, b.p.state);
    TEST_ASSERT_EQUAL_STRING("Front", portal_face_name(a.p.face));
    run_held(170, &angle);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, b.p.state);
    TEST_ASSERT_EQUAL_STRING("Right", portal_face_name(a.p.face));
    TEST_ASSERT_EQUAL_STRING("Front", portal_face_name(b.p.face));
    TEST_ASSERT_GREATER_THAN_FLOAT(0.95f, a.p.agree);
    TEST_ASSERT_EQUAL(TOTAL, total());
}

static const vec3_t TIPPED = {0.8f, 0.0f, -0.6f}, OTHER = {-0.5f, 0.0f, -0.8f};

static void mix_and_part(void)
{
    knock();
    run(250, TIPPED);
    run_apart(90, TIPPED, OTHER);
    TEST_ASSERT_GREATER_THAN(0, fluid_guest_count(&a.f) + fluid_guest_count(&b.f));
}

static void expect_start(const cube_t *c)
{
    TEST_ASSERT_EQUAL(PORTAL_APART, c->p.state);
    TEST_ASSERT_EQUAL(FLUID_PARTICLES, c->f.n);
    TEST_ASSERT_EQUAL(0, fluid_guest_count(&c->f));
    TEST_ASSERT_EQUAL(FLUID_NO_FACE, c->f.face);
}

static void test_sorting_works_apart(void)
{
    /* Started by the leader, by the follower, and by both at once. */
    for (int who = 1; who <= 3; who++) {
        setUp();
        loss = 10;
        mix_and_part();
        if (who & 1) {
            portal_sort(&a.p, now);
        }
        if (who & 2) {
            portal_sort(&b.p, now);
        }
        for (int i = 0; i < 400; i++) {
            run_apart(1, TIPPED, OTHER);
            TEST_ASSERT_EQUAL(TOTAL, total());
        }
        expect_start(&a);
        expect_start(&b);
    }
}

/* The other cube is out of reach: each is sorted by its own double tap. */
static void test_sorting_alone(void)
{
    mix_and_part();
    loss = 100;
    portal_sort(&b.p, now);
    run(250, DOWN);
    expect_start(&b);
    loss = 0;
    run(100, DOWN);
    TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
    portal_sort(&a.p, now);
    run(250, DOWN);
    expect_start(&a);
    expect_start(&b);
}

/* One cube restarts while connected: the next knock connects them anew. */
static void test_knock_after_a_restart(void)
{
    for (int who = 0; who < 2; who++) {
        setUp();
        mix_and_part();
        cube_init(who ? &b : &a, who ? MAC_B : MAC_A);
        run(100, DOWN);
        knock();
        run(5, DOWN);
        TEST_ASSERT_EQUAL(PORTAL_OPEN, a.p.state);
        TEST_ASSERT_EQUAL(PORTAL_OPEN, b.p.state);
        TEST_ASSERT_EQUAL(a.p.session, b.p.session);
        portal_sort(&a.p, now);
        run(700, DOWN);
        expect_start(&a);
        expect_start(&b);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_knock_opens_the_touching_faces);
    RUN_TEST(test_other_knocks_open_nothing);
    RUN_TEST(test_level_fluid_rests);
    RUN_TEST(test_level_fluid_rests_in_a_rolled_cube);
    RUN_TEST(test_pours_and_keeps_every_particle);
    RUN_TEST(test_particles_arrive_where_they_left);
    RUN_TEST(test_sorting_sends_everyone_home);
    RUN_TEST(test_stays_open_apart);
    RUN_TEST(test_out_of_reach_waits);
    RUN_TEST(test_bad_packets_change_nothing);
    RUN_TEST(test_motion_corrects_a_wrong_guess);
    RUN_TEST(test_sorting_works_apart);
    RUN_TEST(test_sorting_alone);
    RUN_TEST(test_knock_after_a_restart);
    return UNITY_END();
}
