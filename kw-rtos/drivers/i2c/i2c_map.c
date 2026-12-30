/* Class "i2c", frames for the target role: see kw/drivers/i2c_map.h. Everything here stands on the public calls of the
 * target role.
 *
 * Locks: bus.irq_lock guards a port; the handler of the target role has it when it comes here. Behind it, with more than
 * one core, comes map_lock, which every function of a command runs under: a unit may serve two controllers, and a thread
 * copies a value in one piece. The list of the ports has a lock of its own, outside of both.
 * "i2c" 클래스의 타깃 역할용 프레임은 kw/drivers/i2c_map.h를 참조한다. 여기서는 타깃 역할의 공개 호출만 사용한다.
 * bus.irq_lock이 포트를 보호하며 타깃 핸들러는 이 잠금을 잡고 진입한다. 코어가 여러 개면 이어서 map_lock을 잡고 각 명령 함수를
 * 실행한다. 한 유닛이 컨트롤러 두 개를 담당할 수 있고 스레드도 값을 한 번에 복사해야 한다. 포트 목록의 잠금은 두 잠금 바깥에서
 * 따로 잡는다. */
#include <kw/drivers/i2c_map.h>
#include <kw/kw_export.h>
#include <kw/kw_work.h>
#include <string.h>

#if KW_CFG_I2C_MAP
/* kw_i2c_frame.ph: the part that the next byte belongs to, or the point that is due. The order counts.
 * kw_i2c_frame.ph는 다음 바이트가 속한 부분 또는 처리할 시점을 나타낸다. 순서가 중요하다. */
enum {
    PH_SUB, PH_LEN, PH_PARA, PH_DATA,
    PH_FULL,        /* no byte may come / 바이트가 들어오면 안 된다. */
    PH_ASK,         /* a read: KW_I2C_AT_READ is due / 읽기에서 KW_I2C_AT_READ를 처리할 차례다. */
    PH_RULE,        /* a read: the rule answers if the function has not
                     * 읽기에서 함수가 응답하지 않았으면 규칙에 따라 응답한다. */
    PH_READ,        /* the answer goes out / 응답을 내보낸다. */
    PH_DEAD         /* no frame, or a refused one / 프레임이 없거나 거부되었다. */
};
/* kw_i2c_frame.fl
 * kw_i2c_frame.fl 플래그 */
#define FL_RECV 0x01u               /* DATA goes to f->io / DATA를 f->io로 보낸다. */
#define FL_READ 0x02u               /* the present exchange is a read / 현재 교환은 읽기다. */
#define FL_OVER 0x04u               /* f->b is full / f->b가 가득 찼다. */
/* kw_i2c_port.held
 * kw_i2c_port.held 상태 */
#define HELD_STEP 1u                /* the points that are due follow / 이어서 처리할 시점들 */
#define HELD_TX   2u                /* the next piece of an answer is asked for / 다음 응답 조각을 요청한다. */
/* kw_i2c_port.late
 * kw_i2c_port.late 상태 */
#define LATE_SET  1u
#define LATE_RECV 2u
#define LATE_SEND 4u

static kw_spinlock_t map_lock;
#if KW_CFG_NUM_CORES > 1
#define MAP_LOCK()     uint32_t mkey_ = kw_spin_lock(&map_lock)
#define MAP_UNLOCK()   kw_spin_unlock(&map_lock, mkey_)
#define ME()           (kw_core_id() + 1u)
#else                               /* the handler runs with interrupts masked: nobody else can be here
                                     * 핸들러가 인터럽트를 막고 실행하므로 다른 쪽에서 여기로 들어올 수 없다. */
#define MAP_LOCK()     (void)0
#define MAP_UNLOCK()   (void)0
#define ME()           1u
#endif

static struct kw_i2c_bus *bus_of(const struct kw_i2c_port *p) { return p->bus->data; }

/* ---- functions and failures ------------------------------------------------------------------------------------------
 * 함수와 실패 처리 */
static int run(struct kw_i2c_frame *f, uint32_t ev)
{
    int r;

    f->port->in = (uint8_t)ME();
    r = f->cmd->fn(f, ev);
    f->port->in = 0;
    return r;
}

/* At the point ev, if the command has asked for it.
 * 명령이 요청한 경우 ev 시점에 호출한다. */
static int point(struct kw_i2c_frame *f, uint32_t ev) { return (f->cmd->at & ev) ? run(f, ev) : KW_I2C_T_ACK; }

static void count(struct kw_i2c_port *p, uint32_t why)
{
    if (p->stat[why] != 0xFFFFu)
        p->stat[why]++;
}

static int fail(struct kw_i2c_port *p, uint32_t why)
{
    count(p, why);
    if ((why == KW_I2C_FAIL_REFUSED || why == KW_I2C_FAIL_ABORT) && !(p->f.fl & FL_READ) &&
        p->f.n == 1u + p->f.s && p->f.got == 0u)
        p->last_cmd = NULL;                                 /* its SUB was refused: no read alone may get past that
                                                             * SUB가 거부되었으므로 읽기만 따로 보내도 통과시키면 안 된다. */
    p->pend = 0;
    p->f.why = (uint8_t)why;
    p->f.ph = PH_DEAD;
    if (p->f.cmd != NULL)
        (void)point(&p->f, KW_I2C_AT_ERR);
    return KW_I2C_T_NACK;
}

/* ---- who has the frame -----------------------------------------------------------------------------------------------
 * 프레임 담당자 */
static const struct kw_i2c_cmd *lookup(const struct kw_i2c_unit *u, uint32_t sub)
{
    uint32_t lo = 0, hi = u->n;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        const struct kw_i2c_cmd *c = &u->cmds[mid];

        if (sub < c->sub)
            hi = mid;
        else if (sub - c->sub > c->span)
            lo = mid + 1u;
        else
            return c;
    }
    return u->any;
}

/* The frame is for command c of u, until its function says something else.
 * 함수가 달리 지정할 때까지 이 프레임은 u의 명령 c가 맡는다. */
