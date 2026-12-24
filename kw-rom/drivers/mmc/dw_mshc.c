/* kw-rom: eMMC host Synopsys DW MSHC (the older IP, registers of its own), polling, one data line, single blocks, no
 * DMA. FIFOTH is never written, so a later stage can still read the FIFO depth from its reset value; the FIFO is
 * emptied by its fill count, and when it is full the controller stops the card clock: nothing is lost.
 * After a reset of the SoC alone the device may hold DAT0 low until it gets clock edges, so nothing here waits for
 * "not busy" before a command got its answer. */
#include <kw/rom.h>
#include <kw/drivers/mmc.h>
#include "dw_mshc.h"

enum { CTRL = 0x00, PWREN = 0x04, CLKDIV = 0x08, CLKSRC = 0x0C, CLKENA = 0x10, TMOUT = 0x14, CTYPE = 0x18, BLKSIZ = 0x1C,
       BYTCNT = 0x20, INTMASK = 0x24, CMDARG = 0x28, CMD = 0x2C, RESP0 = 0x30, RINTSTS = 0x44, STATUS = 0x48 };
#define CMD_START   0x80000000u
#define CMD_HOLD    0x20000000u
#define CMD_UPD_CLK 0x00200000u
#define CMD_DATA    0x00000200u
#define INT_CD      0x0004u
#define INT_DTO     0x0008u
#define INT_CERR    0x1142u             /* HLE, RTO, RCRC, RE */
#define INT_DERR    0xAA80u             /* EBE, SBE, FRUN, DRTO, DCRC */
#define ST_BUSY     0x0200u

/* Always inline: otherwise the number of calls decides, and a chip with an erratum, which has one more, would get other code
 * in functions that have nothing to do with it. */
KW_INLINE int wait_clear(uint32_t reg, uint32_t mask, uint32_t n)
{
    while (rd32(reg) & mask) {
        kw_wdt_feed();
        if (!--n)
            return -1;
    }
    return 0;
}

static int wait_int(uint32_t base, uint32_t mask, uint32_t err)
{
    uint32_t n = TMO(1000), st;

    while (!((st = rd32(base + RINTSTS)) & mask)) {
        kw_wdt_feed();
        if ((st & err) || !--n)
            return -1;
    }
    return (st & err) ? -1 : 0;
}

static int upd_clk(uint32_t base)
{
    wr32(base + CMD, CMD_START | CMD_UPD_CLK);          /* at once: it must be taken while a device holds DAT0 low */
    return wait_clear(base + CMD, CMD_START, TMO(100));
}

static int dw_mshc_set_clock(const struct kw_device *dev, uint32_t div)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    wr32(base + CLKENA, 0);                             /* never a wait for "not busy" here: a device that was cut */
    if (upd_clk(base))                                  /* off inside a block lets DAT0 go only when clocks come */
        return -1;
    wr32(base + CLKDIV, div);
    wr32(base + CLKSRC, 0);
    if (upd_clk(base))
        return -1;
    wr32(base + CLKENA, 1);
    return upd_clk(base);
}

static int dw_mshc_init(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    soc_emmc_clock_on();
    wr32(base + PWREN, 1);
    if (KW_DT_DW_MSHC_ERRATUM_RESET_TWICE) {            /* the first reset does not count: how it ends does not matter */
        wr32(base + CTRL, 7);
        wait_clear(base + CTRL, 7, TMO(100));
    }
    wr32(base + CTRL, 7);                               /* controller, FIFO and DMA reset */
    if (wait_clear(base + CTRL, 7, TMO(100)))
        return -1;
    wr32(base + RINTSTS, 0xFFFFFFFFu);
    wr32(base + INTMASK, 0);
    wr32(base + TMOUT, 0xFFFFFFFFu);
    wr32(base + CTYPE, 0);
    wr32(base + BLKSIZ, 512);
    wr32(base + BYTCNT, 512);
    return dw_mshc_set_clock(dev, c->mmc.div_id);
}

static int dw_mshc_cmd(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    wr32(base + RINTSTS, 0xFFFFFFFFu);
    wr32(base + CMDARG, arg);
    wr32(base + CMD, word | CMD_START | CMD_HOLD);
    if (wait_clear(base + CMD, CMD_START, TMO(100)) || wait_int(base, INT_CD, 0x1000u) || (rd32(base + RINTSTS) & INT_CERR))
        return -1;
    if (resp)
        *resp = rd32(base + RESP0);
    if (word & CMD_DATA)
        return 0;
    return wait_clear(base + STATUS, ST_BUSY, TMO(3000)); /* R1b: the IP does not signal the end of busy */
}

static int dw_mshc_read512(const struct kw_device *dev, uint8_t *dst)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base, fifo = base + c->fifo, *p = (uint32_t *)(void *)dst, left = 128, n = TMO(1000), fill;

    while (left) {
        if (rd32(base + RINTSTS) & INT_DERR)
            return -1;
        fill = (rd32(base + STATUS) >> 17) & 0x1FFFu;
        if (!fill) {
            kw_wdt_feed();
            if (!--n)
                return -1;
            continue;
        }
        for (; fill && left; fill--, left--)
            *p++ = rd32(fifo);
    }
    return wait_int(base, INT_DTO, INT_DERR);
}

const struct kw_mmc_ops dw_mshc_api = {
    .init = dw_mshc_init, .set_clock = dw_mshc_set_clock, .cmd = dw_mshc_cmd, .read512 = dw_mshc_read512,
    .word = {
        [KW_MMC_CMD0_INIT] = HC_CMD0_INIT,
        [KW_MMC_CMD0] = HC_CMD0,
        [KW_MMC_CMD1] = HC_CMD1,
        [KW_MMC_CMD2] = HC_CMD2,
        [KW_MMC_CMD3] = HC_CMD3,
        [KW_MMC_CMD6] = HC_CMD6,
        [KW_MMC_CMD7] = HC_CMD7,
        [KW_MMC_CMD13] = HC_CMD13,
        [KW_MMC_CMD17] = HC_CMD17
    }
};
