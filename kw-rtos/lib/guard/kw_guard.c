/* kw-rtos storage guard: the record of the trips (kw/guard.h). Component guard. */
#include <kw/guard.h>
#include <kw/kw_atomic.h>

#if KW_CFG_SIM_BUS
uint32_t kw_guard_seen[KW_GUARD_LAYERS];
void kw_guard_refusal(enum kw_guard_layer layer) { (void)kw_atomic_inc(&kw_guard_seen[layer]); }
#endif

__attribute__((weak)) void kw_guard_hook(const struct kw_guard_trip *t) { (void)t; }

#if KW_CFG_STORAGE_GUARD > 1
struct kw_guard_trip kw_guard_record;

__attribute__((noinline, cold)) int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count)
{
    struct kw_guard_trip *t = &kw_guard_record;
    uint32_t before = kw_atomic_inc(&t->trips);

    /* First of all, so that nobody writes while the rest is noted. A byte that only ever becomes 1 needs no lock. */
#if KW_CFG_STORAGE_GUARD_LATCH
    *(volatile uint8_t *)&t->latched = 1u;
#endif
    if (before == 0u) {
        t->start = start;
        t->count = count;
        *(volatile uint16_t *)&t->site = (uint16_t)site;
    } else if (before == 0xFFFFFFFFu) {
        kw_atomic_set(&t->trips, before);
    }
    kw_guard_hook(t);
    return KW_EGUARD;
}

void kw_guard_get(struct kw_guard_trip *out) { *out = kw_guard_record; }
#else
__attribute__((noinline, cold)) int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count)
{
    (void)site; (void)start; (void)count;
    return KW_EGUARD;
}

void kw_guard_get(struct kw_guard_trip *out) { *out = (struct kw_guard_trip){ 0 }; }
#endif
