/* Driver of the Synopsys DesignWare Mobile Storage Host Controller, "snps,dw-mshc", for one eMMC device. The words of a data
 * phase are moved by the interrupt handler, or by the internal DMA (KW_CFG_MMC_DMA). The controller sends no command of its
 * own: no auto-stop. */
#include <string.h>
#include <kw/drivers/clock.h>
#include <kw/guard.h>
#include <kw/dtcfg/dw_mshc.h>
#include "mmc/dw_mshc.h"
#include "mmc/dw_mshc_regs.h"
#include "mmc/mmc_owner.h"

#define DW_PH_IDLE  0u              /* no request */
#define DW_PH_CMD   1u              /* waiting for Command Done */
#define DW_PH_DATA  2u              /* waiting for the last word and Data Transfer Over */
#define DW_PH_DONE  3u              /* over; the thread cleans up */
#define DW_PH_OFF   4u              /* clocks may be gated before the core drains the interrupt line */

#define DW_ST_CLOCKS 1u             /* bits of dw_mshc_data.state */
#define DW_ST_MAPPED 2u

#define DW_RUN_WORDS 128u           /* most words per run of the handler: one block */
#define DW_RSP_US    10000u         /* the response: 64 card clocks, and the 80 clocks before the first command */

/* ---- one step ------------------------------------------------------------------------------------------------------- */
/* Waits up to 10 ms, in pieces that stay below the limit of a spinning wait. */
static int dw_poll(uintptr_t reg, uint32_t mask, uint32_t value)
{
    uint32_t i;

    for (i = 0; i < 10u; i++)
        if (kw_reg_poll32(reg, mask, value, 1000u) == KW_OK)
            return KW_OK;
    return KW_ETIMEOUT;
}

/* Hands a command word to the controller: the only place that sets the start bit. HLE is clear at entry. A command that the
 * controller drops, which HLE says whatever the start bit reads, is issued again. */
static int dw_issue(uintptr_t b, uint32_t cw)
{
    uint32_t i;
    int r;

    for (i = 0; i < 3u; i++) {
        kw_reg_write32(b + DW_CMD, cw);
        r = dw_poll(b + DW_CMD, DW_CMD_START, 0u);
        if ((kw_reg_read32(b + DW_RINTSTS) & DW_INT_HLE) != 0u)
            kw_reg_write32(b + DW_RINTSTS, DW_INT_HLE);
        else if (r == KW_OK)
            return KW_OK;
    }
    return KW_ETIMEOUT;
}

/* Makes the clock registers take effect. While the device holds DAT0 low, which is so only when a stuck device is identified
 * again, the command must not wait for the end of that. */
static int dw_clock_cmd(uintptr_t b)
{
    kw_reg_write32(b + DW_RINTSTS, DW_INT_HLE);
    return dw_issue(b, (kw_reg_read32(b + DW_STATUS) & DW_STATUS_BUSY) != 0u ? DW_CLOCK_CMD & ~DW_CMD_WAIT_PRV : DW_CLOCK_CMD);
}

/* ---- the internal DMA ------------------------------------------------------------------------------------------------ */
#if KW_CFG_MMC_DMA
/* Behind dw_mshc_hw_init(). The table of descriptors is mapped once and stays so while the device is suspended. */
static int dw_dma_setup(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    struct dw_mshc_data *d = dev->data;
    int r;

    if ((cfg->flags & DW_MSHC_F_INTERNAL_DMA) == 0u || (kw_reg_read32(cfg->res.base + DW_HCON) & DW_HCON_ADDR64) != 0u)
        return KW_OK;               /* the handler moves the words */
    if ((d->state & DW_ST_MAPPED) == 0u) {
        r = kw_dma_map(d->desc, sizeof(d->desc), KW_DMA_BIDIRECTIONAL, &d->desc_bus);
        if (r != KW_OK)
            return r;
        d->state |= DW_ST_MAPPED;
    }
    d->host.caps |= KW_MMC_CAP_DMA;
    d->host.max_blocks = DW_MSHC_DESCS * 4096u / KW_MMC_BLOCK;
    return KW_OK;
}

