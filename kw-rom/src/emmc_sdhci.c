/* kw-rom: eMMC host Synopsys DWC_mshc (SDHCI register set), polling, one data line, single blocks, no DMA.
 * No status bit latches before INT_STS_EN is written, also for polling. A failed command resets the CMD and DAT
 * lines. The vendor area of the IP and the card detect input differ between SoCs: chip_emmc_glue(). */
#include "rom.h"
#define B KW_CHIP_EMMC_BASE
enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, POWER = 0x29, CLOCK = 0x2C,
       TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
#define INT_CMD   0x0001u
#define INT_XFER  0x0002u
#define INT_RRDY  0x0020u
#define INT_ERR   0x8000u

static int wait_int(uint32_t mask, uint32_t ms)
{
    uint32_t n = TMO(ms), st;

    while (!((st = rd32(B + INT_STS)) & (mask | INT_ERR))) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    wr32(B + INT_STS, mask);                          /* W1C: only the bit waited for */
    return (st & INT_ERR) ? -1 : 0;
}

static int reset(uint32_t bits)
{
    uint32_t n = TMO(100);

    wr8(B + SWRST, (uint8_t)bits);
    while (rd8(B + SWRST) & bits) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    return 0;
}

int host_clock(uint32_t div)
{
    uint32_t n = TMO(100);

    wr16(B + CLOCK, rd16(B + CLOCK) & ~4u);             /* card clock off first: the divider may only change after that */
    wr16(B + CLOCK, 0);
    wr16(B + CLOCK, (uint16_t)((div & 0xFFu) << 8 | (div >> 8) << 6 | 1u));
    while (!(rd16(B + CLOCK) & 2u)) {                  /* internal clock stable */
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    wr16(B + CLOCK, rd16(B + CLOCK) | 4u);              /* card clock on */
    return 0;
}

int host_init(void)
{
    chip_emmc_clock_on();
    if (KW_CHIP_ERRATUM_EMMC_RESET_TWICE)
        reset(1);                                       /* the first reset does not count: how it ends does not matter */
    if (reset(1))                                       /* all */
        return -1;
    chip_emmc_glue();                                   /* vendor area, card detect: PLACEHOLDER hook */
    wr8(B + TIMEOUT, 0x0E);
    wr8(B + POWER, KW_CHIP_EMMC_PWR);
    wr32(B + INT_STS_EN, 0x007F0033u);                /* nothing latches without it, also when polling */
    wr32(B + INT_SIG_EN, 0);
    return host_clock(KW_CHIP_EMMC_DIV_ID);
}

int host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp)
{
    uint32_t n = TMO(1000), busy = ((cmd >> 16) & 3u) == 3u;

    while (rd32(B + PRESENT) & ((cmd & 0x00200000u) || busy ? 3u : 1u)) {  /* inhibit CMD (and DAT) */
        chip_wdt_kick();
        if (!--n)
            goto fail;
    }
    wr32(B + INT_STS, 0xFFFFFFFFu);
    wr32(B + BLK, 0x00010200u);                       /* 512 bytes, one block */
    wr32(B + ARG, arg);
    wr32(B + XFER_CMD, cmd);                          /* the write of the command byte launches */
    if (wait_int(INT_CMD, 1000))
        goto fail;
    if (resp)
        *resp = rd32(B + RESP);
    if (busy && wait_int(INT_XFER, 3000))               /* transfer complete = end of busy */
        goto fail;
    return 0;
fail:
    reset(6);                                           /* CMD and DAT lines */
    return -1;
}

int host_read512(uint8_t *dst)
{
    uint32_t *p = (uint32_t *)(void *)dst, i;

    if (wait_int(INT_RRDY, 1000))
        goto fail;
    for (i = 0; i < 128; i++)
        *p++ = rd32(B + BUF);
    if (!wait_int(INT_XFER, 1000))
        return 0;
fail:
    reset(6);
    return -1;
}
