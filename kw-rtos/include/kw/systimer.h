/**
 * @file
 * \~english @brief The time base of the kernel on a timer device: the one of /chosen/kw,system-timer (drivers/timer/timer_sys.c).
 *           It serves a chip whose cores share no other clock for the tickless mode, or whose CPU has no timer for the tick.
 *
 *           The chip says so in its kw_soc.h, which assembly sources include, too:
 *
 *               #ifndef __ASSEMBLER__
 *               #include <kw/systimer.h>
 *               #define kw_soc_clock_start()      kw_systimer_start()
 *               #define kw_soc_clock_ticks()      kw_systimer_ticks()
 *               #define kw_soc_alarm_set(tick)    kw_systimer_alarm_set(tick)
 *               #endif
 *               #define KW_SOC_HAS_SHARED_COUNTER 1
 *
 *           The board names the device, which needs kw,always-on; the interrupt line of the device gets the least urgent level,
 *           so that the time events of the kernel never interrupt its thread switch. main() calls kw_dev_init(0) before
 *           kw_kernel_start(). With KW_CFG_TICKLESS = 1 the device is clock and alarm; with KW_CFG_TICK_FROM_SYSTIMER = 1 it
 *           makes the tick; with neither nothing here is used.
 * \~korean  @brief /chosen/kw,system-timer에 지정한 타이머 장치로 커널의 시간 기준을 제공한다(drivers/timer/timer_sys.c).
 *           tickless 모드에서 코어들이 공유할 다른 클록이 없거나 CPU에 tick용 타이머가 없는 칩에 쓴다. 어셈블리 소스도 포함하는
 *           kw_soc.h에서 __ASSEMBLER__가 정의되지 않았을 때 <kw/systimer.h>를 포함하고 kw_soc_clock_start(),
 *           kw_soc_clock_ticks(), kw_soc_alarm_set(tick)을 각각 kw_systimer_start(), kw_systimer_ticks(),
 *           kw_systimer_alarm_set(tick)으로 정의한다. `KW_SOC_HAS_SHARED_COUNTER`는 조건 밖에서 1로 정의한다. 보드가 지정한
 *           장치에는 kw,always-on이 필요하다. 커널 시간 이벤트가 스레드 전환을 방해하지 않도록 장치의 인터럽트 라인에 가장 낮은
 *           우선순위를 준다. main()에서 kw_kernel_start() 전에 kw_dev_init(0)을 호출한다. KW_CFG_TICKLESS = 1이면 클록과 알람으로
 *           쓰고 KW_CFG_TICK_FROM_SYSTIMER = 1이면 tick을 만든다. 둘 다 아니면 여기 있는 기능을 쓰지 않는다.
 */
#ifndef KW_SYSTIMER_H
#define KW_SYSTIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Starts the time base.
 *           kw_kernel_start() calls it, through kw_soc_clock_start(), once, on core 0, before any core schedules or reads the
 *           clock. With KW_CFG_TICK_FROM_SYSTIMER it makes the device call kw_tick_isr() KW_CFG_TICK_HZ times per second. No
 *           result: the boot ends in kw_fatal_hook(5, NULL) when the device is not ready (main() has not called kw_dev_init(0)),
 *           when its rate is no multiple of KW_CFG_TICK_HZ or when it has not the periodic mode that the tick needs. Boot,
 *           interrupts masked.
 * \~korean  @brief 시간 기준을 시작한다.
 *           어느 코어도 스케줄링하거나 클록을 읽기 전에 코어 0의 kw_kernel_start()가 kw_soc_clock_start()를 통해 한 번 호출한다.
 *           KW_CFG_TICK_FROM_SYSTIMER를 쓰면 장치가 1초에 KW_CFG_TICK_HZ번 kw_tick_isr()을 호출하게 한다. 반환값은 없다. 장치가
 *           준비되지 않았거나(main()이 kw_dev_init(0)을 호출하지 않음), 주파수가 KW_CFG_TICK_HZ의 배수가 아니거나 tick에 필요한
 *           주기 모드가 없으면 kw_fatal_hook(5, NULL)에서 부팅이 끝난다. 부팅 중 인터럽트를 막고 호출한다.
 */
void     kw_systimer_start(void);

/**
 * \~english @brief Returns the ticks (1 / KW_CFG_TICK_HZ s) since kw_systimer_start(), 0 before it.
 *           The same on all cores; it never steps back. Not with KW_CFG_TICK_FROM_SYSTIMER. Any context, takes no lock.
 * \~korean  @brief kw_systimer_start() 이후의 tick 수(1 tick = 1 / KW_CFG_TICK_HZ s)를 반환한다.
 *           시작 전에는 0이다. 모든 코어에서 같고 감소하지 않는다. KW_CFG_TICK_FROM_SYSTIMER와 함께 쓰지 않는다. 모든 문맥에서 락
 *           없이 쓴다.
 */
uint64_t kw_systimer_ticks(void);

/**
 * \~english @brief Lets kw_alarm_isr() run at `tick`, on core KW_CFG_IRQ_CORE.
 *           All ones: no alarm. A tick that has passed: at once. An alarm set before kw_systimer_start() is kept and set by it.
 *           Not with KW_CFG_TICK_FROM_SYSTIMER. For the kernel, which holds its lock; any core.
 * \~korean  @brief `tick`에 KW_CFG_IRQ_CORE 코어에서 kw_alarm_isr()을 실행한다.
 *           모든 비트가 1이면 알람이 없고 이미 지난 tick이면 즉시 실행한다. kw_systimer_start() 전에 지정한 알람은 보관했다가 이
 *           함수가 시작할 때 설정한다. KW_CFG_TICK_FROM_SYSTIMER와 함께 쓰지 않는다. 커널이 락을 잡고 어느 코어에서나 호출한다.
 */
void     kw_systimer_alarm_set(uint64_t tick);

#ifdef __cplusplus
}
#endif
#endif /* KW_SYSTIMER_H / KW_SYSTIMER_H 끝 */
