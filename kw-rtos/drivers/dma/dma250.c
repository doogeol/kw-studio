/* Arm CoreLink DMA-250, non-secure control frame (a build without TrustZone).
 *
 * One command of the hardware moves up to 65,535 units; a longer transfer is a row of commands that the interrupt handler
 * starts. Not used: command links and descriptors, software triggers, trigger outputs, GPO, pause, DISABLECMD, CLEARCMD,
 * the requests to all channels at once, peripheral flow control.
 * Arm CoreLink DMA-250의 비보안 제어 프레임(TrustZone 없는 빌드). 하드웨어 명령 하나는 최대 65,535단위를 옮긴다. 더 긴 전송은
 * 인터럽트 핸들러가 명령을 차례로 시작한다. 명령 링크와 디스크립터, 소프트웨어 트리거, 트리거 출력, GPO, 일시 정지,
 * DISABLECMD, CLEARCMD, 전체 채널 동시 요청, 주변 장치의 흐름 제어는 쓰지 않는다. */
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/reg.h>
#include <kw/drv_os.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/dtcfg/dma250.h>
#include "dma250.h"

/* Unit registers: frame DMANSECCTRL at 0x0200, the only control frame of a build without TrustZone.
 * 장치 레지스터. 0x0200에 있는 DMANSECCTRL이 TrustZone 없는 빌드의 유일한 제어 프레임이다. */
#define DMA250_CHINTRSTATUS0    0x0200u /* RO  bit n: an enabled interrupt of channel n is pending
                                         * RO 비트 n은 채널 n에 활성화한 인터럽트가 대기 중이라는 뜻이다. */
#define DMA250_STATUS           0x0208u /* W1C bit 20 STAT_CTXERR; 19, 18: never write back (resume / cancel)
                                         * W1C 비트 20은 STAT_CTXERR다. 19, 18은 절대 다시 쓰지 않는다(재개 / 취소). */
#define DMA250_CTRL             0x020Cu /* RW  31:30 DISMINPWR, bit 0 INTREN_ANYCHINTR
                                         * RW 31:30은 DISMINPWR, 비트 0은 INTREN_ANYCHINTR */
#define DMA250_CNTXBASE         0x0210u /* RW  context memory base; a write clears every channel
                                         * RW 문맥 메모리 시작 주소. 쓰면 모든 채널을 초기화한다. */
#define DMA250_CHPTR            0x0214u /* RW  5:0 channel shown in CHCFG / RW 5:0은 CHCFG에 표시할 채널 */
#define DMA250_CHCFG            0x0218u /* RW  bit 17 CHPRIV / RW 비트 17은 CHPRIV */
#define DMA250_STATUSPTR        0x02F0u /* RW  0: STATUSVAL shows the enabled channels
                                         * RW 0이면 STATUSVAL이 활성 채널을 표시한다. */
#define DMA250_STATUSVAL        0x02F4u /* RO / 읽기 전용(RO) */
/* Frame DMAINFO at 0x0F00.
 * 0x0F00의 DMAINFO 프레임 */
#define DMA250_BUILDCFG0        0x0FB0u /* RO  18:16 log2 bus bytes, 9:4 channels - 1
                                         * RO 18:16은 버스 바이트 수의 log2, 9:4는 채널 수 - 1 */
#define DMA250_BUILDCFG1        0x0FB4u /* RO  8:0 trigger inputs, 0 = none / RO 8:0은 트리거 입력 수. 0이면 없음 */
#define DMA250_BUILDCFG2        0x0FB8u /* RO  bit 8 HAS_TZ / RO 비트 8은 HAS_TZ */
#define DMA250_IIDR             0x0FC8u /* RO  31:20 product 0x250, 11:0 implementer 0x43B
                                         * RO 31:20은 제품 0x250, 11:0은 구현사 0x43B */
/* Channel frame n. The manual prints the frames of the channels 0 to 15; those above follow the same step.
 * 채널 프레임 n. 설명서에는 채널 0~15의 프레임이 나오며 그 위도 같은 간격이다. */
