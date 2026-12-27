/* Driver of the Synopsys DesignWare Mobile Storage Host Controller, "snps,dw-mshc", for one eMMC device. The words of a data
 * phase are moved by the interrupt handler, or by the internal DMA (KW_CFG_MMC_DMA). The controller sends no command of its
 * own: no auto-stop.
 * eMMC 장치 하나를 위한 Synopsys DesignWare Mobile Storage Host Controller("snps,dw-mshc") 드라이버다. 데이터 단계의 워드는
 * 인터럽트 핸들러 또는 내부 DMA(KW_CFG_MMC_DMA)가 옮긴다. 컨트롤러가 스스로 명령을 보내지 않으므로 자동 정지는 없다. */
#include <string.h>
#include <kw/drivers/clock.h>
#include <kw/guard.h>
#include <kw/dtcfg/dw_mshc.h>
#include "mmc/dw_mshc.h"
#include "mmc/dw_mshc_regs.h"
#include "mmc/mmc_owner.h"

#define DW_PH_IDLE  0u              /* no request / 요청 없음 */
#define DW_PH_CMD   1u              /* waiting for Command Done / Command Done 대기 중 */
#define DW_PH_DATA  2u              /* waiting for the last word and Data Transfer Over
                                     * 마지막 워드와 Data Transfer Over 대기 중 */
#define DW_PH_DONE  3u              /* over; the thread cleans up / 끝났다. 스레드가 정리한다. */
#define DW_PH_OFF   4u              /* clocks may be gated before the core drains the interrupt line
                                     * 코어가 인터럽트 선을 비우기 전에 클록이 차단될 수 있다. */

#define DW_ST_CLOCKS 1u             /* bits of dw_mshc_data.state / dw_mshc_data.state의 비트 */
#define DW_ST_MAPPED 2u

#define DW_RUN_WORDS 128u           /* most words per run of the handler: one block
                                     * 핸들러를 한 번 실행할 때 옮기는 최대 워드 수는 한 블록이다. */
#define DW_RSP_US    10000u         /* the response: 64 card clocks, and the 80 clocks before the first command
                                     * 응답에는 카드 클록 64회, 첫 명령 전에는 클록 80회가 필요하다. */

/* ---- one step -------------------------------------------------------------------------------------------------------
 * 한 단계 */
/* Waits up to 10 ms, in pieces that stay below the limit of a spinning wait.
 * 바쁜 대기의 한도를 넘지 않게 나누어 최대 10 ms까지 기다린다. */
static int dw_poll(uintptr_t reg, uint32_t mask, uint32_t value)
{
    uint32_t i;

    for (i = 0; i < 10u; i++)
        if (kw_reg_poll32(reg, mask, value, 1000u) == KW_OK)
            return KW_OK;
    return KW_ETIMEOUT;
}

/* Hands a command word to the controller: the only place that sets the start bit. HLE is clear at entry. A command that the
 * controller drops, which HLE says whatever the start bit reads, is issued again.
 * 컨트롤러에 명령 워드를 넘긴다. 시작 비트를 설정하는 유일한 곳이다. 진입 시 HLE는 꺼져 있다. 시작 비트 값과 상관없이 HLE가
 * 켜지면 컨트롤러가 명령을 버린 것이므로 다시 보낸다. */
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
 * again, the command must not wait for the end of that.
 * 클록 레지스터 값을 적용한다. 장치가 DAT0을 저레벨로 잡고 있어도 명령이 해제를 기다리면 안 된다. 멈춘 장치를 다시 식별할 때만
 * 이런 상황이 생긴다. */
static int dw_clock_cmd(uintptr_t b)
{
    kw_reg_write32(b + DW_RINTSTS, DW_INT_HLE);
    return dw_issue(b, (kw_reg_read32(b + DW_STATUS) & DW_STATUS_BUSY) != 0u ? DW_CLOCK_CMD & ~DW_CMD_WAIT_PRV : DW_CLOCK_CMD);
}

