/* kw-rtos, RV32: what an image needs besides its reset code and what needs no kernel: the handler stacks and a delay.
 * Never compiled for the target: a compiler front end has checked it.
 * kw-rtos RV32 이미지에서 리셋 코드 외에 필요하고 커널 없이 쓰는 핸들러 스택과 지연이다. 타깃용으로 컴파일한 적은 없으며
 * 컴파일러 프런트엔드로 검사했다. */
#include <kw/kw_arch.h>

/* Core c uses the bytes from its top, kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE, downwards. The linker script
 * places the array and checks its size.
 * 코어 c는 스택 맨 위인 kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE부터 아래로 사용한다. 링커 스크립트가 배열을 배치하고
 * 크기를 검사한다. */
KW_USED __attribute__((section(".kw_hstack"), aligned(16)))
uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#define KW_RV_MHZ ((KW_CFG_CPU_HZ + 999999u) / 1000000u)        /* rounded up: never too short / 너무 짧아지지 않도록 올림한다. */

/* A turn takes at least KW_ARCH_BUSY_CYCLES_MIN cycles, more on a slow memory: the wait is only ever too long.
 * 반복 한 번에 최소 KW_ARCH_BUSY_CYCLES_MIN사이클이 걸리며 느린 메모리에서는 더 걸린다. 따라서 대기가 길어질 수는 있어도
 * 짧아지지는 않는다. */
void kw_arch_busy_wait(uint32_t us)
{
    volatile uint32_t n = us * KW_RV_MHZ / KW_ARCH_BUSY_CYCLES_MIN + 1u;

    while (n--)
        __asm__ volatile("nop");
}