static void dw_dma_teardown(struct dw_mshc_data *d)
{
    if ((d->state & DW_ST_MAPPED) != 0u && d->host.stuck != KW_MMC_STUCK_LOOSE)
        kw_dma_unmap(d->desc, sizeof(d->desc), KW_DMA_BIDIRECTIONAL, d->desc_bus);
    d->state &= (uint8_t)~DW_ST_MAPPED;
}

static enum kw_dma_dir dw_dma_dir(const struct kw_mmc_req *req)
{
    return (req->flags & KW_MMC_DATA_READ) != 0u ? KW_DMA_FROM_DEVICE : KW_DMA_TO_DEVICE;
}

/* Gives the buffer of a request with data to the DMA: from here to a reset that the controller confirms the buffer is the
 * controller's. 0: it cannot have it (alignment, or no memory for a bus master), the handler moves the words. KW_EGUARD: the
 * descriptors are not those of the buffer, and the DMA was not started. Not a part of its caller, whose frame lies below the
 * handler of a polled request. */
__attribute__((noinline))
static int dw_dma_start(const struct kw_device *dev, const struct kw_mmc_req *req)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    struct dw_mshc_data *d = dev->data;
    const uint32_t size = req->blocks * KW_MMC_BLOCK;
    uint32_t left = size, at = 0u, i, des[4];

    if ((d->state & DW_ST_MAPPED) == 0u || kw_dma_map(req->buf, size, dw_dma_dir(req), &d->buf_bus) != KW_OK)
        return 0;
    kw_dma_sync_for_cpu(d->desc_bus, sizeof(d->desc), KW_DMA_BIDIRECTIONAL);
    for (i = 0; left != 0u; i++) {
        des[1] = left < 4096u ? left : 4096u;
        left -= des[1];
        des[0] = DW_DES0_OWN | (i == 0u ? DW_DES0_FS : 0u) | (left == 0u ? DW_DES0_LD : DW_DES0_CH | DW_DES0_DIC);
        des[2] = d->buf_bus + 4096u * i;
        des[3] = d->desc_bus + 16u * (i + 1u);
        /* Each piece has a descriptor of its own and begins where the last one ended; the last one ends with the buffer, below. */
        if (!KW_GUARD_CHECK(MMC_M3, i < DW_MSHC_DESCS && des[2] - d->buf_bus == at))
            break;
        at += des[1];
        memcpy(&d->desc[16u * i], des, sizeof(des));
    }
    kw_dma_sync_for_device(d->desc_bus, sizeof(d->desc), KW_DMA_BIDIRECTIONAL);
    if (!KW_GUARD_CHECK(MMC_M3, at == size)) {
        kw_dma_unmap(req->buf, size, dw_dma_dir(req), d->buf_bus);
        return kw_guard_trip(KW_GUARD_SITE_MMC_HOST, at, size);
    }
    kw_reg_write32(b + DW_IDSTS, DW_IDSTS_ALL);
    kw_reg_write32(b + DW_DBADDR, d->desc_bus);
    kw_reg_write32(b + DW_BMOD, DW_BMOD_DE | DW_BMOD_FB);
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN | DW_CTRL_IDMAC);
    return 1;
}

/* 1: the internal DMA was stopped by an error of the bus. No reset of the DMA brings it back, only that of the controller. */
static int dw_dma_halted(const struct kw_device *dev)
{
    return ((const struct dw_mshc_data *)dev->data)->dma != 0u &&
           (kw_reg_read32(((const struct dw_mshc_cfg *)dev->cfg)->res.base + DW_IDSTS) & DW_IDSTS_FBE) != 0u;
}

/* The DMA has stopped: at the end of the data, or by the reset that dw_cleanup() has seen confirmed. */
static void dw_dma_end(const struct kw_device *dev, const struct kw_mmc_req *req)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    struct dw_mshc_data *d = dev->data;

    if (d->dma == 0u)
        return;
    d->dma = 0u;
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN);
    kw_reg_write32(b + DW_BMOD, 0u);
    kw_dma_unmap(req->buf, req->blocks * KW_MMC_BLOCK, dw_dma_dir(req), d->buf_bus);
}

