/* Driver dwcmshc on the REAL kernel: threads of all cores use the host while its handler runs on the interrupt core, and a
 * suspend comes in the middle of their transfers. The subsystem is replaced as in test_dwcmshc_line.c. Time is that of the
 * simulated tick; nothing here measures host time.
 * 실제 커널에서 dwcmshc 드라이버를 시험한다. 모든 코어의 스레드가 호스트를 쓰는 동안 핸들러가 인터럽트 코어에서 실행되고 전송
 * 중에 중단 요청이 온다. test_dwcmshc_line.c처럼 서브시스템을 대체한다. 시뮬레이션 틱으로 시간을 재며 호스트 시간은 재지
 * 않는다. */
#include "kw_test_pool.h"
#include "sdhci_fixture.h"

#define USERS  3u
#define ROUNDS 40u
#define BLOCKS 6u

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

int kw_emmc_attach(const struct kw_device *dev)
{
    int r = kw_mmc_host_lock(dev);

    if (r != KW_OK)
        return r;
    r = sdhci_walk(dev, 52000000, 8, KW_MMC_TIMING_HS);
    kw_mmc_host_unlock(dev);
    return r;
}

static uint32_t running, met;           /* transfers under way; suspends that found one
                                         * 진행 중인 전송 수와 진행 중인 전송을 발견한 중단 횟수 */
int kw_emmc_detach(const struct kw_device *dev, int park)
{
    (void)dev; (void)park;
    (void)__atomic_add_fetch(&met, __atomic_load_n(&running, __ATOMIC_SEQ_CST) != 0u, __ATOMIC_SEQ_CST);
    kw_drv_udelay(100u);                /* the driver stops the clock now: 8 clocks behind the last command
                                         * 마지막 명령 뒤 클록 8회가 지났으므로 이제 드라이버가 클록을 멈춘다. */
    return KW_OK;
}

void kw_test_boot(void)
{
    sdhci_world('A', NULL);
    CHECK(kw_dev_init(0) == 0);
}

static uint32_t good, refused, wrong;
static uint8_t out_mem[USERS][BLOCKS * 512u] __attribute__((aligned(32)));
static uint8_t in_mem[USERS][BLOCKS * 512u] __attribute__((aligned(32)));

/* Writes, reads back and compares, as often as it takes. A host that is suspended is refused, as the subsystem does.
 * 필요한 만큼 쓰고 다시 읽어 비교한다. 서브시스템처럼 중단된 호스트는 거부한다. */
static void user(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, n = 0u, no = 0u, bad = 0u;
    int r;

    while (n < ROUNDS) {
        sdhci_fill(out_mem[me], BLOCKS, 100u * me + n);
        if (kw_mmc_host_lock(HOST) != KW_OK) {
            bad++;
            break;
        }
        if (!kw_dev_is_ready(HOST)) {
            kw_mmc_host_unlock(HOST);
            no++;
            (void)kw_thread_sleep(1);
            continue;
        }
        (void)__atomic_add_fetch(&running, 1u, __ATOMIC_SEQ_CST);
        r = sdhci_blocks(HOST, KW_MMC_DATA_WRITE, 16u * me, out_mem[me], BLOCKS);
        if (r == KW_OK)
            r = sdhci_blocks(HOST, KW_MMC_DATA_READ, 16u * me, in_mem[me], BLOCKS);
        (void)__atomic_sub_fetch(&running, 1u, __ATOMIC_SEQ_CST);
        kw_mmc_host_unlock(HOST);
        bad += r != KW_OK || !sdhci_same(in_mem[me], BLOCKS, 100u * me + n);
        n++;
    }
    (void)__atomic_add_fetch(&good, n, __ATOMIC_SEQ_CST);
    (void)__atomic_add_fetch(&refused, no, __ATOMIC_SEQ_CST);
    (void)__atomic_add_fetch(&wrong, bad, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static uint32_t suspends;
static void users(uint32_t with_power)
{
    uint32_t i, live = kw_sim_dma_live(), bad = 0u;

    good = refused = wrong = 0u;
    for (i = 0; i < USERS; i++)
        spawn("user", user, (void *)(uintptr_t)i, 12, KW_CORE(i % NCORES));
    for (i = 0; with_power != 0u && i < 10u; i++) {
        (void)kw_thread_sleep(3u + 7u * (i % 3u));
        bad += kw_pm_suspend() != KW_OK || sdhci_clocks() != 0u;        /* it has waited for the transfer / 전송을 기다렸다. */
        (void)kw_thread_sleep(2);
        bad += kw_pm_resume() != 0 || sdhci_clocks() != 3u;
        suspends++;
    }
    wait_done((int)USERS);
    CHECK(bad == 0u && good == USERS * ROUNDS && wrong == 0u);
    CHECK(kw_sim_dma_live() == live && sdhci_violations() == 0u && kw_drv_irq_missed == 0u);
    if (sdhci_violations() != 0u)
        printf("  %s / %s\n", kw_sim_last_violation(), card.what != NULL ? card.what : "");
}

static void test_users(void)
{
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
    users(0u);
    CHECK(refused == 0u && hw.dma_blocks + hw.pio_blocks >= 2u * USERS * ROUNDS * BLOCKS);
}

static void test_suspend(void)
{
    users(1u);
    CHECK(suspends == 10u && met == 0u && refused != 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_users)
    KW_TEST(test_suspend)
KW_TESTS_END
