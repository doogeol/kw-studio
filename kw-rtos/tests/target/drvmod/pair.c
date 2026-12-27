/* A program with two threads that use one device at the same time. Each holds a reference of its own from its first call to its
 * last, so the driver, which is a module as well, cannot go while one of them is left.
 * 두 스레드가 동시에 장치 하나를 쓰는 프로그램이다. 각각 첫 호출부터 마지막 호출까지 자체 참조를 유지하므로 하나라도 남아
 * 있으면 모듈인 드라이버도 제거할 수 없다. */
#include <kw/app.h>
#include <kw/drivers/spmi.h>
#include "drvmod.h"

#define SLAVE 2u

static const struct kw_device *bus;
static kw_thread_t second;
static uint32_t second_stack[192] __attribute__((aligned(8)));

/* Until the order `end`: writes a register of its own and reads it back.
 * `end` 지시가 올 때까지 자체 레지스터에 쓰고 다시 읽는다. */
static void use(uint32_t who, int end)
{
    uint8_t value = 0, back = 0;
    int r = kw_dev_get(bus);

    if (r != KW_OK) {
        drvmod_count(who, r);
        return;
    }
    while (drvmod_order() < end) {
        if (drvmod_order() == DRVMOD_HOLD) {
            (void)kw_thread_sleep(1);
            continue;
        }
        value++;
        r = kw_spmi_reg_write(bus, SLAVE, (uint8_t)(8u + who), value);
        if (r == KW_OK)
            r = kw_spmi_reg_read(bus, SLAVE, (uint8_t)(8u + who), &back);
        if (r == KW_OK && back != value)
            r = KW_EIO;
        drvmod_count(who, r);
        if (r != KW_OK)                             /* the device sleeps / 장치가 절전 상태다 */
            (void)kw_thread_sleep(1);
    }
    kw_dev_put(bus);
}

static void second_main(void *arg)
{
    (void)arg;
    use(1, DRVMOD_END);
}

/* Exit code: 0; 1: no such device, or it has no driver; 2: no second thread.
 * 종료 코드는 정상 0, 장치가 없거나 드라이버가 없으면 1, 두 번째 스레드가 없으면 2다. */
static int pair_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    bus = kw_dev_find("spmi0");
    if (bus == NULL || !kw_dev_is_ready(bus))
        return 1;
    if (kw_thread_create(&second, "second", second_main, NULL, second_stack, sizeof second_stack, 8, KW_AFFINITY_ANY) != KW_OK)
        return 2;
    use(0, DRVMOD_ONE_LEAVES);
    return kw_thread_join(&second, KW_FOREVER);     /* its stack is in this program, which is gone when main() returns
                                                     * 스택은 이 프로그램 안에 있으며 main()이 복귀하면 프로그램이 사라진다 */
}
KW_APP("pair", 1, pair_main, 768, 8);
