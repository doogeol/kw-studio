/* Host tests: the machine around the ROM. Time, address decoding, RAM, the functions that include/kw/rom.h leaves to the
 * harness, the hooks that env/ redirects to here, and boot(), which runs one start and then checks everything that must
 * hold after any start (list in harness.h).
 * 호스트 테스트에서 ROM 주변의 시스템을 구현한다. 시간, 주소 디코딩, RAM, include/kw/rom.h가 하네스에 맡긴 함수, env/가 여기로
 * 연결한 훅, boot()가 있다. boot()는 부팅을 한 번 수행하고 모든 부팅 뒤에 지켜야 하는 조건을 확인한다(목록은 harness.h 참고). */
#include "harness.h"
#include "mkimg.h"
#include <setjmp.h>

#define FILL 0xA5                       /* what RAM holds before a start / 시작 전 RAM의 내용 */
#define TIME_LIMIT MS(1000000)          /* no scenario takes that long: the ROM hangs in a loop that polls
                                         * 이만큼 걸리는 시나리오는 없다. ROM이 폴링 루프에서 멈춘 것이다. */
#define CRC_CYCLES 25u                  /* per byte of kw_crc32() on a Cortex-M0, the slowest CPU of the chips here
                                         * 여기의 칩 중 가장 느린 CPU인 Cortex-M0에서 kw_crc32()의 바이트당 비용 */

struct start start;
struct run run;
uint64_t now;
uint32_t ram_checked, forbidden_accesses;
uint8_t boot_area[2][BOOT_AREA_SIZE] __attribute__((aligned(8))), user_area[USER_AREA_SIZE], nor_mem[NOR_SIZE];
uint8_t code_ram[KW_DT_CODE_RAM_SIZE] __attribute__((aligned(8)));
uint8_t data_ram[KW_DT_DATA_RAM_SIZE] __attribute__((aligned(8)));

static jmp_buf out;
static uint64_t last_kick;
static uint32_t accesses;
static uint8_t used[5][5];              /* [medium][slot]: written since world_new()
                                         * [medium][slot]별로 world_new() 뒤에 썼는지 표시한다 */
static uint32_t header_of;              /* NOR: the slot whose header block was the last block read; 0 = another block
                                         * NOR에서 마지막으로 읽은 블록이 헤더이면 해당 slot 번호다. 다른 블록이면 0이다. */

/* Every way out of the ROM.
 * ROM에서 빠져나오는 모든 경로다. */
static void leave(enum outcome o) __attribute__((noreturn));
static void leave(enum outcome o)
{
    run.outcome = o;
    longjmp(out, 1);
}

/* --- Time ---
 * 시간 */

void pass(uint64_t cycles)
{
    now += cycles;
    wdt_time();
    if (now > TIME_LIMIT) {
        t_fail("the ROM is still busy after %u s", (unsigned)(now / MS(1000)));
        leave(STOPPED);
    }
}

/* kw_crc.c and kw_delay.c are compiled with their functions renamed to real_*: CRC and delay do not touch a register, so the
 * wrappers below let their time go by. It passes between the calls of kw_wdt_feed() that the real function makes.
 * kw_crc.c와 kw_delay.c의 함수를 real_*로 이름을 바꿔 컴파일한다. CRC와 지연은 레지스터에 접근하지 않으므로 아래 래퍼가 시간을
 * 흐르게 한다. 실제 함수가 kw_wdt_feed()를 호출하는 사이에 시간이 흐른다. */
uint32_t real_kw_crc32(const void *p, uint32_t len);
void     real_kw_delay_ms(uint32_t ms);
static uint32_t crc_left, delay_left;

uint32_t kw_crc32(const void *p, uint32_t len)
{
    uint32_t c;

    crc_left = len;
    c = real_kw_crc32(p, len);
    len = crc_left;
    crc_left = 0;
    pass((uint64_t)len * CRC_CYCLES);
    return c;
}

void kw_delay_ms(uint32_t ms)
{
    delay_left = ms;
    real_kw_delay_ms(ms);
    ms = delay_left;
    delay_left = 0;
    pass(MS(ms));
}

/* --- Hooks of chip and board (env/) ---
 * 칩과 보드의 훅(env/) */

void t_early_init(void)
{
    run.early_inits++;
    CHECK(!accesses && !run.kick_gap, "soc_early_init() is not the first thing the ROM does");
}

void t_emmc_clock_on(void)
{
    run.clock_ons++;
}

uint32_t t_reset_reason(void)
{
    return start.reset_reason;
}

void t_wdt_feed(void)
{
    uint32_t n = crc_left < 4096u ? crc_left : 4096u;

    if (n) {                            /* in a CRC: these bytes were worked on since the last call
                                         * CRC 계산 중에는 직전 호출 이후 이만큼의 바이트를 처리했다 */
        crc_left -= n;
        pass((uint64_t)n * CRC_CYCLES);
    }
    if (now - last_kick > run.kick_gap)
        run.kick_gap = now - last_kick;
    last_kick = now;
    run.feeds++;
    wdt_service();
    if (delay_left) {                   /* in a delay: one millisecond until the next call
                                         * 지연 중에는 다음 호출까지 1밀리초다 */
        delay_left--;
        pass(MS(1));
    }
}

void t_emmc_glue(void)
{
    if (host.glue)
        wr8(KW_DT_EMMC0_BASE + 0x28u, 0xC0);           /* card detect from this register, and "present"
                                                        * 이 레지스터에서 카드를 감지하며 장착 상태로 표시한다 */
}

int t_stream_allowed(void)
{
    return start.stream_allowed;
}

uint32_t t_board_media(void)
{
    return start.media;
}

uint32_t t_board_id(void)
{
    return start.board;
}

int t_strap_recovery(void)
{
    return run.rounds < (uint32_t)start.strap_rounds;
}

/* --- What include/kw/rom.h leaves to the harness ---
 * include/kw/rom.h가 하네스에 맡기는 기능 */

uint32_t device_accesses(void)
{
    return accesses;
}

static void touch(char device)
{
    size_t n = strlen(run.touched);
    const struct kw_share *s = SHARED;

    if (!accesses++) {                  /* contract 5.3: a request acts once, whatever hangs from here on
                                         * 규약 5.3에 따라 이후 어디서 멈추든 요청은 한 번만 적용한다 */
        if (start.req[0] == 0x3151524Bu && start.req[2] == ~start.req[1])
            CHECK(s->req_magic == 0x3151524Bu && s->req_cmd == (start.req[1] & ~0xFFu) && s->req_check == ~s->req_cmd,
                  "the request is not consumed at the first access: %08x %08x %08x", s->req_magic, s->req_cmd, s->req_check);
        else
            CHECK(!s->req_magic, "the magic of an invalid request is not cleared at the first access");
#ifdef KW_TEST_ENV
        CHECK(run.early_inits == 1, "a device is used after %u calls of soc_early_init()", run.early_inits);
#endif
    }
    if ((!n || run.touched[n - 1] != device) && n < sizeof(run.touched) - 1) {
        run.touched[n] = device;
        run.touch_time[n] = now;
    }
}

static int emmc_clocked(void)           /* without env/ the hook is that of the chip: nobody sees its call
                                         * env/를 쓰지 않으면 칩의 훅이므로 호출을 감지할 수 없다 */
{
#ifdef KW_TEST_ENV
    if (!run.clock_ons)
        return 0;
#endif
    return !host.unclocked;
}

uint32_t host_rd(uint32_t addr, uint32_t size)
{
    pass(KW_DT_POLL_CYCLES);
    if (addr - KW_DT_EMMC0_BASE < 0x1000u) {
        touch('E');
        return emmc_clocked() ? emmc_rd(addr - KW_DT_EMMC0_BASE, size) : 0;
    }
    if (addr - KW_DT_SPI0_BASE < 0x1000u) {
        touch('N');
        return spi_rd(addr - KW_DT_SPI0_BASE, size);
    }
    if (addr - KW_DT_UART0_BASE < 0x1000u) {
        touch('U');
        return uart_rd(addr - KW_DT_UART0_BASE, size);
    }
    t_fail("read of %08x: no device there", addr);
    leave(STOPPED);
}

void host_wr(uint32_t addr, uint32_t size, uint32_t val)
{
    pass(KW_DT_POLL_CYCLES);
    if (addr - KW_DT_EMMC0_BASE < 0x1000u) {
        touch('E');
        if (emmc_clocked())
            emmc_wr(addr - KW_DT_EMMC0_BASE, size, val);
    } else if (addr - KW_DT_SPI0_BASE < 0x1000u) {
        touch('N');
        spi_wr(addr - KW_DT_SPI0_BASE, size, val);
    } else if (addr - KW_DT_UART0_BASE < 0x1000u) {
        touch('U');
        uart_wr(addr - KW_DT_UART0_BASE, size, val);
    } else {
        t_fail("write of %08x to %08x: no device there", val, addr);
        leave(STOPPED);
    }
}

