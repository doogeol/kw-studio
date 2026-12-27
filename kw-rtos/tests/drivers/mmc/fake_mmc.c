/* Driver of the test host "kw,sim-mmc": see fake_mmc.h.
 * 테스트 호스트 "kw,sim-mmc"의 드라이버다. fake_mmc.h를 참조한다. */
#include <string.h>
#include <kw/dtcfg/fake_mmc.h>
#include "fake_mmc.h"
#include "kw_sim_bus.h"

#define LOWEST_HZ 100000u

/* One step of a request. The model of the device runs where the callback of a model runs, as behind a real controller.
 * 요청의 한 단계다. 실제 컨트롤러에 연결했을 때처럼 모델 콜백이 실행되는 곳에서 장치 모델을 실행한다. */
struct step {
    struct emmc_card *card;
    enum { CMD, READ, WRITE, LEVEL, BUS, RST_N } what;
    const struct kw_mmc_req *req;
    uint8_t *buf;
    uint32_t resp[4];
    struct kw_mmc_ios ios;
    int crc_ok, result;
};

static void step_run(void *arg)
{
    struct step *s = arg;
    struct emmc_card *c = s->card;
    uint64_t now = c->env->now_us(c->env->host);

    switch (s->what) {
    case CMD:   s->result = emmc_card_cmd(c, s->req->opcode, s->req->arg, s->resp, &s->crc_ok, now); break;
    case READ:  s->result = emmc_card_read_block(c, s->buf, now); break;
    case WRITE: s->result = emmc_card_write_block(c, s->buf, now); break;
    case LEVEL: s->result = emmc_card_dat0_low(c, now); break;
    case BUS:   emmc_card_bus(c, s->ios.clock_hz, s->ios.bus_width, s->ios.timing == KW_MMC_TIMING_HS); break;
    case RST_N: emmc_card_rst_n(c, now); break;
    }
}

static int step(struct step *s)
{
    kw_sim_bus_call(step_run, s);
    return s->result;
}

/* Every operation runs under the lock of the host.
 * 모든 연산은 호스트 잠금을 잡고 실행한다. */
static void check_lock(const struct kw_device *dev)
{
    const struct kw_mmc_host *h = dev->data;

    if (h->lock.owner != kw_thread_self())
        kw_sim_violation("mmc: an operation of the host without its lock", 0, 0);
}

static int fail(struct kw_mmc_req *req, uint8_t err)
{
    req->err = err;
    return err & (KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_DATA_TIMEOUT | KW_MMC_ERR_HOST) ? KW_ETIMEOUT : KW_EIO;
}

/* So many clocks of the card pass.
 * 카드 클록이 이 횟수만큼 흐른다. */
static void clocks(const struct kw_mmc_host *h, uint32_t n)
{
    kw_drv_udelay(h->actual_hz != 0u ? n * 1000u / (h->actual_hz / 1000u) + 1u : 1u);
}

/* Moves the blocks. 0, or the error.
 * 블록들을 옮긴다. 0 또는 오류를 반환한다. */
static uint8_t data(const struct kw_mmc_host *h, struct step *s, struct kw_mmc_req *req, uint32_t width)
{
    uint64_t end = kw_sim_time_us() + req->timeout_ms * 1000u;
    uint32_t i;

    for (i = 0; i < req->blocks; i++) {
        s->buf = (uint8_t *)req->buf + i * KW_MMC_BLOCK;
        if (req->flags & KW_MMC_DATA_READ) {
            s->what = READ;
            if (step(s) == 0) {
                kw_drv_udelay(100000u);             /* the time-out of the hardware / 하드웨어 시간 초과 */
                return KW_MMC_ERR_DATA_TIMEOUT;
            }
        } else {
            for (s->what = LEVEL; step(s) != 0; kw_drv_udelay(20u))
                if (kw_sim_time_us() > end)
                    return KW_MMC_ERR_HOST;         /* the software limit / 소프트웨어 한도 */
            s->what = WRITE;
            (void)step(s);
        }
        clocks(h, KW_MMC_BLOCK * 8u / width + 20u);
        if (s->result != (req->flags & KW_MMC_DATA_READ ? 1 : 2))
            return KW_MMC_ERR_DATA_CRC;
    }
    return 0;
}

