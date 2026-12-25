/* Host test of the simulated bus (arch/sim/kw_sim_bus.c) where the tests of drivers do not reach: limits, interrupt
 * lines, hooks, the table of DMA mappings; the kernel stand-in; the kinds of register bits that no model uses. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <kw/kw.h>
#include <kw/dma_map.h>
#include <kw/device.h>
#include <kw/drv_arch.h>
#include <kw/reg.h>
#include "kw_regfile.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define STORM 1000u                     /* deliveries of a line that never goes low; the next one is refused */

/* A model with one register that remembers what was written and one interrupt line that is high while it is not 0. */
struct reg_model { uint32_t value, line, ticks, order; };
static uint32_t tick_order;

static uint32_t reg_read(void *model, uint32_t off, uint32_t width)
{
    (void)off; (void)width;
    return ((struct reg_model *)model)->value;
}
static void reg_write(void *model, uint32_t off, uint32_t width, uint32_t value)
{
    struct reg_model *m = model;

    (void)off; (void)width;
    m->value = value;
    kw_sim_host_env.irq_set(kw_sim_host_env.host, m->line, value != 0u);
}
static void reg_tick(void *model)
{
    struct reg_model *m = model;

    m->ticks++;
    m->order = ++tick_order;
}
static const struct kw_sim_model_ops reg_ops = { reg_read, reg_write, reg_tick };
static struct reg_model a = { .line = 2 }, b = { .line = 5 };
static const struct kw_sim_region ra = { 0x1000u, 0x10u, &reg_ops, &a, "a" };
static const struct kw_sim_region rb = { 0x1010u, 0x10u, &reg_ops, &b, "b" };       /* touches a, overlaps nothing */

static void bus_reset(void)
{
    kw_sim_bus_reset();
    a = (struct reg_model){ .line = 2 };
    b = (struct reg_model){ .line = 5 };
    tick_order = 0;
    CHECK(kw_sim_bus_map(&rb) == KW_OK && kw_sim_bus_map(&ra) == KW_OK);
}

static void test_map(void)
{
    static const struct kw_sim_model_ops no_write = { reg_read, NULL, NULL };
    static struct kw_sim_region r[33];
    struct kw_sim_region bad = { 0x2000u, 0u, &reg_ops, &a, "bad" };
    uint32_t i, ok = 0;

    bus_reset();
    CHECK(kw_sim_bus_map(NULL) == KW_EINVAL && kw_sim_bus_map(&bad) == KW_EINVAL);
    bad.size = 4;
    bad.ops = &no_write;
    CHECK(kw_sim_bus_map(&bad) == KW_EINVAL);
    CHECK(kw_sim_bus_map(&ra) == KW_EEXIST);
    kw_sim_bus_reset();
    for (i = 0; i < 33u; i++) {
        r[i] = (struct kw_sim_region){ 0x3000u + 4u * i, 4u, &reg_ops, &a, "r" };
        ok += kw_sim_bus_map(&r[i]) == KW_OK;
    }
    CHECK(ok == 32 && kw_sim_bus_map(&r[32]) == KW_ENOMEM && kw_sim_violations == 0);
}

/* Calls kw_sim_irq_next() until it has nothing more or has returned `line` `limit` times; returns how often it was that line. */
static uint32_t deliver(int line, uint32_t limit)
{
    uint32_t n = 0;
    int got;

    while (n < limit && (got = kw_sim_irq_next()) >= 0)
        n += got == line;
    return n;
}

/* A region whose last word is cut off: an access across its end is one beside it. */
static void test_end_of_a_region(void)
{
    static const struct kw_sim_region odd = { 0x3000u, 6u, &reg_ops, &a, "odd" };

    bus_reset();
    CHECK(kw_sim_bus_map(&odd) == KW_OK);
    a.value = 0x1234u;
    CHECK(kw_reg_read32(0x3000u) == 0x1234u && kw_reg_read16(0x3004u) == 0x1234u && kw_sim_violations == 0);
    CHECK(kw_reg_read32(0x3004u) == 0xFFFFFFFFu && kw_sim_violations == 1);
    CHECK(strstr(kw_sim_last_violation(), "unmapped register address") != NULL);
    kw_reg_write32(0x3004u, 7u);
    CHECK(a.value == 0x1234u && kw_sim_violations == 2);
}

