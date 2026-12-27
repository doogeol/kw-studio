/* kw-bl1 host tests T3, T5: the start of a firmware on trial: recorded before it is loaded, and what happens when
 * it cannot be recorded.
 * kw-bl1 호스트 테스트 T3과 T5는 시험 중인 펌웨어의 시작을 적재 전에 기록하는지, 기록할 수 없으면 어떻게 되는지 확인한다. */
#include "host.h"

/* ---- T3: header, state, mark, read back, and only then the first payload block ----
 * T3에서는 헤더, 상태, 표시, 다시 읽기를 거친 뒤에야 페이로드의 첫 블록을 읽는다. */
void t3_order(void)
{
    uint32_t trials, m, slot, n, w;
    int write, back, load;

    for (trials = 1; trials < 5; trials++)
        for (m = 1; m < 4; m++)
            for (slot = 3; use_trials(trials) && use_medium(m) && slot < 5; slot++)
                for (n = 0; n < trials; n++) {
                    t_case("trials %u, medium %u, slot %u, trial start %u", trials, m, slot, n + 1);
                    put_trial_pair(m, slot, (int)n);
                    rom_block(m, 1, 1, 0);
                    run();
                    expect_start(slot, 2);
                    w = le32(slot_ptr(m, slot) + 512 + 32 + 16 * n);
                    CHECK(w == (le32(slot_ptr(m, slot) + 124) ^ 0x44495254u) && tried_words(m, slot) == n + 1,
                          "tried word %u holds %08X", n, w);
                    write = ev_find(0, EV_WRITE, slot, 1, 1);
                    back = write < 0 ? -1 : ev_find((uint32_t)write, EV_READ, slot, 1, 1);
                    load = ev_find(0, EV_READ, 0, 8, 0xFFFF);
                    CHECK(write >= 0 && back > write && load > back && ev_count(EV_WRITE, 0) == 1,
                          "events: write %d, read back %d, first payload block %d", write, back, load);
                }
}

/* ---- T5: the mark fails: no trial, the confirmed image starts in the same round ----
 * T5에서는 표시가 실패하면 시험하지 않고 같은 회차에 확정 이미지를 시작한다. */
static void no_mark(uint32_t medium, uint32_t slot, const char *what)
{
    static const char *const other[3] = { "", ", alone", ", beside an older unconfirmed one" };
    int alone;

    for (alone = 0; alone < 3; alone++) {                       /* 1 and 2: no confirmed image, so it starts as class U
                                                                 * 1과 2에는 확정 이미지가 없어 U 등급으로 시작한다. */
        t_case("%s: medium %u, slot %u%s%s", what, medium, slot, t_opt.reliable ? "" : ", plain write", other[alone]);
        put_trial_pair(medium, slot, 0);
        if (alone == 1)
            erase_slot(medium, 7 - slot);
        if (alone == 2) {
            set_state(slot_ptr(medium, 7 - slot), 0, 0, 0);
            if (medium == 3)
                nor_tool_wrote(storage_offset(3, 7 - slot), 0x1000);
        }
        emmc_power_on();
        rom_block(medium, 1, 1, 0);
        run();
        expect_start(alone ? slot : 7 - slot, alone ? 3 : 1);
        CHECK(run_.rounds == 0, "started after %u rounds", run_.rounds);
        CHECK(ev_count(EV_WRITE, 0) == 1, "%u writes: a failed one is not repeated", ev_count(EV_WRITE, 0));
        if (!alone)
            CHECK(share()->reject[slot - 1] == 0x02, "the trial slot has code %02X", share()->reject[slot - 1]);
    }
}

/* Both slots on trial. The newer one is damaged and spends its trial; the other cannot be marked and is the last resort.
 * The damaged one must not come up again when the order is made anew.
 * 두 slot 모두 시험 중이다. 새 이미지가 손상되어 시험 기회를 소진했다. 다른 이미지는 표시할 수 없고 마지막 선택지다. 순서를
 * 다시 정해도 손상된 이미지가 다시 후보에 오르면 안 된다. */
static void both_on_trial(uint32_t medium, uint32_t slot)
{
    struct img new = good_image(6), old = good_image(5);

    t_case("both on trial: medium %u, slot %u damaged, slot %u protected", medium, slot, 7 - slot);
    new.trial = old.trial = 1;
    put_image(medium, slot, &new);
    put_image(medium, 7 - slot, &old);
    slot_ptr(medium, slot)[0x1000] ^= 1;
    emmc_k.protect = nor_k.protect = 7 - slot;
    emmc_power_on();
    rom_block(medium, 1, 1, 0);
    run();
    emmc_k.protect = nor_k.protect = 0;
    expect_start(7 - slot, 3);
    expect_rejects(slot == 3 ? 0x21 : 0x01, slot == 3 ? 0x01 : 0x21);
    CHECK(ev_count(EV_WRITE, slot) == 1 && ev_count(EV_WRITE, 7 - slot) == 1 && tried_words(medium, slot) == 1 &&
          !tried_words(medium, 7 - slot), "%u writes to the damaged slot, %u to the other", ev_count(EV_WRITE, slot),
          ev_count(EV_WRITE, 7 - slot));
}

