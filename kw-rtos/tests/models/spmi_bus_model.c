/* Behavioural model of an SPMI bus, see spmi_bus_model.h. It decodes the command byte by itself and shares nothing with the
 * encoder of the class header.
 * SPMI 버스의 동작 모델이다. spmi_bus_model.h를 참고한다. 명령 바이트를 직접 해석하며 클래스 헤더의 인코더와 코드를 공유하지
 * 않는다. */
#include <string.h>
#include "spmi_bus_model.h"

enum kind { WRITE, READ, COMMAND, UNKNOWN };
struct decoded {
    enum kind kind;
    uint32_t len;                       /* data bytes / 데이터 바이트 수 */
    uint32_t addr_frames;
    uint32_t addr, limit;               /* first register, first address that this form cannot reach
                                         * 첫 레지스터와 이 형식으로 접근할 수 없는 첫 주소 */
};

static struct decoded decode(const struct spmi_seq *q)
{
    uint8_t c = q->cmd;

    if (c >= 0x80u) return (struct decoded){ WRITE, 1, 0, 0, 1 };
    if (c >= 0x60u) return (struct decoded){ READ,  1, 0, c - 0x60u, 0x20u };
    if (c >= 0x40u) return (struct decoded){ WRITE, 1, 0, c - 0x40u, 0x20u };
    if (c >= 0x38u) return (struct decoded){ READ,  c - 0x38u + 1u, 2, q->addr, 0x10000u };
    if (c >= 0x30u) return (struct decoded){ WRITE, c - 0x30u + 1u, 2, q->addr, 0x10000u };
    if (c >= 0x20u) return (struct decoded){ READ,  c - 0x20u + 1u, 1, q->addr, 0x100u };
    if (c >= 0x14u) return (struct decoded){ UNKNOWN, 0, 0, 0, 0 };
    if (c >= 0x10u) return (struct decoded){ COMMAND, 0, 0, 0, 0 };
    return (struct decoded){ WRITE, c + 1u, 1, q->addr, 0x100u };
}

uint32_t spmi_bus_model_frames(uint8_t cmd)
{
    struct decoded d = decode(&(const struct spmi_seq){ .cmd = cmd });

    return 1u + d.addr_frames + (cmd >= 0x80u ? 0u : d.len);
}

/* ---- registers of a slave ---------------------------------------------------------------------------------
 * 슬레이브의 레지스터 */
static int find(const struct spmi_slave *s, uint16_t addr)
{
    uint32_t i;

    for (i = 0; i < s->ncells; i++)
        if (s->cell[i].addr == addr)
            return (int)i;
    return -1;
}

uint8_t spmi_slave_reg(const struct spmi_slave *s, uint16_t addr)
{
    int i = find(s, addr);

    return i < 0 ? 0u : s->cell[i].val;
}

void spmi_slave_define(struct spmi_slave *s, uint16_t addr, uint8_t reset, uint8_t ro)
{
    int i = find(s, addr);

    if (i < 0) {
        if (s->ncells == SPMI_CELLS)
            return;
        i = (int)s->ncells++;
    }
    s->cell[i].addr = addr;
    s->cell[i].val = s->cell[i].reset = reset;
    s->cell[i].ro = ro;
}

static void put(struct spmi_bus_model *b, struct spmi_slave *s, uint16_t addr, uint8_t v)
{
    int i = find(s, addr);

    if (i < 0) {
        if (s->ncells == SPMI_CELLS) {
            b->env->violation(b->env->host, "test: the slave has too few cells", addr, s->id);
            return;
        }
        spmi_slave_define(s, addr, 0, 0);
        i = find(s, addr);
    }
    s->cell[i].val = (uint8_t)((s->cell[i].val & s->cell[i].ro) | (v & ~s->cell[i].ro));
}

/* ---- one sequence --------------------------------------------------------------------------------------------
 * 시퀀스 하나 */
/* 1: the slave has done what was asked.
 * 1이면 슬레이브가 요청한 작업을 처리했다. */
static int serve(struct spmi_bus_model *b, struct spmi_slave *s, const struct spmi_seq *q, const struct decoded *d,
                 struct spmi_answer *a)
{
    uint32_t i;