/* The internal DMA has not confirmed a stop: the clocks are off for good, and no register may be touched. */
static inline int dw_is_stuck(const struct kw_device *dev) { return ((const struct dw_mshc_data *)dev->data)->host.stuck != 0u; }
#else
static inline int dw_is_stuck(const struct kw_device *dev) { (void)dev; return 0; }
static inline int dw_dma_setup(const struct kw_device *dev) { (void)dev; return KW_OK; }
static inline void dw_dma_teardown(struct dw_mshc_data *d) { (void)d; }
static inline int dw_dma_start(const struct kw_device *dev, const struct kw_mmc_req *req)
{
    (void)dev; (void)req;
    return 0;
}
static inline int dw_dma_halted(const struct kw_device *dev) { (void)dev; return 0; }
static inline void dw_dma_end(const struct kw_device *dev, const struct kw_mmc_req *req) { (void)dev; (void)req; }
#endif

/* ---- controller ------------------------------------------------------------------------------------------------------- */
int dw_mshc_hw_init(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    const uintptr_t b = cfg->res.base;
    struct dw_mshc_data *d = dev->data;
    uint32_t v = kw_reg_read32(b + DW_VERID), half;
    int r;

    /* Nothing else of VERID is tested: its upper half is not the same in every part. */
    if (v == 0u || v == 0xFFFFFFFFu)
        return KW_ENODEV;
    if (KW_REG_FIELD_GET32(b + DW_HCON, DW_HCON_DATA_WIDTH) != 1u)
        return KW_ENOTSUP;
    if (kw_clk_get_rate(&cfg->clk_ciu) == 0u)
        return KW_EINVAL;
    d->data_off = cfg->data_addr != 0u ? cfg->data_addr : (v & 0xFFFFu) < DW_VERID_240A ? DW_DATA_OLD : DW_DATA_240A;
    d->fifo_depth = cfg->fifo_depth;

    kw_reg_write32(b + DW_PWREN, 1u);
    kw_drv_sleep(1000u);
    kw_reg_write32(b + DW_CTRL, DW_CTRL_RESETS);
    r = dw_poll(b + DW_CTRL, DW_CTRL_RESETS, 0u);
    if (r != KW_OK)
        return r;
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    kw_reg_write32(b + DW_INTMASK, 0u);
    kw_reg_write32(b + DW_TMOUT, 0xFFFFFFFFu);
    /* Half of the FIFO is the trigger in both directions; the burst of the internal DMA must divide it. */
    half = d->fifo_depth / 2u;
    kw_reg_write32(b + DW_FIFOTH, KW_FIELD_PREP(DW_FIFOTH_MSIZE, half % 8u == 0u ? 2u : 0u) |
                   KW_FIELD_PREP(DW_FIFOTH_RX_WMARK, half - 1u) | KW_FIELD_PREP(DW_FIFOTH_TX_WMARK, half));
    /* The reset has undone what an earlier clock command did: another one is needed, also to switch the clock off. */
    d->host.actual_hz = 0u;
    kw_reg_write32(b + DW_CLKENA, 0u);
    kw_reg_write32(b + DW_CLKSRC, 0u);
    r = dw_clock_cmd(b);
    if (r != KW_OK)
        return r;
    kw_reg_write32(b + DW_CTYPE, DW_CTYPE_1BIT);
    kw_reg_write32(b + DW_RST_N, 1u);
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN);        /* INTMASK is 0 while no request runs */
    return KW_OK;
}

/* Behind a request that failed: the controller idle, the FIFO empty, no cause pending. The handler is harmless here, since
 * everything is masked. The device is left as it is. Thread, no spinlock held.
 * KW_OK: the internal DMA has stopped. KW_ETIMEOUT: nothing says so. */
static int dw_cleanup(const struct kw_device *dev)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    const int halted = dw_dma_halted(dev);
#if KW_CFG_MMC_DMA
    uint32_t v;
    int r;

    kw_reg_write32(b + DW_BMOD, 0u);                    /* with bit 25 of CTRL below: off by its own switches, then the resets */
