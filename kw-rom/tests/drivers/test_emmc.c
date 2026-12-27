/* T6: the eMMC path on the host model this program was built with. The older image in the NOR (or in the other copy) is
 * the witness of these tests: when a recovery fails, something older starts instead of nothing. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#if KW_DT_BOOT_EMMC
#define M ((uint32_t)KW_DT_BOOT_EMMC)
#ifdef KW_DT_HAS_DW_MSHC
#define RESET_TWICE KW_DT_DW_MSHC_ERRATUM_RESET_TWICE
#else
#define RESET_TWICE KW_DT_DWCMSHC_ERRATUM_RESET_TWICE
#endif

/* A confirmed firmware in slot 4 (two areas away from the default), an older one in slot 3 and one in the NOR. */
static void three_images(void)
{
    world_new();
    put(M, 4, 9, 1);
    put(M, 3, 5, 1);
    if (KW_DT_BOOT_NOR)
        put(3, 3, 1, 1);
}

static uint32_t area_of(uint32_t slot)  /* where the contract puts a slot, as the bad-block setting wants it */
{
    return M == 1 ? 2 - slot % 2 : 0;
}

static uint32_t lba_of(uint32_t slot)
{
    static const uint32_t user[5] = { 0, 0x100000, 0x110000, 0x120000, 0x190000 };

    return (M == 1 ? (slot > 2 ? 0x10000 : 0) : user[slot]) / 512;
}

static void places(void)
{
    uint32_t slot, byte;

    for (byte = 0; byte < 2; byte++)
        for (slot = 1; slot <= 4; slot++) {
            world_new();
            t_case("%s addressing, slot %u", byte ? "byte" : "sector", slot);
            card.byte_addressed = (int)byte;
            put(M, slot, 1, 1);
            boot();
            expect_start(M, slot, 1, 0);
            CHECK(run.inits == 1 + byte, "%u identifications: \"byte\" is asked for twice, \"sector\" once", run.inits);
        }
}

static void slow_device(void)
{
    static const struct { uint32_t polls, inits, rounds; } ready[] = {
        { 0, 1, 0 }, { 1, 1, 0 }, { 999, 1, 0 }, { 1000, 1, 0 }, { 1001, 1, 0 }, { 1999, 1, 0 }, { 2001, 1, 1 } };
    static const uint32_t supply[] = { 0, 1, 10, 35, 60, 160 };
    uint32_t n;

    for (n = 0; n < COUNT(ready); n++) {
        world_new();                                    /* only the eMMC holds an image: found now or in the next round */
        t_case("ready after %u answers to CMD1", ready[n].polls);
        put(M, 3, 1, 1);
        card.cmd1_polls = ready[n].polls;
        start.max_rounds = 3;
        boot();
        expect_start(M, 3, 1, ready[n].rounds);
        CHECK(run.inits == ready[n].inits, "%u identifications", run.inits);
    }
    for (n = 0; n < COUNT(supply); n++) {
        three_images();
        t_case("supply ready %u ms after it was switched on", supply[n]);
        card.supply_ms = supply[n];
        boot();
        expect_start(M, 4, 1, 0);
    }
}

static void warm_reset(void)
{
    static const struct { int state; uint32_t ms; const char *what; } was[] = {
        { WARM_IDLE, 0, "idle" }, { WARM_WRITING, 0, "writing, just finished" }, { WARM_WRITING, 1, "writing, 1 ms left" },
        { WARM_WRITING, 100, "writing, 100 ms left" }, { WARM_WRITING, 600, "writing, 600 ms left" },
        { WARM_SENDING, 0, "sending a block" } };
    uint32_t n;

    for (n = 0; n < COUNT(was); n++) {
        three_images();
        t_case("the SoC was reset while the device was %s", was[n].what);
        start.cold = 0;
        card.warm = was[n].state;
        card.warm_ms = was[n].ms;
        boot();
        expect_start(M, 4, 1, 0);
    }
}

/* The answer to CMD1 has no CRC. A wrong bit 30 gives every block but the first another address: when that goes unnoticed,
 * the header of the confirmed BL1 is found, its state block is not, and the firmware starts past it. */
static void unprotected_answers(void)
{
    uint32_t byte, f, n, count;

    /* User area and "sector" where it is "byte" is left out: slot 1 begins at block 2048, whose number is a valid byte
     * address, so its header is missed once. An accepted limit: doc/contract-notes.md. */
    for (byte = 0; byte < (M == 1 ? 2u : 1u); byte++)
        for (count = 0, f = FAULT_BIT31; f <= FAULT_BIT30; f++)
            for (n = 0; n <= count; n++) {              /* n = 0: undisturbed, for the number of commands */
                world_new();
                t_case("%s addressing, bit %u of answer %u of %u wrong", byte ? "byte" : "sector",
                       f == FAULT_BIT31 ? 31 : 30, n, count);
                put(M, 1, 1, 1);
                put(M, 3, 2, 1);
                card.byte_addressed = (int)byte;
                card.fault_at = n;
                card.fault = (int)f;
                boot();
                expect_start(M, 1, 1, 0);
                if (!n)
                    count = run.commands;
            }
}

