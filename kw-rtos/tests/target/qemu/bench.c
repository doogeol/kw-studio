/* What scripts/kwemu does from outside the chip, done by two timers of the chip (bench_timer.h; 0 and 1 of the MPS2) on QEMU:
 *
 *   timer 0  raises its line, the TEST_LINE of the programs, again and again; nobody clears its request, so the line is
 *            pending whenever the controller lets it through;
 *   timer 1  ends a program that does not end by itself after BENCH_LIMIT_MS milliseconds of the chip, with BENCH_LIMIT_CODE.
 *
 * Both start before main(). It also leaves behind what a stage before the firmware, or another CPU, may leave and what a
 * reset of QEMU does not: CCR.STKALIGN clear (an early Cortex-M3) and an enabled region of the MPU without access over the
 * whole RAM, with the MPU off. An image that starts at bench_entry (entry=bench_entry of the runner) finds the FPU on.
 *
 * With interrupts masked for ever only the runner ends the run.
 * scripts/kwemu가 칩 외부에서 하는 일을 QEMU에서는 칩의 타이머 두 개가 맡는다(bench_timer.h, MPS2의 타이머 0과 1). 타이머 0은
 * 프로그램의 TEST_LINE인 인터럽트 라인에 반복해서 요청을 보낸다. 아무도 요청을 지우지 않으므로 컨트롤러가 허용할 때마다 이
 * 라인은 대기 상태가 된다. 타이머 1은 칩 시간으로 BENCH_LIMIT_MS 밀리초가 지나도 스스로 끝나지 않는 프로그램을
 * BENCH_LIMIT_CODE로 종료한다. 두 타이머 모두 main() 전에 시작한다. 펌웨어 이전 단계나 다른 CPU가 남길 수 있지만 QEMU
 * 리셋으로는 생기지 않는 상태도 만든다. 초기 Cortex-M3처럼 CCR.STKALIGN을 지운다. MPU 자체는 끈 채 RAM 전체에 대한 접근을
 * 금지하는 MPU 영역을 활성화한다. 이미지가 bench_entry에서 시작하면(실행기의 entry=bench_entry) FPU가 이미 켜져 있다.
 * 인터럽트가 계속 마스킹돼 있으면 실행기만 실행을 끝낼 수 있다. */
#include <kw/kw_arch.h>
#include <kw/drv_arch.h>
#include "../test_host.h"
#include "bench_timer.h"

#ifndef BENCH_LINE_CYCLES
#define BENCH_LINE_CYCLES 700u  /* from one request of timer 0 to the next / 타이머 0의 연속된 두 요청 사이 */
#endif
#ifndef BENCH_LIMIT_MS
#define BENCH_LIMIT_MS 20000u
#endif
#ifndef BENCH_LIMIT_CODE
#define BENCH_LIMIT_CODE 0xDEADu
#endif

#define REG(base, offset) (*(volatile uint32_t *)((base) + (offset)))
#define CCR       REG(0xE000ED00u, 0x14u)
#define MPU_RNR   REG(0xE000ED00u, 0x98u)
#define MPU_RBAR  REG(0xE000ED00u, 0x9Cu)
#define MPU_RASR  REG(0xE000ED00u, 0xA0u)

/* CPACR: full access to CP10 and CP11; then the reset code. No stack, no data.
 * CPACR로 CP10과 CP11에 전체 접근을 허용한 뒤 리셋 코드를 실행한다. 스택과 데이터는 쓰지 않는다. */
void bench_entry(void);
KW_USED __attribute__((naked)) void bench_entry(void)
{
    __asm volatile(".syntax unified\n"
                   "    ldr  r0, =0xE000ED88\n    ldr  r1, [r0]\n    orr  r1, #0xF00000\n    str  r1, [r0]\n"
                   "    dsb\n    isb\n    ldr  r0, =kw_reset\n    bx   r0\n    .ltorg\n");
}

void kw_soc_early_init(void);
void kw_soc_early_init(void)
{
    __asm volatile("" : : "r"(bench_entry));    /* the linker keeps it / 링커가 유지한다 */
    CCR &= ~(1u << 9);
    MPU_RNR = 7;
    MPU_RBAR = KW_DT_DATA_RAM_BASE;
    MPU_RASR = 1u << 28 | 21u << 1 | 1u;        /* execute never, no access, 4 MB / 실행 금지, 접근 금지, 4 MB */
    bench_timer_start(BENCH_LINE_BASE, BENCH_LINE_CYCLES);
    bench_timer_start(BENCH_LIMIT_BASE, BENCH_CLOCK_HZ / 1000u * BENCH_LIMIT_MS);
    (void)kw_arch_irq_enable(BENCH_LIMIT_IRQ, BENCH_LIMIT_PRIO);
}

#if KW_CFG_DRIVER_MODEL
int kw_soc_irq(uint32_t line)
{
    if (line == BENCH_LIMIT_IRQ)
        test_exit(BENCH_LIMIT_CODE);
    return 0;                   /* TEST_LINE: the driver core masks and counts it
                                 * TEST_LINE은 드라이버 코어가 마스킹하고 횟수를 센다 */
}
#endif