static void claim(struct kw_i2c_frame *f, struct kw_i2c_use *u, const struct kw_i2c_cmd *c, uint32_t sub)
{
    f->port->use = u;
    f->cmd = c;
    f->arg = u->arg;
    f->sub = sub;
    f->idx = (uint16_t)(sub - c->sub);
    f->d = ((c->flags & KW_I2C_C_RUN) ? c->span + 1u - f->idx : c->data) + ((c->flags & KW_I2C_C_PEC) ? 1u : 0u);
    f->io = NULL;                                           /* what a function wanted that has passed the frame on
                                                             * 프레임을 넘긴 함수가 요청한 내용 */
    f->ion = 0;
    f->fl &= (uint8_t)~FL_RECV;
}

#define R_NOBODY 3                  /* route(): no unit claims it / route()에서 어느 유닛도 맡지 않았다. */
#define R_MORE   4                  /* one with a longer SUB may: f->s / SUB가 더 긴 유닛이 맡을 수 있다. f->s 참조. */
/* A SUB of k bytes is in: asks the units. A result of the function that claims it, or R_*.
 * k바이트의 SUB를 받아 유닛들에 묻는다. 담당 함수의 결과 또는 R_*를 반환한다. */
static int route(struct kw_i2c_port *p, uint32_t k)
{
    struct kw_i2c_frame *f = &p->f;
    uint32_t next = 0xFF, i, sub;
    struct kw_i2c_use *u;

    for (u = p->uses; u != NULL; u = u->next) {
        const struct kw_i2c_unit *t = u->unit;
        const struct kw_i2c_cmd *c;
        int r;

        if (t->sub_len != k) {
            if (t->sub_len > k && t->sub_len < next)
                next = t->sub_len;
            continue;
        }
        for (i = 0, sub = 0; i < k; i++)
            sub = (t->flags & KW_I2C_U_SUB_LE) ? sub | (uint32_t)f->b[1u + i] << (8u * i) : sub << 8 | f->b[1u + i];
        c = lookup(t, sub);
        if (c == NULL)
            continue;
        claim(f, u, c, sub);
        f->s = (uint8_t)k;
        f->l = c->len;
        f->p = c->para;
        r = point(f, KW_I2C_AT_SUB);
        if (r != KW_I2C_F_PASS)
            return r <= 0 || r == KW_I2C_T_HOLD ? r : KW_I2C_T_NACK;
    }
    p->use = NULL;
    f->cmd = NULL;
    if (next == 0xFFu)
        return R_NOBODY;
    f->s = (uint8_t)next;
    return R_MORE;
}

/* ---- the rules -------------------------------------------------------------------------------------------------------
 * 규칙 */
/* Memory of the item that SUB names, and in *n the bytes that it has at most.
 * SUB가 지정한 항목의 메모리와 최대 바이트 수(*n) */
static uint8_t *item(const struct kw_i2c_frame *f, uint32_t *n)
{
    const struct kw_i2c_cmd *c = f->cmd;
    uint32_t most = (c->flags & KW_I2C_C_RUN) ? c->span + 1u - f->idx : c->data;

    if (*n > most)
        *n = most;
    return (uint8_t *)c->mem + ((c->flags & KW_I2C_C_RUN) ? f->idx : (uint32_t)f->idx * c->data);
}

static uint32_t pec_bytes(const struct kw_i2c_frame *f) { return (f->cmd->flags & KW_I2C_C_PEC) ? 1u : 0u; }

/* DATA into its memory.
 * DATA를 해당 메모리에 넣는다. */
static void store(const struct kw_i2c_frame *f)
{
    uint32_t n = f->got - (f->got != 0u ? pec_bytes(f) : 0u);
    uint8_t *mem;

    if (f->cmd->mem != NULL && n != 0u && !(f->fl & FL_RECV)) {
        mem = item(f, &n);
        memcpy(mem, kw_i2c_frame_data(f), n);
    }
}

/* DATA is complete. 0: its PEC is wrong.
 * DATA를 다 받았다. 0이면 PEC가 잘못되었다. */
static int checked(const struct kw_i2c_frame *f)
{
    return pec_bytes(f) == 0u || (!(f->fl & FL_RECV) && kw_i2c_pec(0u, f->b, f->n) == 0u);
}

/* The answer of the rule, in the room behind the frame.
 * 프레임 뒤 공간에 규칙에 따른 응답을 둔다. */
static int rule(struct kw_i2c_port *p)
{
    struct kw_i2c_frame *f = &p->f;
    uint32_t pec = pec_bytes(f), n = f->d > pec ? f->d - pec : 0u, head = (f->cmd->flags & KW_I2C_C_RCOUNT) ? 1u : 0u;
    uint8_t *to = kw_i2c_frame_room(f), *mem = item(f, &n);

    if (f->n + head + n + pec > f->cap)
        return 0;
    if (head)
        to[0] = (uint8_t)n;
    memcpy(to + head, mem, n);
    n += head;
    if (pec)
        to[n] = kw_i2c_pec(0u, f->b, f->n + n);
    f->io = to;
    f->ion = (uint16_t)(n + pec);
    return 1;
}

/* ---- through the frame -----------------------------------------------------------------------------------------------
 * 프레임 처리 */
/* The next block of the write part: up to k bytes, of which f->b or the room of the function takes what fits.
 * 쓰기 부분의 다음 블록은 최대 k바이트다. f->b나 함수가 제공한 공간에 들어가는 만큼 받는다. */
static int want(struct kw_i2c_frame *f, uint8_t **buf, uint16_t *len, uint32_t k)
{
    uint32_t room = f->cap - f->n;

    *buf = f->b + f->n;
    if (f->ph == PH_DATA && (f->fl & FL_RECV)) {
        room = f->ion;
        *buf = f->io;
    }
    if (room == 0u) {               /* the next byte is refused, if there is one / 다음 바이트가 있으면 거부한다. */
        f->fl |= FL_OVER;
        *buf = &f->byte;
        room = 1;
    }
    if (k > room)
        k = room;
    if (f->ph != PH_SUB && (f->cmd->at & KW_I2C_AT_BYTE))
        k = 1;
    *len = (uint16_t)k;
    return KW_I2C_T_ACK;
}

