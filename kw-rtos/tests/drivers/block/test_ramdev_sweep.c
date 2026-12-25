/* Requests of every size at every place that breaks a check, for driver ramdev: kw_block_read() and kw_block_write() either say
 * KW_EINVAL or copy exactly the blocks that they name (kw_sweep.h). The device is one of the test's own, whose memory lies between
 * two fields of a pattern. The kernel stand-in, one thread. */
#include <kw/drivers/block.h>
#include <kw/dtcfg/ramdev.h>
#include "block/ramdev.h"
#include <kw/guard.h>
#include "kw_stub_kernel.h"
#include "kw_sweep.h"

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FIELD  8192u
#define BLOCKS (KW_CFG_RAMDISK_BYTES / RAMDEV_BLOCK)
static struct { uint8_t before[FIELD]; struct ramdev_data d; uint8_t after[FIELD]; } arena;
static uint8_t should[sizeof arena], data[sizeof arena], back[sizeof arena];
static struct kw_sweep_medium medium = { (const uint8_t *)&arena, should, sizeof arena, NULL, 0, 0 };
static struct kw_devstate state;
static const struct kw_device disk = { &ramdev_api, NULL, &arena.d, &state, &kw_drv_ramdev };

static int request(int write, uint32_t block, uint32_t count)
{
    const uint64_t at = (uint64_t)block * RAMDEV_BLOCK, len = (uint64_t)count * RAMDEV_BLOCK;
    int good = kw_sweep_in(block, count, BLOCKS), r;

    if (KW_SWEEP_MUTANT == 2 && (uint32_t)at + (uint64_t)(uint32_t)len > KW_CFG_RAMDISK_BYTES + FIELD)
        return 1;                                   /* it would leave the arena and end the program */
    r = write ? kw_block_write(&disk, block, data, count) : kw_block_read(&disk, block, back, count);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "ramdev", block, count, 0, write) && !good && r == KW_EINVAL;
    if (good && write)
        memcpy(should + FIELD + at, data, len);
    if (good ? !write && memcmp(back, should + FIELD + at, len) != 0 : count != 0u)
        kw_sweep_harm++;
    return kw_sweep_accepted(&medium, "ramdev", block, count, 0, write) && good;
}

int main(void)
{
    static struct kw_sweep_set set;
    uint32_t i, j, bad = 0, seed = 1;

    kw_sim_bus_reset();
    kw_stub_reset();
    kw_stub_start();
    state.state = KW_DEV_READY;
    for (i = 0; i < sizeof arena; i++) {
        ((uint8_t *)&arena)[i] = (uint8_t)(i * 7u + (i >> 8));
        data[i] = (uint8_t)(i * 31u + 5u);
    }
    kw_sweep_begin(&medium);
    kw_sweep_edges(&set, BLOCKS, 1);
    kw_sweep_wraps(&set, RAMDEV_BLOCK);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < set.n; j++)
            bad += !request(0, set.v[i], set.v[j]) + !request(1, set.v[i], set.v[j]);
    for (i = 0; i < 18u; i++)
        for (j = 0; j < 18u; j++)
            bad += !request(0, i, j) + !request(1, i, j);
    for (i = 0; i < 50000u; i++)
        bad += !request((int)(i & 1u), kw_sweep_rnd(&seed), kw_sweep_rnd(&seed));
    CHECK(bad == 0u);
    CHECK(kw_block_read(&disk, 0, NULL, 1) == KW_EINVAL && kw_block_write(&disk, 0, NULL, 1) == KW_EINVAL);
    /* a read whose destination is the running firmware */
    memset(back, 0x5A, sizeof back);
    kw_guard_code[0] = (uintptr_t)back + RAMDEV_BLOCK;
    kw_guard_code[1] = (uintptr_t)back + 2u * RAMDEV_BLOCK;
    CHECK(kw_block_read(&disk, 0, back, 2) == KW_EINVAL && kw_block_read(&disk, 0, back + 2u * RAMDEV_BLOCK - 1u, 1) == KW_EINVAL);
    CHECK(back[0] == 0x5A && back[RAMDEV_BLOCK] == 0x5A && back[2u * RAMDEV_BLOCK - 1u] == 0x5A);
    CHECK(kw_block_read(&disk, 0, back, 1) == KW_OK && back[RAMDEV_BLOCK] == 0x5A);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
