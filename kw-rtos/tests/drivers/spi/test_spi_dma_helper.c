/* Host test of the DMA helper of the SPI controller drivers (drivers/spi/spi_dma.c) against a scripted class dma: which phases
 * use DMA, the pieces, the order of the calls, every outcome of a piece, what is given back after a failure.
 * SPI 컨트롤러 드라이버의 DMA 도우미(drivers/spi/spi_dma.c)를 정해진 순서로 응답하는 dma 클래스와 함께 호스트에서 테스트한다.
 * DMA를 쓰는 단계와 전송 조각, 호출 순서, 조각별 모든 결과, 실패 후의 반납 항목을 확인한다. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/spi_dma.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the scripted class -------------------------------------------------------------------------------
 * 정해진 순서로 응답하는 클래스 */
#define NCHAN 8u
static struct {
    void (*done)(void *, int);
    void *arg;
    uint32_t req, left;                                     /* left, stop: what kw_dma_stop() says
                                                             * left와 stop은 kw_dma_stop()이 알려 주는 값이다. */
    int stop, request, start;                               /* results / 결과 */
    struct kw_dma_xfer x;
} ch[NCHAN];
static char order[64];                                      /* q request, l release, s start, p stop, each with the channel
                                                             * q는 요청, l은 반납, s는 시작, p는 정지다. 각각 채널을 함께
                                                             * 기록한다. */
static uint32_t norder, burst_max;
static struct kw_spi_dma_job *wild;                         /* the next start writes wild_n over the length of this job
                                                             * 다음 시작 때 이 작업의 길이를 wild_n으로 덮어쓴다. */
static uint32_t wild_n;

static void did(char what, uint32_t chan)
{
    if (norder < sizeof order - 3u) {
        order[norder++] = what;
        order[norder++] = (char)('0' + chan);
        order[norder] = 0;
    }
}
static int is(const char *want)                             /* the calls since the last question / 마지막 조회 이후 호출 내역 */
{
    int r = strcmp(order, want) == 0;

    if (!r)
        printf("calls: %s, expected: %s\n", order, want);
    norder = 0;
    order[0] = 0;
    return r;
}

static int fake_request(const struct kw_device *dev, uint32_t chan, uint32_t req, void (*done)(void *, int), void *arg)
{
    CHECK(dev == &kw_dev_dma0 && chan < NCHAN && done != NULL);
    did('q', chan);
    if (ch[chan].request == KW_OK && ch[chan].done != NULL)
        return KW_EBUSY;
    if (ch[chan].request == KW_OK) {
        ch[chan].done = done;
        ch[chan].arg = arg;
        ch[chan].req = req;
    }
    return ch[chan].request;
}
static int fake_release(const struct kw_device *dev, uint32_t chan)
{
    CHECK(dev == &kw_dev_dma0 && ch[chan].done != NULL);
    did('l', chan);
    ch[chan].done = NULL;
    return KW_OK;
}
static uint32_t fake_burst(const struct kw_device *dev, uint32_t width, uint32_t want)
{
    CHECK(dev == &kw_dev_dma0 && width == 1u);
    return want < burst_max ? want : burst_max;
}
static int fake_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    CHECK(dev == &kw_dev_dma0 && ch[chan].done != NULL);
    did('s', chan);
    ch[chan].x = *x;
    if (wild != NULL)
        wild->n = wild_n;
    wild = NULL;
    return ch[chan].start;
}
static int fake_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    CHECK(dev == &kw_dev_dma0);
    did('p', chan);
    if (ch[chan].stop == KW_OK)
        *left = ch[chan].left;                              /* with another result the class does not write it
                                                             * 다른 결과이면 클래스에서 이 값을 쓰지 않는다. */
    return ch[chan].stop;
}

#define kw_dma_request fake_request
#define kw_dma_release fake_release
#define kw_dma_burst   fake_burst
#define kw_dma_start   fake_start
#define kw_dma_stop    fake_stop
#include "../../../drivers/spi/spi_dma.c"

/* ---- the world -----------------------------------------------------------------------------------------
 * 테스트 환경 */
#define RX 2u
#define TX 3u
#define BOTH (KW_SPI_DMA_RX | KW_SPI_DMA_TX)
/* What DMA moves of n bytes, with bursts of 8.
 * 버스트 크기가 8일 때 n바이트 중 DMA가 옮기는 양 */
#define STEP     (KW_DMA_ALIGN > 8u ? KW_DMA_ALIGN : 8u)
#define PIECE(n) ((n) / STEP * STEP)
static struct kw_spi_dma s;
static uint8_t a[6000] __attribute__((aligned(32))), b[6000] __attribute__((aligned(32)));

