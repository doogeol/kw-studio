/* Driver of the MODEL SPI controller "kw,placeholder-spi" (xspi.h): words of 8 bits, long phases by DMA if the devicetree
 * names channels, the rest by a loop over the FIFOs. The lock of the bus, held by the class core around both operations, is
 * the only lock it needs.
 * 모의 SPI 컨트롤러 "kw,placeholder-spi"(xspi.h) 드라이버. 워드는 8비트다. devicetree에 채널을 지정하면 긴 단계는 DMA로,
 * 나머지는 FIFO 루프로 처리한다. 두 연산 모두 클래스 코어가 잡는 버스 락만 있으면 된다. */
#include <kw/drivers/clock.h>
#include <kw/kw_atomic.h>
#include "spi/xspi.h"

/* ---- configuration --------------------------------------------------------------------------------
 * 설정 */
/* Can this controller do what cfg asks for at all? Touches no register.
 * 컨트롤러가 cfg의 요구를 지원하는지 확인한다. 레지스터를 건드리지 않는다. */
static int xspi_can(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xspi_cfg *x = dev->cfg;

    if (cfg->bits != 8u || cfg->cs >= x->num_cs ||
        (cfg->mode & ~(uint32_t)(KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST)) != 0u)
        return KW_ENOTSUP;
    return KW_OK;
}

/* Programs cfg, which is not in force. Mode, polarity and the number of the chip select settle while the chip select is
 * released: a chip never sees a clock edge at the moment it is selected. The chip select of a flash is refused before anything
 * changes.
 * 현재 적용된 것과 다른 cfg를 설정한다. 칩 선택선을 놓은 동안 모드, 극성, 선택선 번호를 정해 칩이 선택되는 순간에는 클록
 * 에지가 보이지 않는다. 플래시 선택선은 변경 전에 거부한다. */
static __attribute__((noinline)) int xspi_new_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;
    uint32_t rate, half, div, sck = 0u, ctrl;
    int r;

    rate = kw_clk_get_rate(&x->res.clk);
    half = rate / 2u + (rate & 1u);
    div = cfg->hz >= half ? 1u : (half - 1u) / cfg->hz + 1u;    /* rate / (2 x div) <= hz, without overflow for any hz
                                                                 * 어떤 hz에도 오버플로 없이 rate / (2 x div) <= hz가 되게
                                                                 * 한다. */
    if (div <= 0x10000u)
        sck = rate / 2u / div;
    if (sck < 16u) {                                            /* no clock, slower than CLKDIV can make, or so slow that the
                                                                 * time limit of a piece by DMA does not fit 32 bits
                                                                 * 클록이 없거나 CLKDIV가 낼 수 있는 최저 속도보다 느리거나
                                                                 * 너무 느려 DMA 조각의 제한 시간이 32비트에 들어가지 않는다. */
        kw_spi_cfg_forget(&d->bus);
        return KW_EINVAL;
    }
    ctrl = XSPI_CTRL_EN | KW_FIELD_PREP(XSPI_CTRL_CS, cfg->cs);
    if ((cfg->mode & KW_SPI_CPHA) != 0u)
        ctrl |= XSPI_CTRL_CPHA;
    if ((cfg->mode & KW_SPI_CPOL) != 0u)
        ctrl |= XSPI_CTRL_CPOL;
    if ((cfg->mode & KW_SPI_LSB_FIRST) != 0u)
        ctrl |= XSPI_CTRL_LSBF;
    if ((cfg->mode & KW_SPI_CS_HIGH) != 0u)
        ctrl |= XSPI_CTRL_CSHIGH;
    r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, ctrl));
    if (r != KW_OK)
        return r;
    d->ctrl = ctrl;
    d->byte_us = 100u + 16000000u / sck;                        /* 100 us and the time of two bytes
                                                                 * 100 us와 두 바이트의 전송 시간 */
    kw_reg_write32(x->res.base + XSPI_CLKDIV, div - 1u);
    kw_reg_write32(x->res.base + XSPI_CTRL, ctrl);
    return KW_OK;
}

/* On Armv6-M with NOR, avoid another frame across the clock lookup. Otherwise share the check between the two callers.
 * NOR를 쓰는 Armv6-M에서는 클록 조회 중 스택 프레임이 하나 더 남지 않도록 한다. 다른 구성에서는 두 호출부가 코드를 공유한다. */
#if defined(__ARM_ARCH_6M__) && defined(XSPI_ANY_FLASH_CS) && XSPI_ANY_FLASH_CS
static inline __attribute__((always_inline))
#else
static
#endif
int xspi_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    struct xspi_data *d = dev->data;

    if (!kw_spi_cfg_is_new(&d->bus, cfg))
        return KW_OK;
    return xspi_new_setup(dev, cfg);
}

