/* Recovery (kw/recovery.h). STAND-IN: the level is always normal and the only action is a reset; the kernel's weak hooks stay
 * in force. */
#include "diag.h"
#include <kw/crash.h>
#include <kw/kw_arch.h>
#include <kw/recovery.h>

__attribute__((weak)) const struct kw_recovery_rule kw_recovery_rules[] = {
    { KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD },
    { 0, KW_RECOVER_RESET },
};

void kw_diag_recovery_init(void) { }

uint32_t kw_recovery_level(void) { return KW_RECOVERY_NORMAL; }

void kw_recovery_act(uint32_t cause)
{
    (void)cause;
    kw_crash_set_action(KW_RECOVER_RESET);
    for (;;)
        kw_arch_reset();
}

void kw_recovery_panic(const char *reason, uint32_t value)
{
    kw_crash_capture(KW_CRASH_PANIC, 0u, NULL, reason, value, 0u);
    kw_recovery_act(KW_CRASH_PANIC);
}
