/* kw-rtos storage guard: the areas that are closed for writing (kw/guard.h), rows of the generated table kw_guards[]. Component
 * guard. */
#include <kw/guard.h>

#if KW_CFG_SIM_BUS
uint32_t kw_guard_all_open;
#endif

#if KW_CFG_DRIVER_MODEL
#include <devicetree_generated.h>
#include <kw/boot.h>
#include <kw/kw_atomic.h>

#if KW_DT_NUM_GUARDS > 0
/* Bit n: area n is open. Bit 16 + n: it is not. Any other word means that all are closed: 0 at the start, or somebody has written
 * where he should not. One word, so that any context can change it. */
kw_atomic_t kw_guard_open_bits;
_Static_assert(KW_DT_NUM_GUARDS <= 16, "a word holds the state of 16 areas");

static uint32_t open_areas(uint32_t word) { return ((word ^ word >> 16) & 0xFFFFu) == 0xFFFFu ? word & 0xFFFFu : 0u; }

static void set_open(uint32_t id, uint32_t open)
{
    uint32_t old, now;

    do {
        old = kw_atomic_get(&kw_guard_open_bits);
        now = (open_areas(old) & ~(1u << id)) | open << id;
    } while (!kw_atomic_cas(&kw_guard_open_bits, old, now | ~now << 16));
}

#if KW_CFG_BOOT && defined(KW_DT_SLOT_UNIT)
#define STATE_AT (512u / KW_DT_SLOT_UNIT)       /* the state block: the second one of a slot, boot contract */

/* 1: the system runs from this slot, and [start, start + count) is not in its state block. Without an information block it was
 * loaded by a debugger. */
static int runs_there(const struct kw_guard_area *g, uint32_t start, uint32_t count)
{
    const struct kw_boot_info *info = kw_boot_info();
    uint32_t medium = KW_DT_SLOT_UNIT == 1u ? KW_BOOT_MEDIUM_NOR : g->area != 0u ? KW_BOOT_MEDIUM_EMMC_BOOT : KW_BOOT_MEDIUM_EMMC_USER;

    return g->slot != 0u && info != NULL && info->medium == medium && (g->slot == info->bl1_slot || g->slot == info->fw_slot) &&
           !kw_span_ok(start - g->start - STATE_AT, count, STATE_AT);
}
#else
#define runs_there(g, start, count) 0
#endif

static int may_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count)
{
    uint32_t open = open_areas(kw_atomic_get(&kw_guard_open_bits)), id, ok = 1u;

    for (id = 0; id < KW_DT_NUM_GUARDS && count != 0u; id++) {
        const struct kw_guard_area *g = &kw_guards[id];

        if (kw_devices[g->dev] != dev || g->area != area)
            continue;
        if (start - g->start >= g->count && g->start - start >= count)      /* neither begins in the other; nothing can wrap */
            continue;
        if (runs_there(g, start, count))
            return 0;
        if ((open >> id & 1u) == 0u)
            ok = 0u;
        else if ((g->flags & KW_GUARD_F_WHOLE) == 0u && kw_span_ok(start - g->start, count, g->count))
            return 1;                                   /* all of it in one open partition: the boot area around it is not asked */
    }
    return ok != 0u;
}

int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count)
{
#if KW_CFG_SIM_BUS
    if (kw_guard_all_open != 0u)
        return KW_OK;
#endif
    return KW_GUARD_CHECK(POLICY, may_write(dev, area, start, count)) ? KW_OK : KW_EPERM;
}

int kw_guard_open(uint32_t id, uint32_t key)
{
    if (id >= KW_DT_NUM_GUARDS || key != KW_GUARD_KEY(id))
        return KW_EINVAL;
    if ((kw_guards[id].flags & KW_GUARD_F_RO) != 0u)
        return KW_EPERM;
    set_open(id, 1u);
    return KW_OK;
}

void kw_guard_close(uint32_t id)
{
    if (id < KW_DT_NUM_GUARDS)
        set_open(id, 0u);
}

#else   /* no area of this devicetree is closed */
int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count)
{
    (void)dev; (void)area; (void)start; (void)count;
    return KW_OK;
}
int kw_guard_open(uint32_t id, uint32_t key) { (void)id; (void)key; return KW_EINVAL; }
void kw_guard_close(uint32_t id) { (void)id; }
#endif
#endif /* KW_CFG_DRIVER_MODEL */
