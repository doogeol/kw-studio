/* Driver of the APB UART of Arm's Cortex-M System Design Kit (registers: cmsdk_uart.h). 8 data bits, no parity, 1 stop bit,
 * no flow control: the block has nothing else.
 *
 * Two things differ from what the class describes, and are made up for here:
 *   - A request is raised by an EVENT, the transmit buffer becoming free or a byte arriving, and stays until it is cleared.
 *     Switching the transmit interrupt on while the buffer is free raises none, so tx_irq() starts the ring itself. A byte
 *     that waits when the receive interrupt goes on raises none either, so rx_irq() asks for a run of the handler, and the
 *     handler looks at the receive buffer as well as at the requests.
 *   - Receive and transmit have a line each. One run of the handler serves what it finds, for both lines.
 * Arm Cortex-M System Design Kit의 APB UART 드라이버(레지스터는 cmsdk_uart.h). 이 블록은 데이터 8비트, 패리티 없음, 정지 비트
 * 1개, 흐름 제어 없음만 지원한다. 클래스 설명과 다른 두 가지를 여기서 보완한다. 송신 버퍼가 비거나 바이트가 도착하는 이벤트가
 * 요청을 올리며 지울 때까지 유지된다. 이미 빈 버퍼에서 송신 인터럽트를 켜면 요청이 발생하지 않으므로 tx_irq()가 직접 링 전송을
 * 시작한다. 수신 인터럽트를 켤 때 대기 중인 바이트도 요청을 올리지 않으므로 rx_irq()가 핸들러 실행을 요청한다. 핸들러는 요청과
 * 수신 버퍼를 모두 확인한다. 또 수신과 송신에 각각 인터럽트 선이 있다. 핸들러는 한 번 실행할 때 두 선에서 확인한 일을 모두
 * 처리한다. */
#include "serial/cmsdk_uart.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/cmsdk_uart.h>
#include <kw/kw.h>

#define FRAME_BITS 10u                      /* start, 8 data, stop / 시작 비트, 데이터 8비트, 정지 비트 */

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct cmsdk_uart_cfg *)dev->cfg)->res.base; }

/* ---- operations of the class: the port lock is held ------------------------------------------------
 * 클래스 연산. 포트 락을 잡은 상태다. */
static uint32_t cmsdk_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    struct cmsdk_uart_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t n;

    for (n = 0; n < len && (kw_reg_read32(base + CMSDK_UART_STATE) & CMSDK_UART_ST_TXFULL) == 0u; n++)
        kw_reg_write32(base + CMSDK_UART_DATA, buf[n]);
    if (n != 0u && d->port.panic == 0u)     /* the output of a fault asks the kernel for nothing
                                             * 폴트 출력은 커널에 아무것도 요청하지 않는다. */
        d->written = (uint32_t)kw_tick_get();
    return n;
}

static uint32_t cmsdk_uart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uintptr_t base = base_of(dev);
    uint32_t n = 0, lost = 0, st;

    while (n < len && lost == 0u && ((st = kw_reg_read32(base + CMSDK_UART_STATE)) & CMSDK_UART_ST_RXFULL) != 0u) {
        lost = st & CMSDK_UART_ST_RXOVR;    /* the byte that waits has taken the place of an older one
                                             * 현재 대기 중인 바이트가 이전 바이트를 덮어썼다. */
        if (lost != 0u)
            kw_reg_write32(base + CMSDK_UART_STATE, CMSDK_UART_ST_RXOVR);
        buf[n++] = (uint8_t)kw_reg_read32(base + CMSDK_UART_DATA);
    }
    *status = lost != 0u ? KW_UART_RX_OVERRUN : 0u;
    return n;
}

