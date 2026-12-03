#include "link_msg.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const uint8_t A[6] = {1, 2, 3, 4, 5, 6};
static const uint8_t B[6] = {6, 5, 4, 3, 2, 1};

static void test_round_trip(void)
{
    const link_msg_t in = {.type = LINK_HUE, .seq = 0xbeef, .value = 359};
    uint8_t buf[LINK_MSG_SIZE];
    TEST_ASSERT_EQUAL(LINK_MSG_SIZE, link_encode(&in, buf));
    link_msg_t out;
    TEST_ASSERT_TRUE(link_decode(buf, sizeof(buf), &out));
    TEST_ASSERT_EQUAL(LINK_HUE, out.type);
    TEST_ASSERT_EQUAL_HEX16(0xbeef, out.seq);
    TEST_ASSERT_EQUAL(359, out.value);
}

/* Encodes a valid hue message, changes one byte, and decodes it. */
static bool decodes_with(int index, uint8_t byte)
{
    const link_msg_t in = {.type = LINK_HUE, .seq = 1, .value = 120};
    uint8_t buf[LINK_MSG_SIZE];
    link_encode(&in, buf);
    buf[index] = byte;
    link_msg_t out;
    return link_decode(buf, sizeof(buf), &out);
}

static void test_rejects_foreign_packets(void)
{
    const link_msg_t in = {.type = LINK_HUE, .seq = 1, .value = 120};
    uint8_t buf[LINK_MSG_SIZE];
    link_encode(&in, buf);
    link_msg_t out;
    TEST_ASSERT_FALSE(link_decode(buf, LINK_MSG_SIZE - 1, &out)); /* too short */
    TEST_ASSERT_FALSE(decodes_with(0, 'X'));                       /* tag */
    TEST_ASSERT_FALSE(decodes_with(2, LINK_VERSION + 1));          /* version */
    TEST_ASSERT_FALSE(decodes_with(3, 99));                        /* type */
    TEST_ASSERT_FALSE(decodes_with(7, 2));                         /* hue 2 * 256 + 120 */
}

static void test_beacon_flags(void)
{
    const link_msg_t in = {.type = LINK_BEACON, .seq = 9, .value = LINK_MOVING | LINK_BUMP};
    uint8_t buf[LINK_MSG_SIZE];
    link_encode(&in, buf);
    link_msg_t out;
    TEST_ASSERT_TRUE(link_decode(buf, sizeof(buf), &out));
    TEST_ASSERT_EQUAL(LINK_BEACON, out.type);
    TEST_ASSERT_EQUAL(LINK_MOVING | LINK_BUMP, out.value);
    buf[6] = 0x4; /* a flag this version doesn't know */
    TEST_ASSERT_FALSE(link_decode(buf, sizeof(buf), &out));
}

static void test_drops_repeats_per_sender(void)
{
    link_dedup_t d;
    link_dedup_init(&d);
    TEST_ASSERT_TRUE(link_dedup_is_new(&d, A, 7));
    TEST_ASSERT_FALSE(link_dedup_is_new(&d, A, 7)); /* repeat */
    TEST_ASSERT_TRUE(link_dedup_is_new(&d, B, 7));  /* other sender, same number */
    TEST_ASSERT_TRUE(link_dedup_is_new(&d, A, 8));
    TEST_ASSERT_FALSE(link_dedup_is_new(&d, B, 7));
}

static void test_more_senders_than_slots(void)
{
    link_dedup_t d;
    link_dedup_init(&d);
    uint8_t mac[6] = {0};
    for (int i = 0; i < LINK_SENDERS + 2; i++) {
        mac[5] = (uint8_t)i;
        TEST_ASSERT_TRUE(link_dedup_is_new(&d, mac, 1));
    }
    mac[5] = LINK_SENDERS + 1; /* still remembered */
    TEST_ASSERT_FALSE(link_dedup_is_new(&d, mac, 1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_round_trip);
    RUN_TEST(test_rejects_foreign_packets);
    RUN_TEST(test_beacon_flags);
    RUN_TEST(test_drops_repeats_per_sender);
    RUN_TEST(test_more_senders_than_slots);
    return UNITY_END();
}
