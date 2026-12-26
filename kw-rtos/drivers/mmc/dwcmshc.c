/* Driver of the Synopsys DWC_mshc as an eMMC host, through its SDHCI registers: high speed SDR up to 52 MHz, data by PIO in the
 * interrupt handler or, as an option, by ADMA2.
 *
 * It never touches SDMA, automatic commands, host version 4 or tuning, and no property that the integration of the IP into a
 * chip decides is guessed: what differs between chips is a property of the node and lies in one function each:
 * dwcmshc_clock_on() for the divider, dwcmshc_vendor_base() and dwcmshc_hw_reset() for the vendor area, dwcmshc_cmd_word() for
 * the encoding of a command. */
#include <kw/drivers/clock.h>
#include <kw/guard.h>
#include <kw/dtcfg/dwcmshc.h>
#include "mmc/dwcmshc.h"
#include "mmc/dwcmshc_regs.h"
#include "mmc/mmc_owner.h"

/* dwcmshc_data.phase */
#define SDH_PH_IDLE 0u
#define SDH_PH_CMD  1u                  /* the response */
#define SDH_PH_DATA 2u                  /* transfer complete */
#define SDH_PH_DONE 3u
#define SDH_PH_OFF  4u                  /* clocks may be gated before the core drains the interrupt line */

/* Limits for the controller itself, in microseconds: software reset and inhibit bits; internal clock stable; the response of a
 * command, which the controller gives up after 64 clocks of the card. */
#define SDH_POLL_US  10000u
#define SDH_CLOCK_US 20000u
#define SDH_RSP_US   10000u

#define SDH_ADMA_BLOCKS 127u            /* blocks per line of the table: its length field ends below 64 KiB */
#define SDH_MAX_BLOCKS  256u            /* per request */
_Static_assert(SDH_MAX_BLOCKS <= DWCMSHC_ADMA_LINES * SDH_ADMA_BLOCKS, "a request needs more lines than the table has");

static uintptr_t dwcmshc_base(const struct kw_device *dev) { return ((const struct dwcmshc_cfg *)dev->cfg)->res.base; }

#if KW_CFG_MMC_DMA
/* The DMA of the controller has not confirmed a stop: the clocks are off for good, and no register may be touched. */
static inline int sdh_is_stuck(const struct kw_device *dev) { return ((const struct dwcmshc_data *)dev->data)->host.stuck != 0u; }
#else
static inline int sdh_is_stuck(const struct kw_device *dev) { (void)dev; return 0; }
#endif

/* ---- vendor area ------------------------------------------------------------------------------------ */
/* Offset of the vendor area; 0: there is none. The hardware has a pointer to it, because its place differs between chips. */
static uint32_t dwcmshc_vendor_base(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;

    return cfg->vendor_base != 0u ? cfg->vendor_base : kw_reg_read16(cfg->res.base + SDH_VENDOR_PTR) & 0xFFFu;
}

static void dwcmshc_vendor_init(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    const struct dwcmshc_data *d = dev->data;

    if ((cfg->flags & DWCMSHC_F_CARD_IS_EMMC) != 0u && d->vendor != 0u)
        kw_reg_set16(cfg->res.base + d->vendor + SDH_V_EMMC_CTRL, SDH_V_EMMC_CARD_IS_EMMC);
}

/* ---- controller ------------------------------------------------------------------------------------- */
/* No event drives the line any more, and none is pending. With the spinlock of the handler held, or while the controller is
 * idle and nobody else knows it. */
static void sdh_quiet(uintptr_t b)
{
    kw_reg_write16(b + SDH_NSIG, 0u);
    kw_reg_write16(b + SDH_ESIG, 0u);
    kw_reg_write16(b + SDH_NIS, SDH_NIS_ALL);
    kw_reg_write16(b + SDH_EIS, SDH_EIS_ALL);
}

