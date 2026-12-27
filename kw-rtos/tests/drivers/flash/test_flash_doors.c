/* Host test: two more ways to a flash on an SPI bus that only its driver may go (kw/drivers/dma.h, spi/spi_owner.h, dma/dma_owner.h).
 *
 * By DMA: the registers of a controller with a flash are closed to every transfer, and the one exception, the data register for the
 * channels of its node, is open for the thread that holds the bus. And by dev->drv: the driver of the flash starts and stops for
 * the driver core only. The world is that of tests/drivers/spi/test_spi_guard.c: flash chips and plain devices side by side on four
 * controllers. The judges are the models: a register that is written with the width of the DMA data, a chip that is reset while it
 * erases. On the kernel stand-in.
 * SPI 버스에서 플래시 드라이버만 허용되는 두 가지 추가 접근 경로를 호스트에서 테스트한다(kw/drivers/dma.h, spi/spi_owner.h,
 * dma/dma_owner.h). DMA에서는 플래시가 연결된 컨트롤러의 레지스터에 모든 전송을 차단한다. 예외는 해당 노드의 채널이 쓰는
 * 데이터 레지스터로 버스를 점유한 스레드에만 허용한다. dev->drv를 통한 플래시 드라이버의 시작과 정지는 드라이버 코어에만
 * 허용한다. tests/drivers/spi/test_spi_guard.c처럼 컨트롤러 네 개에 플래시 칩과 일반 장치를 나란히 연결한다. 모델이 DMA 데이터
 * 폭으로 레지스터에 쓰거나 지우는 중에 칩을 리셋했는지 판정한다. 커널 대역을 쓴다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>
#include <kw/guard.h>
#include "dma/dma_owner.h"
#include "flash/spi_nor.h"
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_chip_model.h"
#include "spi/spi_owner.h"
#include "spi/xqspi.h"
#include "spi/xspi.h"
#include "spi_plain_model.h"
#include "spi_world.h"

KW_SWEEP_MAIN
static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the world ----------------------------------------------------------------------------------------
 * 테스트 환경 */
static const struct kw_device *const bus_of[4] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi2, &kw_dev_spi3 };
static const struct { uint32_t bus, cs; const struct kw_device *dev; } fitted[] = {
    { 0, 0, &kw_dev_nor0 }, { 0, 2, &kw_dev_nor1 }, { 2, 0, &kw_dev_nor2 }, { 3, 0, &kw_dev_nor3 },
};
#define CHIPS (sizeof fitted / sizeof fitted[0])

static uint8_t array[CHIPS][4u << 20];
static struct nor_chip chip[CHIPS];
static struct spi_plain plain;                  /* on spi1, whose flash nobody drives
                                                 * 플래시 담당 드라이버가 없는 spi1에서 검사한다. */
static const uint8_t answer[8] = { 0x81, 0x42, 0x24, 0x18, 0xC3, 0x5A, 0x7E, 0x99 };

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void after_reset(void)
{
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}
static int clean(void)                          /* what got through is counted for the controls, and the test goes on
                                                 * 대조군을 위해 통과한 건수를 세고 테스트를 계속한다. */
{
    const int ok = kw_sim_violations == 0u;

    if (!ok) {
        if (kw_sweep_harm++ < 5u)
            printf("  got through: %s\n", kw_sim_last_violation());
        kw_sim_violations = 0u;
    }
    return ok;
}
static uint32_t resets(uint32_t i) { return chip[i].count[0x66] + chip[i].count[0x99]; }

static void world(void)
{
    static const struct kw_device nobody;
    uint32_t i;

    kw_spi_test_flash.owner = &nobody;                      /* the row for devices of a test: not used here
                                                             * 테스트 장치용 행은 여기서 쓰지 않는다. */
    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    for (i = 0; i < CHIPS; i++) {
        const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find("W25Q32JV") }, .link = { array[i] } };

        nor_chip_init(&chip[i], &kw_sim_host_env, &cfg);
        spi_world_attach(fitted[i].bus, fitted[i].cs, &chip[i].pins);
    }
    spi_plain_init(&plain, answer);
    spi_world_attach(1, 0, &plain.pins);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
#if KW_DT_CLASS_DMA > 0
    spi_world_unclaim();
