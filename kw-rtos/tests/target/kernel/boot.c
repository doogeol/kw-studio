/* What a firmware finds and what it may do before its first thread runs:
 *   - the information block and the request are as the code before it has left them, and on a CPU without VTOR the relay
 *     word names this image's vector table (kw/boot_share.h);
 *   - kw_arch_irq_enable() works in boot context, before and after kw_arch_start_secondaries(), and from a thread;
 *   - no core is online before kw_kernel_start().
 * 첫 스레드 실행 전에 펌웨어가 확인하고 수행할 수 있는 일이다. 정보 블록과 요청은 앞선 코드가 남긴 그대로다. VTOR가 없는
 * CPU에서는 릴레이 워드가 이 이미지의 벡터 표를 가리킨다(kw/boot_share.h). kw_arch_irq_enable()은 부트 문맥에서
 * kw_arch_start_secondaries() 호출 전후 모두 동작하며 스레드에서도 동작한다. kw_kernel_start() 전에는 어떤 코어도 온라인
 * 상태가 아니다. */
#include "test_image.h"
#include <kw/boot_share.h>
#include <kw/crc.h>

KW_USED volatile int r_before = -99, r_after = -99, r_call = -99, r_thread = -99;
KW_USED volatile uint32_t online = 99, info_ok, cores;

static kw_thread_t t;
static uint32_t s[128];

FATAL_ENDS_THE_RUN

static void thread(void *arg)
{
    (void)arg;
    r_thread = kw_arch_irq_enable(TEST_LINE, 1);
    finish(0);
}

static void nothing(void *arg) { (void)arg; }

int main(void)
{
    const struct kw_boot_share *b = KW_BOOT_SHARE;

    info_ok = b->info.version == KW_BOOT_SHARE_VERSION && b->info.crc == kw_crc32(0, &b->info, 28) &&
              b->info.fw_how == KW_BOOT_HOW_STREAM && b->info.reset == KW_BOOT_RESET_POWER &&
              b->info.medium == KW_BOOT_MEDIUM_STREAM && b->req.magic == 0 &&
              (KW_CFG_VECTOR_MODE != KW_VECTOR_RELAY || b->vectors == (uint32_t)(uintptr_t)kw_vectors);
    cores = b->info.cores;
    kw_kernel_init();
    (void)kw_thread_create(&t, "t", thread, NULL, s, sizeof(s), 5, KW_AFFINITY_ANY);
    r_before = kw_arch_irq_enable(TEST_LINE, 1);
    (void)kw_thread_suspend(&t);
    if (kw_arch_start_secondaries() != KW_CORE_MASK_ALL)
        finish(0xE001);
    kw_arch_busy_wait(2000);                    /* time enough for a core that would not wait for core 0
                                                 * 코어 0을 기다리지 않는 코어가 동작할 충분한 시간 */
    online = kw_cores_online();
    r_after = kw_arch_irq_enable(TEST_LINE, 1);
    r_call = kw_smp_call(1u, nothing, NULL);    /* nobody is online yet / 아직 온라인 상태인 코어가 없다 */
    (void)kw_thread_resume(&t);
    kw_kernel_start();
    return 0;
}
