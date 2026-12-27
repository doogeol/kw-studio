/* One data phase of an SPI controller by DMA (kw/drivers/spi_dma.h). In the image only if a driver calls it.
 * SPI 컨트롤러의 데이터 단계 하나를 DMA로 처리한다(kw/drivers/spi_dma.h). 드라이버가 호출할 때만 이미지에 포함한다. */
#include "devicetree_generated.h"
#include "dma/dma_owner.h"
#include <kw/drivers/spi_dma.h>
#include <kw/guard.h>

#if KW_DT_CLASS_DMA > 0
/* Callback of both channels. The lock of the DMA controller is held: it guards `pending` and the wake-up.
 * 두 채널의 공통 콜백. DMA 컨트롤러 락을 잡아 `pending`과 깨우기를 보호한다. */
static void spi_dma_done(void *arg, int status)
{
    struct kw_spi_dma *s = arg;

    if (status != KW_OK || --s->pending == 0u)
        kw_drv_wake(&s->wait);
}

int kw_spi_dma_init(struct kw_spi_dma *s, const struct kw_device *dma, uint32_t rx, uint32_t tx, uint32_t depth, uint32_t min)
{
    int r;

    s->min = UINT32_MAX;
    s->dma = NULL;
    if (dma == NULL)
        return KW_OK;
    r = kw_dma_request(dma, rx & 0xFFu, rx >> 8, spi_dma_done, s);
    if (r != KW_OK)
        return r;
    if (tx != rx) {
        r = kw_dma_request(dma, tx & 0xFFu, tx >> 8, spi_dma_done, s);
        if (r != KW_OK) {
            (void)kw_dma_release(dma, rx & 0xFFu);
            return r;
        }
    }
    s->chan[0] = (uint8_t)rx;
    s->chan[1] = (uint8_t)tx;
    s->burst = (uint8_t)kw_dma_burst(dma, 1u, depth / 2u);
    s->dma = dma;
    s->min = min;
    return KW_OK;
}

/* The result of kw_dma_release() is not needed: a channel that does not stop is lost to the class, and no callback reaches s
 * afterwards.
 * kw_dma_release()의 결과는 필요 없다. 멈추지 않는 채널은 클래스가 잃어버린 상태로 관리하며 이후 s로 콜백이 오지 않는다. */
void kw_spi_dma_exit(struct kw_spi_dma *s)
{
    if (s->dma == NULL)
        return;
    (void)kw_dma_release(s->dma, s->chan[0]);
    if (s->chan[1] != s->chan[0])
        (void)kw_dma_release(s->dma, s->chan[1]);
    s->dma = NULL;
    s->min = UINT32_MAX;
}

/* Memory of side i (0 receive, 1 transmit) and the length to map: the buffer, or the fixed unit.
 * i 방향(0은 수신, 1은 송신)의 메모리와 매핑할 길이. 버퍼 또는 고정 단위다. */
static const void *spi_dma_mem(const struct kw_spi_dma *s, const struct kw_spi_dma_job *j, uint32_t i, uint32_t *len)
{
    const void *p = i != 0u ? (const void *)j->tx : (const void *)j->rx;

    *len = j->n;
    if (p == NULL) {
        p = s->scratch;
        *len = sizeof s->scratch;
    }
    return p;
}

static enum kw_dma_dir spi_dma_dir(uint32_t i)
{
    return i != 0u ? KW_DMA_TO_DEVICE : KW_DMA_FROM_DEVICE;
}

/* End the channel of side i and take its buffer back. r: what to say when bytes are left. The buffer goes back also when the
 * stop is not confirmed: the request lines of the SPI controller are off and never go on again, because every error gives DMA
 * up, and the channel has had the time of the stop to write what it had loaded (kw_dma_stop()).
 * i 방향의 채널을 끝내고 버퍼를 돌려받는다. r은 바이트가 남았을 때 반환할 값이다. 정지를 확인하지 못해도 버퍼를 돌려받는다.
 * 오류가 나면 DMA를 포기하므로 꺼 둔 SPI 컨트롤러의 요청선은 다시 켜지지 않고 채널이 정지 처리 동안 읽어 둔 내용을 쓸 시간이
 * 있었기 때문이다(kw_dma_stop()). */
static int spi_dma_stop(struct kw_spi_dma *s, const struct kw_spi_dma_job *j, uint32_t i, int r)
{
    uint32_t left = 0u, len;
    const void *p = spi_dma_mem(s, j, i, &len);
    int st = kw_dma_stop(s->dma, s->chan[i], &left);

    kw_dma_unmap(p, len, spi_dma_dir(i), j->bus[i]);
    if (st == KW_ETIMEOUT)
        return KW_EIO;
    return st != KW_OK ? st : left != 0u ? r : KW_OK;
}

