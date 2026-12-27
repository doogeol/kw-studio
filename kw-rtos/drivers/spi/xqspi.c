/* Driver of the MODEL SPI controller "kw,placeholder-qspi" (xqspi.h): the hardware runs a whole command of a memory chip.
 * Long data phases go by DMA if the devicetree names a channel, the rest by a loop over the FIFO. The lock of the bus, held by
 * the class core around the operations, guards everything but the interrupt cause.
 * 모의 SPI 컨트롤러 "kw,placeholder-qspi"(xqspi.h)의 드라이버다. 하드웨어가 메모리 칩 명령 전체를 실행한다. devicetree에
 * 채널이 있으면 긴 데이터 단계를 DMA로 처리하고 나머지는 FIFO 루프로 처리한다. 클래스 코어가 각 연산 전후로 잡는 버스 락이
 * 인터럽트 원인을 제외한 모든 것을 보호한다. */
#include <kw/drivers/clock.h>
#include "spi/xqspi.h"

/* ---- interrupt ------------------------------------------------------------------------------------
 * 인터럽트 */
/* The one cause that is used: a FIFO access that could not be served while DMA runs (burst and threshold apart, wrong request
 * line). It wakes the thread at once instead of at the time-out. ERR stays set, so that the command cannot end with KW_OK;
 * the end of the failed command clears it under the same lock, so no handler of this command reaches the next one.
 * 쓰는 인터럽트 원인은 하나다. DMA 실행 중 버스트와 임계값이 다르거나 요청선이 잘못돼 처리할 수 없는 FIFO 접근이다. 시간
 * 초과를 기다리지 않고 스레드를 즉시 깨운다. ERR를 유지해 명령이 KW_OK로 끝나지 않게 한다. 실패한 명령의 끝에서 같은 락을 잡고
 * ERR를 지우므로 이 명령의 핸들러가 다음 명령까지 이어지지 않는다. */
static int xqspi_isr(const struct kw_device *dev)
{
#if XQSPI_ANY_DMA
    const uintptr_t base = ((const struct xqspi_cfg *)dev->cfg)->res.base;
    struct xqspi_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int hit;

    if (d->on == 0u) {          /* the lines go off behind suspend(): an entry that began before finds a block without a clock
                                 * suspend() 뒤에 선을 끄므로 그전에 진입한 핸들러가 클록 없는 블록을 볼 수 있다. */
        kw_drv_spin_unlock(&d->lock, key);
        return 1;
    }
    hit = (kw_reg_read32(base + XQSPI_STATUS) & XQSPI_STATUS_ERR) != 0u;
    if (hit) {
        kw_reg_write32(base + XQSPI_CTRL, d->ctrl & ~XQSPI_CTRL_ERRIE);     /* the line falls / 인터럽트 선이 내려간다. */
        kw_drv_wake(&d->dma.wait);
    }
    kw_drv_spin_unlock(&d->lock, key);
    return hit;
#else
    (void)dev;                                                  /* no cause is ever enabled / 활성화되는 인터럽트 원인이 없다. */
    return 0;
#endif
}

#if XQSPI_ANY_DMA
/* What a wait polls where no interrupt can come.
 * 인터럽트가 올 수 없을 때 대기 중 폴링할 대상 */
static int xqspi_service(const struct kw_device *dev)
{
    const struct xqspi_data *d = dev->data;
    int n = kw_dma_poll(d->dma.dma);

    return xqspi_isr(dev) | n;
}
#endif

/* ---- configuration --------------------------------------------------------------------------------
 * 설정 */
/* Programs cfg, which is not in force. No command runs. The chip select of a flash is refused before anything changes.
 * 현재 설정과 다른 cfg를 적용한다. 실행 중인 명령은 없다. 플래시 선택선이면 변경 전에 거부한다. */