static void test_storm(void)
{
    uint32_t i, n;

    /* a level that never goes low: a violation, and the line is shut */
    bus_reset();
    kw_reg_write32(ra.base, 1);
    CHECK(kw_sim_irq_level(2) == 1 && kw_sim_irq_next() < 0);           /* not enabled yet */
    CHECK(kw_arch_irq_enable(2, 0) == KW_OK);
    CHECK(deliver(2, STORM) == STORM && kw_sim_violations == 0);
    CHECK(kw_sim_irq_next() < 0 && kw_sim_violations == 1 && strstr(kw_sim_last_violation(), "storm") != NULL);
    CHECK(kw_sim_irq_next() < 0 && kw_sim_violations == 1 && kw_sim_irq_level(2) == 1);
    /* switched on again it counts from the start; a level that was low in between is a new cause */
    CHECK(kw_arch_irq_enable(2, 0) == KW_OK && deliver(2, STORM) == STORM);
    kw_reg_write32(ra.base, 0);
    kw_reg_write32(ra.base, 1);
    CHECK(deliver(2, STORM) == STORM && kw_sim_violations == 1);

    /* a line that is raised for every delivery is no storm, however often, with a low and with a high level */
    bus_reset();
    CHECK(kw_arch_irq_enable(2, 0) == KW_OK);
    for (i = 0, n = 0; i < 3u * STORM; i++) {
        kw_sim_irq_raise(2);
        n += kw_sim_irq_next() == 2;
    }
    CHECK(n == 3u * STORM && kw_sim_irq_next() < 0 && kw_sim_violations == 0);
    kw_reg_write32(ra.base, 1);
    for (i = 0, n = 0; i < 3u * STORM; i++) {
        kw_sim_irq_raise(2);
        n += kw_sim_irq_next() == 2;
    }
    CHECK(n == 3u * STORM && kw_sim_violations == 0);

    /* the interrupts of another line do not hide a storm, and the storm does not keep the lines behind it waiting */
    bus_reset();
    CHECK(kw_arch_irq_enable(2, 0) == KW_OK && kw_arch_irq_enable(5, 0) == KW_OK && kw_arch_irq_enable(9, 0) == KW_OK);
    kw_reg_write32(rb.base, 1);
    for (i = 0, n = 0; i < STORM; i++) {
        kw_sim_irq_raise(2);
        n += kw_sim_irq_next() == 2;
        n += kw_sim_irq_next() == 5;
    }
    CHECK(n == 2u * STORM && kw_sim_violations == 0);
    kw_sim_irq_raise(9);
    CHECK(kw_sim_irq_next() == 9 && kw_sim_violations == 1);
    CHECK(kw_sim_irq_next() < 0 && kw_sim_violations == 1);
}

static void test_lines(void)
{
    /* a latch waits for the enable, is delivered once, and the lowest line comes first */
    bus_reset();
    kw_sim_irq_raise(63);
    kw_sim_irq_raise(7);
    CHECK(kw_sim_irq_next() < 0 && kw_arch_irq_enable(63, 0) == KW_OK && kw_arch_irq_enable(7, 0) == KW_OK);
    CHECK(kw_sim_irq_next() == 7 && kw_sim_irq_next() == 63 && kw_sim_irq_next() < 0);
    kw_arch_irq_disable(7);
    kw_sim_irq_raise(7);
    CHECK(kw_sim_irq_next() < 0 && kw_sim_irq_level(7) == 0 && kw_sim_violations == 0);
    /* lines that do not exist */
    CHECK(kw_arch_irq_enable(64, 0) == KW_EINVAL && kw_sim_irq_level(64) == 0 && kw_sim_violations == 0);
    kw_arch_irq_disable(64);
    kw_sim_irq_raise(64);
    CHECK(kw_sim_violations == 1);
    kw_sim_host_env.irq_set(NULL, 64, 1);
    CHECK(kw_sim_violations == 2);
    kw_sim_req_set(NULL, 63, 1);
    CHECK(kw_sim_req_get(NULL, 63) == 1 && kw_sim_violations == 2);
    kw_sim_req_set(NULL, 64, 1);
    CHECK(kw_sim_req_get(NULL, 64) == 0 && kw_sim_violations == 4);
}