#endif
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN | DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET);
    /* An error of the response may be visible before the command has ended. Its Command Done has to come before the causes
     * are cleared below: later it would end the next request. */
    if (dw_poll(b + DW_CTRL, DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET, 0u) != KW_OK ||
        dw_poll(b + DW_STATUS, DW_STATUS_CMD_FSM, 0u) != KW_OK ||
        halted || (kw_reg_read32(b + DW_STATUS) & DW_STATUS_FSM_BUSY) != 0u || (kw_reg_read32(b + DW_CMD) & DW_CMD_START) != 0u) {
        /* Still at work, or a command that was never taken. The registers survive this reset, the clock does not. */
        kw_reg_write32(b + DW_CTRL, DW_CTRL_RESETS);
        (void)dw_poll(b + DW_CTRL, DW_CTRL_RESETS, 0u);
        kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN);
        (void)dw_clock_cmd(b);
    }
#if KW_CFG_MMC_DMA
    kw_reg_write32(b + DW_BMOD, DW_BMOD_SWR);
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    r = dw_poll(b + DW_BMOD, DW_BMOD_SWR | DW_BMOD_DE, 0u);
    if ((kw_reg_read32(b + DW_CTRL) & (DW_CTRL_RESETS | DW_CTRL_IDMAC)) != 0u)
        r = KW_ETIMEOUT;
    /* Stopped is what a controller says that still answers: one without a clock reads 0 everywhere, reset bits included. So
     * the register that is never 0 comes last. */
    v = kw_reg_read32(b + DW_VERID);
    return v + 1u > 1u ? r : KW_ETIMEOUT;               /* neither 0 nor all ones */
#else
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    return KW_OK;
#endif
}

/* The start bit is clear, or is made so. Left over from a clock setting that failed it would lock the registers, and the next
 * command would go out with an old argument. */
static int dw_ready(const struct kw_device *dev)
{
    const uintptr_t cmd = ((const struct dw_mshc_cfg *)dev->cfg)->res.base + DW_CMD;

    if ((kw_reg_read32(cmd) & DW_CMD_START) == 0u)
        return KW_OK;
    (void)dw_cleanup(dev);                              /* no request, no buffer */
    return (kw_reg_read32(cmd) & DW_CMD_START) == 0u ? KW_OK : KW_ETIMEOUT;
}

/* ---- interrupt handler, also the polling routine of kw_drv_wait() ----------------------------------------------------- */
/* Moves up to one block of words, as many as the FIFO has, or has room for. */
static uint32_t dw_move(uintptr_t b, struct dw_mshc_data *d, int is_read)
{
    uint32_t n = KW_REG_FIELD_GET32(b + DW_STATUS, DW_STATUS_FIFO_COUNT);

    if (!is_read)
        n = d->fifo_depth - n;
    if (n > d->words)
        n = d->words;
    if (n > DW_RUN_WORDS)
        n = DW_RUN_WORDS;
    if (is_read)
        kw_reg_read_rep32(b + d->data_off, d->buf, n);
    else
        kw_reg_write_rep32(b + d->data_off, d->buf, n);
    d->buf += 4u * n;
    d->words -= n;
    if (d->words == 0u)
        kw_reg_write32(b + DW_INTMASK, DW_INT_DMA);     /* TXDR stays high while the device is busy: it would storm */
    return n;
}

static uint32_t dw_errors(uint32_t st)
{
    uint32_t err = 0u;

    if ((st & DW_INT_RTO) != 0u)
        err |= KW_MMC_ERR_RSP_TIMEOUT;
    if ((st & DW_INT_RCRC) != 0u)
        err |= KW_MMC_ERR_RSP_CRC;
    if ((st & DW_INT_RE) != 0u)
        err |= KW_MMC_ERR_RSP_BAD;
    if ((st & DW_INT_HLE) != 0u)
        err |= KW_MMC_ERR_HOST;
    if ((st & DW_INT_DCRC) != 0u)
        err |= KW_MMC_ERR_DATA_CRC;
    if ((st & DW_INT_DRTO) != 0u)
        err |= KW_MMC_ERR_DATA_TIMEOUT;
    if ((st & (DW_INT_SBE | DW_INT_EBE)) != 0u)
        err |= KW_MMC_ERR_DATA_END;
    if ((st & DW_INT_FRUN) != 0u)
        err |= KW_MMC_ERR_FIFO;
    return err;
}

