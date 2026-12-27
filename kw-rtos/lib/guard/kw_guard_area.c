/* kw-rtos storage guard: the areas that are closed for writing (kw/guard.h), rows of the generated table kw_guards[]. Component
 * guard.
 * kw-rtos 저장 장치 가드의 쓰기가 막힌 영역이다(kw/guard.h). 생성된 kw_guards[] 테이블의 행이며 guard 컴포넌트에 속한다. */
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
 * where he should not. One word, so that any context can change it.
 * 비트 n은 영역 n이 열려 있음을, 비트 16 + n은 닫혀 있음을 나타낸다. 다른 워드 값은 모두 닫힌 것으로 본다. 시작할 때의 0이거나
 * 누군가 엉뚱한 곳에 쓴 값이다. 모든 문맥에서 바꿀 수 있도록 한 워드에 둔다. */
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
#define STATE_AT (512u / KW_DT_SLOT_UNIT)       /* the state block: the second one of a slot, boot contract
                                                 * 상태 블록은 부팅 계약에 따라 slot의 두 번째 블록이다. */

/* 1: the system runs from this slot, and [start, start + count) is not in its state block. Without an information block it was
 * loaded by a debugger.
 * 1이면 이 slot에서 실행 중이고 [start, start + count)가 그 상태 블록 안에 있지 않다. 정보 블록이 없으면 디버거로 로드한
 * 것이다. */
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
        if (start - g->start >= g->count && g->start - start >= count)      /* neither begins in the other; nothing can wrap
             * 어느 쪽도 다른 쪽 안에서 시작하지 않으며 끝을 넘어 돌아갈 수 없다. */
            continue;
        if (runs_there(g, start, count))
            return 0;
        if ((open >> id & 1u) == 0u)
            ok = 0u;
        else if ((g->flags & KW_GUARD_F_WHOLE) == 0u && kw_span_ok(start - g->start, count, g->count))
            return 1;                                   /* all of it in one open partition: the boot area around it is not asked
                                                         * 전체가 열린 파티션 하나 안에 있어 주변 부트 영역에는 묻지 않는다. */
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

#else   /* no area of this devicetree is closed / 이 devicetree에는 닫힌 영역이 없다. */
int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count)
{
    (void)dev; (void)area; (void)start; (void)count;
    return KW_OK;
}
int kw_guard_open(uint32_t id, uint32_t key) { (void)id; (void)key; return KW_EINVAL; }
void kw_guard_close(uint32_t id) { (void)id; }
#endif
#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */
