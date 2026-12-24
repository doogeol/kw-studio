/* Class "i2c", frames for the target role: see kw/drivers/i2c_map.h. Everything here stands on the public calls of the
 * target role.
 *
 * Locks: bus.irq_lock guards a port; the handler of the target role has it when it comes here. Behind it, with more than
 * one core, comes map_lock, which every function of a command runs under: a unit may serve two controllers, and a thread
 * copies a value in one piece. The list of the ports has a lock of its own, outside of both. */
#include <kw/drivers/i2c_map.h>
#include <kw/kw_export.h>
#include <kw/kw_work.h>
#include <string.h>

#if KW_CFG_I2C_MAP
/* kw_i2c_frame.ph: the part that the next byte belongs to, or the point that is due. The order counts. */
enum {
    PH_SUB, PH_LEN, PH_PARA, PH_DATA,
    PH_FULL,        /* no byte may come */
    PH_ASK,         /* a read: KW_I2C_AT_READ is due */
    PH_RULE,        /* a read: the rule answers if the function has not */
    PH_READ,        /* the answer goes out */
    PH_DEAD         /* no frame, or a refused one */
};
/* kw_i2c_frame.fl */
#define FL_RECV 0x01u               /* DATA goes to f->io */
#define FL_READ 0x02u               /* the present exchange is a read */
#define FL_OVER 0x04u               /* f->b is full */
/* kw_i2c_port.held */
#define HELD_STEP 1u                /* the points that are due follow */
#define HELD_TX   2u                /* the next piece of an answer is asked for */
/* kw_i2c_port.late */
#define LATE_SET  1u
#define LATE_RECV 2u
#define LATE_SEND 4u

static kw_spinlock_t map_lock;
#if KW_CFG_NUM_CORES > 1
#define MAP_LOCK()     uint32_t mkey_ = kw_spin_lock(&map_lock)
#define MAP_UNLOCK()   kw_spin_unlock(&map_lock, mkey_)
#define ME()           (kw_core_id() + 1u)
#else                               /* the handler runs with interrupts masked: nobody else can be here */
#define MAP_LOCK()     (void)0
#define MAP_UNLOCK()   (void)0
#define ME()           1u
#endif

static struct kw_i2c_bus *bus_of(const struct kw_i2c_port *p) { return p->bus->data; }

/* ---- functions and failures ------------------------------------------------------------------------------------------ */
static int run(struct kw_i2c_frame *f, uint32_t ev)
{
    int r;

    f->port->in = (uint8_t)ME();
    r = f->cmd->fn(f, ev);
    f->port->in = 0;
    return r;
}

/* At the point ev, if the command has asked for it. */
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
        p->last_cmd = NULL;                                 /* its SUB was refused: no read alone may get past that */
    p->pend = 0;
    p->f.why = (uint8_t)why;
    p->f.ph = PH_DEAD;
    if (p->f.cmd != NULL)
        (void)point(&p->f, KW_I2C_AT_ERR);
    return KW_I2C_T_NACK;
}

/* ---- who has the frame ----------------------------------------------------------------------------------------------- */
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

/* The frame is for command c of u, until its function says something else. */
static void claim(struct kw_i2c_frame *f, struct kw_i2c_use *u, const struct kw_i2c_cmd *c, uint32_t sub)
{
    f->port->use = u;
    f->cmd = c;
    f->arg = u->arg;
    f->sub = sub;
    f->idx = (uint16_t)(sub - c->sub);
    f->d = ((c->flags & KW_I2C_C_RUN) ? c->span + 1u - f->idx : c->data) + ((c->flags & KW_I2C_C_PEC) ? 1u : 0u);
    f->io = NULL;                                           /* what a function wanted that has passed the frame on */
    f->ion = 0;
    f->fl &= (uint8_t)~FL_RECV;
}

#define R_NOBODY 3                  /* route(): no unit claims it */
#define R_MORE   4                  /* one with a longer SUB may: f->s */
/* A SUB of k bytes is in: asks the units. A result of the function that claims it, or R_*. */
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

/* ---- the rules ------------------------------------------------------------------------------------------------------- */
/* Memory of the item that SUB names, and in *n the bytes that it has at most. */
static uint8_t *item(const struct kw_i2c_frame *f, uint32_t *n)
{
    const struct kw_i2c_cmd *c = f->cmd;
    uint32_t most = (c->flags & KW_I2C_C_RUN) ? c->span + 1u - f->idx : c->data;

    if (*n > most)
        *n = most;
    return (uint8_t *)c->mem + ((c->flags & KW_I2C_C_RUN) ? f->idx : (uint32_t)f->idx * c->data);
}

static uint32_t pec_bytes(const struct kw_i2c_frame *f) { return (f->cmd->flags & KW_I2C_C_PEC) ? 1u : 0u; }

/* DATA into its memory. */
static void store(const struct kw_i2c_frame *f)
{
    uint32_t n = f->got - (f->got != 0u ? pec_bytes(f) : 0u);
    uint8_t *mem;

    if (f->cmd->mem != NULL && n != 0u && !(f->fl & FL_RECV)) {
        mem = item(f, &n);
        memcpy(mem, kw_i2c_frame_data(f), n);
    }
}

