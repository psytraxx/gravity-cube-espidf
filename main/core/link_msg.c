#include "link_msg.h"

#include <string.h>

size_t link_encode(const link_msg_t *m, uint8_t buf[LINK_MSG_SIZE])
{
    buf[0] = 'G';
    buf[1] = 'C';
    buf[2] = LINK_VERSION;
    buf[3] = (uint8_t)m->type;
    buf[4] = (uint8_t)(m->seq & 0xff);
    buf[5] = (uint8_t)(m->seq >> 8);
    buf[6] = (uint8_t)(m->value & 0xff);
    buf[7] = (uint8_t)(m->value >> 8);
    return LINK_MSG_SIZE;
}

bool link_decode(const uint8_t *buf, size_t len, link_msg_t *m)
{
    if (len != LINK_MSG_SIZE || buf[0] != 'G' || buf[1] != 'C' || buf[2] != LINK_VERSION) {
        return false;
    }
    const uint16_t value = (uint16_t)(buf[6] | buf[7] << 8);
    switch (buf[3]) {
    case LINK_HUE:
        if (value >= 360) {
            return false;
        }
        break;
    case LINK_BEACON:
        if (value & ~(LINK_MOVING | LINK_BUMP)) {
            return false;
        }
        break;
    default:
        return false;
    }
    m->type = (link_type_t)buf[3];
    m->seq = (uint16_t)(buf[4] | buf[5] << 8);
    m->value = value;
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
