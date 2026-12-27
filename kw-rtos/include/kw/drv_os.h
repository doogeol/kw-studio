/**
 * @file
 * \~english @brief kw-rtos: what a driver uses from the system: delays, sleeps, locks, waiting for its interrupt handler.
 *           Drivers call these instead of the kernel, because they also run before the scheduler starts, where nothing may block:
 *           the devices that are marked "early" are probed there.
 *
 *           Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling
 *           core schedules, "any" also an interrupt handler and code with interrupts masked.
 * \~korean  @brief kw-rtos 드라이버가 시스템에서 쓰는 지연, 수면, 잠금, 인터럽트 핸들러 대기 기능이다.
 *           드라이버는 커널을 직접 호출하지 않고 이 함수들을 쓴다. 아무것도 블록할 수 없는 스케줄러 시작 전에도 실행되며
 *           "early"로 표시한 장치를 그때 probe하기 때문이다. "thread"는 인터럽트가 켜져 있고 스핀락을 잡지 않은 스레드다.
 *           "boot"는 호출한 코어가 스케줄링을 시작하기 전이다. "any"에는 인터럽트 핸들러와 인터럽트를 마스킹한 코드도 포함된다.
 */
#ifndef KW_DRV_OS_H
#define KW_DRV_OS_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_arch.h>
#include <kw/kw.h>

/* ---- delays ---------------------------------------------------------------------------------------
 * 지연 */
/**
 * \~english @brief Spins for at least `us` microseconds.
 *           `us` times the core clock in MHz must fit 32 bits. Any context.
 * \~korean  @brief 최소 `us` 마이크로초 동안 루프를 돈다.
 *           `us`와 MHz 단위 코어 클럭의 곱이 32비트에 들어가야 한다. 모든 환경에서 호출할 수 있다.
 */
static inline void kw_drv_udelay(uint32_t us) { kw_arch_busy_wait(us); }

/**
 * \~english @brief Returns 1 if the caller may block: it is a thread, interrupts are enabled, no spinlock is held and the kernel
 *           runs on its core.
 *           Else 0. Any context.
 * \~korean  @brief 호출자가 블록할 수 있으면 1을 반환한다.
 *           스레드에서 실행 중이고 인터럽트가 켜져 있으며 스핀락을 잡지 않았고 해당 코어에서 커널이 동작해야 한다. 그 외에는
 *           0이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_drv_can_block(void);
/**
 * \~english @brief Lets at least `us` microseconds pass.
 *           Where kw_drv_can_block() is 1 the thread sleeps, in whole ticks: up to two ticks longer. Elsewhere it spins like
 *           kw_drv_udelay(), with its limit. For polling a slow device (the erase of a flash memory); under a mutex, never under
 *           a spinlock. Any context.
 * \~korean  @brief 최소 `us`마이크로초를 기다린다.
 *           kw_drv_can_block()이 1이면 스레드가 정수 틱 단위로 잠들며 최대 두 틱 더 걸릴 수 있다. 그 외에는 kw_drv_udelay()와
 *           같은 제한 아래 반복문으로 기다린다. 플래시 지우기처럼 느린 장치를 폴링할 때 쓴다. mutex는 잡아도 되지만 스핀락을 잡은
 *           채 호출하면 안 된다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_drv_sleep(uint32_t us);

/* ---- mutual exclusion -----------------------------------------------------------------------------
 * 상호 배제 */
/**
 * \~english @brief One operation of a device at a time.
 *           Lives in the data of the device.
 * \~korean  @brief 장치에서 한 번에 한 연산만 수행하도록 한다.
 *           장치 데이터 안에 둔다.
 */
typedef kw_mutex_t kw_drv_mutex_t;
/**
 * \~english @brief Creates the mutex: once, in probe().
 *           Thread or boot.
 * \~korean  @brief probe()에서 한 번 mutex를 만든다.
 *           스레드 또는 부팅 중에 호출한다.
 */
