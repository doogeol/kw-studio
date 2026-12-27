/* Resets that the firmware asks for itself: a request and KW_RETAINED data come through, everything else starts anew. The
 * runner keeps the RAM and starts the chip again from the stub.
 * 펌웨어가 스스로 요청하는 리셋이다. 요청과 KW_RETAINED 데이터는 유지되고 나머지는 모두 새로 시작한다. 실행기가 RAM을 유지한
 * 채 스텁에서 칩을 다시 시작한다. */
#include "test_image.h"
#include <kw/boot.h>

#define RESETS 3u
#define MARK   0x6B656570u

static struct { uint32_t mark, count, check; } kept KW_RETAINED;
static volatile uint32_t initialised = 7;
static volatile uint32_t cleared;

KW_USED volatile uint32_t bits, count, wrong;

static kw_thread_t t;
static uint32_t s[128];

FATAL_ENDS_THE_RUN

static void thread(void *arg)
{
    (void)arg;
    if (kept.count == RESETS)
        finish(wrong);
    initialised = 0;
    cleared = 1;
    kept.count++;
    kept.check = ~kept.count;
    /* The bit goes on its way in every second run; the slot is for the stage before, which takes it.
     * 두 번째 실행마다 비트를 보낸다. slot은 이전 단계의 몫이라 그 단계에서 가져간다. */
    (void)kw_boot_request(KW_BOOT_REQ_TRY_FW(3) | (kept.count & 1u ? KW_BOOT_REQ_NO_MODULES : 0u), 0xFFFFFFFFu);
    kw_boot_reset();
}

int main(void)
{
    if (kept.mark != MARK || kept.check != ~kept.count) {   /* power-on / 전원 켜기 */
        kept.mark = MARK;
        kept.count = 0;
        kept.check = ~kept.count;
    }
    count = kept.count;
    bits = kw_boot_request_bits();
    wrong = (initialised != 7) << 0 | (cleared != 0) << 1 | (bits != (count & 1u ? KW_BOOT_REQ_NO_MODULES : 0u)) << 2;
#ifndef NO_INFO_BLOCK                   /* a runner without a stage before the firmware / 펌웨어 이전 단계가 없는 실행기 */
    wrong |= (uint32_t)(kw_boot_info() == NULL) << 3;
#endif
    kw_kernel_init();
    (void)kw_thread_create(&t, "t", thread, NULL, s, sizeof(s), 5, KW_AFFINITY_ANY);
    wrong |= (uint32_t)(kw_arch_start_secondaries() != KW_CORE_MASK_ALL) << 4;
    if (wrong)
        finish(wrong);
    kw_kernel_start();
    return 0;
}
