/* kw-rtos, RV32 machine mode: first context of a thread, start of a core, trap dispatcher, CLINT timer, idle, time.
 * Never compiled for the target: a compiler front end has checked it.
 * kw-rtos RV32 머신 모드에서 스레드 초기 문맥, 코어 시작, 트랩 분배, CLINT 타이머, 유휴 상태, 시간을 처리한다. 타깃용으로
 * 컴파일한 적은 없으며 컴파일러 프런트엔드로 검사했다. */
#include <stddef.h>
#include "kw_internal.h"
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_TICKLESS
#include <kw/log.h>
#endif

#define RV_REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

struct kw_rv_hart kw_rv_harts[KW_CFG_NUM_CORES];
_Static_assert(offsetof(struct kw_rv_hart, istack_top) == KW_RV_H_ISTACK && offsetof(struct kw_rv_hart, scratch) == KW_RV_H_SCRATCH &&
               offsetof(struct kw_rv_hart, core) == KW_RV_H_CORE && offsetof(struct kw_rv_hart, nest) == KW_RV_H_NEST &&
               offsetof(struct kw_rv_hart, pend) == KW_RV_H_PEND && sizeof(struct kw_rv_hart) == KW_RV_HART_SIZE,
               "the assembly files know the record by the offsets in kw_arch_cpu.h");

KW_NOINIT __attribute__((aligned(16))) static uint8_t istack[KW_CFG_NUM_CORES][KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG];

static void thread_return_trap(void)
{
    kw_fatal_hook(2, NULL);
    for (;;) { }
}

void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
{
    uint32_t *f = (uint32_t *)(((uintptr_t)stack_top & ~(uintptr_t)15u) - KW_RV_FRAME);
    uint32_t i;

    for (i = 0; i < KW_RV_FRAME / 4u; i++)
        f[i] = 0;
    f[KW_RV_F_RA / 4] = (uint32_t)(uintptr_t)thread_return_trap;
    f[KW_RV_F_A0 / 4] = (uint32_t)(uintptr_t)t;
    f[KW_RV_F_MEPC / 4] = (uint32_t)(uintptr_t)kw_thread_trampoline;
    f[KW_RV_F_MSTATUS / 4] = KW_RISCV_MSTATUS_MPP | KW_RISCV_MSTATUS_MPIE;      /* mret: machine mode, interrupts on
         * mret으로 머신 모드에 복귀하고 인터럽트를 켠다. */
    return f;
}

/* ---- CLINT: 64-bit registers as two words, low word at the lower address ---------------------------
 * CLINT의 64비트 레지스터를 두 워드로 다룬다. 낮은 주소에 하위 워드가 있다. */
static uint64_t mtime(void)
{
    uint32_t hi, lo;

    do {
        hi = RV_REG(KW_SOC_CLINT_MTIME_ADDR + 4u);
        lo = RV_REG(KW_SOC_CLINT_MTIME_ADDR);
    } while (hi != RV_REG(KW_SOC_CLINT_MTIME_ADDR + 4u));
    return (uint64_t)hi << 32 | lo;
}

/* Programs the compare register of the caller, which `h` belongs to. Masked. The timer interrupt stays pending until a
 * later time is written, and may be taken once more after that: its handler looks at the clock.
 * `h`가 속한 호출자의 비교 레지스터를 설정한다. 인터럽트는 마스킹된 상태다. 타이머 인터럽트는 더 늦은 시각을 쓸 때까지
 * 대기하며 그 뒤에도 한 번 더 들어올 수 있어 핸들러가 시계를 확인한다. */
static void timer_program(const struct kw_rv_hart *h)
{
    uint32_t cmp = KW_SOC_CLINT_MTIMECMP_BASE + 8u * kw_soc_hart_index(h->core);
    uint64_t v = h->ticking ? h->next_tick : ~(uint64_t)0;

    if (h->alarm < v)
        v = h->alarm;
    RV_REG(cmp) = 0xFFFFFFFFu;          /* on the way the register is never below both the old and the new value
                                         * 설정 도중 레지스터 값이 기존 값과 새 값 양쪽보다 작아지는 일은 없다. */
    RV_REG(cmp + 4u) = (uint32_t)(v >> 32);
    RV_REG(cmp) = (uint32_t)v;
}

static void timer_isr(struct kw_rv_hart *h)
{
    uint64_t now = mtime();

#if KW_CFG_TICKLESS
    if (now >= h->alarm) {
        h->alarm = ~(uint64_t)0;
        kw_alarm_isr();                 /* may set the alarm of this hart again / 이 하트의 알람을 다시 설정할 수 있다. */
    }
#endif
    if (h->ticking && now >= h->next_tick) {
        h->next_tick += KW_SOC_MTIME_PER_TICK;          /* a late tick is followed at once by the next one
                                                         * 틱이 늦었으면 다음 틱이 바로 이어진다. */
        kw_tick_isr();
    }
    timer_program(h);
}

#if KW_CFG_TICKLESS
_Static_assert(KW_SOC_MTIME_PER_TICK == 1u << KW_SOC_MTIME_TICK_SHIFT, "tickless: KW_SOC_MTIME_PER_TICK is a power of two");