static inline void kw_drv_mutex_init(kw_drv_mutex_t *m)   { kw_mutex_init(m); }
/**
 * \~english @brief Takes the mutex and waits for it as long as needed.
 *           KW_OK: the caller owns it. KW_EISR: it does NOT, because the mutex is taken and the caller may not block (interrupts
 *           masked, spinlock held). The result must be used. Thread, or boot where nobody else holds it.
 * \~korean  @brief 필요한 만큼 기다려 mutex를 얻는다.
 *           KW_OK이면 호출자가 소유한다. 이미 다른 쪽이 mutex를 잡았고 호출자가 블록할 수 없으면(인터럽트 마스킹 또는 스핀락
 *           보유) KW_EISR이며 소유권을 얻지 못한 것이다. 반환값을 반드시 확인한다. 스레드에서 호출하거나 다른 쪽이 잡고 있지 않은
 *           부팅 중에 호출한다.
 */
__attribute__((warn_unused_result))
static inline int kw_drv_mutex_lock(kw_drv_mutex_t *m)    { return kw_mutex_lock(m, KW_FOREVER); }
/**
 * \~english @brief Releases the mutex; the caller owns it.
 *           Thread or boot.
 * \~korean  @brief 호출자가 소유한 mutex를 해제한다.
 *           스레드 또는 부팅 중에 호출한다.
 */
static inline void kw_drv_mutex_unlock(kw_drv_mutex_t *m) { (void)kw_mutex_unlock(m); }

/**
 * \~english @brief Protects data that the interrupt handler shares with threads.
 *           All zero = free: needs no initialisation.
 * \~korean  @brief 인터럽트 핸들러와 스레드가 공유하는 데이터를 보호한다.
 *           모두 0이면 잠기지 않은 상태라 별도 초기화가 필요 없다.
 */
typedef kw_spinlock_t kw_drv_spin_t;
/**
 * \~english @brief Masks interrupts on this core and takes the lock.
 *           Hold it for a few instructions, never across a wait. Returns the key for kw_drv_spin_unlock(). Any context.
 * \~korean  @brief 이 코어의 인터럽트를 마스킹하고 잠금을 얻는다.
 *           몇 개 명령어를 실행하는 동안만 유지하고 대기할 때는 절대 잡고 있지 않는다. kw_drv_spin_unlock()에 넘길 키를 반환한다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
static inline uint32_t kw_drv_spin_lock(kw_drv_spin_t *l)            { return kw_spin_lock(l); }
/**
 * \~english @brief Releases the lock and restores the interrupt mask; `k`: from kw_drv_spin_lock().
 *           Any context.
 * \~korean  @brief 잠금을 풀고 인터럽트 마스크를 복원한다.
 *           `k`는 kw_drv_spin_lock()이 반환한 값이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
static inline void kw_drv_spin_unlock(kw_drv_spin_t *l, uint32_t k)  { kw_spin_unlock(l, k); }

#if KW_CFG_DRIVER_MODEL
#ifndef KW_MODULE_BUILD
/* ---- the part of a class in the data of a device ----------------------------------------------------
 * 장치 데이터에서 클래스가 사용하는 부분 */