#endif
    kw_guard_all_open = 1;
    after_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
    for (i = 0; i < CHIPS; i++)
        CHECK(kw_dev_is_ready(fitted[i].dev));
    CHECK(clean() && trip().trips == 0u);
}

#if KW_DT_DMA_GRANTS > 0
/* ---- the data of a flash still go by DMA ------------------------------------------------------------------
 * 플래시 데이터는 여전히 DMA로 전송 */
#define DMA (&kw_dev_dma0)
#define CTLR ((struct kw_dma_ctlr *)DMA->data)
static uint8_t out[1024] __attribute__((aligned(64))), in[1024] __attribute__((aligned(64)));

static uint32_t refusals(void)
{
    return kw_guard_seen[KW_GUARD_DMA_ENTRY] + kw_guard_seen[KW_GUARD_DMA_OWNER] + kw_guard_seen[KW_GUARD_DMA_PASS] +
           kw_guard_seen[KW_GUARD_DMA_ISSUE] + kw_guard_seen[KW_GUARD_DMA_LIFE] + kw_guard_seen[KW_GUARD_SPI_LIFE];
}
static void test_data_by_dma(void)
{
    const struct kw_spi_config cfg = { 25000000u, KW_SPI_MODE_0, 8u, 0u, 0u };
    uint32_t i, n;

    world();
    for (n = 0; n < sizeof out; n++)
        out[n] = (uint8_t)(n * 13u + (n >> 8));
    for (i = 0; i < CHIPS; i++) {
        const uint32_t before = spi_world_starts;

        memset(array[i] + 0x10000u, 0xFF, 0x1000u);
        memset(in, 0, sizeof in);
        CHECK(kw_flash_write(fitted[i].dev, 0x10000u, out, sizeof out) == KW_OK && kw_flash_read(fitted[i].dev, 0x10000u, in, sizeof in) == KW_OK);
        CHECK(memcmp(in, out, sizeof in) == 0 && memcmp(array[i] + 0x10000u, out, sizeof out) == 0);
        if (fitted[i].bus == 2u)                            /* no channels / 채널 없음 */
            CHECK(spi_world_starts == before);
        else
            CHECK(spi_world_starts >= before + 5u && spi_world_dma(fitted[i].bus)->dma == DMA);     /* four pages, and the read
                 * 네 페이지와 그 읽기 */
    }
    if (!SPI_WORLD_IS_Q(1)) {                               /* a device beside a flash that has no driver
                                                             * 드라이버가 없는 플래시 옆의 장치 */
        const struct kw_spi_buf buf = { out, in, 512u };
        const uint32_t before = spi_world_starts;

        CHECK(kw_spi_transfer(&kw_dev_spi1, &cfg, &buf, 1u) == KW_OK && memcmp(in, answer, sizeof answer) == 0);
        CHECK(spi_world_starts > before && plain.bytes == 512u);
    }
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_flash_read(&kw_dev_nor0, 0x10000u, in, 256u) == KW_OK);
    CHECK(clean() && trip().trips == 0u && refusals() == 0u);
}

/* ---- the door -------------------------------------------------------------------------------------------
 * 접근 경로 */
#define CTRL    0x00u                                   /* of both controllers: the word with the chip select and the enable
                                                         * 두 컨트롤러 모두에서 칩 선택과 활성화 비트가 들어 있는 워드 */
static uint32_t base_of(uint32_t bus) { return ((const struct xspi_cfg *)bus_of[bus]->cfg)->res.base; }
static uint32_t data_of(uint32_t bus) { return base_of(bus) + (SPI_WORLD_IS_Q(bus) ? XQSPI_DATA : XSPI_DATA); }
static uint32_t out_bus, in_bus;

static struct kw_dma_xfer phase(uint32_t reg, uint32_t tx)
{
    return (struct kw_dma_xfer){ .src = tx ? out_bus : reg, .dst = tx ? reg : in_bus, .len = 64u, .width = 1u, .burst = 1u,
                                 .dir = tx ? KW_DMA_MEM_TO_DEV : KW_DMA_DEV_TO_MEM };
}
/* The request line of the controller goes up, as in the data phase of a driver, so that a transfer that has started moves.
 * 드라이버의 데이터 단계처럼 컨트롤러 요청 라인이 올라가서 시작된 전송이 데이터를 옮긴다. */
