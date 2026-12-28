#include <string.h>
#include "crc32.h"
#include "frame.h"
#include "shell.h"
#include "test.h"
#include "../../arch/cortex-m/stack_frame.h"

static uint32_t crc_ref(const uint8_t *p, size_t n)     /* bit-at-a-time */
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void crc(void)
{
    CHECK(crc32("123456789", 9) == 0xCBF43926u);
    CHECK(crc32("", 0) == 0u);
    uint8_t d[300];
    uint32_t rng = 3;
    for (int it = 0; it < 2000; it++) {
        size_t n = prng(&rng) % sizeof d, cut = n ? prng(&rng) % n : 0;
        for (size_t i = 0; i < n; i++) d[i] = (uint8_t)prng(&rng);
        CHECK(crc32(d, n) == crc_ref(d, n));
        uint32_t c = crc32_update(CRC32_INIT, d, cut);
        CHECK(crc32_final(crc32_update(c, d + cut, n - cut)) == crc32(d, n));
    }
}

static frame_result_t feed(frame_decoder_t *d, const uint8_t *p, size_t n)
{
    frame_result_t last = FRAME_NEED_MORE;
    for (size_t i = 0; i < n; i++) {
        frame_result_t r = frame_decoder_push(d, p[i]);
        if (r != FRAME_NEED_MORE) last = r;
    }
    return last;
}

static void framing(void)
{
    frame_decoder_t d;
    uint8_t in[FRAME_MAX_PAYLOAD + 1], w[FRAME_MAX_PAYLOAD + FRAME_OVERHEAD];
    uint32_t rng = 11;
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)prng(&rng);
    frame_decoder_reset(&d);

    for (size_t len = 0; len <= FRAME_MAX_PAYLOAD; len++) {
        size_t n = frame_encode(w, sizeof w, in, len);
        CHECK(n == len + FRAME_OVERHEAD);
        CHECK(feed(&d, w, n) == FRAME_OK);
        CHECK(d.len == len && memcmp(d.payload, in, len) == 0);
    }
    CHECK(frame_encode(w, sizeof w, in, FRAME_MAX_PAYLOAD + 1) == 0);
    CHECK(frame_encode(w, 10, in, 3) == 0);
    CHECK(frame_encode(w, sizeof w, NULL, 1) == 0);

    size_t n = frame_encode(w, sizeof w, in, 16);
    for (size_t bit = 0; bit < n * 8; bit++) {          /* every single-bit flip */
        w[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        frame_decoder_reset(&d);
        CHECK(feed(&d, w, n) != FRAME_OK);
        w[bit / 8] ^= (uint8_t)(1u << (bit % 8));
    }

    static const uint8_t too_long[] = { 0xA5, 0x5A, 0xFF, 0xFF };
    frame_decoder_reset(&d);
    CHECK(feed(&d, too_long, 4) == FRAME_ERR_LENGTH);
    CHECK(feed(&d, w, n) == FRAME_OK);                  /* recovers */

    static const uint8_t noise[] = { 0x00, 0xA5, 0x00, 0x5A, 0xA5 };
    CHECK(feed(&d, noise, sizeof noise) == FRAME_NEED_MORE);
    CHECK(feed(&d, w, n) == FRAME_OK);                  /* A5 A5 5A */

    (void)feed(&d, w, 7);                               /* stalled frame */
    frame_decoder_reset(&d);
    CHECK(feed(&d, w, n) == FRAME_OK);

    for (int i = 0; i < 500000; i++) {                  /* fuzz (ASan/UBSan) */
        uint32_t r = prng(&rng);
        uint8_t b = (r % 8 == 0) ? 0xA5 : (r % 8 == 1) ? 0x5A
                    : (r % 8 == 2) ? 0x00 : (uint8_t)(r >> 8);
        (void)frame_decoder_push(&d, b);
        CHECK(d.pos <= FRAME_MAX_PAYLOAD);
    }
}

static char cap[8192];
static size_t cap_n;
static void cap_putc(void *ctx, char c)
{
    (void)ctx;
    if (cap_n < sizeof cap - 1) cap[cap_n++] = c;
    cap[cap_n] = '\0';
}

static const char *run(shell_t *sh, const char *s)
{
    cap_n = 0;
    cap[0] = '\0';
    while (*s) shell_input(sh, *s++);
    return cap;
}

static void noop(void *a) { (void)a; }

static void shell(void)
{
    static uint32_t stk[64] __attribute__((aligned(8)));
    static k_tcb_t t;
    shell_t sh;
    k_init();
    CHECK(k_task_create(&t, "probe", noop, NULL, 3, stk, 64) == K_OK);
    shell_init(&sh, (fmt_out_t){ cap_putc, NULL }, NULL, NULL);

    CHECK(strstr(run(&sh, "help\r"), "commands: tasks mem stats help") != NULL);
    CHECK(strstr(run(&sh, "  help  \n"), "commands:") != NULL);
    CHECK(strstr(run(&sh, "tasks\r\n"), "probe   ready base=3 eff=3") != NULL);
    CHECK(strstr(run(&sh, "mem\r"), "no pool") != NULL);
    CHECK(strstr(run(&sh, "stats\r"), "ticks=0") != NULL);
    CHECK(strstr(run(&sh, "helpx\r"), "unknown command") != NULL);
    CHECK(strstr(run(&sh, "helq\bp\r"), "commands:") != NULL);
    CHECK(strstr(run(&sh, "\b\b\x7f\x01\x1b\r"), "unknown") == NULL);
    CHECK(strcmp(run(&sh, "\r\n"), "\r\n> ") == 0);     /* CRLF = one line */

    char longline[200];
    memset(longline, ' ', sizeof longline);
    memcpy(longline, "help", 4);                        /* valid prefix */
    longline[198] = '\r';
    longline[199] = '\0';
    const char *o = run(&sh, longline);
    CHECK(strstr(o, "line too long") != NULL);
    CHECK(strstr(o, "commands:") == NULL);              /* not truncated+run */
    CHECK(sh.overflows == 1);
    CHECK(strstr(run(&sh, "help\r"), "commands:") != NULL);

    uint32_t rng = 5;
    for (int i = 0; i < 300000; i++) {
        uint32_t r = prng(&rng);
        shell_input(&sh, (r % 40 == 0) ? '\r' : (r % 11 == 0) ? '\b' : (char)(r >> 8));
        CHECK(sh.len < SHELL_LINE_MAX);
    }
}

static void frame_layout(void)
{
    static uint32_t s[64] __attribute__((aligned(8)));
    uint32_t *sp = stack_frame_init(s, 64, 0x2001u, 0x1234u, 0x3001u);
    CHECK(sp == s + 48);
    CHECK((uintptr_t)(sp + 16) % 8u == 0u);     /* SP at task entry */
    CHECK(sp[FRAME_IDX_R0] == 0x1234u);
    CHECK(sp[FRAME_IDX_PC] == 0x2000u);         /* Thumb bit cleared */
    CHECK(sp[FRAME_IDX_LR] == 0x3001u);         /* Thumb bit kept */
    CHECK(sp[FRAME_IDX_XPSR] == 0x01000000u);
}

void test_util(void)
{
    crc();
    framing();
    shell();
    frame_layout();
}
