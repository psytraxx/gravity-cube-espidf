#include "link_msg.h"

#include <string.h>

#include "preset.h"

link_type_t link_type(const uint8_t *buf, size_t len)
{
    if (len < 4 || buf[0] != 'G' || buf[1] != 'C' || buf[2] != LINK_VERSION || buf[3] < LINK_HUE ||
        buf[3] > LINK_PORTAL) {
        return LINK_NONE;
    }
    return (link_type_t)buf[3];
}

static void encode_header(uint8_t *buf, link_type_t type, uint16_t seq)
{
    buf[0] = 'G';
    buf[1] = 'C';
    buf[2] = LINK_VERSION;
    buf[3] = (uint8_t)type;
    buf[4] = (uint8_t)(seq & 0xff);
    buf[5] = (uint8_t)(seq >> 8);
}

size_t link_encode(const link_msg_t *m, uint8_t buf[LINK_MSG_SIZE])
{
    encode_header(buf, m->type, m->seq);
    buf[6] = (uint8_t)(m->value & 0xff);
    buf[7] = (uint8_t)(m->value >> 8);
    return LINK_MSG_SIZE;
}

bool link_decode(const uint8_t *buf, size_t len, link_msg_t *m)
{
    if (len != LINK_MSG_SIZE || link_type(buf, len) != LINK_HUE) {
        return false;
    }
    const uint16_t value = (uint16_t)(buf[6] | buf[7] << 8);
    if (value > PRESET_SOUND_HUE) {
        return false;
    }
    m->type = LINK_HUE;
    m->seq = (uint16_t)(buf[4] | buf[5] << 8);
    m->value = value;
    return true;
}

size_t link_encode_knock(uint16_t seq, const int8_t knock[6], uint8_t buf[LINK_KNOCK_SIZE])
{
    encode_header(buf, LINK_KNOCK, seq);
    memcpy(buf + 6, knock, 6);
    return LINK_KNOCK_SIZE;
}

bool link_decode_knock(const uint8_t *buf, size_t len, uint16_t *seq, int8_t knock[6])
{
    if (len != LINK_KNOCK_SIZE || link_type(buf, len) != LINK_KNOCK) {
        return false;
    }
    *seq = (uint16_t)(buf[4] | buf[5] << 8);
    memcpy(knock, buf + 6, 6);
    return true;
}

void link_dedup_init(link_dedup_t *d)
{
    memset(d, 0, sizeof(*d));
}

bool link_dedup_is_new(link_dedup_t *d, const uint8_t mac[6], uint16_t seq)
{
    for (int i = 0; i < LINK_SENDERS; i++) {
        link_last_t *s = &d->from[i];
        if (s->seen && memcmp(s->mac, mac, 6) == 0) {
            if (s->seq == seq) {
                return false;
            }
            s->seq = seq;
            return true;
        }
    }
    link_last_t *s = &d->from[d->next];
    d->next = (d->next + 1) % LINK_SENDERS;
    s->seen = true;
    memcpy(s->mac, mac, 6);
    s->seq = seq;
    return true;
}
