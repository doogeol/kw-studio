/* Host test: two drivers of one class. The base board has one port; the derived board adds a second one of another kind in
 * its devicetree and nothing else. The same C files for both: the table hangs on the device, so every port reaches its own
 * driver, and the driver of a kind that the board does not have is not in the image.
 * 한 클래스의 두 드라이버를 호스트 테스트한다. 기반 보드는 포트 하나가 있고 파생 보드는 devicetree에 다른 종류의 두 번째
 * 포트만 추가한다. 두 보드가 같은 C 파일을 쓴다. 표가 장치에 연결되어 각 포트가 자체 드라이버에 도달하고 보드에 없는 종류의
 * 드라이버는 이미지에 포함되지 않는다. */
#include <stdio.h>
#include <string.h>
#include <kw/kw.h>
#include <kw/class.h>
#include "../core/regtest.h"
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "ports.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* The application, which knows names and the class.
 * 이름과 클래스를 아는 애플리케이션 */
static int ask(const char *name)
{
    const struct kw_device *dev = kw_dev_find_class(name, KW_CLASS_TEST);

    return dev == NULL ? KW_ENOENT : kw_test_run(dev, 0, 0);
}

static void interrupt(uint32_t line)
{
    kw_sim_irq_raise(line);
    kw_sim_time_advance(1);
}

int main(void)
{
    uint32_t i, ports = 0;

    kw_sim_bus_reset();
    kw_stub_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        ports += kw_dev_class[i] == KW_CLASS_TEST && kw_dev_is_ready(kw_devices[i]) && kw_devices[i]->api == kw_devices[i]->drv->api;
    CHECK(ports == KW_DT_CLASS_TEST);
    /* the port of the base board: the same answer on both boards, by name and by the constant of the image
     * 기반 보드의 포트는 두 보드에서 이름이나 이미지 상수로 찾아도 같은 답을 준다. */
    CHECK(ask("port0") == 103 && kw_test_run(KW_DT_ALIAS_PORT0, 0, 0) == 103);
    interrupt(KW_DT_P0_IRQ);
    CHECK(ptnear_interrupts == 1);
#if KW_DT_CLASS_TEST > 1
    CHECK(ask("port1") == 205 && kw_test_run(KW_DT_ALIAS_PORT1, 0, 0) == 205);
    CHECK(KW_DT_ALIAS_PORT0->api != KW_DT_ALIAS_PORT1->api && ask("port0") == 103);
    interrupt(KW_DT_P1_IRQ);
    CHECK(ptnear_interrupts == 1 && ptfar_interrupts == 1);
    interrupt(KW_DT_P0_IRQ);
    CHECK(ptnear_interrupts == 2 && ptfar_interrupts == 1);
#else
    CHECK(ask("port1") == KW_ENOENT);
#endif
    CHECK(kw_irq_spurious == 0 && kw_sim_violations == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