#ifndef T_SHIPPED
static void emmc_marks(uint32_t medium, uint32_t slot)
{
    static const struct { struct emmc_knobs k; const char *what; } c[] = {
        { { .refuse = 1 }, "one negative CRC status" },
        { { .refuse = 1000 }, "every block refused" },
        { { .protect = 1 }, "protected, device ends in tran" },
        { { .protect = 1, .protect_rcv = 1 }, "protected, device stays in rcv" },
        { { .drop_writes = 1 }, "acknowledged, not stored" },
        { { .write_ms = FOR_EVER }, "busy for ever" },
        { { .protect = 1, .protect_rcv = 1, .no_cmd23 = 1 }, "no CMD23, protected, stays in rcv" },
    };
    uint32_t i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        emmc_k = c[i].k;
        if (emmc_k.protect)
            emmc_k.protect = slot;
        no_mark(medium, slot, c[i].what);
    }
    memset(&emmc_k, 0, sizeof(emmc_k));
}

/* Two troubles in one start: the block is refused, and one command after it gets no answer. BL1 starts the device again
 * right after the refusal, so that the one retry of each later read is still there for the second.
 * 한 번의 시작에서 두 문제가 생긴다. 블록이 거부되고 이후 명령 하나가 응답을 받지 못한다. BL1은 거부 직후 장치를 다시
 * 시작한다. 그래야 이후 읽기마다 한 번씩 허용되는 재시도를 두 번째 문제에 쓸 수 있다. */
static void refused_and_lost(uint32_t medium, uint32_t slot)
{
    uint32_t n, total;

    memset(&emmc_k, 0, sizeof(emmc_k));
    emmc_k.refuse = 1000;
    no_mark(medium, slot, "refused");
    put_trial_pair(medium, slot, 0);
    rom_block(medium, 1, 1, 0);
    run();
    total = emmc_seen.cmds;
    for (n = 1; n <= total; n++) {
        emmc_k.lost_at = n;
        put_trial_pair(medium, slot, 0);
        rom_block(medium, 1, 1, 0);
        t_case("layout %u, slot %u: every block refused and command %u of %u lost", medium, slot, n, total);
        run();
        expect_start(7 - slot, 1);
        CHECK(run_.rounds == 0, "started after %u rounds", run_.rounds);
    }
    memset(&emmc_k, 0, sizeof(emmc_k));
}
#endif

/* The state block of a slot cannot be read, although all its words arrive: what a power cut in the write of a state word may
 * leave on an eMMC (contract 4.4). No word is set then: no trial, nothing is written, and the image is the last of its pair.
 * slot의 상태 블록에서 모든 워드를 받아도 읽기는 실패한다. eMMC에 상태 워드를 쓰다가 전원이 끊기면 이럴 수 있다(규약 4.4).
 * 이때는 설정된 워드가 없는 것으로 본다. 시험 부팅도 쓰기도 하지 않으며 같은 쌍에서 이 이미지의 우선순위가 가장 낮다. */
static void lost_state(uint32_t medium, uint32_t slot)
{
    static const char *const other[4] = { "alone", "beside a confirmed image", "beside a higher unconfirmed one",
                                          "beside a higher one that is damaged" };
    static const char *const word[3] = { "no word", "the confirm word", "the trial word" };
    uint32_t partner = 7 - slot, w, o;

    for (w = 0; w < 3; w++)
        for (o = 0; o < 4; o++) {
            struct img im = good_image(5), p = good_image(o == 1 ? 4 : 6);

            t_case("medium %u, slot %u: the state block cannot be read and held %s, %s", medium, slot, word[w], other[o]);
            im.confirmed = w == 1;
            im.trial = w == 2;
            p.confirmed = o == 1;
            put_image(medium, slot, &im);
            put_image(medium, partner, &p);
            if (!o)
                erase_slot(medium, partner);
            if (o == 3)
                slot_ptr(medium, partner)[0x1000] ^= 1;
            if (medium == 3) {
                nor_k.bad_block = storage_offset(3, slot) / 512 + 1;
            } else {                                    /* header, state; an empty slot 3 has no state read
                                                         * 헤더, 상태 순으로 읽는다. slot 3이 비어 있으면 상태는 읽지 않는다. */
                emmc_k.bad_read_at = slot == 3 ? 2 : o ? 4 : 3;
                emmc_k.bad_reads = 2;
                emmc_k.bad_read_whole = 1;
            }
            emmc_power_on();
            rom_block(medium, 1, 1, 0);
            request(0x0A00);
            run();
            expect_start(o == 1 || o == 2 ? partner : slot, o == 1 ? 1 : 3);
            CHECK(run_.rounds == 0 && ev_count(EV_WRITE, 0) == 0, "%u rounds, %u writes", run_.rounds, ev_count(EV_WRITE, 0));
            CHECK(!wdt_seen.armed_s, "the watchdog runs with %u s", wdt_seen.armed_s);
            CHECK(share()->reject[slot - 1] == (o == 1 || o == 2 ? 0x02 : 0x01), "code %02X", share()->reject[slot - 1]);
            memset(&emmc_k, 0, sizeof(emmc_k));
            nor_k.bad_block = 0;
        }
}

void t5_mark_fails(void)
{
    uint32_t slot, medium;

    for (slot = 3; slot < 5; slot++) {
#ifndef T_SHIPPED
        uint32_t m;

        for (m = 1; m < 3; m++)
            for (t_opt.reliable = 0; t_opt.reliable < 2; t_opt.reliable++)
                if (use_medium(m))
                    emmc_marks(m, slot);
        for (m = 1; m < 3; m++)
            if (use_medium(m))
                refused_and_lost(m, slot);
        t_opt.reliable = 1;
#endif
        for (medium = 1; medium < 4; medium++)
            if (use_medium(medium)) {
                both_on_trial(medium, slot);
                lost_state(medium, slot);
            }
        if (use_medium(3)) {
            nor_k.protect = slot;
            no_mark(3, slot, "write protected");
            nor_k.protect = 0;
        }
    }
}
