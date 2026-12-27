/* Recovery (kw/recovery.h): what follows a crash. final_action() is the one place that decides.
 *
 * Whoever ends the run from a handler, a fault or a fatal error resets with kw_arch_reset() alone: the kernel lock may be held
 * and a storage driver may be in the middle of a transfer. Only kw_recovery_panic() syncs storage, where it may block.
 * 비정상 종료 뒤의 복구 처리다(kw/recovery.h). 조치는 final_action() 한 곳에서만 결정한다. 핸들러나 결함, 치명적 오류 때문에
 * 실행을 끝내면 kw_arch_reset()만 써서 리셋한다. 커널 잠금이 잡혀 있거나 저장 장치 드라이버가 전송 중일 수 있기 때문이다.
 * 대기할 수 있는 kw_recovery_panic()에서만 저장 장치를 동기화한다. */
#include <stddef.h>
#include "diag.h"
#include <kw/boot.h>
#include <kw/crash.h>
#include <kw/drv_os.h>
#include <kw/kw_arch.h>
#include <kw/recovery.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>
#include <kw/kw_work.h>
#endif

__attribute__((weak)) const struct kw_recovery_rule kw_recovery_rules[] = {
    { KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD },
    { 0, KW_RECOVER_RESET },
};

static uint8_t level, ready;        /* ready: kw_diag_init() has fixed the level of this run
                                     * ready이면 kw_diag_init()이 이번 실행의 복구 단계를 확정했다 */

static uint32_t level_of_ledger(void)
{
    uint32_t n = kw_diag_crash_starts();

    return n >= KW_CFG_RECOVERY_HALT_AFTER ? KW_RECOVERY_LAST : n >= KW_CFG_RECOVERY_SAFE_AFTER ? KW_RECOVERY_SAFE : KW_RECOVERY_NORMAL;
}

void kw_diag_recovery_init(void)
{
    level = (uint8_t)level_of_ledger();
    ready = 1;
}

uint32_t kw_recovery_level(void) { return level; }

/* can_kill: a CPU fault that can be survived, in a thread that holds no mutex, and for code of a module in the module's own
 * thread. can_unload: moreover it is code of a module. The level comes last: it turns the reset that the other rules arrive
 * at into a halt. A crash before kw_diag_init() asks the ledger, so that a start which never gets there comes to rest, too.
 * can_kill은 복구 가능한 CPU 결함이 mutex를 잡지 않은 스레드에서 발생했고 모듈 코드라면 해당 모듈 자체 스레드에서 실행된
 * 경우다. 여기에 모듈 코드라는 조건까지 만족하면 can_unload다. 복구 단계는 마지막에 적용해 다른 규칙에서 결정한 리셋을 정지로
 * 바꾼다. kw_diag_init() 전의 비정상 종료는 이력을 직접 확인하므로 거기까지 도달하지 못하는 부팅도 결국 멈춘다. */
static uint32_t final_action(uint32_t cause, uint32_t can_kill, uint32_t can_unload)
{
    const struct kw_recovery_rule *r = kw_recovery_rules;
    uint32_t a;

    while (r->cause != 0u && r->cause != cause)
        r++;
    a = r->action;
    if (a == KW_RECOVER_UNLOAD && !can_unload)
        a = KW_RECOVER_KILL;
    if (a == KW_RECOVER_KILL && !can_kill)
        a = KW_RECOVER_RESET;
    if (a == KW_RECOVER_RESET && (ready ? level : level_of_ledger()) == KW_RECOVERY_LAST)
        a = KW_RECOVER_HALT;
    return a;
}

static __attribute__((noreturn)) void halt(void)
{
    (void)kw_arch_irq_save();
    for (;;)
        kw_arch_cpu_relax();
}

/* action: KW_RECOVER_RESET or KW_RECOVER_HALT; it is noted already.
 * action은 KW_RECOVER_RESET 또는 KW_RECOVER_HALT다. 이미 기록했다. */
static __attribute__((noreturn)) void finish(uint32_t action)
{
    if (action == KW_RECOVER_RESET)
        kw_arch_reset();
    halt();
}

void kw_recovery_act(uint32_t cause)
{
    uint32_t a = final_action(cause, 0u, 0u);

    (void)kw_arch_irq_save();       /* for good; and a thread stays on the core that wrote the record
                                     * 계속 유지한다. 스레드도 기록을 쓴 코어에 그대로 남는다. */
    kw_crash_set_action(a);
    finish(a);
}