#define DMA250_CH(n)            (0x1000u + 0x100u * (n))
#define DMA250_CH_CMD           0x00u
#define DMA250_CH_STATUS        0x04u
#define DMA250_CH_INTREN        0x08u
#define DMA250_CH_CTRL          0x0Cu
#define DMA250_CH_SRCADDR       0x10u
#define DMA250_CH_DESADDR       0x18u
#define DMA250_CH_XSIZE         0x20u   /* 31:16 destination, 15:0 source units; always written equal
                                         * 31:16은 목적지, 15:0은 원본 단위 수. 항상 같은 값을 쓴다. */
#define DMA250_CH_SRCTRANSCFG   0x28u
#define DMA250_CH_DESTRANSCFG   0x2Cu
#define DMA250_CH_XADDRINC      0x30u   /* 31:16 destination, 15:0 source increment in units
                                         * 31:16은 목적지, 15:0은 원본 주소 증가량(단위 수) */
#define DMA250_CH_SRCTRIGINCFG  0x4Cu
#define DMA250_CH_DESTRIGINCFG  0x50u
#define DMA250_CH_AUTOCFG       0x74u
#define DMA250_CH_LINKADDR      0x78u
#define DMA250_CH_ERRINFO       0x90u

#define DMA250_IIDR_MASK        0xFFF00FFFu     /* variant and revision are not compared / 변형과 리비전은 비교하지 않는다. */
#define DMA250_IIDR_VALUE       0x2500043Bu
#define DMA250_HAS_TZ           KW_BIT(8)
#define DMA250_STAT_CTXERR      KW_BIT(20)
#define DMA250_CTRL_INIT        (0x80000000u | KW_BIT(0))   /* DISMINPWR = on (registers are never lost), ANYCHINTR
                                                             * DISMINPWR = 켜짐(레지스터 값 유지), ANYCHINTR */
#define DMA250_CHCFG_CHPRIV     KW_BIT(17)

#define DMA250_CMD_ENABLE       KW_BIT(0)       /* W1S; reads 1 while the command runs, waits or is paused
                                                 * W1S. 명령 실행, 대기, 일시 정지 중에는 1로 읽힌다. */
#define DMA250_CMD_STOP         KW_BIT(3)       /* W1S; ignored when the channel is not enabled
                                                 * W1S. 채널이 비활성 상태면 무시한다. */
#define DMA250_STAT_DONE        KW_BIT(16)
#define DMA250_STAT_ERR         KW_BIT(17)
#define DMA250_STAT_ALL         0x000F0000u     /* DONE, ERR, DISABLED, STOPPED: W1C / DONE, ERR, DISABLED, STOPPED는 W1C */
#define DMA250_INT_DONE_ERR     0x00000003u     /* CH_INTREN: done, error / CH_INTREN의 완료와 오류 */

#define DMA250_CTRL_COPY        (1u << 9)       /* XTYPE = copy / XTYPE은 복사 */
#define DMA250_CTRL_DONE_END    (1u << 21)      /* DONETYPE: at the end of the command / DONETYPE은 명령 종료 시점 */
#define DMA250_CTRL_DONE_CYCLE  (3u << 21)      /* DONETYPE: at every auto-restart cycle / DONETYPE은 자동 재시작 주기마다 */
#define DMA250_CTRL_RELOAD_ALL  (7u << 18)      /* REGRELOADTYPE: both addresses and the sizes
                                                 * REGRELOADTYPE은 양쪽 주소와 크기 */
#define DMA250_CTRL_SRCTRIG     KW_BIT(25)      /* use the source trigger input / 원본 트리거 입력 사용 */
#define DMA250_CTRL_DESTRIG     KW_BIT(26)      /* use the destination trigger input / 목적지 트리거 입력 사용 */
/* CH_*TRANSCFG. An address that advances: bursts up to 16, privileged, non-secure, Normal non-cacheable.
 * An address that stays (a peripheral register, or memory with a FIXED flag): one access per unit, privileged,
 * non-secure, Device. The manual does not say what a zero increment does with any other attribute.
 * CH_*TRANSCFG. 증가하는 주소에는 최대 16의 버스트와 특권, 비보안, Normal 캐시 불가 속성을 쓴다. 고정 주소(주변 장치 레지스터
 * 또는 FIXED 플래그를 준 메모리)에는 단위당 한 번 접근하며 특권, 비보안, Device 속성을 쓴다. 다른 속성과 증가량 0을 조합한
 * 동작은 설명서에 없다. */
