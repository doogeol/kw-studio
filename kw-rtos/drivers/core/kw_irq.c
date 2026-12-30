/* kw-rtos driver core: interrupt lines of the devices and their dispatch.
 * kw-rtos 드라이버 코어에서 장치의 인터럽트 라인과 핸들러 호출을 처리한다. */
#include "devicetree_generated.h"
#include <kw/drv_arch.h>
#include "kw_core.h"
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT
#include <kw/kw_trig.h>
#endif

#if KW_CFG_DRIVER_MODEL

/* The handler stack holds the handlers of the kernel and of one priority level of device lines (184 B). A line of another
 * level preempts, so each further level needs its own 184 B and an exception frame of 32 B, 104 B with the FPU. With the
 * time of the kernel from a device ("kw,system-timer") a handler of that device nests, too. Not on RISC-V, where handlers do
 * not nest, and not on the host.
 * The line of the soft stage of the triggers (kw/kw_trig.h) is a level like others: KW_DT_IRQ_DEV_LEVELS counts it.
 * Measured by tests/emu/kernel/run_stack.py, whose limits are these numbers: 424 B on a Cortex-M3 and 460 B on a Cortex-M0
 * for the kernel on two cores with one level, 128 and 176 B for a line that calls the kernel four times.
 * With the time from a device tests/emu/kernel/run_systimer.py finds 328 B in the handler of the timer on two cores of a
 * Cortex-M0; with a line of 184 B and its frame on top 548 B, and 64 B to spare. An estimate still: the FPU.
 * 핸들러 스택은 커널 핸들러와 장치 인터럽트 한 우선순위 레벨의 핸들러(184 B)를 수용한다. 다른 레벨의 라인은 선점하므로
 * 레벨마다 184 B와 32 B의 예외 프레임이 추가로 필요하다. FPU가 있으면 프레임은 104 B다. 커널 시간을 장치에서
 * 받으면("kw,system-timer") 그 장치 핸들러도 중첩된다. 핸들러가 중첩되지 않는 RISC-V와 호스트에는 적용하지 않는다. 트리거의
 * 소프트 단계 라인(kw/kw_trig.h)도 다른 레벨처럼 KW_DT_IRQ_DEV_LEVELS에 포함한다. tests/emu/kernel/run_stack.py로 측정했고 이
 * 수치를 한도로 쓴다. 두 코어와 한 레벨에서 커널은 Cortex-M3에서 424 B, Cortex-M0에서 460 B다. 커널을 네 번 호출하는 라인은
 * 각각 128 B와 176 B다. 장치에서 시간을 받을 때 tests/emu/kernel/run_systimer.py가 Cortex-M0 두 코어의 타이머 핸들러에서
 * 측정한 값은 328 B다. 여기에 184 B 라인과 프레임을 더하면 548 B이며 64 B 여유를 둔다. FPU는 아직 추정치다. */
#if defined(__arm__) && !KW_CFG_SIM_BUS
#ifdef KW_DT_SYSTEM_TIMER
#define IRQ_STACK_BASE 640u
#else
#define IRQ_STACK_BASE 512u
#endif
#define IRQ_STACK_LEVEL (KW_CFG_FPU ? 288u : 216u)
#if KW_CFG_HANDLER_STACK_SIZE < IRQ_STACK_BASE + IRQ_STACK_LEVEL * (KW_DT_IRQ_DEV_LEVELS > 1 ? KW_DT_IRQ_DEV_LEVELS - 1 : 0)
#error "handler stack: 512 B (640 with kw,system-timer) hold one priority level of device lines; every further level needs 216 B (288 with the FPU): give the lines one priority or raise KW_CFG_HANDLER_STACK_SIZE"
#endif
#endif

uint32_t kw_irq_spurious;
uint16_t kw_irq_spurious_line;

#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
/* Per line: consecutive interrupts whose handler found nothing to do. The dispatch of the line
 * counts on the core assigned to that line. The count is set back only while the
 * line is off.
 * 라인별로 핸들러가 처리할 일이 없었던 연속 인터럽트 횟수를 센다. 해당 라인을 맡은 코어에서 라인을 분배할 때 세고
 * 라인이 꺼져 있을 때만 초기화한다. */
static uint8_t idle_count[KW_DT_NUM_IRQS];
#endif

#if KW_DT_NUM_DEVICES > 0
static void irq_flag(const struct kw_device *dev, uint32_t on)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);

    if (on)
        dev->state->flags |= KW_DEV_F_IRQ;
    else
        dev->state->flags &= (uint8_t)~KW_DEV_F_IRQ;
    kw_spin_unlock(&kw_core_lock, key);
}

