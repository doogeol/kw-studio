/* Driver dwcmshc from probe to remove, with its interrupt line on. The subsystem is replaced by the few commands of
 * sdhci_fixture.c, kw_emmc_attach() and kw_emmc_detach() below, so what is tested is the driver alone: who switches what on and
 * off, the handler against a waiting thread, and the DMA. On the stand-in of the kernel, deterministic.
 * 인터럽트 선을 켜고 probe부터 remove까지 dwcmshc 드라이버를 시험한다. 서브시스템을 sdhci_fixture.c의 몇 가지 명령과 아래
 * kw_emmc_attach(), kw_emmc_detach()로 대체해 드라이버만 검사한다. 누가 무엇을 켜고 끄는지, 핸들러와 대기 스레드의 경합, DMA를
 * 확인한다. 커널 대역에서 매번 같은 조건으로 실행한다. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/guard.h>
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "sdhci_fixture.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

#define DMA ((KW_CFG_MMC_DMA && (((const struct dwcmshc_cfg *)HOST->cfg)->flags & DWCMSHC_F_INTERNAL_DMA) != 0u) ? 1u : 0u)
#define LINE 6u

static struct dwcmshc_data *d;
static uint8_t out_mem[256u * 512u + 64u] __attribute__((aligned(64))), in_mem[256u * 512u + 64u] __attribute__((aligned(64)));

/* ---- in place of subsys/emmc ----
 * subsys/emmc 대체 코드 */
static int attach_result, detach_result;
static uint32_t attaches, detaches, parked;
static uint8_t ext_csd[512] __attribute__((aligned(32)));

int kw_emmc_attach(const struct kw_device *dev)
{
    const struct dwcmshc_cfg *cfg = dev->cfg;
    struct kw_mmc_host *h = dev->data;
    int r = kw_mmc_host_lock(dev);

    attaches++;
    if (r != KW_OK)
        return r;
    r = attach_result;
    if (r == KW_OK)
        r = sdhci_walk(dev, h->f_max, cfg->bus_width, (h->caps & KW_MMC_CAP_HS) != 0u ? KW_MMC_TIMING_HS : KW_MMC_TIMING_LEGACY);
    sdhci_limit_ms = 100;                       /* this request polls: a broken driver must not take minutes to fail
                                                 * 이 요청은 폴링한다. 고장 난 드라이버가 실패하기까지 몇 분씩 걸리면 안 된다. */
    if (r == KW_OK)
        r = sdhci_data(dev, 8, 0, R1 | KW_MMC_DATA_READ, ext_csd, 1);
    sdhci_limit_ms = 0;
    if (r == KW_OK)
        h->card.state = KW_EMMC_ST_READY;
    kw_mmc_host_unlock(dev);
    return r;
}

int kw_emmc_detach(const struct kw_device *dev, int park)
{
    struct kw_mmc_host *h = dev->data;

    detaches++;
    parked += park != 0;
    if (park != 0 && detach_result != KW_OK)
        return detach_result;
    kw_drv_udelay(100u);                                /* the driver stops the clock now: 8 clocks behind the last command
                                                         * 마지막 명령 뒤 클록 8회가 지났으므로 이제 드라이버가 클록을 멈춘다. */
    h->card.state = KW_EMMC_ST_NONE;
    return KW_OK;
}

/* ---- the chip ----
 * 칩 */
static uint32_t errors;                 /* devices that kw_dev_init() counted as failed / kw_dev_init()이 실패로 센 장치 수 */
static void boot(void (*adjust)(struct kw_sim_model_cfg *c), int result)
{
    sdhci_world('A', adjust);
    kw_stub_reset();
    d = HOST->data;
    kw_drv_irq_missed = 0;
    attach_result = result;
    detach_result = KW_OK;
    attaches = detaches = parked = 0;
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    errors = (uint32_t)kw_dev_init(1);
}

static void ready(void)
{
    boot(NULL, KW_OK);
    CHECK(errors == 0u && kw_dev_is_ready(HOST) && d->host.card.state == KW_EMMC_ST_READY);
    if (errors != 0u) {                         /* every request of the tests would poll until its limit
                                                 * 테스트의 모든 요청이 한도까지 폴링하게 된다. */
        printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
        exit(1);
    }
}

