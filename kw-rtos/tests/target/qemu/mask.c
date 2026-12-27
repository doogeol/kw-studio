/* What the kernel masks, with PRIMASK and with BASEPRI (KW_CFG_KERNEL_IRQ_PRIO), seen from a real interrupt line that is
 * pending all the time: nothing comes through while the kernel mask is set, everything at once behind it; boot code
 * counts as masked; a stricter mask of somebody else stays. With BASEPRI a line that is more urgent than the kernel is
 * refused, and if it is switched on behind the back of the kernel it interrupts the kernel, too.
 * 항상 요청이 대기 중인 실제 인터럽트 라인에서 커널의 PRIMASK와 BASEPRI(KW_CFG_KERNEL_IRQ_PRIO) 마스킹 동작을 확인한다. 커널
 * 마스크를 설정하면 아무것도 통과하지 못하고 풀면 즉시 모두 통과한다. 부트 코드도 마스킹된 것으로 보며 다른 쪽이 설정한 더
 * 엄격한 마스크는 유지한다. BASEPRI를 쓸 때 커널보다 우선순위가 높은 라인은 거부한다. 커널을 거치지 않고 그 라인을 켜면 커널도
 * 선점한다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>

#define ICSR      (*(volatile uint32_t *)0xE000ED04u)
#define PENDSVSET (1u << 28)
#define TIMER0_ACK (*(volatile uint32_t *)(KW_DT_TIMER0_REG_BASE + 0xCu) = 1u)
#define TIMER1    ((volatile uint32_t *)KW_DT_TIMER1_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR
     * 레지스터는 CTRL, VALUE, RELOAD, INTCLEAR다 */
#define ROUNDS    2000u
#define PRIO      ((KW_CFG_KERNEL_IRQ_PRIO + 0u) >> (8 - KW_DT_IRQ_PRIO_BITS))   /* most urgent level that the kernel masks
     * 커널이 마스킹하는 가장 높은 우선순위 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t runs, urgent, rounds, failed_at, switched, in_lock;

static volatile uint32_t locked, order;
static kw_sem_t sem;
static kw_thread_t tmain, thigh;
static uint32_t smain[200], shigh[96];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static uint32_t primask(void) { uint32_t v; __asm volatile("mrs %0, primask" : "=r"(v)); return v; }
static uint32_t basepri(void) { uint32_t v; __asm volatile("mrs %0, basepri" : "=r"(v)); return v; }

void kw_irq_dispatch(uint32_t line)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    if (line == KW_DT_TIMER1_IRQ) {             /* the urgent one: must not call the kernel, may come at any time
                                                 * 우선순위가 높은 쪽은 언제든 들어올 수 있고 커널을 호출하면 안 된다 */
        TIMER1[3] = 1u;
        in_lock += locked;
        urgent++;
        return;
    }
#endif
    if (line != TEST_LINE)
        finish(0xDEADu);                        /* the time limit of bench.c / bench.c의 제한 시간 */
    if (locked)
        in_lock = 0x80000000u;
    MUST(kw_is_in_isr());
    TIMER0_ACK;
    runs++;
    (void)kw_sem_give(&sem);
}

static void high(void *arg)                     /* woken by every interrupt: a switch out of the handler
                                                 * 인터럽트마다 깨어나므로 핸들러에서 스레드로 전환한다 */
{
    (void)arg;
    for (;;) {
        MUST(kw_sem_take(&sem, KW_FOREVER) == KW_OK);
        MUST(!locked && !kw_is_in_isr() && basepri() == 0u && primask() == 0u);
        order = 0x600D;
        switched++;
    }
}

static void check_nesting(void)
{
    kw_key_t a = kw_irq_lock(), b = kw_irq_lock();

    MUST(KW_ARCH_KEY_UNMASKED(a) && !KW_ARCH_KEY_UNMASKED(b));
    kw_irq_unlock(b);
#if KW_CFG_KERNEL_IRQ_PRIO
    MUST(basepri() == KW_CFG_KERNEL_IRQ_PRIO && primask() == 0u);
#else
    MUST(primask() == 1u && basepri() == 0u);
#endif
    kw_irq_unlock(a);
    MUST(primask() == 0u && basepri() == 0u);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    __asm volatile("msr basepri, %0" : : "r"(0x20u));   /* stricter than the kernel: it must not make it weaker
                                                         * 커널보다 엄격한 마스크를 커널이 약화하면 안 된다 */
    a = kw_irq_lock();
    MUST(a == 0x20u && basepri() == 0x20u);
    kw_irq_unlock(a);
    MUST(basepri() == 0x20u);
    __asm volatile("msr basepri, %0" : : "r"(0u));
    MUST(kw_arch_irq_enable(KW_DT_TIMER1_IRQ, PRIO - 1u) == KW_EINVAL);
#endif
}

static void main_thread(void *arg)
{
    uint32_t i, n, before;
    kw_key_t key;

    (void)arg;
    check_nesting();
    MUST(kw_arch_irq_enable(TEST_LINE, PRIO) == KW_OK);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    /* No call of kw-rtos lets such a line in: the controller itself. Every 911 cycles.
     * kw-rtos 호출로는 이런 라인을 허용할 수 없어 컨트롤러에서 직접 설정한다. 911사이클마다 발생한다. */
    TIMER1[0] = 0;
    TIMER1[1] = TIMER1[2] = 911u;
    TIMER1[3] = 1u;
    TIMER1[0] = 9u;
    ((volatile uint8_t *)0xE000E400u)[KW_DT_TIMER1_IRQ] = 0x20u;
    *(volatile uint32_t *)0xE000E100u = 1u << KW_DT_TIMER1_IRQ;
#endif
    for (i = 0; i < ROUNDS; i++) {
        key = kw_irq_lock();
        locked = 1;
        before = runs;
        for (n = i % 97u; n; n--)
            __asm volatile("nop");
        MUST(runs == before && ((KW_CFG_KERNEL_IRQ_PRIO != 0) || primask() == 1u));
        order = 1;
        if (i % 5u == 0) {                      /* a switch asked for under the mask is taken by the unlock, not later
                                                 * 마스킹 중 요청한 전환은 잠금을 풀 때 바로 처리한다 */
            (void)kw_sem_give(&sem);
            MUST(order == 1u && (ICSR & PENDSVSET));
        }
        locked = 0;
        kw_irq_unlock(key);
        if (i % 5u == 0)
            MUST(order == 0x600Du);
        rounds++;
    }
    MUST(runs > 20u && switched > ROUNDS / 5u);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    MUST(urgent > 20u && in_lock > 0u && in_lock < 0x80000000u);
#else
    MUST(in_lock == 0u);
#endif
    finish(0);
}

int main(void)
{
    kw_key_t key;

    /* Boot code counts as masked: the key says so, and a call that would block refuses. PRIMASK really is set.
     * 부트 코드는 마스킹된 것으로 본다. 키도 그렇게 표시하고 블로킹이 필요한 호출은 거부한다. 실제로 PRIMASK가 설정돼 있다. */
    key = kw_irq_lock();
    MUST(!KW_ARCH_KEY_UNMASKED(key) && primask() == 1u);
    kw_irq_unlock(key);
    MUST(primask() == 1u);
    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    MUST(kw_sem_take(&sem, 5) == KW_EISR);
    MUST(primask() == 1u);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 7, KW_AFFINITY_ANY);
    (void)kw_thread_create(&thigh, "high", high, NULL, shigh, sizeof(shigh), 3, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