    if (d->kind == COMMAND) {
        if (q->cmd == 0x10u)
            for (i = 0; i < s->ncells; i++)
                s->cell[i].val = s->cell[i].reset;
        s->power = q->cmd == 0x11u ? SPMI_SLEEP : q->cmd == 0x12u ? SPMI_SHUTDOWN : SPMI_ACTIVE;
    } else if (d->kind == READ) {
        for (i = 0; i < d->len; i++)
            a->in[i] = spmi_slave_reg(s, (uint16_t)(d->addr + i));
    } else {
        if (s->rejects)
            return 0;
        if (q->cmd >= 0x80u)
            put(b, s, 0, q->cmd & 0x7Fu);
        else
            for (i = 0; i < d->len; i++)
                put(b, s, (uint16_t)(d->addr + i), q->out[i]);
    }
    return 1;
}

void spmi_bus_model_run(struct spmi_bus_model *b, const struct spmi_seq *q, struct spmi_answer *a)
{
    struct decoded d = decode(q);
    struct spmi_trace *t = &b->trace[b->count++ % SPMI_TRACE];
    uint32_t i, answered = 0, errors = 0;
    uint32_t bad_frame = b->parity_after != 0u ? 0u : b->parity_at;

    if (b->parity_after != 0u)
        b->parity_after--;
    else
        b->parity_at = 0;
    memset(a, 0, sizeof *a);
    if (d.kind == UNKNOWN)
        b->env->violation(b->env->host, "spmi: reserved command", q->cmd, q->id);
    else if (d.kind != COMMAND && d.addr + d.len > d.limit)
        b->env->violation(b->env->host, "spmi: the burst leaves the address range of its command", d.addr, d.len);
    else if (d.kind == READ && q->group)
        b->env->violation(b->env->host, "spmi: read from a group", q->cmd, q->id);
    else
        for (i = 0; i < SPMI_SLAVES; i++) {
            struct spmi_slave *s = &b->slave[i];
            int ok;

            if (!s->present || !(q->group ? (s->groups >> q->id) & 1u : s->id == q->id) ||
                (s->power == SPMI_SHUTDOWN && q->cmd != 0x13u))
                continue;
            /* In a read the data frames come from the slave: an error in one of them is seen by the controller.
             * 읽기의 데이터 프레임은 슬레이브가 보낸다. 프레임 하나에 오류가 나도 컨트롤러가 감지한다. */
            if (bad_frame != 0u && (d.kind != READ || bad_frame <= 1u + d.addr_frames))
                ok = 0;
            else
                ok = serve(b, s, q, &d, a);
            if (!s->v1 || d.kind == READ) {
                answered += (uint32_t)ok;
                errors += (uint32_t)!ok;
            }
        }
    if (d.kind == READ)
        a->read_error = answered == 0u || bad_frame > 1u + d.addr_frames;
    else
        a->ack = q->group ? errors != 0u : answered != 0u && errors == 0u;
    *t = (struct spmi_trace){ .cmd = q->cmd, .id = q->id, .group = q->group, .len = (uint8_t)d.len, .addr = (uint16_t)d.addr,
                              .ok = d.kind == READ ? !a->read_error : a->ack };
    memcpy(t->data, d.kind == READ ? a->in : q->out, 16);
}

/* ---- the test --------------------------------------------------------------------------------------------------
 * 테스트 */
struct spmi_slave *spmi_bus_model_add(struct spmi_bus_model *b, uint8_t id, int v1, uint16_t groups)
{
    uint32_t i = 0;

    while (i < SPMI_SLAVES - 1u && b->slave[i].present)
        i++;
    b->slave[i] = (struct spmi_slave){ .present = 1, .id = id, .v1 = v1 != 0, .groups = groups };
    return &b->slave[i];
}

void spmi_bus_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct spmi_bus_model *b = model;

    (void)cfg;
    memset(b, 0, sizeof *b);
    b->env = env;
}

const struct kw_sim_model_desc spmi_bus_model_desc = {
    "spmi_bus", sizeof(struct spmi_bus_model), NULL, spmi_bus_model_init
};