void *host_ram(uint32_t addr)
{
    if (addr - KW_DT_CODE_RAM_BASE < KW_DT_CODE_RAM_SIZE)
        return code_ram + (addr - KW_DT_CODE_RAM_BASE);
    if (addr - KW_DT_DATA_RAM_BASE < KW_DT_DATA_RAM_SIZE)
        return data_ram + (addr - KW_DT_DATA_RAM_BASE);
    forbidden("use of an address that is no RAM", addr, 0);
}

void host_fail_signal(void)
{
    if (++run.rounds >= (uint32_t)start.max_rounds)
        leave(GAVE_UP);
}

void host_reset(void)
{
    leave(RESET_ASKED);
}

static uint8_t *place(uint32_t medium, uint32_t slot);

void rom_jump(uint32_t table)
{
    const struct kw_share *s = SHARED;
    uint32_t slot = s->bl1_how ? s->bl1_slot : s->fw_slot;
    const uint8_t *f = s->medium == 4 ? uart.file : place(s->medium, slot);
    uint64_t from = get32(f + 16), to = from + get32(f + 12);

    run.table = table;
    if (table % 4 || table < from || (uint64_t)table + 8 > to)
        forbidden("jump to a table that is not in the payload", table, slot);
    leave(STARTED);
}

/* --- Media ---
 * 부팅 매체 */

static uint8_t *place(uint32_t medium, uint32_t slot)
{
    static const uint32_t user[5] = { 0, 0x100000, 0x110000, 0x120000, 0x190000 };
    static const uint32_t spi[5] = { 0, 0x000000, 0x010000, 0x020000, 0x090000 };

    if (medium == 1)
        return boot_area[(slot - 1) % 2] + (slot > 2 ? 0x10000 : 0);
    return medium == 2 ? user_area + user[slot] : nor_mem + spi[slot];
}

void forbidden(const char *what, uint32_t a, uint32_t b)
{
    forbidden_accesses++;
    t_fail("FORBIDDEN: %s (%x, %x)", what, a, b);
    leave(STOPPED);
}

void judge_read(uint32_t medium, uint32_t area, uint32_t off)
{
    uint32_t s, from, partner = medium == 3 && header_of ? (uint32_t)(place(3, header_of) - nor_mem) ^ 0x80000u : 0xFFFFFFFFu;

    header_of = 0;
    if (off == partner)
        return;
    for (s = 1; s <= 4; s++) {
        if (medium == 1 && area != 2 - s % 2)
            continue;
        from = (uint32_t)(place(medium, s) - (medium == 1 ? boot_area[area - 1] : medium == 2 ? user_area : nor_mem));
        if (off >= from && off - from < (s <= 2 ? 0x10000u : 0x70000u) &&
            (!start.only_slot || s == start.only_slot || off - from < 1024 ||
             (medium != 3 && off - from == 1024 && from % 0x40000u == 0))) {
            run.payload_blocks += off - from >= 4096;
            header_of = medium == 3 && off == from ? s : 0;
            return;
        }
    }
    forbidden(start.only_slot ? "read outside of the slot of the image" : "read outside of the slots: area, offset", area, off);
}

uint8_t *slot_at(uint32_t medium, uint32_t slot)
{
    used[medium][slot] = 1;
    return place(medium, slot);
}

void world_new(void)
{
    uint32_t m, s;

    for (m = 1; m <= 3; m++)
        for (s = 1; s <= 4; s++)
            if (used[m][s])
                memset(place(m, s), 0xFF, s <= 2 ? 0x10000 : 0x70000);
    memset(used, 0, sizeof(used));
    start = (struct start){ .cold = 1, .req = { 0xA5A5A5A5u, 0xA5A5A5A5u, 0xA5A5A5A5u }, .stream_allowed = 1, .max_rounds = 1 };
#ifdef KW_TEST_ENV
    start.media = KW_TEST_MEDIA;
#endif
    card = (struct card){ .cmd1_polls = 2, .areas = 2 };
    host = (struct host){ .fifo_depth = 32 };
    nor = (struct nor){ 0 };
    uart = (struct uart){ 0 };
    wdt = wdt_default;
}

void request(uint32_t cmd)
{
    start.req[0] = 0x3151524Bu;
    start.req[1] = cmd;
    start.req[2] = ~cmd;
}

/* --- Checks after a start ---
 * 부팅 후 검사 */

static uint32_t blocks(uint32_t n)
{
    return (n + 511u) & ~511u;
}

