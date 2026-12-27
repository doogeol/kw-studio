/* The guards of kw/spinor.h: no command for an address that the chip does not have, or that the board has kept back, ever leaves,
 * whatever is asked for, and every layer does its part (kw/guard.h, kw_sweep.h). A chip drops the address bits that it does not
 * need, so the model judges the address before it does the same. The kernel stand-in, one thread.
 * kw/spinor.h의 보호 검사를 확인한다. 어떤 요청에도 칩에 없는 주소나 보드가 따로 확보한 주소로 명령이 나가면 안 되며 모든
 * 계층이 제 역할을 해야 한다(kw/guard.h, kw_sweep.h). 칩은 필요 없는 주소 비트를 버리므로 모델은 같은 방식으로 비트를 버리기
 * 전에 주소를 판정한다. 커널 대역과 스레드 하나를 쓴다. */
#include <kw/kw.h>
#include <kw/spinor.h>
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_chip_model.h"
#include "../../../drivers/flash/spinor_cb.c"       /* compiled here: nor_addr_io() cannot be reached through an entry that holds
                                                     * 진입 검사가 제대로 막으면 nor_addr_io()에 도달할 수 없어 여기서
                                                     * 컴파일한다. */

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, \
        kw_sim_last_violation()); } } while (0)

void kw_busy_wait(uint32_t us) { kw_sim_time_advance(us); }      /* the one kernel call that the stand-in lacks
     * 커널 대역에 빠진 유일한 커널 호출 */

#define MOST (16u << 20)
static struct nor_chip hw;
static uint8_t array[MOST], should[MOST], data[8192], back[8192];
static struct kw_sweep_medium medium = { array, should, 0, &hw.cycles, 0, 0 };
static kw_spinor_t chip;

static void select_(void *ctx, int on) { ((struct nor_chip *)ctx)->pins.select(ctx, on, 0u, 10000000u); }
static void xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    uint32_t i;
    uint8_t v;

    for (i = 0; i < len; i++) {
        v = nor_chip_byte(ctx, tx != NULL ? tx[i] : 0xFFu);
        if (rx != NULL)
            rx[i] = v;
    }
}

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void forget(void)                            /* as after a reset / 리셋 직후처럼 */
{
#if KW_CFG_STORAGE_GUARD_LATCH
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}

/* A chip of this part that holds a pattern, and the driver told `told` bytes. Returns the result of the init.
 * 해당 부품의 칩에 패턴을 넣고 드라이버에 용량을 told바이트라고 알린다. 초기화 결과를 반환한다. */
static int fresh(const char *part, uint32_t told)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(part), 1 }, .link = { array } };
    uint32_t i;
    int r;

    kw_sim_bus_reset();
    kw_stub_reset();
    kw_stub_start();
    nor_chip_init(&hw, &kw_sim_host_env, &cfg);
    hw.t_pp = hw.t_4k = 50;                         /* what a chip does with its time is another test
                                                     * 칩의 시간 처리는 다른 테스트에서 검사한다. */
    for (i = 0; i < hw.size; i++)
        array[i] = (uint8_t)(i * 7u + (i >> 8) + (i >> 16));
    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 31u + 5u);
    memset(&chip, 0, sizeof chip);
    chip.select = select_;
    chip.xfer = xfer;
    chip.ctx = &hw;
    forget();
    r = kw_spinor_init(&chip, told);
    medium.bytes = hw.size;
    kw_sweep_begin(&medium);
    return r;
}

enum { READ, PROG, ERASE };

/* One request against a driver that owns the first `size` bytes. The result has to be KW_OK or KW_EINVAL; 1: it was the right
 * one, and nothing else has happened.
 * 처음 size바이트를 소유한 드라이버에 한 번 요청한다. 결과는 KW_OK 또는 KW_EINVAL이어야 한다. 올바른 결과이고 다른 변화가
 * 없으면 1이다. */
static int request(int op, uint32_t block, uint32_t off, uint32_t len, uint32_t size)
{
    const uint64_t at = (uint64_t)block * 4096u + off;
    int good = kw_sweep_in(block, 1, size / 4096u) && kw_sweep_in(off, len, 4096), inside = kw_sweep_in(at, len, size), r;
    uint32_t i;

    if ((KW_GUARD_MUT) != 0u && len > sizeof data)
        return 1;                                   /* the buffers of the test end here / 테스트 버퍼는 여기서 끝난다. */
    r = op == READ ? chip.dev.read(chip.dev.ctx, block, off, back, len) :
        op == PROG ? chip.dev.prog(chip.dev.ctx, block, off, data, len) : chip.dev.erase(chip.dev.ctx, block);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "spinor", block, off, len, 0) && !good && r == KW_EINVAL;
    if (inside && op == READ && memcmp(back, should + at, len) != 0)
        kw_sweep_harm++;
    if (inside && op != READ)
        for (i = 0; i < len; i++)
            should[at + i] = op == PROG ? (uint8_t)(should[at + i] & data[i]) : 0xFFu;
    if (!inside && len != 0u)
        kw_sweep_harm++;
    return kw_sweep_accepted(&medium, "spinor", block, off, len, op != READ && len != 0u) && good;
}