static int dw_mshc_isr(const struct kw_device *dev)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    struct dw_mshc_data *d = dev->data;
    const uint32_t key = kw_drv_spin_lock(&d->host.irq_lock);
    struct kw_mmc_req *req = d->req;
    uint32_t st, i, n = 0u, err;

    if (d->phase == DW_PH_OFF) {
        kw_drv_spin_unlock(&d->host.irq_lock, key);
        return 0;
    }
    st = kw_reg_read32(b + DW_MINTSTS);

    if (st == 0u || req == NULL) {
        if (st != 0u) {
            kw_reg_write32(b + DW_INTMASK, 0u);         /* a level of the FIFO would come back at once */
            kw_reg_write32(b + DW_RINTSTS, st);
        }
        kw_drv_spin_unlock(&d->host.irq_lock, key);
        return st != 0u;
    }
    /* Events: exactly what was read. RXDR and TXDR follow a level and are cleared behind their service; DTO stays pending
     * until the last word of a read has left the FIFO, so that it calls this handler again. */
    kw_reg_write32(b + DW_RINTSTS, st & ~(DW_INT_RXDR | DW_INT_TXDR | DW_INT_DTO));

    /* The errors count whenever they are seen: that of a response may come before its Command Done. */
    err = dw_errors(st & DW_INT_CMD_ERR);
    if ((st & DW_INT_CD) != 0u && d->phase == DW_PH_CMD && err == 0u) {
        for (i = 0; i < ((req->flags & KW_MMC_RSP_136) != 0u ? 4u : 1u); i++)
            req->resp[i] = kw_reg_read32(b + DW_RESP(i));
        d->phase = d->words != 0u || d->dma != 0u ? DW_PH_DATA : DW_PH_DONE;
        if (d->words != 0u)
            kw_reg_write32(b + DW_INTMASK, DW_INT_PIO);
    }
    err |= dw_errors(st & DW_INT_DATA_ERR);
    if (err == 0u && d->phase == DW_PH_DATA) {
        const int is_read = (req->flags & KW_MMC_DATA_READ) != 0u;

        if (d->words != 0u)
            n = dw_move(b, d, is_read);                 /* whatever the cause was */
        if ((st & DW_INT_DTO) != 0u) {
            if (d->words == 0u)
                d->phase = DW_PH_DONE;
            else if (n == 0u || !is_read)
                err = KW_MMC_ERR_FIFO;                  /* over, with words that nobody has moved */
        }
    }
    kw_reg_write32(b + DW_RINTSTS, st & (DW_INT_RXDR | DW_INT_TXDR));
#if KW_CFG_MMC_DMA
    /* Not cleared here: dw_cleanup() looks at it, too, and dw_dma_start() clears it for the next transfer. */
    if (d->dma != 0u && (kw_reg_read32(b + DW_IDSTS) & (DW_IDSTS_FBE | DW_IDSTS_DU | DW_IDSTS_CES)) != 0u)
        err |= KW_MMC_ERR_FIFO;
#endif
    if (err != 0u) {
        req->err |= (uint8_t)err;
        d->phase = DW_PH_DONE;                          /* behind an error DTO may never come */
    }
    if (d->phase == DW_PH_DONE) {
        kw_reg_write32(b + DW_INTMASK, 0u);
        kw_drv_wake(&d->host.wait);
    }
    kw_drv_spin_unlock(&d->host.irq_lock, key);
    return 1;
}

/* ---- stop: also for a controller that does not answer ------------------------------------------------------------------- */
/* 1: the bus clock of the node is a clock that can be switched off, and it is off. */
static int dw_clocks_off(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    struct dw_mshc_data *d = dev->data;
    int r;

    if (KW_CFG_MMC_DMA && (d->state & DW_ST_CLOCKS) == 0u)
        return 0;                                       /* dw_stuck() has done it */
    (void)kw_clk_disable(&cfg->clk_ciu);
    r = kw_clk_disable(&cfg->res.clk);
    d->state &= (uint8_t)~DW_ST_CLOCKS;
    return cfg->res.clk.dev != NULL && r == KW_OK;
}

