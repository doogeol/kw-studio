/* Saturation of the kernel lock: one pinned thread per core takes it for ever, no tick. The runner sets the pause between
 * two holds and the start signal, and reads the counts (run_sat.py); test_conform.py compares every access of the lock
 * with the checked model.
 * 커널 잠금 포화 테스트다. 틱 없이 코어마다 고정된 스레드 하나가 계속 잠금을 잡는다. 실행기(run_sat.py)가 잠금 사이의 휴지
 * 시간과 시작 신호를 설정하고 횟수를 읽는다. test_conform.py가 모든 잠금 접근을 검증된 모델과 비교한다. */
#include "test_image.h"

#define N KW_CFG_NUM_CORES

KW_USED volatile uint32_t acquired[N], ready[N], shared, go, pause_turns;

static kw_thread_t th[N];
static uint32_t st[N][64];

FATAL_ENDS_THE_RUN

static void hammer(void *arg)
{
    uint32_t c = (uint32_t)(uintptr_t)arg, d;
    kw_key_t key;

    ready[c] = 1;
    while (!go) { }
    for (;;) {
        key = kw_lock();
        acquired[c]++;
        shared = shared + 1;
        kw_unlock(key);
        for (d = pause_turns; d; d--)
            __asm volatile("nop");
    }
}

int main(void)
{
    uint32_t c;

    kw_kernel_init();
    if (kw_arch_start_secondaries() != KW_CORE_MASK_ALL)
        finish(0xE001);
    for (c = 0; c < N; c++)
        (void)kw_thread_create(&th[c], "h", hammer, (void *)(uintptr_t)c, st[c], sizeof(st[c]), 5, 1u << c);
    kw_kernel_start();
    return 0;
}
