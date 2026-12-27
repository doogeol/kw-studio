/* Driver of the console of scripts/kwemu, "kw,emu-console" (registers: kw_emu_console.h). It has no interrupt, so the class
 * core polls: a reader looks once per tick, a writer never waits. The settings of a
 * line mean nothing here: any that keep a byte a byte are accepted.
 * scripts/kwemu의 "kw,emu-console" 콘솔 드라이버(레지스터는 kw_emu_console.h). 인터럽트가 없어 클래스 코어가 폴링한다. 읽기는
 * 한 틱마다 확인하고 쓰기는 기다리지 않는다. 회선 설정은 의미가 없어 한 바이트가 그대로 한 바이트로 유지되는 설정이면 모두
 * 받는다. */
#include "serial/kw_emu_console.h"
#include <kw/dtcfg/kw_emu_console.h>

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct kw_emu_console_cfg *)dev->cfg)->res.base; }

static uint32_t emu_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    uintptr_t base = base_of(dev);
    uint32_t n;

    for (n = 0; n < len; n++)
        kw_reg_write32(base + EMU_CONSOLE_DATA, buf[n]);
    return n;
}

static uint32_t emu_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uintptr_t base = base_of(dev);
    uint32_t n = 0;

    while (n < len && (kw_reg_read32(base + EMU_CONSOLE_STATUS) & EMU_CONSOLE_ST_RXNE) != 0u)
        buf[n++] = (uint8_t)kw_reg_read32(base + EMU_CONSOLE_RXDATA);
    *status = 0;
    return n;
}

static int emu_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    (void)dev;
    if (c->baud == 0u)
        return KW_EINVAL;
    return c->data_bits == 8u && c->flow == KW_UART_FLOW_NONE ? KW_OK : KW_ENOTSUP;
}

static int emu_probe(const struct kw_device *dev)
{
    const struct kw_uart_config c = { .baud = 115200, .data_bits = 8, .parity = KW_UART_PARITY_NONE, .stop_bits = 1,
                                      .flow = KW_UART_FLOW_NONE };

    return kw_serial_port_init(dev, &c);
}

static int emu_resume(const struct kw_device *dev) { return kw_serial_port_resume(dev); }

static int emu_suspend(const struct kw_device *dev)
{
    kw_serial_port_stop(dev);
    return KW_OK;
}

static void emu_remove(const struct kw_device *dev) { kw_serial_port_stop(dev); }

const struct kw_serial_ops kw_emu_console_api = {
    .fifo_fill = emu_fifo_fill, .fifo_read = emu_fifo_read, .configure = emu_configure,
};

const struct kw_driver kw_drv_kw_emu_console = {
    .probe = emu_probe, .remove = emu_remove, .suspend = emu_suspend, .resume = emu_resume, .api = &kw_emu_console_api,
};