static int locked_blocks(uint32_t dir, uint32_t block, void *buf, uint32_t blocks)
{
    int r = kw_mmc_host_lock(HOST);

    if (r != KW_OK)
        return r;
    r = sdhci_blocks(HOST, dir, block, buf, blocks);
    kw_mmc_host_unlock(HOST);
    return r;
}

static int idle(void)
{
    return (kw_reg_read32(BASE + SDH_PSTATE) & (SDH_PS_INHIBIT_CMD | SDH_PS_INHIBIT_DAT)) == 0u && !kw_sim_irq_level(LINE) &&
           kw_reg_read16(BASE + SDH_NIS) == 0u && kw_reg_read16(BASE + SDH_NSIG) == 0u && d->req == NULL && d->dma == 0u;
}
/* Only the descriptor table stays mapped while the host works.
 * 호스트가 동작하는 동안 디스크립터 표만 계속 매핑되어 있다. */
#define CLEAN() CHECK(sdhci_violations() == 0u && kw_sim_dma_live() == DMA)
/* Nothing of the host runs, and nothing is left of it.
 * 호스트에서 동작하는 것이 없고 남은 것도 없다. */
#define OFF() CHECK(sdhci_clocks() == 0u && dwcmshc_model_sd_hz(&hw) == 0u && !kw_sim_irq_level(LINE) && \
                    d->state == (DMA ? DWCMSHC_ST_TABLE : 0u))

/* ---- S1 ----
 * S1 테스트 */
static void test_probe(void)
{
    const struct dwcmshc_cfg *cfg = HOST->cfg;

    ready();
    CHECK(d->host.f_max == 52000000u && d->host.max_blocks == 256u && cfg->bus_width == 8u);
    CHECK(d->host.caps == (KW_MMC_CAP_4BIT | KW_MMC_CAP_8BIT | KW_MMC_CAP_HS | KW_MMC_CAP_HW_RESET | (DMA ? KW_MMC_CAP_DMA : 0u)));
    CHECK(hw.log[0].xfer == 0u && hw.log[0].sd_hz == 400000u && hw.log[0].eie == 0x027Fu);
    CHECK(d->host.actual_hz == 50000000u && dwcmshc_model_sd_hz(&hw) == 50000000u && sdhci_clocks() == 3u);
    CHECK(memcmp(ext_csd + 212, emmc_card_ext_csd(&card) + 212, 4) == 0);
    CHECK(kw_stub_isr_count() == 0u && attaches == 1u && idle());       /* the line was off: everything was polled
         * 선이 꺼져 있어 모든 작업을 폴링했다. */
    CHECK((hw.dma_blocks == 1u) == (DMA == 1u));
    CLEAN();
}

/* A probe that fails leaves nothing on, whatever the reason.
 * probe가 어떤 이유로 실패하든 켜진 채 남는 것이 없어야 한다. */
static void no_ip(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_VERSION] = 0; }
static void test_failed_probe(void)
{
    boot(NULL, KW_ENODEV);
    CHECK(errors == 0u && !kw_dev_is_ready(HOST) && sdhci_clocks() == 0u && d->state == 0u);
    boot(NULL, KW_EIO);
    CHECK(errors == 1u && !kw_dev_is_ready(HOST) && sdhci_clocks() == 0u && d->state == 0u);
    boot(no_ip, KW_OK);
    CHECK(errors == 0u && attaches == 0u && sdhci_clocks() == 0u && d->state == 0u);
    CHECK(sdhci_violations() == 0u && kw_sim_dma_live() == 0u);
}

/* ---- data through the interrupt line ----
 * 인터럽트 선으로 데이터 처리 */
static uint32_t words, most, runs_before;
static void count_words(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    if (kw_stub_isr_count() != runs_before) {
        runs_before = kw_stub_isr_count();
        words = 0;
    }
    words += addr == BASE + SDH_BUF;
    if (words > most)
        most = words;
}

static void test_transfers(void)
{
    static const uint16_t blocks[] = { 1, 2, 64, 127, 128, 254, 255, 256 };
    uint32_t i, odd, n, irqs, log;

    ready();
    kw_sim_watch(count_words, NULL);
    most = 0;
    for (odd = 0; odd < 2u; odd++)
        for (i = 0; i < sizeof blocks / sizeof blocks[0]; i++) {
            n = blocks[i];
            irqs = kw_stub_isr_count();
            log = hw.nlog;
            hw.dma_blocks = hw.pio_blocks = 0;
            sdhci_fill(out_mem + odd, n, i + odd);
            memset(in_mem, 0x55, sizeof in_mem);
            CHECK(locked_blocks(KW_MMC_DATA_WRITE, 64, out_mem + odd, n) == KW_OK && idle());
            CHECK(sdhci_same(out_mem + odd, n, i + odd));
            CHECK(locked_blocks(KW_MMC_DATA_READ, 64, in_mem + odd, n) == KW_OK && idle() && sdhci_same(in_mem + odd, n, i + odd));
            CHECK((odd == 0u || in_mem[0] == 0x55u) && in_mem[n * 512u + odd] == 0x55u);
            CHECK(DMA && !odd ? hw.dma_blocks == 2u * n && hw.pio_blocks == 0u : hw.dma_blocks == 0u && hw.pio_blocks == 2u * n);
            /* One run per block and a few for the commands: a level that nobody serves would be a storm.
             * 블록당 한 번과 명령 처리용으로 몇 번 더 실행한다. 아무도 처리하지 않는 레벨 신호가 있으면 인터럽트가 폭주한다. */
            CHECK(kw_stub_isr_count() > irqs && kw_stub_isr_count() - irqs <= (DMA && !odd ? 8u : 2u * n + 8u));
            CHECK(hw.log[log + (n > 1u)].nie == (DMA && !odd ? 0x0003u : 0x0033u));
            hw.nlog = 0;
        }
    CHECK(most <= 128u && kw_drv_irq_missed == 0u);
    kw_sim_watch(NULL, NULL);
    CLEAN();
}

/* A handler that is slow, here at every access to the data port: the next block is there before it has ended.
 * 여기서는 데이터 포트에 접근할 때마다 핸들러가 느려진다. 끝나기 전에 다음 블록이 도착한다. */
static void slow(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    if (addr == BASE + SDH_BUF)
        kw_sim_time_advance(20);
}

static void test_slow_handler(void)
{
    ready();
    sdhci_fill(out_mem + 1, 8, 6);
    kw_sim_watch(slow, NULL);
    CHECK(locked_blocks(KW_MMC_DATA_WRITE, 20, out_mem + 1, 8) == KW_OK && idle());
    CHECK(locked_blocks(KW_MMC_DATA_READ, 20, in_mem + 1, 8) == KW_OK && idle() && sdhci_same(in_mem + 1, 8, 6));
    kw_sim_watch(NULL, NULL);
    CHECK(kw_drv_irq_missed == 0u);
    CLEAN();
}

/* ---- S8 ----
 * S8 테스트 */
