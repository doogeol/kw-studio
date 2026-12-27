#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include "../../../../kw-rtos/tests/target/test_host.h"

enum { ROUNDS = 16 };
static kw_thread_t left, right;
static uint32_t left_stack[512], right_stack[256];
static kw_spinlock_t lock;
static unsigned total, right_core;

static void add(void)
{
    for (unsigned i = 0; i < ROUNDS; i++) {
        uint32_t key = kw_spin_lock(&lock);
        total++;
        kw_spin_unlock(&lock, key);
    }
}

static void peer(void *arg)
{
    (void)arg;
    right_core = kw_core_id();
    add();
}

static void report(void *arg)
{
    (void)arg;
    add();
    if (kw_thread_join(&right, KW_MS(100)) != KW_OK || kw_dev_init(1) != 0)
        test_exit(2);

    /* 출력 시간을 빼고, 다른 스레드가 끝난 뒤 수면 구간만 잰다. */
    kw_tick_t start = kw_tick_get();
    if (kw_thread_sleep(KW_MS(5)) != KW_OK)
        test_exit(3);
    kw_tick_t elapsed = kw_tick_get() - start;

    unsigned mask = kw_cores_online(), here = kw_core_id();
    (void)kw_printf("온라인 마스크=%u 왼쪽 코어=%u 오른쪽 코어=%u 합계=%u\n", mask, here, right_core, total);
    (void)kw_printf("초당 틱=%u 수면 구간=%lu틱\n", (unsigned)KW_CFG_TICK_HZ, (unsigned long)elapsed);
    test_exit(mask != 3 || here != 0 || right_core != 1 || total != 2 * ROUNDS || elapsed < KW_MS(5));
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&left, "left", report, NULL, left_stack, sizeof left_stack, 2, KW_CORE(0)) != KW_OK ||
        kw_thread_create(&right, "right", peer, NULL, right_stack, sizeof right_stack, 2, KW_CORE(1)) != KW_OK ||
        kw_arch_start_secondaries() != (KW_CORE(0) | KW_CORE(1)))
        test_exit(1);
    kw_kernel_start();
    return 0;
}