int dwcmshc_hw_init(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = cfg->res.base;
    uint32_t v = kw_reg_read16(b + SDH_VERSION);

    if (v == 0u || v == 0xFFFFu)
        return KW_ENODEV;
    kw_reg_write8(b + SDH_SWRST, SDH_RST_ALL);
    if (kw_reg_poll8(b + SDH_SWRST, SDH_RST_ALL, 0u, SDH_POLL_US) != KW_OK)
        return KW_ETIMEOUT;
    d->host.actual_hz = 0u;                             /* the reset has stopped the card clock */
    d->base_hz = kw_clk_get_rate(&cfg->clk_core);       /* the capabilities may state another rate, or none */
    if (d->base_hz == 0u)
        return KW_EINVAL;
    d->vendor = (uint16_t)dwcmshc_vendor_base(dev);
    dwcmshc_vendor_init(dev);
    if ((cfg->flags & DWCMSHC_F_FORCE_CD) != 0u)        /* "no card" would keep power and clock of the bus off */
        kw_reg_write8(b + SDH_HC1, SDH_HC1_CD_TEST);
    kw_reg_write8(b + SDH_TOUT, SDH_TOUT_MAX);
    kw_reg_write8(b + SDH_PWR, cfg->power_ctl);
    kw_drv_sleep(1000u);
    kw_reg_write16(b + SDH_NIE, SDH_NIE_PIO);           /* without them not even polling would see an event */
    kw_reg_write16(b + SDH_EIE, SDH_EIE_ALL);
    sdh_quiet(b);
    return KW_OK;
}

/* After any failed command: the controller keeps its inhibit bits until the lines are reset, whatever the error was. KW_OK: it
 * masters no bus any more and holds no data. KW_ETIMEOUT: nothing says so. */
static int sdh_recover(uintptr_t b)
{
#if KW_CFG_MMC_DMA
    uint32_t v;
    int r;

    kw_reg_write8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT);
    r = kw_reg_poll8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT, 0u, SDH_POLL_US);
#else
    kw_reg_write8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT);
    (void)kw_reg_poll8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT, 0u, SDH_POLL_US);
#endif
    kw_reg_write16(b + SDH_NIS, SDH_NIS_ALL);
    kw_reg_write16(b + SDH_EIS, SDH_EIS_ALL);
    kw_drv_udelay(40u);                                 /* the levels of the data lines are valid again */
#if KW_CFG_MMC_DMA
    /* Done is what a controller says that still answers: one without a clock reads 0 everywhere, reset bits included. */
    v = kw_reg_read16(b + SDH_VERSION);
    return v != 0u && v != 0xFFFFu ? r : KW_ETIMEOUT;
#else
    return KW_OK;
#endif
}

/* ---- bus conditions --------------------------------------------------------------------------------- */
/* Starts the card clock at the highest rate that is not above hz. The clock is off. */
static int dwcmshc_clock_on(const struct kw_device *dev, uint32_t hz)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = cfg->res.base;
    uint32_t n = 0u, real = d->base_hz, v;
    int r;

    kw_reg_write16(b + SDH_CLK, 0u);
    if ((cfg->flags & DWCMSHC_F_CLK_PROVIDER) != 0u) {  /* the clock controller of the chip divides, not the IP */
        r = kw_clk_set_rate(&cfg->clk_core, hz);
        if (r != KW_OK)
            return r;
        real = kw_clk_get_rate(&cfg->clk_core);
    } else if (hz < real) {                             /* the input divided by 2 x n, rounded towards the slower clock */
        n = (real + 2u * hz - 1u) / (2u * hz);
        if (n > SDH_CLK_DIV_MAX)
            return KW_EINVAL;
        real /= 2u * n;
    }
    v = (n & 0xFFu) << 8 | (n >> 8) << 6 | SDH_CLK_INT_EN;
    kw_reg_write16(b + SDH_CLK, (uint16_t)v);
    r = kw_reg_poll16(b + SDH_CLK, SDH_CLK_STABLE, SDH_CLK_STABLE, SDH_CLOCK_US);
    if (r == KW_OK && (cfg->flags & DWCMSHC_F_PLL_EN) != 0u) {
        v |= SDH_CLK_PLL_EN;
        kw_reg_write16(b + SDH_CLK, (uint16_t)v);
        r = kw_reg_poll16(b + SDH_CLK, SDH_CLK_STABLE, SDH_CLK_STABLE, SDH_CLOCK_US);
    }
    if (r != KW_OK)
        return r;
    kw_reg_write16(b + SDH_CLK, (uint16_t)(v | SDH_CLK_SD_EN));
    d->host.actual_hz = real;
    return KW_OK;
}

