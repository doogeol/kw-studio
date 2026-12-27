/* kw-rtos storage guard: the record of the trips (kw/guard.h). Component guard.
 * kw-rtos 저장 장치 가드가 작동한 기록이다(kw/guard.h). guard 컴포넌트에 속한다. */
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>
#include <kw/linker.h>

#if KW_CFG_SIM_BUS
uint32_t kw_guard_seen[KW_GUARD_LAYERS];
void kw_guard_refusal(enum kw_guard_layer layer) { (void)kw_atomic_inc(&kw_guard_seen[layer]); }
#endif

#if KW_CFG_STORAGE_GUARD_BUF
#if KW_CFG_SIM_BUS
uintptr_t kw_guard_code[2];
#define CODE_START  kw_guard_code[0]
#define CODE_END    kw_guard_code[1]
#else
#define CODE_START  ((uintptr_t)__kw_image_start)
#define CODE_END    ((uintptr_t)__kw_image_end)
#endif

int kw_guard_dest(const void *buf, uint32_t len)
{
    const uintptr_t at = (uintptr_t)buf;

    return kw_span_mem(buf, len) && (at >= CODE_END || at + len <= CODE_START || len == 0u);
}
#endif

__attribute__((weak)) void kw_guard_hook(const struct kw_guard_trip *t) { (void)t; }

#if KW_CFG_STORAGE_GUARD > 1
struct kw_guard_trip kw_guard_record;
#if KW_CFG_DRIVER_MODULES && KW_CFG_STORAGE_GUARD_LATCH
KW_EXPORT_ATTR(device_drv, kw_guard_record, kw_guard_record, "data");       /* kw_guard_latched() / kw_guard_latched()용 */
#endif

__attribute__((noinline, cold)) int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count)
{
    struct kw_guard_trip *t = &kw_guard_record;
    uint32_t before = kw_atomic_inc(&t->trips);

    /* First of all, so that nobody writes while the rest is noted. A byte that only ever becomes 1 needs no lock.
     * 나머지를 기록하는 동안 아무도 쓰지 못하게 가장 먼저 처리한다. 1로만 바뀌는 바이트에는 락이 필요 없다. */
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

#if KW_CFG_DRIVER_MODULES                   /* the checks of a loadable storage driver / 로드 가능한 저장 장치 드라이버의 검사 */
KW_EXPORT_HEADER(device_drv, "kw/guard.h");
KW_EXPORT(device_drv, kw_guard_trip);
#if KW_CFG_STORAGE_GUARD_BUF
KW_EXPORT(device_drv, kw_guard_dest);
#endif
#endif
