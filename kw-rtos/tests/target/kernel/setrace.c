/* kw_atomic_set() against kw_atomic_add() of the other core: core 0 adds 1 for ever, core 1 stores v and must read a
 * value >= v afterwards. With PLAIN_SET the store is a plain one, as a control: some of them get lost when they fall
 * between the load and the store of an addition.
 * kw_atomic_set()과 다른 코어의 kw_atomic_add()가 경합한다. 코어 0은 계속 1을 더하고 코어 1은 v를 저장한 뒤 v 이상의 값(>=
 * v)을 읽어야 한다. 대조군 PLAIN_SET은 일반 저장을 쓰므로 덧셈의 읽기와 쓰기 사이에 끼어든 일부 저장이 유실된다. */
#include "test_image.h"

KW_USED volatile uint32_t sets, lost;

static kw_thread_t th[2];
static uint32_t st[2][64];
static kw_atomic_t w;

FATAL_ENDS_THE_RUN

static void adder(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_atomic_add(&w, 1u);
}

static void setter(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 1; i <= 2000u; i++) {
#ifdef PLAIN_SET
        kw_smp_mb();
        kw_arch_store(&w, i << 16);
        kw_smp_mb();
#else
        kw_atomic_set(&w, i << 16);
#endif
        if (kw_atomic_get(&w) < (i << 16))
            lost++;
        sets++;
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_arch_start_secondaries();
    (void)kw_thread_create(&th[0], "add", adder, NULL, st[0], sizeof(st[0]), 5, 1u);
    (void)kw_thread_create(&th[1], "set", setter, NULL, st[1], sizeof(st[1]), 5, 2u);
    kw_kernel_start();
    return 0;
}
