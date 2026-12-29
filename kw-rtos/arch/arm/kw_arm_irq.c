/* Cortex-M device lines have a fixed owner. Every core takes its own IPI.
 * Cortex-M 장치 라인마다 담당 코어가 고정된다. IPI는 각 코어가 직접 받는다. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

#if KW_CFG_NUM_CORES > 1
static inline int is_ipi(uint32_t line)
{
#if KW_IPI_PACKETS
    return line >= KW_DT_IPI_IRQ;
#else
    return line == KW_DT_IPI_IRQ;
#endif
}

static inline uint32_t irq_core(uint32_t line)
{
#if KW_CFG_IRQ_AFFINITY
#ifdef KW_DT_TRIG_SOFT_IRQ
    if (line == KW_DT_TRIG_SOFT_IRQ)
        return KW_CFG_IRQ_CORE;
#endif
    return kw_board_irq_core(line);
#else
    (void)line;
    return KW_CFG_IRQ_CORE;
#endif
}
#endif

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
    if (is_ipi(line) || prio > KW_DT_IPI_IRQ_PRIO)
        return KW_EINVAL;               /* a less urgent handler could be preempted by it: see kw_arch_irq_sync()
                                         * 우선순위가 낮은 핸들러가 이 인터럽트에 선점될 수 있다. kw_arch_irq_sync()를
                                         * 참고한다. */
    uint32_t cpu = irq_core(line);
    if (cpu >= KW_CFG_NUM_CORES)
        return KW_EINVAL;
    if (kw_cores_online()) {
        /* A secondary can still be entering the scheduler.
         * 보조 코어가 스케줄러에 진입하는 중일 수 있다. */
        if (cpu != 0u) {
            uint32_t n;
            for (n = KW_CFG_SMP_START_POLLS; n && !(kw_cores_online() & (1u << cpu)); n--)
                kw_arch_cpu_relax();
        }
        return kw_smp_call(1u << cpu, nvic_enable, (void *)(uintptr_t)(line | prio << 16));
    }
    if (cpu != 0u)
        return KW_EINVAL;               /* only CPU 0 runs at boot / 부팅 중에는 코어 0만 동작한다. */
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

/* A separate bitmap per owner keeps a single exchange from taking another NVIC's requests.
 * 담당 코어마다 비트맵을 분리해 다른 NVIC의 요청까지 한 번에 꺼내는 일을 막는다. */
#if KW_IPI_PACKETS
#define IRQ_WORDS ((KW_DT_IPI_IRQ + 31) / 32)
#else
#define IRQ_WORDS ((KW_ARCH_NUM_IRQS + 31) / 32)
#endif
struct irq_requests {
    uint32_t off[IRQ_WORDS];
    uint32_t pend[IRQ_WORDS];
};

static struct irq_requests *requests_for(uint32_t cpu)
{
#if KW_CFG_IRQ_AFFINITY
    static struct irq_requests requests[KW_CFG_NUM_CORES];
    return &requests[cpu];
#else
    static struct irq_requests requests;
    return cpu == KW_CFG_IRQ_CORE ? &requests : NULL;
#endif
}

static void serve_off_req(struct irq_requests *req)
{
    uint32_t w;
    for (w = 0; w < IRQ_WORDS; w++)
        if (kw_arch_load(&req->off[w]))
            nvic_mask(w, kw_atomic_xchg(&req->off[w], 0u));
}

static void serve_pend_req(struct irq_requests *req)
{
    uint32_t w;
    for (w = 0; w < IRQ_WORDS; w++)
        if (kw_arch_load(&req->pend[w]))
            NVIC_ISPR[w] = kw_atomic_xchg(&req->pend[w], 0u);
}

/* Both callers pass a constant. Fold out the other NVIC write and its remote operation
 * even with -Os, so an image using only disable does not keep the pending path.
 * 호출부마다 동작이 정해져 있다. -Os에서도 쓰지 않는 NVIC 쓰기와 원격 요청을 제거해
 * 비활성화만 쓰는 이미지에 pending 경로가 남지 않게 한다. */
static KW_ARM_INLINE void irq_request(uint32_t line, int disable)
{
    kw_key_t key;
    uint32_t cpu, word = line / 32u, bit = 1u << (line % 32u);

    if (line >= KW_ARCH_NUM_IRQS || is_ipi(line))
        return;
    cpu = irq_core(line);
    if (cpu >= KW_CFG_NUM_CORES)
        return;
    key = kw_arch_irq_save();
    if (kw_arch_core_id() == cpu) {
        if (disable)
            nvic_mask(word, bit);
        else
            NVIC_ISPR[word] = bit;
    } else {
        struct irq_requests *req = requests_for(cpu);
        (void)kw_atomic_or(disable ? &req->off[word] : &req->pend[word], bit);
#if KW_IPI_PACKETS
        kw_ipi_hw_fast(cpu, disable ? KW_IPI_OFF : KW_IPI_PEND);
#else
        kw_arch_ipi(cpu);
#endif
    }
    kw_arch_irq_restore(key);
}

void kw_arch_irq_pend(uint32_t line) { irq_request(line, 0); }
void kw_arch_irq_disable(uint32_t line) { irq_request(line, 1); }

static void serve_here(void *arg) { serve_off_req(arg); }

void kw_arch_irq_sync(uint32_t line)
{
    kw_key_t key;
    uint32_t cpu;
    int here;
    struct irq_requests *req;

    if (line >= KW_ARCH_NUM_IRQS || is_ipi(line))
        return;
    cpu = irq_core(line);
    if (cpu >= KW_CFG_NUM_CORES)
        return;
    req = requests_for(cpu);
    key = kw_arch_irq_save();
    here = kw_arch_core_id() == cpu;
    if (here)
        serve_off_req(req);
    kw_arch_irq_restore(key);
    /* The IPI cannot preempt the device handler. At boot only local lines can be enabled.
     * IPI는 장치 핸들러를 선점하지 못한다. 부팅 중에는 로컬 라인만 켤 수 있다. */
    if (!here && kw_cores_online())
        (void)kw_smp_call(1u << cpu, serve_here, req);
}

void kw_arm_irq_init(void)
{
    uint32_t core = kw_arch_core_id(), line = KW_DT_IPI_IRQ;
    struct irq_requests *req = requests_for(core);

#if KW_IPI_PACKETS
    line += core;
#endif
    nvic_set_prio(line, KW_DT_IPI_IRQ_PRIO);
    NVIC_ISER[line / 32u] = 1u << (line % 32u);
    if (req != NULL) {
        serve_off_req(req);
        serve_pend_req(req);
    }
}

#if KW_IPI_PACKETS
void kw_ipi_irq_work(uint32_t core, uint32_t reasons)
{
    struct irq_requests *req = requests_for(core);

    if (req && (reasons & KW_IPI_OFF))
        serve_off_req(req);
    if (req && (reasons & KW_IPI_PEND))
        serve_pend_req(req);
}
#endif

void kw_arm_ipi_isr(void);
KW_USED void kw_arm_ipi_isr(void)
{
#if KW_IPI_PACKETS
    uint32_t ipsr;

    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    if (ipsr != 16u + KW_DT_IPI_IRQ + kw_arch_core_id())
        kw_fatal_hook(5, NULL);
#else
    struct irq_requests *req;

    kw_soc_ipi_ack();
    kw_arch_mb();
    req = requests_for(kw_arch_core_id());
    if (req != NULL) {
        serve_off_req(req);
        serve_pend_req(req);
    }
#endif
    kw_ipi_isr();
}
#endif