static void ask_for_data(uint32_t bus)
{
    if (SPI_WORLD_IS_Q(bus))
        return;                                             /* only while a command runs / 명령 실행 중에만 가능하다. */
    kw_reg_write32(base_of(bus) + XSPI_FIFOCFG, KW_FIELD_PREP(XSPI_FIFOCFG_TXTHR, 1u) | XSPI_FIFOCFG_TXDMAEN);
}
static void quiet(uint32_t bus)
{
    if (!SPI_WORLD_IS_Q(bus))
        kw_reg_write32(base_of(bus) + XSPI_FIFOCFG, 0u);
}
static int idle(uint32_t chan) { return CTLR->ch[chan].state == KW_DMA_CH_IDLE && CTLR->pass == 0u; }
/* A call that has to be refused; if it was not, the hardware gets the time to do what it was told.
 * 반드시 거부해야 하는 호출이다. 거부되지 않으면 하드웨어가 요청받은 동작을 수행할 시간을 준다. */
static void refuse(uint32_t line, uint32_t bus, int r, uint32_t chan, uint32_t site, uint32_t start, uint32_t count)
{
    const struct kw_guard_trip t = trip();

    checks++;
    if (r != KW_EGUARD || t.trips != 1u || t.site != site || t.start != start || t.count != count) {
        failures++;
        printf("FAIL %s:%u: %d, %u trips, site %u, %08x, %u\n", __FILE__, line, r, t.trips, t.site, t.start, t.count);
    }
    if (r == KW_OK) {
        ask_for_data(bus);
        kw_sim_time_advance(50u);
        quiet(bus);
        (void)kw_dma_stop(DMA, chan, NULL);
        (void)KW_API(DMA, struct kw_dma_ops)->stop(DMA, chan, &(uint32_t){ 0u });
        (void)clean();
        world();
    }
    after_reset();
    CHECK(idle(chan) && clean());
}
#define REFUSED(bus, call, chan, site, start, count) refuse(__LINE__, bus, call, chan, site, start, count)