/* ---- one phase ------------------------------------------------------------------------------------
 * 한 단계 */
/* Moves one phase of the running chip-select cycle, asserting the chip select if it is the first. ctrl: the word whose
 * chip select has been checked, with LINES, DIROUT and RXDIS for this phase. It is not read again from the data of the
 * controller, where it may have changed since. tx NULL: FFh; rx NULL: what comes in is dropped.
 *
 * The clock runs as soon as there is something to send and never waits for the receiver, so the loop never has more bytes on
 * their way than the receive FIFO holds. A byte that was lost all the same is a missing byte: KW_ETIMEOUT, as when the
 * controller does not finish one.
 * 진행 중인 칩 선택 주기에서 한 단계를 전송한다. 첫 단계라면 칩을 선택한다. ctrl은 칩 선택선을 검사한 워드에 이 단계의 LINES,
 * DIROUT, RXDIS를 넣은 값이다. 그사이 달라졌을 수 있는 컨트롤러 데이터에서 다시 읽지 않는다. tx가 NULL이면 FFh를 보내며 rx가
 * NULL이면 받은 데이터를 버린다. 보낼 것이 생기는 즉시 클록이 돌고 수신기를 기다리지 않으므로 전송 중인 바이트가 수신 FIFO
 * 용량을 넘지 않게 반복한다. 그래도 바이트가 사라지면 컨트롤러가 한 바이트를 끝내지 못한 경우처럼 KW_ETIMEOUT이다. */
static int xspi_move(const struct kw_device *dev, uint32_t ctrl, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    const uintptr_t base = ((const struct xspi_cfg *)dev->cfg)->res.base;
    struct xspi_data *d = dev->data;
    uint32_t rxon, sent, got, st, k, room, bit;
#if XSPI_ANY_DMA
    struct kw_spi_dma_job j;
    uint32_t n;
#endif
    int r;

    if ((d->caps & XSPI_CAPS_RXDIS) == 0u)
        ctrl &= ~XSPI_CTRL_RXDIS;                               /* it receives and the bytes are dropped
                                                                 * 수신한 바이트는 버린다. */
    rxon = (ctrl & (XSPI_CTRL_RXDIS | XSPI_CTRL_DIROUT)) == 0u;
    /* Lines and direction change on an idle wire.
     * 선로가 유휴 상태일 때 선 수와 방향을 바꾼다. */
    r = kw_reg_poll32(base + XSPI_STATUS, XSPI_STATUS_BUSY, 0u, d->byte_us * d->depth);
    if (r != KW_OK)
        return r;
    kw_reg_write32(base + XSPI_CTRL, ctrl | XSPI_CTRL_CSON);
#if XSPI_ANY_DMA
    j.tx = tx;
    j.rx = rx;
    j.len = len;
    j.reg = (uint32_t)base + XSPI_DATA;
    j.sides = rxon != 0u ? KW_SPI_DMA_RX | KW_SPI_DMA_TX : KW_SPI_DMA_TX;
    while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {
        kw_reg_write32(base + XSPI_FIFOCFG, KW_FIELD_PREP(XSPI_FIFOCFG_RXTHR, d->dma.burst) | KW_FIELD_PREP(XSPI_FIFOCFG_TXTHR, d->dma.burst) |
                       XSPI_FIFOCFG_TXDMAEN | (rxon != 0u ? XSPI_FIFOCFG_RXDMAEN : 0u));
        /* 1 ms and twice the time on the wire. This controller has no interrupt line: those of the DMA controller wake.
         * 1 ms에 선로 전송 시간의 두 배를 더한다. 이 컨트롤러에는 인터럽트 선이 없어 DMA 컨트롤러의 인터럽트 선으로 깨운다. */
        r = kw_drv_wait(&d->dma.wait, d->dma.dma, kw_dma_poll, 1000u + n * (d->byte_us - 99u));
        kw_reg_write32(base + XSPI_FIFOCFG, 0u);
        r = kw_spi_dma_end(&d->dma, &j, r);
        if (r != KW_OK)
            return r;
    }
    tx = j.tx;                                                  /* the tail, or everything / 남은 끝부분 또는 전체 */
    rx = j.rx;
    len = j.len;
#endif
    sent = 0u;
    got = rxon != 0u ? 0u : len;
    bit = rxon != 0u ? XSPI_STATUS_RXVALID : XSPI_STATUS_TXNF;
    while (got < len || sent < len) {
        st = kw_reg_read32(base + XSPI_STATUS);
        k = rxon != 0u ? KW_FIELD_GET(XSPI_STATUS_RXLVL, st) : 0u;
        if (k > sent - got && rxon != 0u)
            k = sent - got;                                     /* a dead bus reads as ones: rx ends at len
                                                                 * 응답 없는 버스는 모든 비트가 1로 읽힌다. rx는 len에서
                                                                 * 끝낸다. */
        got += k;
        room = d->depth - (rxon != 0u ? sent - got : KW_FIELD_GET(XSPI_STATUS_TXLVL, st));
        if (room > len - sent)
            room = len - sent;
        if (k == 0u && room == 0u) {
            r = kw_reg_poll32(base + XSPI_STATUS, bit, bit, d->byte_us);
            if (r != KW_OK)
                return r;
            continue;
        }
        if (rx != NULL) {                                       /* four loops: the tests for NULL cost more in them
                                                                 * 루프 안에서 NULL을 검사하는 비용이 더 커서 네 루프로 나눈다. */
            while (k-- != 0u)
                *rx++ = (uint8_t)kw_reg_read32(base + XSPI_DATA);
        } else {
            while (k-- != 0u)
                (void)kw_reg_read32(base + XSPI_DATA);
        }
        sent += room;
        if (tx != NULL) {
            while (room-- != 0u)
                kw_reg_write32(base + XSPI_DATA, *tx++);
        } else {
            while (room-- != 0u)
                kw_reg_write32(base + XSPI_DATA, 0xFFu);
        }
    }
    return KW_OK;
}

/* Ends the chip-select cycle on every path: not before the last bit is on the wire; after an error with empty FIFOs. ctrl:
 * the word that has been checked.
 * 모든 경로에서 칩 선택 주기를 끝낸다. 마지막 비트가 선로에 나가기 전에는 끝내지 않으며 오류 뒤에는 FIFO를 비운다. ctrl은
 * 검사한 워드다. */
static int xspi_end(const struct kw_device *dev, uint32_t ctrl, int r)
{
    const uintptr_t base = ((const struct xspi_cfg *)dev->cfg)->res.base;
    const struct xspi_data *d = dev->data;

    if (r == KW_OK)
        r = kw_reg_poll32(base + XSPI_STATUS, XSPI_STATUS_BUSY, 0u, d->byte_us * d->depth);
    if (r != KW_OK) {
        kw_reg_write32(base + XSPI_CTRL, ctrl & ~XSPI_CTRL_EN);
        kw_reg_write32(base + XSPI_STATUS, XSPI_STATUS_RXOVR);
    }
    kw_reg_write32(base + XSPI_CTRL, ctrl);
    return r;
}

/* ---- operations -----------------------------------------------------------------------------------
 * 연산 */
static int xspi_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    const struct xspi_cfg *x = dev->cfg;
    const struct xspi_data *d = dev->data;
    uint32_t i, ctrl;
    int r = xspi_can(dev, cfg);

    if (r == KW_OK)
        r = KW_SPI_HELD(XSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
    if (r == KW_OK)
        r = xspi_setup(dev, cfg);
    if (r != KW_OK)
        return r;
    ctrl = d->ctrl;                                             /* what the hardware gets: read here and never again */
    kw_barrier();
    r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, ctrl));
    if (r != KW_OK)
        return r;
    for (i = 0u; i < n && r == KW_OK; i++)
        r = xspi_move(dev, bufs[i].rx == NULL ? ctrl | XSPI_CTRL_RXDIS : ctrl, bufs[i].tx, bufs[i].rx, bufs[i].len);
    return xspi_end(dev, ctrl, r);
}

#define XSPI_HDR 13u                        /* opcode, 4 address bytes, 8 dummy bytes: below the least kw,dma-min of 16
                                             * opcode와 주소 4바이트, 더미 8바이트를 합쳐도 kw,dma-min의 최솟값 16보다 작다. */