static int dwcmshc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = cfg->res.base;
    uint32_t hc;
    int r;

    if (sdh_is_stuck(dev))
        return KW_ENODEV;
    if (ios->bus_width > cfg->bus_width)
        return KW_EINVAL;
    r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);
    if (r != KW_OK)
        return r;
    if ((kw_reg_read32(b + SDH_PSTATE) & (SDH_PS_INHIBIT_CMD | SDH_PS_INHIBIT_DAT)) != 0u)
        (void)sdh_recover(b);                           /* a transfer that hangs would keep the next commands from starting */
    kw_reg_clear16(b + SDH_CLK, SDH_CLK_SD_EN);         /* no edge while width or timing change */
    d->host.actual_hz = 0u;
    if (ios->power == KW_MMC_POWER_OFF) {
        kw_reg_write16(b + SDH_CLK, 0u);
        kw_reg_write8(b + SDH_PWR, 0u);
        return KW_OK;
    }
    if ((kw_reg_read8(b + SDH_PWR) & SDH_PWR_ON) == 0u) {
        kw_reg_write8(b + SDH_PWR, cfg->power_ctl);
        kw_drv_sleep(1000u);
    }
    kw_reg_update16(b + SDH_HC2, SDH_HC2_MODE, ios->timing == KW_MMC_TIMING_HS ? SDH_HC2_MODE_HS : 0u);
    hc = ios->bus_width == 8u ? SDH_HC1_8BIT : ios->bus_width == 4u ? SDH_HC1_4BIT : 0u;
    if (ios->timing == KW_MMC_TIMING_HS)
        hc |= SDH_HC1_HS;
    kw_reg_update8(b + SDH_HC1, SDH_HC1_4BIT | SDH_HC1_8BIT | SDH_HC1_HS, (uint8_t)hc);
    return ios->clock_hz == 0u ? KW_OK : dwcmshc_clock_on(dev, ios->clock_hz);
}

/* ---- ADMA2 ------------------------------------------------------------------------------------------ */
#if KW_CFG_MMC_DMA
/* Selects ADMA2 where board and controller have it: after every dwcmshc_hw_init(). The table is mapped once. */
static int sdh_dma_setup(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = cfg->res.base;
    int r;

    if ((cfg->flags & DWCMSHC_F_INTERNAL_DMA) == 0u || (kw_reg_read32(b + SDH_CAPS) & SDH_CAP_ADMA2) == 0u)
        return KW_OK;
    if ((d->state & DWCMSHC_ST_TABLE) == 0u) {
        r = kw_dma_map(d->adma, sizeof d->adma, KW_DMA_TO_DEVICE, &d->tbl_bus);
        if (r != KW_OK)
            return r;
        d->state |= DWCMSHC_ST_TABLE;
    }
    kw_reg_set8(b + SDH_HC1, SDH_HC1_ADMA2);
    d->host.caps |= KW_MMC_CAP_DMA;
    return KW_OK;
}

static void sdh_dma_teardown(struct dwcmshc_data *d)
{
    if ((d->state & DWCMSHC_ST_TABLE) != 0u && d->host.stuck != KW_MMC_STUCK_LOOSE)
        kw_dma_unmap(d->adma, sizeof d->adma, KW_DMA_TO_DEVICE, d->tbl_bus);
    d->state &= (uint8_t)~DWCMSHC_ST_TABLE;
}

static enum kw_dma_dir sdh_dma_dir(const struct kw_mmc_req *req)
{
    return (req->flags & KW_MMC_DATA_READ) != 0u ? KW_DMA_FROM_DEVICE : KW_DMA_TO_DEVICE;
}