uint32_t kw_spi_dma_begin(struct kw_spi_dma *s, struct kw_spi_dma_job *j)
{
    struct kw_dma_xfer x;
    const void *p;
    uint32_t i, len;
    int failed = 0, r;

    if (j->len < s->min || (((uintptr_t)j->tx | (uintptr_t)j->rx) & (KW_DMA_ALIGN - 1u)) != 0u ||
        (j->sides == (KW_SPI_DMA_RX | KW_SPI_DMA_TX) && j->tx == j->rx) || !kw_drv_can_block())
        return 0u;
    /* No list, no single requests, no part of a cache line: what is left over goes by the loop of the driver.
     * 목록, 단일 요청, 캐시 라인 일부는 쓰지 않는다. 나머지는 드라이버의 루프에서 처리한다. */
    j->n = (j->len < KW_SPI_DMA_MAX ? j->len : KW_SPI_DMA_MAX) & ~((s->burst - 1u) | (KW_DMA_ALIGN - 1u));
    if (j->n == 0u)
        return 0u;                                      /* kw,dma-min below a cache line; no reason to give DMA up
                                                         * kw,dma-min이 캐시 라인보다 작다. DMA 사용을 포기할 이유는 없다. */
    s->pending = (uint8_t)((j->sides + 1u) >> 1);       /* one or two channels; no callback can come now
                                                         * 채널은 하나 또는 둘이다. 지금은 콜백이 올 수 없다. */
    kw_drv_wait_prepare(&s->wait, s->dma);              /* the DMA controller: its interrupt lines wake the thread
                                                         * DMA 컨트롤러의 인터럽트 선이 스레드를 깨운다. */
    x.len = j->n;
    x.width = 1u;
    x.burst = s->burst;
    for (i = 0u; i < 2u; i++) {
        if ((j->sides & (1u << i)) == 0u)
            continue;
        p = spi_dma_mem(s, j, i, &len);
        if (p == s->scratch)
            s->scratch[0] = 0xFFu;
        if (kw_dma_map(p, len, spi_dma_dir(i), &j->bus[i]) != KW_OK)
            break;                                      /* a buffer DMA may not take: DMA stays in use
                                                         * DMA가 사용할 수 없는 버퍼다. DMA 자체는 계속 사용한다. */
        if (i == 0u) {
            x.src = j->reg;
            x.dst = j->bus[0];
            x.dir = KW_DMA_DEV_TO_MEM;
        } else {
            x.src = j->bus[1];
            x.dst = j->reg;
            x.dir = KW_DMA_MEM_TO_DEV;
        }
        x.flags = p != s->scratch ? 0u : i == 0u ? KW_DMA_F_DST_FIXED : KW_DMA_F_SRC_FIXED;
        /* A piece that runs along its buffer is as long as what was mapped, whatever has happened to j since.
         * 버퍼를 따라가는 조각의 길이는 이후 j가 어떻게 바뀌든 매핑한 길이와 같다. */
        r = KW_GUARD_CHECK(SPI_DMA_M3, x.flags != 0u || x.len == len) ? kw_dma_start_owner(s->dma, s->chan[i], &x) :
            kw_guard_trip(KW_GUARD_SITE_DMA, j->bus[i], x.len);
        if (r != KW_OK) {
            kw_dma_unmap(p, len, spi_dma_dir(i), j->bus[i]);
            j->n = x.len;                               /* what the receive side was mapped with / 수신 쪽을 매핑할 때 쓴 값 */
            failed = r != KW_EPERM;                     /* somebody without the lock of the bus: no reason to give DMA up
                                                         * 버스 락 없이 호출했다. DMA 사용을 포기할 이유는 없다. */
            break;
        }
    }
    if (i == 2u)
        return j->n;
    if (i == 1u && (j->sides & KW_SPI_DMA_RX) != 0u && spi_dma_stop(s, j, 0u, KW_OK) != KW_OK)
        failed = 1;
    if (failed != 0)
        kw_spi_dma_exit(s);                             /* nothing runs any more, and nothing is mapped
                                                         * 동작 중인 채널도 남은 매핑도 없다. */
    return 0u;
}

int kw_spi_dma_end(struct kw_spi_dma *s, struct kw_spi_dma_job *j, int r)
{
    uint32_t i;
    int st, res = KW_OK;

    if (r == KW_OK)
        r = KW_EIO;                     /* for a channel with bytes left: an error event ended the wait
                                         * 바이트가 남은 채널은 오류 이벤트로 대기가 끝났다. */
    for (i = 2u; i-- != 0u;) {
        if ((j->sides & (1u << i)) == 0u)
            continue;
        st = spi_dma_stop(s, j, i, r);
        if (st != KW_OK && res != KW_EIO)
            res = st;
    }
    if (res != KW_OK) {
        kw_spi_dma_exit(s);
        return res;
    }
    j->len -= j->n;
    if (j->tx != NULL)
        j->tx += j->n;
    if (j->rx != NULL)
        j->rx += j->n;
    return KW_OK;
}
#endif