/**
 * \~english @brief For the core of a class whose drivers keep a structure of the class at the start of their data (dev->data):
 *           called by the init function of the class in every probe(), before it touches that structure.
 *           bytes: its size. lock: the mutex in it that threads take for a call, or NULL; it is created here, not with
 *           kw_drv_mutex_init(). Thread or boot.
 *
 *           Threads use this part WITHOUT a reference on the device: when a loadable driver is replaced, one may still own or
 *           wait for something in it, or be about to. So the part is kept from the first probe() on: it is not cleared with the
 *           rest of the data, and kw_driver_unregister() waits until nobody owns the lock or waits for it any more. Whoever takes
 *           the lock asks kw_dev_is_ready() before, because there is no lock before the first probe(), and again when it has it.
 *
 *           Returns 1: the part is new and all zero; the caller creates the other kernel objects in it. 0: it exists since an
 *           earlier probe(); the caller leaves the kernel objects and spinlocks alone and sets everything else to its start
 *           value.
 * \~korean  @brief 드라이버 데이터(dev->data) 맨 앞에 클래스 구조체를 두는 클래스 코어용이다.
 *           probe()를 실행할 때마다 클래스 초기화 함수에서 그 구조체를 다루기 전에 호출한다. bytes는 구조체 크기다. lock은 호출할
 *           때 스레드가 잡는 구조체 내부 mutex 또는 NULL이다. mutex는 kw_drv_mutex_init()이 아니라 여기서 만든다. 스레드 또는
 *           부팅 중에 호출한다. 스레드는 장치 참조를 얻지 않고 이 부분을 쓴다. 동적 로드 드라이버가 교체될 때도 스레드가 그 안의
 *           객체를 소유하거나 기다리거나 막 사용하려던 중일 수 있다. 그래서 첫 probe()부터 이 부분은 유지한다. 나머지 데이터와
 *           함께 지우지 않으며 kw_driver_unregister()는 잠금을 소유하거나 기다리는 스레드가 없어질 때까지 대기한다. 첫 probe()
 *           전에는 잠금이 없으므로 잠금을 얻기 전에 kw_dev_is_ready()를 호출하고 얻은 뒤 다시 확인한다. 1이면 새로 만든 부분이
 *           모두 0이며 호출자가 그 안의 다른 커널 객체를 만든다. 0이면 이전 probe()부터 있던 부분이므로 커널 객체와 스핀락은
 *           건드리지 않고 나머지만 초기값으로 설정한다.
 */
#if KW_CFG_DRIVER_MODULES
int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock);
#else
static inline int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock)
{
    (void)dev; (void)bytes;
    if (lock != NULL)
        kw_mutex_init(lock);
    return 1;                       /**<
         * \~english @brief the device of a built-in driver is probed once
         * \~korean  @brief 내장 드라이버의 장치는 한 번만 probe한다.
         */
}
#endif
#endif

/* ---- waiting for the interrupt handler ------------------------------------------------------------
 * 인터럽트 핸들러 대기 */
/**
 * \~english @brief State of one wait, in the data of the device: 8 bytes.
 *           Only the calls below touch it.
 * \~korean  @brief 장치 데이터에 두는 대기 하나의 상태다.
 *           8바이트이며 아래 함수만 접근한다.
 */
struct kw_drv_wait {
    kw_thread_t *waiter;                /**<
         * \~english @brief thread that will block in kw_drv_wait(), or NULL: poll
         * \~korean  @brief kw_drv_wait()에서 블록할 스레드다.
         *           NULL이면 폴링한다.
         */
    volatile uint8_t done;
};
#define KW_NOTIFY_DRV 0x80000000u       /**<
     * \~english @brief thread notification bit 31: reserved for kw_drv_wait()
     * \~korean  @brief 스레드 알림 비트 31은 kw_drv_wait() 전용이다.
     */
/**
 * \~english @brief Number of waits that ended because their last look at the hardware found it finished, although the lines of
 *           the device were on: an interrupt did not arrive (wrong line number, line masked), or it came in the same
 *           moment as the time-out.
 * \~korean  @brief 장치의 인터럽트 라인이 켜져 있었는데도 마지막 하드웨어 확인에서야 완료를 발견해 끝난 대기 횟수다.
 *           라인 번호가 틀리거나 라인이 마스킹돼 인터럽트가 오지 않았거나, 시간 초과와 동시에 도착한 경우다.
 */
extern uint32_t kw_drv_irq_missed;