/* ---- the internal DMA ------------------------------------------------------------------------------------------------
 * 내부 DMA */
#if KW_CFG_MMC_DMA
/* Behind dw_mshc_hw_init(). The table of descriptors is mapped once and stays so while the device is suspended.
 * dw_mshc_hw_init() 뒤에 수행한다. 디스크립터 표는 한 번 매핑하고 장치가 중단된 동안에도 유지한다. */
static int dw_dma_setup(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    struct dw_mshc_data *d = dev->data;
    int r;

    if ((cfg->flags & DW_MSHC_F_INTERNAL_DMA) == 0u || (kw_reg_read32(cfg->res.base + DW_HCON) & DW_HCON_ADDR64) != 0u)
        return KW_OK;               /* the handler moves the words / 핸들러가 워드를 옮긴다. */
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
 * handler of a polled request.
 * 데이터가 있는 요청의 버퍼를 DMA에 넘긴다. 여기서부터 컨트롤러가 리셋을 확인할 때까지 버퍼는 컨트롤러 소유다. 0이면 정렬
 * 문제나 버스 마스터용 메모리 부족으로 버퍼를 넘길 수 없어 핸들러가 워드를 옮긴다. KW_EGUARD면 디스크립터가 버퍼와 일치하지
 * 않아 DMA를 시작하지 않았다. 호출자의 스택 프레임 위에 폴링 요청의 핸들러가 쌓이므로 이 함수를 호출자와 분리한다. */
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
        /* Each piece has a descriptor of its own and begins where the last one ended; the last one ends with the buffer, below.
         * 조각마다 디스크립터 하나를 쓰며 앞 조각이 끝난 곳에서 시작한다. 아래에서 마지막 조각이 버퍼 끝에 맞게 끝나는지
         * 확인한다. */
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

/* 1: the internal DMA was stopped by an error of the bus. No reset of the DMA brings it back, only that of the controller.
 * 1이면 버스 오류로 내부 DMA가 멈췄다. DMA 리셋으로는 복구되지 않고 컨트롤러를 리셋해야 한다. */
static int dw_dma_halted(const struct kw_device *dev)
{
    return ((const struct dw_mshc_data *)dev->data)->dma != 0u &&
           (kw_reg_read32(((const struct dw_mshc_cfg *)dev->cfg)->res.base + DW_IDSTS) & DW_IDSTS_FBE) != 0u;
}

/* The DMA has stopped: at the end of the data, or by the reset that dw_cleanup() has seen confirmed.
 * 데이터가 끝났거나 dw_cleanup()이 리셋 완료를 확인해 DMA가 멈췄다. */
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

/* The internal DMA has not confirmed a stop: the clocks are off for good, and no register may be touched.
 * 내부 DMA가 정지를 확인하지 않았다. 클록을 영구히 껐으며 어떤 레지스터에도 접근하면 안 된다. */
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

/* ---- controller -------------------------------------------------------------------------------------------------------
 * 컨트롤러 */
int dw_mshc_hw_init(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    const uintptr_t b = cfg->res.base;
    struct dw_mshc_data *d = dev->data;
    uint32_t v = kw_reg_read32(b + DW_VERID), half;
    int r;

    /* Nothing else of VERID is tested: its upper half is not the same in every part.
     * 부품마다 상위 절반이 달라 VERID의 다른 부분은 검사하지 않는다. */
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
    /* Half of the FIFO is the trigger in both directions; the burst of the internal DMA must divide it.
     * 양방향 모두 FIFO의 절반이 트리거 기준이다. 이 값은 내부 DMA 버스트 길이의 배수여야 한다. */
    half = d->fifo_depth / 2u;
    kw_reg_write32(b + DW_FIFOTH, KW_FIELD_PREP(DW_FIFOTH_MSIZE, half % 8u == 0u ? 2u : 0u) |
                   KW_FIELD_PREP(DW_FIFOTH_RX_WMARK, half - 1u) | KW_FIELD_PREP(DW_FIFOTH_TX_WMARK, half));
    /* The reset has undone what an earlier clock command did: another one is needed, also to switch the clock off.
     * 리셋으로 이전 클록 명령의 효과가 사라졌다. 클록을 끌 때도 명령을 다시 보내야 한다. */
    d->host.actual_hz = 0u;
    kw_reg_write32(b + DW_CLKENA, 0u);
    kw_reg_write32(b + DW_CLKSRC, 0u);
    r = dw_clock_cmd(b);
    if (r != KW_OK)
        return r;
    kw_reg_write32(b + DW_CTYPE, DW_CTYPE_1BIT);
    kw_reg_write32(b + DW_RST_N, 1u);
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN);        /* INTMASK is 0 while no request runs
                                                         * 요청이 실행 중이 아니면 INTMASK는 0이다. */
    return KW_OK;
}

