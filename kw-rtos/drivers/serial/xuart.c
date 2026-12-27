/* Driver of the MODEL UART "kw,placeholder-uart" (registers: xuart.h). It moves bytes between a buffer and the FIFOs; the
 * lock, the rings and the callback are those of the class core.
 * 모의 UART "kw,placeholder-uart" 드라이버(레지스터는 xuart.h). 버퍼와 FIFO 사이에서 바이트를 옮긴다. 락, 링과 콜백은 클래스
 * 코어가 관리한다. */
#include "serial/xuart.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xuart.h>

/* The status bits of a received byte stand in DATA in the order of KW_UART_RX_*.
 * 수신 바이트의 상태 비트가 DATA에 KW_UART_RX_* 순서로 들어 있다. */
#define RX_STATUS(data) (((data) >> 8) & 0xFu)
_Static_assert(RX_STATUS(XUART_DATA_FE) == KW_UART_RX_FRAME && RX_STATUS(XUART_DATA_PE) == KW_UART_RX_PARITY &&
               RX_STATUS(XUART_DATA_BRK) == KW_UART_RX_BREAK && RX_STATUS(XUART_DATA_OE) == KW_UART_RX_OVERRUN, "bits of DATA");

#define IDLE_POLLS 100u                     /* milliseconds that suspend and remove give the last bytes
                                             * suspend와 remove가 마지막 바이트에 주는 시간(ms) */

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct xuart_cfg *)dev->cfg)->res.base; }

/* ---- operations of the class: the port lock is held ------------------------------------------------
 * 클래스 연산. 포트 락을 잡은 상태다. */
static uint32_t xuart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    uintptr_t base = base_of(dev);
    uint32_t n;

    for (n = 0; n < len && (kw_reg_read32(base + XUART_STATUS) & XUART_ST_TXNF) != 0u; n++)
        kw_reg_write32(base + XUART_DATA, buf[n]);
    return n;
}

static uint32_t xuart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uintptr_t base = base_of(dev);
    uint32_t n = 0, st = 0, v;

    while (n < len && st == 0u && (kw_reg_read32(base + XUART_STATUS) & XUART_ST_RXNE) != 0u) {
        v = kw_reg_read32(base + XUART_DATA);
        buf[n++] = (uint8_t)v;
        st = RX_STATUS(v);
    }
    *status = st;
    return n;
}

static int xuart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    const struct xuart_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t ctrl, rate, div, got;

    if (c->data_bits < 5u || c->data_bits > 8u || c->parity > KW_UART_PARITY_EVEN || c->stop_bits < 1u || c->stop_bits > 2u ||
        c->flow > KW_UART_FLOW_RTSCTS)
        return KW_ENOTSUP;
    if (c->baud == 0u)
        return KW_EINVAL;
    rate = kw_clk_get_rate(&cfg->res.clk);
    div = (rate + c->baud / 2u) / c->baud;      /* to nearest; no overflow for clocks below 2^31 Hz
                                                 * 가장 가까운 값으로 반올림한다. 클록이 2^31 Hz 미만이면 오버플로가 없다. */
    if (div == 0u || div > XUART_BAUDDIV_MAX)
        return KW_EINVAL;
    got = rate / div;
    if ((got > c->baud ? got - c->baud : c->baud - got) > c->baud / 100u * 3u)
        return KW_EINVAL;

    ctrl = XUART_CTRL_EN | KW_FIELD_PREP(XUART_CTRL_BITS, c->data_bits - 5u);
    if (c->parity != KW_UART_PARITY_NONE)
        ctrl |= c->parity == KW_UART_PARITY_ODD ? XUART_CTRL_PAREN | XUART_CTRL_PARODD : XUART_CTRL_PAREN;
    if (c->stop_bits == 2u)
        ctrl |= XUART_CTRL_STOP2;
    if (c->flow != KW_UART_FLOW_NONE)
        ctrl |= XUART_CTRL_FLOW;
    ctrl |= kw_reg_read32(base + XUART_CTRL) & (XUART_CTRL_RXIE | XUART_CTRL_TXIE);
    kw_reg_write32(base + XUART_CTRL, 0u);
    kw_reg_write32(base + XUART_BAUDDIV, div);
    kw_reg_write32(base + XUART_CTRL, ctrl);
    if ((cfg->flags & XUART_F_ERR_TX_STALL) != 0u)
        kw_reg_write32(base + XUART_BAUDDIV, div);      /* the transmitter of this revision starts only now
                                                         * 이 리비전의 송신기는 이 시점에야 시작한다. */
    return KW_OK;
}

