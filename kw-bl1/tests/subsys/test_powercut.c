/* kw-bl1 host tests T4: the supply fails before, during or after the one write of a trial start (contract 4.4). Nothing
 * but the tried word (NOR) or the state block (eMMC) may have changed, and the next starts have to go on from what is
 * there: word not set = the trial again, word set = counted, block unreadable = no trial any more. Whatever happens, the
 * confirmed image is reached after at most the allowed number of trial starts. */
#include "host.h"

enum { NOT_SET, SET, GARBAGE };

static void next_starts(uint32_t m, uint32_t slot, uint32_t trials, uint32_t counted, int left)
{
    uint32_t n = counted + (left == SET);

    if (left == GARBAGE)
        n = trials;
    for (; n < trials; n++) {
        rom_block(m, 1, 1, 0);
        run();
        expect_start(slot, 2);
        CHECK(tried_words(m, slot) == n + 1, "%u tried words after trial start %u", tried_words(m, slot), n + 1);
    }
    rom_block(m, 1, 1, 0);
    run();
    expect_start(7 - slot, 1);
    CHECK(ev_count(EV_WRITE, 0) == 0, "a write without a trial");
}

/* One trial start that is cut, then the starts after it. [from, to) = the only bytes of the slot that may change. */
static void cut(uint32_t m, uint32_t slot, uint32_t trials, uint32_t counted, uint32_t from, uint32_t to, int left)
{
    uint32_t inside, outside;

    put_trial_pair(m, slot, (int)counted);
    storage_save(m);
    emmc_power_on();
    rom_block(m, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_CUT, "no write: nothing was cut");
    inside = storage_changed(m, slot, from, to, &outside);
    CHECK(!outside, "%u bytes changed outside the written %s", outside, m == 3 ? "word" : "block");
    CHECK(left == NOT_SET || inside, "nothing was written");
    CHECK(left == GARBAGE || tried_words(m, slot) == counted + (left == SET), "%u tried words", tried_words(m, slot));
    emmc_k.cut = nor_k.cut = CUT_NONE;
    emmc_power_on();
    next_starts(m, slot, trials, counted, left);
}

static void nor_cuts(uint32_t slot, uint32_t trials, uint32_t counted)
{
    uint32_t k, word, bits, at = 512 + 32 + 16 * counted;

    put_trial_pair(3, slot, (int)counted);
    word = ~(le32(slot_ptr(3, slot) + 124) ^ 0x44495254u);      /* the bits a program has to clear */
    for (bits = 0; word; word &= word - 1)
        bits++;
    for (k = 0; k <= 34; k++) {                                 /* 0..32 bits cleared, then before and after the program */
        t_case("NOR slot %u, trials %u, %u counted, cut %u", slot, trials, counted, k);
        nor_k.cut = k == 33 ? CUT_BEFORE : k == 34 ? CUT_AFTER : CUT_GARBAGE;
        nor_k.cut_bits = k;
        cut(3, slot, trials, counted, at, at + 4, k == 34 || (k < 33 && k >= bits) ? SET : NOT_SET);
    }
}

/* A part that takes no second program of a unit, not even after a cut one (contract 2.5 allows such parts). The unit of
 * the torn word is lost until the next erase, so there is no trial any more, but the confirmed image starts. */
static void nor_unit_lost(uint32_t slot, uint32_t trials, uint32_t counted)
{
    uint32_t k, round;

    nor_k.one_program = 1;
    for (k = 0; k < 8; k++) {
        t_case("NOR with one program per unit, slot %u, trials %u, %u counted, cut %u", slot, trials, counted, k);
        put_trial_pair(3, slot, (int)counted);
        nor_k.cut = CUT_GARBAGE;
        nor_k.cut_bits = k;
        rom_block(3, 1, 1, 0);
        run();
        CHECK(run_.out == OUT_CUT, "no write: nothing was cut");
        nor_k.cut = CUT_NONE;
        for (round = 0; round < 2; round++) {
            rom_block(3, 1, 1, 0);
            run();
            expect_start(7 - slot, 1);
            CHECK(run_.rounds == 0 && tried_words(3, slot) == counted, "%u rounds, %u tried words", run_.rounds,
                  tried_words(3, slot));
        }
    }
    nor_k.one_program = 0;
}

static void emmc_cuts(uint32_t m, uint32_t slot, uint32_t trials, uint32_t counted)
{
    static const struct { int cut, left; uint32_t reliable; const char *when; } c[] = {
        { CUT_BEFORE, NOT_SET, 0, "before a plain write" },     { CUT_GARBAGE, GARBAGE, 0, "during a plain write" },
        { CUT_AFTER, SET, 0, "after a plain write" },           { CUT_BEFORE, NOT_SET, 1, "before a reliable write" },
        { CUT_OLD, NOT_SET, 1, "during a reliable write, old block" }, { CUT_NEW, SET, 1, "during a reliable write, new block" },
        { CUT_AFTER, SET, 1, "after a reliable write" },
    };
    uint32_t i, plain;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++)
        for (plain = 0; plain < 2 - c[i].reliable; plain++) {
            t_case("eMMC layout %u, slot %u, trials %u, %u counted, %s%s", m, slot, trials, counted, c[i].when,
                   plain ? ", device without CMD23" : "");
#ifndef T_SHIPPED
            t_opt.reliable = c[i].reliable || plain;            /* plain: built for reliable writes, the device refuses */
#endif
            if (KW_CFG_BL1_EMMC_RELIABLE != (c[i].reliable || plain))
                continue;
            emmc_k.no_cmd23 = (int)plain;
            emmc_k.cut = c[i].cut;
            cut(m, slot, trials, counted, 512, 1024, c[i].left);
            emmc_k.no_cmd23 = 0;
        }
}

void t4_power_cut(void)
{
    uint32_t trials, counted, slot, m;

    for (trials = 1; trials < 3; trials++)
        for (slot = 3; use_trials(trials) && slot < 5; slot++)
            for (counted = 0; counted < trials; counted++) {
                if (use_medium(3)) {
                    nor_cuts(slot, trials, counted);
                    nor_unit_lost(slot, trials, counted);
                }
                for (m = 1; m < 3; m++)
                    if (use_medium(m))
                        emmc_cuts(m, slot, trials, counted);
            }
}