/* Goes on from where the frame is through every point that is due and says what the next block is. r: result of the call
 * that was before. may_hold: 0 inside a reply.
 * 프레임의 현재 위치에서 처리할 시점을 모두 거쳐 다음 블록을 알려 준다. r은 직전 호출의 결과다. 응답 안에서는 may_hold가
 * 0이다. */
static int step(struct kw_i2c_port *p, int r, uint8_t **buf, uint16_t *len, int may_hold)
{
    struct kw_i2c_frame *f = &p->f;
    const struct kw_i2c_cmd *c;
    uint32_t have, end, why = KW_I2C_FAIL_REFUSED;

    while (r == KW_I2C_T_ACK) {
        c = f->cmd;
        have = f->n - 1u;                                   /* bytes behind DEV+W, while no DATA is there
                                                             * 아직 DATA가 없을 때 DEV+W 뒤로 들어온 바이트 수 */
        switch (f->ph) {
        case PH_SUB:
            if (have < f->s)
                return want(f, buf, len, f->s - have);
            r = route(p, have);
            if (r == R_MORE) {
                r = KW_I2C_T_ACK;
                continue;
            }
            p->last = p->use;
            p->last_cmd = f->cmd;
            p->last_sub = f->sub;
            if (r == R_NOBODY)
                why = KW_I2C_FAIL_UNKNOWN;
            f->ph = PH_LEN;
            continue;
        case PH_LEN:
            end = (uint32_t)f->s + f->l;
            if (have < end)
                return want(f, buf, len, end - have);
            f->ph = PH_PARA;
            if (f->l != 0u)
                f->len = f->l == 1u ? f->b[end] : (uint32_t)f->b[end - 1u] << 8 | f->b[end];
            if (c->at & KW_I2C_AT_LEN) {
                r = run(f, KW_I2C_AT_LEN);
            } else if (f->l != 0u) {
                uint32_t n = f->len, para = (c->flags & KW_I2C_C_LEN_ALL) ? f->p : 0u;

                if (n < para || n - para + pec_bytes(f) > f->d) {
                    why = KW_I2C_FAIL_LENGTH;
                    r = KW_I2C_T_NACK;
                    continue;
                }
                f->d = n - para + pec_bytes(f);
            }
            continue;
        case PH_PARA:
            end = (uint32_t)f->s + f->l + f->p;
            if (have < end)
                return want(f, buf, len, end - have);
            f->ph = PH_DATA;                                /* before the call, which may set it back
                                                             * 호출한 함수가 다시 설정할 수 있으므로 호출 전에 처리한다. */
            r = point(f, KW_I2C_AT_PARA);
            continue;
        case PH_DATA:
            if (!(c->flags & KW_I2C_C_W)) {
                f->ph = PH_FULL;
                continue;
            }
            if (f->got < f->d) {
                if (!(f->fl & FL_RECV) || f->ion != 0u)
                    return want(f, buf, len, f->d - f->got);
                r = point(f, KW_I2C_AT_DATA);               /* the room is full / 공간이 가득 찼다. */
                if (r == KW_I2C_T_ACK && f->ion == 0u && f->got < f->d) {
                    why = KW_I2C_FAIL_LENGTH;
                    r = KW_I2C_T_NACK;
                }
                continue;
            }
            f->ph = PH_FULL;
            if (f->got != 0u && !checked(f)) {
                why = KW_I2C_FAIL_CHECK;
                r = KW_I2C_T_NACK;
                continue;
            }
            if (!(c->flags & KW_I2C_C_AT_STOP))
                store(f);
            r = point(f, KW_I2C_AT_DATA);
            continue;
        case PH_ASK:
            if (!(c->flags & KW_I2C_C_R)) {
                why = KW_I2C_FAIL_ACCESS;
                r = KW_I2C_T_NACK;
                continue;
            }
            f->ph = PH_RULE;
            r = point(f, KW_I2C_AT_READ);
            continue;
        case PH_RULE:
            f->ph = PH_READ;
            if (f->io == NULL && c->mem != NULL && !rule(p)) {
                why = KW_I2C_FAIL_LENGTH;
                r = KW_I2C_T_NACK;
            }
            continue;
        case PH_READ:
            *buf = f->io;
            *len = f->ion;
            return KW_I2C_T_ACK;
        default:                                            /* the next byte is refused, if there is one
                                                             * 다음 바이트가 있으면 거부한다. */
            *buf = &f->byte;
            *len = 1;
            return KW_I2C_T_ACK;
        }
    }
    *buf = &f->byte;                                        /* no memory of the function is written from here on
                                                             * 여기서부터는 함수의 메모리에 쓰지 않는다. */
    *len = 1;
    if (r == KW_I2C_T_HOLD && may_hold && (bus_of(p)->tcaps & KW_I2C_TCAP_HOLD)) {
        p->late = 0;
        p->held = HELD_STEP;
        return KW_I2C_T_HOLD;
    }
    return fail(p, why);
}

/* The frame has ended without an error.
 * 프레임이 오류 없이 끝났다. */
static void finish(struct kw_i2c_port *p)
{
    p->pend = 0;
    p->f.ph = PH_DEAD;
    if (point(&p->f, KW_I2C_AT_STOP) < 0)
        count(p, KW_I2C_FAIL_REFUSED);
}

/* ---- events of the target role ---------------------------------------------------------------------------------------
 * 타깃 역할의 이벤트 */
