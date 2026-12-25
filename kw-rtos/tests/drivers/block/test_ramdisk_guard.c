/* The guards of the RAM disk of kw/blockdev.h: nothing outside its memory is read or written, whatever is asked for, and every
 * layer does its part (kw/guard.h, kw_sweep.h). The memory lies between two fields of a pattern. No kernel, one thread. */
#include <kw/kw.h>
#include "kw_sweep.h"
#include "../../../drivers/block/ramdisk.c"         /* compiled here: ram_at() cannot be reached through an entry that holds */

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FIELD 8192u
#define DISK  12288u
static uint8_t arena[FIELD + DISK + FIELD], should[sizeof arena], data[sizeof arena], back[sizeof arena + 1u];
static struct kw_sweep_medium medium = { arena, should, sizeof arena, NULL, 0, 0 };
static kw_ramdisk_t rd;

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
/* As after a reset. */
static void forget(void)
{
#if KW_CFG_STORAGE_GUARD_LATCH
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}

static void fresh(void)
{
    uint32_t i;

    for (i = 0; i < sizeof arena; i++) {
        arena[i] = (uint8_t)(i * 7u + (i >> 8));
        data[i] = (uint8_t)(i * 31u + 5u);
    }
    forget();
    kw_sweep_begin(&medium);
}

/* op: READ, PROG or ERASE of ramdisk.c */
static int ask(int op, uint32_t block, uint32_t off, uint32_t size)
{
    return op == READ ? rd.dev.read(rd.dev.ctx, block, off, back, size) :
           op == PROG ? rd.dev.prog(rd.dev.ctx, block, off, data, size) : rd.dev.erase(rd.dev.ctx, block);
}

/* One request against a disk of n blocks of bs bytes in `real` bytes of memory. The result has to be KW_OK or `refusal`; 1: it
 * was, and nothing else has happened. */
static int request(int op, uint32_t block, uint32_t off, uint32_t size, uint32_t bs, uint32_t n, uint32_t real, int refusal)
{
    const uint64_t at = (uint64_t)block * bs + off;
    int good = block < n && kw_sweep_in(off, size, bs) && kw_sweep_in(at, size, real), r;

    if (KW_SWEEP_MUTANT == 2 && (uint64_t)(uint32_t)at + size > real + FIELD)
        return 1;                                   /* it would leave the arena and end the program */
    r = ask(op, block, off, size);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "ramdisk", block, off, size, op != READ) && !good && r == refusal;
    if (kw_sweep_in(at, size, real)) {              /* what the numbers say, whether it was allowed or not */
        if (op == READ && memcmp(back, should + FIELD + at, size) != 0)
            kw_sweep_harm++;
        if (op == PROG)
            memcpy(should + FIELD + at, data, size);
        else if (op == ERASE)
            memset(should + FIELD + at, 0xFF, size);
    } else if (op == READ && size != 0u) {
        kw_sweep_harm++;
        return 0;
    }
    return kw_sweep_accepted(&medium, "ramdisk", block, off, size, op != READ) && good;
}

/* All operations with every number that breaks a check, on the disk in `rd`. Returns the number of wrong answers. */
static uint32_t sweep(uint32_t bs, uint32_t n, uint32_t real, int refusal)
{
    static struct kw_sweep_set blocks, offs;
    uint32_t i, j, k, bad = 0, seed = 1;

    kw_sweep_edges(&blocks, n, 1);
    kw_sweep_wraps(&blocks, bs);
    kw_sweep_edges(&offs, bs, 16);
    kw_sweep_wraps(&offs, bs);
    for (i = 0; i < blocks.n; i++) {
        bad += !request(ERASE, blocks.v[i], 0, bs, bs, n, real, refusal);
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                bad += !request(READ, blocks.v[i], offs.v[j], offs.v[k], bs, n, real, refusal);
                bad += !request(PROG, blocks.v[i], offs.v[j], offs.v[k], bs, n, real, refusal);
            }
    }
    for (i = 0; i < 20000u; i++) {                  /* any numbers, half of them near the disk */
        const uint32_t near = i & 1u, all = 0xFFFFFFFFu, block = kw_sweep_rnd(&seed) % (near ? 2u * n : all);
        const uint32_t off = kw_sweep_rnd(&seed) % (near ? 2u * bs : all), size = kw_sweep_rnd(&seed) % (near ? 2u * bs : all);

        bad += !request(i & 2u ? READ : PROG, block, off, size, bs, n, real, refusal);
    }
    return bad;
}