static uint32_t sweep(uint32_t size, uint32_t more)
{
    static struct kw_sweep_set blocks, offs;
    uint32_t i, j, k, bad = 0, seed = 1;
    int op;

    kw_sweep_edges(&blocks, size / 4096u, 1);
    kw_sweep_wraps(&blocks, 4096);
    kw_sweep_edges(&offs, 4096, 256);
    kw_sweep_add(&offs, 0x01000000u);
    kw_sweep_add(&offs, size);
    for (i = 0; i < blocks.n; i++) {
        bad += !request(ERASE, blocks.v[i], 0, 4096, size);
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                /* A program changes the chip, and the whole of a large one is compared then: every pair in one block only.
                 * 프로그램이 칩 내용을 바꾸면 큰 칩도 전체를 비교하므로 모든 조합을 한 블록에서만 검사한다. */
                bad += !request(READ, blocks.v[i], offs.v[j], offs.v[k], size);
                if (more || i == 0u || j == k || offs.v[j] > 4096u || offs.v[k] > 4096u)
                    bad += !request(PROG, blocks.v[i], offs.v[j], offs.v[k], size);
            }
    }
    for (i = 0; i < 100000u; i++) {
        uint32_t near = (i & 15u) == 0u, block = kw_sweep_rnd(&seed), off = kw_sweep_rnd(&seed), len = kw_sweep_rnd(&seed);

        if (near) {
            block %= size / 2048u;                  /* twice the chip / 칩 용량의 두 배 */
            off %= 6000u;
            len %= 600u;
        }
        op = (int)(i / 16u % (more ? 3u : 1u));
        bad += op == ERASE ? !request(op, block, 0, 4096, size) : !request(op, block, off, len, size);
    }
    bad += !kw_sweep_accepted(&medium, "spinor, at the end", size, 0, 0, 1);
    return bad;
}

static void test_requests(void)
{
    /* The last row: a board that keeps the upper 15 MiB of its chip for something else.
     * 마지막 행은 칩의 상위 15 MiB를 다른 용도로 확보한 보드다. */
    static const struct { const char *part; uint32_t told, size, more; } rows[] = {
        { "old-256K", 0, 0x40000u, 1 }, { "old-256K", 0x10000u, 0x10000u, 1 }, { "P25Q16H", 0, 0x200000u, 0 },
        { "W25Q32JV", 0, 0x400000u, 0 }, { "W25Q128JV", 0, 0x1000000u, 0 }, { "W25Q128JV", 0x100000u, 0x100000u, 0 },
    };
    uint32_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        CHECK(fresh(rows[i].part, rows[i].told) == KW_OK && chip.size == rows[i].size);
        nor_chip_forbid(&hw, rows[i].size, hw.size);
        CHECK(sweep(rows[i].size, rows[i].more) == 0u);
        CHECK(kw_guard_seen[KW_GUARD_SPINOR_L2] > 1000u && kw_guard_seen[KW_GUARD_SPINOR_L4] == 0u && trip().trips == 0u);
    }
    if (((KW_GUARD_MUT) & KW_GUARD_BIT(MEM_M1)) == 0u)              /* else nobody stops the read
         * 그렇지 않으면 읽기를 막을 곳이 없다. */
        CHECK(chip.dev.read(chip.dev.ctx, 0, 0, NULL, 4) == KW_EINVAL && chip.dev.prog(chip.dev.ctx, 0, 0, NULL, 4) == KW_EINVAL);
    /* A piece of 0 bytes is no command: 03h with an address behind the last byte would be one for the start of the chip.
     * 길이가 0바이트인 조각은 명령이 아니다. 마지막 바이트 다음 주소로 03h를 보내면 칩 시작 부분에 대한 명령이 된다. */
    CHECK(chip.dev.read(chip.dev.ctx, 255, 4096, back, 0) == KW_OK && chip.dev.prog(chip.dev.ctx, 255, 4096, data, 0) == KW_OK);
    CHECK(kw_sweep_refused(&medium, "spinor, nothing", 0, 0, 0, 1));
}

