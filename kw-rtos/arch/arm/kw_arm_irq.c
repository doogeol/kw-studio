/* kw-rtos, Cortex-M: device interrupt lines, all taken by core KW_CFG_IRQ_CORE, and the inter-processor interrupt.
 * kw-rtos Cortex-M에서 모든 장치 인터럽트 라인은 KW_CFG_IRQ_CORE 코어가 받는다. 코어 간 인터럽트도 여기서 처리한다. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

/* Without the driver core nobody serves a device line: it is masked and stays off.
 * 드라이버 코어가 없으면 장치 라인을 처리할 곳이 없으므로 마스킹한 채 꺼 둔다. */
__attribute__((weak)) void kw_irq_dispatch(uint32_t line) { kw_arch_irq_disable(line); }

#if KW_ARCH_NUM_IRQS
static void nvic_mask(uint32_t word, uint32_t bits)     /* on the interrupt core / 인터럽트 코어에서 실행한다. */
{
    NVIC_ICER[word] = bits;
    kw_arm_dsb();
    kw_arm_isb();                       /* no handler of these lines starts after this
                                         * 이후 이 라인들의 핸들러가 새로 시작하지 않는다. */
}

static void nvic_set_prio(uint32_t line, uint32_t prio) /* line disabled, interrupts masked
                                                         * 라인이 꺼져 있고 인터럽트는 마스킹돼 있다. */
{
    uint32_t shift = 8u * (line % 4u);
    uint32_t v = NVIC_IPR[line / 4u] & ~(0xFFu << shift);
    NVIC_IPR[line / 4u] = v | (prio << (8 - KW_ARM_PRIO_BITS)) << shift;
}

static void nvic_enable(void *arg)      /* arg: line | prio << 16; on the interrupt core, masked
                                         * arg는 line | prio << 16이다. 인터럽트 코어에서 마스킹한 채 실행한다. */
{
    uint32_t v = (uint32_t)(uintptr_t)arg, line = v & 0xFFFFu;
    nvic_mask(line / 32u, 1u << (line % 32u));
    nvic_set_prio(line, v >> 16);
    NVIC_ISER[line / 32u] = 1u << (line % 32u);
}

int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    if (line >= KW_ARCH_NUM_IRQS || prio >= (1u << KW_ARM_PRIO_BITS))
        return KW_EINVAL;
#if KW_CFG_KERNEL_IRQ_PRIO
    if ((prio << (8 - KW_ARM_PRIO_BITS)) < KW_CFG_KERNEL_IRQ_PRIO)
        return KW_EINVAL;               /* the kernel could not mask it / 커널이 마스킹할 수 없는 우선순위다. */
#endif
#if KW_CFG_NUM_CORES > 1
    if (line == KW_DT_IPI_IRQ || prio > KW_DT_IPI_IRQ_PRIO)
        return KW_EINVAL;               /* a less urgent handler could be preempted by it: see kw_arch_irq_sync()
                                         * 우선순위가 낮은 핸들러가 이 인터럽트에 선점될 수 있다. kw_arch_irq_sync()를
                                         * 참고한다. */
    if (kw_cores_online()) {            /* threads run: core 0 is online (kw_kernel_start())
                                         * 스레드가 실행 중이므로 코어 0은 가동 중이다(kw_kernel_start()). */
#if KW_CFG_IRQ_CORE != 0
        uint32_t n;                     /* the interrupt core answered at start and is about to arrive
                                         * 인터럽트 코어가 시작 시 응답했고 곧 도달한다. */
        for (n = KW_CFG_SMP_START_POLLS; n && !(kw_cores_online() & (1u << KW_CFG_IRQ_CORE)); n--)
            kw_arch_cpu_relax();
#endif
        return kw_smp_call(1u << KW_CFG_IRQ_CORE, nvic_enable, (void *)(uintptr_t)(line | prio << 16));
    }
#if KW_CFG_IRQ_CORE != 0
    return KW_EINVAL;                   /* boot context runs on core 0: too early for another core
                                         * 부팅 코드는 코어 0에서 실행된다. 아직 다른 코어를 쓰기에는 이르다. */
#endif
#endif
    {
        kw_key_t key = kw_arch_irq_save();
        nvic_enable((void *)(uintptr_t)(line | prio << 16));
        kw_arch_irq_restore(key);
    }
    return KW_OK;
}
#else
int kw_arch_irq_enable(uint32_t line, uint32_t prio) { (void)line; (void)prio; return KW_EINVAL; }
#endif

#if KW_CFG_NUM_CORES == 1
void kw_arch_irq_disable(uint32_t line)
{
#if KW_ARCH_NUM_IRQS
    if (line < KW_ARCH_NUM_IRQS)
        nvic_mask(line / 32u, 1u << (line % 32u));
#endif
    (void)line;
}
void kw_arch_irq_sync(uint32_t line) { (void)line; }
void kw_arch_irq_pend(uint32_t line)
{
#if KW_ARCH_NUM_IRQS
    if (line < KW_ARCH_NUM_IRQS)
        NVIC_ISPR[line / 32u] = 1u << (line % 32u);
#endif
    (void)line;
}
void kw_arm_irq_init(void) { }

