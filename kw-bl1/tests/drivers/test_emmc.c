/* kw-bl1 host tests T9: the eMMC driver on the host controller of this build: every place, every addressing, and a
 * device that misbehaves once at any position of a start. */
#include "host.h"

static void start_again(uint32_t m, const char *what)           /* version 5 in slot 3 has to start */
{
    rom_block(m, 1, 1, 0);
    run();
    expect_start(3, 1);
    CHECK(run_.rounds == 0, "%s: only after %u rounds", what, run_.rounds);
}

/* CMD25 after CMD23 where the device takes it, CMD24 where not or where BL1 is built for plain writes. */
static void which_write(uint32_t m, uint32_t slot)
{
    static const char *const answer[4] = { "accepted", "refused", "answered with an error", "answered with another error" };
    uint32_t reliable, refused, rel;

    for (reliable = 0; reliable < 2; reliable++)
        for (refused = 0; refused < 4; refused++) {
            t_case("write: layout %u, slot %u, %s addresses, reliable %u, CMD23 %s", m, slot, emmc_k.by_byte ? "byte" : "sector",
                   reliable, answer[refused]);
            t_opt.reliable = reliable;
            emmc_k.no_cmd23 = (int)refused;
            rel = reliable && !refused;
            put_trial_pair(m, slot, 0);
            rom_block(m, 1, 1, 0);
            run();
            expect_start(slot, 2);
            CHECK(emmc_seen.idx[25] == rel && emmc_seen.idx[24] == !rel && emmc_seen.idx[23] == reliable,
                  "CMD23 %u, CMD24 %u, CMD25 %u times", emmc_seen.idx[23], emmc_seen.idx[24], emmc_seen.idx[25]);
            CHECK(tried_words(m, slot) == 1, "the tried word is not in the slot");
        }
    t_opt.reliable = 1;
    emmc_k.no_cmd23 = 0;
    t_case("write: layout %u, slot %u, the device programs for 2.5 s", m, slot);        /* the bound is 3 s */
    emmc_k.write_ms = 2500;
    put_trial_pair(m, slot, 0);
    rom_block(m, 1, 1, 0);
    run();
    expect_start(slot, 2);
    emmc_k.write_ms = 0;
}

/* One command without effect, at every position of a start: the same image, in the first round. */
static void lost_commands(uint32_t m)
{
    uint32_t n, total, how;
    static const char *const kind[3] = { "not seen by the device", "answer lost", "not taken by the host" };

    put_confirmed_pair(m);
    t_case("layout %u: a good start", m);
    start_again(m, "good");
    total = emmc_seen.cmds;
    CHECK(total > 10 && !emmc_seen.idx[23] && !emmc_seen.idx[24] && !emmc_seen.idx[25], "%u commands, or a write", total);
    CHECK(!emmc_seen.idx[6] == (m == 2), "%u CMD6 with layout %u", emmc_seen.idx[6], m);
    for (how = 0; how < 2u + (uint32_t)emmc_host_is_dw; how++)
        for (n = 1; n <= total; n++) {
            t_case("layout %u, %s addresses: command %u of %u %s", m, emmc_k.by_byte ? "byte" : "sector", n, total, kind[how]);
            emmc_k.lost_at = how < 2 ? n : 0;
            emmc_k.lost_done = how == 1;
            emmc_k.hle_at = how == 2 ? n : 0;
            start_again(m, kind[how]);
            if (how == 2)
                CHECK(emmc_seen.last == 0 && emmc_state() == ST_IDLE, "after host refusal: last CMD%u, state %d",
                      emmc_seen.last, emmc_state());
        }
    emmc_k.lost_at = emmc_k.hle_at = 0;
}

/* How many more CMD0 a start needs when the answer to its command n is damaged. An identification is CMD0, 1, 2, 3, 7. One that
 * breaks off at the last three ends with a CMD0 of its own, and everything begins again; a damaged answer to CMD1 costs one CMD0.
 * A device that says "byte addresses" is identified twice, and between the two it has to refuse a block: CMD17, in the boot areas
 * behind CMD6, 13, 6, 13. A damaged answer to that CMD17 is a refusal as well. */
