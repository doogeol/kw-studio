/* kw-rtos: core 0 takes over the cores that wait at their gates in the shared block (kw/boot_share.h). The other side
 * of a gate is in the ROM, or kw_arch_park of the reset code if the cores came straight into this image.
 *
 * What makes a stale RAM harmless: (1) a core jumps only after it has seen STOP and later GO; (2) core 0 writes GO only
 * after it has seen SEEN following its own ack = 0; (3) only a core that has seen STOP writes SEEN. So a GO of an earlier
 * boot starts nobody, a SEEN of an earlier boot releases nobody, and a core that leaves reset late still finds STOP. */
#include <stddef.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>

#if KW_CFG_NUM_CORES > 1 && !KW_CFG_SIM_BUS && defined(KW_DT_DATA_RAM_BASE)     /* the simulation starts its cores itself */
#include <kw/boot.h>

__attribute__((weak)) void kw_soc_core_release(uint32_t core) { (void)core; }

#if KW_CFG_ATOMIC_SELFTEST
/* Core 0 and the core it has just released add to one word at the same time. Without a global
 * exclusive monitor the exclusive stores of both succeed, increments are lost and nothing faults.
 * Core 0 is the only judge; the other core touches nothing between its last st_done and st_rounds,
 * so core 0 may clear the words for the next core. */
static KW_ARCH_SHARED_DATA uint32_t st_word;
static KW_ARCH_SHARED_DATA uint32_t st_ready;
static KW_ARCH_SHARED_DATA uint32_t st_done;
static KW_ARCH_SHARED_DATA uint32_t st_rounds;      /* written by core 0 only: tests passed */

static int st_wait(uint32_t *word)                  /* until both cores have set their bit */
{
    uint32_t n;
    for (n = KW_CFG_SMP_START_POLLS; n && kw_atomic_get(word) != 3u; n--)
        kw_arch_cpu_relax();
    return n != 0;
}

KW_USED void kw_arch_atomic_selftest(uint32_t my_bit)       /* 1 on core 0, 2 on the core being started */
{
    uint32_t round = kw_arch_load(&st_rounds), i, d;
    int ok;

    (void)kw_atomic_or(&st_ready, my_bit);
    ok = st_wait(&st_ready);
    for (i = 0; i < 4096u; i++) {
        (void)kw_atomic_add(&st_word, 1u);
        for (d = my_bit == 2u ? i & 15u : 0u; d; d--)
            kw_arch_cpu_relax();                    /* cores in step: move through every phase */
    }
    (void)kw_atomic_or(&st_done, my_bit);
    if (my_bit == 2u) {
        while (kw_arch_load(&st_rounds) == round)   /* for ever if core 0 has found an error */
            kw_arch_cpu_relax();
        return;
    }
    if (!st_wait(&st_done) || !ok || kw_atomic_get(&st_word) != 8192u)
        kw_fatal_hook(5, NULL);                     /* atomic operations do not work between cores */
    st_word = st_ready = st_done = 0;
    kw_arch_mb();
    kw_arch_store(&st_rounds, round + 1u);
}
#endif

uint32_t kw_arch_start_secondaries(void)
{
    uint32_t started = 1u, cores = KW_CFG_NUM_CORES, c, n;

#if KW_CFG_BOOT                                     /* a core that the ROM does not know never comes to its gate */
    if (kw_boot_cores() < cores)
        cores = kw_boot_cores();
#endif
    for (c = 1; c < cores; c++) {
        struct kw_boot_gate *g = &KW_BOOT_SHARE->gate[c - 1u];

        g->ack = 0;
        kw_arch_mb();
        g->cmd = KW_BOOT_STOP;
        kw_arch_mb();
        kw_soc_core_release(c);                     /* a core that hardware still holds in reset */
        for (n = KW_CFG_SMP_START_POLLS; n && g->ack != KW_BOOT_SEEN; n--)
            kw_arch_cpu_relax();
        if (!n)
            continue;                               /* absent or silent: it stays parked */
        g->entry = (uint32_t)(uintptr_t)kw_arch_secondary_entry;
        kw_arch_mb();
        g->cmd = KW_BOOT_GO;
        started |= 1u << c;
#if KW_CFG_ATOMIC_SELFTEST
        kw_arch_atomic_selftest(1u);
#endif
    }
#if KW_CFG_TICK_CORE != 0 || KW_CFG_IRQ_CORE != 0
    /* Kernel time and the device interrupts each live on one core: without it the image cannot work. */
    if (~started & ((1u << KW_CFG_TICK_CORE) | (1u << KW_CFG_IRQ_CORE)))
        kw_fatal_hook(5, NULL);
#endif
    return started;
}
#endif