static int start(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    struct kw_i2c_frame *f = &p->f;

    if (p->pend && (x->flags & (KW_I2C_TF_READ | KW_I2C_TF_RESTART)) != (KW_I2C_TF_READ | KW_I2C_TF_RESTART))
        finish(p);
    p->held = 0;
    f->token = x->token;
    f->sr = (x->flags & KW_I2C_TF_RESTART) ? 1u : 0u;
    f->fl = 0;
    f->got = 0;
    f->ion = 0;
    f->io = NULL;
    if (!(x->flags & KW_I2C_TF_READ)) {
        p->use = NULL;
        f->cmd = NULL;
        f->b[0] = (uint8_t)(x->addr << 1);
        f->n = 1;
        f->p = f->rd = 0;
        f->d = 0;
        f->l = 0;
        f->sub = f->len = 0;
        f->ph = PH_SUB;
        f->s = p->smin;
        if (f->s != 0u) {                                   /* nobody is asked before that many bytes are in
                                                             * 이만큼의 바이트를 받을 때까지는 어디에도 묻지 않는다. */
            x->buf = f->b + 1;
            x->len = f->s < f->cap ? f->s : (uint16_t)(f->cap - 1u);
            return KW_I2C_T_ACK;
        }
        return step(p, KW_I2C_T_ACK, &x->buf, &x->len, 1);
    }
    f->fl = FL_READ;
    if (p->pend) {
        p->pend = 0;
        if (f->n == f->cap)
            return fail(p, KW_I2C_FAIL_LENGTH);
        f->rd = f->n;
        f->b[f->n++] = (uint8_t)(x->addr << 1 | 1u);
        f->ph = PH_ASK;
        return step(p, KW_I2C_T_ACK, &x->buf, &x->len, 1);
    } else {
        int r = R_NOBODY;

        f->b[0] = (uint8_t)(x->addr << 1 | 1u);
        f->n = 1;
        f->rd = 0;
        f->len = 0;
        p->use = NULL;
        f->cmd = NULL;
        f->ph = PH_ASK;
        if (p->smin == 0u)
            r = route(p, 0u);
        f->s = f->l = 0;
        f->p = 0;
        if (r == R_NOBODY || r == R_MORE) {
            if (p->last_cmd == NULL)
                return fail(p, KW_I2C_FAIL_UNKNOWN);
            claim(f, p->last, p->last_cmd, p->last_sub);
            r = KW_I2C_T_ACK;
        }
        return step(p, r, &x->buf, &x->len, 1);
    }
}

static int received(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    struct kw_i2c_frame *f = &p->f;
    uint32_t k = x->len;
    int r = KW_I2C_T_ACK;

    if (f->ph == PH_DEAD)
        return KW_I2C_T_NACK;
    f->token = x->token;
    f->byte = x->buf[k - 1u];
    if (f->ph == PH_FULL || (f->fl & FL_OVER)) {
        x->buf = &f->byte;
        x->len = 1;
        return fail(p, f->ph != PH_FULL || (f->cmd->flags & KW_I2C_C_W) ? KW_I2C_FAIL_LENGTH : KW_I2C_FAIL_ACCESS);
    }
    if (f->ph == PH_DATA)
        f->got += k;
    if (f->ph == PH_DATA && (f->fl & FL_RECV)) {
        f->io += k;
        f->ion = (uint16_t)(f->ion - k);
    } else {
        f->n = (uint16_t)(f->n + k);
    }
    if (f->ph != PH_SUB)
        r = point(f, KW_I2C_AT_BYTE);
    return step(p, r, &x->buf, &x->len, 1);
}

static int wanted(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    struct kw_i2c_frame *f = &p->f;
    int r;

    if (f->ph != PH_READ || !(f->cmd->at & KW_I2C_AT_TX))
        return KW_I2C_T_NACK;
    f->token = x->token;
    f->got += (uint16_t)(x->count - f->got);                /* x->count is the low half / x->count가 하위 절반이다. */
    f->ion = 0;
    r = run(f, KW_I2C_AT_TX);
    x->buf = f->io;
    x->len = f->ion;
    if (r == KW_I2C_T_HOLD && (bus_of(p)->tcaps & KW_I2C_TCAP_HOLD)) {
        p->late = 0;
        p->held = HELD_TX;
        return KW_I2C_T_HOLD;
    }
    return r == KW_I2C_T_ACK && f->ion != 0u ? KW_I2C_T_ACK : KW_I2C_T_NACK;
}

static void ended(struct kw_i2c_port *p, const struct kw_i2c_txn *x)
{
    struct kw_i2c_frame *f = &p->f;
    const struct kw_i2c_cmd *c = f->cmd;
    uint32_t ph = f->ph, flags;

    p->held = 0;
    if (ph == PH_DEAD)
        return;
    f->token = x->token;
    f->sr = x->status == KW_I2C_END_RESTART;
    if (f->fl & FL_READ) {
        f->got += (uint16_t)(x->count - f->got);
    } else if (!(f->fl & FL_OVER)) {                        /* a block that the end has cut short / 프레임이 끝나 짧아진 블록 */
        if (ph == PH_DATA)
            f->got += x->len;
        if (ph != PH_DATA || !(f->fl & FL_RECV))
            f->n = (uint16_t)(f->n + x->len);
    }
    if (ph == PH_PARA && (c->flags & KW_I2C_C_PVAR)) {   /* its end is what was not known / 어디서 끝날지 알 수 없었다. */
        f->p = (uint16_t)(f->n - 1u - f->s - f->l);
        ph = PH_FULL;
    }
    if (x->status < 0) {
        (void)fail(p, KW_I2C_FAIL_ABORT);
    } else if (f->fl & FL_READ) {
        finish(p);
    } else if (ph < PH_DATA) {
        if (f->n == 1u && c == NULL)                        /* the address alone: somebody has looked whether we are here
                                                             * 주소만 왔다. 이 장치가 있는지 확인한 것이다. */
            f->ph = PH_DEAD;
        else
            (void)fail(p, KW_I2C_FAIL_LENGTH);
    } else {
        flags = c->flags;
        if (ph == PH_DATA && (f->got != 0u ? !(flags & (KW_I2C_C_VAR | KW_I2C_C_RUN)) :
                              !(flags & KW_I2C_C_R) && (!(flags & (KW_I2C_C_VAR | KW_I2C_C_RUN)) || (flags & KW_I2C_C_PEC)))) {
            (void)fail(p, KW_I2C_FAIL_LENGTH);
        } else if (ph == PH_DATA && f->got != 0u && !checked(f)) {
            (void)fail(p, KW_I2C_FAIL_CHECK);
        } else if (x->status == KW_I2C_END_RESTART && f->got == 0u && (flags & KW_I2C_C_R)) {
            p->pend = 1;
            f->ph = PH_DEAD;
        } else {
            if (ph == PH_DATA || (flags & KW_I2C_C_AT_STOP))
                store(f);
            finish(p);
        }
    }
}