static void world(uint32_t burst)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    kw_stub_start();
    memset(ch, 0, sizeof ch);
    memset(&s, 0, sizeof s);
    norder = 0;
    burst_max = burst;
    CHECK(kw_spi_dma_init(&s, &kw_dev_dma0, RX | 4u << 8, TX | 5u << 8, 16u, 128u) == KW_OK && is("q2q3"));
    CHECK(ch[RX].req == 4u && ch[TX].req == 5u && s.burst == (burst < 8u ? burst : 8u) && s.dma == &kw_dev_dma0);
}
static struct kw_spi_dma_job job(const uint8_t *tx, uint8_t *rx, uint32_t len, uint32_t sides)
{
    return (struct kw_spi_dma_job){ .tx = tx, .rx = rx, .len = len, .reg = 0x1008u, .sides = sides };
}
#define CLEAN(live) CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == (live))

/* ---- tests -----------------------------------------------------------------------------------------------
 * 테스트 */
static void test_init(void)
{
    struct kw_spi_dma_job j = job(a, b, 4096u, BOTH);

    world(8u);
    kw_spi_dma_exit(&s);
    CHECK(is("l2l3") && kw_spi_dma_begin(&s, &j) == 0u && is(""));
    kw_spi_dma_exit(&s);                                    /* twice: nothing to give back / 두 번 호출해도 반납할 것이 없다. */
    CHECK(is(""));

    CHECK(kw_spi_dma_init(&s, NULL, 255u, 255u, 16u, 128u) == KW_OK && s.dma == NULL && is(""));        /* no dmas in the node
         * 노드에 dmas가 없다. */
    CHECK(kw_spi_dma_begin(&s, &j) == 0u && is(""));
    kw_spi_dma_exit(&s);

    ch[RX].done = spi_dma_done;                             /* the first channel belongs to another node; the second
                                                             * 첫 번째 채널이 다른 노드 소유인 경우와 두 번째가 그런 경우 */
    CHECK(kw_spi_dma_init(&s, &kw_dev_dma0, RX, TX, 16u, 128u) == KW_EBUSY && is("q2") && s.dma == NULL && ch[RX].done != NULL);
    ch[RX].done = NULL;
    ch[TX].done = spi_dma_done;
    CHECK(kw_spi_dma_init(&s, &kw_dev_dma0, RX, TX, 16u, 128u) == KW_EBUSY && is("q2q3l2") && s.dma == NULL && ch[TX].done != NULL);
    CHECK(ch[RX].done == NULL && kw_spi_dma_begin(&s, &j) == 0u);
    ch[TX].done = NULL;
    CHECK(kw_spi_dma_init(&s, &kw_dev_dma0, RX | 9u << 8, RX | 9u << 8, 16u, 128u) == KW_OK && is("q2") && ch[RX].req == 9u);
    kw_spi_dma_exit(&s);                                    /* one channel for both directions / 한 채널로 양방향 처리 */
    CHECK(is("l2"));
}

/* Which phases use DMA, and how long the first piece is.
 * DMA를 쓰는 단계와 첫 조각의 길이를 확인한다. */