static uint32_t more_resets(uint32_t m, uint32_t n)
{
    const uint32_t between = m == 1 ? 5 : 1;

    if (n <= 5)
        return n <= 2 ? 1 : 2;
    if (!emmc_k.by_byte)
        return 1;
    n -= 5;
    if (n <= between)
        return n == between ? 0 : 2;
    n -= between;
    return n <= 2 ? 1 : n <= 5 ? 3 : 2;
}

/* The host reports one answer as damaged, at every position: BL1 may use no such answer, so it begins again with CMD0. */
static void damaged_answers(uint32_t m)
{
    uint32_t n, total, resets, hit = 0, ids = emmc_k.by_byte ? 2 : 1;

    put_confirmed_pair(m);
    t_case("layout %u: a good start", m);
    start_again(m, "good");
    total = emmc_seen.cmds;
    resets = emmc_seen.idx[0];
    for (emmc_k.bad_answer_kind = 0; emmc_k.bad_answer_kind < 2; emmc_k.bad_answer_kind++)
        for (n = 1; n <= total; n++) {
            t_case("layout %u: answer to command %u of %u with a wrong %s", m, n, total, emmc_k.bad_answer_kind ? "end bit" : "CRC");
            emmc_k.bad_answer_at = n;
            start_again(m, "damaged answer");
            CHECK(emmc_seen.idx[0] == resets + emmc_seen.bad_answers * more_resets(m, n),
                  "CMD0 sent %u times, in a good start %u", emmc_seen.idx[0], resets);
            hit += emmc_seen.bad_answers;
        }
    CHECK(resets == ids + 1 && hit == 2 * total - 2 * resets - ids, "%u damaged answers of %u commands", hit, total);  /* CMD1: no CRC */
    emmc_k.bad_answer_at = 0;
    emmc_k.bad_answer_kind = 0;
}

/* The device refuses to change the boot area, which only its status tells (contract 3.1: no SWITCH_ERROR). What BL1 then
 * reads would be the other copy, so it has to begin again. */
static void refused_switch(uint32_t m)
{
    uint32_t n, total;

    put_confirmed_pair(m);
    t_case("layout %u: a good start", m);
    start_again(m, "good");
    total = emmc_seen.switches;
    CHECK(!total == (m == 2), "%u switches with layout %u", total, m);
    for (n = 1; n <= total; n++) {
        t_case("layout %u: switch %u of %u refused", m, n, total);
        emmc_k.switch_error_at = n;
        start_again(m, "refused switch");
        expect_rejects(0x01, 0x02);
    }
    emmc_k.switch_error_at = 0;
    put_trial_pair(m, 4, 0);
    rom_block(m, 1, 1, 0);
    run();
    total = emmc_seen.switches;
    for (n = 1; n <= total; n++) {
        t_case("layout %u, trial: switch %u of %u refused", m, n, total);
        put_trial_pair(m, 4, 0);
        emmc_k.switch_error_at = n;
        rom_block(m, 1, 1, 0);
        run();
        expect_start(4, 2);
        CHECK(run_.rounds == 0 && tried_words(m, 4) == 1, "%u rounds, %u tried words", run_.rounds, tried_words(m, 4));
    }
    if (total) {
        t_case("layout %u: every switch refused", m);
        put_confirmed_pair(m);
        emmc_k.switch_error_at = FOR_EVER;
        rom_block(m, 1, 1, 0);
        run();
        expect_reset(3);
        if (emmc_k.by_byte)
            expect_rejects(0, 0);                       /* it cannot be asked whether it takes byte addresses: not opened */
        else
            expect_rejects(0x10, 0x10);
    }
    emmc_k.switch_error_at = 0;
}

