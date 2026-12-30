/* kw-rom: eMMC host Synopsys DW MSHC (the older IP, registers of its own), polling, one data line, single blocks, no
 * DMA. FIFOTH is never written, so a later stage can still read the FIFO depth from its reset value; the FIFO is
 * emptied by its fill count, and when it is full the controller stops the card clock: nothing is lost.
 * After a reset of the SoC alone the device may hold DAT0 low until it gets clock edges, so nothing here waits for
 * "not busy" before a command got its answer.
 * kw-rom의 eMMC 호스트 Synopsys DW MSHC다. 자체 레지스터를 쓰는 구형 IP로 폴링, 데이터 라인 하나, 단일 블록을 쓰며 DMA는 쓰지
 * 않는다. 다음 단계에서 리셋값으로 FIFO 깊이를 읽을 수 있도록 FIFOTH에는 전혀 쓰지 않는다. 채워진 개수만큼 FIFO를 비우며
 * FIFO가 가득 차면 컨트롤러가 카드 클럭을 멈추므로 데이터가 유실되지 않는다. SoC만 리셋되면 장치가 클럭 에지를 받을 때까지
 * DAT0을 낮게 유지할 수 있다. 따라서 명령 응답을 받기 전에는 busy 해제를 기다리지 않는다. */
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

/* Always inline: otherwise the number of calls decides, and a chip with an erratum, which has one more, would get other code
 * in functions that have nothing to do with it.
 * 항상 인라인으로 둔다. 그렇지 않으면 호출 횟수로 인라인 여부가 결정돼 정오표 처리로 호출이 하나 더 있는 칩에서는 무관한
 * 함수의 코드까지 달라진다. */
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
    wr32(base + CMD, CMD_START | CMD_UPD_CLK);          /* at once: it must be taken while a device holds DAT0 low
                                                         * 장치가 DAT0을 낮게 유지하는 동안에도 받아야 하므로 즉시 처리한다 */
    return wait_clear(base + CMD, CMD_START, TMO(100));
}

static int dw_mshc_set_clock(const struct kw_device *dev, uint32_t div)
{
    const struct dw_mshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    wr32(base + CLKENA, 0);                             /* never a wait for "not busy" here: a device that was cut
                                                         * 여기서는 busy 해제를 기다리지 않는다. 블록 도중에 중단된 장치는 */
    if (upd_clk(base))                                  /* off inside a block lets DAT0 go only when clocks come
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
    if (KW_DT_DW_MSHC_ERRATUM_RESET_TWICE) {            /* the first reset does not count: how it ends does not matter
                                                         * 첫 리셋은 결과가 중요하지 않아 횟수에 넣지 않는다 */
        wr32(base + CTRL, 7);
        wait_clear(base + CTRL, 7, TMO(100));
    }
    wr32(base + CTRL, 7);                               /* controller, FIFO and DMA reset / 컨트롤러, FIFO와 DMA 리셋 */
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
    return wait_clear(base + STATUS, ST_BUSY, TMO(3000)); /* R1b: the IP does not signal the end of busy
                                                           * R1b에서 이 IP는 busy 종료를 알리지 않는다 */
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
