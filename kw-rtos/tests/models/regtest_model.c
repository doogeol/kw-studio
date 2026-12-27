/* Behavioural model of the synthetic test IP. It depends only on
 * kw_sim_model.h, the register file helper and the register definitions, so
 * the same object is hosted by the simulated register bus and, through
 * ctypes, by the instruction simulator. Every misuse by the driver is
 * reported with env->violation().
 * 모의 테스트 IP의 동작 모델이다. kw_sim_model.h와 레지스터 파일 도우미, 레지스터 정의에만 의존해서 모의 레지스터 버스와
 * ctypes를 이용하는 명령어 시뮬레이터에서 같은 객체를 사용한다. 드라이버가 잘못 사용한 모든 경우를 env->violation()으로
 * 보고한다. */
#include <string.h>
#include <kw/reg.h>
#include "regtest_model.h"

/* The register definitions of regtest.h, without its driver-side parts.
 * regtest.h에서 드라이버용 부분을 뺀 레지스터 정의다. */
#define RT_ID 0x00u
#define RT_CTRL 0x04u
#define RT_CTRL_EN KW_BIT(0)
#define RT_CTRL_IRQ_EN KW_BIT(1)
#define RT_CTRL_START KW_BIT(2)
#define RT_CTRL_DMA_RX KW_BIT(3)
#define RT_CTRL_DMA_TX KW_BIT(4)
#define RT_CTRL_DELAY KW_MASK(15, 8)
#define RT_STATUS 0x08u
#define RT_STATUS_DONE KW_BIT(0)
#define RT_STATUS_ERR KW_BIT(1)
#define RT_DATA 0x0Cu
#define RT_DMA_ADDR 0x10u
#define RT_SUM 0x14u
#define RT_CFG16 0x18u
#define RT_CFG8 0x1Au
#define RT_BUSY8 0x1Bu
#define RT_ID_VALUE 0x4B575254u

/* The plain part of the IP: what each register is.
 * 각 레지스터를 정의하는 IP의 기본 부분이다. */
static const struct kw_regdef regtest_defs[9] = {
    { .off = RT_ID,       .width = 4, .reset = RT_ID_VALUE },
    { .off = RT_CTRL,     .width = 4, .rw = RT_CTRL_EN | RT_CTRL_IRQ_EN | RT_CTRL_DMA_RX | RT_CTRL_DMA_TX | RT_CTRL_DELAY,
                                      .wo = RT_CTRL_START },
    { .off = RT_STATUS,   .width = 4, .w1c = RT_STATUS_DONE | RT_STATUS_ERR },
    { .off = RT_DATA,     .width = 4, .wo = 0xFFFFFFFFu },          /* FIFO: on_write pushes, on_read pops
         * FIFO는 on_write에서 넣고 on_read에서 꺼낸다. */
    { .off = RT_DMA_ADDR, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = RT_SUM,      .width = 4 },
    { .off = RT_CFG16,    .width = 2, .rw = 0xFFFFu },
    { .off = RT_CFG8,     .width = 1, .rw = 0xFFu },
    { .off = RT_BUSY8,    .width = 1 },
};