/* The same during a trial start. A lost write command costs the trial, never the record: a trial image runs only when
 * its start is counted. */
static void lost_in_trial(uint32_t m)
{
    uint32_t n, total, how;

    put_trial_pair(m, 4, 0);
    rom_block(m, 1, 1, 0);
    run();
    total = emmc_seen.cmds;
    for (how = 0; how < 4; how++)
        for (n = 1; n <= total; n++) {
            t_case("layout %u, trial: command %u of %u, kind %u", m, n, total, how);
            put_trial_pair(m, 4, 0);
            emmc_k.lost_at = how < 2 ? n : 0;
            emmc_k.lost_done = how == 1;
            emmc_k.bad_answer_at = how >= 2 ? n : 0;
            emmc_k.bad_answer_kind = how == 3;
            rom_block(m, 1, 1, 0);
            run();
            CHECK(run_.out == OUT_JUMP && run_.rounds == 0, "nothing started in the first round");
            CHECK(!emmc_seen.idx[24], "a command fault caused a plain write on a reliable device");
            if (share()->fw_slot == 4)
                CHECK(share()->fw_how == 2 && tried_words(m, 4) == 1, "a trial start that is not counted");
            else
                expect_start(3, 1);
        }
    emmc_k.lost_at = emmc_k.bad_answer_at = 0;
    emmc_k.bad_answer_kind = emmc_k.lost_done = 0;
}

/* Block reads that fail: once anywhere = read again; twice = the reject code and the other slot. The state block, read 2 and 4, has
 * no code: without it the image counts as unconfirmed (contract 2.3). */
static void bad_blocks(uint32_t m)
{
    static const char *const what[4] = { "has a wrong CRC", "gives no data", "has no start bit", "has a wrong end bit" };
    uint32_t n;
    int kind;

    put_confirmed_pair(m);
    for (kind = 0; kind < 4; kind++) {
        emmc_k.bad_read_kind = kind;
        emmc_k.bad_reads = 1;
        for (n = 1; n <= 7; n++) {                              /* 2 blocks of each slot, 3 of the payload */
            t_case("layout %u: block read %u %s", m, n, what[kind]);
            emmc_k.bad_read_at = n;
            start_again(m, "bad block");
        }
        emmc_k.bad_reads = 2;
        for (n = 1; n <= 7; n++) {
            t_case("layout %u: block read %u fails twice", m, n);
            emmc_k.bad_read_at = n;
            rom_block(m, 1, 1, 0);
            run();
            expect_start(n < 3 || n > 4 ? 4 : 3, 1);
            expect_rejects(n == 1 ? 0x10 : n == 2 ? 0x02 : n > 4 ? 0x20 : 0x01, n < 3 || n > 4 ? 0x01 : n == 3 ? 0x10 : 0x02);
        }
    }
    emmc_k.bad_reads = 0;
    emmc_k.bad_read_kind = 0;
}

/* What a warm reset can leave behind: the device goes on until it gets clocks and CMD0. */
static void warm_resets(uint32_t m)
{
    static const struct { int state; uint32_t area, busy; const char *what; } c[] = {
        { ST_TRAN, 0, 0, "in tran" },               { ST_TRAN, 2, 0, "in tran, boot area 2 selected" },
        { ST_PRG, 1, 50, "programming" },           { ST_PRG, 0, FOR_EVER, "busy until CMD0" },
        { ST_DATA, 0, FOR_EVER, "inside a block to the host" }, { ST_RCV, 1, 0, "waiting for a block" },
        { ST_STBY, 0, 0, "in stby" },               { ST_READY, 0, 0, "in ready" },
    };
    uint32_t i;

    put_confirmed_pair(m);
    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        t_case("layout %u: device left %s", m, c[i].what);
        emmc_leave(c[i].state, c[i].area, c[i].busy);
        start_again(m, "warm reset");
    }
}