static int request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct fake_mmc_data *d = dev->data;
    struct step s = { .card = d->card, .what = CMD, .req = req };
    uint32_t both = KW_MMC_DATA_READ | KW_MMC_DATA_WRITE, i;
    int kind;
    uint8_t err;

    d->requests++;
    memset(req->resp, 0xA5, sizeof req->resp);      /* what the contract calls undefined is not 0
                                                     * 규약에서 정의하지 않은 값은 0이 아니다. */
    req->resp[0] = 0;
    req->err = 0;
    if (d->host.actual_hz == 0u)
        kw_sim_violation("mmc: a command while the card clock is stopped", req->opcode, 0);
    if (d->dead) {
        kw_drv_udelay(10000u);
        return fail(req, KW_MMC_ERR_HOST);
    }
    if (d->card == NULL) {
        clocks(&d->host, 64u + 48u);
        return req->flags & KW_MMC_RSP_PRESENT ? fail(req, KW_MMC_ERR_RSP_TIMEOUT) : KW_OK;
    }
    if (req->flags & KW_MMC_F_INIT)
        clocks(&d->host, 80u);
    kind = step(&s);
    clocks(&d->host, 48u + 64u);
    if (!(req->flags & KW_MMC_RSP_PRESENT))
        return KW_OK;
    if (kind == EMMC_RSP_NONE)
        return fail(req, KW_MMC_ERR_RSP_TIMEOUT);
    if (kind != (req->flags & KW_MMC_RSP_136 ? EMMC_RSP_136 : EMMC_RSP_48))
        return fail(req, KW_MMC_ERR_RSP_BAD);
    if (!s.crc_ok) {
        if (req->flags & KW_MMC_RSP_CRC)
            return fail(req, KW_MMC_ERR_RSP_CRC);
        if (req->flags & KW_MMC_RSP_OPCODE)
            return fail(req, KW_MMC_ERR_RSP_BAD);
    }
    if (kind == EMMC_RSP_136) {
        for (i = 0; i < 4u; i++)
            req->resp[i] = s.resp[i];
        req->resp[0] = (s.resp[0] & 0xFFFFFF00u) | (d->requests & 0xFFu);           /* the CRC7: not defined
             * CRC7은 정의되지 않았다. */
    } else {
        req->resp[0] = s.resp[0];
    }
    if (!(req->flags & both))
        return KW_OK;
    err = data(&d->host, &s, req, d->width);
    return err != 0u ? fail(req, err) : KW_OK;
}

static int fake_mmc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct fake_mmc_data *d = dev->data;
    uint32_t both = KW_MMC_DATA_READ | KW_MMC_DATA_WRITE;
    int r;

    if (req->opcode > 63u || req->reserved != 0u)
        kw_sim_violation("mmc: a request with a member that has no meaning", req->opcode, req->reserved);
    if (req->flags & both) {
        if ((req->flags & both) == both || req->blocks == 0u || req->blocks > d->host.max_blocks)
            return KW_EINVAL;
        if (req->timeout_ms == 0u)
            kw_sim_violation("mmc: a data phase without a limit", req->opcode, req->blocks);
    }
    if (d->entry != NULL)
        d->entry();
    r = kw_mmc_pass(dev, req->opcode);
    if (r != KW_OK) {
        req->resp[0] = 0;
        req->err = KW_MMC_ERR_HOST;
        return r;
    }
    check_lock(dev);
    if (d->quiet)
        kw_sim_violation("mmc: a command that nobody may send", req->opcode, req->arg);
    if (__atomic_exchange_n(&d->in_request, 1, __ATOMIC_SEQ_CST))
        kw_sim_violation("mmc: a request while another one runs", req->opcode, 0);
    if (d->between != NULL)
        d->between();
    r = request(dev, req);
    __atomic_store_n(&d->in_request, 0, __ATOMIC_SEQ_CST);
    return r;
}