#else /* several cores: the NVIC is private to its core / 코어가 여럿이면 NVIC는 코어별로 따로 있다. */

/* Lines that other cores want masked, or pending. The interrupt core serves them in its IPI handler.
 * 다른 코어가 마스킹하거나 대기 상태로 만들도록 요청한 라인이다. 인터럽트 코어의 IPI 핸들러가 처리한다. */
static uint32_t off_req[(KW_ARCH_NUM_IRQS + 31) / 32];
static uint32_t pend_req[(KW_ARCH_NUM_IRQS + 31) / 32];

static void serve_off_req(void)         /* on the interrupt core, interrupts masked or in a handler
                                         * 인터럽트 코어에서 인터럽트를 마스킹했거나 핸들러 안이다. */
{
    uint32_t w;
    for (w = 0; w < sizeof(off_req) / sizeof(off_req[0]); w++)
        if (kw_arch_load(&off_req[w]))
            nvic_mask(w, kw_atomic_xchg(&off_req[w], 0u));
}

static void serve_pend_req(void)        /* likewise / 위와 같다. */
{
    uint32_t w;
    for (w = 0; w < sizeof(pend_req) / sizeof(pend_req[0]); w++)
        if (kw_arch_load(&pend_req[w]))
            NVIC_ISPR[w] = kw_atomic_xchg(&pend_req[w], 0u);
}

void kw_arch_irq_pend(uint32_t line)
{
    kw_key_t key;

    if (line >= KW_ARCH_NUM_IRQS || line == KW_DT_IPI_IRQ)
        return;
    key = kw_arch_irq_save();
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE) {
        NVIC_ISPR[line / 32u] = 1u << (line % 32u);
    } else {
        (void)kw_atomic_or(&pend_req[line / 32u], 1u << (line % 32u));
        kw_arch_ipi(KW_CFG_IRQ_CORE);
    }
    kw_arch_irq_restore(key);
}

void kw_arch_irq_disable(uint32_t line)
{
    kw_key_t key;

    if (line >= KW_ARCH_NUM_IRQS || line == KW_DT_IPI_IRQ)
        return;
    key = kw_arch_irq_save();
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE) {
        nvic_mask(line / 32u, 1u << (line % 32u));
    } else {
        (void)kw_atomic_or(&off_req[line / 32u], 1u << (line % 32u));
        kw_arch_ipi(KW_CFG_IRQ_CORE);
    }
    kw_arch_irq_restore(key);
}

static void serve_here(void *arg) { (void)arg; serve_off_req(); }      /* the request was made before the call
     * 호출 전에 요청했다. */

void kw_arch_irq_sync(uint32_t line)
{
    kw_key_t key = kw_arch_irq_save();
    int here = kw_arch_core_id() == KW_CFG_IRQ_CORE;

    (void)line;
    if (here)                           /* a thread runs here: no handler does
                                         * 여기서는 스레드가 실행 중이므로 핸들러는 실행 중이 아니다. */
        serve_off_req();                /* requests made on another core before this thread moved
                                         * 이 스레드가 이동하기 전에 다른 코어에서 한 요청이다. */
    kw_arch_irq_restore(key);
    if (!here && kw_cores_online())     /* the IPI cannot preempt a device handler; boot context: no line is on there
                                         * IPI는 장치 핸들러를 선점할 수 없다. 부팅 중에는 그 코어에서 켜진 라인이 없다. */
        (void)kw_smp_call(1u << KW_CFG_IRQ_CORE, serve_here, NULL);
}

void kw_arm_irq_init(void)              /* every core, from kw_arm_start_prepare()
                                         * 모든 코어에서 kw_arm_start_prepare()가 호출한다. */
{
    nvic_set_prio(KW_DT_IPI_IRQ, KW_DT_IPI_IRQ_PRIO);
    NVIC_ISER[KW_DT_IPI_IRQ / 32u] = 1u << (KW_DT_IPI_IRQ % 32u);
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE)
        serve_pend_req();               /* of boot code on another core, before this one took interrupts
                                         * 이 코어가 인터럽트를 받기 전에 다른 코어의 부팅 코드가 보낸 요청이다. */
}

void kw_arm_ipi_isr(void);              /* vector of line KW_DT_IPI_IRQ / KW_DT_IPI_IRQ 라인의 벡터 */
KW_USED void kw_arm_ipi_isr(void)
{
    kw_soc_ipi_ack();                   /* first: a request raised from here on interrupts again
                                         * 먼저 처리한다. 이 시점부터 발생한 요청은 인터럽트를 다시 일으킨다. */
    kw_arch_mb();
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE) {
        serve_off_req();
        serve_pend_req();
    }
    kw_ipi_isr();
}
#endif
