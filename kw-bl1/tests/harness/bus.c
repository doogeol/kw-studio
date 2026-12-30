/* kw-bl1 host tests: the machine around bl1_main(): RAM, address map, one start, and the checks after every start.
 *
 * A start is what the ROM does: information block in data RAM, bl1_main(r0, r1). It ends by longjmp out of bl1_jump(),
 * out of the reset request, at a power cut, or when BL1 does not come to an end.
 * kw-bl1 호스트 테스트에서 bl1_main()을 실행하는 환경이다. RAM, 주소 맵, 한 번의 시작과 매번 시작 뒤의 검사를 다룬다. 시작은
 * ROM과 같이 데이터 RAM에 정보 블록을 두고 bl1_main(r0, r1)을 호출한다. bl1_jump(), 리셋 요청, 전원 차단 또는 BL1이 끝나지
 * 않는 경우 longjmp로 빠져나와 끝낸다. */
#include <setjmp.h>
#include <stdio.h>
#include "host.h"

#define FILL 0xA5                       /* RAM before a start: BL1 must not count on zeros
                                         * 시작 전 RAM이다. BL1은 0으로 채워져 있다고 가정하면 안 된다. */

uint8_t code_ram[KW_DT_CODE_RAM_SIZE] __attribute__((aligned(8)));
uint8_t data_ram[KW_DT_DATA_RAM_SIZE] __attribute__((aligned(8)));
struct run run_;
struct ev ev[8192];
uint32_t ev_n, fixes_ran, sig_calls, forbidden_accesses, only_slot;

static jmp_buf out;
static int running;
static uint64_t accesses;
static uint32_t clk_ctrl, clk_polls;

static void leave(int how) __attribute__((noreturn));
static void leave(int how)
{
    running = 0;
    longjmp(out, how);
}

void forbidden(const char *what, uint32_t a, uint32_t b, uint32_t c)
{
    forbidden_accesses++;
    t_fail("FORBIDDEN: %s (%X, %X, %X)", what, a, b, c);
    leave(OUT_HANG);
}

/* ---- events ----
 * 이벤트 */
void ev_add(uint32_t kind, uint32_t slot, uint32_t n)
{
    if (ev_n < sizeof(ev) / sizeof(ev[0]))
        ev[ev_n++] = (struct ev){ (uint8_t)kind, (uint8_t)slot, (uint16_t)n };
}

uint32_t ev_count(uint32_t kind, uint32_t slot)
{
    uint32_t i, n = 0;

    for (i = 0; i < ev_n; i++)
        n += ev[i].kind == kind && (!slot || ev[i].slot == slot);
    return n;
}

int ev_find(uint32_t from, uint32_t kind, uint32_t slot, uint32_t first, uint32_t last)
{
    uint32_t i;

    for (i = from; i < ev_n; i++)
        if (ev[i].kind == kind && (!slot || ev[i].slot == slot) && ev[i].n >= first && ev[i].n <= last)
            return (int)i;
    return -1;
}

/* ---- registers: the placeholder clock controller is modelled here, everything else in a file of its own ----
 * 레지스터 모델. 가상 클록 컨트롤러만 여기서 구현하며 나머지는 각각 별도 파일에 있다. */
static uint32_t clk_rd(uint32_t off)
{
    if (off == 4)
        return (clk_ctrl & 1u) && ++clk_polls >= t_opt.pll_lock_polls;
    t_fail("clock controller: no register to read at %X", off);
    return 0;
}

static void clk_wr(uint32_t off, uint32_t v)
{
    CHECK(off == 0 && v <= 3, "clock controller: %X written to %X", v, off);
    CHECK(!(v & 2u) || clk_polls >= t_opt.pll_lock_polls, "the CPU changes to a PLL that has not locked");
    if (!(v & 1u))
        clk_polls = 0;
    clk_ctrl = v;
}

static void access_done(void)
{
    if (!running)
        return;
    wdt_access();
    if (++accesses > 100u * 1000u * 1000u) {
        t_fail("BL1 does not come to an end");
        leave(OUT_HANG);
    }
}

uint32_t device_accesses(void)
{
    return (uint32_t)accesses;
}