static int cmsdk_uart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t rate, div, got, irqs;

    if (c->data_bits != 8u || c->parity != KW_UART_PARITY_NONE || c->stop_bits != 1u || c->flow != KW_UART_FLOW_NONE)
        return KW_ENOTSUP;
    if (c->baud == 0u)
        return KW_EINVAL;
    rate = kw_clk_get_rate(&cfg->res.clk);
    div = (rate + c->baud / 2u) / c->baud;  /* to nearest; no overflow for clocks below 2^31 Hz
                                             * 가장 가까운 값으로 반올림한다. 클록이 2^31 Hz 미만이면 오버플로가 없다. */
    if (div < CMSDK_UART_BAUDDIV_MIN || div > CMSDK_UART_BAUDDIV_MAX)
        return KW_EINVAL;
    got = rate / div;
    if ((got > c->baud ? got - c->baud : c->baud - got) > c->baud / 100u * 3u)
        return KW_EINVAL;

    irqs = kw_reg_read32(base + CMSDK_UART_CTRL) & (CMSDK_UART_CTRL_TXIE | CMSDK_UART_CTRL_RXIE);
    kw_reg_write32(base + CMSDK_UART_CTRL, 0u);
    kw_reg_write32(base + CMSDK_UART_BAUDDIV, div);
    kw_reg_write32(base + CMSDK_UART_CTRL, CMSDK_UART_CTRL_TXEN | CMSDK_UART_CTRL_RXEN | irqs);
    return KW_OK;
}

static void irq_switch(const struct kw_device *dev, uint32_t enable, uint32_t request, int on)
{
    uintptr_t base = base_of(dev);

    kw_reg_update32(base + CMSDK_UART_CTRL, enable, on ? enable : 0u);
    if (!on)
        kw_reg_write32(base + CMSDK_UART_INT, request);
}

static void cmsdk_uart_rx_irq(const struct kw_device *dev, int on)
{
    irq_switch(dev, CMSDK_UART_CTRL_RXIE, CMSDK_UART_INT_RX, on);
    if (on && (kw_reg_read32(base_of(dev) + CMSDK_UART_STATE) & CMSDK_UART_ST_RXFULL) != 0u)
        kw_serial_rx_start(dev);            /* it came before the interrupt was on: no request
                                             * 인터럽트를 켜기 전에 도착해 요청이 없다. */
}

static void cmsdk_uart_tx_irq(const struct kw_device *dev, int on)
{
    irq_switch(dev, CMSDK_UART_CTRL_TXIE, CMSDK_UART_INT_TX, on);
    if (on)
        kw_serial_tx_start(dev);            /* a free buffer raises no request: the first bytes go from here
                                             * 빈 버퍼는 요청을 올리지 않으므로 여기서 첫 바이트들을 보낸다. */
}

/* The block does not show when its shift register is empty. The last byte has waited for one frame at most and needs one
 * itself: with a free buffer, two frames after it was written nothing is left.
 * 이 블록은 시프트 레지스터가 비는 시점을 알려 주지 않는다. 마지막 바이트가 최대 한 프레임 기다리고 자체 전송에 한 프레임이
 * 필요하다. 따라서 버퍼가 비어 있고 기록 후 두 프레임이 지나면 남은 데이터가 없다. */
static int cmsdk_uart_tx_idle(const struct kw_device *dev)
{
    const struct cmsdk_uart_data *d = dev->data;

    return (kw_reg_read32(base_of(dev) + CMSDK_UART_STATE) & CMSDK_UART_ST_TXFULL) == 0u &&
           (uint32_t)kw_tick_get() - d->written > 2u * FRAME_BITS * KW_CFG_TICK_HZ / d->port.cfg.baud + 1u;
}

/* ---- interrupt -------------------------------------------------------------------------------------
 * 인터럽트 */
