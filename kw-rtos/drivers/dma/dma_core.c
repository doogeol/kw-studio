/* The core of class "dma": what every driver of a DMA controller shares. It checks the arguments, owns the lock of the
 * controller and the state of the channels, and makes one jump into the driver, with the lock held. The interface is
 * kw/drivers/dma.h.
 *
 * What the code below relies on and what it guarantees:
 * - A slot, and every word of the data of a driver, changes only under kw_dma_ctlr.lock. The lock masks interrupts, so on
 *   the interrupt core a handler never meets its own lock.
 * - KW_DMA_CH_BUSY means that the hardware was started and neither the handler nor a stop has finished with it. A slot gets
 *   busy before the lock is released, so the handler finds a channel that completes at once busy; start() of a driver runs
 *   for an idle slot only, so a running channel is never programmed again.
 * - Every transfer that was started is ended by one of two things: its callback, once, or the stop that returns. stop() of a
 *   driver clears the causes of the channel before the lock is released, so there is no callback after a stop.
 * - A channel whose stop the hardware did not confirm is never forgotten: it stays busy, or, once its owner has released it,
 *   lost. Either way it holds a reference, so its controller is neither suspended nor removed. The handlers serve busy slots
 *   only, so nobody hears of a lost one.
 * - Lock order: the controller, then any lock of a consumer. The core takes no lock of a consumer and never sleeps.
 * 모든 DMA 컨트롤러 드라이버가 공유하는 "dma" 클래스 코어. 인자를 검사하고 컨트롤러 락과 채널 상태를 관리하며 락을 잡은 채
 * 드라이버로 한 번 분기한다. 인터페이스는 kw/drivers/dma.h에 있다. 아래 코드는 다음 규칙을 전제로 하며 이를 보장한다. slot과
 * 드라이버 데이터의 모든 워드는 kw_dma_ctlr.lock을 잡아야 바꿀 수 있다. 이 락은 인터럽트를 마스킹하므로 인터럽트 코어의
 * 핸들러가 자기 락과 충돌하지 않는다. KW_DMA_CH_BUSY는 하드웨어를 시작했고 핸들러나 정지 처리가 아직 끝내지 않았다는 뜻이다.
 * 락을 놓기 전에 slot을 사용 중으로 설정하므로 즉시 완료되는 채널도 핸들러가 사용 중으로 본다. 드라이버의 start()는 유휴
 * slot에서만 실행해 동작 중인 채널을 다시 설정하지 않는다. 시작한 전송은 콜백 한 번 또는 정지 함수의 반환으로 끝난다.
 * 드라이버의 stop()이 락을 놓기 전에 채널의 인터럽트 원인을 지우므로 정지 후 콜백은 없다. 하드웨어가 정지를 확인하지 않은
 * 채널은 계속 추적한다. 사용 중으로 남거나 소유자가 반납하면 잃어버린 상태가 된다. 어느 쪽이든 참조를 유지해 컨트롤러가 절전
 * 상태로 들어가거나 제거되지 않는다. 핸들러는 사용 중인 slot만 처리하므로 잃어버린 채널에서는 아무도 통지를 받지 않는다. 락은
 * 컨트롤러부터 잡고 사용자 락을 나중에 잡는다. 코어는 사용자 락을 잡지 않고 잠들지도 않는다. */
#include <stddef.h>
#include <kw/class.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/guard.h>
#include <kw/kw_export.h>
#include <kw/reg.h>
#include "devicetree_generated.h"
#include "dma/dma_owner.h"

/* A call on a device that waits for its driver indexes kw_api_none[].
 * 드라이버를 기다리는 장치에 호출하면 kw_api_none[]을 인덱싱한다. */
_Static_assert(sizeof(struct kw_dma_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_DT_DMA_SLOTS > KW_CFG_DMA_CHANNELS
#error "KW_CFG_DMA_CHANNELS: a dmas property of the devicetree names a channel at or above it: raise the option or use a lower channel"
#endif

/* The operation of the driver behind a controller: one jump, for this file only.
 * 이 파일에서만 쓰는 컨트롤러 드라이버 연산. 한 번 분기한다. */
#define DMA_OP(dev, op)     (KW_API(dev, struct kw_dma_ops)->op)

#if KW_CFG_DMA_CYCLIC
#define DMA_FLAGS_OK        (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED | KW_DMA_F_CYCLIC)
#else
#define DMA_FLAGS_OK        (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED)
#endif

/* The slot of a channel that the caller owns, or NULL: out of range, free, or lost. Lock held.
 * 호출자가 소유한 채널의 slot. 범위 밖이거나 비어 있거나 잃어버린 채널이면 NULL이다. 락을 잡은 상태다. */
static struct kw_dma_chan *dma_chan(struct kw_dma_ctlr *c, uint32_t chan)
{
    if (chan >= c->nchan || (uint32_t)c->ch[chan].state - KW_DMA_CH_IDLE > KW_DMA_CH_BUSY - KW_DMA_CH_IDLE)
        return NULL;
    return &c->ch[chan];
}

#if KW_DT_DMA_GRANTS > 0
/* 1 if the data of a flash go through the channel now and the caller does not hold the bus. Such a transfer has to end by itself or
 * by the driver that waits for it: behind a stop of somebody else the channel is idle with nothing left, as behind a good end, and
 * the driver would report a page as written that the chip has got a part of. Lock held.
 * 채널로 플래시 데이터가 이동 중이고 호출자가 버스를 잡지 않았으면 1이다. 이런 전송은 스스로 끝나거나 기다리던 드라이버가
 * 끝내야 한다. 다른 쪽이 멈추면 채널이 정상 완료 때처럼 남은 양 없이 유휴 상태가 돼서 칩이 일부만 받은 페이지를 드라이버가 다
 * 썼다고 보고할 수 있다. 락을 잡은 상태다. */
static int dma_is_foreign(const struct kw_device *dev, uint32_t chan, const struct kw_dma_chan *ch)
{
    const struct kw_dma_grant *g;

    if (ch->state != KW_DMA_CH_BUSY || (ch->flags & KW_DMA_F_OWNER) == 0u)
        return 0;
    for (g = kw_dma_grants; g != kw_dma_grants + KW_DT_DMA_GRANTS; g++)
        if (g->dma == dev && g->chan == chan && kw_spi_is_mine(g->owner))
            return 0;
    return 1;
}
#else
#define dma_is_foreign(dev, chan, ch)   0
#endif

/* Ends the transfer of a claimed or lost channel, which is idle then; *left: bytes that were not written. Lock held. The
 * results of kw_dma_stop().
 * 확보했거나 잃어버린 채널의 전송을 끝내 유휴 상태로 만든다. *left는 쓰지 못한 바이트 수다. 락을 잡은 상태이며 결과는
 * kw_dma_stop()과 같다. */
static int dma_end(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch = &c->ch[chan];
    int r;

    *left = 0u;
    if (ch->state < KW_DMA_CH_BUSY)
        return ch->result;                      /* how the last transfer ended; nothing is left
                                                 * 마지막 전송의 결과다. 남은 양은 없다. */
    r = DMA_OP(dev, stop)(dev, chan, left);
    if (r != KW_ETIMEOUT) {                     /* stopped: KW_OK, or KW_EIO for an error that was pending
                                                 * 정지했다. KW_OK 또는 처리하지 않은 오류가 있으면 KW_EIO */
        if (ch->result == KW_EIO)               /* a previous abort saw the fault but timed out
                                                 * 이전 중단 시 폴트를 확인했으나 시간이 초과됐다. */
            r = KW_EIO;
        c->marks |= KW_DMA_M_LATE;              /* its interrupt may be on its way to a handler that finds nothing
                                                 * 인터럽트가 이미 전달 중이라 핸들러에서 할 일이 없을 수 있다. */
        ch->result = (int8_t)r;
        ch->state = KW_DMA_CH_IDLE;             /* a completion that was pending is gone: no callback
                                                 * 대기 중이던 완료를 처리했으므로 콜백은 없다. */
    }
    return r;
}

int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg)
{
    KW_DEVICE_REQUIRE(DMA, dev);
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, left;
    int r, lost = 0;

    r = kw_dev_get(dev);                        /* KW_ENODEV unless ready; the controller keeps its driver
                                                 * 준비되지 않았으면 KW_ENODEV다. 컨트롤러가 드라이버를 유지한다. */
    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&c->lock);
    if (chan >= c->nchan || req > 255u) {
        r = KW_EINVAL;
    } else {
        ch = &c->ch[chan];
        if (ch->state != KW_DMA_CH_FREE) {
            /* A lost channel still holds its old reference. Reuse it only once the hardware has stopped.
             * 잃어버린 채널에는 이전 참조가 남아 있다. 하드웨어가 정지한 뒤에만 다시 할당한다. */
            if (ch->state != KW_DMA_CH_LOST || dma_end(dev, chan, &left) == KW_ETIMEOUT) {
                r = KW_EBUSY;
                goto out;
            }
            lost = 1;
        }
        ch->done = done;
        ch->arg = arg;
        ch->req = (uint8_t)req;
        ch->result = KW_OK;
        ch->state = KW_DMA_CH_IDLE;
    }
out:
    kw_drv_spin_unlock(&c->lock, key);
    if (r != KW_OK || lost)
        kw_dev_put(dev);                        /* one reference per claimed channel, never two
                                                 * 확보한 채널마다 참조 하나만 둔다. 둘을 두지 않는다. */
    return r;
}

/* Lock held. KW_EIO describes the last transfer. Only a timeout leaves the hardware running.
 * 락을 잡은 상태다. KW_EIO는 마지막 전송의 오류다. 시간 초과일 때만 하드웨어가 여전히 동작할 수 있다. */
static inline int dma_free_stopped(struct kw_dma_chan *ch, int result)
{
    if (result == KW_ETIMEOUT)
        return KW_ETIMEOUT;
    ch->state = KW_DMA_CH_FREE;
    return KW_OK;
}

/* Both callers supply private storage for the residue, even on error. Only a successful stop publishes it.
 * Release the channel under the same lock, then put its reference outside the lock.
 * 남은 바이트 수는 두 호출자 모두 지역 변수로 받는다. 정지에 성공한 경우에만 사용자에게 전달한다.
 * 채널 반납은 정지와 같은 락 구간에서 처리하고 참조는 락 밖에서 내려놓는다. */
static __attribute__((noinline)) int dma_finish(const struct kw_device *dev, uint32_t chan, uint32_t *left, int release)
{
    KW_DEVICE_REQUIRE(DMA, dev);
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(c, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (dma_is_foreign(dev, chan, ch)) {
        r = KW_EPERM;
    } else {
        r = dma_end(dev, chan, left);
        if (release) {
            r = dma_free_stopped(ch, r);
            if (r == KW_ETIMEOUT)
                ch->state = KW_DMA_CH_LOST;     /* retain the slot and reference, suppress callbacks
                                                 * 슬롯과 참조를 보존하고 콜백을 막는다. */
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (r == KW_OK && release)
        kw_dev_put(dev);
    return r;
}

int kw_dma_release(const struct kw_device *dev, uint32_t chan)
{
    uint32_t ignored;

    return dma_finish(dev, chan, &ignored, 1);
}

int kw_dma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    uint32_t n;
    int r = dma_finish(dev, chan, &n, 0);

    if (r == KW_OK && left != NULL)
        *left = n;
    return r;
}

__attribute__((noinline)) uint32_t kw_dma_burst(const struct kw_device *dev, uint32_t width, uint32_t want)
{
    if (!KW_DEVICE_IS(DMA, dev))
        return 0u;
    const struct kw_dma_ctlr *c = dev->data;
    uint32_t b = 128u;

    while (b > 1u && (b > want || (c->bursts & b) == 0u || b * width > c->burst_bytes))
        b >>= 1;
    return b;
}

/* The last look at the addresses of a transfer before the controller gets them, behind that of kw_dma_map(): a bus master
 * with a wrong address destroys whatever lies there. 1: good. 0: *at and *len are what no bus master may touch.
 * kw_dma_map() 검사 뒤 컨트롤러에 주소를 넘기기 직전의 마지막 검사다. 버스 마스터에 잘못된 주소를 주면 그 위치의 데이터가
 * 손상된다. 1이면 정상이다. 0이면 *at와 *len은 어떤 버스 마스터도 접근하면 안 되는 영역이다. */
static int dma_memory(const struct kw_dma_xfer *x, uint32_t *at, uint32_t *len)
{
    if (x->dir != KW_DMA_DEV_TO_MEM) {
        *at = x->src;
        *len = (x->flags & KW_DMA_F_SRC_FIXED) != 0u ? x->width : x->len;
        if (!kw_dma_ram_ok(*at, *len, KW_DMA_TO_DEVICE))
            return 0;
    }
    if (x->dir != KW_DMA_MEM_TO_DEV) {
        *at = x->dst;
        *len = (x->flags & KW_DMA_F_DST_FIXED) != 0u ? x->width : x->len;
        if (!kw_dma_ram_ok(*at, *len, KW_DMA_FROM_DEVICE))
            return 0;
    }
    return 1;
}

/* ---- register blocks that are closed to DMA ---------------------------------------------------------
 * DMA 접근을 막은 레지스터 블록 */
#if KW_DT_DMA_CLOSED > 0
_Static_assert(KW_DMA_PASS_OWNER >> 8 == KW_DMA_F_OWNER && (DMA_FLAGS_OK & KW_DMA_F_OWNER) == 0u, "dma_run() makes one of the other");
#define DMA_CLOSED  1u                          /* `how` of dma_run() / dma_run()의 `how` 값 */

/* The register of a peripheral transfer: it does not advance.
 * 주변 장치 전송의 레지스터 주소는 고정이다. */
static inline uint32_t dma_reg(const struct kw_dma_xfer *x) { return x->dir == KW_DMA_MEM_TO_DEV ? x->dst : x->src; }

/* The entry check, with the constants in the code: does the device side that the caller names lie in a closed block?
 * 함수 진입 시 코드의 상수로 호출자가 지정한 장치 쪽 주소가 차단 블록에 속하는지 확인한다. */
static inline uint32_t dma_is_closed(const struct kw_dma_xfer *x)
{
    const uint32_t reg = dma_reg(x);

    return x->dir != KW_DMA_MEM_TO_MEM && kw_dt_dma_closed(reg, reg + x->width - 1u) ? DMA_CLOSED : 0u;
}

#if KW_DT_DMA_GRANTS > 0
/* The row of the generated table that lets this transfer use a data register inside a closed block, or NULL.
 * 차단 블록의 데이터 레지스터를 이 전송에 허용하는 생성된 표의 행. 없으면 NULL */
static const struct kw_dma_grant *dma_grant(const struct kw_device *dev, uint32_t chan, uint32_t dir, uint32_t reg)
{
    const struct kw_dma_grant *g;

    for (g = kw_dma_grants; g != kw_dma_grants + KW_DT_DMA_GRANTS; g++)
        if (g->reg == reg && g->chan == chan && g->dma == dev && dir <= KW_DMA_DEV_TO_MEM && (g->dirs >> dir & 1u) != 0u)
            return g;
    return NULL;
}
#endif

/* 1 if [at, at + len) is a range and no byte of it is closed: the table, not the constants of the entry check. The rows are sorted and
 * apart from each other, so the first one behind `at` decides.
 * [at, at + len)이 유효한 범위이고 차단된 바이트가 없으면 1이다. 진입 시 검사에 쓴 상수 대신 표를 쓴다. 행이 정렬돼 있고 서로
 * 겹치지 않아 `at` 뒤 첫 행으로 판단한다. */
static int dma_is_open(uint32_t at, uint32_t len)
{
    const struct kw_dma_closed *b;

    if (len == 0u || len - 1u > UINT32_MAX - at)
        return 0;
    for (b = kw_dma_closed; b != kw_dma_closed + KW_DT_DMA_CLOSED; b++) {
        if (at < b->base)
            return len <= b->base - at;
        if (at - b->base < b->size)
            return 0;
    }
    return 1;
}

/* The cold half of KW_DMA_ISSUE() and KW_DMA_REISSUE(): a side is near a closed block, or the pass is not the one of a plain start.
 * It judges what the driver is about to write into the hardware and relies on nothing that kw_dma_start() has found out.
 * KW_DMA_ISSUE()와 KW_DMA_REISSUE()에서 드물게 실행하는 부분. 한쪽 주소가 차단 블록에 가깝거나 일반 시작용 허가 값이 아닐 때
 * 쓴다. kw_dma_start()의 판단에 의존하지 않고 드라이버가 실제로 하드웨어에 쓰려는 값을 검사한다. */
int kw_dma_issue_cold(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how)
{
    struct kw_dma_ctlr *c = dev->data;
    const uint32_t wl = how & 0xFFu, open = kw_dma_pass_open(x, chan);
    uint32_t side, owner;

    if ((how & KW_DMA_AGAIN) == 0u) {
        const uint32_t pass = c->pass;

        owner = pass == (open | KW_DMA_PASS_OWNER);
        if (!KW_GUARD_CHECK(DMA_PASS, owner != 0u || pass == open))
            return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, chan);
    } else {
        owner = c->ch[chan].flags & KW_DMA_F_OWNER;
    }
    for (side = 0u; side < 2u; side++) {
        const uint32_t at = side == 0u ? x->src : x->dst;
        const int device = x->dir == (side == 0u ? KW_DMA_DEV_TO_MEM : KW_DMA_MEM_TO_DEV);
        const int stays = device || (x->flags & (side == 0u ? KW_DMA_F_SRC_FIXED : KW_DMA_F_DST_FIXED)) != 0u;
        const uint32_t len = !stays ? x->len : wl <= 3u ? 1u << wl : 0u;
        int good;

#if KW_DT_DMA_GRANTS > 0
        if (owner != 0u && device) {                /* the data register, of 32 bits, and nothing else
                                                     * 32비트 데이터 레지스터만 허용한다. */
            const struct kw_dma_grant *g = len <= 4u ? dma_grant(dev, chan, x->dir, at) : NULL;

            /* The pass is a word in RAM: who starts holds the bus as well. A handler that goes on with a transfer holds nothing.
             * 허가 값은 RAM에 둔 워드다. 시작하는 쪽은 버스까지 잡고 있다. 전송을 이어 가는 핸들러는 아무것도 잡지 않는다. */
            good = g != NULL && ((how & KW_DMA_AGAIN) != 0u || kw_spi_is_mine(g->owner));
        } else
#endif
            good = dma_is_open(at, len);
        if (!KW_GUARD_CHECK(DMA_ISSUE, good))
            return kw_guard_trip(KW_GUARD_SITE_DMA, at, len);
    }
    (void)owner;
    if ((how & KW_DMA_AGAIN) == 0u)
        c->pass = 0u;
    return KW_OK;
}

/* KW_DMA_SLOT() of a driver whose stop() or left() has been called past this file: dma_chan() knows no such channel.
 * 이 파일을 거치지 않고 드라이버의 stop()이나 left()를 호출한 경우의 KW_DMA_SLOT(). dma_chan()에 이런 채널은 없다. */
int kw_dma_no_slot(const struct kw_device *dev, uint32_t chan)
{
    return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, chan);
}

/* The state has one writer, the driver core; that of a copy of the device may say anything, so it has to be one of the image. The core
 * also calls remove() behind a probe() whose interrupt line was refused, in the state of a start.
 * 상태를 쓰는 곳은 드라이버 코어뿐이다. 복제한 장치의 상태는 아무 값이나 가질 수 있으므로 이미지에 포함된 장치인지 확인한다.
 * 코어는 probe() 후 인터럽트 선이 거부됐을 때도 시작 중인 상태에서 remove()를 호출한다. */
int kw_dma_life(const struct kw_device *dev, uint32_t what)
{
    const uint32_t state = kw_dev_state(dev);
    uint32_t i;

    for (i = 0u; i < KW_DT_NUM_DEVICES && kw_devices[i] != dev; i++)
        ;
    if (KW_GUARD_CHECK(DMA_LIFE, i < KW_DT_NUM_DEVICES && (state == KW_DEV_STARTING || (what == KW_DMA_LIFE_STOP && state == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, what);
}
#else
#define DMA_CLOSED          0u                  /* nothing is / 차단된 곳이 없다. */
#define dma_is_closed(x)    0
#endif

/* ---- start -------------------------------------------------------------------------------------------
 * 시작 */
/* Return log2(width) or a negative error. Including width in the alignment check rejects non-powers of two.
 * log2(width) 또는 음수인 오류 코드를 반환한다. 정렬 검사에 width를 포함해 2의 거듭제곱만 허용한다. */
static __attribute__((noinline)) int dma_shape(const struct kw_device *dev, const struct kw_dma_xfer *x)
{
    uint32_t wl;

    if ((uint32_t)x->width - 1u > 7u || x->dir > KW_DMA_DEV_TO_MEM || x->len == 0u ||
        ((x->src | x->dst | x->len | x->width) & (x->width - 1u)) != 0u)
        return KW_EINVAL;
    /* Only advancing memory addresses have to cover the whole transfer on the 32-bit bus. The comparison, which is almost
     * never true, comes first: this function has a limit of cycles (tests/emu/test_dma_pl330_m0.py).
     * 증가하는 메모리 주소만 32비트 버스로 전송 전체를 포괄해야 한다. 이 함수는 사이클 수에 제한이 있어 거의 항상 거짓인
     * 비교부터 한다(tests/emu/test_dma_pl330_m0.py). */
    if ((x->len - 1u > UINT32_MAX - x->src && x->dir != KW_DMA_DEV_TO_MEM && !(x->flags & KW_DMA_F_SRC_FIXED)) ||
        (x->len - 1u > UINT32_MAX - x->dst && x->dir != KW_DMA_MEM_TO_DEV && !(x->flags & KW_DMA_F_DST_FIXED)))
        return KW_EINVAL;
    if ((x->flags & ~DMA_FLAGS_OK) != 0u)
        return KW_ENOTSUP;
    /* A peripheral and its controller must mean the same burst: never round.
     * 주변 장치와 컨트롤러의 버스트 크기가 같아야 하므로 반올림하지 않는다. */
    if (x->dir != KW_DMA_MEM_TO_MEM && x->burst != 0u && kw_dma_burst(dev, x->width, x->burst) != x->burst)
        return KW_EINVAL;
    /* Valid widths 1, 2, 4, 8 map to 0, 1, 2, 3. The last shift subtracts one only for 8, without a CLZ helper on M0.
     * 허용한 폭 1, 2, 4, 8은 각각 0, 1, 2, 3이다. 8일 때만 1을 빼므로 M0에서도 CLZ 보조 함수 호출이 없다. */
    wl = (x->width >> 1u) - (x->width >> 3u);
    return (int)wl;
}

#if KW_DT_DMA_GRANTS > 0
#define DMA_RUN_INLINE __attribute__((noinline))        /* two callers / 두 곳에서 호출한다. */
#else
#define DMA_RUN_INLINE inline __attribute__((always_inline))
#endif
/* how: 0, DMA_CLOSED: the device side is closed to DMA, or KW_DMA_PASS_OWNER: it is, and the caller has come through the door.
 * how는 0, DMA_CLOSED(장치 쪽이 DMA에 닫힘) 또는 KW_DMA_PASS_OWNER(닫혀 있지만 지정한 진입점을 거침)다. */
static DMA_RUN_INLINE int dma_run(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, wl, at = 0u, len = 0u;
    int r, good;

    r = dma_shape(dev, x);
    if (r < 0)
        return r;
    wl = (uint32_t)r;
    good = dma_memory(x, &at, &len);            /* not under the lock: it masks interrupts
                                                 * 락은 인터럽트를 마스킹하므로 잡기 전에 처리한다. */

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(c, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (!kw_dev_is_ready(dev)) {
        r = KW_ENODEV;                          /* suspended: suspend() of the driver looks under the same lock
                                                 * 절전 상태다. 드라이버의 suspend()도 같은 락을 잡고 확인한다. */
    } else if (ch->state != KW_DMA_CH_IDLE) {
        r = KW_EBUSY;
    } else if (!KW_GUARD_CHECK(DMA_M3, good)) {
        r = kw_guard_trip(KW_GUARD_SITE_DMA, at, len);
#if KW_DT_DMA_CLOSED > 0
    } else if (!KW_GUARD_CHECK(DMA_ENTRY, how != DMA_CLOSED)) {
        r = kw_guard_trip(KW_GUARD_SITE_DMA, dma_reg(x), x->len);
#endif
    } else {
#if KW_DT_DMA_CLOSED > 0
        c->pass = (uint16_t)(kw_dma_pass_open(x, chan) | (how & KW_DMA_PASS_OWNER));
#endif
        r = DMA_OP(dev, start)(dev, chan, x, wl);
#if KW_DT_DMA_CLOSED > 0
        c->pass = 0u;                           /* also behind a driver that has not used it */
#endif
        if (r == KW_OK) {
            ch->result = KW_OK;                 /* faults stay latched for this transfer only / 폴트는 이 전송 동안만 유지한다. */
            ch->flags = (uint8_t)(x->flags | (how & KW_DMA_PASS_OWNER) >> 8);      /* KW_DMA_F_OWNER / KW_DMA_F_OWNER 플래그 */
            ch->state = KW_DMA_CH_BUSY;         /* before the lock is released: the handler needs the lock
                                                 * 핸들러에도 락이 필요하므로 락을 놓기 전에 처리한다. */
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    return r;
}

int kw_dma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    if (!KW_DEVICE_IS(DMA, dev) || x == NULL)
        return KW_EINVAL;
#if KW_DT_DMA_CLOSED > 0
    /* The driver reads the addresses again behind every check, also behind its own. They are ours from here on: a handler or another
     * core that changes *x meanwhile changes nothing.
     * 드라이버는 자체 검사를 포함한 모든 검사 뒤에 주소를 다시 읽는다. 여기부터 우리가 사본을 보관하므로 그사이 핸들러나 다른
     * 코어가 *x를 바꿔도 영향이 없다. */
    const struct kw_dma_xfer own = *x;

    x = &own;
#endif
    return dma_run(dev, chan, x, dma_is_closed(x));
}

#if KW_DT_DMA_GRANTS > 0
/* For drivers/spi/spi_dma.c: no export line, see dma_owner.h.
 * drivers/spi/spi_dma.c 전용. 내보내기 항목이 없다. dma_owner.h 참고 */
int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    const struct kw_dma_grant *g;

    if (x == NULL)
        return KW_EINVAL;
    if (!dma_is_closed(x))
        return kw_dma_start(dev, chan, x);
    g = x->width <= 4u ? dma_grant(dev, chan, x->dir, dma_reg(x)) : NULL;
    if (g != NULL && !kw_spi_is_mine(g->owner))
        return KW_EPERM;
    if (!KW_GUARD_CHECK(DMA_OWNER, g != NULL))
        return kw_guard_trip(KW_GUARD_SITE_DMA, dma_reg(x), x->len);
    return dma_run(dev, chan, x, KW_DMA_PASS_OWNER);
}
#endif

int kw_dma_status(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    KW_DEVICE_REQUIRE(DMA, dev);
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, n = 0u;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(c, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (ch->state == KW_DMA_CH_BUSY) {
        r = KW_DMA_BUSY;
        n = DMA_OP(dev, left)(dev, chan);
    } else {
        r = ch->result;
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (left != NULL)
        *left = n;
    return r;
}

int kw_dma_poll(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(DMA, dev);
    struct kw_dma_ctlr *c = dev->data;
    uint32_t key, late;
    int r;

    if (!kw_dev_is_ready(dev))
        return 0;                               /* suspended or failed: its clock may be off. The handler looks again, locked
                                                 * 절전 또는 실패 상태면 클록이 꺼져 있을 수 있다. 핸들러가 락을 잡고 다시
                                                 * 확인한다. */
    /* The mark is for the interrupt handler: taken away for this run, so that the result says what this run has done, and set
     * behind one that did the work of an interrupt which may still come.
     * 인터럽트 핸들러용 표시다. 이번 실행 결과가 실제로 한 일을 나타내도록 먼저 지운다. 아직 들어올 수 있는 인터럽트의 일을
     * 대신 처리했다면 실행 뒤에 다시 설정한다. */
    key = kw_drv_spin_lock(&c->lock);
    late = c->marks & KW_DMA_M_LATE;
    c->marks = (uint8_t)(c->marks & ~KW_DMA_M_LATE);
    kw_drv_spin_unlock(&c->lock, key);
    r = dev->drv->isr(dev);
    if (r != 0 || late != 0u) {
        key = kw_drv_spin_lock(&c->lock);
        c->marks |= KW_DMA_M_LATE;
        kw_drv_spin_unlock(&c->lock, key);
    }
    return r;
}

int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us)
{
    KW_DEVICE_REQUIRE(DMA, dev);
    uint32_t left = 0u;
    int r;

    for (;;) {
        (void)kw_dma_poll(dev);
        r = kw_dma_status(dev, chan, NULL);
        if (r != KW_DMA_BUSY)
            return r;
        if (timeout_us == 0u)
            break;
        timeout_us--;
        kw_drv_udelay(1u);
    }
    r = kw_dma_stop(dev, chan, &left);          /* left 0: it has completed after all / left가 0이면 결국 완료됐다. */
    return r == KW_OK && left != 0u ? KW_ETIMEOUT : r;
}

/* ---- for the drivers --------------------------------------------------------------------------------
 * 드라이버용 */
void kw_dma_complete(struct kw_dma_ctlr *c, uint32_t chan, int status)
{
    struct kw_dma_chan *ch = &c->ch[chan];

    ch->result = (int8_t)status;
#if KW_CFG_DMA_CYCLIC
    if (status != KW_OK || (ch->flags & KW_DMA_F_CYCLIC) == 0u)
#endif
        ch->state = KW_DMA_CH_IDLE;
    if (ch->done != NULL)
        ch->done(ch->arg, status);
}

int kw_dma_busy(const struct kw_dma_ctlr *c)
{
    const struct kw_dma_chan *ch = c->ch;
    uint32_t n = c->nchan;

    while (n-- != 0u)
        if ((ch++)->state >= KW_DMA_CH_BUSY)
            return 1;
    return 0;
}

uint32_t kw_dma_id4(uintptr_t addr)
{
    uint32_t id = 0u, i;

    /* Each register supplies the low byte. Keep the read order and put the first byte in bits 7..0.
     * 각 레지스터의 하위 바이트만 쓴다. 읽는 순서를 유지하고 첫 바이트를 비트 7..0에 둔다. */
    for (i = 0u; i < 4u; i++) {
        id = (id >> 8) | (kw_reg_read32(addr) << 24);
        addr += 4u;
    }
    return id;
}

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the structures that a driver of this class compiles in.
 * 이 클래스 드라이버에 컴파일되는 구조체를 내보내기 키에 포함하려고 별도 함수로 둔다. */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
#endif

/* ---- a module that goes -----------------------------------------------------------------------------
 * 모듈을 내릴 때 */
#if KW_CFG_MODULES
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t i, chan, n = 0u;

    for (i = 0u; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        struct kw_dma_ctlr *c = dev->data;

        if (kw_dev_class[i] != KW_CLASS_DMA || dev->drv == NULL)
            continue;                           /* a controller that waits for its driver may have no data at all
                                                 * 드라이버를 기다리는 컨트롤러는 데이터가 전혀 없을 수도 있다. */
        for (chan = 0u; chan < c->nchan; chan++) {
            struct kw_dma_chan *ch = &c->ch[chan];
            uint32_t key = kw_drv_spin_lock(&c->lock);
            /* Look and release in one lock section: the thread of the module may still give the channel back itself, and
             * another consumer may claim it.
             * 같은 락 구간에서 확인과 반납을 처리한다. 모듈 스레드가 직접 채널을 반납하고 그사이에 다른 사용자가 확보할 수도
             * 있기 때문이다. */
            int mine = ch->state != KW_DMA_CH_FREE &&
                       ((uintptr_t)ch->done - lo < hi - lo || (uintptr_t)ch->arg - lo < hi - lo);
            uint32_t left;
            int r = mine ? dma_free_stopped(ch, dma_end(dev, chan, &left)) : KW_EINVAL;

            kw_drv_spin_unlock(&c->lock, key);
            if (r == KW_OK)
                kw_dev_put(dev);
            n += (uint32_t)mine;                /* KW_ETIMEOUT counts, too: the loader asks again
                                                 * KW_ETIMEOUT도 센다. 로더가 다시 확인한다. */
        }
    }
    return n;
}
#endif

/* ---- exports for loadable modules -------------------------------------------------------------------
 * 적재형 모듈에 내보내는 항목 */
KW_EXPORT_HEADER(dma, "kw/drivers/dma.h");
KW_EXPORT_RULE(dma, "const " KW_EXPORT_CODES
               " KW_DMA_MEM_TO_MEM KW_DMA_MEM_TO_DEV KW_DMA_DEV_TO_MEM KW_DMA_F_SRC_FIXED KW_DMA_F_DST_FIXED "
               "KW_DMA_F_CYCLIC KW_DMA_F_DEV_FC KW_DMA_BUSY");
KW_EXPORT(dma, kw_dma_request);
KW_EXPORT(dma, kw_dma_release);
KW_EXPORT(dma, kw_dma_burst);
KW_EXPORT(dma, kw_dma_start);
KW_EXPORT(dma, kw_dma_stop);
KW_EXPORT(dma, kw_dma_status);
KW_EXPORT(dma, kw_dma_poll);
KW_EXPORT(dma, kw_dma_wait);
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(dma_drv, "kw/drivers/dma.h");
KW_EXPORT_RULE(dma_drv, "const " KW_EXPORT_CODES
               " KW_DMA_MEM_TO_MEM KW_DMA_MEM_TO_DEV KW_DMA_DEV_TO_MEM KW_DMA_F_SRC_FIXED KW_DMA_F_DST_FIXED "
               "KW_DMA_F_CYCLIC KW_DMA_F_DEV_FC KW_DMA_BUSY KW_DMA_CH_FREE KW_DMA_CH_IDLE KW_DMA_CH_BUSY "
               "KW_DMA_CH_LOST KW_DMA_M_ON KW_DMA_M_LATE");
KW_EXPORT_ATTR(dma_drv, kw_dma_driver_register, kw_dma_driver_register, "uses=kw_driver,kw_dma_ops,kw_dma_ctlr");
KW_EXPORT(dma_drv, kw_dma_complete);
KW_EXPORT(dma_drv, kw_dma_busy);
KW_EXPORT(dma_drv, kw_dma_id4);
#endif