/* 1: the table describes the buffer of the request: from here to a reset that the controller confirms the buffer is the
 * controller's. 0: this buffer goes by PIO. KW_EGUARD: the table would not be that of the buffer; the controller does not get it. */
__attribute__((noinline))       /* its variables are off the stack before the request waits, which is the deepest point */
static int sdh_dma_start(const struct kw_device *dev, const struct kw_mmc_req *req)
{
    struct dwcmshc_data *d = dev->data;
    uint32_t *line = (uint32_t *)(void *)d->adma;
    const uint32_t size = req->blocks * KW_MMC_BLOCK;
    uint32_t left = req->blocks, at = 0u, i, bus, n;

    if ((d->host.caps & KW_MMC_CAP_DMA) == 0u || kw_dma_map(req->buf, size, sdh_dma_dir(req), &bus) != KW_OK)
        return 0;
    d->buf_bus = bus;
    kw_dma_sync_for_cpu(d->tbl_bus, sizeof d->adma, KW_DMA_TO_DEVICE);
    for (i = 0u; left != 0u; i++, left -= n, bus += n * KW_MMC_BLOCK) {
        n = left < SDH_ADMA_BLOCKS ? left : SDH_ADMA_BLOCKS;
        /* Each piece has a line of its own and begins where the last one ended; the last one ends with the buffer, below. */
        if (!KW_GUARD_CHECK(MMC_M3, i < DWCMSHC_ADMA_LINES && bus - d->buf_bus == at))
            break;
        at += n * KW_MMC_BLOCK;
        *line++ = n * KW_MMC_BLOCK << 16 | SDH_ADMA_LINE | (n == left ? SDH_ADMA_END : 0u);
        *line++ = bus;
    }
    kw_dma_sync_for_device(d->tbl_bus, sizeof d->adma, KW_DMA_TO_DEVICE);
    if (!KW_GUARD_CHECK(MMC_M3, at == size)) {
        kw_dma_unmap(req->buf, size, sdh_dma_dir(req), d->buf_bus);
        return kw_guard_trip(KW_GUARD_SITE_MMC_HOST, at, size);
    }
    kw_reg_write32(dwcmshc_base(dev) + SDH_ADMA_ADDR, d->tbl_bus);
    return 1;
}

/* The controller has finished, or has confirmed the reset of its lines: it does not touch the buffer any more. */
static void sdh_dma_end(const struct kw_device *dev, const struct kw_mmc_req *req)
{
    struct dwcmshc_data *d = dev->data;

    if (d->dma != 0u)
        kw_dma_unmap(req->buf, req->blocks * KW_MMC_BLOCK, sdh_dma_dir(req), d->buf_bus);
    d->dma = 0u;
}
#else
static inline int sdh_dma_setup(const struct kw_device *dev) { (void)dev; return KW_OK; }
static inline void sdh_dma_teardown(struct dwcmshc_data *d) { (void)d; }
static inline int sdh_dma_start(const struct kw_device *dev, const struct kw_mmc_req *req) { (void)dev; (void)req; return 0; }
static inline void sdh_dma_end(const struct kw_device *dev, const struct kw_mmc_req *req) { (void)dev; (void)req; }
#endif

/* ---- requests --------------------------------------------------------------------------------------- */
/* The Command register for a request. A response with busy is announced as one without: the controller would watch the busy
 * phase with its data time-out, at most 2^27 periods of TMCLK, and a flush or an erase takes longer. The caller polls. */
static uint32_t dwcmshc_cmd_word(const struct kw_mmc_req *req)
{
    uint32_t f = req->flags, w = (uint32_t)req->opcode << 8;

    if ((f & KW_MMC_RSP_PRESENT) != 0u)
        w |= (f & KW_MMC_RSP_136) != 0u ? SDH_CMD_RSP_136 : SDH_CMD_RSP_48;
    if ((f & KW_MMC_RSP_CRC) != 0u)
        w |= SDH_CMD_CRC;
    if ((f & KW_MMC_RSP_OPCODE) != 0u)
        w |= SDH_CMD_INDEX;
    if ((f & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE)) != 0u)
        w |= SDH_CMD_DATA;
    return w;
}

