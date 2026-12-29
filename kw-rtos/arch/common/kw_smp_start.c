/* kw-rtos: core 0 takes over the cores that wait at their gates in the shared block (kw/boot_share.h). The other side
 * of a gate is in the ROM, or kw_arch_park of the reset code if the cores came straight into this image.
 *
 * What makes a stale RAM harmless: (1) a core jumps only after it has seen STOP and later GO; (2) core 0 writes GO only
 * after it has seen SEEN following its own ack = 0; (3) only a core that has seen STOP writes SEEN. So a GO of an earlier
 * boot starts nobody, a SEEN of an earlier boot releases nobody, and a core that leaves reset late still finds STOP.
 * kw-rtos에서 코어 0이 공유 블록(kw/boot_share.h)의 각 게이트에서 대기하는 코어를 인계받는다. 게이트 반대쪽은 ROM에 있고
 * 코어가 바로 이 이미지로 들어오면 리셋 코드의 `kw_arch_park`에 있다. RAM에 이전 값이 남아도 안전한 이유는 세 가지다. (1)
 * 코어는 STOP을 본 뒤 GO를 봐야만 점프한다. (2) 코어 0은 직접 ack = 0을 쓴 뒤 SEEN을 확인해야만 GO를 쓴다. (3) STOP을 본
 * 코어만 SEEN을 쓴다. 따라서 이전 부팅의 GO로 시작하거나 이전 SEEN으로 풀려나는 코어는 없으며 리셋에서 늦게 나온 코어도 STOP을
 * 확인할 수 있다. */
#include <stddef.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>

#if KW_CFG_NUM_CORES > 1 && !KW_CFG_SIM_BUS && defined(KW_DT_DATA_RAM_BASE)     /* the simulation starts its cores itself
     * 시뮬레이션은 코어를 직접 시작한다. */
#include <kw/boot.h>

__attribute__((weak)) void kw_soc_core_release(uint32_t core) { (void)core; }

#if KW_CFG_ATOMIC_SELFTEST
/* Core 0 and the core it has just released add to one word at the same time. Without a global
 * exclusive monitor the exclusive stores of both succeed, increments are lost and nothing faults.
 * Core 0 is the only judge; the other core touches nothing between its last st_done and st_rounds,
 * so core 0 may clear the words for the next core.
 * 코어 0과 방금 풀어 준 코어가 동시에 같은 워드에 값을 더한다. 전역 배타 모니터가 없으면 두 코어의 배타적 쓰기가 모두 성공해
 * 증가분이 유실되지만 폴트는 나지 않는다. 코어 0만 결과를 판정한다. 다른 코어는 마지막 st_done과 st_rounds 사이에 아무것도
 * 건드리지 않으므로 코어 0이 다음 코어를 위해 워드를 지울 수 있다. */
static KW_ARCH_SHARED_DATA uint32_t st_word;
static KW_ARCH_SHARED_DATA uint32_t st_ready;
static KW_ARCH_SHARED_DATA uint32_t st_done;
static KW_ARCH_SHARED_DATA uint32_t st_rounds;      /* written by core 0 only: tests passed / 테스트 통과 표시로 코어 0만 쓴다. */

static int st_wait(uint32_t *word)                  /* until both cores have set their bit
                                                     * 두 코어가 각자 비트를 켤 때까지 기다린다. */
{
    uint32_t n;
    for (n = KW_CFG_SMP_START_POLLS; n && kw_atomic_get(word) != 3u; n--)
        kw_arch_cpu_relax();
    return n != 0;
}

KW_USED void kw_arch_atomic_selftest(uint32_t my_bit)       /* 1 on core 0, 2 on the core being started
                                                             * 코어 0은 1, 시작하는 코어는 2다. */
{
    uint32_t round = kw_arch_load(&st_rounds), i, d;
    int ok;

    (void)kw_atomic_or(&st_ready, my_bit);
    ok = st_wait(&st_ready);
    for (i = 0; i < 4096u; i++) {
        (void)kw_atomic_add(&st_word, 1u);
        /* Sweep the relative phase of the two writers. This bounded delay
         * must not yield the host CPU on every instruction under MTTCG.
         * 두 코어의 쓰기 시점을 조금씩 바꾼다. 지연 루프에서 명령마다
         * MTTCG의 호스트 스레드를 양보하지 않는다. */
        for (d = my_bit == 2u ? i & 15u : 0u; d; d--) {
#if defined(__arm__)
            __asm__ volatile("nop");
#else
            kw_arch_cpu_relax();
#endif
        }
    }
    (void)kw_atomic_or(&st_done, my_bit);
    if (my_bit == 2u) {
        while (kw_arch_load(&st_rounds) == round)   /* for ever if core 0 has found an error
                                                     * 코어 0이 오류를 찾았으면 계속 기다린다. */
            kw_arch_cpu_relax();
        return;
    }
    if (!st_wait(&st_done) || !ok || kw_atomic_get(&st_word) != 8192u)
        kw_fatal_hook(5, NULL);                     /* atomic operations do not work between cores
                                                     * 코어 사이의 원자 연산이 동작하지 않는다. */
    st_word = st_ready = st_done = 0;
    kw_arch_mb();
    kw_arch_store(&st_rounds, round + 1u);
}
#endif

uint32_t kw_arch_start_secondaries(void)
{
    uint32_t started = 1u, cores = kw_boot_cores(), c, n;   /* a core that the ROM does not know never comes to its gate
                                                             * ROM이 모르는 코어는 게이트에 오지 않는다. */

    for (c = 1; c < cores; c++) {
        struct kw_boot_gate *g = &KW_BOOT_SHARE->gate[c - 1u];

        g->ack = 0;
        kw_arch_mb();
        g->cmd = KW_BOOT_STOP;
        kw_arch_mb();
        kw_soc_core_release(c);                     /* a core that hardware still holds in reset
                                                     * 하드웨어가 아직 리셋 상태로 잡아 둔 코어다. */
        for (n = KW_CFG_SMP_START_POLLS; n && g->ack != KW_BOOT_SEEN; n--)
            kw_arch_cpu_relax();
        if (!n)
            continue;                               /* absent or silent: it stays parked / 없거나 응답이 없어 계속 대기시킨다. */
        g->entry = (uint32_t)(uintptr_t)kw_arch_secondary_entry;
        kw_arch_mb();
        g->cmd = KW_BOOT_GO;
        started |= 1u << c;
#if KW_CFG_ATOMIC_SELFTEST
        kw_arch_atomic_selftest(1u);
#endif
    }
#if KW_CFG_IRQ_AFFINITY && defined(__arm__)
    /* Any core can own a device line. / 모든 코어가 장치 라인을 맡을 수 있다. */
    if (started != (UINT32_MAX >> (32 - KW_CFG_NUM_CORES)))
        kw_fatal_hook(5, NULL);
#elif KW_CFG_TICK_CORE != 0 || KW_CFG_IRQ_CORE != 0
    /* Kernel time and the device interrupts each live on one core: without it the image cannot work.
     * 커널 시간과 장치 인터럽트는 각각 한 코어가 담당한다. 해당 코어가 없으면 이미지가 동작하지 않는다. */
    if (~started & ((1u << KW_CFG_TICK_CORE) | (1u << KW_CFG_IRQ_CORE)))
        kw_fatal_hook(5, NULL);
#endif
#if !KW_CFG_SMP_AUTO_MIGRATE && !(KW_CFG_IRQ_AFFINITY && defined(__arm__))
    if (started != (UINT32_MAX >> (32 - KW_CFG_NUM_CORES)))
        kw_sched_boot_mask(started);
#endif
    return started;
}
#endif
