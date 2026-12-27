/* kw-bl1 host tests T7, T8, T11: what BL1 makes of the information block, which work-arounds it runs, and which RAM
 * it leaves alone. run() compares every byte of RAM after every start of every test; the cases here are those where
 * something could go wrong.
 * kw-bl1 호스트 테스트 T7, T8, T11은 BL1이 정보 블록을 어떻게 처리하고 어떤 오류 우회 방법을 실행하며 어느 RAM을 그대로 두는지
 * 검사한다. 모든 테스트에서 시작할 때마다 run()이 끝에서 RAM의 모든 바이트를 대조한다. 여기서는 문제가 생길 수 있는 경우를
 * 다룬다. */
#include "host.h"

#ifndef T_SHIPPED
/* ---- T7 ----
 * T7 테스트 */
static const struct kw_share *start_with(uint32_t slot, uint32_t how)
{
    run();
    expect_start(slot, how);
    return share();
}

static void no_valid_block(void)
{
    const struct kw_share *s;
    uint32_t i;
    static const char *const what[] = { "r0 wrong", "r1 wrong", "CRC wrong", "version 2 and r1 wrong",
                                       "version 0", "version 0, CRC right" };

    for (i = 0; i < 6; i++) {
        t_case("no valid block: %s", what[i]);
        rom_block(2, 2, 2, 0x07);
        run_.r0 = i == 0 ? KW_DT_DATA_RAM_BASE + 4 : KW_DT_DATA_RAM_BASE;
        run_.r1 = i == 1 || i == 3 ? 0x4342574Cu : 0x4342574Bu;
        if (i == 2)
            data_ram[20] ^= 0x40;
        if (i == 3)
            data_ram[4] = 2;
        if (i > 3)                                              /* no contract has it: 5.2 counts from 1, 8.4 upwards
                                                                 * 어떤 규약에도 이 값은 없다. 5.2는 1부터 세고 8.4에서는
                                                                 * 위로만 올라간다. */
            data_ram[4] = 0;
        if (i == 5)
            seal_block();
        s = start_with(3, 1);
        CHECK(s->rom == 0 && s->cores == 1 && s->bl1_slot == 0 && s->bl1_how == 0 && s->bl1_version == 0 && s->clk_hz == 0,
              "the new block says more than BL1 knows");
        CHECK(s->medium == 1 && s->flags == 0, "medium %u, flags %02X", s->medium, s->flags);
    }
    run_.r0 = KW_DT_DATA_RAM_BASE;
    run_.r1 = 0x4342574Bu;
}

/* A ROM of a later contract: BL1 starts the firmware and leaves every byte as it was; check_block() compares. BL1 works on
 * a block of its own then, which start code clears on the chip but nothing clears between two starts in this program:
 * after the first case it still names the medium of the case before, so all of them use medium 1.
 * 이후 규약의 ROM이다. BL1은 펌웨어를 시작하고 모든 바이트를 그대로 둔다. check_block()이 이를 비교한다. 이때 BL1은 자체
 * 블록을 쓴다. 칩에서는 시작 코드가 이를 지우지만 이 프로그램에서는 두 번의 시작 사이에 아무도 지우지 않는다. 첫 케이스 뒤에는
 * 직전 매체 이름이 남으므로 모두 매체 1을 쓴다. */
static void later_contract(void)
{
    static const struct { uint32_t version, medium, how; int crc_ok, req; const char *what; } c[] = {
        { 2, 3, 1, 1, 0, "version 2, CRC right, another medium" },
        { 3, 1, 2, 0, 1, "version 3, CRC of another kind, request valid" },
        { 0xFFFFFFFF, 1, 1, 0, 0, "version 0xFFFFFFFF" },
    };
    uint32_t i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        t_case("later contract: %s", c[i].what);
        rom_block(c[i].medium, 1, c[i].how, 0);
        put32(data_ram + 4, c[i].version);
        if (c[i].crc_ok)
            seal_block();
        if (c[i].req)
            request(0x00FF0A00);
        run();
        CHECK(run_.out == OUT_JUMP && run_.entry == KW_DT_CODE_RAM_BASE, "the firmware did not start");
        CHECK(ev_find(0, EV_READ, 3, 8, 8) >= 0 && storage_medium == 1, "slot 3 of medium 1 was not loaded");
    }
    t_case("later contract: nothing to start");
    erase_slot(1, 3);
    erase_slot(1, 4);
    rom_block(1, 1, 1, 0);
    put32(data_ram + 4, 2);
    run();
    expect_reset(3);
    put_confirmed_pair(1);
}