/* Puts the fill pattern back where the image `f` may have been loaded, so that what else was written stands out.
 * 이미지 `f`가 로드됐을 수 있는 자리에 채움 패턴을 복원해 다른 곳에 쓴 내용이 드러나게 한다. */
static void forget_window(const uint8_t *f)
{
    uint64_t lo = (uint64_t)get32(f + 16) - KW_DT_CODE_RAM_BASE, hi;

    if (get32(f) != 0x474D494Bu || lo >= KW_DT_CODE_RAM_SIZE)
        return;
    hi = lo + blocks(get32(f + 12)) + blocks(get32(f + 36) >> 16);
    if (hi > KW_DT_CODE_RAM_SIZE)
        hi = KW_DT_CODE_RAM_SIZE;
    memset(code_ram + lo, FILL, (size_t)(hi - lo));
}

static int all_fill(const uint8_t *p, uint32_t n)
{
    return !n || (p[0] == FILL && !memcmp(p, p + 1, n - 1));
}

/* T9. Only bytes 0..47 of data RAM (contract 5), the loader data area and the places of loaded images may differ from
 * before. An image counts as loaded when the reject code of its slot says so; that is only known for the medium that
 * was looked at last. The host keeps the variables of the ROM elsewhere; on the chip they are in the loader data area.
 * T9에서는 데이터 RAM의 바이트 0..47(규약 5), 로더 데이터 영역, 이미지가 로드된 위치만 이전과 달라도 된다. slot의 거부 코드에
 * 로드됐다고 표시되면 로드된 이미지로 본다. 이 정보는 마지막으로 확인한 매체에 대해서만 알 수 있다. 호스트에서는 ROM 변수를
 * 다른 곳에 두지만 칩에서는 로더 데이터 영역에 둔다. */
static void check_ram(void)
{
    uint32_t m, s, code;

    ram_checked++;
    for (m = 1; m <= 3; m++)
        for (s = 1; s <= 4; s++) {
            code = SHARED->reject[s - 1];
            if (used[m][s] && strchr(run.touched, m == 3 ? 'N' : 'E') &&
                (SHARED->medium != m || run.rounds > 1 || code == 0x01 || code == 0x20 || code == 0x21 || code == 0x22))
                forget_window(place(m, s));
        }
    if (uart.file && uart.len >= 512)
        forget_window(uart.file);
    CHECK(all_fill(code_ram, KW_DT_CODE_RAM_SIZE), "code RAM was written outside the images that were loaded");
    CHECK(all_fill(data_ram + 48, KW_DT_DATA_RAM_SIZE - 4096u - 48u), "data RAM was written: a gate or the RAM of an image");
    CHECK(!SHARED->vectors, "the relay word was written");
}

/* Contract 5.2, 7 and 2.3: what an image may rely on when it starts.
 * 규약 5.2, 7, 2.3에서 이미지 시작 시 보장하는 조건이다. */