static int port_event(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    struct kw_i2c_port *p = arg;
    int r = KW_I2C_T_ACK;
    MAP_LOCK();

    if (event == KW_I2C_TEV_RX)
        r = received(p, x);
    else if (event == KW_I2C_TEV_TX)
        r = wanted(p, x);
    else if (event == KW_I2C_TEV_START)
        r = start(p, x);
    else
        ended(p, x);
    MAP_UNLOCK();
    return r;
}

/* ---- parts -----------------------------------------------------------------------------------------------------------
 * 구성 요소 */
/* Not f->port: a thread that is late may come while the port is bound anew.
 * 늦게 도착한 스레드가 포트를 다시 연결하는 중에 올 수 있으므로 f->port를 쓰지 않는다. */
static struct kw_i2c_port *port_of(struct kw_i2c_frame *f) { return (struct kw_i2c_port *)(void *)f; }
_Static_assert(offsetof(struct kw_i2c_port, f) == 0, "a port begins with its frame");

/* 1: the caller is the function that runs, or the reply; else it is a thread, whose wish waits for its reply.
 * 1이면 현재 실행 중인 함수나 응답이 호출했다. 그 외에는 스레드가 호출했으며 요청은 해당 스레드가 응답할 때까지 기다린다. */
static int inside(const struct kw_i2c_port *p) { return p->in == ME(); }

void kw_i2c_frame_set(struct kw_i2c_frame *f, uint32_t para, uint32_t d)
{
    struct kw_i2c_port *p = port_of(f);
    uint32_t have, head = 1u + f->s + f->l;

    if (para > 0xFFFFu)
        para = 0xFFFFu;
    if (!inside(p)) {
        p->late_p = (uint16_t)para;
        p->late_d = d;
        p->late |= LATE_SET;
        return;
    }
    if (f->got != 0u || (f->fl & FL_READ)) {
        para = f->p;
    } else {
        have = f->n > head ? f->n - head : 0u;              /* bytes of PARA that are in / 지금까지 받은 PARA의 바이트 수 */
        if (para < have)
            para = have;
    }
    f->p = (uint16_t)para;
    f->d = d < f->got ? f->got : d;
    if (f->ph == PH_DATA || f->ph == PH_FULL) {
        if (f->got == 0u && f->n < head + para)
            f->ph = PH_PARA;
        else if (f->got < f->d)
            f->ph = PH_DATA;
    }
}
KW_EXPORT(i2c_map, kw_i2c_frame_set);

/* The wish `what`: a room or an answer.
 * `what`은 공간이나 응답을 요청한다. */
static void set_io(struct kw_i2c_frame *f, uint8_t *buf, uint32_t len, uint32_t what)
{
    struct kw_i2c_port *p = port_of(f);

    if (len > 0xFFFFu)
        len = 0xFFFFu;
    if (!inside(p)) {
        p->late_io = buf;
        p->late_n = (uint16_t)len;
        p->late = (uint8_t)((p->late & LATE_SET) | what);
        return;
    }
    f->io = buf;
    f->ion = (uint16_t)len;
    if (what == LATE_RECV)
        f->fl |= FL_RECV;
}

void kw_i2c_frame_recv(struct kw_i2c_frame *f, void *buf, uint32_t len) { set_io(f, buf, len, LATE_RECV); }
KW_EXPORT(i2c_map, kw_i2c_frame_recv);

void kw_i2c_frame_send(struct kw_i2c_frame *f, const void *buf, uint32_t len)
{
    set_io(f, (uint8_t *)(uintptr_t)buf, len, LATE_SEND);
}
KW_EXPORT(i2c_map, kw_i2c_frame_send);

/* Four bits at a time: 16 bytes of table.
 * 한 번에 4비트씩 처리하므로 표는 16바이트다. */
uint8_t kw_i2c_pec(uint8_t crc, const void *buf, uint32_t len)
{
    static const uint8_t t[16] = { 0x00, 0x07, 0x0E, 0x09, 0x1C, 0x1B, 0x12, 0x15,
                                   0x38, 0x3F, 0x36, 0x31, 0x24, 0x23, 0x2A, 0x2D };
    const uint8_t *b = buf;
    uint32_t c = crc;

    while (len-- != 0u) {
        c ^= *b++;
        c = (c << 4 & 0xF0u) ^ t[c >> 4];
        c = (c << 4 & 0xF0u) ^ t[c >> 4];
    }
    return (uint8_t)c;
}
KW_EXPORT(i2c_map, kw_i2c_pec);

/* ---- threads ---------------------------------------------------------------------------------------------------------
 * 스레드 */
/* 1: the clock is held for a function of p. irq_lock held.
 * 1이면 p의 함수를 위해 클록을 잡고 있다. irq_lock을 잡은 상태다. */
static int is_held(const struct kw_i2c_port *p, const struct kw_i2c_bus *b)
{
    return p->held != 0u && (b->t.st & KW_I2C_TST_HELD) && b->t.token == p->f.token;
}