/* Interrupts masked, card clock off. No request runs. */
static void dw_stop(const struct kw_device *dev)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    struct dw_mshc_data *d = dev->data;
    uint32_t key;

    if (KW_CFG_MMC_DMA && (d->state & DW_ST_CLOCKS) == 0u)
        return;
    key = kw_drv_spin_lock(&d->host.irq_lock);
    kw_reg_write32(b + DW_INTMASK, 0u);
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    d->phase = DW_PH_OFF;
    kw_drv_spin_unlock(&d->host.irq_lock, key);
    d->host.actual_hz = 0u;
    kw_reg_write32(b + DW_CLKENA, 0u);
    (void)dw_clock_cmd(b);
}

#if KW_CFG_MMC_DMA
/* The internal DMA has not confirmed its stop. Only its bus clock keeps it from the bus without its consent: it goes off and
 * never comes back. The handler is masked first. */
static int dw_stuck(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct dw_mshc_data *d = dev->data;
    int fenced;

    dw_stop(dev);
    fenced = dw_clocks_off(dev);
    kw_mmc_host_stuck(dev, fenced, req->flags);
    d->dma = 0u;
    if (fenced != 0)
        kw_dma_unmap(req->buf, req->blocks * KW_MMC_BLOCK, dw_dma_dir(req), d->buf_bus);
    req->err |= KW_MMC_ERR_HOST;
    return KW_ENODEV;
}
#endif

/* ---- operations: the lock of the host is held --------------------------------------------------------------------------- */
static int dw_mshc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    struct dw_mshc_data *d = dev->data;
    const uint32_t data = req->flags & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE);
    uint32_t cw = DW_CMD_START | DW_CMD_HOLD | req->opcode, key, limit = DW_RSP_US;
    uint8_t dma;
    int r;

    if (data == (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE) ||
        (data != 0u && (req->blocks == 0u || req->blocks > d->host.max_blocks)))
        return KW_EINVAL;
    if (dw_is_stuck(dev)) {
        req->err = KW_MMC_ERR_HOST;
        req->resp[0] = 0u;
        return KW_ENODEV;
    }
    r = kw_mmc_pass(dev, req->opcode);
    if (r != KW_OK) {
        req->err = KW_MMC_ERR_HOST;
        req->resp[0] = 0u;
        return r;
    }
    if ((req->flags & KW_MMC_RSP_PRESENT) != 0u)
        cw |= DW_CMD_RESP;
    if ((req->flags & KW_MMC_RSP_136) != 0u)
        cw |= DW_CMD_LONG;
    if ((req->flags & KW_MMC_RSP_CRC) != 0u)
        cw |= DW_CMD_CRC;                               /* the index is checked with it */
    if ((req->flags & KW_MMC_F_INIT) != 0u)
        cw |= DW_CMD_INIT;
    if (data != 0u)
        cw |= data == KW_MMC_DATA_WRITE ? DW_CMD_DATA | DW_CMD_WRITE : DW_CMD_DATA;
    /* The stop and the status command are sent while an earlier transfer may still hang. */
    if (req->opcode == 12u)
        cw |= DW_CMD_STOP_ABORT;
    else if (req->opcode != 13u)
        cw |= DW_CMD_WAIT_PRV;

    req->err = 0u;
    req->resp[0] = 0u;
    r = dw_ready(dev);
    if (r != KW_OK) {
        req->err = KW_MMC_ERR_HOST;
        return r;
    }
    /* Not under the lock: the cache of 32 KiB may take a while, and without a request the handler does not look at it. */
    r = data != 0u ? dw_dma_start(dev, req) : 0;
    if (r < 0) {
        req->err = KW_MMC_ERR_HOST;
        return r;
    }
    dma = (uint8_t)r;
    key = kw_drv_spin_lock(&d->host.irq_lock);
    d->req = req;
    d->phase = DW_PH_CMD;
    d->dma = dma;
    d->buf = req->buf;
    d->words = data != 0u && d->dma == 0u ? req->blocks * (KW_MMC_BLOCK / 4u) : 0u;
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    if (data != 0u) {
        kw_reg_write32(b + DW_BLKSIZ, KW_MMC_BLOCK);
        kw_reg_write32(b + DW_BYTCNT, req->blocks * KW_MMC_BLOCK);
        limit += req->timeout_ms * 1000u;
    }
    kw_drv_spin_unlock(&d->host.irq_lock, key);

    kw_drv_wait_prepare(&d->host.wait, dev);
    kw_reg_write32(b + DW_CMDARG, req->arg);
    r = dw_issue(b, cw);
    if (r == KW_OK) {
        /* From here on the handler works. No lock: it touches nothing as long as everything is masked. */
        kw_reg_write32(b + DW_INTMASK, DW_INT_DMA);
        r = kw_drv_wait(&d->host.wait, dev, dw_mshc_isr, limit);
    }

    key = kw_drv_spin_lock(&d->host.irq_lock);
    kw_reg_write32(b + DW_INTMASK, 0u);
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    if (r != KW_OK)
        req->err |= KW_MMC_ERR_HOST;
    d->req = NULL;
    d->phase = DW_PH_IDLE;
    kw_drv_spin_unlock(&d->host.irq_lock, key);