/* Behind a request that failed: the controller idle, the FIFO empty, no cause pending. The handler is harmless here, since
 * everything is masked. The device is left as it is. Thread, no spinlock held.
 * KW_OK: the internal DMA has stopped. KW_ETIMEOUT: nothing says so.
 * 요청 실패 뒤 컨트롤러를 유휴 상태로 만들고 FIFO와 대기 중인 원인 비트를 비운다. 모두 마스킹되어 있어 핸들러가 실행되어도
 * 안전하다. 장치는 그대로 둔다. 스핀락을 잡지 않은 스레드에서 호출한다. KW_OK면 내부 DMA가 멈췄고 KW_ETIMEOUT이면 정지를
 * 확인하지 못했다. */
static int dw_cleanup(const struct kw_device *dev)
{
    const uintptr_t b = ((const struct dw_mshc_cfg *)dev->cfg)->res.base;
    const int halted = dw_dma_halted(dev);
#if KW_CFG_MMC_DMA
    uint32_t v;
    int r;

    kw_reg_write32(b + DW_BMOD, 0u);                    /* with bit 25 of CTRL below: off by its own switches, then the resets
                                                         * 아래 CTRL의 비트 25와 함께 자체 스위치로 먼저 끈 뒤 리셋한다. */
#endif
    kw_reg_write32(b + DW_CTRL, DW_CTRL_INT_EN | DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET);
    /* An error of the response may be visible before the command has ended. Its Command Done has to come before the causes
     * are cleared below: later it would end the next request.
     * 명령이 끝나기 전에 응답 오류가 보일 수 있다. 아래에서 원인 비트를 지우기 전에 이 명령의 Command Done이 와야 한다. 늦게
     * 오면 다음 요청을 끝내 버린다. */
    if (dw_poll(b + DW_CTRL, DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET, 0u) != KW_OK ||
        dw_poll(b + DW_STATUS, DW_STATUS_CMD_FSM, 0u) != KW_OK ||
        halted || (kw_reg_read32(b + DW_STATUS) & DW_STATUS_FSM_BUSY) != 0u || (kw_reg_read32(b + DW_CMD) & DW_CMD_START) != 0u) {
        /* Still at work, or a command that was never taken. The registers survive this reset, the clock does not.
         * 아직 작업 중이거나 명령을 받지 못했다. 이 리셋 뒤에도 레지스터 값은 유지되지만 클록은 유지되지 않는다. */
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
     * the register that is never 0 comes last.
     * 컨트롤러가 여전히 응답하는 상태에서 정지를 확인해야 한다. 클록이 없으면 리셋 비트를 포함해 모든 값이 0으로 읽힌다.
     * 그래서 절대 0이 아닌 레지스터를 마지막에 읽는다. */
    v = kw_reg_read32(b + DW_VERID);
    return v + 1u > 1u ? r : KW_ETIMEOUT;               /* neither 0 nor all ones / 0도 아니고 모든 비트가 1인 값도 아니다. */
#else
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    return KW_OK;
#endif
}

/* The start bit is clear, or is made so. Left over from a clock setting that failed it would lock the registers, and the next
 * command would go out with an old argument.
 * 시작 비트가 지워졌는지 확인하고 남아 있으면 지운다. 실패한 클록 설정에서 이 비트가 남으면 레지스터가 잠겨 다음 명령에 이전
 * 인수가 실린다. */
static int dw_ready(const struct kw_device *dev)
{
    const uintptr_t cmd = ((const struct dw_mshc_cfg *)dev->cfg)->res.base + DW_CMD;

    if ((kw_reg_read32(cmd) & DW_CMD_START) == 0u)
        return KW_OK;
    (void)dw_cleanup(dev);                              /* no request, no buffer / 요청도 버퍼도 없다. */
    return (kw_reg_read32(cmd) & DW_CMD_START) == 0u ? KW_OK : KW_ETIMEOUT;
}

/* ---- interrupt handler, also the polling routine of kw_drv_wait() -----------------------------------------------------
 * 인터럽트 핸들러. kw_drv_wait()의 폴링 루틴으로도 쓴다. */
/* Moves up to one block of words, as many as the FIFO has, or has room for.
 * FIFO에 있거나 들어갈 수 있는 만큼 최대 한 블록의 워드를 옮긴다. */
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
        kw_reg_write32(b + DW_INTMASK, DW_INT_DMA);     /* TXDR stays high while the device is busy: it would storm
                                                         * 장치가 사용 중이면 TXDR가 계속 높게 유지되어 인터럽트가 쏟아진다. */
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
            kw_reg_write32(b + DW_INTMASK, 0u);         /* a level of the FIFO would come back at once
                                                         * FIFO 레벨 조건이 즉시 다시 걸린다. */
            kw_reg_write32(b + DW_RINTSTS, st);
        }
        kw_drv_spin_unlock(&d->host.irq_lock, key);
        return st != 0u;
    }
    /* Events: exactly what was read. RXDR and TXDR follow a level and are cleared behind their service; DTO stays pending
     * until the last word of a read has left the FIFO, so that it calls this handler again.
     * 이벤트는 읽은 그대로 처리한다. RXDR와 TXDR는 레벨에 따라 바뀌므로 처리 뒤 지운다. 읽기의 마지막 워드가 FIFO에서 나갈
     * 때까지 DTO를 대기 상태로 두어 이 핸들러가 다시 호출되게 한다. */
    kw_reg_write32(b + DW_RINTSTS, st & ~(DW_INT_RXDR | DW_INT_TXDR | DW_INT_DTO));

    /* The errors count whenever they are seen: that of a response may come before its Command Done.
     * 오류는 보이는 즉시 반영한다. 응답 오류가 Command Done보다 먼저 올 수 있다. */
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
            n = dw_move(b, d, is_read);                 /* whatever the cause was / 원인과 관계없이 처리한다. */
        if ((st & DW_INT_DTO) != 0u) {
            if (d->words == 0u)
                d->phase = DW_PH_DONE;
            else if (n == 0u || !is_read)
                err = KW_MMC_ERR_FIFO;                  /* over, with words that nobody has moved
                                                         * 끝났지만 옮기지 않은 워드가 남았다. */
        }
    }
    kw_reg_write32(b + DW_RINTSTS, st & (DW_INT_RXDR | DW_INT_TXDR));
