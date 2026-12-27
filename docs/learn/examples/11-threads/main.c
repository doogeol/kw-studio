#include <kw/kw.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include "test_host.h"

static kw_thread_t sensor, display;
static uint32_t sensor_stack[256], display_stack[256];
static kw_tick_t elapsed;

static void measure(void *arg)
{
    (void)arg;
    const uint32_t delay = KW_MS(20);
    (void)kw_printf("측정 시작, %lu틱 대기\n", (unsigned long)delay);

    kw_tick_t start = kw_tick_get();
    if (kw_thread_sleep(delay) != KW_OK)
        test_exit(__LINE__);
    elapsed = kw_tick_get() - start;
    /* 함수에서 돌아가면 이 스레드가 끝난다. */
}

static void show(void *arg)
{
    (void)arg;
    (void)kw_printf("화면 준비\n");
    if (kw_thread_join(&sensor, KW_MS(500)) != KW_OK)
        test_exit(__LINE__);

    /* 스택을 다른 용도로 쓰기 전에 검사한다. */
    int enough_time = elapsed >= KW_MS(20);
    int spare = kw_thread_stack_unused(&sensor) >= 128;
    (void)kw_printf("측정 종료, 요청한 틱 경과=%d, 스택 여유 128바이트 이상=%d\n",
                    enough_time, spare);
    test_exit(enough_time && spare ? 0 : __LINE__);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        test_exit(__LINE__);
    if (kw_thread_create(&display, "display", show, NULL, display_stack,
                         sizeof display_stack, 4, KW_AFFINITY_ANY) != KW_OK)
        test_exit(__LINE__);
    if (kw_thread_create(&sensor, "sensor", measure, NULL, sensor_stack,
                         sizeof sensor_stack, 1, KW_AFFINITY_ANY) != KW_OK)
        test_exit(__LINE__);
    kw_kernel_start();
    return 0;
}
