/* A one-thread stand-in for the kernel, for deterministic driver tests: an executable that links kw_stub_kernel.c instead
 * of the components kernel and arch_kernel, and brings its own main().
 *
 * It defines, with the prototypes and types of kw/kw.h, exactly the kernel calls that drivers and the driver core may use:
 * kw_irq_lock, kw_irq_unlock, kw_spin_lock, kw_spin_unlock, kw_is_in_isr, kw_cores_online, kw_core_id, kw_thread_self,
 * kw_tick_get, kw_thread_sleep, kw_mutex_init, kw_mutex_lock, kw_mutex_unlock, kw_mutex_idle, kw_thread_notify,
 * kw_thread_notify_wait, kw_timer_init, kw_timer_start, kw_timer_stop (one-shot, 8 at a time; the callback runs where an
 * interrupt would be taken).
 * A driver that needs another one does not link. With KW_CFG_MODULES also the one call of the module loader that the driver
 * core makes, kw_mod_base(). kw_fatal_hook() is weak, as in the kernel: here it counts as a violation and returns.
 *
 * There is ONE host thread and the virtual time of the simulated bus. A thread that "blocks" lets virtual time pass, tick
 * by tick, until it is woken or its time is up. Interrupts of the bus are taken at every unmask, register access and step
 * of time at which the simulated core has them unmasked. Misuse is counted as a violation of the bus: blocking in an
 * interrupt handler, with interrupts masked or with a spinlock held (the call returns KW_EISR, except for a mutex that is
 * free: the kernel grants it), releasing what is not held, taking a spinlock twice, waiting for ever for nothing.
 * kw_thread_sleep() ends after its ticks and never earlier: there is no other thread that could wake the caller.
 * 드라이버 테스트를 매번 동일하게 실행하기 위한 단일 스레드 커널 대역이다. 실행 파일은 kernel과 arch_kernel 구성 요소 대신
 * kw_stub_kernel.c를 링크하고 자체 main()을 둔다. kw/kw.h의 원형과 타입을 써서 드라이버와 드라이버 코어에 허용된 호출만
 * 정의한다. kw_irq_lock, kw_irq_unlock, kw_spin_lock, kw_spin_unlock, kw_is_in_isr, kw_cores_online, kw_core_id,
 * kw_thread_self, kw_tick_get, kw_thread_sleep, kw_mutex_init, kw_mutex_lock, kw_mutex_unlock, kw_mutex_idle,
 * kw_thread_notify, kw_thread_notify_wait, kw_timer_init, kw_timer_start, kw_timer_stop이 해당한다. 타이머는 일회용으로 동시에
 * 8개까지 쓰며 인터럽트를 받을 시점에 콜백을 실행한다. 다른 호출이 필요한 드라이버는 링크되지 않는다. KW_CFG_MODULES가 있으면
 * 드라이버 코어가 호출하는 유일한 모듈 로더 함수 kw_mod_base()도 제공한다. kw_fatal_hook()은 커널과 같은 weak 함수다. 여기서는
 * 위반을 기록하고 반환한다. 호스트 스레드는 하나이며 가상 버스의 시간을 쓴다. "차단"된 스레드는 깨어나거나 제한 시간이 끝날
 * 때까지 가상 시간을 한 틱씩 진행한다. 마스킹을 해제할 때마다, 그리고 가상 코어에서 마스킹이 풀린 채로 레지스터에 접근하거나
 * 시간이 진행할 때마다 버스 인터럽트를 처리한다. 인터럽트 핸들러 안에서나 인터럽트를 막았거나 spinlock을 잡은 상태에서
 * 대기하면 버스 위반으로 센다. 호출은 KW_EISR을 반환하되 비어 있는 mutex는 커널이 획득을 허용한다. 갖고 있지 않은 잠금 해제,
 * spinlock 중복 획득, 일어나지 않을 일을 무기한 기다리는 것도 위반이다. 호출자를 깨울 다른 스레드가 없어 kw_thread_sleep()은
 * 지정한 틱을 다 채운 뒤에만 끝난다. */
#ifndef KW_STUB_KERNEL_H
#define KW_STUB_KERNEL_H

#include <stdint.h>
#include <kw/kw.h>

/* The module loader as the driver core sees it: kw_mod_base() returns `lo` for an address in [lo, hi) of module n (0 or 1),
 * and NULL for every other one, so for all code of a test that names no module. hi == NULL: the module is gone. `lo` is a
 * multiple of 4. kw_stub_reset() does not change it.
 * 드라이버 코어가 보는 모듈 로더다. kw_mod_base()는 모듈 n(0 또는 1)의 [lo, hi) 안에 있는 주소면 lo, 그 외에는 NULL을
 * 반환한다. 모듈을 지정하지 않은 테스트의 모든 코드에는 NULL이다. hi == NULL이면 모듈이 사라진 상태다. lo는 4의 배수다.
 * kw_stub_reset()은 이 설정을 바꾸지 않는다. */
void kw_stub_module(uint32_t n, const void *lo, const void *hi);

/* Boot context: the scheduler does not run, no interrupt is taken, nothing is notified. Connects the stand-in to the bus:
 * call it after kw_sim_bus_reset().
 * 부트 문맥에서는 스케줄러가 동작하지 않고 인터럽트도 받지 않으며 알림도 보내지 않는다. 대역을 버스에 연결하므로
 * kw_sim_bus_reset() 뒤에 호출한다. */
void kw_stub_reset(void);
/* From now on the caller is a thread, core 0 is online and interrupts are taken, those that are pending at once.
 * 이제 호출자는 스레드다. 코어 0이 온라인이 되고 인터럽트를 받는다. 대기 중인 인터럽트는 즉시 처리한다. */
void kw_stub_start(void);
/* From now on kw_thread_self() is t (NULL: the one thread) and kw_is_in_isr() is isr: for a hook of the bus that plays another
 * thread, or a handler, in the middle of a call. The hook takes it back with (NULL, 0) before it returns.
 * 이제 kw_thread_self()는 t(NULL이면 유일한 스레드), kw_is_in_isr()은 isr을 반환한다. 호출 도중 다른 스레드나 핸들러 역할을
 * 하는 버스 훅용이다. 훅은 반환 전에 (NULL, 0)으로 되돌린다. */
void kw_stub_pretend(kw_thread_t *t, uint32_t isr);
/* Interrupt handlers run since kw_stub_reset().
 * kw_stub_reset() 이후 실행된 인터럽트 핸들러 수 */
uint32_t kw_stub_isr_count(void);

#endif /* KW_STUB_KERNEL_H / KW_STUB_KERNEL_H 헤더 가드 */