#if KW_CFG_MMC_DMA
    /* Not cleared here: dw_cleanup() looks at it, too, and dw_dma_start() clears it for the next transfer.
     * dw_cleanup()도 이 값을 확인하고 다음 전송을 위해 dw_dma_start()가 지우므로 여기서는 지우지 않는다. */
    if (d->dma != 0u && (kw_reg_read32(b + DW_IDSTS) & (DW_IDSTS_FBE | DW_IDSTS_DU | DW_IDSTS_CES)) != 0u)
        err |= KW_MMC_ERR_FIFO;
#endif
    if (err != 0u) {
        req->err |= (uint8_t)err;
        d->phase = DW_PH_DONE;                          /* behind an error DTO may never come
                                                         * 오류 뒤에는 DTO가 오지 않을 수도 있다. */
    }
    if (d->phase == DW_PH_DONE) {
        kw_reg_write32(b + DW_INTMASK, 0u);
        kw_drv_wake(&d->host.wait);
    }
    kw_drv_spin_unlock(&d->host.irq_lock, key);
    return 1;
}

/* ---- stop: also for a controller that does not answer -------------------------------------------------------------------
 * 응답하지 않는 컨트롤러까지 정지시키기 */
/* 1: the bus clock of the node is a clock that can be switched off, and it is off.
 * 1이면 노드의 버스 클록은 끌 수 있는 클록이며 현재 꺼져 있다. */