/* One damaged answer at every command of a start: the same image as without it, in the first round. That the ROM begins
 * again with CMD0 after each of them is checked by the model of the device. */
static void damaged_answers(void)
{
    static const char *const kind[] = { "", "garbled", "lost" };
    uint32_t n, count, f;

    three_images();
    t_case("commands of an undisturbed start");
    boot();
    expect_start(M, 4, 1, 0);
    count = run.commands;
    CHECK(count > 15, "only %u commands", count);
    for (f = FAULT_GARBLED; f <= FAULT_LOST; f++)
        for (n = 1; n <= count; n++) {
            three_images();
            t_case("answer to command %u of %u %s", n, count, kind[f]);
            card.fault_at = n;
            card.fault = (int)f;
            boot();
            expect_start(M, 4, 1, 0);
        }
    for (n = 1; n < count && KW_DT_BOOT_NOR; n++) {         /* and the device that never comes back: the next medium */
        three_images();
        t_case("the device is dead from command %u on", n);
        card.dies_at = n;
        boot();
        expect_start(3, 3, 1, 0);
        CHECK(run.time < MS(5000), "after %u ms", (unsigned)(run.time / MS(1)));
    }
#ifdef KW_DT_HAS_DW_MSHC
    for (n = 1; n <= count; n++) {                     /* including the final CMD0: card_end() must see idle */
        three_images();
        t_case("hardware-locked error at command %u", n);
        host.hle_at = n;
        boot();
        expect_start(M, 4, 1, 0);
    }
    three_images();
    t_case("ready answer lost, then the host refuses the recovery CMD0");
    card.cmd1_polls = 0;
    card.fault_at = 2;
    card.fault = FAULT_LOST;
    host.hle_at = 3;
    boot();
    expect_start(M, 4, 1, 0);                          /* the model requires CMD0 before the next CMD1 */
    three_images();
    t_case("supply ready after 60 ms, and the host refuses one of the CMD0 sent meanwhile");
    card.supply_ms = 60;
    host.hle_at = 5;
    boot();
    expect_start(M, 4, 1, 0);
#endif
}

/* Block k of the best image cannot be read once: one more identification. Twice in a row: the code of that block, and
 * the other copy starts. The state block, 1, has no code: without it the image counts as unconfirmed (contract 2.3). */
static void bad_blocks(void)
{
    static const uint32_t block[] = { 0, 1, 8, 9, 10 };
    uint32_t b, kind, times;
    uint64_t good;

    three_images();
    t_case("time of an undisturbed start");
    boot();
    good = run.time;
    for (b = 0; b < COUNT(block); b++)
        for (kind = BAD_CRC; kind <= BAD_SHORT; kind++)
            for (times = 1; times <= 3; times += 2) {
                three_images();
                t_case("block %u fails %u times, kind %u", block[b], times, kind);
                card.bad = (int)kind;
                card.bad_area = area_of(4);
                card.bad_lba = lba_of(4) + block[b];
                card.bad_times = times == 1 ? 1 : 1000;
                boot();
                expect_start(M, times == 1 ? 4 : 3, 1, 0);
                if (times == 1)
                    CHECK(run.inits == 2, "%u identifications, one again was due", run.inits);
                else
                    expect_reject(4, block[b] == 0 ? 0x10 : block[b] == 1 ? 0x02 : 0x20);
                if (times == 1 && kind == BAD_CRC)      /* the host reports it: nobody waits for a bound */
                    CHECK(run.time < good + MS(200), "%u ms longer than an undisturbed start",
                          (unsigned)((run.time - good) / MS(1)));
            }
    three_images();
    t_case("bad magic, and the state block cannot be read: nobody asks for the state of a header that failed");
    slot_at(M, 4)[0] ^= 1;
    card.bad = BAD_CRC;
    card.bad_area = area_of(4);
    card.bad_lba = lba_of(4) + 1;
    card.bad_times = 1000;
    boot();
    expect_start(M, 3, 1, 0);
    expect_reject(4, 0x11);
    CHECK(run.inits == 1, "%u identifications: the state block was read", run.inits);

    three_images();
    t_case("block 9 fails exactly twice: this candidate is given up");
    card.bad = BAD_CRC;
    card.bad_area = area_of(4);
    card.bad_lba = lba_of(4) + 9;
    card.bad_times = 2;
    boot();
    expect_start(M, 3, 1, 0);
    expect_reject(4, 0x20);
}

