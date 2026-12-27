/* Driver of the USART of the STM32F2 (registers: stm32_usart.h) as an asynchronous port: 8 data bits, parity, 1 or 2 stop bits.
 * No flow control: the block has it, but the pins are a matter of the board.
 *
 * Both requests are levels, SR against CR1, so an interrupt that goes on finds what waits already. One buffer of one byte for
 * each direction. The block reports an overrun at the byte BEFORE the gap, and may do so with no byte at all, when the next
 * byte has come between the two reads of the last one: that report is kept for the byte that follows.
 * STM32F2의 USART를 비동기 포트로 쓰는 드라이버다(레지스터는 stm32_usart.h). 데이터 8비트, 패리티, 정지 비트 1개 또는 2개를
 * 지원한다. 블록은 흐름 제어를 지원하지만 핀은 보드에 따라 달라 여기서는 쓰지 않는다. 송수신 요청은 모두 SR 상태와 CR1의
 * 활성화 비트로 결정되는 레벨 신호다. 인터럽트를 켜면 이미 대기 중인 요청도 바로 감지한다. 송수신 버퍼는 각각 1바이트다.
 * 블록은 유실 직전 바이트와 함께 오버런을 보고한다. 직전 바이트를 가져오는 두 번의 읽기 사이에 다음 바이트가 도착하면 수신
 * 바이트 없이 오버런만 보고할 수도 있다. 이때는 오버런을 기록해 뒀다가 다음 수신 바이트와 함께 보고한다. */
#include "serial/stm32_usart.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/stm32_usart.h>
#include <kw/kw.h>

#define RX_ANY   (STM32_USART_SR_RXNE | STM32_USART_SR_ORE)
#define IRQ_BITS (STM32_USART_CR1_RXNEIE | STM32_USART_CR1_TXEIE)
#define FRAME_BITS_MAX 12u                  /* start, 8 data, parity, 2 stop / 시작 비트, 데이터 8비트, 패리티, 정지 비트 2개 */

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct stm32_usart_cfg *)dev->cfg)->res.base; }

/* ---- operations of the class: the port lock is held ------------------------------------------------
 * 클래스 연산. 포트 락을 잡은 상태다. */
static uint32_t stm32_usart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    uintptr_t base = base_of(dev);
    uint32_t n;

    for (n = 0; n < len && (kw_reg_read32(base + STM32_USART_SR) & STM32_USART_SR_TXE) != 0u; n++)
        kw_reg_write32(base + STM32_USART_DR, buf[n]);      /* behind a read of SR: TC goes off
                                                             * SR을 읽은 뒤에 쓰므로 TC가 지워진다. */
    return n;
}

static uint32_t stm32_usart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    struct stm32_usart_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t n = 0, flags = 0, st, c;

    while (n < len && flags == 0u && ((st = kw_reg_read32(base + STM32_USART_SR)) & RX_ANY) != 0u) {
        c = kw_reg_read32(base + STM32_USART_DR) & 0xFFu;   /* clears RXNE and the errors that st has
                                                             * RXNE와 st에 표시된 오류를 지운다. */
        if ((st & STM32_USART_SR_RXNE) == 0u) {             /* an overrun alone: DR still has the byte that was read before
                                                             * 오버런만 발생했다. DR에는 앞서 읽은 바이트가 그대로 있다. */
            d->lost = 1;
            continue;
        }
        if ((st & STM32_USART_SR_ORE) != 0u || d->lost != 0u)
            flags = KW_UART_RX_OVERRUN;
        d->lost = 0;
        if ((st & STM32_USART_SR_FE) != 0u)
            flags |= c == 0u ? KW_UART_RX_BREAK : KW_UART_RX_FRAME;
        else if ((st & STM32_USART_SR_PE) != 0u)
            flags |= KW_UART_RX_PARITY;
        buf[n++] = (uint8_t)c;
    }
    *status = flags;
    return n;
}

static int stm32_usart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    const struct stm32_usart_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t rate, div, got, cr1 = STM32_USART_CR1_UE | STM32_USART_CR1_TE | STM32_USART_CR1_RE;

    if (c->data_bits != 8u || c->flow != KW_UART_FLOW_NONE)
        return KW_ENOTSUP;
    if (c->baud == 0u)
        return KW_EINVAL;
    rate = kw_clk_get_rate(&cfg->res.clk);
    div = (rate + c->baud / 2u) / c->baud;  /* to nearest; no overflow for clocks below 2^31 Hz
                                             * 가장 가까운 값으로 반올림한다. 클록이 2^31 Hz 미만이면 오버플로가 없다. */
    if (div < STM32_USART_BRR_MIN || div > STM32_USART_BRR_MAX)
        return KW_EINVAL;
    got = rate / div;
    if ((got > c->baud ? got - c->baud : c->baud - got) > c->baud / 100u * 3u)
        return KW_EINVAL;

    if (c->parity != KW_UART_PARITY_NONE)
        cr1 |= STM32_USART_CR1_M | STM32_USART_CR1_PCE | (c->parity == KW_UART_PARITY_ODD ? STM32_USART_CR1_PS : 0u);
    cr1 |= kw_reg_read32(base + STM32_USART_CR1) & IRQ_BITS;
    kw_reg_write32(base + STM32_USART_CR1, 0u);
    kw_reg_write32(base + STM32_USART_BRR, div);
    kw_reg_write32(base + STM32_USART_CR2, c->stop_bits == 2u ? STM32_USART_CR2_STOP_2 : 0u);
    kw_reg_write32(base + STM32_USART_CR3, 0u);
    kw_reg_write32(base + STM32_USART_CR1, cr1);
    return KW_OK;
}