static __attribute__((noinline)) int xqspi_new_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;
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
    ctrl = XQSPI_CTRL_EN | (XQSPI_ANY_DMA ? XQSPI_CTRL_ERRIE : 0u) | (cfg->mode != KW_SPI_MODE_0 ? XQSPI_CTRL_MODE3 : 0u) |
           KW_FIELD_PREP(XQSPI_CTRL_CS, cfg->cs);
    r = KW_SPI_ISSUE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XQSPI_CTRL_CS, ctrl));
    if (r != KW_OK)
        return r;
    d->ctrl = ctrl;
    d->byte_us = 100u + 16000000u / sck;                        /* 100 us and the time of two bytes
                                                                 * 100 us와 두 바이트의 전송 시간 */
    kw_reg_write32(x->res.base + XQSPI_CLKDIV, div - 1u);
    kw_reg_write32(x->res.base + XQSPI_CTRL, d->ctrl);
    return KW_OK;
}

static int xqspi_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    struct xqspi_data *d = dev->data;

    if (!kw_spi_cfg_is_new(&d->bus, cfg))
        return KW_OK;
    return xqspi_new_setup(dev, cfg);
}

/* ---- operations -----------------------------------------------------------------------------------
 * 연산 */
/* Only memory chips sit on this bus.
 * 이 버스에는 메모리 칩만 연결된다. */
static int xqspi_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    (void)dev; (void)cfg; (void)bufs; (void)n;
    return KW_ENOTSUP;
}

static int xqspi_mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct xqspi_cfg *x = dev->cfg;
    const uintptr_t base = x->res.base;
    struct xqspi_data *d = dev->data;
    /* Lines of address and data as the fields of CMD; both flags of a phase set make 3, which no controller has.
     * CMD 필드로 나타낸 주소선과 데이터 선의 수. 한 단계의 플래그를 둘 다 켜면 어떤 컨트롤러에도 없는 3이 된다. */
    uint32_t a = op->flags & 3u, l = ((uint32_t)op->flags >> 2) & 3u, out = op->flags & KW_SPI_MEM_OUT;
    uint32_t go, limit, len = op->len, k, bit;
    const uint8_t *tx = out != 0u ? op->data : NULL;
    uint8_t *rx = out != 0u ? NULL : op->data;
#if XQSPI_ANY_DMA
    struct kw_spi_dma_job j;
    uint32_t n, key;
#endif
    int r;

    if (cfg->bits != 8u || cfg->cs >= x->num_cs || (cfg->mode != KW_SPI_MODE_0 && cfg->mode != KW_SPI_MODE_3) ||
        a == 3u || l == 3u || a > d->lines || l > d->lines || op->dummy > KW_FIELD_MAX(XQSPI_CMD_DUMMY) ||
        (op->addr_len != 0u && op->addr_len != 3u && op->addr_len != 4u))
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    r = KW_SPI_HELD(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
    if (r == KW_OK)
        r = xqspi_setup(dev, cfg);
    if (r == KW_OK)
        r = KW_SPI_ISSUE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XQSPI_CTRL_CS, d->ctrl)); /* as the hardware has it
             * 하드웨어에 들어가는 형식 */
    if (r != KW_OK)
        return r;
    limit = d->byte_us * (d->depth + 16u);                      /* of every poll: a full FIFO, and the up to 71 clocks before the
                                                                 * first data byte
                                                                 * 각 폴링에서 FIFO 전체와 첫 데이터 바이트 전의 최대 71클록을
                                                                 * 고려한다. */
    kw_reg_write32(base + XQSPI_STATUS, XQSPI_STATUS_DONE | XQSPI_STATUS_ERR);
    kw_reg_write32(base + XQSPI_ADDR, op->addr);
    kw_reg_write32(base + XQSPI_LEN, len);
    go = XQSPI_CMD_GO | op->opcode | KW_FIELD_PREP(XQSPI_CMD_ADDRLEN, op->addr_len != 0u ? op->addr_len - 2u : 0u) |
         KW_FIELD_PREP(XQSPI_CMD_ALINES, a) | KW_FIELD_PREP(XQSPI_CMD_DLINES, l) | (out != 0u ? XQSPI_CMD_DIROUT : 0u) |
         KW_FIELD_PREP(XQSPI_CMD_DUMMY, op->dummy);