static void identification(uint32_t m)
{
    put_confirmed_pair(m);
    t_case("layout %u: ready after 900 answers", m);
    emmc_power_on();
    emmc_k.ready_after = 900;
    start_again(m, "slow device");
    t_case("layout %u: the first 50 CMD1 stay without answer", m);      /* as many as contract 3.1 grants */
    emmc_power_on();
    emmc_k.ready_after = 0;
    emmc_k.silent_first = 100;                                          /* a CMD0 goes before each of them */
    start_again(m, "supply rises");
    CHECK(emmc_seen.inits == (emmc_k.by_byte ? 2 : 1), "it took %u identifications", emmc_seen.inits);
    t_case("layout %u: never ready", m);
    emmc_k.silent_first = 0;
    emmc_k.ready_after = FOR_EVER;
    rom_block(m, 1, 1, 0);
    run();
    expect_reset(3);
    t_case("layout %u: no device", m);
    emmc_k.ready_after = 0;
    emmc_k.absent = 1;
    rom_block(m, 1, 1, 0);
    run();
    expect_reset(3);
    CHECK(emmc_seen.inits == 6 && emmc_seen.idx[1] >= 50 * 6 && emmc_seen.idx[1] <= 51 * 6,
          "%u CMD1 in %u identifications of an absent device", emmc_seen.idx[1], emmc_seen.inits);
    emmc_k.absent = 0;
    emmc_power_on();
}

/* A host or a data line that is dead costs seconds, not minutes: BL1 has other places to look, and the ROM waits. */
static void dead_hardware(uint32_t m)
{
    put_confirmed_pair(m);
    for (emmc_k.host_dead = 1; emmc_k.host_dead < 12; emmc_k.host_dead++) {
        t_case("layout %u: the host controller has no clock from command %u on", m, emmc_k.host_dead);
        rom_block(m, 1, 1, 0);
        run();
        expect_reset(3);
        CHECK(now_ms() < 3 * 4 * 1000, "%.0f ms for 3 rounds", now_ms());       /* a lost command costs a second */
    }
    emmc_k.host_dead = 0;
    if (emmc_host_is_dw) {                                      /* the other host does not look at DAT0 for a CMD0 */
        t_case("layout %u: DAT0 stays low", m);
        emmc_k.dat0_stuck = 1;
        rom_block(m, 1, 1, 0);
        run();
        expect_reset(3);
        CHECK(now_ms() < 3 * 2 * 4500, "%.0f ms for 3 rounds", now_ms());
        emmc_k.dat0_stuck = 0;
    }
    emmc_power_on();
}

/* The answer to CMD1 has no CRC. Without its bit 30 every block number would go out as 512 times itself, a write as well; the
 * storage of the model refuses such a place. */
static void lost_bit30(uint32_t m)
{
    uint32_t n;

    for (n = 1; n < 3 && !emmc_k.by_byte; n++) {
        t_case("layout %u: answer %u to CMD1 without bit 30, start", m, n);
        emmc_k.bit30_lost_at = n;
        put_confirmed_pair(m);
        start_again(m, "bit 30 lost");
        t_case("layout %u: answer %u to CMD1 without bit 30, trial", m, n);
        put_trial_pair(m, 4, 0);
        rom_block(m, 1, 1, 0);
        run();
        expect_start(4, 2);
        CHECK(tried_words(m, 4) == 1, "the tried word is not in the slot");
    }
    emmc_k.bit30_lost_at = 0;
}

void t9_emmc(void)
{
    uint32_t m, slot;

    for (emmc_k.by_byte = 0; emmc_k.by_byte < 2; emmc_k.by_byte++)
        for (m = 1; m < 3; m++) {
            use_medium(m);
            for (slot = 3; slot < 5; slot++)
                which_write(m, slot);
            lost_commands(m);
            damaged_answers(m);
            refused_switch(m);
            lost_in_trial(m);
            bad_blocks(m);
            warm_resets(m);
            identification(m);
            dead_hardware(m);
            lost_bit30(m);
        }
}