static int xspi_mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct xspi_cfg *x = dev->cfg;
    const struct xspi_data *d = dev->data;
    /* Lines of address and data as the field LINES; both flags of a phase set make 3, which no controller has.
     * 주소선과 데이터 선의 수를 LINES 필드로 나타낸다. 한 단계의 두 플래그를 모두 켜면 어떤 컨트롤러도 지원하지 않는 3이 된다. */
    uint32_t a = op->flags & 3u, l = ((uint32_t)op->flags >> 2) & 3u, most = d->caps & XSPI_CAPS_LINES;
    uint32_t bits = (uint32_t)op->dummy << a, n = 1u, i, ctrl;      /* dummy clocks are whole bytes of FFh on the lines of the address
         * 주소선에서 FFh를 온전한 바이트 단위로 보내 더미 클록을 만든다. */
    uint8_t h[XSPI_HDR];
    int r = xspi_can(dev, cfg);

    if (r != KW_OK || a == 3u || l == 3u || a > most || l > most || (bits & 7u) != 0u || bits > 64u ||
        (op->addr_len != 0u && op->addr_len != 3u && op->addr_len != 4u) || ((a | l) != 0u && (cfg->mode & KW_SPI_LSB_FIRST) != 0u))
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    r = KW_SPI_HELD(XSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
    if (r == KW_OK)
        r = xspi_setup(dev, cfg);
    if (r != KW_OK)
        return r;
    ctrl = d->ctrl;
    kw_barrier();
    r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, ctrl));
    if (r != KW_OK)
        return r;
    h[0] = op->opcode;
    for (i = op->addr_len; i-- != 0u;)
        h[n++] = (uint8_t)(op->addr >> (8u * i));
    for (i = bits / 8u; i-- != 0u;)
        h[n++] = 0xFFu;
    i = a == 0u ? n : 1u;                                       /* the opcode is on one line, the rest maybe on more
                                                                 * opcode는 한 선으로 보내고 나머지는 여러 선을 쓸 수 있다. */
    r = xspi_move(dev, ctrl | XSPI_CTRL_RXDIS, h, NULL, i);
    if (r == KW_OK && i != n)
        r = xspi_move(dev, ctrl | KW_FIELD_PREP(XSPI_CTRL_LINES, a) | XSPI_CTRL_DIROUT, h + 1, NULL, n - 1u);
    if (r == KW_OK && op->len != 0u) {
        if ((op->flags & KW_SPI_MEM_OUT) == 0u)
            r = xspi_move(dev, ctrl | KW_FIELD_PREP(XSPI_CTRL_LINES, l), NULL, op->data, op->len);
        else
            r = xspi_move(dev, ctrl | (l != 0u ? KW_FIELD_PREP(XSPI_CTRL_LINES, l) | XSPI_CTRL_DIROUT : XSPI_CTRL_RXDIS),
                          op->data, NULL, op->len);
    }
    return xspi_end(dev, ctrl, r);
}

/* ---- life cycle -----------------------------------------------------------------------------------
 * 수명 주기 */
static void xspi_off(const struct kw_device *dev)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;

    if (d->on == 0u)
        return;
    kw_reg_write32(x->res.base + XSPI_CTRL, 0u);
    (void)kw_clk_disable(&x->res.clk);
    d->on = 0u;
}

static int xspi_resume(const struct kw_device *dev)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;
    uint32_t caps;
    int r = KW_SPI_LIFE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&x->res.clk);
    d->on = r == KW_OK;
    if (r != KW_OK)
        return r;
    kw_reg_write32(x->res.base + XSPI_CTRL, 0u);
    kw_reg_write32(x->res.base + XSPI_FIFOCFG, 0u);
    caps = kw_reg_read32(x->res.base + XSPI_CAPS);
    d->depth = (uint8_t)KW_FIELD_GET(XSPI_CAPS_DEPTH, caps);
    d->caps = (uint8_t)(caps >> 8);
    kw_spi_cfg_forget(&d->bus);
    if (d->depth < 4u || d->depth > 32u) {                      /* no such controller answers here
                                                                 * 여기서는 해당 컨트롤러가 응답하지 않는다. */
        xspi_off(dev);
        return KW_EIO;
    }
    return KW_OK;
}

static int xspi_probe(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XSPI_ANY_FLASH_CS, dev, ((const struct xspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_spi_bus_init(dev);
    r = xspi_resume(dev);
#if XSPI_ANY_DMA
    if (r == KW_OK) {
        const struct xspi_cfg *x = dev->cfg;
        struct xspi_data *d = dev->data;

        r = kw_spi_dma_init(&d->dma, x->dma, x->dma_rx_chan | (uint32_t)x->dma_rx_req << 8,
                            x->dma_tx_chan | (uint32_t)x->dma_tx_req << 8, d->depth, x->dma_min);
        if (r != KW_OK)
            xspi_off(dev);
    }
#endif
    return r;
}

static int xspi_suspend(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XSPI_ANY_FLASH_CS, dev, ((const struct xspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_STOP);

    if (r == KW_OK)
        r = kw_spi_bus_lock(dev);                               /* waits for the running transfer / 실행 중인 전송을 기다린다. */
    if (r != KW_OK)
        return r;
    xspi_off(dev);                                              /* it is off already after a resume that failed
                                                                 * resume이 실패했다면 이미 꺼져 있다. */
    kw_spi_bus_unlock(dev);
    return KW_OK;
}

static void xspi_remove(const struct kw_device *dev)
{
    if (xspi_suspend(dev) != KW_OK)
        return;
#if XSPI_ANY_DMA
    kw_spi_dma_exit(&((struct xspi_data *)dev->data)->dma);     /* no transfer runs or can start any more
                                                                 * 전송 중이 아니며 더 이상 시작할 수 없다. */
#endif
}

const struct kw_spi_ops xspi_api = { .transfer = xspi_transfer, .mem = xspi_mem };

const struct kw_driver kw_drv_xspi = {
    .probe = xspi_probe, .remove = xspi_remove, .suspend = xspi_suspend, .resume = xspi_resume, .api = &xspi_api,
};