#if XQSPI_ANY_DMA
    j.tx = tx;
    j.rx = rx;
    j.len = len;
    j.reg = (uint32_t)base + XQSPI_DATA;
    j.sides = out != 0u ? KW_SPI_DMA_TX : KW_SPI_DMA_RX;
    while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {         /* the channel runs before the command starts
                                                                 * 명령을 시작하기 전에 채널이 실행된다. */
        kw_reg_write32(base + XQSPI_FIFOCFG, KW_FIELD_PREP(XQSPI_FIFOCFG_THR, d->dma.burst) | XQSPI_FIFOCFG_DMAEN);
        if (go != 0u)
            kw_reg_write32(base + XQSPI_CMD, go);
        go = 0u;                                                /* later pieces: the command runs, its clock was pausing
                                                                 * 이후 조각에서는 명령이 실행 중이고 클록만 멈춰 있었다. */
        /* 1 ms and twice the time on the wire.
         * 1 ms에 실제 선로 전송 시간의 두 배를 더한다. */
        r = kw_drv_wait(&d->dma.wait, dev, xqspi_service, 1000u + n * (d->byte_us - 99u));
        kw_reg_write32(base + XQSPI_FIFOCFG, 0u);
        r = kw_spi_dma_end(&d->dma, &j, r);
        if (r != KW_OK)
            goto fail;
    }
    tx = j.tx;                                                  /* the tail, or everything / 남은 끝부분 또는 전체 */
    rx = j.rx;
    len = j.len;
#endif
    if (go != 0u)
        kw_reg_write32(base + XQSPI_CMD, go);
    bit = out != 0u ? XQSPI_STATUS_TXNF : XQSPI_STATUS_RXNE;
    while (len != 0u) {
        k = KW_FIELD_GET(XQSPI_STATUS_LVL, kw_reg_read32(base + XQSPI_STATUS));
        if (out != 0u)
            k = d->depth - k;                                   /* a dead bus reads as ones and gives a large number: the loop
                                                                 * ends at len, the poll of DONE finds the fault
                                                                 * 응답 없는 버스는 모든 비트가 1로 읽혀 큰 수가 나온다. 루프는
                                                                 * len에서 끝나며 DONE을 폴링할 때 장애를 발견한다. */
        if (k == 0u) {
            r = kw_reg_poll32(base + XQSPI_STATUS, bit, bit, limit);
            if (r != KW_OK)
                goto fail;
            continue;
        }
        if (k > len)
            k = len;
        len -= k;
        if (out != 0u) {
            while (k-- != 0u)
                kw_reg_write32(base + XQSPI_DATA, *tx++);
        } else {
            while (k-- != 0u)
                *rx++ = (uint8_t)kw_reg_read32(base + XQSPI_DATA);
        }
    }
    /* The end on the wire. With ERR set the result is never KW_OK.
     * 선로에서 실제 전송이 끝난 시점. ERR가 켜져 있으면 결과는 절대 KW_OK가 아니다. */
    r = kw_reg_poll32(base + XQSPI_STATUS, XQSPI_STATUS_DONE | XQSPI_STATUS_ERR, XQSPI_STATUS_DONE, limit);
    if (r == KW_OK)
        return KW_OK;
fail:
#if XQSPI_ANY_DMA
    key = kw_drv_spin_lock(&d->lock);
#endif
    kw_reg_write32(base + XQSPI_CMD, XQSPI_CMD_ABORT);          /* chip select released, FIFO empty
                                                                 * 칩 선택선을 놓고 FIFO를 비웠다. */
