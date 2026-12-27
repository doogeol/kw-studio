/* kw-rtos, RV32: device interrupt lines through a PLIC (RISC-V PLIC specification 1.0.0), all taken by core
 * KW_CFG_IRQ_CORE. Line n is source n. The levels of the devicetree, 0 = most urgent, become the priorities
 * KW_DT_IRQ_PRIO_LEVELS .. 1: priority 0 means "never" to a PLIC. Never compiled for the target: a compiler front end has
 * checked it.
 * kw-rtos RV32에서 PLIC(RISC-V PLIC 규격 1.0.0)를 통해 장치 인터럽트 라인을 처리하며 KW_CFG_IRQ_CORE 코어가 전부 받는다. 라인
 * n은 소스 n이다. 0이 가장 긴급한 devicetree 레벨을 KW_DT_IRQ_PRIO_LEVELS부터 1까지의 우선순위로 바꾼다. PLIC에서 우선순위 0은
 * 절대 받지 않는다는 뜻이다. 타깃용으로 컴파일한 적은 없으며 컴파일러 프런트엔드로 검사했다. */
#include "kw_internal.h"

#define RV_REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define PLIC_PRIO(id)        RV_REG(KW_SOC_PLIC_BASE + 4u * (id))
#define PLIC_ENABLE(ctx, id) RV_REG(KW_SOC_PLIC_BASE + 0x2000u + 0x80u * (ctx) + 4u * ((id) / 32u))
#define PLIC_THRESHOLD(ctx)  RV_REG(KW_SOC_PLIC_BASE + 0x200000u + 0x1000u * (ctx))
#define PLIC_CLAIM(ctx)      RV_REG(KW_SOC_PLIC_BASE + 0x200004u + 0x1000u * (ctx))

/* Without the driver core nobody serves a device line: it is masked and stays off.
 * 드라이버 코어가 없으면 장치 라인을 처리할 곳이 없으므로 마스킹한 채 꺼 둔다. */
__attribute__((weak)) void kw_irq_dispatch(uint32_t line) { kw_arch_irq_disable(line); }

void kw_rv_plic_init(uint32_t core)
{
    PLIC_THRESHOLD(kw_soc_plic_context(core)) = 0u;             /* every priority but 0 passes
                                                                 * 0을 제외한 모든 우선순위를 통과시킨다. */
}

#if KW_ARCH_NUM_IRQS
static kw_spinlock_t plic_lock;         /* the enable words are read, changed and written, from any core
                                         * 어느 코어에서든 활성화 워드를 읽고 수정해 쓴다. */

static void set_enable(uint32_t line, int on)
{
    kw_key_t key = kw_spin_lock(&plic_lock);
    volatile uint32_t *en = &PLIC_ENABLE(kw_soc_plic_context(KW_CFG_IRQ_CORE), line);
    uint32_t bit = 1u << (line % 32u);

    *en = on ? *en | bit : *en & ~bit;
    kw_arch_mb();
    kw_spin_unlock(&plic_lock, key);
}

int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    if (line == 0u || line >= KW_ARCH_NUM_IRQS || prio >= KW_DT_IRQ_PRIO_LEVELS)
        return KW_EINVAL;
#if KW_CFG_IRQ_CORE != 0
    if (!kw_cores_online())
        return KW_EINVAL;               /* boot context runs on core 0: too early for another core
                                         * 부팅 코드는 코어 0에서 실행된다. 아직 다른 코어를 쓰기에는 이르다. */
#endif
    PLIC_PRIO(line) = KW_DT_IRQ_PRIO_LEVELS - prio;
    set_enable(line, 1);
    return KW_OK;
}

void kw_arch_irq_disable(uint32_t line)
{
    if (line != 0u && line < KW_ARCH_NUM_IRQS)
        set_enable(line, 0);
}

void kw_rv_plic_isr(uint32_t core)
{
    uint32_t ctx = kw_soc_plic_context(core), id;

    while ((id = PLIC_CLAIM(ctx)) != 0u) {                      /* 0: nothing is pending any more
                                                                 * 0이면 더는 대기 중인 요청이 없다. */
        volatile uint32_t *en = &PLIC_ENABLE(ctx, id);
        uint32_t v;
        kw_key_t key;

        kw_irq_dispatch(id);
        key = kw_spin_lock(&plic_lock);
        v = *en;                                                /* the handler may have masked its line: the PLIC would
                                                                 * 핸들러가 자기 라인을 마스킹했을 수 있다. 그러면 PLIC가 */
        *en = v | 1u << (id % 32u);                             /* ignore the completion, and the line would stay silent
                                                                 * 완료 통지를 무시해 해당 라인의 인터럽트가 */
        PLIC_CLAIM(ctx) = id;                                   /* for ever. Nothing is taken meanwhile: MIE is 0
                                                                 * 영구히 오지 않는다. 그동안 MIE가 0이므로 다른 인터럽트를
                                                                 * 받지 않는다. */
        *en = v;
        kw_spin_unlock(&plic_lock, key);
    }
}
#else
int kw_arch_irq_enable(uint32_t line, uint32_t prio) { (void)line; (void)prio; return KW_EINVAL; }
void kw_arch_irq_disable(uint32_t line) { (void)line; }
void kw_rv_plic_isr(uint32_t core) { (void)core; }              /* no line is ever enabled / 어떤 라인도 켜지지 않는다. */
#endif

#if KW_CFG_NUM_CORES == 1
void kw_arch_irq_sync(uint32_t line) { (void)line; }            /* a thread or boot code runs: no handler does
                                                                 * 스레드나 부팅 코드가 실행 중이므로 실행 중인 핸들러가 없다. */
#else
static void nothing(void *arg) { (void)arg; }

/* Handlers do not nest: the interrupt core serves the call after the handler that it may be in.
 * 핸들러는 중첩되지 않는다. 인터럽트 코어가 핸들러 안이면 이를 마친 뒤 호출을 처리한다. */
void kw_arch_irq_sync(uint32_t line)
{
    kw_key_t key = kw_arch_irq_save();
    int here = kw_arch_core_id() == KW_CFG_IRQ_CORE;            /* a thread runs here: no handler does
                                                                 * 여기서는 스레드가 실행 중이므로 핸들러는 실행 중이 아니다. */

    (void)line;
    kw_arch_irq_restore(key);
    if (!here && kw_cores_online())                             /* boot context: no line is on there
                                                                 * 부팅 중에는 해당 코어에서 켜진 라인이 없다. */
        (void)kw_smp_call(1u << KW_CFG_IRQ_CORE, nothing, NULL);
}
#endif

void kw_arch_irq_pend(uint32_t line) { (void)line; }            /* the PLIC takes requests from the devices only
                                                                 * PLIC는 장치의 요청만 받는다. */
