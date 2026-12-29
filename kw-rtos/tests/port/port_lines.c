/* Level 2: the interrupt lines, with the two test devices of port_fixture.dtsi (irqdev/port_irq.h), whose lines the
 * interrupt controller itself is asked for.
 * 레벨 2에서 port_fixture.dtsi의 테스트 장치 두 개(irqdev/port_irq.h)로 인터럽트 라인을 검사한다. 인터럽트 컨트롤러에 해당
 * 라인을 직접 요청한다. */
#include "port_items.h"

#if !KW_CFG_DRIVER_MODEL
#define NO_LINES PORT_SKIP_OPTION       /* without the driver core there is no way from a line to a handler
                                         * 드라이버 코어가 없으면 라인에서 핸들러로 갈 수 없다. */
#elif !PORT_HAVE_LINES
#define NO_LINES PORT_SKIP_FIXTURE
#elif defined(__riscv)
#define NO_LINES PORT_SKIP_HARDWARE     /* a PLIC cannot be asked for a line / PLIC에는 라인을 요청할 수 없다. */
#endif

#ifdef NO_LINES
void item_irq_mask(void) { PORT_SKIP(NO_LINES); }
void item_irq_nest(void) { PORT_SKIP(NO_LINES); }
void item_irq_enable(void) { PORT_SKIP(NO_LINES); }
#else
#include "irqdev/port_irq.h"

#define DATA(dev) ((struct port_irq_data *)(dev).data)

struct line {
    const struct kw_device *dev;
    uint32_t number, prio;
};
static struct line a, b;

/* The line of a device from the table that the dispatch uses.
 * 디스패치에서 쓰는 테이블로 찾은 장치의 라인이다. */
static int find(struct line *l, const struct kw_device *dev)
{
    uint32_t i;

    l->dev = dev;
    for (i = 0; i < KW_DT_NUM_IRQS; i++)
        if (kw_irq_devs[i] == dev) {
            l->number = i;
            l->prio = kw_irq_prio[i];
            return kw_dev_is_ready(dev);
        }
    return 0;
}

/* Both lines on, and this thread on the core that takes them: what it does to its own mask then holds for them.
 * 두 라인을 모두 켜고 이를 처리하는 코어에서 이 스레드를 실행한다. 그러면 스레드의 마스크 변경이 두 라인에 적용된다. */
static int prepare(void)
{
    DATA(kw_dev_port_irq_a)->inside = NULL;
    DATA(kw_dev_port_irq_b)->inside = NULL;
    if (!find(&a, &kw_dev_port_irq_a) || !find(&b, &kw_dev_port_irq_b))
        return 0;
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1
    return kw_board_irq_core(a.number) == kw_board_irq_core(b.number) &&
           kw_thread_migrate(NULL, kw_board_irq_core(a.number)) == KW_OK;
#else
    return kw_thread_migrate(NULL, KW_CFG_IRQ_CORE) == KW_OK;
#endif
}

static uint32_t runs(const struct line *l) { return ((struct port_irq_data *)l->dev->data)->runs; }

/* 1 when the handler of the line has run `want` times, which it gets a moment for.
 * 핸들러에 잠시 실행할 시간을 준 뒤 해당 라인의 핸들러가 want번 실행됐으면 1이다. */
static int comes(const struct line *l, uint32_t want)
{
    uint32_t i;

    for (i = 0; i < 100u && runs(l) != want; i++)
        kw_arch_busy_wait(10);
    return runs(l) == want;
}

void item_irq_mask(void)
{
    uint32_t before;
    kw_key_t key;

    PORT_NEED(prepare());
    before = runs(&a);
    key = kw_arch_irq_save();
    PORT_CHECK(KW_ARCH_KEY_UNMASKED(key));
    kw_arch_irq_pend(a.number);
    kw_arch_busy_wait(100);
    PORT_CHECK(runs(&a) == before);
    kw_arch_irq_restore(key);
    PORT_CHECK(comes(&a, before + 1u));
    kw_arch_busy_wait(100);
    PORT_CHECK(runs(&a) == before + 1u);                        /* one request, one run / 요청 한 번에 실행 한 번 */
}

static volatile uint32_t order, order_a, order_b;
static void note_a(void) { order_a = ++order; }
static void note_b(void) { order_b = ++order; }

#if !KW_CFG_SIM_BUS
static volatile uint32_t nested;

static void ask_for_a(void)
{
    uint32_t before = runs(&a);

    kw_arch_irq_pend(a.number);
    nested = (uint32_t)comes(&a, before + 1u);
}
#endif

void item_irq_nest(void)
{
    uint32_t runs_a, runs_b;
    kw_key_t key;

    PORT_NEED(prepare());
    PORT_NEED(a.prio < b.prio);                                 /* the fixture says it the other way round
                                                                 * 테스트 설정에는 반대로 적혀 있다. */
    runs_a = runs(&a);
    runs_b = runs(&b);
#if !KW_CFG_SIM_BUS                                             /* handlers of the simulated cores do not nest
                                                                 * 가상 코어의 핸들러는 중첩되지 않는다. */
    nested = 0;
    DATA(kw_dev_port_irq_b)->inside = ask_for_a;
    kw_arch_irq_pend(b.number);
    PORT_CHECK(comes(&b, runs_b + 1u) && comes(&a, runs_a + 1u));
    PORT_CHECK(nested == 1u);
    runs_a++;
    runs_b++;
#endif
    /* Both wait at the same time, the less urgent one for longer. The host takes them by number, as the fixture gives them.
     * 두 라인이 동시에 대기 중이며 우선순위가 낮은 라인이 더 오래 기다렸다. 호스트는 테스트 설정의 번호 순서대로 처리한다. */
    order = order_a = order_b = 0;
    DATA(kw_dev_port_irq_a)->inside = note_a;
    DATA(kw_dev_port_irq_b)->inside = note_b;
    key = kw_arch_irq_save();
    kw_arch_irq_pend(b.number);
    kw_arch_irq_pend(a.number);
    kw_arch_irq_restore(key);
    PORT_CHECK(comes(&a, runs_a + 1u) && comes(&b, runs_b + 1u));
    PORT_CHECK(order_a == 1u && order_b == 2u);
    (void)prepare();
}

void item_irq_enable(void)
{
    uint32_t before;

    PORT_NEED(prepare());
    PORT_CHECK(kw_arch_irq_enable(0xFFFFu, a.prio) == KW_EINVAL);
    before = runs(&a);
    kw_arch_irq_disable(a.number);
    kw_arch_irq_sync(a.number);
    kw_arch_irq_pend(a.number);
    kw_arch_busy_wait(100);
    PORT_CHECK(runs(&a) == before);
    PORT_CHECK(kw_arch_irq_enable(a.number, a.prio) == KW_OK);
    PORT_CHECK(comes(&a, before + 1u));                         /* the request has waited / 요청이 대기했다. */
    kw_arch_irq_pend(a.number);
    PORT_CHECK(comes(&a, before + 2u));
}
#endif /* NO_LINES / NO_LINES 설정 */
