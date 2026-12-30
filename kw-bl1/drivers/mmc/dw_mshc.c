/* kw-bl1: driver "dw_mshc", class mmc: Synopsys DW MSHC (legacy IP), polling, 1 bit, single blocks. "base" in the functions
 * below is the address of the registers.
 * kw-bl1의 mmc 클래스 드라이버 "dw_mshc"는 Synopsys DW MSHC(기존 IP)를 폴링, 1비트, 단일 블록 방식으로 사용한다. 아래 함수의
 * "base"는 레지스터 주소다. */
#include <kw/driver.h>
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
#define INT_CERR    0x1142u             /* HLE, RTO, RCRC, RE / HLE, RTO, RCRC, RE 플래그 */
#define INT_DERR    0xAA80u             /* EBE, SBE, FRUN, DRTO, DCRC / EBE, SBE, FRUN, DRTO, DCRC 플래그 */
#define ST_BUSY     0x0200u

static int wait_clear(uint32_t base, uint32_t off, uint32_t mask, uint32_t n)
{
    while (rd32(base + off) & mask) {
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
    wr32(base + CMD, CMD_START | CMD_UPD_CLK);          /* at once: it must be taken while a device holds DAT0 low
                                                         * 장치가 DAT0을 낮게 유지하는 동안에도 받아야 하므로 즉시 처리한다 */
    return wait_clear(base, CMD, CMD_START, TMO(100));
}

static int dw_mshc_set_clock(const struct kw_device *dev, uint32_t div)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    wr32(base + CLKENA, 0);             /* never a wait for "not busy" here: a device that was cut
                                         * 여기서는 busy 해제를 기다리지 않는다. 블록 도중에 중단된 장치는 */
    if (upd_clk(base))                  /* off inside a block lets DAT0 go only when clocks come
                                         * 클럭이 들어와야 DAT0을 놓기 때문이다 */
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
    wr32(base + CTRL, 7);               /* controller, FIFO and DMA reset / 컨트롤러, FIFO와 DMA 리셋 */
    if (wait_clear(base, CTRL, 7, TMO(100)))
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
    if (wait_clear(base, CMD, CMD_START, TMO(100)) || wait_int(base, INT_CD, 0x1000u) || (rd32(base + RINTSTS) & INT_CERR))
        return -1;
    if (resp)
        *resp = rd32(base + RESP0);
    if (word & CMD_DATA)
        return 0;
    return wait_clear(base, STATUS, ST_BUSY, TMO(3000));    /* R1b: the IP does not signal the end of busy
                                                             * R1b에서 이 IP는 busy 종료를 알리지 않는다 */
}

static int dw_mshc_read512(const struct kw_device *dev, uint8_t *dst)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;
    uint32_t *p = (uint32_t *)(void *)dst, left = 128, n = TMO(1000), filled;

    while (left) {
        if (rd32(base + RINTSTS) & INT_DERR)
            return -1;
        filled = (rd32(base + STATUS) >> 17) & 0x1FFFu;
        if (!filled) {
            kw_wdt_feed();
            if (!--n)
                return -1;
            continue;
        }
        for (; filled && left; filled--, left--)
            *p++ = rd32(base + c->fifo);
    }
    return wait_int(base, INT_DTO, INT_DERR);
}

static int dw_mshc_write512(const struct kw_device *dev, const uint8_t *src)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;
    const uint32_t *p = (const uint32_t *)(const void *)src;
    uint32_t left = 128, n = TMO(1000);

    while (left) {
        if (rd32(base + RINTSTS) & INT_DERR)
            return -1;
        if (rd32(base + STATUS) & 8u) { /* FIFO full / FIFO가 가득 찼다. */
            kw_wdt_feed();
            if (!--n)
                return -1;
            continue;
        }
        wr32(base + c->fifo, *p++);
        left--;
    }
    if (wait_int(base, INT_DTO, INT_DERR))
        return -1;
    return wait_clear(base, STATUS, ST_BUSY, TMO(3000));
}

const struct kw_mmc_ops dw_mshc_api = {
    .init = dw_mshc_init,
    .set_clock = dw_mshc_set_clock,
    .cmd = dw_mshc_cmd,
    .read512 = dw_mshc_read512,
    .write512 = dw_mshc_write512,
    .word = {
        [KW_MMC_CMD0_INIT] = HC_CMD0_INIT,
        [KW_MMC_CMD0] = HC_CMD0,
        [KW_MMC_CMD1] = HC_CMD1,
        [KW_MMC_CMD2] = HC_CMD2,
        [KW_MMC_CMD3] = HC_CMD3,
        [KW_MMC_CMD6] = HC_CMD6,
        [KW_MMC_CMD7] = HC_CMD7,
        [KW_MMC_CMD13] = HC_CMD13,
        [KW_MMC_CMD17] = HC_CMD17,
        [KW_MMC_CMD23] = HC_CMD23,
        [KW_MMC_CMD24] = HC_CMD24,
        [KW_MMC_CMD25] = HC_CMD25,
    },
};
