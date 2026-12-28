#include "fmt.h"

void fmt_str(const fmt_out_t *o, const char *s)
{
    while (*s != '\0') {
        o->putc(o->ctx, *s++);
    }
}

void fmt_pad(const fmt_out_t *o, const char *s, size_t width)
{
    size_t n = 0;
    while (s[n] != '\0') {
        o->putc(o->ctx, s[n++]);
    }
    for (; n < width; n++) {
        o->putc(o->ctx, ' ');
    }
}

void fmt_u32(const fmt_out_t *o, uint32_t v)
{
    char d[10];
    size_t n = 0;
    do {
        d[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u);
    while (n > 0u) {
        o->putc(o->ctx, d[--n]);
    }
}

void fmt_hex32(const fmt_out_t *o, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    fmt_str(o, "0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        o->putc(o->ctx, hex[(v >> shift) & 0xFu]);
    }
}

void fmt_kv(const fmt_out_t *o, const char *key, uint32_t v)
{
    fmt_str(o, key);
    o->putc(o->ctx, '=');
    fmt_u32(o, v);
    o->putc(o->ctx, ' ');
}