#define DMA250_TRANSCFG_MEM     0x000F0C44u
#define DMA250_TRANSCFG_DEV     0x00000C00u
#define DMA250_TRIG_HW_DMAC     0x00000A00u     /* hardware trigger, DMAC flow control, block of 1 unit
                                                 * 하드웨어 트리거, DMAC 흐름 제어, 블록당 1단위 */
#define DMA250_AUTO_FOREVER     KW_BIT(16)

#if KW_CFG_DMA_CYCLIC
#define DMA250_IS_RING(slot)    (((slot)->flags & KW_DMA_F_CYCLIC) != 0u)
#else
#define DMA250_IS_RING(slot)    0
#endif

/* Units of one command: below the 16-bit limit and a multiple of every block size up to 256.
 * 명령 하나의 단위 수. 16비트 한도보다 작고 256까지 지원하는 모든 블록 크기의 공배수다. */
#define DMA250_CHUNK            65280u
/* Time-out of one poll: a stop has one, the handler at most two per channel.
 * 폴링 한 번의 제한 시간. 정지는 한 번, 핸들러는 채널당 최대 두 번 폴링한다. */
#define DMA250_POLL_US          (KW_CFG_DMA_TIMEOUT_US / 2u)

/* Aborts a channel and clears its flags. STOPCMD is ignored by an idle channel; "finished" is ENABLECMD = 0 and nothing
 * else, because STAT_STOPPED is not raised when the command had just ended.
 * With a context error pending the result is an error, too, because what the channel shows is not to be trusted. Its flags
 * stay: that error has stopped the other channels without an interrupt of theirs, and the one of the channel it has hit
 * must still bring the handler, which ends them all.
 * If the stop is not confirmed an error of the channel stays pending, for the next stop or the handler. DONE does not: the
 * handler would start the next command of a transfer that somebody has asked to stop.
 * KW_OK; KW_EIO: stopped, and an error was pending; KW_ETIMEOUT.
 * 채널을 중단하고 플래그를 지운다. 유휴 채널은 STOPCMD를 무시한다. 명령이 막 끝났을 때는 STAT_STOPPED가 올라가지 않으므로
 * ENABLECMD = 0만으로 완료를 판단한다. 처리하지 않은 문맥 오류가 있어도 채널이 보여 주는 값을 믿을 수 없으므로 오류로
 * 처리한다. 이때 플래그는 남긴다. 해당 오류가 다른 채널을 인터럽트 없이 멈췄으므로 오류가 난 채널의 인터럽트로 핸들러를 실행해
 * 모두 끝내야 한다. 정지를 확인하지 못하면 채널 오류를 남겨 다음 정지나 핸들러에서 처리한다. DONE은 남기지 않는다. 남기면
 * 정지를 요청한 전송의 다음 명령을 핸들러가 시작하기 때문이다. 성공은 KW_OK, 멈췄지만 오류가 남아 있었으면 KW_EIO, 시간 초과는
 * KW_ETIMEOUT이다. */
static int dma250_halt(uintptr_t base, uint32_t chan)
{
    uintptr_t ch = base + DMA250_CH(chan);
    uint32_t s;
    int r;

    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_STOP);
    r = kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US);
    s = kw_reg_read32(ch + DMA250_CH_STATUS);
    if ((kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR) != 0u)
        s = DMA250_STAT_ERR;
    else
        kw_reg_write32(ch + DMA250_CH_STATUS, r == KW_OK ? DMA250_STAT_ALL : DMA250_STAT_ALL & ~DMA250_STAT_ERR);
    return r == KW_OK && (s & DMA250_STAT_ERR) != 0u ? KW_EIO : r;
}

