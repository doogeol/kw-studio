/**
 * @file
 * \~english @brief kw-rtos supervision: threads report within a time limit, and a hardware watchdog is fed only while all of them
 *           do (KW_CFG_SUPERVISE).
 *           Do not use kw_wdt_service_start() beside it.
 * \~korean  @brief kw-rtos의 감시 기능이다.
 *           모든 스레드가 제한 시간 안에 보고하는 동안에만 하드웨어 watchdog을 갱신한다(KW_CFG_SUPERVISE).
 *           kw_wdt_service_start()와 함께 쓰면 안 된다.
 */
#ifndef KW_SUPERVISE_H
#define KW_SUPERVISE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_device;

#if KW_CFG_SUPERVISE
/**
 * \~english @brief Starts supervision: a kernel timer every period_ms milliseconds, 1..60000.
 *           wdt: the watchdog to start, and to feed while no client is late; NULL: supervision without one. KW_OK; KW_EINVAL: the
 *           period, an invalid watchdog, or a known time-out below 3 periods; KW_EBUSY: started already; KW_EPERM: wdt is not NULL and
 *           this start is a trial whose watchdog runs (kw_wdt_trial_hold()), confirm first; else the result of kw_wdt_start(). At
 *           recovery level KW_RECOVERY_LAST the watchdog is not started; one that runs already is stopped, or fed if it cannot be
 *           stopped. The result is KW_OK all the same. A firmware whose loader may have armed the watchdog calls it in main(),
 *           between kw_dev_init(0) and kw_kernel_start(): kw_dev_init(1) can last longer than the time-out. Thread or boot; the
 *           timer runs once the kernel does.
 * \~korean  @brief period_ms밀리초(1..60000)마다 커널 타이머로 감시를 시작한다.
 *           wdt는 시작할 watchdog이며 늦은 클라이언트가 없을 때만 갱신한다. NULL이면 watchdog 없이 감시한다. 성공하면 KW_OK,
 *           주기나 워치독이 잘못됐거나 알려진 wdt 타임아웃이 3주기 미만이면 KW_EINVAL, 이미 시작했으면 KW_EBUSY다. wdt가 NULL이 아니고
 *           시험 시작용 watchdog이 동작 중이면(kw_wdt_trial_hold()) KW_EPERM이므로 먼저 확정한다. 그 밖에는 kw_wdt_start() 결과를
 *           반환한다. KW_RECOVERY_LAST 수준에서는 watchdog을 시작하지 않는다. 이미 동작 중이면 중지하고 중지할 수 없으면
 *           갱신한다. 이때도 KW_OK다. 로더가 watchdog을 켰을 수 있는 펌웨어는 main()에서 kw_dev_init(0)과 kw_kernel_start()
 *           사이에 호출한다. kw_dev_init(1)이 타임아웃보다 오래 걸릴 수 있다. 스레드나 부팅 중에 호출하며 커널이 실행되면
 *           타이머가 동작한다.
 */
int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms);
/**
 * \~english @brief Adds a client that must check in at least every timeout_ms milliseconds, rounded up to periods, 1..255 of
 *           them.
 *           name: a string that stays valid; it goes into the crash record. A module passes a string that lies in the module,
 *           else the purge of its unload does not find the client. Returns the id, 0..KW_CFG_SUP_CLIENTS - 1; KW_EINVAL;
 *           KW_ENOSPC. The first check-in is due one time-out from now. Thread, after kw_sup_start(); several threads may
 *           register at the same time.
 * \~korean  @brief 늦어도 timeout_ms밀리초마다 보고해야 하는 클라이언트를 추가한다.
 *           기간은 주기 단위로 올림하며 1..255주기다. name은 유효하게 유지해야 하는 문자열이며 크래시 기록에 들어간다. 모듈은
 *           모듈 안의 문자열을 넘겨야 언로드 정리 시 클라이언트를 찾을 수 있다. ID(0..KW_CFG_SUP_CLIENTS - 1), KW_EINVAL 또는
 *           KW_ENOSPC를 반환한다. 첫 보고 기한은 지금부터 타임아웃 한 번 뒤다. kw_sup_start() 후 스레드에서 호출한다. 여러
 *           스레드가 동시에 등록할 수 있다.
 */
int kw_sup_register(const char *name, uint32_t timeout_ms);
/**
 * \~english @brief "I am alive": one byte store.
 *           id: from kw_sup_register(); a value outside 0..KW_CFG_SUP_CLIENTS - 1, such as an error code that nobody checked, is
 *           ignored. An id is dead after kw_sup_unregister(). Any context.
 * \~korean  @brief 한 바이트를 저장해 살아 있음을 알린다.
 *           id는 kw_sup_register()에서 받는다. 확인하지 않은 오류 코드처럼 0..KW_CFG_SUP_CLIENTS - 1 범위 밖인 값은 무시한다.
 *           kw_sup_unregister() 이후 ID는 무효다. 모든 문맥에서 쓴다.
 */
void kw_sup_checkin(int id);
/**
 * \~english @brief Removes a client, before a long planned pause or the end of a module.
 *           KW_OK or KW_EINVAL. Thread.
 * \~korean  @brief 계획한 긴 중단이나 모듈 종료 전에 클라이언트를 제거한다.
 *           KW_OK 또는 KW_EINVAL을 반환한다. 스레드에서 쓴다.
 */
int kw_sup_unregister(int id);
/**
 * \~english @brief For the module loader, the first call of every purge pass and once more after the last one: removes the
 *           clients whose name lies in [lo, hi).
 *           Returns their number, which does not mean that the module was alive. Thread.
 * \~korean  @brief 모듈 로더가 정리할 때마다 처음에 호출하고 마지막 정리 뒤 한 번 더 호출한다.
 *           이름이 [lo, hi)에 있는 클라이언트를 제거하고 개수를 반환한다. 이 수가 모듈이 살아 있었다는 뜻은 아니다. 스레드에서
 *           쓴다.
 */
uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi);
/**
 * \~english @brief Weak; called once for the client that is late, after the crash record was written and feeding has stopped.
 *           Default without KW_CFG_RECOVERY: nothing, the hardware watchdog resets; with it:
 *           kw_recovery_act(KW_CRASH_SUPERVISION). Context of the kernel timer.
 * \~korean  @brief weak 함수다.
 *           크래시 기록을 쓰고 watchdog 갱신을 멈춘 뒤 늦은 클라이언트에 대해 한 번 호출한다. 기본 동작은 KW_CFG_RECOVERY가
 *           없으면 아무것도 하지 않아 하드웨어 watchdog이 리셋하게 두고, 있으면 kw_recovery_act(KW_CRASH_SUPERVISION)을 호출한다.
 *           커널 타이머 문맥에서 실행된다.
 */
void kw_sup_miss_hook(int id, const char *name);
#else
static inline int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms) { (void)wdt; (void)period_ms; return KW_OK; }
static inline int kw_sup_register(const char *name, uint32_t timeout_ms) { (void)name; (void)timeout_ms; return 0; }
static inline void kw_sup_checkin(int id) { (void)id; }
static inline int kw_sup_unregister(int id) { (void)id; return KW_OK; }
static inline uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_SUPERVISE_H / KW_SUPERVISE_H 끝 */
