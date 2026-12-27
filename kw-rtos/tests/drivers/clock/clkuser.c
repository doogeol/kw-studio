/* Driver of the test device "kw,sim-clkuser": see clkuser.h.
 * 테스트 장치 "kw,sim-clkuser"의 드라이버다. clkuser.h를 참조한다. */
#include "clkuser.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/clkuser.h>

int clkuser_on;
void (*clkuser_handler)(void);

static int clkuser_up(const struct kw_device *dev)
{
    return clkuser_on ? kw_clk_enable(&((const struct clkuser_cfg *)dev->cfg)->clk) : KW_OK;
}

static int clkuser_suspend(const struct kw_device *dev)
{
    return clkuser_on ? kw_clk_disable(&((const struct clkuser_cfg *)dev->cfg)->clk) : KW_OK;
}

static int clkuser_isr(const struct kw_device *dev)
{
    (void)dev;
    clkuser_handler();
    return 1;
}

const struct kw_driver kw_drv_clkuser = {
    .isr = clkuser_isr, .probe = clkuser_up, .suspend = clkuser_suspend, .resume = clkuser_up,
};
