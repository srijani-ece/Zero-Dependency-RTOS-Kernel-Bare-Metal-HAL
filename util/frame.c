#include "frame.h"
#include "crc32.h"

enum { ST_SYNC0, ST_SYNC1, ST_LEN0, ST_LEN1, ST_PAYLOAD, ST_CRC };

size_t frame_encode(uint8_t *out, size_t cap, const uint8_t *payload, size_t len)
{
    if ((out == NULL) || (len > FRAME_MAX_PAYLOAD) || (cap < len + FRAME_OVERHEAD) ||
        ((payload == NULL) && (len != 0u))) {
        return 0;
    }
    out[0] = FRAME_SYNC0;
    out[1] = FRAME_SYNC1;
    out[2] = (uint8_t)(len & 0xFFu);
    out[3] = (uint8_t)(len >> 8);
    for (size_t i = 0; i < len; i++) {
        out[4u + i] = payload[i];
    }
    uint32_t c = crc32(&out[2], len + 2u);
    for (size_t i = 0; i < 4u; i++) {
        out[4u + len + i] = (uint8_t)(c >> (8u * i));
    }
    return len + FRAME_OVERHEAD;
}

void frame_decoder_reset(frame_decoder_t *d)
{
    d->state = ST_SYNC0;
    d->len = 0;
    d->pos = 0;
    d->rx_crc = 0;
}

frame_result_t frame_decoder_push(frame_decoder_t *d, uint8_t byte)
{
    switch (d->state) {
    case ST_SYNC0:
        if (byte == FRAME_SYNC0) {
            d->state = ST_SYNC1;
        }
        break;
    case ST_SYNC1:
        if (byte == FRAME_SYNC1) {
            d->state = ST_LEN0;
        } else if (byte != FRAME_SYNC0) {   /* A5 A5 5A still syncs */
            d->state = ST_SYNC0;
        }
        break;
    case ST_LEN0:
        d->len = byte;
        d->state = ST_LEN1;
        break;
    case ST_LEN1:
        d->len = (uint16_t)(d->len | ((uint16_t)byte << 8));
        d->pos = 0;
        d->rx_crc = 0;
        if (d->len > FRAME_MAX_PAYLOAD) {   /* reject before storing anything */
            d->state = ST_SYNC0;
            return FRAME_ERR_LENGTH;
        }
        d->state = (d->len == 0u) ? ST_CRC : ST_PAYLOAD;
        break;
    case ST_PAYLOAD:
        d->payload[d->pos++] = byte;
        if (d->pos == d->len) {
            d->pos = 0;
            d->state = ST_CRC;
        }
        break;
    case ST_CRC: {
        d->rx_crc |= (uint32_t)byte << (8u * d->pos);
        if (++d->pos < 4u) {
            break;
        }
        uint8_t hdr[2] = { (uint8_t)(d->len & 0xFFu), (uint8_t)(d->len >> 8) };
        uint32_t c = crc32_update(CRC32_INIT, hdr, sizeof hdr);
        c = crc32_final(crc32_update(c, d->payload, d->len));
        d->state = ST_SYNC0;
        return (c == d->rx_crc) ? FRAME_OK : FRAME_ERR_CRC;
    }
    default:                                /* corrupted decoder state */
        frame_decoder_reset(d);
        break;
    }
    return FRAME_NEED_MORE;
}
