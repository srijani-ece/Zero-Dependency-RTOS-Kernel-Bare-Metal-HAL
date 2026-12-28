/*
 * Wire format:  A5 5A | len (u16 LE) | payload[len] | crc32 (u32 LE)
 * CRC covers len + payload. One decoder per byte stream; not thread-safe.
 */
#ifndef FRAME_H
#define FRAME_H

#include <stddef.h>
#include <stdint.h>

#define FRAME_SYNC0       0xA5u
#define FRAME_SYNC1       0x5Au
#define FRAME_MAX_PAYLOAD 128u
#define FRAME_OVERHEAD    8u

typedef enum {
    FRAME_NEED_MORE = 0,
    FRAME_OK,
    FRAME_ERR_LENGTH,
    FRAME_ERR_CRC
} frame_result_t;

typedef struct {
    uint8_t state;
    uint16_t len;            /* valid after FRAME_OK */
    uint16_t pos;
    uint32_t rx_crc;
    uint8_t payload[FRAME_MAX_PAYLOAD];  /* valid until the next push */
} frame_decoder_t;

/* Returns bytes written, or 0 if len/capacity/pointers are invalid. */
size_t frame_encode(uint8_t *out, size_t cap, const uint8_t *payload, size_t len);
/* Also call on an inter-byte timeout to abandon a stalled frame. */
void frame_decoder_reset(frame_decoder_t *d);
frame_result_t frame_decoder_push(frame_decoder_t *d, uint8_t byte);

#endif