/* DATA is complete. 0: its PEC is wrong. */
static int checked(const struct kw_i2c_frame *f)
{
    return pec_bytes(f) == 0u || (!(f->fl & FL_RECV) && kw_i2c_pec(0u, f->b, f->n) == 0u);
}

/* The answer of the rule, in the room behind the frame. */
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

/* ---- through the frame ----------------------------------------------------------------------------------------------- */
/* The next block of the write part: up to k bytes, of which f->b or the room of the function takes what fits. */
static int want(struct kw_i2c_frame *f, uint8_t **buf, uint16_t *len, uint32_t k)
{
    uint32_t room = f->cap - f->n;

    *buf = f->b + f->n;
    if (f->ph == PH_DATA && (f->fl & FL_RECV)) {
        room = f->ion;
        *buf = f->io;
    }
    if (room == 0u) {               /* the next byte is refused, if there is one */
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
 * that was before. may_hold: 0 inside a reply. */
static int step(struct kw_i2c_port *p, int r, uint8_t **buf, uint16_t *len, int may_hold)
{
    struct kw_i2c_frame *f = &p->f;
    const struct kw_i2c_cmd *c;
    uint32_t have, end, why = KW_I2C_FAIL_REFUSED;

    while (r == KW_I2C_T_ACK) {
        c = f->cmd;
        have = f->n - 1u;                                   /* bytes behind DEV+W, while no DATA is there */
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
            f->ph = PH_DATA;                                /* before the call, which may set it back */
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
                r = point(f, KW_I2C_AT_DATA);               /* the room is full */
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
        default:                                            /* the next byte is refused, if there is one */
            *buf = &f->byte;
            *len = 1;
            return KW_I2C_T_ACK;
        }
    }
    *buf = &f->byte;                                        /* no memory of the function is written from here on */
    *len = 1;
    if (r == KW_I2C_T_HOLD && may_hold && (bus_of(p)->tcaps & KW_I2C_TCAP_HOLD)) {
        p->late = 0;
        p->held = HELD_STEP;
        return KW_I2C_T_HOLD;
    }
    return fail(p, why);
}

/* The frame has ended without an error. */
static void finish(struct kw_i2c_port *p)
{
    p->pend = 0;
    p->f.ph = PH_DEAD;
    if (point(&p->f, KW_I2C_AT_STOP) < 0)
        count(p, KW_I2C_FAIL_REFUSED);
}

/* ---- events of the target role --------------------------------------------------------------------------------------- */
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
        if (f->s != 0u) {                                   /* nobody is asked before that many bytes are in */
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
    f->got += (uint16_t)(x->count - f->got);                /* x->count is the low half */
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
    } else if (!(f->fl & FL_OVER)) {                        /* a block that the end has cut short */
        if (ph == PH_DATA)
            f->got += x->len;
        if (ph != PH_DATA || !(f->fl & FL_RECV))
            f->n = (uint16_t)(f->n + x->len);
    }
    if (ph == PH_PARA && (c->flags & KW_I2C_C_PVAR)) {   /* its end is what was not known */
        f->p = (uint16_t)(f->n - 1u - f->s - f->l);
        ph = PH_FULL;
    }
    if (x->status < 0) {
        (void)fail(p, KW_I2C_FAIL_ABORT);
    } else if (f->fl & FL_READ) {
        finish(p);
    } else if (ph < PH_DATA) {
        if (f->n == 1u && c == NULL)                        /* the address alone: somebody has looked whether we are here */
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

/* ---- parts ----------------------------------------------------------------------------------------------------------- */
/* Not f->port: a thread that is late may come while the port is bound anew. */
static struct kw_i2c_port *port_of(struct kw_i2c_frame *f) { return (struct kw_i2c_port *)(void *)f; }
_Static_assert(offsetof(struct kw_i2c_port, f) == 0, "a port begins with its frame");

/* 1: the caller is the function that runs, or the reply; else it is a thread, whose wish waits for its reply. */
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
        have = f->n > head ? f->n - head : 0u;              /* bytes of PARA that are in */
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

/* The wish `what`: a room or an answer. */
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

/* Four bits at a time: 16 bytes of table. */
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

/* ---- threads --------------------------------------------------------------------------------------------------------- */
/* 1: the clock is held for a function of p. irq_lock held. */
static int is_held(const struct kw_i2c_port *p, const struct kw_i2c_bus *b)
{
    return p->held != 0u && (b->t.st & KW_I2C_TST_HELD) && b->t.token == p->f.token;
}

int kw_i2c_frame_reply(struct kw_i2c_port *p, uint32_t token, int verdict)
{
    const struct kw_device *bus = p->bus;                   /* a thread may be late: the port may be bound anew meanwhile */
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
        if (buf == NULL) {                                  /* no answer: NULL would leave the block as it is */
            buf = &f->byte;
            len = 0;
        }
        MAP_UNLOCK();
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
    /* The hold can run out here. The frame then ends with an error, as if it had done so behind the points above. */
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
    kw_i2c_val_get(mem, src, len);                          /* the lock is what matters, not the direction */
}
KW_EXPORT(i2c_map, kw_i2c_val_set);

/* ---- ports ----------------------------------------------------------------------------------------------------------- */
#if KW_CFG_MODULES
static struct kw_i2c_port *ports;                           /* every bound port: for the purge */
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

    if (buf == NULL || cap < 2u || cap > 0xFFFFu)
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

    if (r == KW_OK) {                                       /* no event comes any more */
        struct kw_i2c_bus *b = bus_of(p);
        uint32_t key = kw_drv_spin_lock(&b->irq_lock);

        p->uses = p->use = p->last = NULL;
        p->f.cmd = p->last_cmd = NULL;
        p->f.ph = PH_DEAD;
        p->f.cap = 0;                                       /* no unit any more: p->bus stays for threads that are late */
        p->held = p->pend = p->smin = 0;
        kw_drv_spin_unlock(&b->irq_lock, key);
        list_port(p, 0);
    }
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_port_unbind);

/* The rules of command c of unit t can be kept in a port with cap bytes. */
static int cmd_ok(const struct kw_i2c_unit *t, const struct kw_i2c_cmd *c, uint32_t cap)
{
    uint32_t extra = (c->flags & KW_I2C_C_PEC) ? 1u : 0u, n = (c->flags & KW_I2C_C_RUN) ? c->span + 1u : c->data;
    uint32_t head = 1u + t->sub_len + c->len + c->para;

    if (c->len > 2u || n + extra > 0xFFFFu || (c->at != 0u && c->fn == NULL) ||
        ((c->flags & KW_I2C_C_LEN_ALL) && (c->at & KW_I2C_AT_LEN)) || ((c->flags & KW_I2C_C_RCOUNT) && n > 0xFFu))
        return 0;
    if (c == t->any && t->sub_len != 0u && (c->mem != NULL || (c->flags & KW_I2C_C_RUN)))
        return 0;                                           /* its memory has no place for every SUB */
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
            for (i = j = 0; i < unit->n && j < o->unit->n && r == KW_OK; ) {        /* both are sorted */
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
KW_EXPORT_ATTR(i2c_map, kw_i2c_port_attach, kw_i2c_port_attach, "uses=kw_i2c_cmd");       /* the table of the unit */

/* The frame of p is refused, but not by an answer of its handler: the block that the driver fills or sends becomes one
 * byte of ours, or nothing. irq_lock held. */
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
        if (p->f.ph != PH_DEAD) {                           /* its frame is on the bus */
            drop_block(p, b);
            if (b->t.st & KW_I2C_TST_HELD)                  /* also when a reply has let go of the lock, but not of the clock */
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
        /* That hold is over now. If the reply of a thread was faster, it has brought its block along. */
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

    for (;;) {                                              /* one at a time: the calls below take the locks themselves */
        u = NULL;
        key = kw_spin_lock(&ports_lock);
        for (p = ports; p != NULL && !in_range(p, lo, hi) && !in_range(p->f.b, lo, hi); p = p->next) {
            if (p->bus->data == NULL)                       /* being bound to a bus that has never had a driver */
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

/* ---- ready-made functions -------------------------------------------------------------------------------------------- */
static int done(const struct kw_i2c_frame *f, int r)
{
    return r < 0 ? r : (f->cmd->flags & KW_I2C_C_HOLD) ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
}

int kw_i2c_do_sem(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)ev;
    (void)kw_sem_give(f->cmd->obj);                         /* one that is at its limit already will be taken */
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
/* Whoever has a table of commands calls kw_i2c_port_attach(): the layout of all four is in its key. */
KW_EXPORT_RULE(i2c_map, "nofollow kw_i2c_cmd kw_i2c_port kw_i2c_unit kw_i2c_use");
KW_EXPORT_RULE(i2c_map, "const " KW_EXPORT_CODES
               " KW_I2C_AT_SUB KW_I2C_AT_BYTE KW_I2C_AT_LEN KW_I2C_AT_PARA KW_I2C_AT_DATA KW_I2C_AT_READ KW_I2C_AT_TX "
               "KW_I2C_AT_STOP KW_I2C_AT_ERR KW_I2C_F_PASS KW_I2C_C_R KW_I2C_C_W KW_I2C_C_RW KW_I2C_C_VAR "
               "KW_I2C_C_LEN_ALL KW_I2C_C_AT_STOP KW_I2C_C_RUN KW_I2C_C_RCOUNT KW_I2C_C_PEC KW_I2C_C_HOLD KW_I2C_C_PVAR "
               "KW_I2C_U_SUB_LE KW_I2C_FAIL_UNKNOWN KW_I2C_FAIL_ACCESS KW_I2C_FAIL_LENGTH KW_I2C_FAIL_REFUSED "
               "KW_I2C_FAIL_CHECK KW_I2C_FAIL_ABORT KW_I2C_FAIL_N");
#endif /* KW_CFG_I2C_MAP */