static void switches(void)
{
#if KW_DT_BOOT_EMMC == 1
    static const uint32_t ms[] = { 1, 7, 30, 300, 2500 };      /* 30 ms: a real part, EXT_CSD[199] */

    for (uint32_t n = 0; n < COUNT(ms); n++) {
        three_images();
        t_case("a switch takes %u ms", ms[n]);
        card.switch_ms = ms[n];
        boot();
        expect_start(M, 4, 1, 0);
        CHECK(run.inits == 1, "%u identifications", run.inits);
    }
    for (int late = LATE_PRG; late <= LATE_NOT_READY; late++) {
        three_images();
        t_case("DAT0 is high after the first switch, but CMD13 says %s", late == LATE_PRG ? "prg" : "not ready for data");
        card.late = late;
        boot();
        expect_start(M, 4, 1, 0);
        CHECK(run.inits == 2, "%u identifications, one again was due", run.inits);
    }

    three_images();
    t_case("one switch error");
    card.switch_errors = 1;
    boot();
    expect_start(M, 4, 1, 0);
    CHECK(run.inits == 2, "%u identifications, one again was due", run.inits);

    three_images();
    t_case("the device has only boot area 1");
    card.areas = 1;
    boot();
    expect_start(M, 3, 1, 0);
    expect_reject(2, 0x10);
    expect_reject(4, 0x10);

    three_images();
    t_case("every switch fails");
    card.switch_errors = 1000;
    boot();
    if (KW_DT_BOOT_NOR)
        expect_start(3, 3, 1, 0);

    three_images();
    t_case("every switch fails, no other medium: reject codes");
    card.switch_errors = 1000;
    put(3, 3, 1, 0);
    memset(slot_at(3, 3), 0xFF, 0x2000);
#ifdef KW_TEST_ENV
    start.media = M;
    boot();
    CHECK(run.outcome == GAVE_UP, "something started");
    for (uint32_t s = 1; s <= 4; s++)
        expect_reject(s, 0x10);
#endif
#endif
}

/* The eMMC is dead in some way: the NOR must get its turn, after at most `ms`. */
static void next_medium(uint32_t ms)
{
#if KW_DT_BOOT_NOR
    boot();
    expect_start(3, 3, 1, 0);
    CHECK(!strcmp(run.touched, "EN"), "devices %s", run.touched);
    CHECK(run.touch_time[1] <= MS(ms), "the NOR after %u ms", (unsigned)(run.touch_time[1] / MS(1)));
#else
    (void)ms;
    boot();
    CHECK(run.outcome == GAVE_UP, "something started");
#endif
}

static void dead_hardware(void)
{
    three_images();
    t_case("no device");
    card.absent = 1;
    next_medium(300);

    three_images();
    t_case("the controller has no clock");
    host.unclocked = 1;
    next_medium(2500);

    three_images();
    t_case("the controller never ends its reset");
    host.reset_stuck = 1;
    next_medium(500);

    three_images();
    t_case("the card clock never starts");
    host.clock_stuck = 1;
    next_medium(300);

    three_images();
    t_case("busy for ever after the first switch");
    card.stuck_busy = 1;
    if (KW_DT_BOOT_EMMC == 1) {
        next_medium(50000);
    } else {
        boot();                                         /* this ROM never switches */
        expect_start(M, 4, 1, 0);
    }

    three_images();
    t_case("DAT0 is low for ever");
    card.stuck_busy = 2;
    next_medium(6500);
}

/* A device that gets through a part of its identification and no further. The next medium has its turn, and the device is
 * idle at the jump all the same: boot() checks that after every start. */
static void half_identified(void)
{
    static const uint32_t cmd[] = { 2, 3, 7 };
    uint32_t n;

    for (n = 0; n < COUNT(cmd); n++) {
        three_images();
        t_case("the answer to CMD%u is always lost", cmd[n]);
        card.mute = cmd[n];
        next_medium(300);
    }
}

static void silicon(void)
{
    three_images();
    t_case("erratum: the controller needs two resets");
    host.reset_twice = 1;
    if (RESET_TWICE) {
        boot();
        expect_start(M, 4, 1, 0);
    } else {
        next_medium(300);                               /* so the model does tell the two silicons apart */
    }
#ifdef KW_DT_HAS_DW_MSHC
    for (uint32_t depth = 8; depth <= 128; depth *= 2) {
        three_images();
        t_case("FIFO of %u words", depth);
        host.fifo_depth = depth;
        boot();
        expect_start(M, 4, 1, 0);
    }
#else
    three_images();
    t_case("card detect input not tied");
    host.card_detect_open = 1;
    next_medium(300);
#ifdef KW_TEST_ENV
    three_images();
    t_case("card detect input not tied, forced by soc_emmc_glue()");
    host.card_detect_open = 1;
    host.glue = 1;
    boot();
    expect_start(M, 4, 1, 0);
#endif
#endif
}
#endif

void test_emmc(void)
{
#if KW_DT_BOOT_EMMC
    places();
    slow_device();
    warm_reset();
    unprotected_answers();
    damaged_answers();
    bad_blocks();
    switches();
    dead_hardware();
    half_identified();
    silicon();
#endif
}