uint32_t host_rd(uint32_t addr, uint32_t size)
{
    access_done();
    if (addr - KW_DT_EMMC0_BASE < 0x1000u)
        return host_model_rd(addr - KW_DT_EMMC0_BASE, size);
    if (size == 4 && addr - KW_DT_SPI0_BASE < 0x10u)
        return spi_model_rd(addr - KW_DT_SPI0_BASE);
    if (size == 4 && addr - KW_DT_UART0_BASE < 0x10u)
        return uart_model_rd(addr - KW_DT_UART0_BASE);
    if (size == 4 && addr - KW_DT_CLKC_BASE < 0x10u)
        return clk_rd(addr - KW_DT_CLKC_BASE);
    t_fail("read of %u bytes at %08X: no register there", size, addr);
    return 0;
}

void host_wr(uint32_t addr, uint32_t size, uint32_t val)
{
    access_done();
    if (addr - KW_DT_EMMC0_BASE < 0x1000u)
        host_model_wr(addr - KW_DT_EMMC0_BASE, size, val);
    else if (size == 4 && addr - KW_DT_SPI0_BASE < 0x10u)
        spi_model_wr(addr - KW_DT_SPI0_BASE, val);
    else if (size == 4 && addr - KW_DT_UART0_BASE < 0x10u)
        uart_model_wr(addr - KW_DT_UART0_BASE, val);
    else if (size == 4 && addr - KW_DT_CLKC_BASE < 0x10u)
        clk_wr(addr - KW_DT_CLKC_BASE, val);
    else
        t_fail("write of %u bytes at %08X: no register there", size, addr);
}

void *host_ram(uint32_t addr)
{
    if (addr - KW_DT_CODE_RAM_BASE < sizeof(code_ram))
        return code_ram + (addr - KW_DT_CODE_RAM_BASE);
    if (addr - KW_DT_DATA_RAM_BASE < sizeof(data_ram))
        return data_ram + (addr - KW_DT_DATA_RAM_BASE);
    forbidden("use of an address that is no RAM", addr, 0, 0);
}

/* ---- the ways out of bl1_main() ----
 * bl1_main()에서 빠져나가는 경로 */
void bl1_jump(uint32_t table)
{
    const uint8_t *f = bl1_share->fw_slot ? slot_ptr(bl1_share->medium, bl1_share->fw_slot) : uart_k.file;
    uint64_t from = le32(f + 16), to = from + le32(f + 12);

    run_.entry = table;
    if (table % 4 || table < from || (uint64_t)table + 8 > to)
        forbidden("jump to a table that is not in the payload", table, bl1_share->fw_slot, 0);
    leave(OUT_JUMP);
}

void host_reset(void)
{
    leave(OUT_RESET);
}

void host_fail_signal(void)
{
    if (++run_.rounds >= run_.max_rounds)
        leave(OUT_ROUNDS);
}

void cut_power(void)
{
    leave(OUT_CUT);
}

/* ---- hooks ----
 * 훅 */
void t_fix_ran(unsigned first_rom)
{
    CHECK(!ev_count(EV_READ, 0), "a work-around ran after the first access to storage");
    fixes_ran |= 1u << first_rom;
}

/* ---- what the ROM leaves in data RAM ----
 * ROM이 데이터 RAM에 남기는 내용 */
struct kw_share *share(void)
{
    return (void *)data_ram;
}

void seal_block(void)
{
    put32(data_ram + 32, crc(data_ram + 4, 28));
}

void rom_block(uint32_t medium, uint32_t bl1_slot, uint32_t bl1_how, uint32_t flags)
{
    memset(data_ram, FILL, 48);
    memset(data_ram, 0, 36);
    data_ram[4] = 1;                                            /* version / 버전 */
    put32(data_ram + 8, (uint32_t)KW_DT_CHIP_ID << 16 | 1u);       /* chip, ROM version / 칩과 ROM 버전 */
    data_ram[12] = (uint8_t)medium;
    data_ram[13] = 1;                                           /* power-on / 전원 켜기 */
    data_ram[14] = 2;                                           /* cores / 코어 */
    data_ram[15] = (uint8_t)flags;
    data_ram[16] = (uint8_t)bl1_slot;
    data_ram[17] = (uint8_t)bl1_how;
    data_ram[20] = bl1_slot == 1;                               /* reject codes of the BL1 slots / BL1 slot의 거부 코드 */
    data_ram[21] = bl1_slot == 2;
    put32(data_ram + 24, KW_CFG_BL1_VERSION);
    put32(data_ram + 28, 8000000);
    seal_block();
}