static int dw_clocks_off(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    struct dw_mshc_data *d = dev->data;
    int r;

    if (KW_CFG_MMC_DMA && (d->state & DW_ST_CLOCKS) == 0u)
        return 0;                                       /* dw_stuck() has done it / dw_stuck()이 이미 처리했다. */
    (void)kw_clk_disable(&cfg->clk_ciu);
    r = kw_clk_disable(&cfg->res.clk);
    d->state &= (uint8_t)~DW_ST_CLOCKS;
    return cfg->res.clk.dev != NULL && r == KW_OK;
}

/* Interrupts masked, card clock off. No request runs.
 * 인터럽트는 마스킹되었고 카드 클록은 꺼졌다. 진행 중인 요청이 없다. */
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
 * never comes back. The handler is masked first.
 * 내부 DMA가 정지를 확인하지 않았다. DMA의 협조 없이 버스 접근을 막을 수 있는 수단은 버스 클록뿐이다. 먼저 핸들러를 마스킹하고
 * 클록을 끈 뒤 다시 켜지 않는다. */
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

/* ---- operations: the lock of the host is held ---------------------------------------------------------------------------
 * 호스트 잠금을 잡고 실행하는 작업 */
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
        cw |= DW_CMD_CRC;                               /* the index is checked with it / 인덱스도 함께 검사한다. */
    if ((req->flags & KW_MMC_F_INIT) != 0u)
        cw |= DW_CMD_INIT;
    if (data != 0u)
        cw |= data == KW_MMC_DATA_WRITE ? DW_CMD_DATA | DW_CMD_WRITE : DW_CMD_DATA;
    /* The stop and the status command are sent while an earlier transfer may still hang.
     * 이전 전송이 아직 멈춰 있을 수 있는 상태에서 정지 명령과 상태 명령을 보낸다. */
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
    /* Not under the lock: the cache of 32 KiB may take a while, and without a request the handler does not look at it.
     * 32 KiB의 캐시 처리에 시간이 걸릴 수 있고 요청이 없으면 핸들러가 접근하지 않으므로 잠금 밖에서 처리한다. */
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
        /* From here on the handler works. No lock: it touches nothing as long as everything is masked.
         * 여기서부터 핸들러가 동작한다. 모두 마스킹된 동안에는 아무것도 건드리지 않으므로 잠금을 잡지 않는다. */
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
    dw_dma_end(dev, req);                               /* behind a reset that the controller has confirmed
                                                         * 컨트롤러가 리셋을 확인한 뒤 */
    if (req->err == 0u)
        return KW_OK;
    return (req->err & (KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_DATA_TIMEOUT | KW_MMC_ERR_HOST)) != 0u ? KW_ETIMEOUT : KW_EIO;
}