#if KW_CFG_MMC_DMA
    if (req->err != 0u && dw_cleanup(dev) != KW_OK && d->dma != 0u)
        return dw_stuck(dev, req);
#else
    if (req->err != 0u)
        (void)dw_cleanup(dev);
#endif
    dw_dma_end(dev, req);                               /* behind a reset that the controller has confirmed */
    if (req->err == 0u)
        return KW_OK;
    return (req->err & (KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_DATA_TIMEOUT | KW_MMC_ERR_HOST)) != 0u ? KW_ETIMEOUT : KW_EIO;
}

/* The timing needs no setting: up to 52 MHz the hold register, bit 29 of every command word, serves both. */
static int dw_mshc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    const uintptr_t b = cfg->res.base;
    struct dw_mshc_data *d = dev->data;
    uint32_t in, div;
    int r;

    if (dw_is_stuck(dev))
        return KW_ENODEV;
    if (ios->bus_width > cfg->bus_width)
        return KW_EINVAL;
    r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);
    if (r != KW_OK)
        return r;
    if ((kw_reg_read32(b + DW_STATUS) & DW_STATUS_FSM_BUSY) != 0u)
        (void)dw_cleanup(dev);                          /* a transfer that hangs: a clock command would wait for its end */
    r = dw_ready(dev);
    if (r != KW_OK)
        return r;
    if (ios->power == KW_MMC_POWER_OFF || ios->clock_hz == 0u) {
        d->host.actual_hz = 0u;
        kw_reg_write32(b + DW_CLKENA, 0u);
        return dw_clock_cmd(b);
    }
    in = kw_clk_get_rate(&cfg->clk_ciu);
    div = ios->clock_hz >= in ? 0u : (in + 2u * ios->clock_hz - 1u) / (2u * ios->clock_hz);     /* never too fast */
    if (div > 255u)
        return KW_EINVAL;
    if (d->host.actual_hz == 0u || div != d->div) {
        d->host.actual_hz = 0u;                         /* a change that fails half-way is made anew by the next call */
        kw_reg_write32(b + DW_CLKENA, 0u);              /* the divider changes only while the clock is off */
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        kw_reg_write32(b + DW_CLKDIV, div);
        kw_reg_write32(b + DW_CLKSRC, 0u);
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        kw_reg_write32(b + DW_CLKENA, 1u);              /* not bit 16, "off when idle": a busy device needs the clock */
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        /* A controller that has died reads 0, or the same for ever, and so seems to take every command. Its clock must not count
         * as set: the next call would leave it as it is. */
        if (kw_reg_read32(b + DW_CLKDIV) != div || kw_reg_read32(b + DW_CLKENA) != 1u)
            return KW_ETIMEOUT;
        d->div = (uint8_t)div;
        d->host.actual_hz = div != 0u ? in / (2u * div) : in;
    }
    kw_reg_write32(b + DW_CTYPE, ios->bus_width == 8u ? DW_CTYPE_8BIT : ios->bus_width == 4u ? DW_CTYPE_4BIT : DW_CTYPE_1BIT);
    return KW_OK;
}

static int dw_mshc_card_busy(const struct kw_device *dev)
{
    return !dw_is_stuck(dev) &&
           (kw_reg_read32(((const struct dw_mshc_cfg *)dev->cfg)->res.base + DW_STATUS) & DW_STATUS_BUSY) != 0u;
}