static void media(void)
{
    static const struct { uint32_t rom, board, layout, want; } c[] = {
        { 1, 3, 1, 1 }, { 3, 1, 1, 3 }, { 2, 3, 2, 2 },         /* the medium the ROM names / ROM이 지정한 매체 */
        { 4, 1, 1, 1 }, { 4, 3, 1, 3 }, { 4, 2, 2, 2 },         /* BL1 came by stream: the storage of the board
                                                                 * BL1이 스트림으로 왔으므로 보드의 저장장치를 쓴다. */
        { 0, 3, 1, 3 }, { 0x10, 1, 1, 1 },                      /* no medium of the table: the same / 표에 없는 매체도 같다. */
    };
    uint32_t i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        t_case("medium %u of the ROM, %u of the board", c[i].rom, c[i].board);
        t_opt.emmc = c[i].layout;
        t_opt.board_medium = c[i].board;
        put_confirmed_pair(c[i].want);
        rom_block(c[i].rom, c[i].rom == 4 ? 0 : 1, c[i].rom == 4 ? 4 : 1, 0);
        start_with(3, 1);
        CHECK(share()->medium == c[i].want && storage_medium == c[i].want, "medium %u in the block, read from %u",
              share()->medium, storage_medium);
    }
    t_opt.emmc = t_opt.board_medium = 1;
}

/* The ROM names no storage medium: BL1 came by its stream, or no ROM ran. The firmware may be on any medium this BL1 can
 * read, so all of them are searched in every round, that of the board first. A medium the ROM does name is the only one.
 * BL1이 ROM의 스트림으로 왔거나 ROM이 실행되지 않아 ROM이 저장 매체를 지정하지 않았다. 펌웨어는 이 BL1이 읽을 수 있는 어느
 * 매체에나 있을 수 있어 매번 보드의 매체부터 모두 찾는다. ROM이 매체를 지정했다면 그 매체만 찾는다. */
static void no_medium_named(void)
{
    static const uint8_t named[] = { 4, 0, 0x10 }, broken[] = { 2, 3, 7 };
    uint32_t layout, first, other, i;

    for (layout = 1; layout < 3; layout++)
        for (first = layout; first < 4; first += 3 - layout) {
            other = layout + 3 - first;
            t_opt.emmc = layout;
            t_opt.board_medium = first;
            for (i = 0; i < sizeof(named); i++) {
                t_case("medium %02X of the ROM, %u of the board, firmware on %u only", named[i], first, other);
                erase_slot(first, 3);
                erase_slot(first, 4);
                put_confirmed_pair(other);
                rom_block(named[i], 0, 4, 0);
                start_with(3, 1);
                CHECK(share()->medium == other && storage_medium == other && run_.rounds == 0,
                      "medium %u in the block, read from %u, %u rounds", share()->medium, storage_medium, run_.rounds);
                expect_rejects(1, 2);
            }
            t_case("by stream, firmware on trial on %u, that of the board (%u) is empty", other, first);
            put_trial_pair(other, 4, 0);
            rom_block(4, 0, 4, 0);
            start_with(4, 2);
            CHECK(share()->medium == other && tried_words(other, 4) == 1, "medium %u, %u tried words", share()->medium,
                  tried_words(other, 4));
            t_case("by stream, firmware on %u, no device on %u", other, first);
            put_confirmed_pair(other);
            put_confirmed_pair(first);
            emmc_k.absent = first != 3;
            nor_k.absent = first == 3;
            rom_block(4, 0, 4, 0);
            start_with(3, 1);
            CHECK(share()->medium == other, "medium %u in the block", share()->medium);
            emmc_k.absent = nor_k.absent = 0;
            for (i = 0; first != 3 && i < sizeof(broken); i++) {    /* run() checks that the device is idle at the jump
                 * run()이 점프 시 장치가 유휴 상태인지 확인한다. */
                t_case("by stream, firmware on %u, CMD%u to the eMMC is never answered", other, broken[i]);
                emmc_k.mute = broken[i];
                rom_block(4, 0, 4, 0);
                start_with(3, 1);
                CHECK(share()->medium == other, "medium %u in the block", share()->medium);
            }
            emmc_k.mute = 0;
            t_case("by stream, firmware on both, %u is that of the board", first);
            rom_block(4, 0, 4, 0);
            start_with(3, 1);
            CHECK(share()->medium == first, "medium %u in the block", share()->medium);
            t_case("the ROM names %u, firmware on %u only", first, other);
            erase_slot(first, 3);
            erase_slot(first, 4);
            rom_block(first, 1, 1, 0);
            run();
            expect_reset(3);
            CHECK(storage_medium == first, "medium %u was read", storage_medium);
            t_case("by stream, no firmware anywhere");
            erase_slot(other, 3);
            erase_slot(other, 4);
            rom_block(4, 0, 4, 0);
            run();
            expect_reset(3);
            CHECK(storage_medium == other && ev_count(EV_READ, 3) >= 6, "last read from %u, slot 3 read %u times", storage_medium,
                  ev_count(EV_READ, 3));
            CHECK(share()->req_cmd == 0x10, "the ROM is not asked for its recovery");
        }
    t_case("by stream, a BL1 without NOR");
    t_opt.emmc = t_opt.board_medium = 1;
    t_opt.nor = 0;
    put_confirmed_pair(3);
    rom_block(4, 0, 4, 0);
    run();
    expect_reset(3);
    CHECK(storage_medium == 1, "medium %u was read", storage_medium);
    t_case("by stream, a BL1 without eMMC");
    t_opt.emmc = 0;
    t_opt.nor = 1;
    t_opt.board_medium = 3;
    rom_block(4, 0, 4, 0);
    start_with(3, 1);
    CHECK(!emmc_seen.cmds, "a command to the eMMC");
    t_opt.emmc = t_opt.board_medium = 1;
}

