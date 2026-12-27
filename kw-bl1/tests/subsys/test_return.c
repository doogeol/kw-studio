/* kw-bl1 host tests T13, T14: a BL1 that can start nothing gives the chip back to the ROM, and the watchdog.
 * kw-bl1 호스트 테스트 T13과 T14는 아무것도 시작하지 못한 BL1이 칩을 ROM에 돌려주는 과정과 워치독을 검사한다. */
#include "host.h"

/* ---- T13 ----
 * T13 테스트 */
enum { EMPTY, WRONG_BOARD, NEEDS_NEWER_BL1, NO_MEDIUM, BAD_PAYLOAD, REASONS };
static const char *const reason[REASONS] = { "slots empty", "firmware for another board", "firmware needs a newer BL1",
                                             "no storage device", "payloads damaged" };

static void nothing_to_start(uint32_t m, int why)
{
    struct img im = good_image(1);
    uint32_t slot;
    uint8_t *p;

    im.confirmed = 1;
    if (why == WRONG_BOARD)
        im.board = 0x7777;
    for (slot = 3; slot < 5; slot++) {
        put_image(m, slot, &im);
        p = slot_ptr(m, slot);
        if (why == NEEDS_NEWER_BL1) {
            put32(p + 32, KW_CFG_BL1_VERSION + 1);
            reseal(p);
        }
        if (why == BAD_PAYLOAD)
            p[0x1001] ^= 4;
        if (why == EMPTY)
            erase_slot(m, slot);
    }
    emmc_k.absent = nor_k.absent = why == NO_MEDIUM;
}

/* Contract 10, R4 and R5: the request a BL1 leaves when it asks for recovery.
 * 규약 10의 R4와 R5는 BL1이 복구를 요청하며 남기는 요청이다. */
static const uint8_t r4[12] = { 0x4B, 0x52, 0x51, 0x31, 0x10, 0x00, 0x00, 0x00, 0xEF, 0xFF, 0xFF, 0xFF };
static const uint8_t r5[12] = { 0x4B, 0x52, 0x51, 0x31, 0x10, 0x00, 0x33, 0x00, 0xEF, 0xFF, 0xCC, 0xFF };

void t13_return(void)
{
    uint32_t m, how;
    int why;

    for (m = 1; m < 4; m++)
        for (why = 0; use_medium(m) && why < REASONS; why++)
            for (how = 0; how < 5; how++) {
                t_case("medium %u, %s, BL1 started with how %u", m, reason[why], how);
                nothing_to_start(m, why);
                rom_block(m, how == 4 ? 0 : 1, how, 0);
                if (how == 4)
                    data_ram[12] = (uint8_t)m;
                seal_block();
                request(0x00330000);                            /* check_block(): untouched (on trial), or recovery with 0033 kept (R5)
                                                                 * check_block()으로 시험 중에는 그대로인지, 복구 시 0033을
                                                                 * 유지하는지(R5) 확인한다. */
                run();
                expect_reset(how == 2 ? 1 : 3);
                if (how != 2)
                    CHECK(!memcmp(data_ram + 36, r5, 12), "the request is not R5");
            }
    if (use_medium(1)) {
        nothing_to_start(1, EMPTY);
        t_case("recovery over a request with seconds and low bits");
        rom_block(1, 1, 1, 0);
        request(0xABCD0A07);
        run();
        expect_reset(3);
        CHECK(le32(data_ram + 40) == 0xABCD0010u, "the request is %08X", le32(data_ram + 40));
        t_case("recovery over a request with a wrong check");
        rom_block(1, 1, 1, 0);
        request(0x00330000);
        put32(data_ram + 44, 0);
        run();
        expect_reset(3);
        CHECK(!memcmp(data_ram + 36, r4, 12), "the request is not R4");
    }
    emmc_k.absent = nor_k.absent = 0;
#ifndef T_SHIPPED
    nothing_to_start(1, EMPTY);
    for (t_opt.rounds = 1; t_opt.rounds < 6; t_opt.rounds++) {
        t_case("%u rounds", t_opt.rounds);
        rom_block(1, 1, 1, 0);
        run();
        expect_reset(t_opt.rounds);
    }
    t_opt.rounds = 3;
    t_case("BL1 on trial with a stream");
    t_opt.stream = 1;
    rom_block(1, 1, 2, 0);
    run();
    expect_reset(1);
    t_case("confirmed BL1 with a stream goes on for ever");
    rom_block(1, 1, 1, 0);
    run_.max_rounds = 8;
    run();
    run_.max_rounds = 100;
    CHECK(run_.out == OUT_ROUNDS, "it gave up after %u rounds", run_.rounds);
    t_opt.stream = 0;
#endif
}

