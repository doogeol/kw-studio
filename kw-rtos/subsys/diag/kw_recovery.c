/* Recovery (kw/recovery.h): what follows a crash. final_action() is the one place that decides.
 *
 * Whoever ends the run from a handler, a fault or a fatal error resets with kw_arch_reset() alone: the kernel lock may be held
 * and a storage driver may be in the middle of a transfer. Only kw_recovery_panic() syncs storage, where it may block. */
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

static uint8_t level, ready;        /* ready: kw_diag_init() has fixed the level of this run */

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
 * at into a halt. A crash before kw_diag_init() asks the ledger, so that a start which never gets there comes to rest, too. */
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

/* action: KW_RECOVER_RESET or KW_RECOVER_HALT; it is noted already. */
static __attribute__((noreturn)) void finish(uint32_t action)
{
    if (action == KW_RECOVER_RESET)
        kw_arch_reset();
    halt();
}

void kw_recovery_act(uint32_t cause)
{
    uint32_t a = final_action(cause, 0u, 0u);

    (void)kw_arch_irq_save();       /* for good; and a thread stays on the core that wrote the record */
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
static const void *victim;          /* the module that waits for its unload; one is enough: a second crash meanwhile resets */
static kw_work_t unload_work;
static kw_spinlock_t victim_lock;

/* Hands the module over to the work item. The pin keeps its block until the item has run. Returns 0 if another one is waiting,
 * or if the module cannot be pinned, because it starts or goes. */
static int take_victim(const void *base)
{
    uint32_t key = kw_spin_lock(&victim_lock);
    int r = victim == NULL && kw_mod_ref(base, 1) == KW_OK;

    if (r)
        victim = base;
    kw_spin_unlock(&victim_lock, key);
    return r;
}

/* The thread that crashed is dead by now, and it held no mutex. */
static void unload_victim(kw_work_t *w)
{
    (void)w;
    if (kw_mod_unload_base(victim) != KW_OK)
        kw_recovery_act(KW_CRASH_FAULT_FATAL);          /* half of a module cannot stay. The record of its fault says so */
    victim = NULL;
}
#endif

int kw_fault_hook(const kw_fault_info_t *info)
{
    uint32_t cause = KW_CRASH_FAULT_FATAL, a, can_kill = 0, can_unload = 0;
#if KW_CFG_MODULES
    const void *base = NULL;
#endif

    if (info->recoverable && info->frame_valid) {       /* only now a lock may be taken: the fault hit nobody who holds one */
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
        return KW_FAULT_HALT;       /* the port calls kw_fatal_hook(4), which stops this core */
#if KW_CFG_MODULES
    if (a == KW_RECOVER_UNLOAD) {
        kw_work_init(&unload_work, unload_victim);
        (void)kw_work_submit(&kw_sys_workq, &unload_work);
    }
#endif
    return KW_FAULT_KILL_THREAD;
}

/* The kernel lock may be held: no call of the kernel. */
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)kw_arch_irq_save();
    if (code != 4) {                /* a CPU fault: kw_fault_hook() has decided and noted it */
        kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL, (uint32_t)(uintptr_t)__builtin_return_address(0), 0u);
        kw_recovery_act(KW_CRASH_FATAL);
    }
    halt();
}