int dma250_hw_init(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t tz, b0, nch, en, n;
    int r = KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    r = KW_ENODEV;
    if ((kw_reg_read32(base + DMA250_IIDR) & DMA250_IIDR_MASK) != DMA250_IIDR_VALUE)
        goto fail;
    tz = kw_reg_read32(base + DMA250_BUILDCFG2) & DMA250_HAS_TZ;
    b0 = kw_reg_read32(base + DMA250_BUILDCFG0);
    nch = ((b0 >> 4) & 0x3Fu) + 1u;
    if (nch > 32u)
        goto fail;                              /* first: a register block that reads all ones is no TrustZone build
                                                 * 먼저 확인한다. 모든 비트가 1로 읽히는 레지스터 블록은 TrustZone 빌드가
                                                 * 아니다. */
    r = KW_ENOTSUP;
    if (tz != 0u)
        goto fail;                              /* a TrustZone build needs a secure-side set-up first
                                                 * TrustZone 빌드는 보안 영역에서 먼저 설정해야 한다. */
    d->bus_log2 = (uint8_t)((b0 >> 16) & 7u);
    d->has_trig = (uint8_t)((kw_reg_read32(base + DMA250_BUILDCFG1) & 0x1FFu) != 0u);

    /* A context error of an earlier image would stop every channel that is started here, without a report.
     * 이전 이미지의 문맥 오류가 남으면 여기서 시작하는 모든 채널이 통지 없이 멈춘다. */
    kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    /* Stop what an earlier image, or the boot pin of the IP, left running: the context memory must not be initialised
     * under an active channel. An enabled channel has a valid context by definition.
     * 이전 이미지나 IP의 부트 핀이 실행해 둔 채널을 멈춘다. 활성 채널이 있는 동안 문맥 메모리를 초기화하면 안 된다. 활성화한
     * 채널은 정의상 유효한 문맥을 가진다. */
    kw_reg_write32(base + DMA250_STATUSPTR, 0u);
    en = kw_reg_read32(base + DMA250_STATUSVAL);
    r = KW_EIO;
    for (n = 0u; n < nch; n++)
        if ((en & KW_BIT(n)) != 0u && dma250_halt(base, n) == KW_ETIMEOUT)
            goto fail;
    if (cfg->ctx_base != 0u) {
        r = KW_EINVAL;
        if (cfg->ctx_size < 64u * nch)
            goto fail;                          /* 64 bytes of context per channel of the hardware
                                                 * 하드웨어 채널당 문맥 64바이트 */
        kw_reg_write32(base + DMA250_CNTXBASE, (uint32_t)cfg->ctx_base);
    }
    /* The flags of all channels of the hardware: an earlier image may have used more of them than this one has slots, and the
     * handler would never clear an interrupt that such a channel holds on the common line.
     * 하드웨어의 모든 채널 플래그를 처리한다. 이전 이미지가 현재 slot 수보다 많은 채널을 썼을 수 있다. 그러면 해당 채널이 공통
     * 선에 걸어 둔 인터럽트를 핸들러가 지우지 못한다. */
    for (n = 0u; n < nch; n++)
        kw_reg_write32(base + DMA250_CH(n) + DMA250_CH_STATUS, DMA250_STAT_ALL);
    if (nch > KW_CFG_DMA_CHANNELS)
        nch = KW_CFG_DMA_CHANNELS;
    for (n = 0u; n < nch; n++) {
        kw_reg_write32(base + DMA250_CHPTR, n);
        kw_reg_write32(base + DMA250_CHCFG, DMA250_CHCFG_CHPRIV);  /* frame and transfers privileged
             * 프레임과 전송에 특권 적용 */
    }
    kw_reg_write32(base + DMA250_CTRL, DMA250_CTRL_INIT);
    /* One unit per request; blocks of 1, 2, 4 .. 128 units only when the node vouches for BLKSIZE.
     * 요청당 한 단위다. 노드에서 BLKSIZE를 보장할 때만 1, 2, 4 .. 128단위 블록을 쓴다. */
    d->ctlr.bursts = (uint8_t)((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u ? 0xFFu : 0x01u);
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)nch;
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

/* Starts the next command of a transfer: units = what is left of it, in units.
 * 전송의 다음 명령을 시작한다. units는 남은 단위 수다. */
static void dma250_command(const struct kw_device *dev, uint32_t chan, uint32_t units, uint32_t wl)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    uint32_t n = units < DMA250_CHUNK ? units : DMA250_CHUNK;

    d->left[chan] = (units - n) << wl;
    kw_reg_write32(ch + DMA250_CH_XSIZE, n * 0x00010001u);
    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE);
}

