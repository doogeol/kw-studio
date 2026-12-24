/* The crash record (kw/crash.h) and the command crash. STAND-IN: every function is there, writes nothing and finds nothing. */
#include "diag.h"
#include <kw/crash.h>

_Static_assert(sizeof(struct kw_crash_head) == 52 && sizeof(struct kw_crash_tail) == 16, "every image of a chip and the tools read this layout");
#if KW_CFG_CRASH_RECORD && !KW_CFG_SIM_BUS
_Static_assert(offsetof(kw_fault_info_t, thread) == 14u * sizeof(uint32_t), "the registers of a record are the 14 words in front of it");
#endif

void kw_diag_crash_init(void) { (void)kw_crash_boot(0u); }

const struct kw_crash_head *kw_crash_get(uint32_t *size)
{
    (void)size;
    return NULL;
}

int kw_crash_clear(void) { return KW_OK; }

void kw_crash_capture_fault(const kw_fault_info_t *info) { (void)info; }

void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{
    (void)cause;
    (void)code;
    (void)thread;
    (void)name;
    (void)aux0;
    (void)aux1;
}

void kw_crash_set_action(uint32_t action) { (void)action; }

uint32_t kw_crash_boot(uint32_t abnormal_reset)
{
    (void)abnormal_reset;
    return 0u;
}

uint32_t kw_crash_resets(void) { return 0u; }
void kw_crash_healthy(void) { }

#if KW_CFG_CRASH_SAVE
int kw_crash_sync(void) { return KW_ENOTSUP; }
#endif

#if KW_CFG_DIAG_SHELL
int kw_diag_cmd_crash(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    return KW_ENOTSUP;
}
#endif