static void test_door(void)
{
    uint32_t bus, tx;

    world();
    CHECK(kw_dma_map(out, sizeof out, KW_DMA_TO_DEVICE, &out_bus) == KW_OK && kw_dma_map(in, sizeof in, KW_DMA_FROM_DEVICE, &in_bus) == KW_OK);
    for (bus = 0; bus < 4u; bus++) {
        const uint32_t other = spi_world_dma(bus ^ 1u) != NULL && spi_world_dma(bus ^ 1u)->dma != NULL ? spi_world_dma(bus ^ 1u)->chan[0] : ~0u;

        if (spi_world_dma(bus) == NULL || spi_world_dma(bus)->dma == NULL)
            continue;                                       /* spi2 has no channels / spi2에는 채널이 없다. */
        for (tx = 0; tx < 2u; tx++) {
            const uint32_t chan = spi_world_dma(bus)->chan[tx], one = spi_world_dma(bus)->chan[0] == spi_world_dma(bus)->chan[1];
            struct kw_dma_xfer x = phase(data_of(bus), tx), bad;
            struct kw_device twin = *DMA;
            uint64_t accesses;
            uint32_t k;

            after_reset();
            accesses = kw_sim_access_count();
            CHECK(kw_dma_start_owner(DMA, chan, &x) == KW_EPERM);                               /* nobody holds the bus,
                 * 아무도 버스를 점유하지 않는다. */
            CHECK(kw_spi_lock(bus_of[bus ^ 1u]) == KW_OK && kw_dma_start_owner(DMA, chan, &x) == KW_EPERM);        /* another one is held,
                 * 다른 버스를 점유하고 있다. */
            kw_spi_unlock(bus_of[bus ^ 1u]);
            CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
            kw_stub_pretend(NULL, 1u);
            CHECK(kw_dma_start_owner(DMA, chan, &x) == KW_EPERM);                               /* a handler interrupts the holder
                 * 핸들러가 버스 점유자를 선점한다. */
            kw_stub_pretend(NULL, 0u);
            CHECK(trip().trips == 0u && idle(chan) && kw_sim_access_count() == accesses);
            /* The holder of the bus: exactly the row.
             * 버스 점유자가 해당 행과 정확히 일치하는 요청을 보낸다. */
            CHECK(kw_dma_start_owner(DMA, chan, &x) == KW_OK && trip().trips == 0u && CTLR->pass == 0u);
            CHECK((CTLR->ch[chan].flags & KW_DMA_F_OWNER) != 0u);
            CHECK(kw_dma_issue_cold(DMA, chan, &x, KW_DMA_AGAIN) == KW_OK && trip().trips == 0u);              /* a next piece of it
                 * 같은 전송의 다음 조각 */
            bad = phase(base_of(bus) + CTRL, tx);
            CHECK(kw_dma_issue_cold(DMA, chan, &bad, KW_DMA_AGAIN) == KW_EGUARD && trip().start == base_of(bus) + CTRL);
            CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
            after_reset();
            for (k = 0; k < 6u; k++) {
                const uint32_t reg = base_of(bus) + 4u * k;                                     /* every other register
                     * 그 외의 모든 레지스터 */

                if (reg == data_of(bus))
                    continue;
                bad = phase(reg, tx);
                REFUSED(bus, kw_dma_start_owner(DMA, chan, &bad), chan, KW_GUARD_SITE_DMA, reg, 64u);
            }
            bad = phase(data_of(bus) + 1u, tx);
            REFUSED(bus, kw_dma_start_owner(DMA, chan, &bad), chan, KW_GUARD_SITE_DMA, data_of(bus) + 1u, 64u);
            bad = phase(data_of(bus ^ 1u), tx);                                                 /* the data of another controller
                 * 다른 컨트롤러의 데이터 */
            REFUSED(bus, kw_dma_start_owner(DMA, chan, &bad), chan, KW_GUARD_SITE_DMA, data_of(bus ^ 1u), 64u);
            if (other != ~0u)                                                                   /* by the channel of another one
                 * 다른 컨트롤러의 채널을 사용한다. */
                REFUSED(bus, kw_dma_start_owner(DMA, other, &x), other, KW_GUARD_SITE_DMA, data_of(bus), 64u);
            if (!one) {
                bad = phase(data_of(bus), tx ^ 1u);                                             /* the wrong way round
                     * 반대 방향 */
                REFUSED(bus, kw_dma_start_owner(DMA, chan, &bad), chan, KW_GUARD_SITE_DMA, data_of(bus), 64u);
            }
            if (data_of(bus) % 8u == 0u) {                                                      /* and the register behind it, too
                 * 바로 뒤 레지스터도 포함한다. */
                bad = x;
                bad.width = 8u;
                REFUSED(bus, kw_dma_start_owner(DMA, chan, &bad), chan, KW_GUARD_SITE_DMA, data_of(bus), 64u);
            }
            REFUSED(bus, kw_dma_start_owner(&twin, chan, &x), chan, KW_GUARD_SITE_DMA, data_of(bus), 64u);     /* a copy of the device
                 * 장치 복사본 */
            /* The holder of the bus without the door.
             * 버스 점유자가 전용 접근 경로를 거치지 않는 경우 */
            REFUSED(bus, kw_dma_start(DMA, chan, &x), chan, KW_GUARD_SITE_DMA, data_of(bus), 64u);
            REFUSED(bus, KW_API(DMA, struct kw_dma_ops)->start(DMA, chan, &x, 0u), chan, KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, chan);
            CTLR->pass = (uint16_t)kw_dma_pass_open(&x, chan);                                  /* a plain pass opens no data register,
                 * 일반 허가로는 어떤 데이터 레지스터도 열리지 않는다. */
            CHECK(kw_dma_issue_cold(DMA, chan, &x, 0u) == KW_EGUARD && trip().site == KW_GUARD_SITE_DMA);
            after_reset();
            bad = phase(base_of(bus) + CTRL, tx);                                               /* and that of the door no other one
                 * 전용 경로의 허가로도 다른 레지스터는 열리지 않는다. */
            CTLR->pass = (uint16_t)(kw_dma_pass_open(&bad, chan) | KW_DMA_PASS_OWNER);
            CHECK(kw_dma_issue_cold(DMA, chan, &bad, 0u) == KW_EGUARD && trip().site == KW_GUARD_SITE_DMA && trip().count == 1u);
            CTLR->pass = 0u;
            after_reset();
            kw_spi_unlock(bus_of[bus]);                                                         /* the pass of the door, forged, without the bus,
                 * 버스를 점유하지 않고 전용 경로의 허가를 위조한 경우 */
            CTLR->pass = (uint16_t)(kw_dma_pass_open(&x, chan) | KW_DMA_PASS_OWNER);
            CHECK(kw_dma_issue_cold(DMA, chan, &x, 0u) == KW_EGUARD && trip().site == KW_GUARD_SITE_DMA && trip().start == data_of(bus));
            CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
            kw_stub_pretend(NULL, 1u);                                                          /* or in a handler above its holder
                 * 또는 버스 점유자를 선점한 핸들러에서 위조한 경우 */
            CHECK(kw_dma_issue_cold(DMA, chan, &x, 0u) == KW_EGUARD);
            kw_stub_pretend(NULL, 0u);
            CTLR->pass = 0u;
            after_reset();
            /* What is not closed goes through as with kw_dma_start(), and no mark stays.
             * 차단되지 않은 요청은 kw_dma_start()와 똑같이 통과하고 표시는 남지 않는다. */
            bad = phase(0x9000u, tx);
            CHECK(kw_dma_start_owner(DMA, chan, &bad) == KW_OK && (CTLR->ch[chan].flags & KW_DMA_F_OWNER) == 0u);
            CHECK(kw_dma_issue_cold(DMA, chan, &x, KW_DMA_AGAIN) == KW_EGUARD);
            CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
            after_reset();
            kw_spi_unlock(bus_of[bus]);
        }
    }
    kw_dma_unmap(out, sizeof out, KW_DMA_TO_DEVICE, out_bus);
    kw_dma_unmap(in, sizeof in, KW_DMA_FROM_DEVICE, in_bus);
    CHECK(clean());
}

