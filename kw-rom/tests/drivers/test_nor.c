/* T7: SPI NOR (contract 3.2), its controller, and the states in which a power cut can leave the slot that was being written.
 * T7은 SPI NOR(규약 3.2), 컨트롤러, 기록 도중 전원이 끊긴 slot에 남을 수 있는 상태를 검사한다. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#if KW_DT_BOOT_NOR
static void one_image(void)             /* only in the NOR, so that a failure starts nothing
                                         * 실패하면 아무것도 시작하지 않도록 NOR에만 둔다 */
{
    world_new();
    put(3, 4, 1, 1);
#ifdef KW_TEST_ENV
    start.media = 3;
#endif
}

static void starts(const char *what)
{
    t_case("%s", what);
    boot();
    expect_start(3, 4, 1, 0);
}

static void refuses(const char *what)
{
    t_case("%s", what);
    boot();
    CHECK(run.outcome == GAVE_UP, "something started");
}

static void chip_states(void)
{
    static const uint32_t busy[] = { 0, 1, 499, 500, 501 };
    uint32_t n;

    for (n = 0; n < COUNT(busy); n++) {                 /* one status read per millisecond, 500 of them
                                                         * 1밀리초마다 한 번씩 총 500번 상태를 읽는다 */
        one_image();
        nor.busy_polls = busy[n];
        t_case("busy for %u status reads", busy[n]);
        boot();
        if (busy[n] < 500) {
            expect_start(3, 4, 1, 0);
            CHECK(run.time >= MS(busy[n]), "started after %u ms", (unsigned)(run.time / MS(1)));
        } else {
            CHECK(run.outcome == GAVE_UP, "something started");
        }
    }
    one_image();
    nor.addr4 = 1;
    starts("left in 4-byte address mode");
    one_image();
    nor.asleep = 1;
    starts("left in deep power-down");
    one_image();
    nor.asleep = nor.addr4 = 1;
    nor.busy_polls = 20;
    starts("asleep, 4-byte mode and busy");
    one_image();
    nor.absent = 1;
    refuses("no chip");
#ifdef KW_TEST_ENV
    if (KW_DT_BOOT_EMMC) {
        one_image();
        put(KW_DT_BOOT_EMMC, 3, 1, 1);
        start.media = 3u | (uint32_t)KW_DT_BOOT_EMMC << 8;
        nor.busy_polls = 501;
        t_case("busy for too long: the next medium");
        boot();
        expect_start(KW_DT_BOOT_EMMC, 3, 1, 0);
        CHECK(run.touch_time[1] >= MS(500) && run.touch_time[1] < MS(700), "after %u ms",
              (unsigned)(run.touch_time[1] / MS(1)));
    }
#endif
}

/* The controller finishes no byte at all, or none any more. What comes next, here the stream, must not wait for a bound
 * at every byte of every block. T10 runs this again with a watchdog of 50 ms.
 * 컨트롤러가 처음부터 또는 도중부터 한 바이트도 완료하지 못한다. 다음 차례인 스트림이 모든 블록의 바이트마다 제한 시간까지
 * 기다려서는 안 된다. T10에서 50 ms watchdog으로 다시 실행한다. */
static void dead_controller(void)
{
    static const struct { int dead; uint32_t stops_at; const char *what; } how[] = {
        { SPI_READS_FF, 0, "never finishes a byte and reads FF" }, { SPI_READS_0, 0, "has no clock: it reads 0" },
        { 0, 1, "stops at byte 1" }, { 0, 5, "stops at byte 5, the status" }, { 0, 7, "stops at byte 7, an address" },
        { 0, 700, "stops in the state block of slot 1" }, { 0, 3500, "stops in a payload" } };
    static uint8_t file[IMG_FILE_MAX];
    struct img i;
    uint32_t n;
    const char *u;

    for (n = 0; n < COUNT(how); n++) {
        one_image();
        t_case("the SPI controller %s", how[n].what);
        img_init(&i, 0, 5);
        img_build(file, &i);
        uart.file = file;
        uart.len = img_len(&i);
        nor.spi_dead = how[n].dead;
        nor.spi_stops_at = how[n].stops_at;
        boot();
        if (!KW_DT_BOOT_STREAM) {
            CHECK(run.outcome == GAVE_UP, "something started");
            continue;
        }
        expect_start(4, 0, 4, 0);
        u = strchr(run.touched, 'U');
        if (u && u > run.touched)
            CHECK(run.touch_time[u - run.touched] - run.touch_time[u - run.touched - 1] < MS(700), "the stream waited %u ms",
                  (unsigned)((run.touch_time[u - run.touched] - run.touch_time[u - run.touched - 1]) / MS(1)));
    }
}