/* The response of a command that ended well. The controller drops the last 8 bits of a long one and stores the rest from bit 0
 * on. No array here: the stack of the handler is short. */
static void sdh_response(uintptr_t b, struct kw_mmc_req *req)
{
    uint32_t i, w, below = 0u;

    if ((req->flags & KW_MMC_RSP_136) == 0u) {
        req->resp[0] = kw_reg_read32(b + SDH_RESP(0));
        return;
    }
    for (i = 0u; i < 4u; i++) {
        w = kw_reg_read32(b + SDH_RESP(i));
        req->resp[i] = w << 8 | below >> 24;
        below = w;
    }
}

static uint32_t sdh_errors(uint32_t es)
{
    uint32_t e = 0u;

    if ((es & SDH_EIS_CMD_TOUT) != 0u)
        e |= KW_MMC_ERR_RSP_TIMEOUT;
    if ((es & SDH_EIS_CMD_CRC) != 0u)
        e |= KW_MMC_ERR_RSP_CRC;
    if ((es & SDH_EIS_CMD_BAD) != 0u)
        e |= KW_MMC_ERR_RSP_BAD;
    if ((es & SDH_EIS_DAT_TOUT) != 0u)
        e |= KW_MMC_ERR_DATA_TIMEOUT;
    if ((es & SDH_EIS_DAT_CRC) != 0u)
        e |= KW_MMC_ERR_DATA_CRC;
    if ((es & SDH_EIS_DAT_END) != 0u)
        e |= KW_MMC_ERR_DATA_END;
    if ((es & SDH_EIS_ADMA) != 0u)
        e |= KW_MMC_ERR_FIFO;
    return e;
}

/* Interrupt handler, and the polling routine of kw_drv_wait(). One run moves at most one block. */
static int dwcmshc_isr(const struct kw_device *dev)
{
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = dwcmshc_base(dev);
    struct kw_mmc_req *req;
    uint32_t key = kw_drv_spin_lock(&d->host.irq_lock), ns, es;

    if (d->phase == SDH_PH_OFF) {
        kw_drv_spin_unlock(&d->host.irq_lock, key);
        return 0;
    }
    ns = kw_reg_read16(b + SDH_NIS);
    es = (ns & SDH_NIS_ERR) != 0u ? kw_reg_read16(b + SDH_EIS) : 0u;
    /* Exactly what was read, and before any data moves: the next "ready" may come while this block is still being moved. */
    kw_reg_write16(b + SDH_NIS, (uint16_t)(ns & SDH_NIS_ALL));
    if (es != 0u)
        kw_reg_write16(b + SDH_EIS, (uint16_t)es);
    req = d->req;
    if (ns == 0u || req == NULL) {
        kw_drv_spin_unlock(&d->host.irq_lock, key);
        return ns != 0u;
    }
    if ((ns & SDH_NIS_XFER) != 0u && (es & SDH_EIS_DAT_GROUP) == SDH_EIS_DAT_TOUT)
        es &= ~SDH_EIS_DAT_TOUT;                        /* the standard: the transfer did complete */
    /* The standard again: with an error of the command, "command complete" says nothing. An error of the data phase in the same
     * read leaves the response valid. */
    if ((ns & SDH_NIS_CMD) != 0u && d->phase == SDH_PH_CMD && (es & SDH_EIS_CMD_GROUP) == 0u) {
        sdh_response(b, req);
        d->phase = d->blocks != 0u || d->dma != 0u ? SDH_PH_DATA : SDH_PH_DONE;
    }
    if (es != 0u) {
        req->err |= (uint8_t)sdh_errors(es);
        d->phase = SDH_PH_DONE;
    } else {
        if (d->blocks != 0u && (ns & (SDH_NIS_RD_READY | SDH_NIS_WR_READY)) != 0u) {
            if ((req->flags & KW_MMC_DATA_READ) != 0u)
                kw_reg_read_rep32(b + SDH_BUF, d->buf, KW_MMC_BLOCK / 4u);
            else
                kw_reg_write_rep32(b + SDH_BUF, d->buf, KW_MMC_BLOCK / 4u);
            d->buf += KW_MMC_BLOCK;
            d->blocks--;
        }
        if ((ns & SDH_NIS_XFER) != 0u && d->phase == SDH_PH_DATA) {
            if (d->blocks != 0u)
                req->err |= KW_MMC_ERR_FIFO;            /* it ended without all the data */
            d->phase = SDH_PH_DONE;
        }
    }
    if (d->phase == SDH_PH_DONE) {
        kw_reg_write16(b + SDH_NSIG, 0u);
        kw_reg_write16(b + SDH_ESIG, 0u);
        kw_drv_wake(&d->host.wait);
    }
    kw_drv_spin_unlock(&d->host.irq_lock, key);
    return 1;
}