/* A stranger ends the transfer of a flash. He interrupts the driver behind each of its register accesses in turn, and the answer of
 * the driver has to be true: the data are good, or there is an error.
 * 다른 호출자가 플래시 전송을 끝낸다. 드라이버의 각 레지스터 접근 직후에 차례로 끼어든다. 드라이버는 실제 결과에 맞게 응답해야
 * 한다. 데이터가 올바르거나 오류를 알려야 한다. */
static struct { uint32_t how, side, busy; int r; } stranger;
static void cut(void *arg)
{
    const uint32_t chan = spi_world_dma(0)->chan[stranger.side];

    (void)arg;
    stranger.busy = CTLR->ch[chan].state == KW_DMA_CH_BUSY && CTLR->lock.locked == 0u;     /* else he would have to wait
         * 그렇지 않으면 기다려야 한다. */
    if (!stranger.busy)
        return;
    kw_stub_pretend(NULL, 1u);                              /* he does not hold the bus / 버스를 점유하고 있지 않다. */
    stranger.r = stranger.how == 0u ? kw_dma_stop(DMA, chan, NULL) : stranger.how == 1u ? kw_dma_release(DMA, chan) : kw_dma_wait(DMA, chan, 0u);
    kw_stub_pretend(NULL, 0u);
}
static void nothing(void *arg) { (void)arg; }
static void test_stranger(void)
{
    uint32_t n, k, tries = 0u;

    for (k = 0; k < sizeof out; k++)
        out[k] = (uint8_t)(k * 13u + (k >> 8));
    for (k = 0; k < 12u; k++) {                             /* write or read, one of the two channels, one of three calls
                                                             * 쓰기 또는 읽기에서 두 채널 중 하나와 세 호출 중 하나를 선택한다. */
        const uint32_t write = k & 1u;

        stranger.side = k >> 1 & 1u;
        stranger.how = k >> 2;
        world();
        for (n = 1u; n < 180u; n++) {
            int r;

            memset(array[0] + 0x10000u, 0xFF, 0x1000u);
            if (!write)
                memcpy(array[0] + 0x10000u, out, 256u);
            memset(in, 0, sizeof in);
            stranger.busy = 0u;
            kw_sim_at_access(n, cut, NULL);
            r = write ? kw_flash_write(&kw_dev_nor0, 0x10000u, out, 256u) : kw_flash_read(&kw_dev_nor0, 0x10000u, in, 256u);
            kw_sim_at_access(1u << 30, nothing, NULL);
            CHECK(r == KW_OK && memcmp(write ? array[0] + 0x10000u : in, out, 256u) == 0);
            if (stranger.busy) {
                /* kw_dma_wait() does the work of the handler first, and the transfer may end by that
                 * kw_dma_wait()가 먼저 핸들러의 일을 처리하며 그 과정에서 전송이 끝날 수도 있다. */
                CHECK(stranger.r == KW_EPERM || (stranger.how == 2u && stranger.r == KW_OK));
                tries += stranger.r == KW_EPERM;
            }
            CHECK(clean() && trip().trips == 0u && spi_world_dma(0)->dma == DMA);
        }
    }
    CHECK(tries >= 6u);                                     /* stop and release, for the channels of a read and of a write
                                                             * 읽기와 쓰기의 채널을 정지하고 반납한다. */
}

