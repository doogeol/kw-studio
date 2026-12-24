/* kw-rom: eMMC host Synopsys DW MSHC (the older IP, registers of its own), polling, one data line, single blocks, no
 * DMA. FIFOTH is never written, so a later stage can still read the FIFO depth from its reset value; the FIFO is
 * emptied by its fill count, and when it is full the controller stops the card clock: nothing is lost.
 * After a reset of the SoC alone the device may hold DAT0 low until it gets clock edges, so nothing here waits for
 * "not busy" before a command got its answer. */
#include "rom.h"
#define R(off)    rd32(KW_CHIP_EMMC_BASE + (off))
#define W(off, v) wr32(KW_CHIP_EMMC_BASE + (off), (v))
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

static int wait_clear(uint32_t off, uint32_t mask, uint32_t n)
{
    while (R(off) & mask) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    return 0;
}

static int wait_int(uint32_t mask, uint32_t err)
{
    uint32_t n = TMO(1000), st;

    while (!((st = R(RINTSTS)) & mask)) {
        chip_wdt_kick();
        if ((st & err) || !--n)
            return -1;
    }
    return (st & err) ? -1 : 0;
}

static int upd_clk(void)
{
    W(CMD, CMD_START | CMD_UPD_CLK);                    /* at once: it must be taken while a device holds DAT0 low */
    return wait_clear(CMD, CMD_START, TMO(100));
}

int host_clock(uint32_t div)
{
    W(CLKENA, 0);                                       /* never a wait for "not busy" here: a device that was cut */
    if (upd_clk())                                      /* off inside a block lets DAT0 go only when clocks come */
        return -1;
    W(CLKDIV, div);
    W(CLKSRC, 0);
    if (upd_clk())
        return -1;
    W(CLKENA, 1);
    return upd_clk();
}

int host_init(void)
{
    chip_emmc_clock_on();
    W(PWREN, 1);
    if (KW_CHIP_ERRATUM_EMMC_RESET_TWICE) {             /* the first reset does not count: how it ends does not matter */
        W(CTRL, 7);
        wait_clear(CTRL, 7, TMO(100));
    }
    W(CTRL, 7);                                         /* controller, FIFO and DMA reset */
    if (wait_clear(CTRL, 7, TMO(100)))
        return -1;
    W(RINTSTS, 0xFFFFFFFFu);
    W(INTMASK, 0);
    W(TMOUT, 0xFFFFFFFFu);
    W(CTYPE, 0);
    W(BLKSIZ, 512);
    W(BYTCNT, 512);
    return host_clock(KW_CHIP_EMMC_DIV_ID);
}

int host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp)
{
    W(RINTSTS, 0xFFFFFFFFu);
    W(CMDARG, arg);
    W(CMD, cmd | CMD_START | CMD_HOLD);
    if (wait_clear(CMD, CMD_START, TMO(100)) || wait_int(INT_CD, 0x1000u) || (R(RINTSTS) & INT_CERR))
        return -1;
    if (resp)
        *resp = R(RESP0);
    if (cmd & CMD_DATA)
        return 0;
    return wait_clear(STATUS, ST_BUSY, TMO(3000));      /* R1b: the IP does not signal the end of busy */
}

int host_read512(uint8_t *dst)
{
    uint32_t *p = (uint32_t *)(void *)dst, left = 128, n = TMO(1000), c;

    while (left) {
        if (R(RINTSTS) & INT_DERR)
            return -1;
        c = (R(STATUS) >> 17) & 0x1FFFu;
        if (!c) {
            chip_wdt_kick();
            if (!--n)
                return -1;
            continue;
        }
        for (; c && left; c--, left--)
            *p++ = R(KW_CHIP_EMMC_FIFO);
    }
    return wait_int(INT_DTO, INT_DERR);
}
