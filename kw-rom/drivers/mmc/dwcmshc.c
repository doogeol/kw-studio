/* kw-rom: eMMC host Synopsys DWC_mshc (SDHCI register set), polling, one data line, single blocks, no DMA.
 * No status bit latches before INT_STS_EN is written, also for polling. A failed command resets the CMD and DAT
 * lines. The vendor area of the IP and the card detect input differ between SoCs: soc_emmc_glue().
 * kw-rom의 eMMC 호스트 Synopsys DWC_mshc(SDHCI 레지스터 세트)다. 폴링, 데이터 라인 하나와 단일 블록을 쓰며 DMA는 쓰지 않는다.
 * 폴링할 때도 INT_STS_EN을 쓰기 전에는 상태 비트가 래치되지 않는다. 명령이 실패하면 CMD와 DAT 라인을 리셋한다. IP의 벤더
 * 영역과 카드 감지 입력은 SoC마다 다르다(soc_emmc_glue() 참고). */
#include <kw/driver.h>
#include <kw/drivers/mmc.h>
#include "dwcmshc.h"

enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, POWER = 0x29, CLOCK = 0x2C,
       TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
#define INT_CMD   0x0001u
#define INT_XFER  0x0002u
#define INT_RRDY  0x0020u
#define INT_ERR   0x8000u

static int wait_int(uint32_t base, uint32_t mask, uint32_t ms)
{
    uint32_t n = TMO(ms), st;

    while (!((st = rd32(base + INT_STS)) & (mask | INT_ERR))) {
        kw_wdt_feed();
        if (!--n)
            return -1;
    }
    wr32(base + INT_STS, mask);                         /* W1C: only the bit waited for / W1C 방식으로 기다리던 비트만 지운다 */
    return (st & INT_ERR) ? -1 : 0;
}

static int reset(uint32_t base, uint32_t bits)
{
    uint32_t n = TMO(100);

    wr8(base + SWRST, (uint8_t)bits);
    while (rd8(base + SWRST) & bits) {
        kw_wdt_feed();
        if (!--n)
            return -1;
    }
    return 0;
}

static int dwcmshc_set_clock(const struct kw_device *dev, uint32_t div)
{
    const struct dwcmshc_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(100);

    wr16(base + CLOCK, rd16(base + CLOCK) & ~4u);       /* card clock off first: the divider may only change after that
                                                         * 분주기는 카드 클럭을 끈 뒤에만 바꿀 수 있어 클럭부터 끈다 */
    wr16(base + CLOCK, 0);
    wr16(base + CLOCK, (uint16_t)((div & 0xFFu) << 8 | (div >> 8) << 6 | 1u));
    while (!(rd16(base + CLOCK) & 2u)) {                /* internal clock stable / 내부 클럭이 안정됨 */
        kw_wdt_feed();
        if (!--n)
            return -1;
    }
    wr16(base + CLOCK, rd16(base + CLOCK) | 4u);        /* card clock on / 카드 클럭 켜기 */
    return 0;
}

static int dwcmshc_init(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *c = dev->cfg;
    uint32_t base = c->base;

    soc_emmc_clock_on();
    if (KW_DT_DWCMSHC_ERRATUM_RESET_TWICE)
        reset(base, 1);                                 /* the first reset does not count: how it ends does not matter
                                                         * 첫 리셋은 결과가 중요하지 않아 횟수에 넣지 않는다 */
    if (reset(base, 1))                                 /* all / 전체 */
        return -1;
    soc_emmc_glue();                                    /* vendor area, card detect: PLACEHOLDER hook
                                                         * 벤더 영역과 카드 감지용 PLACEHOLDER 훅 */
    wr8(base + TIMEOUT, 0x0E);
    wr8(base + POWER, c->pwr);
    wr32(base + INT_STS_EN, 0x007F0033u);               /* nothing latches without it, also when polling
                                                         * 폴링할 때도 이것이 없으면 아무것도 래치되지 않는다 */
    wr32(base + INT_SIG_EN, 0);
    return dwcmshc_set_clock(dev, c->mmc.div_id);
}

static int dwcmshc_cmd(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp)
{
    const struct dwcmshc_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(1000), busy = ((word >> 16) & 3u) == 3u;

    while (rd32(base + PRESENT) & ((word & 0x00200000u) || busy ? 3u : 1u)) { /* inhibit CMD (and DAT) / CMD와 DAT 억제 */
        kw_wdt_feed();
        if (!--n)
            goto fail;
    }
    wr32(base + INT_STS, 0xFFFFFFFFu);
    wr32(base + BLK, 0x00010200u);                      /* 512 bytes, one block / 512바이트, 한 블록 */
    wr32(base + ARG, arg);
    wr32(base + XFER_CMD, word);                        /* the write of the command byte launches / 명령 바이트를 쓰면 시작한다 */
    if (wait_int(base, INT_CMD, 1000))
        goto fail;
    if (resp)
        *resp = rd32(base + RESP);
    if (busy && wait_int(base, INT_XFER, 3000))         /* transfer complete = end of busy / 전송 완료는 busy가 끝났다는 뜻이다 */
        goto fail;
    return 0;
fail:
    reset(base, 6);                                     /* CMD and DAT lines / CMD와 DAT 라인 */
    return -1;
}

static int dwcmshc_read512(const struct kw_device *dev, uint8_t *dst)
{
    const struct dwcmshc_cfg *c = dev->cfg;
    uint32_t base = c->base, *p = (uint32_t *)(void *)dst, i;

    if (wait_int(base, INT_RRDY, 1000))
        goto fail;
    for (i = 0; i < 128; i++)
        *p++ = rd32(base + BUF);
    if (!wait_int(base, INT_XFER, 1000))
        return 0;
fail:
    reset(base, 6);
    return -1;
}

const struct kw_mmc_ops dwcmshc_api = {
    .init = dwcmshc_init, .set_clock = dwcmshc_set_clock, .cmd = dwcmshc_cmd, .read512 = dwcmshc_read512,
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