static void xuart_rx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + XUART_CTRL, XUART_CTRL_RXIE, on ? XUART_CTRL_RXIE : 0u);
}

static void xuart_tx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + XUART_CTRL, XUART_CTRL_TXIE, on ? XUART_CTRL_TXIE : 0u);
}

static int xuart_tx_idle(const struct kw_device *dev)
{
    return (kw_reg_read32(base_of(dev) + XUART_STATUS) & XUART_ST_TXIDLE) != 0u;
}

/* ---- interrupt -------------------------------------------------------------------------------------
 * 인터럽트 */
/* Takes no lock and moves no byte: the class core does both. The two bits that decide are read again there.
 * 락을 잡거나 바이트를 옮기지 않는다. 둘 다 클래스 코어가 하며 판단에 쓰는 두 비트도 거기서 다시 읽는다. */
static int xuart_isr(const struct kw_device *dev)
{
    uintptr_t base = base_of(dev);
    uint32_t ctrl = kw_reg_read32(base + XUART_CTRL);
    uint32_t st = kw_reg_read32(base + XUART_STATUS);
    int work = 0;

    if ((ctrl & XUART_CTRL_RXIE) != 0u && (st & XUART_ST_RXNE) != 0u) {
        kw_serial_rx_service(dev);
        work = 1;
    }
    if ((ctrl & XUART_CTRL_TXIE) != 0u && (st & XUART_ST_TXNF) != 0u) {
        kw_serial_tx_service(dev);
        work = 1;
    }
    return work;
}

/* ---- life cycle ------------------------------------------------------------------------------------
 * 수명 주기 */
static void xuart_off(const struct kw_device *dev)
{
    const struct xuart_cfg *cfg = dev->cfg;
    struct xuart_data *d = dev->data;

    kw_reg_write32(cfg->res.base + XUART_CTRL, 0u);
    (void)kw_clk_disable(&cfg->res.clk);
    d->on = 0;
}

static int xuart_probe(const struct kw_device *dev)
{
    const struct xuart_cfg *cfg = dev->cfg;
    struct xuart_data *d = dev->data;
    struct kw_uart_config c = {
        .baud = cfg->baud, .data_bits = 8, .parity = KW_UART_PARITY_NONE, .stop_bits = 1,
        .flow = (cfg->flags & XUART_F_FLOW) != 0u ? KW_UART_FLOW_RTSCTS : KW_UART_FLOW_NONE,
    };
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_init(dev, &c);
    if (r < 0)
        xuart_off(dev);
    return r;
}

static int xuart_resume(const struct kw_device *dev)
{
    const struct xuart_cfg *cfg = dev->cfg;
    struct xuart_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_resume(dev);
    if (r < 0)
        xuart_off(dev);
    return r;
}

static int xuart_suspend(const struct kw_device *dev)
{
    struct xuart_data *d = dev->data;
    uint32_t i;

    if (d->on == 0u)                        /* off already: remove() after a resume() that failed
                                             * 이미 꺼져 있다. resume() 실패 후의 remove()다. */
        return KW_OK;
    kw_serial_port_stop(dev);
    for (i = 0; i < IDLE_POLLS && !xuart_tx_idle(dev); i++)
        kw_drv_sleep(1000);                 /* the last bytes leave; a line that is held by flow control keeps them
                                             * 마지막 바이트들이 나간다. 흐름 제어로 선로가 멈췄다면 남는다. */
    xuart_off(dev);
    return KW_OK;
}

static void xuart_remove(const struct kw_device *dev) { (void)xuart_suspend(dev); }

const struct kw_serial_ops xuart_api = {
    .fifo_fill = xuart_fifo_fill, .fifo_read = xuart_fifo_read, .configure = xuart_configure,
    .rx_irq = xuart_rx_irq, .tx_irq = xuart_tx_irq, .tx_idle = xuart_tx_idle,
};

const struct kw_driver kw_drv_xuart = {
    .isr = xuart_isr, .probe = xuart_probe, .remove = xuart_remove, .suspend = xuart_suspend, .resume = xuart_resume,
    .api = &xuart_api,
};