/* The last look before the next command of a transfer goes on from the addresses that the controller holds, for a length that lies in
 * RAM. units: as for dma250_command(). KW_OK or KW_EGUARD.
 * 컨트롤러에 저장된 주소에서 RAM에 있는 길이만큼 다음 명령을 실행하기 전 마지막 검사다. units는 dma250_command()와 같다. KW_OK
 * 또는 KW_EGUARD를 반환한다. */
static int dma250_again(const struct kw_device *dev, uint32_t chan, uint32_t units, uint32_t wl)
{
#if DMA250_ANY_CLOSED
    const struct dma250_cfg *cfg = dev->cfg;
    const uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    const uint32_t inc = kw_reg_read32(ch + DMA250_CH_XADDRINC), ctrl = kw_reg_read32(ch + DMA250_CH_CTRL);
    struct kw_dma_xfer y = { .src = kw_reg_read32(ch + DMA250_CH_SRCADDR), .dst = kw_reg_read32(ch + DMA250_CH_DESADDR),
                             .len = (units < DMA250_CHUNK ? units : DMA250_CHUNK) << wl };

    y.dir = (ctrl & DMA250_CTRL_SRCTRIG) != 0u ? KW_DMA_DEV_TO_MEM : (ctrl & DMA250_CTRL_DESTRIG) != 0u ? KW_DMA_MEM_TO_DEV : KW_DMA_MEM_TO_MEM;
    y.flags = (uint8_t)(((inc & 0xFFFFu) == 0u ? KW_DMA_F_SRC_FIXED : 0u) | (inc >> 16 == 0u ? KW_DMA_F_DST_FIXED : 0u));
    return KW_DMA_REISSUE(DMA250_ANY_CLOSED, dev, chan, &y, wl, DMA250_CLOSED_LO, DMA250_CLOSED_HI);
#else
    (void)dev; (void)chan; (void)units; (void)wl;
    return KW_OK;
#endif
}

static int dma250_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(DMA250_ANY_CLOSED, dev, chan, x, wl, DMA250_CLOSED_LO, DMA250_CLOSED_HI);
    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch = base + DMA250_CH(chan);
    uint32_t prio = d->ctlr.ch[chan].req;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_END;
    uint32_t trig = DMA250_TRIG_HW_DMAC;
    uint32_t autocfg = 0u, b;

    if (issue != KW_OK)
        return issue;
    if (wl > d->bus_log2 || prio > 15u)
        return KW_EINVAL;
    if (x->dir != KW_DMA_MEM_TO_MEM && d->has_trig == 0u)
        return KW_ENOTSUP;
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        if ((x->len >> wl) > DMA250_CHUNK)
            return KW_EINVAL;                   /* a ring is one command / 링 하나는 명령 하나다. */
        ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_CYCLE | DMA250_CTRL_RELOAD_ALL;
        autocfg = DMA250_AUTO_FOREVER;
    }
#endif
    if ((kw_reg_read32(ch + DMA250_CH_CMD) & DMA250_CMD_ENABLE) != 0u)
        return KW_EBUSY;
    /* A context error that the handler has not seen yet would stop this transfer at once, without a report. While others
     * run the handler must end them first; else nobody is waiting for it.
     * 핸들러가 아직 보지 못한 문맥 오류가 있으면 이 전송이 즉시 통지 없이 멈춘다. 다른 전송이 진행 중이면 핸들러가 먼저 끝내야
     * 한다. 아니면 이를 기다리는 전송이 없다. */
    if ((kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR) != 0u) {
        if (kw_dma_busy(&d->ctlr))
            return KW_EIO;
        kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    }
    if ((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u) {
        for (b = 1u; b * 2u <= x->burst; b *= 2u)
            ;
        trig |= (b - 1u) << 16;                 /* BLKSIZE = units - 1: how the manual is read here, not confirmed
                                                 * BLKSIZE = units - 1로 설명서를 해석했다. 아직 확인하지 않았다. */
    }

    /* Every register the command depends on: nothing is trusted to hold a reset value.
     * 명령에 필요한 레지스터를 모두 설정한다. 리셋값이 남아 있다고 가정하지 않는다. */
    if (x->dir == KW_DMA_DEV_TO_MEM) {
        ctrl |= DMA250_CTRL_SRCTRIG;
        kw_reg_write32(ch + DMA250_CH_SRCTRIGINCFG, trig);
    } else if (x->dir == KW_DMA_MEM_TO_DEV) {
        ctrl |= DMA250_CTRL_DESTRIG;
        kw_reg_write32(ch + DMA250_CH_DESTRIGINCFG, trig);
    }
    kw_reg_write32(ch + DMA250_CH_CTRL, ctrl);
    kw_reg_write32(ch + DMA250_CH_SRCADDR, x->src);
    kw_reg_write32(ch + DMA250_CH_DESADDR, x->dst);
    kw_reg_write32(ch + DMA250_CH_XADDRINC, (dinc << 16) | sinc);
    kw_reg_write32(ch + DMA250_CH_SRCTRANSCFG, sinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_DESTRANSCFG, dinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_AUTOCFG, autocfg);
    kw_reg_write32(ch + DMA250_CH_LINKADDR, 0u);
    kw_reg_write32(ch + DMA250_CH_INTREN, DMA250_INT_DONE_ERR);     /* locked while the channel is enabled
         * 채널이 활성화된 동안 잠긴다. */
    dma250_command(dev, chan, x->len >> wl, wl);
    return KW_OK;
}

/* Bytes left = units the command has not written + what follows the command.
 * 남은 바이트 수는 이 명령이 아직 쓰지 못한 분량과 뒤따르는 분량의 합이다. */
static uint32_t dma250_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(DMA250_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return 0u;

    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);

    return ((kw_reg_read32(ch + DMA250_CH_XSIZE) >> 16) << (kw_reg_read32(ch + DMA250_CH_CTRL) & 7u)) + d->left[chan];
}

static int dma250_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(DMA250_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return KW_EGUARD;

    const struct dma250_cfg *cfg = dev->cfg;
    int r = dma250_halt(cfg->res.base, chan);

    if (r == KW_OK)
        *left = dma250_left(dev, chan);
    return r;
}

/* Interrupt handler for every line: the channel lines or the combined line. Returns 1 only if it ended a transfer,
 * reported a round of a ring, or started the next command of a transfer.
 * 개별 채널 선과 통합 선에 공통인 인터럽트 핸들러다. 전송을 끝냈거나 링 한 바퀴를 알렸거나 전송의 다음 명령을 시작했을 때만
 * 1을 반환한다. */
