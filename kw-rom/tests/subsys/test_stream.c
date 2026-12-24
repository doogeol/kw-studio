/* Cases of T4 for the recovery stream (contract 3.3): the image file in blocks of 512 bytes, each asked for with '?'. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#if KW_DT_BOOT_STREAM
static uint8_t file[IMG_FILE_MAX];

static void send(const struct img *i)
{
    img_build(file, i);
    uart.file = file;
    uart.len = img_len(i);
}

/* The ROM must have answered with n times '?' and then this, `code` < 0: 'K'; else 'E' and the code. */
static void answered(uint32_t n, int code)
{
    uint32_t i;
    char end[3] = { (char)(code < 0 ? 'K' : 'E'), (char)(code < 0 ? 0 : code), 0 };

    CHECK(run.answer_len == n + (code < 0 ? 1 : 2), "%u bytes were sent, expected %u", run.answer_len, n + (code < 0 ? 1 : 2));
    for (i = 0; i < n && i < run.answer_len; i++)
        CHECK(run.answer[i] == '?', "byte %u of the answers is %02x", i, run.answer[i]);
    CHECK(!memcmp(run.answer + n, end, code < 0 ? 1 : 2), "the last answer is %02x %02x", run.answer[n], run.answer[n + 1]);
}

static void refused(uint32_t n, uint32_t code)
{
    CHECK(run.outcome == GAVE_UP, "it was started");
    answered(n, (int)code);
}

static void images(void)
{
    struct img i;
    uint32_t t, what;

    for (t = 1; t <= 2; t++) {
        t_case("stream: %s", t == 1 ? "BL1" : "firmware");
        world_new();
        img_init(&i, t == 1 ? 1 : 0, 4);
        send(&i);
        boot();
        expect_start(4, 0, 4, 0);
        answered(8 + 3, -1);
    }
    t_case("stream: with a signature block");
    img_init(&i, 0, 4);
    i.size = 512;
    i.sig_size = 700;
    send(&i);
    boot();
    expect_start(4, 0, 4, 0);
    answered(8 + 1 + 2, -1);

    for (what = 0; what < 4; what++) {                  /* refused before or after the payload */
        static const uint32_t code[] = { 0x13, 0x17, 0x1A, 0x21 };

        t_case("stream: reject code %02x", code[what]);
        img_init(&i, 0, 4);
        i.hdr_crc_xor = what == 0;
        i.ids[0] += what == 1;
        i.min_bl1 = what == 2;
        i.bad_payload = what == 3;
        send(&i);
        boot();
        refused(what == 3 ? 8 + 3 : 1, code[what]);
    }
}

static void line_errors(void)
{
    static const struct { uint32_t at, ms, n, code; } gap[] = {
        { 0, 1900, 0, 0 }, { 0, 2100, 1, 0x10 },        /* 2 s for the first byte of a block, 1 s for each other one */
        { 100, 900, 0, 0 }, { 100, 1100, 1, 0x10 },
        { 512, 1900, 0, 0 }, { 512, 2100, 2, 0x10 },
        { 4096, 1900, 0, 0 }, { 4096, 2100, 9, 0x20 },
        { 4600, 900, 0, 0 }, { 4600, 1100, 9, 0x20 },
        { 5000, 1100, 10, 0x20 } };
    struct img i;
    uint32_t n;

    img_init(&i, 0, 4);
    for (n = 0; n < COUNT(gap); n++) {
        t_case("stream: pause of %u ms before byte %u", gap[n].ms, gap[n].at);
        world_new();
        send(&i);
        uart.gap_at = gap[n].at;
        uart.gap_ms = gap[n].ms;
        boot();
        if (gap[n].code)
            refused(gap[n].n, gap[n].code);
        else
            expect_start(4, 0, 4, 0);
    }
    t_case("stream: the file ends early");
    world_new();
    send(&i);
    uart.len = 4096 + 700;
    boot();
    refused(10, 0x20);

    t_case("stream: the file is shorter than its header says, by whole blocks");
    uart.len = 4096 + 1024;
    boot();
    refused(11, 0x20);

    t_case("stream: refused once, the second attempt succeeds");
    world_new();
    send(&i);
    uart.gap_at = 5000;
    uart.gap_ms = 1100;
    start.max_rounds = 2;
    boot();
    expect_start(4, 0, 4, 1);

#ifdef KW_TEST_ENV
    /* No storage between two attempts: the next one sets up the UART at once, and 'E' and the code must have left the line. */
    for (n = 0; n < 2; n++) {
        t_case("stream: refused %s the payload, then the next attempt without storage between", n ? "after" : "before");
        world_new();
        img_init(&i, 0, 4);
        i.hdr_crc_xor = !n;
        i.bad_payload = n != 0;
        send(&i);
        start.strap_rounds = 2;
        start.max_rounds = 2;
        boot();
        CHECK(run.outcome == GAVE_UP, "it was started");
        CHECK(run.answer_len == (n ? 2 * (8 + 3 + 2) : 2 * (1 + 2)), "%u bytes were sent", run.answer_len);
    }
    img_init(&i, 0, 4);
#endif

    t_case("stream: a byte of an older transfer waits in the receiver");
    world_new();
    send(&i);
    uart.stale = 1;
    boot();
    expect_start(4, 0, 4, 0);

    t_case("stream: nobody there");
    world_new();
    boot();
    refused(1, 0x10);

    t_case("stream: the transmitter is dead");
    world_new();
    uart.tx_dead = 1;
    start.max_rounds = 2;               /* the longest time without a service lies between two rounds */
    boot();
    CHECK(run.outcome == GAVE_UP && !run.answer_len, "outcome %d", run.outcome);
    CHECK(run.kick_gap < MS(12), "%u ms without a service of the watchdog", (unsigned)(run.kick_gap / MS(1)));
}

void stream_cases(void)
{
    images();
    line_errors();
}
#endif