uint64_t kw_arch_clock_ticks(void) { return mtime() >> KW_SOC_MTIME_TICK_SHIFT; }

/* The latest alarm is always on the hart that set it last; other harts may hold older, earlier ones: their handlers find
 * nothing due.
 * 가장 최근에 설정한 알람은 항상 마지막 설정을 한 하트에 있다. 다른 하트에 더 이른 이전 알람이 남아 있을 수 있지만 핸들러에서
 * 처리할 일이 없음을 확인한다. */
void kw_arch_alarm_set(uint64_t tick)
{
    struct kw_rv_hart *h = kw_rv_hart();

    h->alarm = tick >= ~(uint64_t)0 >> KW_SOC_MTIME_TICK_SHIFT ? ~(uint64_t)0 : tick << KW_SOC_MTIME_TICK_SHIFT;
    timer_program(h);
}
#endif

/* ---- traps ----------------------------------------------------------------------------------------
 * 트랩 */
KW_USED void kw_rv_trap_c(uint32_t mcause, uint32_t *frame)
{
    struct kw_rv_hart *h = kw_rv_hart();

    switch (mcause) {
#if KW_CFG_NUM_CORES > 1
    case 0x80000003u:                                           /* machine software interrupt: another core asks
                                                                 * 머신 소프트웨어 인터럽트다. 다른 코어가 요청했다. */
        RV_REG(KW_SOC_CLINT_MSIP_BASE + 4u * kw_soc_hart_index(h->core)) = 0u;      /* acknowledge first
             * 먼저 수신을 확인한다. */
        __asm__ volatile("fence o, rw" : : : "memory");         /* ... then look at what was asked
                                                                 * 그다음 요청 내용을 확인한다. */
        kw_ipi_isr();
        return;
#endif
    case 0x80000007u:                                           /* machine timer interrupt / 머신 타이머 인터럽트 */
        timer_isr(h);
        return;
    case 0x8000000Bu:                                           /* machine external interrupt / 머신 외부 인터럽트 */
        kw_rv_plic_isr(h->core);
        return;
    case 11u:                                                   /* ecall: only a point to switch at
                                                                 * ecall은 전환 지점으로만 쓴다. */
        frame[KW_RV_F_MEPC / 4] += 4u;                          /* mepc is the address of the ecall itself
                                                                 * mepc는 ecall 명령 자체의 주소다. */
        return;
    default:
        kw_rv_fault(mcause, frame);
    }
}

void kw_arch_start(kw_thread_t *idle)
{
    struct kw_rv_hart *h = kw_rv_hart();

    (void)idle;
    kw_soc_core_init();
    h->alarm = ~(uint64_t)0;
    h->next_tick = mtime() + KW_SOC_MTIME_PER_TICK;
    h->ticking = 1;
    timer_program(h);
    kw_rv_plic_init(h->core);
    kw_riscv_csr_write(mie, KW_RISCV_MIE_MSIE | KW_RISCV_MIE_MTIE | KW_RISCV_MIE_MEIE);
    h->istack_top = kw_arch_hstack[h->core] + KW_CFG_HANDLER_STACK_SIZE;    /* the boot call chain ends here: handlers get
         * 여기서 부팅 호출 경로가 끝나 핸들러가 */
    kw_rv_enter_idle(istack[h->core] + KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG);             /* the whole stack
         * 스택 전체를 쓴다. */
}

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS
    struct kw_rv_hart *h;
    kw_key_t key = kw_arch_irq_save();  /* wfi ends when an interrupt is pending, masked or not
                                         * 마스킹 여부와 관계없이 대기 중인 인터럽트가 있으면 wfi가 끝난다. */

    h = kw_rv_hart();
    h->ticking = 0;
    timer_program(h);
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* masked: no handler can store a record between this look and the sleep
                                         * 마스킹했으므로 확인 후 잠들기 전까지 핸들러가 기록을 저장할 수 없다. */
#endif
    __asm__ volatile("wfi");
    h->next_tick = mtime() + KW_SOC_MTIME_PER_TICK;
    h->ticking = 1;
    timer_program(h);
    kw_arch_irq_restore(key);
#else
    __asm__ volatile("wfi");
#endif
}

/* No 64-bit division: KW_CFG_TICK_HZ divides 1000000 (kw_config.h).
 * KW_CFG_TICK_HZ로 1000000이 나누어떨어져 64비트 나눗셈이 필요 없다(kw_config.h). */
uint64_t kw_arch_time_us(void) { return kw_tick_get() * (1000000u / KW_CFG_TICK_HZ); }

static void fence_i(void *arg)
{
    (void)arg;
    __asm__ volatile("fence rw, rw\n fence.i" : : : "memory");
}

void kw_arch_code_sync(const void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
    __asm__ volatile("fence rw, rw" : : : "memory");
    (void)kw_smp_call(0xFFFFFFFFu, fence_i, NULL);              /* fence.i acts on the calling hart only
                                                                 * fence.i는 호출한 하트에만 적용된다. */
}