/* More than the ID tells: the driver has no way to believe it.
 * ID로 알 수 있는 용량보다 크다. 드라이버가 이를 신뢰할 근거가 없다. */
static void test_capacity(void)
{
    int r = fresh("old-256K", 0x80000u);

    CHECK(r == KW_EINVAL && chip.dev.read == NULL);
    if (r == KW_OK)                                 /* the first layer is missing: the seal has the size of the ID
                                                     * 첫 계층이 빠졌다. 봉인된 값은 ID가 나타내는 크기다. */
        (void)sweep(0x40000u, 1);
    CHECK(fresh("old-256K", 0x41000u) == KW_EINVAL && fresh("old-256K", 0x3F000u) == KW_OK && chip.size == 0x3F000u);
    CHECK(fresh("big-32M", 0) == KW_EINVAL);        /* beyond three address bytes: only as much as they reach
                                                     * 주소 세 바이트의 범위를 넘으면 세 바이트로 도달 가능한 만큼만 사용한다. */
    CHECK(fresh("big-32M", 0x1000000u) == KW_OK && chip.dev.block_count == 4096u);
    CHECK(fresh("big-32M", 0x1001000u) == KW_EINVAL && fresh("big-32M", 0x2000000u) == KW_EINVAL);
}

/* The last check alone, with addresses that the entry never makes.
 * 진입점에서 절대 만들지 않는 주소로 최종 검사만 실행한다. */
static void test_issue(void)
{
    static const uint8_t ops[] = { NOR_OP_READ, NOR_OP_PP, NOR_OP_SE4K };
    static struct kw_sweep_set addrs, lens;
    uint32_t i, j, k, bad = 0, refused = 0, before;

    CHECK(fresh("old-256K", 0) == KW_OK);
    kw_sweep_edges(&addrs, 0x40000u, 4096);
    kw_sweep_add(&addrs, 0x01000000u);              /* the start of the chip, for one that looks at 24 bits
                                                     * 24비트만 보는 칩에서는 칩의 시작 부분이다. */
    kw_sweep_add(&addrs, 0x01001000u);
    kw_sweep_edges(&lens, 256, 16);
    for (i = 0; i < 3u; i++)
        for (j = 0; j < addrs.n; j++)
            for (k = 0; k < lens.n; k++) {
                const uint32_t op = ops[i], a = addrs.v[j], n = lens.v[k], touched = op == NOR_OP_SE4K ? 4096u : n;
                int good = kw_sweep_in(a, touched, 0x40000u) &&
                           (op == NOR_OP_READ ? n != 0u : op == NOR_OP_PP ? n != 0u && (a & 255u) + (uint64_t)n <= 256u :
                                                                            (a & 4095u) == 0u && n == 0u);
                int r;

                if (n > sizeof back && ((KW_GUARD_MUT) != 0u || good || kw_sweep_in(a, n, 0x40000u)))
                    continue;                       /* the buffers of the test end here / 테스트 버퍼는 여기서 끝난다. */
                before = hw.cycles;
                r = nor_addr_io(&chip, op, a, op == NOR_OP_PP ? data : NULL, op == NOR_OP_READ ? back : NULL, n);
                refused += !good;
                bad += good ? r != KW_OK : r != KW_EGUARD || hw.cycles != before || hw.wel != 0u;
                if (r == KW_OK)
                    (void)nor_wait(&chip, 100);
            }
    kw_sim_violations = (KW_GUARD_MUT) != 0u ? 0u : kw_sim_violations;      /* nobody else was there to stop them
         * 이를 막을 다른 곳이 없었다. */
    CHECK(bad == 0u && refused > 1000u && kw_guard_seen[KW_GUARD_SPINOR_L4] == refused && kw_sim_violations == 0u);
    CHECK(nor_addr_io(&chip, 0xD8u, 0, NULL, NULL, 0) == KW_EGUARD);        /* no command of this driver
         * 이 드라이버의 명령이 아니다. */
    kw_seal_set(&chip.top, 0x7FFFFFFFu);            /* a limit that is wrong and well sealed: three address bytes are three
                                                     * 잘못된 한계값을 제대로 봉인해도 주소 세 바이트는 여전히 세 바이트다. */
    CHECK(nor_addr_io(&chip, NOR_OP_SE4K, 0x01000000u, NULL, NULL, 0) == KW_EGUARD);
    CHECK(nor_addr_io(&chip, NOR_OP_READ, 0x00FFFFFFu, NULL, back, 2) == KW_EGUARD);
}