static void test_requests(void)
{
    static const uint32_t sizes[] = { 16, 512, 4096 };
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        const uint32_t bs = sizes[i], n = 3;

        fresh();
        CHECK(kw_ramdisk_init(&rd, arena + FIELD, bs * n, bs, n) == KW_OK);
        CHECK(sweep(bs, n, bs * n, KW_EINVAL) == 0u);
        CHECK(kw_guard_seen[KW_GUARD_RAMDISK_L2] > 1000u);      /* the entry has refused them all, */
        CHECK(trip().trips == 0u && kw_guard_seen[KW_GUARD_RAMDISK_L4] == 0u);          /* and nothing came behind it */
    }
    if (((KW_GUARD_MUT) & KW_GUARD_BIT(MEM_M1)) == 0u)              /* else nobody stops the read */
        CHECK(rd.dev.read(rd.dev.ctx, 0, 0, NULL, 4) == KW_EINVAL && rd.dev.prog(rd.dev.ctx, 0, 0, NULL, 4) == KW_EINVAL);
}

static void test_init(void)
{
    static const struct { uint32_t mem, bs, n; } bad[] = {
        { 512, 512, 0 }, { 512, 0, 1 }, { 511, 512, 1 }, { 0, 512, 1 }, { 1536, 512, 4 },
        { 4096, 0x10000u, 0x10000u }, { 4096, 512, 1u << 23 }, { 4096, 512, (1u << 23) + 8u }, { 4096, 0x80000001u, 2 },
    };
    uint32_t i;

    fresh();
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memset(&rd, 0x5A, sizeof rd);
        CHECK(kw_ramdisk_init(&rd, arena + FIELD, bad[i].mem, bad[i].bs, bad[i].n) == KW_EINVAL);
        if (rd.dev.read != ram_read) {
            CHECK(rd.dev.block_count == 0x5A5A5A5Au);           /* not touched */
            continue;
        }
        (void)sweep(bad[i].bs, bad[i].n, bad[i].mem, KW_EINVAL);        /* the first layer is missing: the last one holds */
        forget();
    }
    CHECK(kw_ramdisk_init(&rd, NULL, 512, 512, 1) == KW_EINVAL);
    CHECK(kw_ramdisk_init(&rd, (void *)(UINTPTR_MAX - 100u), 512, 512, 1) == KW_EINVAL);
    CHECK(kw_ramdisk_init(&rd, arena + FIELD, 1000, 512, 1) == KW_OK);          /* a rest behind the disk */
    CHECK(sweep(512, 1, 512, KW_EINVAL) == 0u);
}

/* The last check alone, with the numbers that the entry never lets through. */
static void test_issue(void)
{
    static struct kw_sweep_set blocks, offs;
    uint32_t i, j, k, bad = 0, refused = 0;

    fresh();
    CHECK(kw_ramdisk_init(&rd, arena + FIELD, 1536, 512, 3) == KW_OK);
    kw_sweep_edges(&blocks, 3, 1);
    kw_sweep_wraps(&blocks, 512);
    kw_sweep_edges(&offs, 1536, 512);
    for (i = 0; i < blocks.n; i++)
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                const uint64_t at = (uint64_t)blocks.v[i] * 512u + offs.v[j];
                int r = 1, good = kw_sweep_in(at, offs.v[k], 1536);
                uint8_t *p = ram_at(&rd, blocks.v[i], offs.v[j], offs.v[k], &r);

                refused += !good;
                bad += good ? r != KW_OK || p != arena + FIELD + at : r != KW_EGUARD || p != NULL;
            }
    CHECK(bad == 0u && refused > 1000u && kw_guard_seen[KW_GUARD_RAMDISK_L4] == refused);