static void test_choice(void)
{
    static const uint32_t bursts[4] = { 1u, 2u, 4u, 8u };
    uint32_t i, len, want, step, key;
    struct kw_spi_dma_job j;

    for (i = 0; i < 4u; i++) {
        world(bursts[i]);
        step = bursts[i] > KW_DMA_ALIGN ? bursts[i] : KW_DMA_ALIGN;
        for (len = 1u; len < 5000u; len += len < 300u || (len > 4080u && len < 4110u) ? 1u : 97u) {
            j = job(NULL, b, len, BOTH);
            want = len < 128u ? 0u : (len < 4095u ? len : 4095u) / step * step;
            CHECK(kw_spi_dma_begin(&s, &j) == want);
            if (want != 0u) {
                CHECK(j.n == want && is("s2s3") && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && is("p3p2"));
                CHECK(j.len == len - want && j.rx == b + want && j.tx == NULL);
            }
            CHECK(is(""));
        }
    }
    /* The least kw,dma-min is below a cache line of 32 bytes: a piece that holds no whole line goes by the loop, on every
     * side, and DMA stays in use.
     * 최소 kw,dma-min 값은 32바이트 캐시 라인보다 작다. 어느 쪽이든 캐시 라인 하나를 다 담지 못하는 조각은 루프로 처리하고
     * DMA는 계속 사용 상태로 둔다. */
    world(8u);
    s.min = 16u;
    step = 8u > KW_DMA_ALIGN ? 8u : KW_DMA_ALIGN;
    for (len = 1u; len < 100u; len++) {
        for (i = 0; i < 4u; i++) {
            j = i == 0u ? job(NULL, NULL, len, KW_SPI_DMA_TX) : i == 1u ? job(a, NULL, len, BOTH) : i == 2u ? job(NULL, b, len, BOTH) : job(NULL, b, len, KW_SPI_DMA_RX);
            want = len < 16u ? 0u : len / step * step;
            CHECK(kw_spi_dma_begin(&s, &j) == want && s.min == 16u);
            CHECK(want != 0u ? kw_spi_dma_end(&s, &j, KW_OK) == KW_OK : is("") && j.len == len);
            norder = 0;
        }
    }
    CLEAN(0u);
    world(8u);
    for (i = 1u; i < KW_DMA_ALIGN; i++) {                   /* one end off the grid / 한쪽 끝이 정렬되지 않았다. */
        j = job(a, b + i, 1024u, BOTH);
        CHECK(kw_spi_dma_begin(&s, &j) == 0u);
        j = job(a + i, b, 1024u, BOTH);
        CHECK(kw_spi_dma_begin(&s, &j) == 0u);
    }
    j = job(b, b, 1024u, BOTH);                             /* in place: transmit could overtake receive
                                                             * 제자리 전송에서는 송신이 수신을 앞지를 수 있다. */
    CHECK(kw_spi_dma_begin(&s, &j) == 0u);
    j = job(NULL, NULL, 1024u, BOTH);
    CHECK(kw_spi_dma_begin(&s, &j) == 0u);
    j = job(a, b, 1024u, BOTH);
    key = kw_irq_lock();
    CHECK(kw_spi_dma_begin(&s, &j) == 0u);
    kw_irq_unlock(key);
    CHECK(s.min == 128u && is("") && kw_spi_dma_begin(&s, &j) == 1024u && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK);
    CLEAN(0u);
    kw_stub_reset();                                        /* before the scheduler / 스케줄러 시작 전 */
    j = job(a, b, 1024u, BOTH);
    CHECK(kw_spi_dma_begin(&s, &j) == 0u);
}

/* What the controller is told, for every combination of sides and buffers.
 * 방향과 버퍼의 모든 조합에서 컨트롤러에 전달되는 내용을 확인한다. */
static void test_transfer(void)
{
    struct kw_spi_dma_job j;
    const struct kw_dma_xfer *r = &ch[RX].x, *t = &ch[TX].x;

    world(8u);
    j = job(a, b, 256u, BOTH);
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && s.pending == 2u && kw_sim_dma_live() == 2u && is("s2s3"));
    CHECK(r->src == 0x1008u && r->dst == j.bus[0] && r->len == 256u && r->dir == KW_DMA_DEV_TO_MEM && r->width == 1u && r->burst == 8u && r->flags == 0u);
    CHECK(t->src == j.bus[1] && t->dst == 0x1008u && t->len == 256u && t->dir == KW_DMA_MEM_TO_DEV && t->width == 1u && t->burst == 8u && t->flags == 0u);
    ch[TX].done(ch[TX].arg, KW_OK);
    CHECK(!s.wait.done);                                    /* one of two / 둘 중 하나 */
    ch[RX].done(ch[RX].arg, KW_OK);
    CHECK(s.wait.done && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && j.tx == a + 256 && j.rx == b + 256 && j.len == 0u && is("p3p2"));
    CLEAN(0u);
    j = job(NULL, b, 256u, BOTH);
    s.scratch[0] = 0u;
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && t->flags == KW_DMA_F_SRC_FIXED && r->flags == 0u && s.scratch[0] == 0xFFu);
    CHECK(kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && j.tx == NULL);
    j = job(a, NULL, 256u, BOTH);
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && t->flags == 0u && r->flags == KW_DMA_F_DST_FIXED && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && j.rx == NULL);
    CHECK(is("s2s3p3p2s2s3p3p2"));
    j = job(a, NULL, 256u, KW_SPI_DMA_TX);
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && s.pending == 1u && is("s3"));
    ch[TX].done(ch[TX].arg, KW_OK);
    CHECK(s.wait.done && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && is("p3") && j.tx == a + 256);
    j = job(NULL, b, 256u, KW_SPI_DMA_RX);
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && s.pending == 1u && is("s2") && kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && is("p2"));
    j = job(a, b, 256u, BOTH);                              /* an error of either channel ends the wait at once
                                                             * 어느 채널에서든 오류가 나면 즉시 대기를 끝낸다. */
    CHECK(kw_spi_dma_begin(&s, &j) == 256u && !s.wait.done);
    ch[RX].done(ch[RX].arg, KW_EIO);
    CHECK(s.wait.done);
    ch[RX].stop = KW_EIO;
    ch[TX].left = 100u;
    CHECK(kw_spi_dma_end(&s, &j, KW_OK) == KW_EIO);
    CLEAN(0u);
}

