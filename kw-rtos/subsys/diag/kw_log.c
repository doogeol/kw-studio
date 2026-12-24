/* The log (kw/log.h) and the command log. STAND-IN: every function is there and stores or outputs nothing. */
#include "diag.h"
#include <kw/kw_err.h>
#include <kw/log.h>

uint8_t kw_log_level;

void kw_diag_log_init(void) { kw_log_level = KW_CFG_LOG_LEVEL; }

void kw_log_write(const char *fmt, uint32_t meta, ...)
{
    (void)fmt;
    (void)meta;
}

uint32_t kw_log_flush(void) { return 0u; }
void kw_log_kick(void) { }

uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx)
{
    (void)out;
    (void)ctx;
    return 0u;
}

void kw_log_purge_range(uintptr_t lo, uintptr_t hi)
{
    (void)lo;
    (void)hi;
}

#if KW_CFG_DIAG_SHELL
int kw_diag_cmd_log(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    return KW_ENOTSUP;
}
#endif