/* Interrupts masked, card clock and clocks off. Nothing to do after a resume() that failed, and behind sdh_stuck(). 1: the bus
 * clock of the node is a clock that can be switched off, and it is off now. */
static int sdh_stop(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    uint32_t key;
    int r;

    if ((d->state & DWCMSHC_ST_CLOCKS) == 0u)
        return 0;
    key = kw_drv_spin_lock(&d->host.irq_lock);
    sdh_quiet(cfg->res.base);
    d->phase = SDH_PH_OFF;
    kw_drv_spin_unlock(&d->host.irq_lock, key);
    kw_reg_write16(cfg->res.base + SDH_CLK, 0u);
    d->host.actual_hz = 0u;
    d->state &= (uint8_t)~DWCMSHC_ST_CLOCKS;
    (void)kw_clk_disable(&cfg->clk_core);
    r = kw_clk_disable(&cfg->res.clk);
    return cfg->res.clk.dev != NULL && r == KW_OK;
}

#if KW_CFG_MMC_DMA
/* The DMA has not confirmed its stop. Only its bus clock keeps it from the bus without its consent: it goes off and never comes
 * back. The handler is masked first. */
static int sdh_stuck(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct dwcmshc_data *d = dev->data;
    int fenced = sdh_stop(dev);

    kw_mmc_host_stuck(dev, fenced, req->flags);
    d->dma = 0u;
    if (fenced != 0)
        kw_dma_unmap(req->buf, req->blocks * KW_MMC_BLOCK, sdh_dma_dir(req), d->buf_bus);
    req->err |= KW_MMC_ERR_HOST;
    return KW_ENODEV;
}
#endif