static int fake_mmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    struct fake_mmc_data *d = dev->data;
    struct step s = { .card = d->card, .what = BUS, .ios = *ios };
    int r;

    if ((ios->bus_width == 8u && !(d->host.caps & KW_MMC_CAP_8BIT)) || (ios->bus_width == 4u && !(d->host.caps & KW_MMC_CAP_4BIT)) ||
        (ios->bus_width != 1u && ios->bus_width != 4u && ios->bus_width != 8u) || ios->timing > KW_MMC_TIMING_HS ||
        (ios->clock_hz != 0u && ios->clock_hz < LOWEST_HZ))
        return KW_EINVAL;
    r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);
    if (r != KW_OK)
        return r;
    check_lock(dev);
    if (d->quiet)
        kw_sim_violation("mmc: bus conditions that nobody may set", ios->clock_hz, ios->power);
    if (ios->clock_hz > d->host.f_max || (ios->timing == KW_MMC_TIMING_HS && !(d->host.caps & KW_MMC_CAP_HS)))
        kw_sim_violation("mmc: bus conditions that the board does not allow", ios->clock_hz, ios->timing);
    if (ios->power == KW_MMC_POWER_OFF)
        s.ios.clock_hz = 0;
    d->width = ios->bus_width;
    if (d->card != NULL)
        (void)step(&s);
    d->host.actual_hz = s.ios.clock_hz;
    return KW_OK;
}

static int fake_mmc_card_busy(const struct kw_device *dev)
{
    struct fake_mmc_data *d = dev->data;
    struct step s = { .card = d->card, .what = LEVEL };

    check_lock(dev);
    return d->card != NULL && !d->dead ? step(&s) : 0;
}

static int fake_mmc_hw_reset(const struct kw_device *dev)
{
    struct fake_mmc_data *d = dev->data;
    struct step s = { .card = d->card, .what = RST_N };
    int r;

    if (!(d->host.caps & KW_MMC_CAP_HW_RESET))
        return KW_ENOTSUP;
    r = kw_mmc_pass(dev, KW_MMC_PASS_RESET);
    if (r != KW_OK)
        return r;
    check_lock(dev);
    if (d->quiet)
        kw_sim_violation("mmc: a reset that nobody may ask for", 0, 0);
    d->resets++;
    if (d->card != NULL)
        (void)step(&s);
    kw_drv_udelay(201u);
    return KW_OK;
}

static void clock_off(const struct kw_device *dev)
{
    struct fake_mmc_data *d = dev->data;
    struct step s = { .card = d->card, .what = BUS, .ios = { .bus_width = 1 } };

    if (d->card != NULL)
        (void)step(&s);
    d->host.actual_hz = 0;
}

static int fake_mmc_probe(const struct kw_device *dev)
{
    const struct fake_mmc_cfg *cfg = dev->cfg;
    struct fake_mmc_data *d = dev->data;
    struct kw_mmc_host *h = &d->host;
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_mmc_host_init(dev);
    h->f_max = cfg->max_hz;
    h->max_blocks = d->max_blocks != 0u ? d->max_blocks : 256u;
    h->caps = (uint8_t)((cfg->bus_width >= 4u ? KW_MMC_CAP_4BIT : 0u) | (cfg->bus_width == 8u ? KW_MMC_CAP_8BIT : 0u) |
                        (cfg->flags & FAKE_MMC_F_HS ? KW_MMC_CAP_HS : 0u) |
                        (cfg->flags & FAKE_MMC_F_HW_RESET ? KW_MMC_CAP_HW_RESET : 0u));
    r = kw_emmc_attach(dev);
    if (r != KW_OK)
        clock_off(dev);
    return r;
}

static int fake_mmc_suspend(const struct kw_device *dev)
{
    int r = kw_mmc_host_lock(dev);

    if (r != KW_OK)
        return r;
    r = kw_emmc_detach(dev, 1);
    if (r == KW_OK)
        clock_off(dev);
    kw_mmc_host_unlock(dev);
    return r;
}

static int fake_mmc_resume(const struct kw_device *dev)
{
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_emmc_attach(dev);
    if (r != KW_OK)
        clock_off(dev);
    return r;
}

static void fake_mmc_remove(const struct kw_device *dev)
{
    if (kw_mmc_host_lock(dev) != KW_OK)
        return;
    if (kw_emmc_detach(dev, 0) == KW_OK)
        clock_off(dev);
    kw_mmc_host_unlock(dev);
}

const struct kw_mmc_ops fake_mmc_api = {
    .request = fake_mmc_request, .set_ios = fake_mmc_set_ios, .card_busy = fake_mmc_card_busy, .hw_reset = fake_mmc_hw_reset,
};
const struct kw_driver kw_drv_fake_mmc = {
    .probe = fake_mmc_probe, .remove = fake_mmc_remove, .suspend = fake_mmc_suspend, .resume = fake_mmc_resume, .api = &fake_mmc_api,
};
