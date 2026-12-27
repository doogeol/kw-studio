/**
 * @file
 * \~english @brief kw-rtos recovery: a table says what follows a fault or a fatal error (KW_CFG_RECOVERY, needs
 *           KW_CFG_CRASH_RECORD).
 *           The component then defines kw_fault_hook() and kw_fatal_hook(); an application that wants hooks of its own leaves the
 *           option 0 and may call kw_crash_capture(), kw_crash_set_action() and kw_arch_reset() in them.
 * \~korean  @brief kw-rtos 복구 기능은 표로 fault나 치명적 오류 뒤의 동작을 정한다(KW_CFG_RECOVERY, KW_CFG_CRASH_RECORD 필요).
 *           이때 컴포넌트가 kw_fault_hook()과 kw_fatal_hook()을 정의한다. 자체 훅을 쓸 애플리케이션은 옵션을 0으로 두고 훅에서
 *           kw_crash_capture(), kw_crash_set_action(), kw_arch_reset()을 호출할 수 있다.
 */
#ifndef KW_RECOVERY_H
#define KW_RECOVERY_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Actions.
 * \~korean  @brief 수행할 동작
 */
#define KW_RECOVER_HALT   0u        /* the failing core stops with interrupts masked; a hardware watchdog that runs still resets */
#define KW_RECOVER_KILL   1u        /* end the faulting thread. Only for a CPU fault that can be survived, in a thread that holds
                                     * no mutex; for every other cause or state: KW_RECOVER_RESET. What the thread had open
                                     * stays open: the application cleans up, for an update with kw_update_abort(NULL) */
#define KW_RECOVER_UNLOAD 2u        /* KW_RECOVER_KILL, then unload the module, in the system work queue. Only when the thread is
                                     * the module's own and no other unload is pending, else KW_RECOVER_RESET; an unload that
                                     * fails resets. A fault outside a module: as KW_RECOVER_KILL */
#define KW_RECOVER_RESET  3u        /* system reset by kw_arch_reset(); storage is synced first (kw_boot_reset()) only from
                                     * kw_recovery_panic() where kw_drv_can_block() is 1. At level KW_RECOVERY_LAST:
                                     * KW_RECOVER_HALT */
/**
 * \~english @brief Levels of a run.
 * \~korean  @brief 실행별 복구 수준
 */
#define KW_RECOVERY_NORMAL 0u
#define KW_RECOVERY_SAFE   1u       /**<
     * \~english @brief KW_CFG_RECOVERY_SAFE_AFTER abnormal starts in a row: start the least
     * \~korean  @brief KW_CFG_RECOVERY_SAFE_AFTER회 연속 비정상 시작 시 최소 기능만 시작한다.
     */
#define KW_RECOVERY_LAST   2u       /**<
     * \~english @brief KW_CFG_RECOVERY_HALT_AFTER: the next failure halts instead of resetting
     * \~korean  @brief KW_CFG_RECOVERY_HALT_AFTER에 이르면 다음 실패 때 리셋하지 않고 멈춘다.
     */

/**
 * \~english @brief One line of the policy: cause KW_CRASH_* (kw/crash.h) and action KW_RECOVER_*.
 * \~korean  @brief 정책 한 행은 원인 KW_CRASH_*(kw/crash.h)와 동작 KW_RECOVER_*로 구성된다.
 */
struct kw_recovery_rule { uint8_t cause; uint8_t action; };

#if KW_CFG_RECOVERY
/**
 * \~english @brief The policy: the first entry whose cause fits; the entry with cause 0 ends the table and is the default.
 *           Weak: an application defines its own. Default: { KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD }, { 0, KW_RECOVER_RESET }.
 * \~korean  @brief 원인이 일치하는 첫 항목을 적용한다.
 *           원인이 0인 항목은 표의 끝이자 기본값이다. weak로 정의하므로 애플리케이션에서 직접 정의할 수 있다. 기본 정책은 {
 *           KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD }, { 0, KW_RECOVER_RESET }이다.
 */
extern const struct kw_recovery_rule kw_recovery_rules[];
/**
 * \~english @brief Level of this run, KW_RECOVERY_*, fixed by kw_diag_init().
 *           The application decides what it leaves out. Any context.
 * \~korean  @brief kw_diag_init()이 정한 이번 실행의 KW_RECOVERY_* 수준이다.
 *           무엇을 생략할지는 애플리케이션이 결정한다. 모든 문맥에서 쓴다.
 */
uint32_t kw_recovery_level(void);
/**
 * \~english @brief Applies the policy for a cause that is no CPU fault: KW_RECOVER_KILL and KW_RECOVER_UNLOAD become
 *           KW_RECOVER_RESET.
 *           Notes the final action in the record of this run. Without one the run is counted as an abnormal start all the same;
 *           whoever wants the cause on record calls kw_crash_capture() first, as supervision does. Does not return. Any context,
 *           also with the kernel lock held; takes no lock and calls nothing of the kernel.
 * \~korean  @brief CPU fault 이외의 원인에 정책을 적용한다.
 *           KW_RECOVER_KILL과 KW_RECOVER_UNLOAD는 KW_RECOVER_RESET으로 바꾼다. 최종 동작을 이번 실행 기록에 남긴다. 기록이 없어도
 *           비정상 시작으로 센다. 원인도 기록하려면 감시 기능처럼 먼저 kw_crash_capture()를 호출한다. 반환하지 않는다. 커널 락을
 *           잡은 상태를 포함해 모든 문맥에서 쓴다. 락을 잡지 않고 커널도 호출하지 않는다.
 */
void kw_recovery_act(uint32_t cause) __attribute__((noreturn));
/**
 * \~english @brief A failure that the application found itself: a record (KW_CRASH_PANIC, reason, value), then the policy as
 *           kw_recovery_act().
 *           A reset from a context that may block goes through kw_boot_reset(), which syncs storage. reason: a short string, 12
 *           characters are kept. Does not return. Any context.
 * \~korean  @brief 애플리케이션이 직접 발견한 실패를 (KW_CRASH_PANIC, reason, value)로 기록하고 kw_recovery_act()처럼 정책을
 *           적용한다.
 *           대기할 수 있는 문맥에서 리셋하면 kw_boot_reset()을 거쳐 저장 장치를 동기화한다. reason은 짧은 문자열로 12자를
 *           보관한다. 반환하지 않는다. 모든 문맥에서 쓴다.
 */
void kw_recovery_panic(const char *reason, uint32_t value) __attribute__((noreturn));
#else
static inline uint32_t kw_recovery_level(void) { return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_RECOVERY_H / KW_RECOVERY_H 끝 */