int kw_i2c_frame_reply(struct kw_i2c_port *p, uint32_t token, int verdict)
{
    const struct kw_device *bus = p->bus;                   /* a thread may be late: the port may be bound anew meanwhile
                                                             * 스레드가 늦어지는 사이에 포트가 다시 연결될 수 있다. */
    struct kw_i2c_frame *f = &p->f;
    struct kw_i2c_bus *b = bus != NULL ? bus->data : NULL;
    uint32_t key, held;
    uint8_t *buf;
    uint16_t len;

    if (verdict > 0)
        return KW_EINVAL;
    if (b == NULL)
        return KW_ENOENT;
    key = kw_drv_spin_lock(&b->irq_lock);
    if (p->bus != bus || !is_held(p, b) || f->token != token) {
        kw_drv_spin_unlock(&b->irq_lock, key);
        return KW_ENOENT;
    }
    {
        MAP_LOCK();
        held = p->held;
        p->held = 0;
        p->in = (uint8_t)ME();
        if (p->late & LATE_SET)
            kw_i2c_frame_set(f, p->late_p, p->late_d);
        if (p->late & (LATE_RECV | LATE_SEND))
            set_io(f, p->late_io, p->late_n, p->late & (LATE_RECV | LATE_SEND));
        p->in = 0;
        p->late = 0;
        if (held == HELD_STEP) {
            verdict = step(p, verdict < 0 ? KW_I2C_T_NACK : KW_I2C_T_ACK, &buf, &len, 0);
        } else {
            buf = f->io;
            len = f->ion;
        }
        if (buf == NULL) {                                  /* no answer: NULL would leave the block as it is
                                                             * 응답 없음. NULL을 쓰면 블록이 그대로 남는다. */
            buf = &f->byte;
            len = 0;
        }
        MAP_UNLOCK();
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
    /* The hold can run out here. The frame then ends with an error, as if it had done so behind the points above.
     * 여기서 클록 유지 시간이 끝날 수 있다. 이때도 위 시점들을 지난 뒤 만료된 것처럼 프레임이 오류로 끝난다. */
    return kw_i2c_target_reply(bus, token, verdict, buf, len);
}
KW_EXPORT(i2c_map, kw_i2c_frame_reply);

uint32_t kw_i2c_port_held(struct kw_i2c_port *p)
{
    const struct kw_device *bus = p->bus;
    struct kw_i2c_bus *b = bus != NULL ? bus->data : NULL;
    uint32_t key, token;

    if (b == NULL)
        return 0;
    key = kw_drv_spin_lock(&b->irq_lock);
    token = p->bus == bus && is_held(p, b) ? p->f.token : 0u;
    kw_drv_spin_unlock(&b->irq_lock, key);
    return token;
}
KW_EXPORT(i2c_map, kw_i2c_port_held);

void kw_i2c_val_get(void *dst, const void *mem, uint32_t len)
{
    uint32_t key = kw_spin_lock(&map_lock);

    memcpy(dst, mem, len);
    kw_spin_unlock(&map_lock, key);
}
KW_EXPORT(i2c_map, kw_i2c_val_get);

void kw_i2c_val_set(void *mem, const void *src, uint32_t len)
{
    kw_i2c_val_get(mem, src, len);                          /* the lock is what matters, not the direction
                                                             * 방향과 관계없이 잠금이 중요하다. */
}
KW_EXPORT(i2c_map, kw_i2c_val_set);

/* ---- ports -----------------------------------------------------------------------------------------------------------
 * 포트 */
#if KW_CFG_MODULES
static struct kw_i2c_port *ports;                           /* every bound port: for the purge / 비울 때 쓰는, 연결된 모든 포트 */
static kw_spinlock_t ports_lock;

static void list_port(struct kw_i2c_port *p, int add)
{
    uint32_t key = kw_spin_lock(&ports_lock);
    struct kw_i2c_port **pp;

    for (pp = &ports; *pp != NULL && *pp != p; pp = &(*pp)->next)
        ;
    if (add && *pp == NULL) {
        p->next = NULL;
        *pp = p;
    } else if (!add && *pp != NULL) {
        *pp = p->next;
    }
    kw_spin_unlock(&ports_lock, key);
}
#else
static void list_port(struct kw_i2c_port *p, int add) { (void)p; (void)add; }
#endif

int kw_i2c_port_bind(struct kw_i2c_port *p, const struct kw_device *bus, const struct kw_i2c_target *as, void *buf, uint32_t cap)
{
    int r;

    KW_DEVICE_REQUIRE(I2C, bus);
    if (p == NULL || as == NULL || buf == NULL || cap < 2u || cap > 0xFFFFu)
        return KW_EINVAL;
    memset(p, 0, sizeof *p);
    p->f.b = buf;
    p->f.cap = (uint16_t)cap;
    p->f.port = p;
    p->f.ph = PH_DEAD;
    p->bus = bus;
    p->tgt = *as;
    p->tgt.fn = port_event;
    p->tgt.arg = p;
    list_port(p, 1);
    r = kw_i2c_target_register(bus, &p->tgt);
    if (r != KW_OK) {
        list_port(p, 0);
        p->f.cap = 0;
    }
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_port_bind);

int kw_i2c_port_unbind(struct kw_i2c_port *p)
{
    int r = p->bus != NULL ? kw_i2c_target_unregister(p->bus, &p->tgt) : KW_ENOENT;

    if (r == KW_OK) {                                       /* no event comes any more / 더는 이벤트가 오지 않는다. */
        struct kw_i2c_bus *b = bus_of(p);
        uint32_t key = kw_drv_spin_lock(&b->irq_lock);

        p->uses = p->use = p->last = NULL;
        p->f.cmd = p->last_cmd = NULL;
        p->f.ph = PH_DEAD;
        p->f.cap = 0;                                       /* no unit any more: p->bus stays for threads that are late
                                                             * 남은 유닛이 없다. 늦게 오는 스레드를 위해 p->bus는 유지한다. */
        p->held = p->pend = p->smin = 0;
        kw_drv_spin_unlock(&b->irq_lock, key);
        list_port(p, 0);
    }
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_port_unbind);

/* The rules of command c of unit t can be kept in a port with cap bytes.
 * 유닛 t의 명령 c에 대한 규칙은 cap바이트 포트에서 지킬 수 있다. */
static int cmd_ok(const struct kw_i2c_unit *t, const struct kw_i2c_cmd *c, uint32_t cap)
{
    uint32_t extra = (c->flags & KW_I2C_C_PEC) ? 1u : 0u, n = (c->flags & KW_I2C_C_RUN) ? c->span + 1u : c->data;
    uint32_t head = 1u + t->sub_len + c->len + c->para;

    if (c->len > 2u || n + extra > 0xFFFFu || (c->at != 0u && c->fn == NULL) ||
        ((c->flags & KW_I2C_C_LEN_ALL) && (c->at & KW_I2C_AT_LEN)) || ((c->flags & KW_I2C_C_RCOUNT) && n > 0xFFu))
        return 0;
    if (c == t->any && t->sub_len != 0u && (c->mem != NULL || (c->flags & KW_I2C_C_RUN)))
        return 0;                                           /* its memory has no place for every SUB
                                                             * 메모리에 모든 SUB를 담을 자리가 없다. */
    if (c->mem == NULL)
        return 1;
    if (c->flags & KW_I2C_C_R)
        head += 1u + ((c->flags & KW_I2C_C_RCOUNT) ? 1u : 0u);
    return head + n + extra <= cap;
}

int kw_i2c_port_attach(struct kw_i2c_port *p, struct kw_i2c_use *u, const struct kw_i2c_unit *unit, void *arg, int first)
{
    struct kw_i2c_use **pp, *o;
    uint32_t i, j, key;
    int r = KW_OK;

    if (p->f.cap == 0u || unit->sub_len > 4u || (unit->any != NULL && !cmd_ok(unit, unit->any, p->f.cap)))
        return KW_EINVAL;
    for (i = 0; i < unit->n; i++) {
        const struct kw_i2c_cmd *c = &unit->cmds[i];

        if (!cmd_ok(unit, c, p->f.cap) || (i != 0u && (c->sub <= c[-1].sub || c->sub - c[-1].sub <= c[-1].span)))
            return KW_EINVAL;
    }
    key = kw_drv_spin_lock(&bus_of(p)->irq_lock);
    for (o = p->uses; o != NULL && r == KW_OK; o = o->next) {
        const struct kw_i2c_cmd *a = unit->cmds, *b = o->unit->cmds;

        if (o == u)
            r = KW_EBUSY;
        else if (!first && o->unit->sub_len == unit->sub_len)
            for (i = j = 0; i < unit->n && j < o->unit->n && r == KW_OK; ) {        /* both are sorted
                 * 두 목록 모두 정렬되어 있다. */
                if (a[i].sub > b[j].sub ? a[i].sub - b[j].sub <= b[j].span : b[j].sub - a[i].sub <= a[i].span)
                    r = KW_EEXIST;
                else if (a[i].sub > b[j].sub)
                    j++;
                else
                    i++;
            }
    }
    if (r == KW_OK) {
        u->unit = unit;
        u->arg = arg;
        if (p->uses == NULL || unit->sub_len < p->smin)
            p->smin = unit->sub_len;
        for (pp = &p->uses; !first && *pp != NULL; pp = &(*pp)->next)
            ;
        u->next = *pp;
        *pp = u;
    }
    kw_drv_spin_unlock(&bus_of(p)->irq_lock, key);
    return r;
}
KW_EXPORT_ATTR(i2c_map, kw_i2c_port_attach, kw_i2c_port_attach, "uses=kw_i2c_cmd");       /* the table of the unit / 유닛의 표 */

/* The frame of p is refused, but not by an answer of its handler: the block that the driver fills or sends becomes one
 * byte of ours, or nothing. irq_lock held.
 * 핸들러의 응답 외의 이유로 p의 프레임이 거부되었다. 드라이버가 채우거나 보내는 블록을 이쪽의 1바이트로 바꾸거나 비운다.
 * irq_lock을 잡은 상태다. */
static void drop_block(struct kw_i2c_port *p, struct kw_i2c_bus *b)
{
    b->t.buf = &p->f.byte;
    b->t.len = (p->f.fl & FL_READ) ? 0u : 1u;
    b->t.pos = 0;
}

int kw_i2c_port_detach(struct kw_i2c_port *p, struct kw_i2c_use *u)
{
    const struct kw_device *bus = p->bus;
    struct kw_i2c_use **pp, *o;
    struct kw_i2c_bus *b;
    uint32_t key, token = 0;

    if (bus == NULL || bus->data == NULL)
        return KW_ENOENT;
    b = bus->data;
    key = kw_drv_spin_lock(&b->irq_lock);
    for (pp = &p->uses; *pp != NULL && *pp != u; pp = &(*pp)->next)
        ;
    if (*pp == NULL) {
        kw_drv_spin_unlock(&b->irq_lock, key);
        return KW_ENOENT;
    }
    *pp = u->next;
    p->smin = p->uses != NULL ? 0xFFu : 0u;
    for (o = p->uses; o != NULL; o = o->next)
        if (o->unit->sub_len < p->smin)
            p->smin = o->unit->sub_len;
    if (p->last == u) {
        p->last = NULL;
        p->last_cmd = NULL;
    }
    if (p->use == u) {
        if (p->f.ph != PH_DEAD) {                           /* its frame is on the bus / 이 프레임이 버스에 실려 있다. */
            drop_block(p, b);
            if (b->t.st & KW_I2C_TST_HELD)                  /* also when a reply has let go of the lock, but not of the clock
                                                             * 응답이 잠금은 풀고 클록은 아직 잡고 있는 경우도 포함한다. */
                token = b->t.token;
        }
        p->f.ph = PH_DEAD;
        p->f.cmd = NULL;
        p->f.arg = NULL;
        p->use = NULL;
        p->held = p->pend = 0;
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
    if (token != 0u) {
        (void)kw_i2c_target_reply(bus, token, KW_I2C_T_NACK, &p->f.byte, 1u);
        /* That hold is over now. If the reply of a thread was faster, it has brought its block along.
         * 이제 클록 유지가 끝났다. 스레드의 응답이 먼저 왔다면 해당 블록도 함께 왔다. */
        key = kw_drv_spin_lock(&b->irq_lock);
        if (p->f.ph == PH_DEAD && kw_i2c_target_active(b) && b->tgt[b->t.slot] == &p->tgt)
            drop_block(p, b);
        kw_drv_spin_unlock(&b->irq_lock, key);
    }
    return KW_OK;
}
KW_EXPORT(i2c_map, kw_i2c_port_detach);

#if KW_CFG_MODULES
static int in_range(const void *a, uintptr_t lo, uintptr_t hi) { return (uintptr_t)a - lo < hi - lo; }

static int cmd_in(const struct kw_i2c_cmd *c, uintptr_t lo, uintptr_t hi)
{
    return in_range((const void *)(uintptr_t)c->fn, lo, hi) || in_range(c->obj, lo, hi) || in_range(c->mem, lo, hi);
}

static int use_in(const struct kw_i2c_use *u, uintptr_t lo, uintptr_t hi)
{
    const struct kw_i2c_unit *t = u->unit;
    uint32_t i;

    if (in_range(u, lo, hi) || in_range(t, lo, hi) || in_range(u->arg, lo, hi) || in_range(t->cmds, lo, hi) ||
        in_range(t->any, lo, hi) || (t->any != NULL && cmd_in(t->any, lo, hi)))
        return 1;
    for (i = 0; i < t->n; i++)
        if (cmd_in(&t->cmds[i], lo, hi))
            return 1;
    return 0;
}

uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t n = 0, key, inner;
    struct kw_i2c_port *p;
    struct kw_i2c_use *u;

    for (;;) {                                              /* one at a time: the calls below take the locks themselves
                                                             * 아래 호출이 직접 잠금을 잡으므로 한 번에 하나씩 처리한다. */
        u = NULL;
        key = kw_spin_lock(&ports_lock);
        for (p = ports; p != NULL && !in_range(p, lo, hi) && !in_range(p->f.b, lo, hi); p = p->next) {
            if (p->bus->data == NULL)                       /* being bound to a bus that has never had a driver
                                                             * 드라이버가 한 번도 없었던 버스에 연결하는 중이다. */
                continue;
            inner = kw_drv_spin_lock(&bus_of(p)->irq_lock);
            for (u = p->uses; u != NULL && !use_in(u, lo, hi); u = u->next)
                ;
            kw_drv_spin_unlock(&bus_of(p)->irq_lock, inner);
            if (u != NULL)
                break;
        }
        kw_spin_unlock(&ports_lock, key);
        if (p == NULL)
            return n;
        if (u != NULL ? kw_i2c_port_detach(p, u) == KW_OK : kw_i2c_port_unbind(p) == KW_OK)
            n++;
        else
            return n;
    }
}
#endif

/* ---- ready-made functions --------------------------------------------------------------------------------------------
 * 미리 제공하는 함수 */
static int done(const struct kw_i2c_frame *f, int r)
{
    return r < 0 ? r : (f->cmd->flags & KW_I2C_C_HOLD) ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
}

int kw_i2c_do_sem(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)ev;
    (void)kw_sem_give(f->cmd->obj);                         /* one that is at its limit already will be taken
                                                             * 이미 한도에 도달한 세마포어도 가져갈 수 있다. */
    return done(f, KW_OK);
}
KW_EXPORT(i2c_map, kw_i2c_do_sem);