static int dw_mshc_hw_reset(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    int r;

    if (dw_is_stuck(dev))
        return KW_ENODEV;
    if ((cfg->flags & DW_MSHC_F_HW_RESET) == 0u)
        return KW_ENOTSUP;
    r = kw_mmc_pass(dev, KW_MMC_PASS_RESET);
    if (r != KW_OK)
        return r;
    kw_reg_write32(cfg->res.base + DW_RST_N, 0u);
    kw_drv_udelay(10u);                                 /* at least 1 us */
    kw_reg_write32(cfg->res.base + DW_RST_N, 1u);
    kw_drv_udelay(1000u);                               /* at least 200 us */
    return KW_OK;
}

/* ---- life cycle ---------------------------------------------------------------------------------------------------------- */
static int dw_clocks_on(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    struct dw_mshc_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->clk_ciu);
    if (r != KW_OK) {
        (void)kw_clk_disable(&cfg->res.clk);
        return r;
    }
    d->state |= DW_ST_CLOCKS;
    return KW_OK;
}

/* The common part of probe() and resume(), and the whole of resume(). */
static int dw_mshc_resume(const struct kw_device *dev)
{
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    if (dw_is_stuck(dev))
        return KW_EIO;                                  /* broken, not absent. Only a reset of the system ends that */
    r = dw_clocks_on(dev);
    if (r != KW_OK)
        return r;
    r = dw_mshc_hw_init(dev);
    if (r == KW_OK) {                                   /* else the controller does not answer: nothing to stop */
        r = dw_dma_setup(dev);
        if (r == KW_OK)
            r = kw_emmc_attach(dev);
        if (r != KW_OK)
            dw_stop(dev);
    }
    if (r != KW_OK) {
        dw_dma_teardown(dev->data);
        (void)dw_clocks_off(dev);
    }
    return dw_is_stuck(dev) ? KW_EIO : r;               /* the attach said KW_ENODEV, which would mean "not fitted" */
}

static int dw_mshc_probe(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg;                      /* set behind the calls: this frame lies below the whole attach */
    struct kw_mmc_host *h;

    if (kw_mmc_life(dev, KW_MMC_LIFE_START) != KW_OK)
        return KW_EGUARD;
    kw_mmc_host_init(dev);
    cfg = dev->cfg;
    h = dev->data;
    h->f_max = cfg->max_hz;
    h->max_blocks = 256u;
    h->caps = (uint8_t)((cfg->bus_width >= 4u ? KW_MMC_CAP_4BIT : 0u) | (cfg->bus_width == 8u ? KW_MMC_CAP_8BIT : 0u) |
                        ((cfg->flags & DW_MSHC_F_HS) != 0u ? KW_MMC_CAP_HS : 0u) |
                        ((cfg->flags & DW_MSHC_F_HW_RESET) != 0u ? KW_MMC_CAP_HW_RESET : 0u));
    return dw_mshc_resume(dev);
}

static int dw_mshc_suspend(const struct kw_device *dev)
{
    int r = kw_mmc_host_lock(dev);                      /* waits for the running command sequence */

    if (r != KW_OK)
        return r;
    r = kw_emmc_detach(dev, 1);
    if (r == KW_OK) {
        dw_stop(dev);
        (void)dw_clocks_off(dev);
    }
    kw_mmc_host_unlock(dev);
    return r;
}

static void dw_mshc_remove(const struct kw_device *dev)
{
    struct dw_mshc_data *d = dev->data;

    if (kw_mmc_host_lock(dev) != KW_OK)
        return;
    if (kw_emmc_detach(dev, 0) == KW_OK) {
        if ((d->state & DW_ST_CLOCKS) != 0u) {          /* off behind a resume() that failed, or while suspended */
            dw_stop(dev);
            (void)dw_clocks_off(dev);
        }
        dw_dma_teardown(d);
    }
    kw_mmc_host_unlock(dev);
}

const struct kw_mmc_ops dw_mshc_api = {
    .request = dw_mshc_request, .set_ios = dw_mshc_set_ios, .card_busy = dw_mshc_card_busy, .hw_reset = dw_mshc_hw_reset,
};

const struct kw_driver kw_drv_dw_mshc = {
    .isr = dw_mshc_isr, .probe = dw_mshc_probe, .remove = dw_mshc_remove, .suspend = dw_mshc_suspend, .resume = dw_mshc_resume,
    .api = &dw_mshc_api,
};