enum line_action { LINES_DISABLE, LINES_ENABLE, LINES_SYNC, LINES_FIRST };

/* Scan once per action. LINES_FIRST returns the first line plus one, or zero for none. LINES_ENABLE
 * returns one for success, zero for no lines, or the first error. Keep masking and draining separate.
 * 한 작업마다 한 번씩 순회한다. LINES_FIRST는 첫 라인에 1을 더해 반환하고 없으면 0이다.
 * LINES_ENABLE은 성공 시 1, 라인이 없으면 0, 실패 시 첫 오류를 반환한다. 차단과 완료 대기는 분리한다. */
static __attribute__((noinline)) int irq_lines(const struct kw_device *dev, enum line_action what)
{
    int n = 0;
#if KW_DT_NUM_IRQS > 0
    uint32_t line;

    for (line = 0; line < KW_DT_NUM_IRQS; line++) {
        if (kw_irq_devs[line] != dev)
            continue;
        if (what == LINES_ENABLE) {
            int e;

            /* What was polled in probe() or resume() may still be pending at the controller: one empty
             * run for each time the line goes on, which must not add up over many suspends.
             * probe()나 resume()에서 폴링으로 처리해도 컨트롤러에는 아직 대기 중일 수 있다. 라인을 켤 때마다 한 번씩 빈 실행이
             * 생길 수 있으므로 여러 번 일시 중지해도 이 횟수가 쌓이지 않게 한다. */
            idle_count[line] = 0;
            e = kw_arch_irq_enable(line, kw_irq_prio[line]);

            if (e < 0)
                return e;
            n = 1;
        } else if (what == LINES_DISABLE) {
            kw_arch_irq_disable(line);
        } else if (what == LINES_SYNC) {
            kw_arch_irq_sync(line);
        } else {
            return (int)line + 1;
        }
    }
#else
    (void)dev; (void)what;
#endif
    return n;
}

#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND > 0
int kw_core_has_lines(const struct kw_device *dev) { return irq_lines(dev, LINES_FIRST) != 0; }
#endif

void kw_core_lines_off(const struct kw_device *dev)
{
    if (!(dev->state->flags & KW_DEV_F_IRQ))
        return;
    (void)irq_lines(dev, LINES_DISABLE);
    (void)irq_lines(dev, LINES_SYNC);
    irq_flag(dev, 0u);
}

void kw_core_line_pend(const struct kw_device *dev)
{
    int first = irq_lines(dev, LINES_FIRST);

    if (first != 0)
        kw_arch_irq_pend((uint32_t)first - 1u);
}

int kw_core_lines_on(const struct kw_device *dev)
{
    int n;

    irq_flag(dev, KW_DEV_F_IRQ);    /* first: while the flag is clear a wait polls the handler itself
                                     * 먼저 처리한다. 플래그가 꺼져 있는 동안 대기 함수가 직접 핸들러를 폴링한다. */
    n = irq_lines(dev, LINES_ENABLE);
    if (n > 0)
        return KW_OK;
    kw_core_lines_off(dev);         /* the device has no line, or one was refused / 장치에 라인이 없거나 라인 하나가 거부됐다. */
    return n;
}
#endif

void kw_irq_dispatch(uint32_t line)
{
#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
    if (line < KW_DT_NUM_IRQS) {
        const struct kw_device *dev = kw_irq_devs[line];

        if (dev != NULL) {          /* a line is on only between a successful probe and the unbind: drv and isr are set */
            if (dev->drv->isr(dev) != 0) {
                idle_count[line] = 0;
                return;
            }
            if (++idle_count[line] < KW_IRQ_IDLE_LIMIT)
                return;             /* once in a while is normal: the cause was served before
                                     * 가끔은 정상이기도 하다. 원인이 이미 처리됐기 때문이다. */
            idle_count[line] = 0;
        }
    }
#endif
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT
    if (line == KW_DT_TRIG_SOFT_IRQ) {
        kw_trig_soft_run();
        return;
    }
#endif
#if KW_DT_NUM_HW_IRQS > 0
    if (kw_soc_irq(line) != 0)      /* hardware without a driver ("driver": null) that has a line
                                     * 드라이버는 없지만("driver": null) 라인이 있는 하드웨어다. */
        return;
#endif
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1
    uint32_t key = kw_spin_lock(&kw_core_lock);
#endif
    kw_irq_spurious++;
    kw_irq_spurious_line = (uint16_t)line;
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1
    kw_spin_unlock(&kw_core_lock, key);
#endif
    kw_arch_irq_disable(line);      /* a line nobody serves must not fire for ever
                                     * 아무도 처리하지 않는 라인이 계속 인터럽트를 일으켜서는 안 된다. */
}

#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */
