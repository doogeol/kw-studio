/* Arm PrimeCell DMA controllers PL080 (8 channels, 2 bus masters) and PL081 (2 channels, 1 bus master). A driver of class
 * "dma": kw/drivers/dma.h.
 *
 * A channel moves one block of at most 4,095 units by itself. A longer transfer is a chain of blocks: the first one stands in
 * the registers of the channel, the controller fetches the others from list items in the data of the device
 * (KW_CFG_PL080_LLI). The same items make a ring.
 *
 * Every access to a register is made with the lock of the controller held, on whatever core: erratum 756021 allows one bus
 * master at a time. Two more rules follow from the errata: no write of E = 1 to a channel that runs, so there is no pause
 * (756020), and pl080_glb(). They were published for the PL081; a PL080 with them is not known, nor one without.
 * Arm PrimeCell DMA 컨트롤러 PL080(채널 8개, 버스 마스터 2개)과 PL081(채널 2개, 버스 마스터 1개)용 "dma" 클래스
 * 드라이버다(kw/drivers/dma.h). 채널 하나가 스스로 옮길 수 있는 블록은 최대 4,095단위다. 더 긴 전송은 블록을 연결한다. 첫
 * 블록은 채널 레지스터에 넣고 나머지는 컨트롤러가 장치 데이터의 목록 항목(KW_CFG_PL080_LLI)에서 가져온다. 같은 항목으로 링을
 * 구성한다. 정오표 756021이 한 번에 버스 마스터 하나만 허용하므로 어느 코어든 레지스터 접근 시 항상 컨트롤러 락을 잡는다.
 * 정오표에 따라 두 가지 규칙을 더 지킨다. 실행 중인 채널에 E = 1을 쓰지 않으므로 일시 정지 기능이 없다(756020). 나머지는
 * pl080_glb()를 참고한다. 이 정오표는 PL081용으로 발표됐다. PL080에 해당 문제가 있는지도 없는지도 확인되지 않았다. */
#include <stddef.h>
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/reg.h>
#include <kw/drv_os.h>
#include <kw/dma_map.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/dtcfg/pl080.h>
#include "pl080.h"

/* Global registers (one bit per channel in the status and clear registers).
 * 전역 레지스터. 상태와 지우기 레지스터는 채널당 한 비트다. */
#define PL080_INT_STATUS        0x000u  /* RO  masked terminal count OR masked error
                                         * RO 마스크를 통과한 전송 수 완료와 오류의 OR */
#define PL080_INT_TC_STATUS     0x004u  /* RO  terminal count requests that pass Configuration.ITC
                                         * RO Configuration.ITC를 통과한 전송 수 완료 요청 */
#define PL080_INT_TC_CLEAR      0x008u  /* WO  write 1: clear the terminal count request
                                         * WO 1을 쓰면 전송 수 완료 요청을 지운다. */
#define PL080_INT_ERR_STATUS    0x00Cu  /* RO  error requests that pass Configuration.IE
                                         * RO Configuration.IE를 통과한 오류 요청 */
#define PL080_INT_ERR_CLEAR     0x010u  /* WO  write 1: clear the error request / WO 1을 쓰면 오류 요청을 지운다. */
#define PL080_RAW_ERR_STATUS    0x018u  /* RO  error requests before the IE mask / RO IE 마스크 적용 전 오류 요청 */
#define PL080_ENBLD_CHNS        0x01Cu  /* RO  1 = channel enabled / RO 1이면 채널 활성화 */
#define PL080_CONFIG            0x030u  /* RW  bit 0 E: controller on; bits 1, 2: big-endian masters (left 0)
                                         * RW 비트 0 E는 컨트롤러 켜기, 비트 1, 2는 마스터의 빅 엔디언 설정(0 유지) */
#define PL080_SYNC              0x034u  /* RW  synchroniser per request line / RW 요청선별 동기화기 */
#define PL080_PERIPH_ID0        0xFE0u  /* RO  PeriphID0..3 at 0xFE0, 0xFE4, 0xFE8, 0xFEC, one byte each
                                         * RO 0xFE0, 0xFE4, 0xFE8, 0xFEC에 있는 PeriphID0..3. 각각 한 바이트다. */

/* Channel registers.
 * 채널 레지스터 */
#define PL080_CH(n)             (0x100u + 0x20u * (n))
#define PL080_CH_SRC            0x00u
#define PL080_CH_DST            0x04u
#define PL080_CH_LLI            0x08u   /* 31:2 next list item, 0 = none; bit 0: master that fetches it
                                         * 31:2는 다음 목록 항목(0이면 없음), 비트 0은 가져올 마스터 */
#define PL080_CH_CONTROL        0x0Cu
#define PL080_CH_CONFIG         0x10u

#define PL080_CONFIG_E          KW_BIT(0)

#define PL080_CTL_I             KW_BIT(31)      /* the end of this block raises the terminal count request
                                                 * 이 블록이 끝나면 전송 수 완료 요청을 올린다. */
#define PL080_CTL_PRIV          KW_BIT(28)      /* HPROT: privileged; bufferable (29) and cacheable (30) stay 0
                                                 * HPROT는 특권 모드다. 버퍼 가능(29)과 캐시 가능(30)은 0으로 둔다. */
#define PL080_CTL_DI            KW_BIT(27)      /* destination address increments / 목적지 주소 증가 */
#define PL080_CTL_SI            KW_BIT(26)      /* source address increments / 원본 주소 증가 */
#define PL080_CTL_D_M2          KW_BIT(25)      /* destination through AHB master 2 / AHB 마스터 2로 목적지에 접근 */
#define PL080_CTL_S_M2          KW_BIT(24)      /* source through AHB master 2 / AHB 마스터 2로 원본에 접근 */
#define PL080_CTL_DWIDTH        KW_MASK(23, 21) /* 0 = 8, 1 = 16, 2 = 32 bit / 0은 8비트, 1은 16비트, 2는 32비트 */
#define PL080_CTL_SWIDTH        KW_MASK(20, 18)
#define PL080_CTL_DBSIZE        KW_MASK(17, 15) /* burst: 0 = 1, 1 = 4, 2 = 8 ... 7 = 256 transfers
                                                 * 버스트당 전송 횟수. 0 = 1, 1 = 4, 2 = 8 ... 7 = 256 */
#define PL080_CTL_SBSIZE        KW_MASK(14, 12)
#define PL080_CTL_SIZE          KW_MASK(11, 0)  /* write: transfers of this block; read: transfers left
                                                 * 쓸 때는 이 블록의 전송 수, 읽을 때는 남은 전송 수 */

#define PL080_CC_ITC            KW_BIT(15)      /* pass the terminal count request on / 전송 수 완료 요청 전달 */
#define PL080_CC_IE             KW_BIT(14)      /* pass the error request on / 오류 요청 전달 */
#define PL080_CC_FLOW           KW_MASK(13, 11) /* 0 mem-mem, 1 mem-periph, 2 periph-mem, DMAC counts: = kw_dma_xfer.dir
                                                 * 0은 메모리 간, 1은 메모리에서 주변 장치로, 2는 주변 장치에서 메모리로
                                                 * 전송한다. DMAC가 횟수를 세며 kw_dma_xfer.dir과 같다. */
#define PL080_CC_DST_PERIPH     KW_MASK(9, 6)   /* request line of the destination / 목적지 요청선 */
#define PL080_CC_SRC_PERIPH     KW_MASK(4, 1)   /* request line of the source / 원본 요청선 */
#define PL080_CC_E              KW_BIT(0)       /* channel enable / 채널 활성화 */

#define PL080_LLI_M2            KW_BIT(0)

#define PL080_ID_MASK           0x000FFFFFu     /* part number and designer; the revision is not compared
                                                 * 부품 번호와 설계사. 리비전은 비교하지 않는다. */
#define PL080_ID_TWO_MASTERS    KW_BIT(27)      /* PeriphID3 bit 3 / PeriphID3의 비트 3 */
#define PL080_ID_CHANNELS(id)   (2u << (((id) >> 24) & 7u))     /* PeriphID3 bits 2:0 / PeriphID3의 비트 2:0 */

/* Reads a global register. Erratum 756021: a read in the bus cycle after a write to a channel register can have the bits of the
 * PREVIOUS content of that register in it, too. So it is read twice, and the second value counts.
 * 전역 레지스터를 읽는다. 정오표 756021에 따르면 채널 레지스터에 쓴 다음 버스 사이클에서 읽으면 해당 레지스터의 이전 값 비트가
 * 섞일 수 있다. 따라서 두 번 읽고 두 번째 값을 쓴다. */
static uint32_t pl080_glb(uintptr_t base, uint32_t off)
{
    (void)kw_reg_read32(base + off);
    return kw_reg_read32(base + off);
}

/* Aborts a channel and drops its interrupt requests. Lock held. KW_OK: it is off. KW_EIO: it is off, and an error request was
 * pending. KW_ETIMEOUT: the controller does not confirm the stop, the channel may still use its buffers.
 * The write takes the mask bit IE away as well, so the error is read from the raw register. Erratum 756021 can only show the
 * channel as still on, which costs one more round of the poll; the raw register is read behind that poll.
 * 락을 잡고 채널을 중단한 뒤 인터럽트 요청을 지운다. 꺼졌으면 KW_OK, 꺼졌지만 오류 요청이 남아 있었으면 KW_EIO다. 정지를
 * 확인하지 못해 채널이 아직 버퍼를 쓸 수 있으면 KW_ETIMEOUT이다. 쓰기 동작이 마스크 비트 IE도 지우므로 오류는 원시
 * 레지스터에서 읽는다. 정오표 756021로 생길 수 있는 현상은 채널이 아직 켜진 것으로 보여 폴링을 한 번 더 하는 것뿐이다. 원시
 * 레지스터는 폴링 뒤에 읽는다. */
static int pl080_halt(uintptr_t base, uint32_t chan)
{
    int r;

    kw_reg_write32(base + PL080_CH(chan) + PL080_CH_CONFIG, 0u);
    r = kw_reg_poll32(base + PL080_ENBLD_CHNS, KW_BIT(chan), 0u, KW_CFG_DMA_TIMEOUT_US);
    if (r != KW_OK)
        return r;                               /* leave a pending raw error for the next stop
                                                 * 처리하지 않은 원시 오류를 다음 정지까지 남긴다. */
    if ((kw_reg_read32(base + PL080_RAW_ERR_STATUS) & KW_BIT(chan)) != 0u)
        r = KW_EIO;
    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    return r;
}

#if KW_CFG_PL080_LLI > 0
/* Takes the lowest free list item. Returns its number, or KW_CFG_PL080_LLI when there is none.
 * 번호가 가장 낮은 빈 목록 항목을 확보해 번호를 반환한다. 없으면 KW_CFG_PL080_LLI다. */
static uint32_t pl080_lli_get(struct pl080_data *d)
{
    uint32_t i;

    for (i = 0u; i < KW_CFG_PL080_LLI; i++) {
        if ((d->lli_free & (1u << i)) != 0u) {
            d->lli_free = (uint16_t)(d->lli_free & ~(1u << i));
            break;
        }
    }
    return i;
}
#endif

/* Gives the items of the chain of a channel back: once per transfer.
 * 채널에 연결된 항목을 전송마다 한 번씩 반납한다. */
static void pl080_lli_put(struct pl080_data *d, uint32_t chan)
{
#if KW_CFG_PL080_LLI > 0
    d->lli_free |= d->lli_used[chan];
#else
    (void)d; (void)chan;
#endif
}

int pl080_hw_init(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, n, i;
    int r = KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    id = kw_dma_id4(base + PL080_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL080_ID_MASK) != cfg->periph_id)
        goto fail;                              /* not the IP the node names / 노드에서 지정한 IP가 아니다. */
    r = KW_EINVAL;
    if ((id & PL080_ID_TWO_MASTERS) == 0u && cfg->flags != 0u)
        goto fail;                              /* the node asks for master 2 of a one-master controller
                                                 * 마스터가 하나인 컨트롤러에 노드가 마스터 2를 요청했다. */
    n = PL080_ID_CHANNELS(id);
    r = KW_ENODEV;
    if (n > 8u)
        goto fail;
    kw_reg_write32(base + PL080_CONFIG, PL080_CONFIG_E);    /* controller on, both masters little-endian
                                                             * 컨트롤러를 켜고 두 마스터 모두 리틀 엔디언으로 설정한다. */
    r = KW_EIO;
    for (i = 0u; i < n; i++)                                /* whatever ran before this firmware may have left channels on
                                                             * 이 펌웨어 전에 실행된 코드가 채널을 켜 둔 채로 남겼을 수 있다. */
        if (pl080_halt(base, i) == KW_ETIMEOUT)             /* KW_EIO: an old error request, which is cleared now
                                                             * KW_EIO는 이전 오류 요청이며 지금 지운다. */
            goto fail;
    kw_reg_write32(base + PL080_SYNC, cfg->sync);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus == 0u) {                     /* once: the items stay mapped until pl080_remove()
                                                 * 한 번만 매핑한다. pl080_remove()까지 항목의 매핑을 유지한다. */
        r = kw_dma_map(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, &d->lli_bus);
        if (r != KW_OK)
            goto fail;
        d->lli_free = (uint16_t)((1u << KW_CFG_PL080_LLI) - 1u);
    }
#endif
    d->ctlr.bursts = 0xFDu;                     /* 1, 4, 8, 16, 32, 64, 128 units / 1, 4, 8, 16, 32, 64, 128단위 */
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)(n < PL080_SLOTS ? n : PL080_SLOTS);
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl080_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(PL080_ANY_CLOSED, dev, chan, x, wl, PL080_CLOSED_LO, PL080_CLOSED_HI);
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch = base + PL080_CH(chan);
    uint32_t req = d->ctlr.ch[chan].req;
    uint32_t units = x->len >> wl;
    uint32_t src = x->src, dst = x->dst;
    uint32_t first[4];                  /* the first block goes into the channel registers / 첫 블록은 채널 레지스터에 넣는다. */
    uint32_t *head = first;             /* a ring: its first block is a list item as well / 링이면 첫 블록도 목록 항목이다. */
    uint32_t *item = first;
    uint32_t ring = 0u;                 /* LLI word of the last block / 마지막 블록의 LLI 워드 */
    uint32_t ctl, bcode, blk, n, sinc, dinc;
#if KW_CFG_PL080_LLI > 0
    uint32_t lm = (cfg->flags & PL080_F_LLI_M2) != 0u ? PL080_LLI_M2 : 0u;
    uint32_t used = 0u, i;
#endif

    if (issue != KW_OK)
        return issue;
    if (wl > 2u || (x->dir != KW_DMA_MEM_TO_MEM && req > 15u))
        return KW_EINVAL;
    if ((pl080_glb(base, PL080_ENBLD_CHNS) & KW_BIT(chan)) != 0u)
        return KW_EBUSY;

    /* Burst code: the largest of 1, 4, 8 .. 128 that is not above x->burst. That of a peripheral is one of them: the class has
     * checked it.
     * 버스트 코드. 1, 4, 8 .. 128 중 x->burst 이하의 최댓값이다. 주변 장치의 값은 클래스가 이미 이 중 하나인지 확인했다. */
    bcode = 0u;
    for (uint32_t b = x->burst >> 2; b != 0u; b >>= 1)
        ++bcode;
    /* One block holds 4,095 units. A transfer that needs several is cut into whole bursts: the controller serves the tail of a
     * block from a peripheral by single requests only, and a peripheral may raise none.
     * 블록 하나에 4,095단위가 들어간다. 여러 블록이 필요하면 버스트 단위로 나눈다. 컨트롤러는 주변 장치에서 오는 블록의
     * 나머지를 단일 요청으로만 처리하는데 주변 장치가 단일 요청을 내지 않을 수 있기 때문이다. */
    blk = PL080_CTL_SIZE;
    if (units > blk && bcode != 0u)
        blk &= ~((2u << bcode) - 1u);

    sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    ctl = PL080_CTL_PRIV | KW_FIELD_PREP(PL080_CTL_DWIDTH, wl) | KW_FIELD_PREP(PL080_CTL_SWIDTH, wl) |
          KW_FIELD_PREP(PL080_CTL_DBSIZE, bcode) | KW_FIELD_PREP(PL080_CTL_SBSIZE, bcode);
    if (sinc != 0u)
        ctl |= PL080_CTL_SI;
    if (dinc != 0u)
        ctl |= PL080_CTL_DI;
    if ((cfg->flags & (x->dir == KW_DMA_DEV_TO_MEM ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_S_M2;
    if ((cfg->flags & (x->dir == KW_DMA_MEM_TO_DEV ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_D_M2;

#if KW_CFG_PL080_LLI > 0
    kw_dma_sync_for_cpu(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI)
            return KW_ENOMEM;
        used = 1u << i;
        ring = (d->lli_bus + 16u * i) | lm;
        head = item = &d->lli[4u * i];
    }
#endif
#elif KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u)
        return KW_ENOMEM;               /* a ring needs a list item / 링에는 목록 항목이 필요하다. */
#endif

    for (;;) {
        n = units < blk ? units : blk;
        units -= n;
        item[0] = src;
        item[1] = dst;
        item[3] = ctl | n;
        if (units == 0u)
            break;
#if KW_CFG_PL080_LLI > 0
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI) {
            d->lli_free |= (uint16_t)used;
            return KW_ENOMEM;
        }
        used |= 1u << i;
        item[2] = (d->lli_bus + 16u * i) | lm;
        item = &d->lli[4u * i];
        if (sinc != 0u)
            src += n << wl;
        if (dinc != 0u)
            dst += n << wl;
#else
        return KW_ENOMEM;               /* more than one block and no list items / 블록은 여러 개인데 목록 항목이 없다. */
#endif
    }
    item[2] = ring;                     /* 0: the chain ends here / 0이면 여기서 연결이 끝난다. */
    item[3] |= PL080_CTL_I;             /* one terminal count per transfer (per round of a ring)
                                         * 전송당 한 번 전송 수 완료 요청을 올린다(링은 한 바퀴마다). */
#if KW_CFG_PL080_LLI > 0
    d->lli_used[chan] = (uint16_t)used;
    kw_dma_sync_for_device(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#endif

    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    kw_reg_write32(ch + PL080_CH_SRC, head[0]);
    kw_reg_write32(ch + PL080_CH_DST, head[1]);
    kw_reg_write32(ch + PL080_CH_LLI, head[2]);
    kw_reg_write32(ch + PL080_CH_CONTROL, head[3]);
    /* Both request fields get the line: the field of a memory side is ignored by the controller.
     * 두 요청 필드에 모두 요청선을 넣는다. 컨트롤러는 메모리 쪽 필드를 무시한다. */
    kw_reg_write32(ch + PL080_CH_CONFIG, PL080_CC_E | PL080_CC_ITC | PL080_CC_IE |
                   KW_FIELD_PREP(PL080_CC_FLOW, x->dir) |
                   KW_FIELD_PREP(PL080_CC_DST_PERIPH, req) | KW_FIELD_PREP(PL080_CC_SRC_PERIPH, req));
    return KW_OK;
}

/* Bytes that are not written yet: the count of the block in the registers and those of the blocks behind it. The controller
 * counts at the destination.
 * 아직 쓰지 않은 바이트 수는 레지스터에 있는 블록의 남은 양과 뒤따르는 블록들의 양을 합친 값이다. 컨트롤러는 목적지에서 센다. */
static uint32_t pl080_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)
        return 0u;

    const struct pl080_cfg *cfg = dev->cfg;
    uintptr_t ch = cfg->res.base + PL080_CH(chan);
    uint32_t lli, ctl, units;

    do {                                /* a block boundary between the two reads: read again
                                         * 두 번 읽는 사이 블록이 바뀌었으므로 다시 읽는다. */
        lli = kw_reg_read32(ch + PL080_CH_LLI);
        ctl = kw_reg_read32(ch + PL080_CH_CONTROL);
    } while (lli != kw_reg_read32(ch + PL080_CH_LLI));
    units = ctl & PL080_CTL_SIZE;
#if KW_CFG_PL080_LLI > 0
    {
        const struct pl080_data *d = dev->data;
        uint32_t end = 0u;              /* a chain ends at LLI = 0, a ring at its first item
                                         * 일반 연결 목록은 LLI = 0에서, 링은 첫 항목에서 끝난다. */
        uint32_t i, idx;

#if KW_CFG_DMA_CYCLIC
        if ((d->ctlr.ch[chan].flags & KW_DMA_F_CYCLIC) != 0u) {
            /* The first item of the ring: pl080_start() has taken it first, so it is the lowest one.
             * 링의 첫 항목. pl080_start()가 가장 먼저 확보했으므로 번호가 가장 낮다. */
            for (i = 0u; i < KW_CFG_PL080_LLI - 1u && (d->lli_used[chan] & (1u << i)) == 0u; i++)
                ;
            end = d->lli_bus + 16u * i;
        }
#endif
        for (i = 0u; i < KW_CFG_PL080_LLI && (lli & ~3u) != end; i++) {    /* bounded: a dead controller gives any value
             * 멈춘 컨트롤러는 아무 값이나 줄 수 있어 상한을 둔다. */
            idx = ((lli & ~3u) - d->lli_bus) / 16u;
            if (idx >= KW_CFG_PL080_LLI)
                break;
            units += d->lli[4u * idx + 3u] & PL080_CTL_SIZE;
            lli = d->lli[4u * idx + 2u];
        }
    }
#endif
    return units << KW_FIELD_GET(PL080_CTL_SWIDTH, ctl);
}

static int pl080_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)
        return KW_EGUARD;

    const struct pl080_cfg *cfg = dev->cfg;
    int r = pl080_halt(cfg->res.base, chan);

    if (r != KW_ETIMEOUT) {
        *left = pl080_left(dev, chan);          /* the count reads 0 behind the last block
                                                 * 마지막 블록 뒤에는 남은 수가 0으로 읽힌다. */
        pl080_lli_put(dev->data, chan);
    }
    return r;
}

/* The handler of every line of the controller: the combined one, or terminal count and error. Returns 1 only if it has ended a
 * transfer or reported a round of a ring, so that a line that cannot be served gets masked.
 * 컨트롤러의 통합 선 또는 전송 수 완료선과 오류선 모두에 쓰는 핸들러다. 처리할 수 없는 선은 마스킹되도록 전송을 끝냈거나 링이
 * 한 바퀴 돌았음을 보고했을 때만 1을 반환한다. */
static int pl080_isr(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, tc, err, en, c;
    int r, s, n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock
                                                             * 호출자가 확인한 뒤 절전 상태에 들어가 클록이 없다. */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    if (pl080_glb(base, PL080_INT_STATUS) != 0u) {
        tc = kw_reg_read32(base + PL080_INT_TC_STATUS);     /* after a read: no erratum 756021
                                                             * 읽기 다음이라 정오표 756021에 해당하지 않는다. */
        err = kw_reg_read32(base + PL080_INT_ERR_STATUS);
        kw_reg_write32(base + PL080_INT_TC_CLEAR, tc);      /* exactly what was read / 읽은 값 그대로 */
        kw_reg_write32(base + PL080_INT_ERR_CLEAR, err);
        /* Read behind the clears: what the channels show now is not older than the requests that were dropped, and a request
         * that comes from now on raises the line again.
         * 요청을 지운 뒤에 읽는다. 현재 채널 상태가 지운 요청보다 이전일 수 없고 이후 새 요청이 오면 다시 인터럽트 선이
         * 올라간다. */
        en = kw_reg_read32(base + PL080_ENBLD_CHNS);
        for (c = 0u; c < d->ctlr.nchan; c++) {
            if (((tc | err) & KW_BIT(c)) == 0u || d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
                continue;
            if ((err & KW_BIT(c)) != 0u)
                d->ctlr.ch[c].result = KW_EIO;  /* the cause was cleared, but halt may time out
                                                 * 원인은 지웠으나 정지 시간이 초과될 수 있다. */
            r = d->ctlr.ch[c].result;
#if KW_CFG_DMA_CYCLIC
            if (r == KW_OK && (d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u) {
                kw_dma_complete(&d->ctlr, c, KW_OK);        /* one round or more; the ring stays busy and keeps its items
                                                             * 한 바퀴 이상 돌았다. 링은 계속 사용 중이며 항목을 유지한다. */
                n = 1;
                continue;
            }
#endif
            if ((en & KW_BIT(c)) != 0u) {
                /* Still on. At the end of a block the controller raises the request first; then it loads the next item or
                 * switches the channel off, and nobody says how long that takes. Nothing linked and nothing left to move is
                 * the end of the last block. Anything else is a block in the middle, whose request a controller may raise,
                 * too: ignored.
                 * 아직 켜져 있다. 블록이 끝날 때 컨트롤러가 먼저 요청을 올리고 다음 항목을 불러오거나 채널을 끈다. 소요 시간은
                 * 명시되지 않았다. 연결된 항목도 옮길 데이터도 없으면 마지막 블록이 끝난 것이다. 아니면 중간 블록이며 이때도
                 * 컨트롤러가 요청을 올릴 수 있어 무시한다. */
                ch = base + PL080_CH(c);
                if (r == KW_OK && (kw_reg_read32(ch + PL080_CH_LLI) != 0u ||
                                   (kw_reg_read32(ch + PL080_CH_CONTROL) & PL080_CTL_SIZE) != 0u))
                    continue;
                s = pl080_halt(base, c);                    /* it is about to go off by itself / 곧 스스로 꺼진다. */
                if (s == KW_ETIMEOUT)
                    continue;                               /* it still owns its buffers: the stop of the consumer says so
                                                             * 여전히 버퍼를 소유한다. 사용자가 정지시킬 때 확인된다. */
                if (s != KW_OK)
                    r = s;
            }
            pl080_lli_put(d, c);
            kw_dma_complete(&d->ctlr, c, r);
            n = 1;
        }
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl080_suspend(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK) {
        kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);   /* controller off: no channel is enabled
                                                             * 컨트롤러를 끈다. 활성 채널이 없다. */
        d->ctlr.marks = 0u;
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static void pl080_remove(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key, on, i;

    if (KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        for (i = 0u; i < d->ctlr.nchan; i++)
            (void)pl080_halt(cfg->res.base, i);
        kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus != 0u) {
        kw_dma_unmap(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, d->lli_bus);
        d->lli_bus = 0u;
    }
#endif
    if (on != 0u)
        (void)kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl080_api = {
    .start = pl080_start, .stop = pl080_stop, .left = pl080_left,
};

const struct kw_driver kw_drv_pl080 = {
    .isr = pl080_isr, .probe = pl080_hw_init, .remove = pl080_remove, .suspend = pl080_suspend, .resume = pl080_hw_init,
    .api = &pl080_api,
};
