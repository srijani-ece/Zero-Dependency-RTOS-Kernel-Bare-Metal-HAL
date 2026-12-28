/* CRC-32/ISO-HDLC (IEEE 802.3): reflected 0xEDB88320, init/xorout all ones. */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

#define CRC32_INIT 0xFFFFFFFFu

uint32_t crc32_update(uint32_t crc, const void *data, size_t len);
static inline uint32_t crc32_final(uint32_t crc) { return ~crc; }
uint32_t crc32(const void *data, size_t len);

#endif
