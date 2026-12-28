/* Tiny printf-free formatting. */
#ifndef FMT_H
#define FMT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    void (*putc)(void *ctx, char c);
    void *ctx;
} fmt_out_t;

void fmt_str(const fmt_out_t *o, const char *s);
void fmt_pad(const fmt_out_t *o, const char *s, size_t width);
void fmt_u32(const fmt_out_t *o, uint32_t v);
void fmt_hex32(const fmt_out_t *o, uint32_t v);
void fmt_kv(const fmt_out_t *o, const char *key, uint32_t v); /* "key=v " */

#endif