static void check_started(void)
{
    const struct kw_share *s = SHARED;
    const uint8_t *f;
    uint32_t total, flags = 0, low;
    int bl1 = s->bl1_how != 0;

    run.medium = s->medium;
    run.slot = bl1 ? s->bl1_slot : s->fw_slot;
    run.how = bl1 ? s->bl1_how : s->fw_how;
    CHECK(!s->bl1_how != !s->fw_how, "the block must name one started image: how %u and %u", s->bl1_how, s->fw_how);
    CHECK(!(bl1 ? s->fw_slot : s->bl1_slot), "the block names a slot of the other type");
    CHECK((run.medium == 4) == !run.slot && (run.medium == 4) == (run.how == 4) && run.slot <= 4,
          "medium %u, slot %u and how %u do not fit", run.medium, run.slot, run.how);
    f = run.slot ? place(run.medium, run.slot) : uart.file;
    CHECK(f[5] == (bl1 ? 1 : 2), "the type of the started image is %u", f[5]);
    CHECK(s->version == 1 && s->rom == ((uint32_t)KW_DT_CHIP_ID << 16 | KW_DT_ROM_VERSION) && s->cores == KW_DT_NUM_CPUS &&
          s->clk_hz == KW_DT_RESET_HZ, "constant fields of the information block");
#ifdef KW_TEST_ENV
    CHECK(s->reset == start.reset_reason, "reset reason %u", s->reset);
#endif
    CHECK(s->bl1_version == (bl1 ? get32(f + 24) : 0), "bl1_version %u", s->bl1_version);
    CHECK(s->crc == t_crc32(data_ram + 4, 28), "CRC of the information block");

    low = start.req[0] == 0x3151524Bu && start.req[2] == ~start.req[1] ? start.req[1] & 0xFFu : 0;
    if (low)
        flags |= 0x01;
    if (!(KW_DT_BOOT_STREAM && start.stream_allowed) && ((low & 0x10u) || start.strap_rounds))
        flags |= 0x02;
    if (wdt_running())
        flags |= 0x04;
    if (KW_ROM_HAS_SIG && get32(f + 36) >> 16)
        flags |= bl1 ? 0x08 : 0x10;
    CHECK(s->flags == flags, "flags are %02x, expected %02x", s->flags, flags);

    CHECK(run.table == get32(f + 20), "jump to %08x, the entry is %08x", run.table, get32(f + 20));
    total = blocks(get32(f + 12)) + blocks(get32(f + 36) >> 16);
    CHECK(!memcmp(host_ram(get32(f + 16)), f + 0x1000, total), "RAM does not hold the bytes of the image");
    CHECK(t_crc32(f, 124) == get32(f + 124) && t_crc32(f + 0x1000, get32(f + 12)) == get32(f + 44),
          "an image with a wrong CRC was started");
    if (KW_DT_BOOT_EMMC && run.commands)                    /* also when the image came from the next medium or the stream
                                                             * 이미지가 다음 매체나 스트림에서 왔어도 적용한다 */
        card_end();
    if (run.medium == 3)
        nor_end();
    if (run.medium == 4)
        uart_end();
    CHECK((run.answer_len && run.answer[run.answer_len - 1] == 'K') == (run.medium == 4),
          "'K' must be the last byte sent when an image from the stream starts, and only then");
}

static enum outcome run_rom(void (*entry)(void))
{
    memset(&run, 0, sizeof(run));
    now = last_kick = 0;
    accesses = crc_left = delay_left = header_of = 0;
    memset(code_ram, FILL, sizeof(code_ram));
    memset(data_ram, FILL, sizeof(data_ram));
    memset(rom_blk, FILL, sizeof(rom_blk));
    SHARED->vectors = 0;                                /* the start code did this on core 0
                                                         * 시작 코드가 코어 0에서 수행한 일이다 */
    memcpy(data_ram + 36, start.req, 12);
    wdt_reset();
    card_reset();
    emmc_model_reset();
    nor_model_reset();
    uart_model_reset();
    if (!setjmp(out)) {
        entry();
        run.outcome = RETURNED;
    }
    run.time = now;
    memcpy(run.reject + 1, SHARED->reject, 4);
    return run.outcome;
}

enum outcome boot(void)
{
    if (run_rom(rom_main) == STOPPED)
        return STOPPED;
    if (run.outcome == STARTED)
        check_started();
    else
        CHECK(run.outcome == GAVE_UP, "rom_main() asked for a reset");
#ifdef KW_TEST_ENV
    CHECK(run.early_inits == 1, "%u calls of soc_early_init()", run.early_inits);
    CHECK(run.clock_ons >= run.inits, "%u calls of soc_emmc_clock_on() for %u identifications", run.clock_ons, run.inits);
#endif
    check_ram();
    return run.outcome;
}

enum outcome boot_fault(void)
{
    return run_rom(rom_fault);
}

static void (*the_part)(void);

static void enter_part(void)
{
    accesses = 1;                       /* what touch() checks at the first access is the work of rom_main(), which does not run
                                         * touch()가 첫 접근에서 검사하는 내용은 여기서 실행하지 않는 rom_main()의 역할이다 */
    the_part();
}

enum outcome boot_part(void (*part)(void))
{
    the_part = part;
    return run_rom(enter_part);
}

void expect_start(uint32_t medium, uint32_t slot, uint32_t how, uint32_t rounds)
{
    CHECK(run.outcome == STARTED, "nothing started; reject codes %02x %02x %02x %02x, devices %s", run.reject[1],
          run.reject[2], run.reject[3], run.reject[4], run.touched);
    if (run.outcome == STARTED)
        CHECK(run.medium == medium && run.slot == slot && run.how == how && run.rounds == rounds,
              "started medium %u slot %u how %u after %u rounds; expected %u %u %u after %u", run.medium, run.slot, run.how,
              run.rounds, medium, slot, how, rounds);
}

void expect_reject(uint32_t slot, uint32_t code)
{
    CHECK(run.reject[slot] == code, "reject code of slot %u is %02x, expected %02x", slot, run.reject[slot], code);
}
