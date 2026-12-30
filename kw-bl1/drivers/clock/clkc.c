/* kw-bl1: driver "clkc", class clock, for a PLACEHOLDER clock controller: PLL set-up. The real IP is unknown, the registers are
 * invented: control at 0 (bit 0 PLL on, bit 1 CPU runs from the PLL), status at 4 (bit 0 locked). In the build only when the
 * board names the controller as kw,clock; the target is kw,pll-hz of its node.
 * kw-bl1의 clock 클래스 드라이버 "clkc"가 가상 클록 컨트롤러의 PLL을 설정한다. 실제 IP는 알려지지 않아 레지스터를 가정했다.
 * 오프셋 0은 제어(비트 0은 PLL 켜기, 비트 1은 PLL로 CPU 구동), 4는 상태(비트 0은 잠김)다. 보드가 컨트롤러를 kw,clock으로
 * 지정한 경우에만 빌드하며 목표값은 해당 노드의 kw,pll-hz다. */
#include <kw/driver.h>

enum { CONTROL = 0, STATUS = 4 };

_Static_assert(KW_DT_CLKC_PLL_HZ > 0, "a clock controller in use needs its target: kw,pll-hz");
_Static_assert(KW_DT_CLKC_PLL_HZ <= KW_DT_CLOCK_HZ, "kw,clock-hz is the highest clock: every bound is derived from it");

static int wait_lock(uint32_t base)
{
    uint32_t n = TMO(1);

    if (KW_DT_CLKC_ERRATUM_PLL_SLOW_LOCK)
        n = TMO(10);
    while (!(rd32(base + STATUS) & 1u)) {
        kw_wdt_feed();
        if (!--n)
            return -1;
    }
    return 0;
}

static uint32_t clkc_init(const struct kw_device *dev)
{
    const struct clkc_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, 1);
    if (wait_lock(c->base)) {
        wr32(c->base + CONTROL, 0);     /* no lock: the reset clock stays, every bound only gets longer
                                         * PLL이 잠기지 않으면 리셋 클록을 유지한다. 모든 시간 한도는 길어지기만 한다. */
        return 0;
    }
    wr32(c->base + CONTROL, 3);
    return KW_DT_CLKC_PLL_HZ;
}

const struct kw_clock_ops clkc_api = {
    .init = clkc_init,
};