#if XQSPI_ANY_DMA
    kw_reg_write32(base + XQSPI_STATUS, XQSPI_STATUS_ERR);
    kw_reg_write32(base + XQSPI_CTRL, d->ctrl);                 /* the handler may have switched ERRIE off
                                                                 * 핸들러가 ERRIE를 껐을 수 있다. */
    kw_drv_spin_unlock(&d->lock, key);
#endif
    return r;
}

/* ---- life cycle -----------------------------------------------------------------------------------
 * 수명 주기 */
static void xqspi_off(const struct kw_device *dev)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;

#if XQSPI_ANY_DMA
    uint32_t key;
#endif

    if (d->on == 0u)
        return;
#if XQSPI_ANY_DMA
    key = kw_drv_spin_lock(&d->lock);
#endif
    kw_reg_write32(x->res.base + XQSPI_CTRL, 0u);
    d->on = 0u;
#if XQSPI_ANY_DMA
    kw_drv_spin_unlock(&d->lock, key);
#endif
    (void)kw_clk_disable(&x->res.clk);
}

static int xqspi_resume(const struct kw_device *dev)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;
    uint32_t caps;
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&x->res.clk);
    d->on = r == KW_OK;
    if (r != KW_OK)
        return r;
    kw_reg_write32(x->res.base + XQSPI_CTRL, 0u);
    kw_reg_write32(x->res.base + XQSPI_CMD, XQSPI_CMD_ABORT);
    kw_reg_write32(x->res.base + XQSPI_FIFOCFG, 0u);
    caps = kw_reg_read32(x->res.base + XQSPI_CAPS);
    d->depth = (uint8_t)KW_FIELD_GET(XQSPI_CAPS_DEPTH, caps);
    d->lines = (uint8_t)KW_FIELD_GET(XQSPI_CAPS_LINES, caps);
    kw_spi_cfg_forget(&d->bus);
    if (d->depth < 4u || d->depth > 32u) {                      /* no such controller answers here
                                                                 * 여기서는 해당 컨트롤러가 응답하지 않는다. */
        xqspi_off(dev);
        return KW_EIO;
    }
    return KW_OK;
}

static int xqspi_probe(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, ((const struct xqspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_spi_bus_init(dev);
    r = xqspi_resume(dev);
#if XQSPI_ANY_DMA
    if (r == KW_OK) {
        const struct xqspi_cfg *x = dev->cfg;
        struct xqspi_data *d = dev->data;
        uint32_t chan = x->dma_chan | (uint32_t)x->dma_req << 8;            /* one channel for both directions
             * 한 채널로 양방향 처리 */

        r = kw_spi_dma_init(&d->dma, x->dma, chan, chan, d->depth, x->dma_min);
        if (r != KW_OK)
            xqspi_off(dev);
    }
#endif
    return r;
}

static int xqspi_suspend(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, ((const struct xqspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_STOP);

    if (r == KW_OK)
        r = kw_spi_bus_lock(dev);                               /* waits for the running command / 실행 중인 명령을 기다린다. */
    if (r != KW_OK)
        return r;
    xqspi_off(dev);                                             /* it is off already after a resume that failed
                                                                 * resume이 실패했다면 이미 꺼져 있다. */
    kw_spi_bus_unlock(dev);
    return KW_OK;
}

static void xqspi_remove(const struct kw_device *dev)
{
    if (xqspi_suspend(dev) != KW_OK)
        return;
#if XQSPI_ANY_DMA
    kw_spi_dma_exit(&((struct xqspi_data *)dev->data)->dma);    /* no transfer runs or can start any more
                                                                 * 전송 중이 아니며 더 이상 시작할 수 없다. */
#endif
}

const struct kw_spi_ops xqspi_api = { .transfer = xqspi_transfer, .mem = xqspi_mem };

const struct kw_driver kw_drv_xqspi = {
    .isr = xqspi_isr, .probe = xqspi_probe, .remove = xqspi_remove, .suspend = xqspi_suspend, .resume = xqspi_resume,
    .api = &xqspi_api,
};