#if KW_CFG_STORAGE_GUARD > 1
/* Something has written over the plain limits. The entry lets everything through; the sealed copy does not.
 * 누군가 일반 제한값을 덮어썼다. 진입 검사에서는 모두 통과하지만 봉인된 복사본에서 막는다. */
static void test_wild_write(void)
{
    uint32_t before;

    CHECK(fresh("W25Q32JV", 0) == KW_OK);
    chip.dev.block_count = 0xFFFFFFFFu;
    chip.size = 0xFFFFFFFFu;
    before = hw.cycles;
    CHECK(chip.dev.erase(chip.dev.ctx, 1024) == KW_EGUARD && hw.cycles == before);
    CHECK(trip().trips == 1u && trip().site == KW_GUARD_SITE_SPINOR);
    if (KW_CFG_STORAGE_GUARD_LATCH) {               /* nobody writes any more, not even what was right; reads go on
                                                     * 올바른 요청을 포함해 모든 쓰기를 막는다. 읽기는 계속한다. */
        CHECK(chip.dev.erase(chip.dev.ctx, 1) == KW_EGUARD && chip.dev.prog(chip.dev.ctx, 0, 0, data, 16) == KW_EGUARD);
        CHECK(hw.cycles == before && trip().trips == 1u && kw_guard_seen[KW_GUARD_LATCH] == 2u);
        CHECK(chip.dev.read(chip.dev.ctx, 2, 0, back, 512) == KW_OK && memcmp(back, array + 8192, 512) == 0);
    }
    forget();
    before = hw.cycles;
    CHECK(chip.dev.erase(chip.dev.ctx, 1u << 20) == KW_EGUARD);             /* block 0, in 32 bits / 32비트에서 블록 0 */
    forget();
    CHECK(chip.dev.prog(chip.dev.ctx, 1u << 20, 0, data, 16) == KW_EGUARD);
    CHECK(chip.dev.read(chip.dev.ctx, 4096, 0, back, 16) == KW_EGUARD);     /* block 0, in 24 bits / 24비트에서 블록 0 */
    CHECK(hw.cycles == before && memcmp(array, should, hw.size) == 0);
}

static void test_broken_seal(void)
{
    CHECK(fresh("W25Q32JV", 0) == KW_OK);
    chip.top.v = 0x7FFFFFFFu;
    CHECK(chip.dev.read(chip.dev.ctx, 0, 0, back, 16) == KW_EGUARD && trip().site == KW_GUARD_SITE_SEAL);
    forget();
    chip.top.v = 0u;
    CHECK(chip.dev.read(chip.dev.ctx, 0, 0, back, 16) == KW_EGUARD && trip().site == KW_GUARD_SITE_SEAL);
    forget();
    CHECK(chip.dev.prog(chip.dev.ctx, 0, 0, data, 16) == KW_EGUARD);
    forget();
    CHECK(chip.dev.erase(chip.dev.ctx, 0) == KW_EGUARD);
    CHECK(memcmp(array, should, hw.size) == 0 && hw.wel == 0u);
}
#endif

/* A read whose destination is the running firmware: no command goes out.
 * 실행 중인 펌웨어를 목적지로 읽기를 시도한다. 명령이 나가지 않는다. */
static void test_dest(void)
{
    uint32_t before;

    CHECK(fresh("W25Q32JV", 0) == KW_OK);
    memset(back, 0x5A, 1024);
    kw_guard_code[0] = (uintptr_t)back + 256u;
    kw_guard_code[1] = (uintptr_t)back + 512u;
    before = hw.cycles;
    CHECK(chip.dev.read(chip.dev.ctx, 0, 0, back, 257) == KW_EINVAL && chip.dev.read(chip.dev.ctx, 0, 0, back + 511, 1) == KW_EINVAL);
    CHECK(hw.cycles == before && back[0] == 0x5A && back[256] == 0x5A && back[511] == 0x5A);
    CHECK(chip.dev.read(chip.dev.ctx, 0, 0, back, 256) == KW_OK && chip.dev.read(chip.dev.ctx, 0, 0, back + 512, 512) == KW_OK);
    CHECK(memcmp(back, array, 256) == 0 && memcmp(back + 512, array, 512) == 0 && back[256] == 0x5A && back[511] == 0x5A);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
}

int main(void)
{
    test_requests();
    test_capacity();
    test_issue();
    test_dest();
#if KW_CFG_STORAGE_GUARD > 1
    test_wild_write();
    test_broken_seal();
#endif
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