/**
 * \~english @brief The protocol, with the mutex of the device held:
 *
 *               kw_drv_wait_prepare(&d->wait, dev);
 *               <start the hardware operation>
 *               r = kw_drv_wait(&d->wait, dev, xxx_isr, timeout_us);
 *               if (r != KW_OK) {
 *                   key = kw_drv_spin_lock(&d->irq_lock);
 *                   <stop the operation and clear its interrupt cause>
 *                   kw_drv_spin_unlock(&d->irq_lock, key);
 *               }
 *
 *           The interrupt handler takes the same spinlock before it reads the cause and releases it after kw_drv_wake(). Without
 *           that a late completion could end the next wait (doc/drivers.md, rules 5 and 7).
 * \~korean  @brief 장치 mutex를 잡고 다음 순서를 따른다.
 *           kw_drv_wait_prepare(&d->wait, dev)를 호출하고 하드웨어 동작을 시작한다. r = kw_drv_wait(&d->wait, dev, xxx_isr,
 *           timeout_us)를 실행한다. r != KW_OK이면 key = kw_drv_spin_lock(&d->irq_lock)으로 잠근 뒤 동작을 멈추고 인터럽트 원인을
 *           지우고 kw_drv_spin_unlock(&d->irq_lock, key)로 푼다. 인터럽트 핸들러도 원인을 읽기 전에 같은 스핀락을 잡고
 *           kw_drv_wake() 뒤에 푼다. 그렇지 않으면 늦게 도착한 완료가 다음 대기를 끝낼 수 있다(doc/drivers.md의 규칙 5와 7).
 */

/**
 * \~english @brief Arms the wait, before the operation is started.
 *           Thread or boot.
 * \~korean  @brief 동작을 시작하기 전에 대기를 준비한다.
 *           스레드 또는 부팅 중에 호출한다.
 */
void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev);
/**
 * \~english @brief Waits until kw_drv_wake(w) has been called.
 *           `service` is the interrupt handler of the driver. The thread blocks when it can: its core schedules, the caller is no
 *           handler, the interrupt lines of the device are on. Otherwise (boot, probe, resume, remove) service(dev) is called
 *           once per microsecond; so it goes on, too, when the driver is unregistered while the thread is blocked here, which it
 *           notices within 20 ms. KW_OK: what the handler wrote before kw_drv_wake() can be read without its lock; KW_ETIMEOUT,
 *           never earlier than `timeout_us` microseconds and after a last look with service(dev); KW_EISR: the caller has
 *           interrupts masked or holds a spinlock, which is a mistake. After anything but KW_OK the operation still runs: stop
 *           it. Thread or boot.
 * \~korean  @brief kw_drv_wake(w)가 호출될 때까지 기다린다.
 *           `service`는 드라이버의 인터럽트 핸들러다. 코어가 스케줄링 중이고 호출자가 핸들러가 아니며 장치 인터럽트 라인이 켜져
 *           있어 블록할 수 있으면 스레드가 블록한다. 그 외의 경우(boot, probe, resume, remove)에는 마이크로초마다 service(dev)를
 *           한 번 호출한다. 여기서 스레드가 블록된 동안 드라이버 등록이 해제돼도 20 ms 안에 감지해 같은 방식으로 계속한다.
 *           KW_OK이면 핸들러가 kw_drv_wake() 전에 쓴 값을 해당 잠금 없이 읽을 수 있다. KW_ETIMEOUT은 `timeout_us`마이크로초가
 *           지나고 service(dev)로 마지막 확인까지 마친 뒤에만 반환한다. KW_EISR은 호출자가 실수로 인터럽트를 마스킹했거나
 *           스핀락을 잡은 경우다. KW_OK 이외의 결과를 받으면 동작이 아직 진행 중이므로 중지한다. 스레드 또는 부팅 중에 호출한다.
 */
int  kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                 int (*service)(const struct kw_device *dev), uint32_t timeout_us);
/**
 * \~english @brief Ends the wait: the operation is complete, successful or not.
 *           For the interrupt handler. Any context.
 * \~korean  @brief 성공 여부와 관계없이 동작이 완료돼 대기를 끝낸다.
 *           인터럽트 핸들러용이며 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_drv_wake(struct kw_drv_wait *w);
#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */

#endif /* KW_DRV_OS_H / KW_DRV_OS_H 헤더 가드 끝. */