static void tmclk_63(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_TMCLK] = 63000000; }
static void test_slow_device(void)
{
    static void (*const chip[2])(struct kw_sim_model_cfg *c) = { NULL, tmclk_63 };
    uint32_t i, k, tout;
    uint64_t t;

    for (k = 0; k < 2u; k++)
        for (i = 0; i < 2u; i++) {
            boot(chip[k], KW_OK);
            tout = k == 0u ? 2684354u : 2130440u;               /* 2^27 periods of TMCLK in microseconds
                                                                 * TMCLK 2^27주기를 마이크로초로 나타낸 값 */
            /* A write whose last block takes longer than any data time-out of the controller.
             * 마지막 블록에 컨트롤러의 어떤 데이터 시간 제한보다도 긴 시간이 걸리는 쓰기 */
            sdhci_fill(out_mem + i, 1, 7);
            card.fault.busy_us = 3000000;
            t = kw_sim_time_us();
            CHECK(locked_blocks(KW_MMC_DATA_WRITE, 3, out_mem + i, 1) == KW_OK && last.err == 0u);
            CHECK(kw_sim_time_us() - t >= 3000000u && kw_sim_time_us() - t < 3010000u && door_busy(HOST) == 0);
            CHECK(hw.log[hw.nlog - 1u].eie == 0x026Fu);
            card.fault.busy_us = 300;
            /* A read that gets no data ends by the hardware, long before the software limit.
             * 데이터가 오지 않는 읽기는 소프트웨어 한도에 한참 못 미쳐 하드웨어가 끝낸다. */
            sdhci_limit_ms = 60000;
            card.fault.range_err_cmd = 0;
            t = kw_sim_time_us();
            CHECK(locked_blocks(KW_MMC_DATA_READ, 3, in_mem + i, 1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_DATA_TIMEOUT);
            CHECK(kw_sim_time_us() - t >= tout && kw_sim_time_us() - t < tout + 5000u && (last.resp[0] & 0x80000000u) != 0u);
            CHECK(hw.log[hw.nlog - 1u].eie == 0x027Fu && idle());
            sdhci_limit_ms = 0;
            sdhci_card_recover(HOST);
            CHECK(locked_blocks(KW_MMC_DATA_READ, 3, in_mem + i, 1) == KW_OK && sdhci_same(in_mem + i, 1, 7));
            CLEAN();
        }
}

/* A device that never ends its programming: the request ends by the software limit, and the device can be reached again.
 * 장치의 프로그램이 끝나지 않으면 소프트웨어 한도에서 요청이 끝나고 장치에 다시 접근할 수 있다. */
static void test_stuck_device(void)
{
    uint64_t t;

    ready();
    card.fault.stuck_prg = 1;
    sdhci_limit_ms = 50;
    t = kw_sim_time_us();
    CHECK(locked_blocks(KW_MMC_DATA_WRITE, 3, out_mem, 1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_HOST && idle());
    CHECK(kw_sim_time_us() - t >= 60000u && kw_sim_time_us() - t < 65000u && door_busy(HOST) == 1);
    CHECK(kw_emmc_attach(HOST) == KW_OK && door_busy(HOST) == 0);
    CHECK(locked_blocks(KW_MMC_DATA_WRITE, 3, out_mem, 1) == KW_OK);
    CLEAN();
}

/* ---- S11 ----
 * S11 테스트 */
static void test_no_interrupt(void)
{
    uint64_t t;

    ready();
    kw_arch_irq_disable(LINE);
    sdhci_limit_ms = 30;
    hw.fault.lost_xfer = 1;
    t = kw_sim_time_us();
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    CHECK(sdhci_data(HOST, 17, 0, R1 | KW_MMC_DATA_READ, in_mem, 1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_HOST);
    CHECK(kw_sim_time_us() - t >= 40000u && kw_sim_time_us() - t < 45000u && idle());
    hw.fault.lost_xfer = 0;
    /* The operation itself had ended: it counts as done, and the lost interrupt is counted.
     * 작업 자체는 끝났으므로 완료로 처리하고 놓친 인터럽트를 센다. */
    CHECK(sdhci_cmd(HOST, 13, RCA, R1) == KW_OK && kw_drv_irq_missed == 1u && last.resp[0] == 0x900u && idle());
    kw_mmc_host_unlock(HOST);
    CHECK(kw_arch_irq_enable(LINE, 2) == KW_OK);
    sdhci_limit_ms = 0;
    CHECK(locked_blocks(KW_MMC_DATA_READ, 0, in_mem, 4) == KW_OK && kw_drv_irq_missed == 1u);
    CLEAN();
}

/* ---- errors with the line on, and the order "stop the controller, then unmap" ----
 * 선이 켜진 상태의 오류와 "컨트롤러 정지 후 매핑 해제" 순서 */
static uint32_t live_at_reset;
static void at_reset(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width;
    if (is_write && addr == BASE + SDH_SWRST && value == (SDH_RST_CMD | SDH_RST_DAT))
        live_at_reset = kw_sim_dma_live();
}

static void test_errors(void)
{
    static const struct { uint16_t cmd, data; uint8_t err; int r; } t[] = {
        { 0x0001, 0, KW_MMC_ERR_RSP_TIMEOUT, KW_ETIMEOUT }, { 0x0002, 0, KW_MMC_ERR_RSP_CRC, KW_EIO },
        { 0, 0x0010, KW_MMC_ERR_DATA_TIMEOUT, KW_ETIMEOUT }, { 0, 0x0020, KW_MMC_ERR_DATA_CRC, KW_EIO },
        { 0, 0x0040, KW_MMC_ERR_DATA_END, KW_EIO }, { 0, 0x0200, KW_MMC_ERR_FIFO, KW_EIO },
    };
    uint32_t i, odd;

    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        for (odd = 0; odd < 2u; odd++) {
            ready();
            CHECK(kw_mmc_host_lock(HOST) == KW_OK);
            hw.fault.force_cmd = t[i].cmd;
            hw.fault.force_data = t[i].data;
            live_at_reset = 0xFFu;
            kw_sim_watch(at_reset, NULL);
            CHECK(sdhci_blocks(HOST, KW_MMC_DATA_READ, 0, in_mem + odd, 4) == t[i].r && last.err == t[i].err && idle());
            kw_sim_watch(NULL, NULL);
            CHECK(live_at_reset == (DMA && !odd ? 2u : DMA) && kw_sim_dma_live() == DMA);
            sdhci_card_recover(HOST);
            CHECK(sdhci_blocks(HOST, KW_MMC_DATA_READ, 0, in_mem + odd, 4) == KW_OK);
            kw_mmc_host_unlock(HOST);
            CHECK(kw_drv_irq_missed == 0u);
            CLEAN();
        }
}

/* ---- S13 ----
 * S13 테스트 */
static void no_adma(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_CAPS] &= ~(uint32_t)SDH_CAP_ADMA2; }
static void test_dma(void)
{
    uint32_t n;

    ready();
    if (!DMA) {
        CHECK(hw.dma_blocks == 0u && (dwcmshc_model_get(&hw, SDH_HC1, 1) & SDH_HC1_ADMA2) == 0u);
        return;
    }
    n = hw.nlog;
    CHECK(locked_blocks(KW_MMC_DATA_READ, 0, in_mem, 256) == KW_OK);
    CHECK(hw.log[n + 1u].xfer == 0x123A0031u && hw.log[n + 1u].blkcnt == 256u);         /* no Block Count Enable
         * Block Count Enable을 쓰지 않는다. */
    CHECK(hw.ndesc == 3u && hw.desc[0][0] == 0xFE000021u && hw.desc[1][0] == 0xFE000021u && hw.desc[2][0] == 0x04000023u);
    CHECK(hw.desc[1][1] == hw.desc[0][1] + 127u * 512u && hw.desc[2][1] == hw.desc[0][1] + 254u * 512u);
    n = hw.nlog;
    CHECK(locked_blocks(KW_MMC_DATA_WRITE, 0, out_mem, 1) == KW_OK);
    CHECK(hw.log[n].xfer == 0x183A0001u && hw.ndesc == 1u && hw.desc[0][0] == 0x02000023u);
    CLEAN();
    /* A controller without ADMA2 on a board that promises it.
     * 보드가 ADMA2를 지원한다고 했지만 컨트롤러에는 없는 경우 */
    boot(no_adma, KW_OK);
    CHECK(kw_dev_is_ready(HOST) && (d->host.caps & KW_MMC_CAP_DMA) == 0u && kw_sim_dma_live() == 0u);
    CHECK(locked_blocks(KW_MMC_DATA_READ, 0, in_mem, 8) == KW_OK && hw.dma_blocks == 0u && sdhci_violations() == 0u);
}

/* The limit of a request is overwritten: the table does not reach as far as the request, and the controller never hears of it.
 * 요청 한도를 덮어썼다. 표가 요청 끝까지 닿지 않아 컨트롤러에는 요청이 전달되지 않는다. */
static void test_dma_guard(void)
{
    static uint8_t longer[(DWCMSHC_ADMA_LINES * 127u + 8u) * 512u] __attribute__((aligned(64)));
    const uint32_t table = DWCMSHC_ADMA_LINES * 127u;
    struct kw_guard_trip t;
    uint32_t sent, n;

    ready();
    if (!DMA)
        return;
    sent = card.nlog;
    n = hw.nlog;
    d->host.max_blocks = 0xFFFFu;
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    CHECK(sdhci_data(HOST, 18, 0, R1 | KW_MMC_DATA_READ, longer, table + 1u) == KW_EGUARD && last.err == KW_MMC_ERR_HOST);
    kw_mmc_host_unlock(HOST);
    CHECK(card.nlog == sent && hw.nlog == n);
    kw_guard_get(&t);
    CHECK(t.trips == 1u && t.site == KW_GUARD_SITE_MMC_HOST && t.start == table * 512u && t.count == (table + 1u) * 512u);
    d->host.max_blocks = 256u;
    CLEAN();
    CHECK(locked_blocks(KW_MMC_DATA_READ, 0, in_mem, 256) == KW_OK);
    CLEAN();
}

/* ---- S14 ----
 * S14 테스트 */
static void test_power(void)
{
    uint32_t i;

    ready();
    sdhci_fill(out_mem, 4, 2);
    CHECK(locked_blocks(KW_MMC_DATA_WRITE, 9, out_mem, 4) == KW_OK);
    for (i = 0; i < 3u; i++) {
        CHECK(kw_pm_suspend() == KW_OK && !kw_dev_is_ready(HOST) && parked == i + 1u);
        OFF();
        CHECK(HOST->drv->isr(HOST) == 0 && sdhci_violations() == 0u);  /* delayed until after clock gating
             * 클록 차단 뒤까지 늦춘다. */
        CHECK(kw_sim_dma_live() == DMA);
        CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(HOST) && sdhci_clocks() == 3u && attaches == i + 2u);
        CHECK(locked_blocks(KW_MMC_DATA_READ, 9, in_mem, 4) == KW_OK && sdhci_same(in_mem, 4, 2));
        CLEAN();
    }
    /* The subsystem refuses, because it could not save something: the host works on.
     * 서브시스템이 무언가를 저장하지 못해 거부한다. 호스트는 계속 동작한다. */
    detach_result = KW_EIO;
    CHECK(kw_pm_suspend() == KW_EIO && kw_dev_is_ready(HOST) && sdhci_clocks() == 3u);
    CHECK(locked_blocks(KW_MMC_DATA_READ, 9, in_mem, 4) == KW_OK && sdhci_same(in_mem, 4, 2));
    detach_result = KW_OK;
    /* A resume that fails, and what the core may do then: remove(), and in the end another probe().
     * resume이 실패하면 코어가 remove()를 호출하고 마지막에 다시 probe()할 수 있다. */
    CHECK(kw_pm_suspend() == KW_OK);
    attach_result = KW_ETIMEOUT;
    CHECK(kw_pm_resume() == 1 && !kw_dev_is_ready(HOST) && sdhci_clocks() == 0u && kw_sim_dma_live() == 0u);
    life_remove(HOST);
    CHECK(sdhci_clocks() == 0u && kw_sim_dma_live() == 0u && d->state == 0u && d->host.lock.owner == NULL);
    attach_result = KW_OK;
    HOST->state->state = KW_DEV_STARTING;                       /* as the driver core has it: mmc_life.h
                                                                 * 드라이버 코어와 같은 방식이다. mmc_life.h를 참조한다. */
    CHECK(kw_drv_dwcmshc.probe(HOST) == KW_OK && sdhci_clocks() == 3u);
    CLEAN();
    life_remove(HOST);
    CHECK(sdhci_clocks() == 0u && kw_sim_dma_live() == 0u && d->state == 0u && d->host.lock.owner == NULL);
    CHECK(parked == 5u && sdhci_violations() == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_probe)
    KW_TEST(test_failed_probe)
    KW_TEST(test_transfers)
    KW_TEST(test_slow_handler)
    KW_TEST(test_slow_device)
    KW_TEST(test_stuck_device)
    KW_TEST(test_no_interrupt)
    KW_TEST(test_errors)
    KW_TEST(test_dma)
    KW_TEST(test_dma_guard)
    KW_TEST(test_power)
KW_TESTS_END

int main(void)
{
    unsigned i;

    for (i = 0; i < kw_ntests; i++) {
        kw_tests[i].fn();
        kw_sim_watch(NULL, NULL);
        if (sdhci_violations() != 0u)
            printf("%s: %s / %s\n", kw_tests[i].name, kw_sim_last_violation(), card.what != NULL ? card.what : "");
    }
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}
