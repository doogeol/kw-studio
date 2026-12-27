/* Behavioural model of the invented I2C controller, see xi2c_model.h. The registers are those of the table in its
 * specification, written down here a second time: a wrong number in the header of the driver is found.
 * 가상 I2C 컨트롤러의 동작 모델이다. xi2c_model.h를 참고한다. 드라이버 헤더에서 잘못 적은 번호를 찾도록 명세의 표에 있는
 * 레지스터를 여기에도 직접 적었다. */
#include <string.h>
#include <kw/reg.h>
#include "xi2c_model.h"

#define CTRL    0x00u
#define CTRL_EN     KW_BIT(0)
#define CTRL_IE     KW_BIT(1)
#define CTRL_TGT_EN KW_BIT(2)
#define CTRL_TIE    KW_BIT(3)
#define CTRL_WAKE   KW_BIT(4)
#define CLKDIV  0x04u
#define DATA    0x08u
#define CMD     0x0Cu
#define C_START     KW_BIT(0)
#define C_WRITE     KW_BIT(1)
#define C_READ      KW_BIT(2)
#define C_STOP      KW_BIT(3)
#define C_NACK      KW_BIT(4)
#define C_RECOVER   KW_BIT(5)
#define C_ABORT     KW_BIT(6)
#define STATUS  0x10u
#define S_DONE      KW_BIT(0)
#define S_NACK      KW_BIT(1)
#define S_ARB       KW_BIT(2)
#define S_BUSBUSY   KW_BIT(3)
#define S_SCLLOW    KW_BIT(4)
#define S_ACTIVE    KW_BIT(5)
#define S_T_ADDR    KW_BIT(8)
#define S_T_READ    KW_BIT(9)
#define S_T_RX      KW_BIT(10)
#define S_T_TX      KW_BIT(11)
#define S_T_STOP    KW_BIT(12)
#define S_T_RS      KW_BIT(13)
#define S_T_ERR     KW_BIT(14)
#define S_T_DROP    KW_BIT(15)
#define S_T_RSA     KW_BIT(16)
#define S_T_GC      KW_BIT(17)
#define S_T_ENDS    (S_T_STOP | S_T_RS | S_T_ERR)
#define S_W1C       (S_DONE | S_ARB | S_T_ENDS)
#define TDATA   0x18u
#define TACK    0x1Cu
#define OWN     0x20u                   /* four of them / 총 네 개 */
#define OWN_ON      KW_BIT(15)
#define OWN_GC      KW_BIT(16)

enum { FREE, US, OTHER };
#define EVER ((uint64_t)-1)

static const struct kw_regdef xi2c_defs[11] = {
    { .off = CTRL,    .width = 4, .rw = CTRL_EN | CTRL_IE | CTRL_TGT_EN | CTRL_TIE | CTRL_WAKE },
    { .off = CLKDIV,  .width = 4, .rw = 0xFFFFu },
    { .off = DATA,    .width = 4, .rw = 0xFFu },
    { .off = CMD,     .width = 4, .wo = 0x7Fu },
    { .off = STATUS,  .width = 4, .w1c = S_W1C },
    { .off = TDATA,   .width = 4, .rw = 0xFFu },
    { .off = TACK,    .width = 4, .wo = 1u },
    { .off = OWN,       .width = 4, .rw = 0x1FF7Fu },
    { .off = OWN + 4u,  .width = 4, .rw = 0x1FF7Fu },
    { .off = OWN + 8u,  .width = 4, .rw = 0x1FF7Fu },
    { .off = OWN + 12u, .width = 4, .rw = 0x1FF7Fu },
};

