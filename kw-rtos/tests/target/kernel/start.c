/* What the reset code and kw_arch_start_secondaries() make of the information block. The runner changes the block that the
 * stub has written before the image reads it, and looks at the variables.
 *
 * With KW_CFG_BOARD_CLOCK_INIT the program is a board with a clock hook. HOOK_RESULT: what the hook returns.
 * 리셋 코드와 kw_arch_start_secondaries()가 정보 블록을 처리하는 방식을 확인한다. 실행기가 스텁이 쓴 블록을 이미지가 읽기 전에
 * 바꾸고 변수를 살핀다. KW_CFG_BOARD_CLOCK_INIT을 켜면 프로그램이 클록 훅이 있는 보드 역할을 한다. HOOK_RESULT는 훅의
 * 반환값이다. */
#include "test_image.h"
#include <kw/board_clock.h>
#include <kw/boot.h>

#ifndef HOOK_RESULT
#define HOOK_RESULT KW_OK
#endif

KW_USED volatile uint32_t has_info, cores, ready, bits, mask, online;
KW_USED volatile uint32_t steps;        /* 1 kw_soc_early_init(), 2 the hook, 3 main(), as digits in the order of the calls
                                         * kw_soc_early_init()은 1, 훅은 2, main()은 3으로 표시해 호출 순서대로 나열한다 */

static kw_thread_t t;
static uint32_t s[128];

FATAL_ENDS_THE_RUN

/* Before main() and with .bss cleared: the block has been read already.
 * main() 전이며 .bss를 지운 상태다. 블록은 이미 읽었다. */
void kw_soc_early_init(void)
{
    steps = steps * 10u + 1u;
    has_info = kw_boot_info() != NULL;
}

#if KW_CFG_BOARD_CLOCK_INIT
KW_USED int kw_board_clock_init(void)
{
    steps = steps * 10u + 2u;
    return HOOK_RESULT;
}
#endif

static void thread(void *arg)
{
    uint32_t n;

    (void)arg;
    for (n = 0; n < 10000u && kw_cores_online() != mask; n++) { }   /* a core that was released is on its way
         * 대기에서 풀린 코어가 진입 중이다 */
    online = kw_cores_online();
    finish(0);
}

int main(void)
{
    steps = steps * 10u + 3u;
    cores = kw_boot_cores();
    ready = (uint32_t)kw_boot_clock_ready();
    bits = kw_boot_request_bits();
    kw_kernel_init();
    (void)kw_thread_create(&t, "t", thread, NULL, s, sizeof(s), 5, KW_AFFINITY_ANY);
    mask = kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