/* The timing needs no setting: up to 52 MHz the hold register, bit 29 of every command word, serves both.
 * 타이밍은 별도 설정이 필요 없다. 52 MHz까지는 모든 명령 워드의 비트 29로 지정하는 홀드 레지스터가 두 경우를 모두 처리한다. */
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
        (void)dw_cleanup(dev);                          /* a transfer that hangs: a clock command would wait for its end
                                                         * 전송이 멈춰 있다. 클록 명령을 보내면 전송이 끝나기를 기다리게 된다. */
    r = dw_ready(dev);
    if (r != KW_OK)
        return r;
    if (ios->power == KW_MMC_POWER_OFF || ios->clock_hz == 0u) {
        d->host.actual_hz = 0u;
        kw_reg_write32(b + DW_CLKENA, 0u);
        return dw_clock_cmd(b);
    }
    in = kw_clk_get_rate(&cfg->clk_ciu);
    div = ios->clock_hz >= in ? 0u : (in + 2u * ios->clock_hz - 1u) / (2u * ios->clock_hz);     /* never too fast
         * 제한 속도를 절대 넘기지 않는다. */
    if (div > 255u)
        return KW_EINVAL;
    if (d->host.actual_hz == 0u || div != d->div) {
        d->host.actual_hz = 0u;                         /* a change that fails half-way is made anew by the next call
                                                         * 도중에 실패한 변경은 다음 호출 때 처음부터 다시 한다. */
        kw_reg_write32(b + DW_CLKENA, 0u);              /* the divider changes only while the clock is off
                                                         * 분주값은 클록이 꺼져 있을 때만 바꾼다. */
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        kw_reg_write32(b + DW_CLKDIV, div);
        kw_reg_write32(b + DW_CLKSRC, 0u);
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        kw_reg_write32(b + DW_CLKENA, 1u);              /* not bit 16, "off when idle": a busy device needs the clock
                                                         * 사용 중인 장치에도 클록이 필요하므로 비트 16("유휴 시 끄기")은 쓰지
                                                         * 않는다. */
        r = dw_clock_cmd(b);
        if (r != KW_OK)
            return r;
        /* A controller that has died reads 0, or the same for ever, and so seems to take every command. Its clock must not count
         * as set: the next call would leave it as it is.
         * 동작하지 않는 컨트롤러는 0이나 같은 값만 계속 읽혀 모든 명령을 받아들이는 것처럼 보인다. 클록 설정이 끝난 것으로
         * 처리하면 다음 호출이 그대로 두므로 그렇게 처리하면 안 된다. */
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
    kw_drv_udelay(10u);                                 /* at least 1 us / 최소 1 us */
    kw_reg_write32(cfg->res.base + DW_RST_N, 1u);
    kw_drv_udelay(1000u);                               /* at least 200 us / 최소 200 us */
    return KW_OK;
}

/* ---- life cycle ----------------------------------------------------------------------------------------------------------
 * 수명 주기 */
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

/* The common part of probe() and resume(), and the whole of resume().
 * probe()와 resume()의 공통 부분이며 resume()의 전체 동작이다. */
static int dw_mshc_resume(const struct kw_device *dev)
{
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    if (dw_is_stuck(dev))
        return KW_EIO;                                  /* broken, not absent. Only a reset of the system ends that
                                                         * 장치가 없는 것이 아니라 고장 난 상태다. 시스템 리셋으로만 해제된다. */
    r = dw_clocks_on(dev);
    if (r != KW_OK)
        return r;
    r = dw_mshc_hw_init(dev);
    if (r == KW_OK) {                                   /* else the controller does not answer: nothing to stop
                                                         * 그 외에는 컨트롤러가 응답하지 않아 멈출 것이 없다. */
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
    return dw_is_stuck(dev) ? KW_EIO : r;               /* the attach said KW_ENODEV, which would mean "not fitted"
                                                         * 연결 시 KW_ENODEV가 나왔다. 그대로 두면 미장착으로 해석된다. */
}

static int dw_mshc_probe(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg;                      /* set behind the calls: this frame lies below the whole attach
                                                         * 이 프레임 위에 전체 연결 과정의 스택이 쌓이므로 호출이 끝난 뒤
                                                         * 설정한다. */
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
    int r = kw_mmc_host_lock(dev);                      /* waits for the running command sequence
                                                         * 진행 중인 명령 열을 기다린다. */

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
        if ((d->state & DW_ST_CLOCKS) != 0u) {          /* off behind a resume() that failed, or while suspended
                                                         * resume() 실패 뒤 또는 중단 중에는 꺼져 있다. */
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