static void bad(struct regtest_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static void status_or(struct regtest_model *m, uint32_t bits)
{
    kw_regfile_set(&m->regs, RT_STATUS, kw_regfile_get(&m->regs, RT_STATUS) | bits);
}

static void update_irq(struct regtest_model *m)
{
    m->env->irq_set(m->env->host, m->line,
                    (kw_regfile_get(&m->regs, RT_STATUS) & (RT_STATUS_DONE | RT_STATUS_ERR)) != 0u &&
                    (kw_regfile_get(&m->regs, RT_CTRL) & RT_CTRL_IRQ_EN) != 0u);
}

static void update_req(struct regtest_model *m)
{
    if (m->req != 0u)
        m->env->req_set(m->env->host, m->req - 1u, m->count < 8u);
}

/* The operation in progress ends when its time has come.
 * 실행 중인 작업은 지정된 시각에 끝난다. */
static void complete(struct regtest_model *m)
{
    uint8_t pat[64];
    uint32_t i;

    if (!m->busy || m->regs.mode != KW_REGFILE_LIVE || m->env->now_us(m->env->host) < m->done_at)
        return;
    m->busy = 0;
    kw_regfile_set(&m->regs, RT_BUSY8, 0u);
    if (kw_regfile_get(&m->regs, RT_CTRL) & RT_CTRL_DMA_RX) {
        for (i = 0; i < 64; i++)
            pat[i] = (uint8_t)(0x40 + i);
        if (m->env->mem_write(m->env->host, kw_regfile_get(&m->regs, RT_DMA_ADDR), pat, 64) < 0)
            status_or(m, RT_STATUS_ERR);
    }
    status_or(m, RT_STATUS_DONE);
    update_irq(m);
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct regtest_model *m = f->owner;

    if (off != RT_DATA)
        return val;
    if (m->count == 0u) {
        bad(m, "regtest: FIFO read while empty", off, 0);
        return 0;
    }
    val = m->fifo[m->head];
    m->head = (m->head + 1u) % 8u;
    m->count--;
    update_req(m);
    return val;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct regtest_model *m = f->owner;
    uint8_t buf[64];
    uint32_t i, sum;

    (void)old;
    if (off == RT_DATA) {
        if (m->count == 8u)
            bad(m, "regtest: FIFO write while full", off, v);
        else
            m->fifo[(m->head + m->count++) % 8u] = v;
        update_req(m);
    } else if (off == RT_CTRL) {
        if (!(v & RT_CTRL_EN))
            m->busy = 0;                        /* disabling aborts the operation / 비활성화하면 작업이 중단된다. */
        if ((v & RT_CTRL_START) && (v & RT_CTRL_EN)) {
            if (m->busy)
                bad(m, "regtest: START while an operation is in progress", off, v);
            m->starts++;
            if (v & RT_CTRL_DMA_TX) {
                sum = 0;
                if (m->env->mem_read(m->env->host, kw_regfile_get(f, RT_DMA_ADDR), buf, 64) < 0)
                    status_or(m, RT_STATUS_ERR);
                else
                    for (i = 0; i < 64; i++)
                        sum += buf[i];
                kw_regfile_set(f, RT_SUM, sum);
            }
            m->busy = 1;
            m->done_at = m->env->now_us(m->env->host) + 100u * KW_FIELD_GET(RT_CTRL_DELAY, v);
        }
        kw_regfile_set(f, RT_BUSY8, m->busy);
    }
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct regtest_model *m = model;

    complete(m);
    return kw_regfile_read(&m->regs, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct regtest_model *m = model;

    complete(m);
    kw_regfile_write(&m->regs, off, width, v);
    if (m->regs.mode == KW_REGFILE_LIVE)
        update_irq(m);
}

static void tick(void *model)
{
    complete(model);
}

void regtest_model_kill(void *model)
{
    struct regtest_model *m = model;

    m->regs.mode = KW_REGFILE_DEAD;
    m->busy = 0;
    m->env->irq_set(m->env->host, m->line, 0);
}

void regtest_model_freeze(void *model)
{
    ((struct regtest_model *)model)->regs.mode = KW_REGFILE_FROZEN;
}

uint32_t regtest_model_reg(const void *model, uint32_t off)
{
    return kw_regfile_get(&((const struct regtest_model *)model)->regs, off);
}

void regtest_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct regtest_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    m->req = cfg->param[0];
    kw_regfile_init(&m->regs, regtest_defs, 9, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
    update_req(m);
}

const struct kw_sim_model_ops regtest_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc regtest_model_desc = {
    "regtest", sizeof(struct regtest_model), &regtest_model_ops, regtest_model_init
};