static int dwcmshc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct dwcmshc_data *d = dev->data;
    uintptr_t b = dwcmshc_base(dev);
    uint32_t data = req->flags & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE), mode = 0u, inhibit = SDH_PS_INHIBIT_CMD;
    uint32_t dma, ne, ee, key;
    int r;

    if (data == (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE) || (data != 0u && (req->blocks == 0u || req->blocks > d->host.max_blocks)))
        return KW_EINVAL;
    req->err = 0u;
    req->resp[0] = 0u;
    if (sdh_is_stuck(dev)) {
        req->err = KW_MMC_ERR_HOST;
        return KW_ENODEV;
    }
    r = kw_mmc_pass(dev, req->opcode);
    if (r != KW_OK) {
        req->err = KW_MMC_ERR_HOST;
        return r;
    }
    if (req->opcode != 0u && req->opcode != 12u && req->opcode != 13u)
        inhibit |= SDH_PS_INHIBIT_DAT;                  /* those three are for a device that is still in a transfer */
    if ((kw_reg_read32(b + SDH_PSTATE) & inhibit) != 0u && kw_reg_poll32(b + SDH_PSTATE, inhibit, 0u, SDH_POLL_US) != KW_OK) {
        req->err = KW_MMC_ERR_HOST;
        (void)sdh_recover(b);                           /* no request, no buffer */
        return KW_ETIMEOUT;
    }

    /* Not under the lock: the cache of 128 KiB may take a while, and without a request the handler does not look at it. */
    r = data != 0u ? sdh_dma_start(dev, req) : 0;
    if (r < 0) {
        req->err = KW_MMC_ERR_HOST;
        return r;
    }
    dma = (uint32_t)r;
    key = kw_drv_spin_lock(&d->host.irq_lock);
    d->req = req;
    d->buf = req->buf;
    d->phase = SDH_PH_CMD;
    d->dma = (uint8_t)dma;
    d->blocks = data != 0u && dma == 0u ? req->blocks : 0u;
    kw_reg_write16(b + SDH_NIS, SDH_NIS_ALL);
    kw_reg_write16(b + SDH_EIS, SDH_EIS_ALL);
    if (data != 0u) {
        kw_reg_write16(b + SDH_BLKSZ, KW_MMC_BLOCK);
        kw_reg_write16(b + SDH_BLKCNT, req->blocks);
        /* With ADMA2 the table gives the length, and block count enable stays 0, as the text of the DWC register asks. */
        mode = (data == KW_MMC_DATA_READ ? SDH_TM_READ : 0u) | (req->blocks > 1u ? SDH_TM_MULTI : 0u) |
               (dma != 0u ? SDH_TM_DMA : req->blocks > 1u ? SDH_TM_BCE : 0u);
    }
    /* A write ends when the device has programmed the last block. That may take longer than the longest data time-out of the
     * controller, so a write does without that error; the software limit ends it. */
    ee = data == KW_MMC_DATA_WRITE ? SDH_EIE_WRITE : SDH_EIE_ALL;
    ne = dma != 0u ? SDH_NIE_DMA : SDH_NIE_PIO;
    kw_reg_write16(b + SDH_NIE, (uint16_t)ne);
    kw_reg_write16(b + SDH_EIE, (uint16_t)ee);
    kw_reg_write16(b + SDH_NSIG, (uint16_t)ne);
    kw_reg_write16(b + SDH_ESIG, (uint16_t)ee);
    kw_drv_spin_unlock(&d->host.irq_lock, key);

    kw_drv_wait_prepare(&d->host.wait, dev);
    kw_reg_write32(b + SDH_ARG, req->arg);
    /* One write for both registers: no command starts with the transfer mode of the one before. */
    kw_reg_write32(b + SDH_XFER_CMD, mode | dwcmshc_cmd_word(req) << 16);
    r = kw_drv_wait(&d->host.wait, dev, dwcmshc_isr, SDH_RSP_US + (data != 0u ? req->timeout_ms * 1000u : 0u));

    key = kw_drv_spin_lock(&d->host.irq_lock);
    sdh_quiet(b);
    if (r != KW_OK)
        req->err |= KW_MMC_ERR_HOST;
    d->req = NULL;
    d->phase = SDH_PH_IDLE;
    kw_drv_spin_unlock(&d->host.irq_lock, key);
#if KW_CFG_MMC_DMA
    if (req->err != 0u && sdh_recover(b) != KW_OK && d->dma != 0u)
        return sdh_stuck(dev, req);                     /* the reset stops the DMA, too: not confirmed */
#else
    if (req->err != 0u)
        (void)sdh_recover(b);
#endif
    sdh_dma_end(dev, req);
    if (req->err == 0u)
        return KW_OK;
    return (req->err & (KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_DATA_TIMEOUT | KW_MMC_ERR_HOST)) != 0u ? KW_ETIMEOUT : KW_EIO;
}

static int dwcmshc_card_busy(const struct kw_device *dev)
{
    return !sdh_is_stuck(dev) && (kw_reg_read32(dwcmshc_base(dev) + SDH_PSTATE) & SDH_PS_DAT0) == 0u;
}