int kw_i2c_do_notify(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)ev;
    return done(f, kw_thread_notify(f->cmd->obj, f->cmd->aux));
}
KW_EXPORT(i2c_map, kw_i2c_do_notify);

int kw_i2c_do_evt(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)ev;
    return done(f, kw_evt_set(f->cmd->obj, f->cmd->aux));
}
KW_EXPORT(i2c_map, kw_i2c_do_evt);

#if KW_CFG_WORKQ
int kw_i2c_do_work(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)ev;
    (void)kw_work_submit(&kw_sys_workq, f->cmd->obj);
    return done(f, KW_OK);
}
KW_EXPORT(i2c_map, kw_i2c_do_work);
#endif

_Static_assert(KW_CFG_I2C_REC_MAX >= sizeof(struct kw_i2c_rec), "KW_CFG_I2C_REC_MAX: no room for the head of a message");

int kw_i2c_do_msgq(struct kw_i2c_frame *f, uint32_t ev)
{
    union { struct kw_i2c_rec rec; uint8_t raw[KW_CFG_I2C_REC_MAX]; } u;
    uint32_t head = 1u + f->s + f->l, end = f->rd != 0u ? f->rd : f->n, n = end > head ? end - head : 0u;
    uint32_t item_size = kw_msgq_item_size(f->cmd->obj);

    if (item_size > sizeof u || offsetof(struct kw_i2c_rec, data) + n > item_size)
        return KW_EINVAL;
    u.rec.port = f->port;
    u.rec.token = (f->cmd->flags & KW_I2C_C_HOLD) && !(ev & (KW_I2C_AT_STOP | KW_I2C_AT_ERR)) ? f->token : 0u;
    u.rec.sub = f->sub;
    u.rec.len = (uint16_t)n;
    u.rec.ev = (uint16_t)ev;
    memcpy(u.raw + offsetof(struct kw_i2c_rec, data), kw_i2c_frame_para(f), n);
    return done(f, kw_msgq_send(f->cmd->obj, &u, KW_NO_WAIT));
}
KW_EXPORT(i2c_map, kw_i2c_do_msgq);
KW_EXPORT_HEADER(i2c_map, "kw/drivers/i2c_map.h");
/* Whoever has a table of commands calls kw_i2c_port_attach(): the layout of all four is in its key.
 * 명령 표를 가진 쪽은 kw_i2c_port_attach()를 호출한다. 네 가지 모두의 배치가 이 함수의 키에 들어 있다. */
