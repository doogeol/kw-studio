#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include "../../../../kw-rtos/tests/target/test_host.h"
#include <kw/kw_module.h>

extern const uint8_t score_file[];
extern const uint32_t score_bytes;
static _Alignas(8) uint8_t arena[8192];

static void run(void *arg)
{
    char *args[] = { "17", "25" };
    int result = 0;
    (void)arg;
    if (kw_dev_init(1) != 0 || kw_mod_init(arena, sizeof arena) != KW_OK)
        test_exit(2);
    uint32_t before = kw_mod_free_bytes();
    int rc = kw_mod_load(score_file, score_bytes, 2, args);
    (void)kw_printf("score 적재=%d\n", rc);
    if (rc != KW_OK)
        test_exit(3);

    rc = kw_mod_wait("score", &result, KW_MS(500));
    int released = kw_mod_free_bytes() == before;
    (void)kw_printf("대기=%d 종료 코드=%d 메모리 회수=%d\n", rc, result, released);
    test_exit(rc != KW_OK || result != 42 || !released);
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