static void stm32_usart_rx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + STM32_USART_CR1, STM32_USART_CR1_RXNEIE, on ? STM32_USART_CR1_RXNEIE : 0u);
}

static void stm32_usart_tx_irq(const struct kw_device *dev, int on)
{
    kw_reg_update32(base_of(dev) + STM32_USART_CR1, STM32_USART_CR1_TXEIE, on ? STM32_USART_CR1_TXEIE : 0u);
}

static int stm32_usart_tx_idle(const struct kw_device *dev)
{
    return (kw_reg_read32(base_of(dev) + STM32_USART_SR) & STM32_USART_SR_TC) != 0u;
}

/* ---- interrupt -------------------------------------------------------------------------------------
 * 인터럽트 */
/* Takes no lock and moves no byte: the class core does both, and looks at the bits again.
 * 여기서는 락을 잡거나 바이트를 옮기지 않는다. 클래스 코어가 둘 다 처리하고 비트도 다시 확인한다. */
static int stm32_usart_isr(const struct kw_device *dev)
{
    uintptr_t base = base_of(dev);
    uint32_t cr1 = kw_reg_read32(base + STM32_USART_CR1);
    uint32_t st = kw_reg_read32(base + STM32_USART_SR);
    int work = 0;

    if ((cr1 & STM32_USART_CR1_RXNEIE) != 0u && (st & RX_ANY) != 0u) {
        kw_serial_rx_service(dev);
        work = 1;
    }
    if ((cr1 & STM32_USART_CR1_TXEIE) != 0u && (st & STM32_USART_SR_TXE) != 0u) {
        kw_serial_tx_service(dev);
        work = 1;
    }
    return work;
}

/* ---- life cycle ------------------------------------------------------------------------------------
 * 수명 주기 */
static void stm32_usart_off(const struct kw_device *dev)
{
    const struct stm32_usart_cfg *cfg = dev->cfg;
    struct stm32_usart_data *d = dev->data;

    kw_reg_write32(cfg->res.base + STM32_USART_CR1, 0u);
    (void)kw_clk_disable(&cfg->res.clk);
    d->on = 0;
}

static int stm32_usart_probe(const struct kw_device *dev)
{
    const struct stm32_usart_cfg *cfg = dev->cfg;
    struct stm32_usart_data *d = dev->data;
    struct kw_uart_config c = {
        .baud = cfg->baud, .data_bits = 8, .parity = KW_UART_PARITY_NONE, .stop_bits = 1, .flow = KW_UART_FLOW_NONE,
    };
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_init(dev, &c);
    if (r < 0)
        stm32_usart_off(dev);
    return r;
}

static int stm32_usart_resume(const struct kw_device *dev)
{
    const struct stm32_usart_cfg *cfg = dev->cfg;
    struct stm32_usart_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_resume(dev);
    if (r < 0)
        stm32_usart_off(dev);
    return r;
}

static int stm32_usart_suspend(const struct kw_device *dev)
{
    struct stm32_usart_data *d = dev->data;
    uint32_t i, limit;

    if (d->on == 0u)                        /* off already: remove() after a resume() that failed
                                             * 이미 꺼져 있다. resume() 실패 후의 remove()다. */
        return KW_OK;
    kw_serial_port_stop(dev);
    limit = 2u * FRAME_BITS_MAX * 1000u / d->port.cfg.baud + 2u;    /* ms for the byte in DR and the one on the wire
         * DR의 바이트와 회선에서 전송 중인 바이트의 송신 시간(ms) */
    for (i = 0; i < limit && !stm32_usart_tx_idle(dev); i++)
        kw_drv_sleep(1000);                 /* a line that stands still must not keep the system awake
                                             * 회선이 멈춰도 시스템이 계속 깨어 있어서는 안 된다. */
    stm32_usart_off(dev);
    return KW_OK;
}

static void stm32_usart_remove(const struct kw_device *dev) { (void)stm32_usart_suspend(dev); }

const struct kw_serial_ops stm32_usart_api = {
    .fifo_fill = stm32_usart_fifo_fill, .fifo_read = stm32_usart_fifo_read, .configure = stm32_usart_configure,
    .rx_irq = stm32_usart_rx_irq, .tx_irq = stm32_usart_tx_irq, .tx_idle = stm32_usart_tx_idle,
};

const struct kw_driver kw_drv_stm32_usart = {
    .isr = stm32_usart_isr, .probe = stm32_usart_probe, .remove = stm32_usart_remove, .suspend = stm32_usart_suspend,
    .resume = stm32_usart_resume, .api = &stm32_usart_api,
};