#if KW_CFG_STORAGE_GUARD > 1
    CHECK(trip().trips == refused && trip().site == KW_GUARD_SITE_RAMDISK);
#endif
}

#if KW_CFG_STORAGE_GUARD > 1
/* Something has written over the plain limits. The entry lets everything through; the sealed copy does not. */
static void test_wild_write(void)
{
    fresh();
    CHECK(kw_ramdisk_init(&rd, arena + FIELD, 1536, 512, 3) == KW_OK);
    rd.dev.block_count = 0xFFFFFFFFu;
    if (KW_CFG_STORAGE_GUARD_LATCH) {
        CHECK(rd.dev.erase(rd.dev.ctx, 2) == KW_OK && rd.dev.prog(rd.dev.ctx, 0, 0, data, 16) == KW_OK);
        CHECK(rd.dev.erase(rd.dev.ctx, 3) == KW_EGUARD && trip().site == KW_GUARD_SITE_RAMDISK && trip().start == 1536u);
        /* From now on nobody writes, not even what was right; reads go on. */
        kw_sweep_begin(&medium);
        CHECK(rd.dev.erase(rd.dev.ctx, 2) == KW_EGUARD && rd.dev.prog(rd.dev.ctx, 0, 0, data, 16) == KW_EGUARD);
        CHECK(memcmp(arena, should, sizeof arena) == 0 && trip().trips == 1u && kw_guard_seen[KW_GUARD_LATCH] == 2u);
        CHECK(rd.dev.read(rd.dev.ctx, 2, 0, back, 512) == KW_OK && back[0] == 0xFF);
        kw_sweep_begin(&medium);
    }
    forget();
    CHECK(rd.dev.read(rd.dev.ctx, 1u << 23, 0, back, 16) == KW_EGUARD);     /* wraps to block 0 */
    CHECK(rd.dev.read(rd.dev.ctx, 3, 0, back, 16) == KW_EGUARD && trip().trips == 2u);
}

static void test_broken_seal(void)
{
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        fresh();
        CHECK(kw_ramdisk_init(&rd, arena + FIELD, 1536, 512, 3) == KW_OK);
        if (i == 0u)
            rd.top.v = 0x7FFFFFFFu;
        else
            rd.top.n = 0u;
        CHECK(rd.dev.read(rd.dev.ctx, 0, 0, back, 16) == KW_EGUARD && trip().site == KW_GUARD_SITE_SEAL);
        forget();
        CHECK(rd.dev.prog(rd.dev.ctx, 0, 0, data, 16) == KW_EGUARD);
        forget();
        CHECK(rd.dev.erase(rd.dev.ctx, 0) == KW_EGUARD);
        CHECK(memcmp(arena, should, sizeof arena) == 0);
    }
}
#endif

/* A read whose destination is the running firmware; a write from there is fine. */
static void test_dest(void)
{
    static uint8_t program[1024];

    fresh();
    CHECK(kw_ramdisk_init(&rd, arena + FIELD, 1536, 512, 3) == KW_OK);
    kw_guard_code[0] = (uintptr_t)program + 256u;
    kw_guard_code[1] = (uintptr_t)program + 512u;
    CHECK(rd.dev.read(rd.dev.ctx, 0, 0, program, 257) == KW_EINVAL && rd.dev.read(rd.dev.ctx, 0, 0, program + 511, 1) == KW_EINVAL);
    CHECK(program[0] == 0u && program[256] == 0u && program[511] == 0u);
    CHECK(rd.dev.read(rd.dev.ctx, 0, 0, program, 256) == KW_OK && rd.dev.read(rd.dev.ctx, 0, 0, program + 512, 512) == KW_OK);
    CHECK(rd.dev.prog(rd.dev.ctx, 0, 0, program + 256, 256) == KW_OK && arena[FIELD] == 0u && trip().trips == 0u);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    fresh();
}

int main(void)
{
    test_requests();
    test_init();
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