/* Every pair of outcomes of the two channels, with the wait ended and timed out.
 * 대기가 정상 종료됐을 때와 타임아웃됐을 때 각각 두 채널의 모든 결과 조합을 검사한다. */
static void test_outcomes(void)
{
    static const struct { int stop; uint32_t left; } say[4] = { { KW_OK, 0u }, { KW_OK, 9u }, { KW_EIO, 0u }, { KW_ETIMEOUT, 0u } };
    struct kw_spi_dma_job j;
    uint32_t rx, tx, late, sides;
    char calls[16];
    int want, got;

    for (sides = 1u; sides <= 3u; sides++) {
        for (rx = 0; rx < 4u; rx++) {
            for (tx = 0; tx < 4u; tx++) {
                for (late = 0; late < 2u; late++) {
                    if ((sides == KW_SPI_DMA_RX && tx != 0u) || (sides == KW_SPI_DMA_TX && rx != 0u))
                        continue;
                    world(8u);
                    ch[RX].stop = say[rx].stop;
                    ch[RX].left = say[rx].left;
                    ch[TX].stop = say[tx].stop;
                    ch[TX].left = say[tx].left;
                    j = job(a, b, 300u, sides);
                    CHECK(kw_spi_dma_begin(&s, &j) == PIECE(300u));
                    norder = 0;
                    got = kw_spi_dma_end(&s, &j, late ? KW_ETIMEOUT : KW_OK);
                    want = rx >= 2u || tx >= 2u ? KW_EIO : rx + tx == 0u ? KW_OK : late ? KW_ETIMEOUT : KW_EIO;
                    /* any error gives the channels back, behind the last stop
                     * 어떤 오류든 마지막 정지 뒤에 채널을 반납한다. */
                    snprintf(calls, sizeof calls, "%s%s", sides == 3u ? "p3p2" : sides == KW_SPI_DMA_RX ? "p2" : "p3",
                             want == KW_OK ? "" : "l2l3");
                    CHECK(got == want && is(calls) && (s.dma == NULL) == (want != KW_OK));
                    CHECK(j.len == (want == KW_OK ? 300u - PIECE(300u) : 300u) && j.tx == (want == KW_OK ? a + PIECE(300u) : a) && j.rx == (want == KW_OK ? b + PIECE(300u) : b));
                    CLEAN(0u);                              /* also behind a stop that was not confirmed
                                                             * 정지를 확인받지 못했을 때도 마찬가지다. */
                    j = job(a, b, 300u, sides);             /* given up after any error / 어떤 오류가 나도 포기한다. */
                    CHECK((kw_spi_dma_begin(&s, &j) != 0u) == (want == KW_OK));
                    norder = 0;
                    order[0] = 0;
                    if (want != KW_OK) {
                        kw_spi_dma_exit(&s);                /* of the remove(): nothing is left to give back
                                                             * remove()에서 더 반납할 것이 없다. */
                        CHECK(is(""));
                    }
                }
            }
        }
    }
}

