#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include "../../../../kw-rtos/tests/target/test_host.h"
#include <kw/kw_fault.h>

static kw_thread_t victim;
static uint32_t victim_stack[256];
extern const uint8_t fault_site[];

static void stumble(void *arg)
{
    (void)arg;
    __asm volatile(".global fault_site\nfault_site: udf #7");
}

/* 이번 실습에서 심어 둔 예외만 처리한다. 여기서는 출력하거나 기다리지 않는다. */
int kw_fault_hook(const kw_fault_info_t *info)
{
    if (info->recoverable && info->thread == &victim && info->frame_valid &&
        info->vector == KW_FAULT_USAGE && info->pc == (uintptr_t)fault_site)
        return KW_FAULT_KILL_THREAD;
    return KW_FAULT_HALT;
}

static void run(void *arg)
{
    (void)arg;
    if (kw_dev_init(1) != 0 ||
        kw_thread_create(&victim, "victim", stumble, NULL, victim_stack, sizeof victim_stack,
                         3, KW_CORE(0)) != KW_OK ||
        kw_thread_join(&victim, KW_MS(500)) != KW_OK)
        test_exit(2);

    const kw_fault_info_t *f = &kw_last_fault;
    int hit = f->frame_valid && f->pc == (uintptr_t)fault_site;
    (void)kw_printf("스레드=%s 예외 번호=%u 원인=%s\n", f->name, (unsigned)f->vector, kw_fault_reason(f));
    (void)kw_printf("CFSR=0x%08lx PC 일치=%d 스레드 종료 가능=%u\n",
                    (unsigned long)f->cfsr, hit, (unsigned)f->recoverable);
    test_exit(kw_fault_count != 1 || !hit || !(f->cfsr & (1u << 16)));
}

static kw_thread_t worker;
static uint32_t stack[512];

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&worker, "worker", run, NULL, stack, sizeof stack, 2, KW_AFFINITY_ANY) != KW_OK)
        test_exit(1);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