static int synced;
static void *sync_line(void *arg)
{
    (void)arg;
    kw_arch_irq_sync(7);
    __atomic_store_n(&synced, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

/* kw_arch_irq_sync() waits while the handler of its line runs: until the next look for an interrupt. */
static void test_sync(void)
{
    pthread_t t;

    bus_reset();
    kw_sim_irq_raise(7);
    CHECK(kw_arch_irq_enable(7, 0) == KW_OK && kw_sim_irq_next() == 7);
    kw_arch_irq_disable(7);
    kw_arch_irq_sync(8);                                    /* another line: returns */
    CHECK(pthread_create(&t, NULL, sync_line, NULL) == 0);
    usleep(20000);
    CHECK(__atomic_load_n(&synced, __ATOMIC_SEQ_CST) == 0);
    CHECK(kw_sim_irq_next() < 0);                           /* the handler has returned */
    CHECK(pthread_join(t, NULL) == 0 && synced == 1);
}

static uint32_t polls, hooks, seen_addr, seen_width, seen_value, seen_write, watches;
static void poll(void) { polls++; }
static void hook(void *arg) { hooks += *(uint32_t *)arg; }
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg;
    watches++;
    seen_addr = (uint32_t)addr;
    seen_width = width;
    seen_value = value;
    seen_write = (uint32_t)is_write;
}

static void test_time_and_hooks(void)
{
    uint32_t one = 1;

    bus_reset();
    kw_sim_time_advance(3);
    kw_arch_busy_wait(4);
    CHECK(kw_sim_time_us() == 7 && a.ticks == 2 && b.ticks == 2 && b.order == 3 && a.order == 4);     /* map order */
    kw_sim_bus_set_irq_poll(poll);
    kw_sim_watch(watch, NULL);
    kw_sim_at_access(2, hook, &one);
    kw_reg_write8(ra.base + 1u, 0x5A);
    CHECK(polls == 1 && hooks == 0 && watches == 1);
    CHECK(seen_addr == 0x1001u && seen_width == 1 && seen_value == 0x5A && seen_write == 1);
    a.value = 0x12345678u;
    CHECK(kw_reg_read16(ra.base) == 0x5678u && polls == 2 && hooks == 1 && seen_value == 0x5678u && seen_write == 0);
    (void)kw_reg_read32(ra.base);
    CHECK(hooks == 1 && kw_sim_access_count() == 3);        /* the hook runs once */
    kw_sim_time_advance(0);
    CHECK(polls == 4 && kw_arch_irq_enable(1, 0) == KW_OK && polls == 5);
    CHECK(kw_sim_time_us() == 7 && kw_sim_violations == 0); /* no access takes time */
    kw_sim_bus_reset();
    CHECK(kw_sim_time_us() == 0 && kw_sim_access_count() == 0);
    (void)kw_reg_read32(ra.base);                           /* nothing is mapped, no hook is left */
    CHECK(kw_sim_violations == 1 && polls == 5 && watches == 3);
    kw_sim_bus_reset();
    CHECK(kw_sim_violations == 0 && kw_sim_last_violation()[0] == 0);
}

static void test_dma_table(void)
{
    static uint8_t buf[17][KW_DMA_SIZE(16)] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
    uint32_t bus[17], again = 0, i, word;

    bus_reset();
    for (i = 0; i < 16u; i++)
        CHECK(kw_dma_map(buf[i], sizeof buf[i], KW_DMA_TO_DEVICE, &bus[i]) == KW_OK);
    CHECK(kw_dma_map(buf[16], sizeof buf[16], KW_DMA_TO_DEVICE, &bus[16]) == KW_ENOMEM);
    CHECK(kw_sim_dma_live() == 16 && kw_sim_violations == 0);
    CHECK((bus[3] & 0xFFFu) == ((uintptr_t)buf[3] & 0xFFFu) && bus[3] - bus[2] > 0x00800000u);
    /* overlapping and impossible mappings */
    kw_dma_unmap(buf[0], sizeof buf[0], KW_DMA_TO_DEVICE, bus[0]);
    CHECK(kw_dma_map(buf[1], sizeof buf[1], KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 1);
    CHECK(kw_dma_map(buf[0], sizeof buf[0], (enum kw_dma_dir)4, &again) == KW_EINVAL && kw_sim_violations == 2);
    CHECK(kw_dma_map(buf[0], 0x01000000u, KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 3);
    /* what the device may touch: its mapping, to the last byte, in the direction of the mapping, while it lives */
    CHECK(kw_sim_host_env.mem_read(NULL, bus[1] + sizeof buf[1] - 4u, &word, 4) == 0 && kw_sim_violations == 3);
    CHECK(kw_sim_host_env.mem_read(NULL, bus[1] + sizeof buf[1] - 3u, &word, 4) < 0 && kw_sim_violations == 4);
    CHECK(kw_sim_host_env.mem_write(NULL, bus[1], &word, 4) < 0 && kw_sim_violations == 5);
    CHECK(kw_sim_host_env.mem_read(NULL, bus[0], &word, 4) < 0 && kw_sim_violations == 6);
    for (i = 1; i < 16u; i++)
        kw_dma_unmap(buf[i], sizeof buf[i], KW_DMA_TO_DEVICE, bus[i]);
    CHECK(kw_sim_dma_live() == 0 && kw_sim_violations == 6);
    /* a buffer that stays mapped, as a driver keeps its descriptors, is no obstacle for the others */
    CHECK(kw_dma_map(buf[0], sizeof buf[0], KW_DMA_TO_DEVICE, &bus[0]) == KW_OK);
    for (i = 0; i < 40u; i++) {
        CHECK(kw_dma_map(buf[1], sizeof buf[1], KW_DMA_TO_DEVICE, &again) == KW_OK && again - bus[0] >= 0x00800000u);
        kw_dma_unmap(buf[1], sizeof buf[1], KW_DMA_TO_DEVICE, again);
    }
    kw_dma_unmap(buf[0], sizeof buf[0], KW_DMA_TO_DEVICE, bus[0]);
    CHECK(kw_sim_dma_live() == 0 && kw_sim_violations == 6);
}

static void test_stub(void)
{
    static kw_spinlock_t lock;
    uint32_t key, inner;

    bus_reset();
    kw_stub_reset();
    kw_stub_start();
    CHECK(kw_thread_sleep(3) == KW_OK && kw_sim_time_us() == 3u * (1000000u / KW_CFG_TICK_HZ) && kw_tick_get() == 3);
    CHECK(kw_thread_sleep(0) == KW_OK && kw_tick_get() == 3 && kw_sim_violations == 0);
    key = kw_irq_lock();
    CHECK(kw_thread_sleep(3) == KW_EISR && kw_tick_get() == 3 && kw_sim_violations == 1);
    /* an interrupt waits for the last unmask, whatever happens on the bus until then */
    CHECK(kw_arch_irq_enable(7, 0) == KW_OK);
    kw_sim_irq_raise(7);
    kw_sim_time_advance(1);
    inner = kw_spin_lock(&lock);
    kw_spin_unlock(&lock, inner);
    CHECK(kw_stub_isr_count() == 0 && kw_is_in_isr() == 0);
    kw_irq_unlock(key);
    CHECK(kw_stub_isr_count() == 1 && kw_irq_spurious_line == 7);       /* no device: the core has shut the line */
    kw_spin_unlock(&lock, 0);
    CHECK(kw_sim_violations == 2);
    kw_sim_violations = 0;
    CHECK(kw_thread_sleep(KW_FOREVER) == KW_OK && kw_sim_violations == 1);     /* nobody wakes it: reported, not endless */
}

static void test_regfile(void)
{
    static const struct kw_regdef defs[2] = {
        { .off = 0, .width = 4, .reset = 0x30u, .rw = 0x0Fu, .rc = 0x10u, .ign = 0x40u },
        { .off = 4, .width = 1, .reset = 0xA5u },
    };
    struct kw_regfile f;
    uint32_t val[2];

    bus_reset();
    kw_regfile_init(&f, defs, 2, val, &kw_sim_host_env, NULL);
    CHECK(kw_regfile_get(&f, 0) == 0x30u && kw_regfile_read(&f, 0, 4) == 0x30u);
    CHECK(kw_regfile_read(&f, 0, 4) == 0x20u);              /* bit 4 was cleared by the read, bit 5 was not */
    kw_regfile_write(&f, 0, 4, 0x45u);                      /* a read-only bit that may be written back */
    CHECK(kw_regfile_get(&f, 0) == 0x25u && kw_sim_violations == 0 && f.nread == 2 && f.nwrite == 1);
    kw_regfile_write(&f, 0, 4, 0x20u);
    CHECK(kw_regfile_get(&f, 0) == 0x20u && kw_sim_violations == 1);
    f.mode = KW_REGFILE_FROZEN;
    kw_regfile_set(&f, 0, 0x13u);
    kw_regfile_write(&f, 0, 4, 0);
    CHECK(kw_regfile_read(&f, 0, 4) == 0x13u && kw_regfile_read(&f, 0, 4) == 0x13u);        /* nothing changes any more */
    f.mode = KW_REGFILE_DEAD;
    CHECK(kw_regfile_read(&f, 4, 1) == 0xFFu && kw_sim_violations == 1);
    kw_regfile_reset(&f);
    CHECK(kw_regfile_read(&f, 4, 1) == 0xA5u && kw_regfile_get(&f, 0) == 0x30u && f.nread == 1 && f.nwrite == 0);
}

/* Two mappings may touch, but share no byte, however they lie. */
static void test_dma_overlap(void)
{
    enum { UNIT = KW_DMA_SIZE(16) };
    static uint8_t buf[4 * UNIT] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
    uint32_t live, before = 0, behind = 0, again;

    bus_reset();
    CHECK(kw_dma_map(buf + UNIT, 2u * UNIT, KW_DMA_TO_DEVICE, &live) == KW_OK);
    CHECK(kw_dma_map(buf + 2 * UNIT, UNIT, KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 1);       /* its second half */
    CHECK(kw_dma_map(buf + 2 * UNIT, 2u * UNIT, KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 2);  /* begins inside */
    CHECK(kw_dma_map(buf, 2u * UNIT, KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 3);             /* ends inside */
    CHECK(kw_dma_map(buf, 4u * UNIT, KW_DMA_TO_DEVICE, &again) == KW_EINVAL && kw_sim_violations == 4);             /* around it */
    CHECK(kw_dma_map(buf, UNIT, KW_DMA_TO_DEVICE, &before) == KW_OK && kw_dma_map(buf + 3 * UNIT, UNIT, KW_DMA_TO_DEVICE, &behind) == KW_OK);
    kw_dma_unmap(buf, UNIT, KW_DMA_TO_DEVICE, before);
    kw_dma_unmap(buf + 3 * UNIT, UNIT, KW_DMA_TO_DEVICE, behind);
    kw_dma_unmap(buf + UNIT, 2u * UNIT, KW_DMA_TO_DEVICE, live);
    CHECK(kw_sim_dma_live() == 0 && kw_sim_violations == 4);
}

/* A mapping that stays, in one direction: a sync copies nothing against it. */
static void test_dma_sync_directions(void)
{
    enum { UNIT = KW_DMA_SIZE(16) };
    static uint8_t buf[UNIT] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
    uint32_t bus, word = 0x11223344u, seen = 0;

    bus_reset();
    CHECK(kw_dma_map(buf, UNIT, KW_DMA_FROM_DEVICE, &bus) == KW_OK);
    CHECK(kw_sim_host_env.mem_write(NULL, bus, &word, 4) == 0);
    kw_dma_sync_for_cpu(bus, UNIT, KW_DMA_FROM_DEVICE);
    CHECK(memcmp(buf, &word, 4) == 0);
    memset(buf, 0, UNIT);                                   /* the CPU spoils its copy: the device never sees that */
    kw_dma_sync_for_device(bus, UNIT, KW_DMA_FROM_DEVICE);
    kw_dma_sync_for_cpu(bus, UNIT, KW_DMA_FROM_DEVICE);
    CHECK(memcmp(buf, &word, 4) == 0);
    kw_dma_unmap(buf, UNIT, KW_DMA_FROM_DEVICE, bus);

    memset(buf, 0, UNIT);
    CHECK(kw_dma_map(buf, UNIT, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    kw_dma_sync_for_cpu(bus, UNIT, KW_DMA_TO_DEVICE);
    memcpy(buf, &word, 4);
    kw_dma_sync_for_cpu(bus, UNIT, KW_DMA_TO_DEVICE);       /* the device has nothing for the CPU */
    CHECK(memcmp(buf, &word, 4) == 0);
    CHECK(kw_sim_host_env.mem_read(NULL, bus, &seen, 4) == 0 && seen == 0);
    kw_dma_sync_for_device(bus, UNIT, KW_DMA_TO_DEVICE);
    CHECK(kw_sim_host_env.mem_read(NULL, bus, &seen, 4) == 0 && seen == word && memcmp(buf, &word, 4) == 0);
    CHECK(kw_sim_violations == 0);
    buf[UNIT - 1] ^= 1u;                                    /* the device may be reading it: no sync has given it back */
    kw_dma_sync_for_device(bus, UNIT, KW_DMA_TO_DEVICE);
    CHECK(kw_sim_violations == 1);
    buf[0] ^= 1u;
    kw_dma_sync_for_cpu(bus, UNIT, KW_DMA_TO_DEVICE);
    CHECK(kw_sim_violations == 2);
    kw_dma_unmap(buf, UNIT, KW_DMA_TO_DEVICE, bus);
    CHECK(kw_sim_dma_live() == 0 && kw_sim_violations == 2);
}

int main(void)
{
    test_map();
    test_end_of_a_region();
    test_storm();
    test_lines();
    test_sync();
    test_time_and_hooks();
    test_dma_table();
    test_dma_overlap();
    test_dma_sync_directions();
    test_stub();
    test_regfile();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