static void test_refused(void)
{
    struct kw_spi_dma_job j;
    uint32_t bus[16], i, stop;

    world(8u);
    ch[RX].start = KW_EINVAL;                               /* the first start / 첫 번째 시작 */
    j = job(a, b, 256u, BOTH);
    CHECK(kw_spi_dma_begin(&s, &j) == 0u && is("s2l2l3") && s.min == UINT32_MAX && s.dma == NULL && j.len == 256u);
    CLEAN(0u);
    for (stop = 0; stop < 2u; stop++) {                     /* the second one; the first channel stops, or it does not
                                                             * 두 번째 시작에서 첫 채널이 멈추거나 멈추지 않는 경우 */
        world(8u);
        ch[TX].start = KW_ETIMEOUT;
        ch[RX].left = 256u;
        ch[RX].stop = stop != 0u ? KW_ETIMEOUT : KW_OK;
        j = job(a, b, 256u, BOTH);
        CHECK(kw_spi_dma_begin(&s, &j) == 0u && is("s2s3p2l2l3") && s.min == UINT32_MAX && kw_spi_dma_begin(&s, &j) == 0u && is(""));
        CLEAN(0u);
    }
    /* A buffer that cannot be mapped, the first or the second: DMA stays in use.
     * 첫 번째나 두 번째 버퍼를 매핑할 수 없어도 DMA는 계속 사용 상태다. */
    for (i = 0; i < 2u; i++) {
        uint32_t n;

        world(8u);
        for (n = 0; n < 16u - i; n++)
            CHECK(kw_dma_map(a + 2048u + 32u * n, 32u, KW_DMA_TO_DEVICE, &bus[n]) == KW_OK);
        ch[RX].left = 256u;
        j = job(a, b, 256u, BOTH);
        CHECK(kw_spi_dma_begin(&s, &j) == 0u && is(i == 0u ? "" : "s2p2") && s.min == 128u && kw_sim_dma_live() == 16u - i);
        for (n = 0; n < 16u - i; n++)
            kw_dma_unmap(a + 2048u + 32u * n, 32u, KW_DMA_TO_DEVICE, bus[n]);
        CHECK(kw_spi_dma_begin(&s, &j) == 256u);
        ch[RX].left = 0u;
        CHECK(kw_spi_dma_end(&s, &j, KW_OK) == KW_OK && kw_sim_dma_live() == 0u);
    }
}

/* The end comes when the wait has just run out: what the stop finds counts.
 * 대기 시간이 막 만료됐을 때 전송이 끝난다. 정지할 때 확인한 결과를 따른다. */
static void test_late_end(void)
{
    struct kw_spi_dma_job j = job(a, b, 1000u, BOTH);
    uint32_t pieces = 0;

    world(8u);
    CHECK(kw_spi_dma_begin(&s, &j) == PIECE(1000u));
    CHECK(kw_drv_wait(&s.wait, s.dma, kw_dma_poll, 10u) == KW_ETIMEOUT);
    ch[TX].done(ch[TX].arg, KW_OK);
    ch[RX].done(ch[RX].arg, KW_OK);
    CHECK(kw_spi_dma_end(&s, &j, KW_ETIMEOUT) == KW_OK && s.min == 128u);
    j = job(a, b, 5992u, BOTH);                             /* that late wake-up does not end the wait of the next piece
                                                             * 늦게 온 깨우기 신호가 다음 조각의 대기를 끝내지 않는다. */
    CHECK(kw_spi_dma_begin(&s, &j) == PIECE(4095u) && !s.wait.done && s.pending == 2u);
    CHECK(kw_drv_wait(&s.wait, s.dma, kw_dma_poll, 10u) == KW_ETIMEOUT);
    CHECK(kw_spi_dma_end(&s, &j, KW_ETIMEOUT) == KW_OK && j.len == 5992u - PIECE(4095u));
    while (kw_spi_dma_begin(&s, &j) != 0u && pieces++ < 9u)
        CHECK(kw_spi_dma_end(&s, &j, KW_OK) == KW_OK);
    CHECK(pieces == 1u && j.len == 5992u % STEP);
    CLEAN(0u);
}

/* Something writes over the length of the job while its receive side runs already: the transmit side would be mapped with the new
 * length and run with the old one. Its last check refuses, and the receive side is taken back as it was mapped.
 * 수신이 이미 진행 중인데 누군가 작업 길이를 덮어쓴다. 이대로라면 송신 쪽은 새 길이로 매핑하고 이전 길이로 동작하게 된다. 최종
 * 검사에서 이를 거부하고 수신 쪽은 매핑한 그대로 회수한다. */
static void test_guard(void)
{
    struct kw_spi_dma_job j;
    struct kw_guard_trip t;
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        world(8u);
        wild = &j;
        wild_n = i == 0u ? 1024u : 64u;
        ch[RX].left = 256u;
        j = job(a, b, 256u, BOTH);
        CHECK(kw_spi_dma_begin(&s, &j) == 0u && strncmp(order, "s2p2", 4) == 0 && s.min == UINT32_MAX && j.len == 256u);
        kw_guard_get(&t);
        CHECK(kw_guard_seen[KW_GUARD_SPI_DMA_M3] == i + 1u && t.trips == i + 1u && t.site == KW_GUARD_SITE_DMA && t.count == 256u);
        CLEAN(0u);
    }
}

int main(void)
{
    test_init();
    test_choice();
    test_transfer();
    test_outcomes();
    test_refused();
    test_late_end();
    test_guard();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