static int cmsdk_uart_isr(const struct kw_device *dev)
{
    struct cmsdk_uart_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t st = kw_reg_read32(base + CMSDK_UART_INT) & (CMSDK_UART_INT_TX | CMSDK_UART_INT_RX);
    int rx, work;

    kw_reg_write32(base + CMSDK_UART_INT, st);      /* first: an event from here on raises the request again
                                                     * 먼저 지운다. 이후 발생하는 이벤트는 요청을 다시 올린다. */
    rx = (st & CMSDK_UART_INT_RX) != 0u ||          /* or a byte without a request, see rx_irq(). With RXIE off it is not
                                                     * 요청이 없는 바이트도 본다(rx_irq() 참고). RXIE가 꺼져 있으면 */
         ((kw_reg_read32(base + CMSDK_UART_CTRL) & CMSDK_UART_CTRL_RXIE) != 0u &&       /* for the handler
              * 핸들러가 처리할 대상이 아니다. */
          (kw_reg_read32(base + CMSDK_UART_STATE) & CMSDK_UART_ST_RXFULL) != 0u);
    work = st != 0u || rx || d->owed != 0u; /* without `owed` the driver core would take a busy port for a storm
                                             * `owed`가 없으면 드라이버 코어가 바쁜 포트를 인터럽트 폭주로 오인한다. */
    d->owed = rx && (st & CMSDK_UART_INT_TX) != 0u;
    if (rx)
        kw_serial_rx_service(dev);
    if ((st & CMSDK_UART_INT_TX) != 0u)
        kw_serial_tx_service(dev);
    return work;
}

/* Milliseconds that suspend and remove give the last bytes: what tx_idle() asks for at the baud rate in force, two frames
 * and two ticks, and the ticks that have begun already.
 * suspend와 remove가 마지막 바이트에 주는 시간(ms). 현재 전송 속도에서 tx_idle()이 요구하는 두 프레임과 두 틱에 이미 시작한
 * 틱을 더한다. */
static uint32_t idle_limit_ms(const struct kw_device *dev)
{
    const struct cmsdk_uart_data *d = dev->data;

    return 2u * FRAME_BITS * 1000u / d->port.cfg.baud + 4000u / KW_CFG_TICK_HZ + 2u;
}

/* ---- life cycle ------------------------------------------------------------------------------------
 * 수명 주기 */
static void cmsdk_uart_off(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;

    kw_reg_write32(cfg->res.base + CMSDK_UART_CTRL, 0u);
    kw_reg_write32(cfg->res.base + CMSDK_UART_INT, CMSDK_UART_INT_ALL);
    (void)kw_clk_disable(&cfg->res.clk);
    d->on = 0;
}

static int cmsdk_uart_probe(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;
    struct kw_uart_config c = {
        .baud = cfg->baud, .data_bits = 8, .parity = KW_UART_PARITY_NONE, .stop_bits = 1, .flow = KW_UART_FLOW_NONE,
    };
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_init(dev, &c);
    if (r < 0)
        cmsdk_uart_off(dev);
    return r;
}

static int cmsdk_uart_resume(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_resume(dev);
    if (r < 0)
        cmsdk_uart_off(dev);
    return r;
}

static int cmsdk_uart_suspend(const struct kw_device *dev)
{
    struct cmsdk_uart_data *d = dev->data;
    uint32_t i, limit;

    if (d->on == 0u)                        /* off already: remove() after a resume() that failed
                                             * 이미 꺼져 있다. resume() 실패 후의 remove()다. */
        return KW_OK;
    kw_serial_port_stop(dev);
    limit = idle_limit_ms(dev);
    for (i = 0; i < limit && !cmsdk_uart_tx_idle(dev); i++)
        kw_drv_sleep(1000);                 /* the last bytes; a line that stands still must not keep the system awake
                                             * 마지막 바이트를 기다린다. 멈춘 선 때문에 시스템이 계속 깨어 있으면 안 된다. */
    cmsdk_uart_off(dev);
    return KW_OK;
}

static void cmsdk_uart_remove(const struct kw_device *dev) { (void)cmsdk_uart_suspend(dev); }

const struct kw_serial_ops cmsdk_uart_api = {
    .fifo_fill = cmsdk_uart_fifo_fill, .fifo_read = cmsdk_uart_fifo_read, .configure = cmsdk_uart_configure,
    .rx_irq = cmsdk_uart_rx_irq, .tx_irq = cmsdk_uart_tx_irq, .tx_idle = cmsdk_uart_tx_idle,
};

const struct kw_driver kw_drv_cmsdk_uart = {
    .isr = cmsdk_uart_isr, .probe = cmsdk_uart_probe, .remove = cmsdk_uart_remove, .suspend = cmsdk_uart_suspend,
    .resume = cmsdk_uart_resume, .api = &cmsdk_uart_api,
};
