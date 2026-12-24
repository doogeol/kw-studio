/* kw-bl1 host tests T10: SPI NOR. The model fails the test for an opcode that is not in the list, for a program that is
 * not 4 bytes of a state record, and for a second program of a 16-byte unit; here is what BL1 must send, and when. */
#include "host.h"

static uint32_t opcode(uint32_t code)
{
    uint32_t i, n = 0;

    for (i = 0; i < ev_n; i++)
        n += ev[i].kind == EV_OPCODE && ev[i].n == code;
    return n;
}

static void start(uint32_t slot, uint32_t how)
{
    int wake, reset;

    rom_block(3, 1, 1, 0);
    run();
    expect_start(slot, how);
    CHECK(run_.rounds == 0, "only after %u rounds", run_.rounds);
    wake = ev_find(0, EV_OPCODE, 0, 0xAB, 0xAB);
    reset = ev_find(0, EV_OPCODE, 0, 0x66, 0x66);
    CHECK(wake == 0 && reset == 1 && ev[2].n == 0x99 && ev[3].n == 0x05, "the start is not 0xAB, 0x66, 0x99, 0x05");
    CHECK(opcode(0x06) == (how == 2) && opcode(0x02) == (how == 2) && nor_programs == (how == 2),
          "0x06 %u times, 0x02 %u times", opcode(0x06), opcode(0x02));
}

void t10_nor(void)
{
    uint32_t trials, slot, n;

    if (!use_medium(3))
        return;
    for (trials = 1; trials < 5; trials++)
        for (slot = 3; use_trials(trials) && slot < 5; slot++) {
            put_trial_pair(3, slot, 0);
            for (n = 0; n < trials; n++) {                      /* each start programs a 16-byte unit of its own */
                t_case("trials %u, slot %u, trial start %u", trials, slot, n + 1);
                start(slot, 2);
                CHECK(tried_words(3, slot) == n + 1, "%u tried words", tried_words(3, slot));
            }
            t_case("trials %u, slot %u, after the last trial start", trials, slot);
            start(7 - slot, 1);
        }
    put_confirmed_pair(3);
    t_case("a normal start");
    start(3, 1);
    t_case("left in deep power-down");
    nor_k.deep = 1;
    start(3, 1);
    nor_k.deep = 0;
    t_case("an erase runs for another 400 ms");
    nor_k.busy_ms = 400;
    start(3, 1);
    t_case("busy for ever");
    nor_k.busy_ms = FOR_EVER;
    rom_block(3, 1, 1, 0);
    run();
    expect_reset(3);
    CHECK(!opcode(0x03) && !opcode(0x06), "read or write of a busy flash");
    nor_k.busy_ms = 0;
    t_case("no flash");
    nor_k.absent = 1;
    rom_block(3, 1, 1, 0);
    run();
    expect_reset(3);
    nor_k.absent = 0;
    t_case("a program never ends");
    put_trial_pair(3, 4, 0);
    nor_k.prog_busy = 1;
    rom_block(3, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_RESET && opcode(0x02) == 1, "a flash that stays busy was used further");
    nor_k.prog_busy = 0;
    t_case("the SPI controller never finishes a byte: 10 ms each, and the watchdog of 50 ms stays quiet");
    nor_k.spi_dead = 1;
    rom_block(3, 1, 1, 0);
    run();
    expect_reset(3);
    CHECK(now_ms() >= 3 * 500 * 2 * 10, "%.0f ms for 3 rounds of 500 status reads", now_ms());
    nor_k.spi_dead = 0;
}