void kw_recovery_panic(const char *reason, uint32_t value)
{
    uint32_t caller = (uint32_t)(uintptr_t)__builtin_return_address(0), a = final_action(KW_CRASH_PANIC, 0u, 0u);
    uint32_t key = kw_arch_irq_save();

    kw_crash_capture(KW_CRASH_PANIC, 0u, NULL, reason, value, caller);
    kw_crash_set_action(a);
    kw_arch_irq_restore(key);
#if KW_CFG_BOOT
    if (a == KW_RECOVER_RESET && kw_drv_can_block())
        kw_boot_reset();
#endif
    finish(a);
}

#if KW_CFG_MODULES
static const void *victim;          /* the module that waits for its unload; one is enough: a second crash meanwhile resets
                                     * 언로드를 기다리는 모듈이다. 그사이에 두 번째 비정상 종료가 발생하면 리셋하므로 하나면
                                     * 충분하다. */
static kw_work_t unload_work;
static kw_spinlock_t victim_lock;

/* Hands the module over to the work item. The pin keeps its block until the item has run. Returns 0 if another one is waiting,
 * or if the module cannot be pinned, because it starts or goes.
 * 작업 항목에 모듈을 넘긴다. 고정 참조로 작업이 실행될 때까지 블록을 유지한다. 이미 대기 중인 모듈이 있거나 시작 또는 종료
 * 중이라 모듈을 고정할 수 없으면 0을 반환한다. */
static int take_victim(const void *base)
{
    uint32_t key = kw_spin_lock(&victim_lock);
    int r = victim == NULL && kw_mod_ref(base, 1) == KW_OK;

    if (r)
        victim = base;
    kw_spin_unlock(&victim_lock, key);
    return r;
}

/* The thread that crashed is dead by now, and it held no mutex.
 * 결함이 난 스레드는 이제 종료됐으며 잡고 있던 mutex도 없다. */
static void unload_victim(kw_work_t *w)
{
    (void)w;
    if (kw_mod_unload_base(victim) != KW_OK)
        kw_recovery_act(KW_CRASH_FAULT_FATAL);          /* half of a module cannot stay. The record of its fault says so
                                                         * 모듈 일부만 남겨 둘 수 없다. 결함 기록에 이를 표시한다. */
    victim = NULL;
}
#endif

int kw_fault_hook(const kw_fault_info_t *info)
{
    uint32_t cause = KW_CRASH_FAULT_FATAL, a, can_kill = 0, can_unload = 0;
#if KW_CFG_MODULES
    const void *base = NULL;
#endif

    if (info->recoverable && info->frame_valid) {       /* only now a lock may be taken: the fault hit nobody who holds one
                                                         * 잠금을 잡은 쪽에서 결함이 나지 않았으므로 이제야 잠금을 잡을 수 있다 */
        cause = KW_CRASH_FAULT;
        can_kill = info->thread != NULL && !kw_thread_holds_mutex(info->thread);
#if KW_CFG_MODULES
        base = kw_mod_base((const void *)(uintptr_t)info->pc);
        if (base != NULL) {
            cause = KW_CRASH_FAULT_MODULE;
            can_kill = can_unload = can_kill && kw_mod_thread_base(info->thread) == base;
        }
#endif
    }
    a = final_action(cause, can_kill, can_unload);
#if KW_CFG_MODULES
    if (a == KW_RECOVER_UNLOAD && !take_victim(base))
        a = final_action(cause, 0u, 0u);
#endif
    kw_crash_set_action(a);
    if (a == KW_RECOVER_RESET)
        kw_arch_reset();
    if (a == KW_RECOVER_HALT)
        return KW_FAULT_HALT;       /* the port calls kw_fatal_hook(4), which stops this core
                                     * 포트가 kw_fatal_hook(4)를 호출해 이 코어를 정지한다 */
#if KW_CFG_MODULES
    if (a == KW_RECOVER_UNLOAD) {
        kw_work_init(&unload_work, unload_victim);
        (void)kw_work_submit(&kw_sys_workq, &unload_work);
    }
#endif
    return KW_FAULT_KILL_THREAD;
}

/* The kernel lock may be held: no call of the kernel.
 * 커널 잠금이 잡혀 있을 수 있으므로 커널을 호출하지 않는다. */
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)kw_arch_irq_save();
    if (code != 4) {                /* a CPU fault: kw_fault_hook() has decided and noted it
                                     * CPU 결함은 kw_fault_hook()이 조치를 결정하고 기록했다 */
        kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL, (uint32_t)(uintptr_t)__builtin_return_address(0), 0u);
        kw_recovery_act(KW_CRASH_FATAL);
    }
    halt();
}
