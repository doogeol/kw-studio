/* The emulated consoles share a FIFO interface. Only kw,qemu-console has an interrupt mask.
 * 가상 콘솔은 FIFO 인터페이스를 공유한다. kw,qemu-console에만 인터럽트 마스크가 있다. */
#include "serial/kw_emu_console.h"
#include <kw/dtcfg/kw_emu_console.h>
#include <kw/dtcfg/kw_qemu_console.h>

/* Both bindings put the resource first. / 두 바인딩 모두 리소스가 첫 멤버다. */
static uintptr_t base_of(const struct kw_device *dev) { return ((const struct kw_res *)dev->cfg)->base; }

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

static void qemu_rx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + EMU_CONSOLE_IRQ_MASK, EMU_CONSOLE_ST_RXNE, on ? EMU_CONSOLE_ST_RXNE : 0u);
}

static void qemu_tx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + EMU_CONSOLE_IRQ_MASK, EMU_CONSOLE_ST_TXNF, on ? EMU_CONSOLE_ST_TXNF : 0u);
}

static int qemu_tx_idle(const struct kw_device *dev) { (void)dev; return 1; }

static int qemu_console_isr(const struct kw_device *dev)
{
    uintptr_t base = base_of(dev);
    uint32_t pending = kw_reg_read32(base + EMU_CONSOLE_STATUS) & kw_reg_read32(base + EMU_CONSOLE_IRQ_MASK);

    if (pending & EMU_CONSOLE_ST_RXNE)
        kw_serial_rx_service(dev);
    if (pending & EMU_CONSOLE_ST_TXNF)
        kw_serial_tx_service(dev);
    return pending != 0u;
}

const struct kw_serial_ops kw_qemu_console_api = {
    .fifo_fill = emu_fifo_fill, .fifo_read = emu_fifo_read, .configure = emu_configure,
    .rx_irq = qemu_rx_irq, .tx_irq = qemu_tx_irq, .tx_idle = qemu_tx_idle,
};

const struct kw_driver kw_drv_kw_qemu_console = {
    .isr = qemu_console_isr, .probe = emu_probe, .remove = emu_remove, .suspend = emu_suspend, .resume = emu_resume,
    .api = &kw_qemu_console_api,
};
