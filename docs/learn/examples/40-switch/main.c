#include <kw/app.h>
#include "test_host.h"

/* 코어가 하나라야 선점만 막아도 상대의 준비 상태를 찍을 수 있다. */
_Static_assert(KW_CFG_NUM_CORES == 1, "코어 하나로 실행하세요");
static kw_sem_t gate;
static kw_thread_t worker;
static uint32_t stack[256];

static void high(void *arg)
{
    (void)arg;
    if (kw_sem_take(&gate, KW_FOREVER) != KW_OK)
        test_exit(1);
    (void)kw_printf("2. high 실행\n");
}

static int observe(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kw_sem_init(&gate, 0, 1);
    if (kw_thread_create(&worker, "high", high, NULL, stack, sizeof stack,
                         1, KW_AFFINITY_ANY) != KW_OK)
        test_exit(2);
    int before = kw_thread_state(&worker);
    (void)kw_printf("1. give 전 BLOCKED=%d\n", before == KW_THREAD_BLOCKED);

    kw_sched_lock();
    int rc = kw_sem_give(&gate);
    int during = kw_thread_state(&worker);
    kw_sched_unlock();  /* 이 지점에서 high가 실행될 수 있다. */

    int after = kw_thread_state(&worker);
    (void)kw_printf("3. 잠금 중 READY=%d, 해제 후 DEAD=%d\n",
                    during == KW_THREAD_READY, after == KW_THREAD_DEAD);
    if (rc != KW_OK || before != KW_THREAD_BLOCKED || during != KW_THREAD_READY ||
        after != KW_THREAD_DEAD || kw_thread_join(&worker, KW_NO_WAIT) != KW_OK)
        test_exit(3);
    test_exit(0);
}

KW_APP("observe", 1, observe, 1024, 4);