void request(uint32_t cmd)
{
    put32(data_ram + 36, 0x3151524Bu);
    put32(data_ram + 40, cmd);
    put32(data_ram + 44, ~cmd);
}

/* ---- the checks after every start: contract 5 and 7, and the memory BL1 may write ----
 * 매번 시작 뒤 규약 5와 7, BL1이 쓸 수 있는 메모리를 확인한다. */
static void check_block(const uint8_t *was)
{
    const uint8_t *is = data_ram;
    int by_rom = run_.r0 == KW_DT_DATA_RAM_BASE && run_.r1 == 0x4342574Bu;
    uint32_t cmd = le32(was + 40);

    if (by_rom && le32(was + 4) > 1) {
        CHECK(!memcmp(was, is, 48), "the shared block of a later contract was changed");
        return;
    }
    CHECK(le32(was) == le32(is), "bl1_main() changed the relay word");
    if (run_.out == OUT_JUMP) {
        CHECK(le32(is + 4) == 1 && le32(is + 32) == crc(is + 4, 28), "information block: version or CRC wrong at the jump");
        if (by_rom && le32(was + 4) == 1 && le32(was + 32) == crc(was + 4, 28))
            CHECK(!memcmp(was + 8, is + 8, 4) && is[13] == was[13] && is[14] == was[14] && !memcmp(was + 16, is + 16, 2) &&
                  !memcmp(was + 20, is + 20, 2) && !memcmp(was + 24, is + 24, 4), "a field that belongs to the ROM changed");
        else
            CHECK(!le32(is + 8) && !is[13] && is[14] == 1 && !is[16] && !is[17] && !is[20] && !is[21] && !le32(is + 24),
                  "a new information block says more than BL1 can know");
    }
    if (run_.out == OUT_RESET && was[17] != 2) {
        uint32_t want = (le32(was + 36) == 0x3151524Bu && le32(was + 44) == ~cmd ? cmd & 0xFFFF0000u : 0) | 0x10;

        CHECK(le32(is + 36) == 0x3151524Bu && le32(is + 40) == want && le32(is + 44) == ~want,
              "the reset does not carry the request for recovery with the firmware's bits: %08X after %08X", le32(is + 40), cmd);
    } else if (le32(was + 36) == 0x3151524Bu && le32(was + 44) == ~cmd) {
        cmd &= ~0xFF00u;
        CHECK(le32(is + 36) == 0x3151524Bu && le32(is + 40) == cmd && le32(is + 44) == ~cmd,
              "request %08X left as %08X: only the seconds may go", le32(was + 40), le32(is + 40));
    } else {
        CHECK(!memcmp(was + 36, is + 36, 12), "an invalid request was changed");
    }
}

/* Code RAM may differ from the fill only where an image was loaded, and a started image is there byte for byte.
 * 코드 RAM은 이미지를 적재한 곳에서만 초기 채움값과 다를 수 있다. 시작한 이미지는 바이트 단위까지 일치해야 한다. */
static void check_code_ram(void)
{
    static uint8_t fill[KW_DT_CODE_RAM_SIZE];
    struct { uint32_t from, to; } w[3];
    uint32_t n = 0, slot, i, pos, next;
    const uint8_t *image;

    memset(fill, FILL, sizeof(fill));
    for (slot = 0; slot < 5; slot++) {
        if (slot ? slot < 3 || ev_find(0, EV_READ, slot, 8, 0xFFFF) < 0 : uart_asked <= 8 || !uart_k.file)
            continue;
        image = slot ? slot_ptr(storage_medium, slot) : uart_k.file;
        w[n].from = le32(image + 16) - KW_DT_CODE_RAM_BASE;
        w[n].to = w[n].from + ((le32(image + 12) + 511u) & ~511u) + (((image[38] | (uint32_t)image[39] << 8) + 511u) & ~511u);
        if (w[n].from >= w[n].to || w[n].to > KW_BL1_BASE - KW_DT_CODE_RAM_BASE) {
            t_fail("slot %u was loaded over BL1 or outside code RAM", slot);
            return;
        }
        if (run_.out == OUT_JUMP && share()->version == 1 && slot == share()->fw_slot) {
            CHECK(run_.entry == le32(image + 20), "jump to %08X, not to the entry of the image", run_.entry);
            CHECK(!memcmp(code_ram + w[n].from, image + 0x1000, w[n].to - w[n].from), "the started image is not the stored one");
        }
        n++;
    }
    for (pos = 0; pos < sizeof(fill); pos = next) {
        next = sizeof(fill);
        for (i = 0; i < n; i++)
            if (w[i].from <= pos && pos < w[i].to)
                break;
            else if (w[i].from > pos && w[i].from < next)
                next = w[i].from;
        if (i < n)
            next = w[i].to;
        else
            CHECK(!memcmp(code_ram + pos, fill + pos, next - pos), "code RAM changed outside the loaded images");
    }
}