static int dwcmshc_hw_reset(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    const struct dwcmshc_data *d = dev->data;
    uintptr_t e = cfg->res.base + d->vendor + SDH_V_EMMC_CTRL;
    int r;

    if (sdh_is_stuck(dev))
        return KW_ENODEV;
    if ((cfg->flags & DWCMSHC_F_HW_RESET) == 0u || d->vendor == 0u)
        return KW_ENOTSUP;
    r = kw_mmc_pass(dev, KW_MMC_PASS_RESET);
    if (r != KW_OK)
        return r;
    kw_reg_set16(e, SDH_V_EMMC_RST_N | SDH_V_EMMC_RST_N_OE);    /* high before low: its level after a reset is unknown */
    kw_reg_clear16(e, SDH_V_EMMC_RST_N);
    kw_drv_udelay(10u);
    kw_reg_set16(e, SDH_V_EMMC_RST_N);
    kw_drv_udelay(1000u);
    return KW_OK;
}

/* ---- life cycle ------------------------------------------------------------------------------------- */
static int sdh_clocks_on(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct dwcmshc_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->clk_core);
    if (r == KW_OK)
        d->state |= DWCMSHC_ST_CLOCKS;
    else
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static int dwcmshc_start(const struct kw_device *dev)
{
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    if (sdh_is_stuck(dev))
        return KW_EIO;                                  /* broken, not absent. Only a reset of the system ends that */
    r = sdh_clocks_on(dev);
    if (r != KW_OK)
        return r;
    r = dwcmshc_hw_init(dev);
    if (r == KW_OK)
        r = sdh_dma_setup(dev);
    if (r == KW_OK)
        r = kw_emmc_attach(dev);
    if (r != KW_OK) {
        (void)sdh_stop(dev);
        sdh_dma_teardown(dev->data);
    }
    return sdh_is_stuck(dev) ? KW_EIO : r;              /* the attach said KW_ENODEV, which would mean "not fitted" */
}

static int dwcmshc_probe(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct kw_mmc_host *h = &((struct dwcmshc_data *)dev->data)->host;

    if (kw_mmc_life(dev, KW_MMC_LIFE_START) != KW_OK)
        return KW_EGUARD;
    kw_mmc_host_init(dev);
    h->f_max = cfg->max_hz;
    h->max_blocks = SDH_MAX_BLOCKS;
    if (cfg->bus_width >= 4u)
        h->caps |= KW_MMC_CAP_4BIT;
    if (cfg->bus_width == 8u)
        h->caps |= KW_MMC_CAP_8BIT;
    if ((cfg->flags & DWCMSHC_F_HS) != 0u)
        h->caps |= KW_MMC_CAP_HS;
    if ((cfg->flags & DWCMSHC_F_HW_RESET) != 0u)
        h->caps |= KW_MMC_CAP_HW_RESET;
    return dwcmshc_start(dev);
}

/* Waits for a command sequence that is under way: it holds the lock. */
static int dwcmshc_suspend(const struct kw_device *dev)
{
    int r = kw_mmc_host_lock(dev);

    if (r != KW_OK)
        return r;
    r = kw_emmc_detach(dev, 1);
    if (r == KW_OK)
        (void)sdh_stop(dev);
    kw_mmc_host_unlock(dev);
    return r;
}

static void dwcmshc_remove(const struct kw_device *dev)
{
    if (kw_mmc_host_lock(dev) != KW_OK)
        return;
    if (kw_emmc_detach(dev, 0) == KW_OK) {
        (void)sdh_stop(dev);
        sdh_dma_teardown(dev->data);
    }
    kw_mmc_host_unlock(dev);
}

const struct kw_mmc_ops dwcmshc_api = {                 /* not static: the generated device object points to it */
    .request = dwcmshc_request, .set_ios = dwcmshc_set_ios, .card_busy = dwcmshc_card_busy, .hw_reset = dwcmshc_hw_reset,
};

const struct kw_driver kw_drv_dwcmshc = {
    .isr = dwcmshc_isr, .probe = dwcmshc_probe, .remove = dwcmshc_remove,
    .suspend = dwcmshc_suspend, .resume = dwcmshc_start, .api = &dwcmshc_api,
};