#ifndef T_SHIPPED
/* ---- T14: armed for a trial start only, with the seconds of the request before the constant of the board ----
 * The watchdog of model_wdt.c bites after 50 ms without service, in every start of every test.
 * T14는 시험 시작 때만 워치독을 설정하고 보드 상수보다 요청의 시간(초)을 우선하는지 확인한다. 모든 테스트의 매 시작에서
 * model_wdt.c의 워치독은 50 ms 동안 서비스가 없으면 작동한다. */
static void trial_seconds(uint32_t m, uint32_t cmd, uint32_t constant, uint32_t want, int trial)
{
    t_case("medium %u: request %08X, constant %u, %s start", m, cmd, constant, trial ? "trial" : "confirmed");
    t_opt.trial_wdt_s = constant;
    if (trial)
        put_trial_pair(m, 4, 0);
    else
        put_confirmed_pair(m);
    rom_block(m, 1, 1, 0);
    if (cmd)
        request(cmd);
    run();
    expect_start(trial ? 4 : 3, trial ? 2 : 1);
    CHECK(wdt_seen.armed_s == want, "armed with %u s, expected %u", wdt_seen.armed_s, want);
    CHECK((share()->flags & 4) == (want ? 4 : 0), "flags %02X", share()->flags);
    if (cmd)
        CHECK(!(le32(data_ram + 40) & 0xFF00u), "the seconds are still in the request");
    t_opt.trial_wdt_s = 0;
}

void t14_watchdog(void)
{
    uint32_t m;
    struct img big = good_image(3);

    t_opt.wdt_present = 1;
    for (m = 1; m < 4; m++) {
        use_medium(m);
        trial_seconds(m, 0x00000A00, 0, 10, 1);
        trial_seconds(m, 0xFFFFFF00, 0, 255, 1);
        trial_seconds(m, 0x00000A00, 7, 10, 1);
        trial_seconds(m, 0x00000A00, 0, 0, 0);
        trial_seconds(m, 0x00000A00, 7, 0, 0);
        trial_seconds(m, 0, 7, 7, 1);
        trial_seconds(m, 0x55000000, 7, 7, 1);
        trial_seconds(m, 0, 0, 0, 1);
        t_case("medium %u: the largest image, 50 ms", m);
        big.size = KW_BL1_BASE - KW_DT_CODE_RAM_BASE;
        put_image(m, 3, &big);
        erase_slot(m, 4);
        rom_block(m, 1, 1, 0);
        run();
        expect_start(3, 3);
    }
    t_case("a trial start on a chip without watchdog");
    use_medium(1);
    t_opt.wdt_present = 0;
    put_trial_pair(1, 4, 0);
    rom_block(1, 1, 1, 0);
    request(0xA00);
    run();
    expect_start(4, 2);
    CHECK(!(share()->flags & 4), "flag 2 without a watchdog");
    t_opt.wdt_present = 1;
    t_case("the mark fails: no trial, no watchdog");
    emmc_k.refuse = 1;
    put_trial_pair(1, 4, 0);
    rom_block(1, 1, 1, 0);
    request(0xA00);
    run();
    emmc_k.refuse = 0;
    expect_start(3, 1);
    CHECK(!wdt_seen.armed_s, "armed for a confirmed start");
    /* The model cannot see a CRC or a delay that forgets the service: count the calls.
     * 모델은 CRC 계산이나 지연에서 서비스를 빠뜨려도 알 수 없으므로 호출 횟수를 센다. */
    {
        static uint8_t zeros[65536];

        t_case("a CRC serves the watchdog every 4 KiB");
        kicks_seen = 0;
        kw_crc32(zeros, sizeof(zeros));
        CHECK(kicks_seen >= 16, "%u times in 64 KiB", kicks_seen);
        t_case("a delay serves it every millisecond");
        kicks_seen = 0;
        kw_delay_ms(100);
        CHECK(kicks_seen >= 100, "%u times in 100 ms", kicks_seen);
    }
}
#endif