/* The controller fails to finish one byte, then works again: the chip lacks that byte and takes the next one for it.
 * 컨트롤러가 한 바이트만 완료하지 못하고 다시 동작한다. 칩은 그 바이트를 받지 못해 다음 바이트를 대신 받아들인다. */
static void lost_byte(void)
{
    uint32_t n;

    for (n = 1; n <= 12; n++) {                         /* 0xAB, 0x66, 0x99, 0x05 and the status, 0x03, address, data
                                                         * 0xAB, 0x66, 0x99, 0x05와 상태, 0x03, 주소, 데이터 순 */
        one_image();
        t_case("the SPI controller loses byte %u", n);
        nor.busy_polls = n > 3 ? 0 : 20;
        nor.spi_loses = n;
        start.max_rounds = 2;
        boot();
        expect_start(3, 4, 1, n == 4 || n == 5);        /* a lost status is no chip in this round; a lost read is one slot less
                                                         * 상태를 잃으면 이번 순회에 칩이 없다고 보고 읽기를 잃으면 slot 하나를
                                                         * 덜 쓴다 */
    }
    one_image();
    t_case("the SPI controller loses the status command to a busy chip");
    nor.busy_polls = 20;
    nor.spi_loses = 4;
    start.max_rounds = 2;
    boot();
    expect_start(3, 4, 1, 1);
}

static void every_slot(void)
{
    uint32_t slot;

    for (slot = 1; slot <= 4; slot++) {
        world_new();
        t_case("slot %u", slot);
        put(3, slot, 1, 1);
        card.absent = 1;
        boot();
        expect_start(3, slot, 1, 0);
    }
}

/* Slot 4 gets a newer image and the power fails; slot 3 is confirmed.
 * slot 4에 새 이미지를 쓰다 전원이 끊긴다. slot 3은 확정 상태다. */
static uint8_t *update(int confirmed)
{
    world_new();
#ifdef KW_TEST_ENV
    start.media = 3;
#endif
    put(3, 3, 1, 1);
    put(3, 4, 2, confirmed);
    return slot_at(3, 4);
}

static void power_cuts(void)
{
    uint32_t n;
    uint8_t *p;

    for (n = 0; n < 128; n++) {
        t_case("header written up to byte %u", n);
        p = update(1);
        memset(p + n, 0xFF, 128 - n);
        boot();
        expect_start(3, 3, 1, 0);
        expect_reject(4, n < 4 ? 0x11 : n < 5 ? 0x12 : 0x13);
    }
    for (n = 0; n < 8; n++) {
        p = update(1);
        if (p[127] == (p[127] | (0xFFu << n & 0xFFu)))
            continue;                                   /* those bits are 1 anyway: the header is complete
                                                         * 해당 비트는 어차피 1이므로 헤더는 완전하다 */
        t_case("the last byte of the header is written up to bit %u", n);
        p[127] |= (uint8_t)(0xFFu << n);
        boot();
        expect_start(3, 3, 1, 0);
        expect_reject(4, 0x13);
    }
    t_case("the erase of the head stopped after 1500 bytes");
    p = update(1);
    memset(p, 0xFF, 1500);
    boot();
    expect_start(3, 3, 1, 0);
    expect_reject(4, 0x11);

    for (n = 0; n < 32; n++) {                          /* programming clears bits: some of them are not cleared yet
                                                         * 프로그램할 때 비트를 지우는데 그중 일부가 아직 지워지지 않았다 */
        p = update(1);
        if (get32(p + 0x200) >> n & 1u)
            continue;
        t_case("confirm word with bit %u not programmed", n);
        put32(p + 0x200, get32(p + 0x200) | 1u << n);
        boot();
        expect_start(3, 3, 1, 0);
        expect_reject(4, 0x02);
    }
    t_case("confirm word torn and no other image: it starts as last resort");
    p = update(1);
    p[0x203] = 0xFF;
    memset(slot_at(3, 3), 0xFF, 0x1000);
    boot();
    expect_start(3, 4, 3, 0);
}
#endif

void test_nor(void)
{
#if KW_DT_BOOT_NOR
    chip_states();
    dead_controller();
    lost_byte();
    every_slot();
    power_cuts();
#endif
}
