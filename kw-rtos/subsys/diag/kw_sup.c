/* Supervision (kw/supervise.h). STAND-IN: starting it is refused, so nobody relies on it. */
#include <stddef.h>
#include "diag.h"
#include <kw/supervise.h>

int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms)
{
    (void)wdt;
    (void)period_ms;
    return KW_ENOTSUP;
}

int kw_sup_register(const char *name, uint32_t timeout_ms)
{
    (void)name;
    (void)timeout_ms;
    return KW_ENOTSUP;
}

void kw_sup_checkin(int id) { (void)id; }

int kw_sup_unregister(int id)
{
    (void)id;
    return KW_EINVAL;
}

const char *kw_diag_sup_client(uint32_t i, uint32_t *period, uint32_t *left)
{
    (void)i;
    *period = *left = 0u;
    return NULL;
}

uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi)
{
    (void)lo;
    (void)hi;
    return 0u;
}