/* The helper of the controller drivers: a stranger costs the bus nothing, a wrong register costs it its DMA.
 * 컨트롤러 드라이버의 도우미를 검사한다. 다른 호출자가 끼어들어도 버스에는 영향이 없다. 잘못된 레지스터를 쓰면 버스에서 DMA를
 * 쓸 수 없게 된다. */
static void test_helper(void)
{
    struct kw_spi_dma *s;
    struct kw_spi_dma_job j = { .tx = out, .len = 256u, .sides = KW_SPI_DMA_TX };

    world();
    s = spi_world_dma(0);
    j.reg = data_of(0);
    CHECK(kw_spi_dma_begin(s, &j) == 0u && s->dma == DMA && s->min != UINT32_MAX && trip().trips == 0u);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, in, sizeof in) == KW_OK && trip().trips == 0u);
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);
    j.reg = base_of(0) + CTRL;
    if (KW_SWEEP_MUTANT == 0)
        CHECK(kw_spi_dma_begin(s, &j) == 0u && s->dma == NULL && trip().trips == 1u && trip().start == base_of(0) + CTRL);
    kw_spi_unlock(&kw_dev_spi0);
    after_reset();
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, in, sizeof in) == KW_OK && memcmp(in, array[0], sizeof in) == 0 && clean());     /* the CPU does it
         * CPU가 처리한다. */
}
#endif

/* ---- the life cycle of the driver -------------------------------------------------------------------------
 * 드라이버 수명 주기 */
enum { PROBE, RESUME, SUSPEND, REMOVE, CALLS };
static int live(const struct kw_device *dev, uint32_t what)
{
    switch (what) {
    case PROBE:   return dev->drv->probe(dev);
    case RESUME:  return dev->drv->resume(dev);
    case SUSPEND: return dev->drv->suspend(dev);
    default:      dev->drv->remove(dev); return KW_EGUARD;  /* it has no result: the trip says it
                                                             * 반환값이 없으므로 보호 위반 기록으로 확인한다. */
    }
}
static int life_tripped(const struct kw_device *dev, uint32_t what)
{
    const struct kw_guard_trip t = trip();

    return t.trips == 1u && t.site == KW_GUARD_SITE_SPI_CS && t.start == (uint32_t)(uintptr_t)dev &&
           t.count == (what >= SUSPEND ? KW_SPI_LIFE_STOP : KW_SPI_LIFE_START);
}
static void test_life(void)
{
    static const uint8_t states[] = { KW_DEV_READY, KW_DEV_SUSPENDED, KW_DEV_FAILED, KW_DEV_STOPPING, KW_DEV_STARTING };
    uint32_t i, what, s, copied;

    world();
    for (i = 0; i < CHIPS; i++)
        for (what = 0; what < CALLS; what++)
            for (copied = 0; copied < 2u; copied++)
                for (s = 0; s < sizeof states; s++) {
                    struct kw_devstate own = *fitted[i].dev->state;
                    struct kw_device twin = *fitted[i].dev;
                    const struct kw_device *dev = copied ? &twin : fitted[i].dev;
                    struct spi_nor_data *d = fitted[i].dev->data;
                    const struct spi_nor_data was = *d;
                    uint64_t accesses;
                    uint32_t before;
                    int r;

                    if (!copied && (states[s] == KW_DEV_STARTING || (what >= SUSPEND && states[s] == KW_DEV_STOPPING)))
                        continue;                           /* that is the driver core itself / 드라이버 코어 자체다. */
                    twin.state = &own;
                    dev->state->state = states[s];
                    after_reset();
                    before = resets(i);
                    accesses = kw_sim_access_count();
                    r = live(dev, what);
                    kw_sweep_harm += resets(i) != before;
                    fitted[i].dev->state->state = KW_DEV_READY;
                    CHECK(r == KW_EGUARD && life_tripped(dev, what) && kw_sim_access_count() == accesses && resets(i) == before);
                    CHECK(memcmp(&was, d, sizeof was) == 0 && ((struct kw_spi_bus *)bus_of[fitted[i].bus]->data)->lock.nest == 0u);
                }
    after_reset();                                          /* the driver core does all four
                                                             * 네 가지 모두 드라이버 코어에서 처리한다. */
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && trip().trips == 0u && clean());
}

/* In the middle of a command, or while the chip erases: a thread comes in, reads dev->drv and calls.
 * 명령을 실행하거나 칩이 지우는 도중에 다른 스레드가 끼어들어 dev->drv를 읽고 호출한다. */
static struct { uint32_t i, what, calls; int result; } guest;
static kw_thread_t other;
static void life_comes(void *arg)
{
    (void)arg;
    guest.calls++;
    kw_stub_pretend(&other, 0u);
    guest.result = live(fitted[guest.i].dev, guest.what);
    kw_stub_pretend(NULL, 0u);
}
static void test_life_in_a_command(void)
{
    static uint8_t data[300], back[300];
    uint32_t i, what, n, erase, came = 0;

    for (n = 0; n < sizeof data; n++)
        data[n] = (uint8_t)(n * 3u + 1u);
    for (i = 0; i < CHIPS; i++)
        for (what = 0; what < CALLS; what++)
            for (erase = 0; erase < 2u; erase++)
                for (n = 1u; n < 200u; n += 23u) {
                    uint32_t before;
                    int r;

                    world();
                    chip[i].t_4k = 400u;
                    memset(array[i] + 0x3000u, erase ? 0x00 : 0xFF, 0x1000u);
                    before = resets(i);
                    memset(&guest, 0, sizeof guest);
                    guest.i = i;
                    guest.what = what;
                    kw_sim_at_access(n, life_comes, NULL);
                    r = erase ? kw_flash_erase(fitted[i].dev, 0x3000u, 0x1000u) : kw_flash_write(fitted[i].dev, 0x3000u, data, sizeof data);
                    kw_sim_at_access(1000000u, life_comes, NULL);
                    kw_sweep_harm += resets(i) != before;
                    CHECK(resets(i) == before && (guest.calls == 0u || (guest.result == KW_EGUARD && life_tripped(fitted[i].dev, what))));
                    CHECK(clean() && (r == KW_OK || (r == KW_EGUARD && guest.calls != 0u)));       /* the latch refuses what follows
                         * 래치가 이후 요청을 거부한다. */
                    if (r == KW_OK) {
                        CHECK(kw_flash_read(fitted[i].dev, 0x3000u, back, sizeof back) == KW_OK);
                        CHECK(erase ? back[0] == 0xFFu && back[299] == 0xFFu : memcmp(back, data, sizeof back) == 0);
                    }
                    came += guest.calls;
                    if (KW_SWEEP_MUTANT == 2 && kw_sweep_harm != 0u)
                        return;
                }
    CHECK(came > 100u);
}

int main(void)
{
#if KW_DT_DMA_GRANTS > 0
    test_data_by_dma();
    test_door();
    test_helper();
    if (KW_SWEEP_MUTANT == 0)
        test_stranger();
#endif
    if (KW_SWEEP_MUTANT == 0 || (KW_GUARD_MUT & KW_GUARD_BIT(SPI_LIFE)) != 0u) {
        test_life();
        test_life_in_a_command();
    }
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