static uint32_t get(const struct xi2c_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint64_t now_ns(const struct xi2c_model *m) { return m->env->now_us(m->env->host) * 1000u; }
static void bad(struct xi2c_model *m, const char *what, uint32_t a) { m->env->violation(m->env->host, what, a, m->cmd); }
static void flag(struct xi2c_model *m, uint32_t bits) { kw_regfile_set(&m->regs, STATUS, get(m, STATUS) | bits); }

static void note(struct xi2c_model *m, const char *text)
{
    uint32_t n = (uint32_t)strlen(text);

    if (m->log_len + n + 1u < sizeof m->log) {
        memcpy(m->log + m->log_len, text, n + 1u);
        m->log_len += n;
    }
}

static void note_byte(struct xi2c_model *m, uint8_t byte, int ack)
{
    static const char hex[] = "0123456789ABCDEF";
    const char text[4] = { hex[byte >> 4], hex[byte & 15u], ack ? '+' : '-', '\0' };

    note(m, text);
}

/* The target role holds SCL until the driver has answered.
 * 타깃 역할에서는 드라이버가 응답할 때까지 SCL을 잡아 둔다. */
static int scl_free(const struct xi2c_model *m) { return !m->t_addr && !m->t_rx && !m->t_tx; }

static uint32_t status(struct xi2c_model *m)
{
    return get(m, STATUS) | (m->nack ? S_NACK : 0u) | (m->busy ? S_BUSBUSY : 0u) |
           (now_ns(m) < m->scl_until_ns || !scl_free(m) ? S_SCLLOW : 0u) | (m->cmd != 0u ? S_ACTIVE : 0u) |
           (m->t_read ? S_T_READ : 0u) | (m->t_addr ? S_T_ADDR : 0u) | m->t_info | (m->t_rx ? S_T_RX : 0u) | (m->t_tx ? S_T_TX : 0u);
}

static void update_irq(struct xi2c_model *m)
{
    uint32_t ctrl = get(m, CTRL), st = status(m);

    m->env->irq_set(m->env->host, m->line, (ctrl & CTRL_EN) != 0u &&
                    (((ctrl & CTRL_IE) && (st & S_W1C)) || ((ctrl & CTRL_TIE) && (st & (S_T_ADDR | S_T_RX | S_T_TX)))));
    m->wake = (ctrl & CTRL_EN) && (ctrl & CTRL_WAKE) && m->t_addr;
}

/* ---- the engine -----------------------------------------------------------------------------------------
 * 명령 처리 엔진 */
uint32_t xi2c_model_scl_ns(const struct xi2c_model *m)
{
    return (uint32_t)(4000000000ull * (get(m, CLKDIV) + 1u) / m->clk_hz);
}

static void select_target(struct xi2c_model *m, uint8_t byte)
{
    uint32_t i;

    m->selected = NULL;
    for (i = 0; i < 4u; i++)
        if (m->target[i] != NULL && m->target[i]->start(m->target[i], byte >> 1, byte & 1) && m->selected == NULL)
            m->selected = m->target[i];
}

static void stop_condition(struct xi2c_model *m)
{
    uint32_t i;

    note(m, "P");
    m->stops++;
    m->owner = FREE;
    m->busy = 0;
    m->selected = NULL;
    m->aborted = 0;
    m->last_acked = 0;
    for (i = 0; i < 4u; i++)
        if (m->target[i] != NULL)
            m->target[i]->stop(m->target[i]);
}

/* A command that is not started is not completed either: the driver sees a time-out.
 * 시작하지 않은 명령은 완료되지도 않으므로 드라이버에 타임아웃이 발생한다. */
static void command(struct xi2c_model *m, uint32_t v)
{
    uint32_t what = v & ~C_NACK, bits = 9, target_us = 0;

    if ((what & (what - 1u)) != 0u || what == 0u || ((v & C_NACK) && what != C_READ)) {
        bad(m, "xi2c: CMD needs exactly one command", v);
        return;
    }
    if (!(get(m, CTRL) & CTRL_EN)) {
        bad(m, "xi2c: CMD while the IP is off", v);
        return;
    }
    if (what == C_ABORT) {
        if (m->cmd != 0u) {
            m->cmd = 0;
            m->aborted = 1;
        }
        m->aborts++;
        note(m, "!");
        return;
    }
    if (m->cmd != 0u) {
        bad(m, "xi2c: CMD while a command is ACTIVE", v);
        return;
    }
    if (get(m, STATUS) & (S_DONE | S_ARB))
        bad(m, "xi2c: CMD before the end of the last one was taken", v);
    if (m->last_acked && !m->aborted && (what == C_START || what == C_STOP))
        bad(m, "xi2c: START or STOP behind a byte answered with ACK: the target still drives SDA", v);
    m->nack = 0;
    switch (what) {
    case C_START:
        if (m->owner == OTHER && !m->seen_busy && !m->aborted) {    /* it was quicker than our look at the bus
             * 버스를 확인하기 전에 끝났다. */
            note(m, "A");
            flag(m, S_ARB);
            return;
        }
        if (m->owner == OTHER || (m->busy && m->owner != US) || m->aborted) {
            bad(m, "xi2c: START on a busy bus", v);
            return;
        }
        bits = 10;
        if (m->owner == FREE)
            m->bytes = 0;
        note(m, m->owner == US ? "R" : "S");
        m->owner = US;
        m->busy = 1;
        m->starts++;
        m->last_acked = 0;
        break;
    case C_WRITE:
    case C_READ:
        if (m->owner != US || m->aborted || m->selected == NULL || m->reading != (what == C_READ)) {
            bad(m, "xi2c: a data byte without a target that waits for it", v);
            return;
        }
        break;
    case C_STOP:
        if (m->owner == OTHER) {
            bad(m, "xi2c: STOP on the bus of another controller", v);
            return;
        }
        bits = 1;
        m->stop_us = m->env->now_us(m->env->host);
        break;
    default:
        bits = 10;
        break;
    }
    if (what == C_START || what == C_WRITE || what == C_READ) {
        if (m->hold_at != 0u && m->bytes + 1u == m->hold_at) {
            xi2c_model_hold_scl(m, m->hold_us);
            m->hold_at = 0;
        }
        if (m->selected != NULL && what != C_START)
            target_us = m->selected->stretch_us;
    }
    m->cmd = v;
    m->done_ns = now_ns(m) + (uint64_t)bits * xi2c_model_scl_ns(m) + 1000ull * target_us;
}

/* The running command ends when its time has come and nobody holds SCL.
 * 처리 시간이 끝나고 아무도 SCL을 잡고 있지 않으면 실행 중인 명령이 끝난다. */
static void engine(struct xi2c_model *m)
{
    uint32_t v = m->cmd;
    uint8_t byte;
    int ack;

    if (v == 0u || m->regs.mode != KW_REGFILE_LIVE || now_ns(m) < m->done_ns || now_ns(m) < m->scl_until_ns)
        return;
    m->cmd = 0;
    if (v & (C_START | C_WRITE | C_READ)) {
        m->bytes++;
        if ((m->arb_at != 0u && m->bytes == m->arb_at) || (m->sda_pulses != 0u && !(v & C_READ))) {
            m->arb_at = 0;
            m->owner = m->sda_pulses != 0u ? FREE : OTHER;
            m->selected = NULL;
            note(m, "A");
            flag(m, S_ARB);
            return;
        }
    }
    if (v & C_READ) {
        ack = !(v & C_NACK);
        byte = m->selected->read(m->selected);
        kw_regfile_set(&m->regs, DATA, byte);
        note_byte(m, byte, ack);
        m->last_acked = (uint8_t)ack;
    } else if (v & (C_START | C_WRITE)) {
        byte = (uint8_t)get(m, DATA);
        if (v & C_START) {
            select_target(m, byte);
            m->reading = byte & 1u;
            ack = m->selected != NULL;
        } else {
            ack = m->selected->write(m->selected, byte);
        }
        note_byte(m, byte, ack);
        m->nack = !ack;
        if (!ack)
            m->selected = NULL;             /* nobody waits for more / 더 기다리는 쪽이 없다. */
    } else {
        if (v & C_RECOVER) {
            note(m, "C");
            if (m->sda_pulses != ~0u)
                m->sda_pulses -= m->sda_pulses < 9u ? m->sda_pulses : 9u;
        }
        if (m->sda_pulses == 0u)            /* else SDA cannot rise: no STOP comes out
                                             * 그렇지 않으면 SDA가 올라가지 못해 STOP이 나오지 않는다. */
            stop_condition(m);
    }
    flag(m, S_DONE);
}

/* ---- the other controller --------------------------------------------------------------------------------------
 * 다른 컨트롤러 */
static void other_done(struct xi2c_model *m, int result)
{
    m->ext_result = result;
    __atomic_store_n(&m->ext, XI2C_EXT_NONE, __ATOMIC_RELEASE);
}

/* The exchange with us is over because of `cause`.
 * cause 때문에 이쪽과의 통신이 끝났다. */
static void end_exchange(struct xi2c_model *m, uint32_t cause)
{
    if (m->matched) {
        if (get(m, STATUS) & S_T_ENDS)
            bad(m, "test: the end before was not taken yet", cause);
        flag(m, cause);
        m->t_info = m->t_loaded ? S_T_DROP : 0u;
    }
    m->matched = m->t_loaded = m->t_addr = m->t_rx = m->t_tx = 0;
}

/* START of the other controller: which own address is it?
 * 다른 컨트롤러의 START가 자체 주소 중 어느 주소를 가리키는지 확인한다. */
static void match(struct xi2c_model *m, uint32_t addr, uint32_t read, uint32_t repeated)
{
    uint32_t i, own;

    if (!(get(m, CTRL) & CTRL_EN) || !(get(m, CTRL) & CTRL_TGT_EN))
        return;
    for (i = 0; i < 4u; i++) {
        own = get(m, OWN + 4u * i);
        if ((own & OWN_ON) && (((own ^ addr) & 0x7Fu & ~(own >> 8)) == 0u || (addr == 0u && !read && (own & OWN_GC))))
            break;
    }
    if (i == 4u)
        return;
    m->matched = m->t_addr = 1;
    m->t_read = (uint8_t)read;
    m->t_info = (m->t_info & S_T_DROP) | (repeated ? S_T_RSA : 0u) | (addr == 0u ? S_T_GC : 0u) | i << 20 | addr << 24;
}

/* The IP has let the clock go: the command of the other controller goes on. Returns 1 when it is done.
 * IP가 클록을 놓아서 다른 컨트롤러의 명령이 계속 진행된다. 완료되면 1을 반환한다. */
static int answered(struct xi2c_model *m, uint32_t what)
{
    if (what == XI2C_EXT_START && m->ext_begun == 1u) {
        m->ext_result = m->t_ack || m->auto_ack;
        if (!m->ext_result)
            m->matched = 0;                             /* not our exchange, so no end is reported
                                                         * 이쪽과의 통신이 아니므로 종료를 보고하지 않는다. */
        else if (m->t_read) {
            m->t_tx = 1;                                /* the first byte is fetched before the clock goes on
                                                         * 클록을 다시 진행하기 전에 첫 바이트를 가져온다. */
            m->ext_begun = 2;
            return 0;
        }
    } else if (what == XI2C_EXT_WRITE) {
        m->ext_result = m->t_ack;
    }
    return 1;                                           /* START of a read, READ: the result is there already
                                                         * 읽기용 START와 READ는 이미 결과가 나와 있다. */
}

static void other(struct xi2c_model *m)
{
    uint32_t what = __atomic_load_n(&m->ext, __ATOMIC_ACQUIRE);

    if (what == XI2C_EXT_NONE || m->regs.mode != KW_REGFILE_LIVE)
        return;
    if (what == XI2C_EXT_ERROR) {
        end_exchange(m, S_T_ERR);
        m->owner = FREE;
        m->busy = 0;
        other_done(m, 0);
        return;
    }
    if (!scl_free(m)) {
        if (m->late_us != 0u && now_ns(m) - m->ext_ns >= 1000ull * m->late_us) {     /* it has gone on without an answer
             * 응답 없이 계속 진행했다. */
            end_exchange(m, S_T_ERR);
            m->owner = FREE;
            m->busy = 0;
            other_done(m, 0);
        }
        return;
    }
    if (m->ext_begun) {
        if (answered(m, what))
            other_done(m, m->ext_result);
        return;
    }
    m->ext_ns = now_ns(m);
    switch (what) {
    case XI2C_EXT_START:
        if (m->owner == US && (m->cmd & C_START) && m->bytes == 0u) {     /* both send an address: the IP loses
             * 양쪽이 모두 주소를 보내 IP가 중재에서 진다. */
            m->cmd = 0;
            m->nack = 0;
            note(m, "A");
            flag(m, S_ARB);
        } else if (m->owner == US || (m->busy && m->owner != OTHER)) {
            return;                                     /* it waits for a free bus / 버스가 빌 때까지 기다린다. */
        }
        {
            uint32_t repeated = m->matched || m->owner == OTHER;

            end_exchange(m, S_T_RS);
            m->owner = OTHER;
            m->busy = 1;
            match(m, m->ext_arg >> 1, m->ext_arg & 1u, repeated);
        }
        if (m->matched) {
            m->ext_begun = 1;
            return;
        }
        break;
    case XI2C_EXT_WRITE:
        if (m->matched && !m->t_read) {
            kw_regfile_set(&m->regs, TDATA, m->ext_arg);
            m->t_rx = 1;
            m->ext_begun = 1;
            return;
        }
        break;
    case XI2C_EXT_READ:
        if (m->matched && m->t_read) {
            if (!m->t_loaded)
                bad(m, "xi2c: no byte to send", 0);
            m->t_loaded = 0;
            m->ext_result = (int)get(m, TDATA);
            if (m->ext_arg != 0u || m->prefetch) {
                m->t_tx = 1;
                m->ext_begun = 1;
                return;
            }
            other_done(m, m->ext_result);
            return;
        }
        other_done(m, 0xFF);
        return;
    default:
        end_exchange(m, S_T_STOP);
        m->owner = FREE;
        m->busy = 0;
        break;
    }
    other_done(m, 0);
}

/* ---- registers -----------------------------------------------------------------------------------------------------
 * 레지스터 */
static void off(struct xi2c_model *m)
{
    m->cmd = 0;
    m->aborted = 0;
    m->nack = m->matched = m->t_read = m->t_addr = m->t_rx = m->t_tx = m->t_loaded = 0;
    m->t_info = 0;
    kw_regfile_set(&m->regs, STATUS, 0u);
    if (m->owner == US) {
        m->owner = FREE;                    /* both lines rise: the bus takes it for a STOP
                                             * 두 라인이 모두 올라가면 버스는 이를 STOP으로 본다. */
        m->busy = 0;
        m->last_acked = 0;
    }
}

static void on_write(struct kw_regfile *f, uint32_t at, uint32_t old, uint32_t v)
{
    struct xi2c_model *m = f->owner;

    (void)old;
    if (at == CTRL && !(v & CTRL_EN)) {
        if (m->cmd != 0u)
            bad(m, "xi2c: switched off while a command is ACTIVE", v);
        off(m);
    } else if ((at == CLKDIV || at == DATA) && m->cmd != 0u) {
        bad(m, "xi2c: register written while a command is ACTIVE", at);
    } else if (at == CMD) {
        command(m, v);
    } else if (at == STATUS && (v & S_T_ENDS) && !(get(m, STATUS) & S_T_ENDS)) {
        m->t_info &= ~S_T_DROP;
    } else if (at == TDATA) {
        if (!m->t_tx && (get(m, STATUS) & S_T_ERR))
            return;                 /* the error has come between the look of the driver at STATUS and its answer
                                     * 드라이버가 STATUS를 읽은 뒤 응답하기 전에 오류가 발생했다. */
        if (!m->t_tx)
            bad(m, "xi2c: TDATA written although no byte is needed", v);
        m->t_tx = 0;
        m->t_loaded = 1;
    } else if (at == TACK) {
        if (!m->t_addr && !m->t_rx && (get(m, STATUS) & S_T_ERR))
            return;                 /* as above / 위와 같다. */
        if (!m->t_addr && !m->t_rx)
            bad(m, "xi2c: TACK without an address or a byte", v);
        m->t_addr = m->t_rx = 0;
        m->t_info &= S_T_DROP;
        m->t_ack = !(v & 1u);
    }
}

static uint32_t on_read(struct kw_regfile *f, uint32_t at, uint32_t val)
{
    struct xi2c_model *m = f->owner;

    if (at == STATUS) {
        m->seen_busy = m->busy;
        return status(m);
    }
    if (at == DATA && m->cmd != 0u)
        bad(m, "xi2c: DATA read while a command is ACTIVE", at);
    return val;
}

static uint32_t rd(void *model, uint32_t at, uint32_t width)
{
    struct xi2c_model *m = model;

    engine(m);
    other(m);
    return kw_regfile_read(&m->regs, at, width);
}

static void refresh(struct xi2c_model *m)
{
    if (m->regs.mode == KW_REGFILE_LIVE)
        update_irq(m);
}

static void wr(void *model, uint32_t at, uint32_t width, uint32_t v)
{
    struct xi2c_model *m = model;

    engine(m);
    other(m);
    kw_regfile_write(&m->regs, at, width, v);
    refresh(m);
}

static void tick(void *model)
{
    struct xi2c_model *m = model;

    engine(m);
    other(m);
    refresh(m);
}

/* ---- the test ------------------------------------------------------------------------------------------------------------
 * 테스트 */
const char *xi2c_model_log(const struct xi2c_model *m) { return m->log; }
void xi2c_model_log_clear(struct xi2c_model *m) { m->log_len = 0; m->log[0] = '\0'; }

void xi2c_model_lose_at(struct xi2c_model *m, uint32_t byte) { m->arb_at = byte + 1u; }

void xi2c_model_hold_at(struct xi2c_model *m, uint32_t byte, uint32_t us)
{
    m->hold_us = us;
    m->hold_at = byte + 1u;
}

void xi2c_model_hold_scl(struct xi2c_model *m, uint32_t us)
{
    m->scl_until_ns = us == ~0u ? EVER : us == 0u ? 0u : now_ns(m) + 1000ull * us;
}

void xi2c_model_hold_sda(struct xi2c_model *m, uint32_t pulses)
{
    m->sda_pulses = pulses;
    m->busy = pulses != 0u;                 /* SDA falls while SCL is high: a START for whoever listens
                                             * SCL이 High일 때 SDA가 내려가면 수신하는 쪽은 START로 인식한다. */
}

void xi2c_model_bus_busy(struct xi2c_model *m, int busy)
{
    m->busy = busy != 0;
    m->owner = busy ? OTHER : FREE;
}

void xi2c_model_ext_begin(struct xi2c_model *m, enum xi2c_model_ext what, uint32_t arg)
{
    m->ext_arg = arg;
    m->ext_begun = 0;
    __atomic_store_n(&m->ext, (uint32_t)what, __ATOMIC_RELEASE);
}

int xi2c_model_ext_done(const struct xi2c_model *m, int *result)
{
    if (__atomic_load_n(&m->ext, __ATOMIC_ACQUIRE) != XI2C_EXT_NONE)
        return 0;
    *result = m->ext_result;
    return 1;
}

void xi2c_model_kill(void *model)
{
    struct xi2c_model *m = model;

    m->regs.mode = KW_REGFILE_DEAD;
    m->env->irq_set(m->env->host, m->line, 0);
}

void xi2c_model_freeze(void *model) { ((struct xi2c_model *)model)->regs.mode = KW_REGFILE_FROZEN; }

void xi2c_model_attach(struct xi2c_model *m, struct i2c_target *t)
{
    uint32_t i;

    for (i = 0; i < 4u; i++)
        if (m->target[i] == NULL) {
            m->target[i] = t;
            return;
        }
    bad(m, "test: more than four targets", 0);
}

void xi2c_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xi2c_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    m->clk_hz = cfg->param[0];
    m->target[0] = cfg->link[0];
    m->target[1] = cfg->link[1];
    kw_regfile_init(&m->regs, xi2c_defs, 11, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops xi2c_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xi2c_model_desc = { "xi2c", sizeof(struct xi2c_model), &xi2c_model_ops, xi2c_model_init };