KW_EXPORT_RULE(i2c_map, "nofollow kw_i2c_cmd kw_i2c_port kw_i2c_unit kw_i2c_use");
KW_EXPORT_RULE(i2c_map, "const " KW_EXPORT_CODES
               " KW_I2C_AT_SUB KW_I2C_AT_BYTE KW_I2C_AT_LEN KW_I2C_AT_PARA KW_I2C_AT_DATA KW_I2C_AT_READ KW_I2C_AT_TX "
               "KW_I2C_AT_STOP KW_I2C_AT_ERR KW_I2C_F_PASS KW_I2C_C_R KW_I2C_C_W KW_I2C_C_RW KW_I2C_C_VAR "
               "KW_I2C_C_LEN_ALL KW_I2C_C_AT_STOP KW_I2C_C_RUN KW_I2C_C_RCOUNT KW_I2C_C_PEC KW_I2C_C_HOLD KW_I2C_C_PVAR "
               "KW_I2C_U_SUB_LE KW_I2C_FAIL_UNKNOWN KW_I2C_FAIL_ACCESS KW_I2C_FAIL_LENGTH KW_I2C_FAIL_REFUSED "
               "KW_I2C_FAIL_CHECK KW_I2C_FAIL_ABORT KW_I2C_FAIL_N");
#endif /* KW_CFG_I2C_MAP / KW_CFG_I2C_MAP 설정 */