static void clock_and_flags(void)
{
    static const uint32_t locks[4] = { 0, 1, 800, FOR_EVER };
    uint32_t i, f;

    for (i = 0; i < 4; i++) {                                   /* the PLL locks at once, late but in time, never
                                                                 * PLL이 즉시 잠기거나 늦지만 제때 잠기거나 전혀 잠기지 않는
                                                                 * 경우 */
        t_case("PLL locks at poll %u", locks[i]);
        t_opt.pll = 1;
        t_opt.pll_lock_polls = locks[i];
        rom_block(1, 1, 1, 0);
        start_with(3, 1);
        CHECK(share()->clk_hz == (i < 3 ? 48000000u : 8000000u) && share()->flags == (i < 3 ? 0x20 : 0),
              "clk_hz %u, flags %02X", share()->clk_hz, share()->flags);
    }
    t_opt.pll = t_opt.pll_lock_polls = 0;
    for (f = 0; f < 256; f++) {                                 /* recovery (bit 1) is passed on by a BL1 without stream
                                                                 * 스트림이 없는 BL1은 복구 플래그(비트 1)를 넘긴다. */
        t_case("flags %02X of the ROM", f);
        rom_block(1, 1, 1, f);
        start_with(3, 1);
        CHECK(share()->flags == f, "flags became %02X", share()->flags);
    }
    for (i = 0; i < 2; i++) {
        t_case("recovery flag, stream %s", i ? "built: served" : "not built: passed on");
        t_opt.stream = i;
        rom_block(1, 1, 1, 0x03);
        start_with(3, 1);
        CHECK(share()->flags == (i ? 0x01 : 0x03), "flags %02X", share()->flags);
        CHECK(uart_asked == 10 * i, "%u times asked", uart_asked);
    }
    t_opt.stream = 0;
    for (i = 0; i < 4; i++) {                                   /* flag 2: runs from reset x armed by BL1
                                                                 * 플래그 2는 리셋 때부터 실행 중인지와 BL1이 설정했는지의
                                                                 * 조합이다. */
        t_case("watchdog runs from reset %u, armed %u", i & 1u, i >> 1);
        t_opt.wdt_running = i & 1u;
        t_opt.wdt_present = 1;
        put_trial_pair(1, 4, 0);
        rom_block(1, 1, 1, 0);
        if (i & 2u)
            request(0x500);
        start_with(4, 2);
        CHECK(share()->flags == (i ? 4 : 0), "flags %02X", share()->flags);
    }
    t_opt.wdt_running = t_opt.wdt_present = 0;
}

