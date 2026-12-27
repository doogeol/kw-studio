/* kw-bl1 host tests T10: SPI NOR. The model fails the test for an opcode that is not in the list, for a program that is
 * not 4 bytes of a state record, and for a second program of a 16-byte unit; here is what BL1 must send, and when.
 * kw-bl1 호스트 테스트 T10은 SPI NOR를 검사한다. 목록에 없는 opcode, 상태 기록의 4바이트가 아닌 프로그램, 같은 16바이트 단위의
 * 두 번째 프로그램을 만나면 모델이 테스트를 실패로 처리한다. 여기서는 BL1이 언제 무엇을 보내야 하는지 확인한다. */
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

/* The controller loses one byte, anywhere in a trial start: a transfer that is not complete is given up as a whole (the model
 * fails the test for a byte or a read of the data register after it), and a trial image runs only when its start is counted.
 * 시험 시작 중 어느 위치에서든 컨트롤러가 한 바이트를 잃는다. 불완전한 전송은 통째로 포기해야 한다. 이후 한 바이트라도
 * 전송하거나 데이터 레지스터를 읽으면 모델이 테스트를 실패로 처리한다. 시험 이미지는 시작 횟수를 기록한 경우에만 실행한다. */
static void lost_byte(void)
{
    uint32_t n, total, slot;

    put_trial_pair(3, 4, 0);
    rom_block(3, 1, 1, 0);
    run();
    total = spi_bytes;
    CHECK(total > 5 * 516, "%u bytes in a trial start", total);
    for (n = 1; n <= total; n += n < 12 || (n > 2 * 516 && n < 2 * 516 + 12) ? 1 : 37) {
        t_case("byte %u of %u never ends", n, total);
        put_trial_pair(3, 4, 0);
        nor_k.stall_at = n;
        rom_block(3, 1, 1, 0);
        run();
        CHECK(run_.out == OUT_JUMP && run_.rounds == (n > 1 && n < 6), "%u rounds", run_.rounds);
        slot = share()->fw_slot;
        CHECK(slot == 3 || (share()->fw_how == 2 && tried_words(3, 4) == 1), "a trial start that is not counted");
    }
    put_trial_pair(3, 4, 0);
    rom_block(3, 1, 1, 0);
    nor_k.stall_at = 0;
    run();
    for (n = 0; spi_programs_at && n < 9; n++) {                /* 0x06, 0x02, three address bytes, the four bytes
                                                                 * 0x06, 0x02, 주소 3바이트와 해당 4바이트 */
        t_case("byte %u of the program never ends", n);
        put_trial_pair(3, 4, 0);
        nor_k.stall_at = spi_programs_at + n;
        rom_block(3, 1, 1, 0);
        run();
        expect_start(3, 1);
        CHECK(run_.rounds == 0, "%u rounds", run_.rounds);
    }
    put_confirmed_pair(3);
    t_case("a byte of the header never ends");
    nor_k.stall_at = 100;
    rom_block(3, 1, 1, 0);
    run();
    expect_start(4, 1);
    expect_rejects(0x10, 0x01);
    nor_k.stall_at = 0;
}

void t10_nor(void)
{
    uint32_t trials, slot, n;

    if (!use_medium(3))
        return;
    for (trials = 1; trials < 5; trials++)
        for (slot = 3; use_trials(trials) && slot < 5; slot++) {
            put_trial_pair(3, slot, 0);
            for (n = 0; n < trials; n++) {                      /* each start programs a 16-byte unit of its own
                                                                 * 시작할 때마다 별도의 16바이트 단위를 프로그램한다. */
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
    CHECK(now_ms() >= 3 * 10 && now_ms() < 3 * 100, "%.0f ms for 3 rounds", now_ms());
    t_case("the SPI controller has no clock: every register reads 0, which is no flash that is ready");
    nor_k.spi_dead = 2;
    rom_block(3, 1, 1, 0);
    run();
    expect_reset(3);
    expect_rejects(0, 0);
    CHECK(now_ms() >= 3 * 10 && now_ms() < 3 * 100, "%.0f ms for 3 rounds", now_ms());
    nor_k.spi_dead = 0;
    lost_byte();
}
