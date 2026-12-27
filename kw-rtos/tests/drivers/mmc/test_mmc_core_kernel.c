/* The lock of an eMMC host on the real kernel: threads of all cores, and a handler that is refused.
 * 실제 커널에서 모든 코어의 스레드와 거부되는 핸들러로 eMMC 호스트 잠금을 시험한다. */
#include "devicetree_generated.h"
#include <kw/emmc.h>
#include "kw_sim_bus.h"
#include "kw_test_pool.h"
#include "mmc_door.h"
#include "mmctest.h"

#define HOST (&kw_dev_host0)
#define ROUNDS 2000u

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

void kw_test_boot(void)
{
    int r = kw_mmc_host_lock(HOST);             /* boot: the core does not schedule yet
                                                 * 부팅 중이라 코어가 아직 스케줄링하지 않는다. */

    CHECK(r == KW_EISR);
    CHECK(kw_dev_init(0) == 0);
}

static uint32_t inside, overlaps, sum;

/* A sequence of commands: nobody else is in one.
 * 명령 열 하나가 실행되는 동안 다른 쪽은 명령 열 안에 없다. */
static void user(void *arg)
{
    struct kw_mmc_req req = { .opcode = 13 };
    uint32_t i, wrong = 0;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        if (kw_mmc_host_lock(HOST) != KW_OK) {
            wrong++;
            continue;
        }
        wrong += __atomic_fetch_add(&inside, 1u, __ATOMIC_SEQ_CST) != 0u;
        (void)door_request(HOST, &req);
        sum++;                                  /* protected by the lock only / 잠금만으로 보호한다. */
        if ((i & 63u) == 63u)
            kw_thread_yield();                  /* with the lock held: the others have to wait
                                                 * 잠금을 잡고 있어 다른 쪽은 기다려야 한다. */
        (void)__atomic_fetch_sub(&inside, 1u, __ATOMIC_SEQ_CST);
        kw_mmc_host_unlock(HOST);
    }
    (void)__atomic_add_fetch(&overlaps, wrong, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static void test_threads(void)
{
    uint32_t i;

    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
    for (i = 0; i < 4u; i++)
        spawn("user", user, NULL, 12, KW_CORE(i % NCORES));
    wait_done(4);
    CHECK(overlaps == 0u && sum == 4u * ROUNDS && ((const struct mmctest_data *)HOST->data)->requests == 4u * ROUNDS);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_threads)
KW_TESTS_END