void t7_info(void)
{
    uint32_t how;

    put_confirmed_pair(1);
    put_confirmed_pair(3);
    for (how = 0; how < 4; how++) {
        t_case("valid block, BL1 started with how %u", how);
        rom_block(1, how & 1u ? 1 : 2, how, 0);
        data_ram[13] = 0x80;
        data_ram[14] = 8;
        seal_block();
        start_with(3, 1);                                       /* check_block() has compared the fields of the ROM
                                                                 * check_block()이 ROM 필드를 이미 비교했다. */
        CHECK(share()->clk_hz == 8000000, "clk_hz %u", share()->clk_hz);
        expect_rejects(1, 2);
    }
    no_valid_block();
    later_contract();
    clock_and_flags();
    media();
    no_medium_named();
}
#endif

/* ---- T8: only the work-arounds whose range holds the ROM version, before anything touches storage ----
 * T8은 저장장치에 접근하기 전에 ROM 버전을 범위에 포함하는 오류 우회 방법만 실행하는지 확인한다. */
void t8_fixups(void)
{
    uint32_t m = KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3, rom;

    put_confirmed_pair(m);
    for (rom = 0; rom < 5; rom++) {                             /* 4: ROM 1, but the block is not valid
                                                                 * 4는 ROM 1이지만 블록이 유효하지 않다. */
        t_case("ROM version %u%s", rom < 4 ? rom : 1, rom < 4 ? "" : ", no valid block");
        rom_block(m, 1, 1, 0);
        put32(data_ram + 8, (uint32_t)KW_DT_CHIP_ID << 16 | (rom & 3u ? rom : rom / 4));
        seal_block();
        if (rom == 4)
            data_ram[32] ^= 1;
        run();
        expect_start(3, 1);
        CHECK(fixes_ran == (!T_FIX_TABLE ? 0 : rom == 0 || rom == 4 ? 1u << 0 : rom == 1 ? 1u << 1 : 0),
              "entries that ran: %X", fixes_ran);
    }
}

/* ---- T11: windows, gates, request ----
 * T11은 구간, 게이트, 요청을 확인한다. */
void t11_ram(void)
{
    static const uint32_t cmds[] = { 0, 0x100, 0xFF00, 0xFFFF0000, 0xABCD0A00, 0x12345678 };
    const uint32_t base = KW_DT_CODE_RAM_BASE;
    struct img a = good_image(2), b = good_image(1);
    uint32_t m, i, before = run_.starts;

    for (m = 1; m < 4; m++) {
        if (!use_medium(m))
            continue;
        t_case("medium %u: slot 4 fails after loading, slot 3 starts", m);
        a.load = a.entry = base + 0x8000;                       /* two windows with a gap / 사이가 떨어진 두 구간 */
        a.confirmed = b.confirmed = 1;
        b.load = b.entry = base + 0x1004;
        b.size = 1025;
        put_image(m, 4, &a);
        put_image(m, 3, &b);
        slot_ptr(m, 4)[0x1000] ^= 1;
        rom_block(m, 1, 1, 0);
        run();
        expect_start(3, 1);
        expect_rejects(1, 0x21);

        t_case("medium %u: entry inside the image, signature block, end at BL1", m);
        a.size = 1000;
        a.sig_size = 600;
        a.load = KW_BL1_BASE - 2048;
        a.entry = a.load + 256;
        put_image(m, 4, &a);
        rom_block(m, 1, 1, 0);
        run();
        expect_start(4, 1);
        a = good_image(2);

        for (i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
            t_case("medium %u: request %08X", m, cmds[i]);
            rom_block(m, 1, 1, 0);
            request(cmds[i]);
            run();
            expect_start(4, 1);
        }
        t_case("medium %u: request 00FF0A00, no valid information block", m);
        rom_block(m, 1, 1, 0);
        data_ram[32] ^= 1;
        request(0x00FF0A00);
        run_.max_rounds = 1;                                    /* the storage may be another one than that of the board
                                                                 * 저장장치가 보드의 것과 다를 수 있다. */
        run();
        run_.max_rounds = 100;
        t_case("medium %u: request with a wrong check", m);
        rom_block(m, 1, 1, 0);
        request(0xA00);
        data_ram[44] ^= 1;
        run();
        expect_start(4, 1);

        t_case("medium %u: nothing to start", m);
        erase_slot(m, 3);
        erase_slot(m, 4);
        rom_block(m, 1, 1, 0);
        request(0xBEEF0A00);
        run();
        expect_reset(3);
    }
    CHECK(run_.starts > before, "no start was checked");
}