static int dma250_isr(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, pend, ctx, s, c, wl;
    int n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock
                                                             * 호출자가 확인한 뒤 절전 상태에 들어가 클록이 없다. */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    pend = kw_reg_read32(base + DMA250_CHINTRSTATUS0);
    /* A context-memory error: while this flag is set the controller sends EVERY channel a stop request, also one that is
     * enabled later, and a channel that is stopped that way raises none of the interrupts enabled here. So clear the flag
     * first, then end every transfer that runs: none of them will report by itself, and their context is not to be
     * trusted.
     * 문맥 메모리 오류다. 이 플래그가 켜져 있으면 컨트롤러는 나중에 활성화하는 채널까지 모든 채널에 정지 요청을 보낸다. 이렇게
     * 멈춘 채널은 여기서 활성화한 인터럽트를 하나도 발생시키지 않는다. 따라서 플래그를 먼저 지우고 실행 중인 모든 전송을
     * 끝낸다. 어느 것도 스스로 알리지 않고 문맥도 믿을 수 없기 때문이다. */
    ctx = kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR;
    if (ctx != 0u)
        kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if ((pend & KW_BIT(c)) == 0u && ctx == 0u)
            continue;
        ch = base + DMA250_CH(c);
        s = kw_reg_read32(ch + DMA250_CH_STATUS) & DMA250_STAT_ALL;
#if KW_CFG_DRIVER_DEBUG
        if ((s & DMA250_STAT_ERR) != 0u)
            d->errinfo = kw_reg_read32(ch + DMA250_CH_ERRINFO);     /* cleared together with STAT_ERR / STAT_ERR와 함께 지운다. */
#endif
        kw_reg_write32(ch + DMA250_CH_STATUS, s);           /* exactly what was read / 읽은 값 그대로 */
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        if (ctx != 0u || (s & DMA250_STAT_ERR) != 0u)
            d->ctlr.ch[c].result = KW_EIO;                  /* keep the fault if the stop times out
                                                             * 정지 시간이 초과되면 폴트를 남긴다. */
        if (d->ctlr.ch[c].result == KW_OK) {
            if ((s & DMA250_STAT_DONE) == 0u)
                continue;
            /* DONE may be raised before the command has ended, and a channel that is enabled owns its buffers. Only a ring
             * goes on: the hardware has restarted it.
             * 명령이 끝나기 전에 DONE이 올라갈 수 있고 활성 채널은 버퍼를 소유한다. 링만 계속 실행한다. 하드웨어가 이미
             * 재시작했기 때문이다. */
            if (DMA250_IS_RING(&d->ctlr.ch[c]) ||
                kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US) == KW_OK) {
                if (d->left[c] == 0u) {
                    kw_dma_complete(&d->ctlr, c, KW_OK);
                    n = 1;
                    continue;
                }
                wl = kw_reg_read32(ch + DMA250_CH_CTRL) & 7u;
                if (dma250_again(dev, c, d->left[c] >> wl, wl) == KW_OK) {     /* the address registers point behind the last command
                     * 주소 레지스터가 직전 명령이 끝난 다음 위치를 가리킨다. */
                    dma250_command(dev, c, d->left[c] >> wl, wl);
                    n = 1;
                    continue;
                }
            }
        }
        /* A transfer that has failed, or a command that does not end. If the channel does not confirm the stop it goes on
         * owning its buffers and stays busy: the time-out of the consumer ends in kw_dma_stop(), which sees the same.
         * 전송이 실패했거나 명령이 끝나지 않는다. 채널이 정지를 확인하지 않으면 버퍼를 계속 소유한 채 사용 중으로 남는다.
         * 사용자 쪽 시간 초과로 kw_dma_stop()을 호출해도 같은 상태를 확인한다. */
        if (dma250_halt(base, c) != KW_ETIMEOUT) {
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            n = 1;
        }
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int dma250_suspend(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK) {
        kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);    /* no interrupt; the unit may power down
                                                             * 인터럽트 없음. 장치가 전원을 내릴 수 있다. */
        d->ctlr.marks = 0u;
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static void dma250_remove(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key, on, c;

    if (KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        kw_reg_write32(cfg->res.base + DMA250_STATUS, DMA250_STAT_CTXERR);      /* so that the flags of the channels go, too
             * 채널 플래그도 함께 지우기 위해서다. */
        for (c = 0u; c < d->ctlr.nchan; c++)
            (void)dma250_halt(cfg->res.base, c);
        kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (on != 0u)
        (void)kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops dma250_api = {
    .start = dma250_start, .stop = dma250_stop, .left = dma250_left,
};

const struct kw_driver kw_drv_dma250 = {
    .isr = dma250_isr, .probe = dma250_hw_init, .remove = dma250_remove, .suspend = dma250_suspend, .resume = dma250_hw_init,
    .api = &dma250_api,
};