static void check_after(const uint8_t *was)
{
    uint32_t i;

    check_block(was);
    CHECK((run_.out != OUT_JUMP && run_.out != OUT_RESET) || !uart_sending(), "the last byte of the UART is cut off");
    CHECK(clk_ctrl == 0 || clk_ctrl == 3, "clock controller left at %X: neither off nor in use", clk_ctrl);
    for (i = 48; i < sizeof(data_ram); i++)                     /* the gates and all of the rest / 게이트와 그 밖의 모든 부분 */
        if (data_ram[i] != FILL) {
            t_fail("data RAM changed at offset %X", i);
            break;
        }
    check_code_ram();
    if (run_.out == OUT_JUMP && emmc_seen.cmds && !emmc_k.lost_at && !emmc_k.hle_at)
        CHECK(emmc_seen.last == 0 && emmc_state() == ST_IDLE, "eMMC not idle after CMD0 at the jump");
    run_.starts++;
}

static void (*the_part)(void);          /* 0: bl1_main() / 0이면 bl1_main()이다. */

static int start(void)
{
    int how;

    memset(code_ram, FILL, sizeof(code_ram));
    memset(data_ram + 48, FILL, sizeof(data_ram) - 48);
    /* The target clears .bss before bl1_main, even on a warm reset. Preserve the card model itself.
     * 실제 부트 코드는 웜 리셋 때도 .bss를 지운다. 카드 모델 자체의 상태는 유지한다. */
    memset(medium_is, 0, sizeof(medium_is));
#if defined(KW_DT_HAS_DW_MSHC) || defined(KW_DT_HAS_DWCMSHC)
    memset(mmc_state, 0, sizeof(mmc_state));
#endif
    memset(bl1_blk, FILL, sizeof(bl1_blk));
    memset(&emmc_seen, 0, sizeof(emmc_seen));
    run_.entry = run_.rounds = ev_n = fixes_ran = sig_calls = clk_ctrl = clk_polls = 0;
    accesses = 0;
    host_model_start();
    nor_start();
    uart_start();
    wdt_start();
    how = setjmp(out);
    if (!how) {
        running = 1;
        if (!the_part)
            bl1_main(run_.r0, run_.r1);
        the_part();
        running = 0;
        how = OUT_BACK;
    }
    return how;
}

void run(void)
{
    uint8_t was[48];

    the_part = 0;
    memcpy(was, data_ram, sizeof(was));
    run_.out = start();
    check_after(was);
}

void run_part(void (*part)(void))
{
    the_part = part;
    run_.out = start();
    if (run_.out != OUT_BACK)
        t_fail("the part of the test did not come back: %d", run_.out);
}

/* ---- expected results ----
 * 예상 결과 */
static const char *const out_name[] = { "?", "jump", "reset request", "no start", "power cut", "no end", "back" };

void expect_start(uint32_t slot, uint32_t how)
{
    const struct kw_share *s = share();

    if (run_.out != OUT_JUMP)
        t_fail("%s after %u rounds (rejects %02X %02X), expected slot %u", out_name[run_.out], run_.rounds, s->reject[2],
               s->reject[3], slot);
    else if (s->fw_slot != slot || s->fw_how != how)
        t_fail("started slot %u, how %u; expected slot %u, how %u", s->fw_slot, s->fw_how, slot, how);
}

void expect_rejects(uint32_t slot3, uint32_t slot4)
{
    const struct kw_share *s = share();

    CHECK(s->reject[2] == slot3 && s->reject[3] == slot4, "rejects %02X %02X, expected %02X %02X", s->reject[2],
          s->reject[3], slot3, slot4);
}

void expect_reset(uint32_t rounds)
{
    CHECK(run_.out == OUT_RESET && run_.rounds == rounds, "%s after %u rounds, expected a reset request after %u",
          out_name[run_.out], run_.rounds, rounds);
}
