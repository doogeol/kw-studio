#include "devicetree_generated.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/puart.h>
#include <kw/dtcfg/uclk.h>
#include <kw/dtcfg/uhook.h>
#include <kw/reg.h>
#include "serial_test_drv.h"

/* ---- clocks ----------------------------------------------------------------------------------------
 * 클록 */
uint32_t uclk_on;
uint32_t uclk_hz[UCLK_CLOCKS] = { 8000000u, 8000000u, 8000000u, 1000000u };
static uint32_t users[UCLK_CLOCKS];

static int uclk_enable(const struct kw_device *dev, uint32_t id)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (users[id]++ == 0u)
        (void)__atomic_or_fetch(&uclk_on, 1u << id, __ATOMIC_SEQ_CST);
    return KW_OK;
}

static int uclk_disable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    if (users[id] == 0u)
        return KW_EINVAL;
    if (--users[id] == 0u)
        (void)__atomic_and_fetch(&uclk_on, ~(1u << id), __ATOMIC_SEQ_CST);
    return KW_OK;
}

static uint32_t uclk_get_rate(const struct kw_device *dev, uint32_t id) { (void)dev; return uclk_hz[id]; }

static int uclk_probe(const struct kw_device *dev)
{
    return (((const struct uclk_cfg *)dev->cfg)->flags & UCLK_F_BROKEN) != 0u ? KW_EIO : KW_OK;
}

const struct kw_clock_ops uclk_api = { .enable = uclk_enable, .disable = uclk_disable, .get_rate = uclk_get_rate };
const struct kw_driver kw_drv_uclk = { .probe = uclk_probe, .api = &uclk_api };

/* ---- a UART without interrupts ----------------------------------------------------------------------
 * 인터럽트가 없는 UART */
uint32_t puart_fills, puart_reads;

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct puart_cfg *)dev->cfg)->res.base; }

static uint32_t puart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    uint32_t n;

    puart_fills++;
    for (n = 0; n < len && (kw_reg_read32(base_of(dev) + 4u) & 2u) != 0u; n++)
        kw_reg_write32(base_of(dev), buf[n]);
    return n;
}

static uint32_t puart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uint32_t n = 0, v;

    puart_reads++;
    *status = 0;
    while (n < len && *status == 0u && (kw_reg_read32(base_of(dev) + 4u) & 1u) != 0u) {
        v = kw_reg_read32(base_of(dev));
        buf[n++] = (uint8_t)v;
        *status = v >> 8;
    }
    return n;
}

static int puart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    if (c->baud == 0u)
        return KW_EINVAL;
    kw_reg_write32(base_of(dev) + 8u, 0u);
    kw_reg_write32(base_of(dev) + 12u, 8000000u / c->baud);
    kw_reg_write32(base_of(dev) + 8u, 0x301u);
    return KW_OK;
}

static int puart_probe(const struct kw_device *dev)
{
    static const struct kw_uart_config c = { .baud = 1000000, .data_bits = 8, .stop_bits = 1 };

    return kw_serial_port_init(dev, &c);
}

static int puart_suspend(const struct kw_device *dev) { kw_serial_port_stop(dev); return KW_OK; }
static int puart_resume(const struct kw_device *dev) { return kw_serial_port_resume(dev); }

const struct kw_serial_ops puart_api = {
    .fifo_fill = puart_fifo_fill, .fifo_read = puart_fifo_read, .configure = puart_configure,
};
const struct kw_driver kw_drv_puart = {
    .probe = puart_probe, .suspend = puart_suspend, .resume = puart_resume, .api = &puart_api,
};

/* ---- a handler of the test ---------------------------------------------------------------------------
 * 테스트용 핸들러 */
void (*uhook_fn)(void);

static int uhook_isr(const struct kw_device *dev)
{
    (void)dev;
    if (uhook_fn != NULL)
        uhook_fn();
    return 1;
}

static int uhook_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }

const struct kw_driver kw_drv_uhook = { .isr = uhook_isr, .probe = uhook_probe };
