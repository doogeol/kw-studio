/* Class "i2c", sub-addresses for the target role: see kw/drivers/i2c_map.h. Everything here stands on the public calls of the
 * target role.
 *
 * Locks: the handler has bus.irq_lock when it comes here and takes the lock of the map behind it, because a map may serve two
 * controllers. A thread takes the lock of the map alone and lets it go before it calls a function of the target role; the list
 * of maps comes before the lock of a map. */
#include <kw/drivers/i2c_map.h>
#include <kw/kw_export.h>
#include <kw/kw_work.h>
#include <string.h>

#if KW_CFG_I2C_MAP
/* kw_i2c_port.ph: what the bytes are that come next, or the block that goes out. */
enum {
    PH_IDLE,        /* no exchange */
    PH_SUB,         /* sub-address */
    PH_CNT,         /* count byte */
    PH_DATA,        /* a value, into the stage */
    PH_RUN,         /* a plain range of bytes, straight into its memory */
    PH_PEND,        /* none may come: the value acts when the exchange ends */
    PH_CMD,         /* none may come: a command. port.n: 1 if this exchange named it and it is still to act */
    PH_RO,          /* none may come: the line is read-only */
    PH_PAST,        /* none may come: no line has the sub-address */
    PH_REFUSE,      /* refused, and counted already */
    PH_RD,          /* out of the stage */
    PH_RDRUN,       /* out of the memory of a plain range */
    PH_RDHOLD,      /* a thread is asked for the value */
    PH_RDPAST       /* nothing to send */
};

#if KW_CFG_NUM_CORES > 1
#define M_LOCK(m)      uint32_t mkey_ = kw_spin_lock(&(m)->d->lock)
#define M_UNLOCK(m)    kw_spin_unlock(&(m)->d->lock, mkey_)
#else                               /* the handler runs with interrupts masked: nobody else can be in the map */
#define M_LOCK(m)      (void)0
#define M_UNLOCK(m)    (void)0
#endif

static struct kw_i2c_map_data *maps;            /* every map with a port or an added line: for the purge */
static kw_spinlock_t maps_lock;

/* ---- lookup ----------------------------------------------------------------------------------------------- */
static void m_fail(struct kw_i2c_port *p, uint32_t why)
{
    if (p->stat[why] != 0xFFFFu)
        p->stat[why]++;
    if (p->map->fail != NULL)
        p->map->fail(p, why);
}

/* Check bytes behind the data of this line. */
static uint32_t m_chk(const struct kw_i2c_map *m, const struct kw_i2c_line *l)
{
    return (l->flags & KW_I2C_L_NOCHK) || m->check == NULL ? 0u : m->chk_len;
}

/* Bytes of the stage that a value of this line needs. */
static uint32_t m_room(const struct kw_i2c_map *m, const struct kw_i2c_line *l)
{
    return ((l->flags & KW_I2C_L_COUNT) ? 1u : 0u) + l->len + m_chk(m, l);
}

static int m_noinc(const struct kw_i2c_map *m, const struct kw_i2c_line *l)
{
    return (l->flags & KW_I2C_L_NOINC) || (m->flags & KW_I2C_MAP_NOINC);
}

/* A plain range of bytes: no byte of it depends on another one, and each goes to a cell of its own. */
static int m_is_run(const struct kw_i2c_map *m, const struct kw_i2c_line *l)
{
    return l->len == 1u && l->mem != NULL && !(l->flags & (KW_I2C_L_COUNT | KW_I2C_L_VAR | KW_I2C_L_AT_END)) &&
           m_chk(m, l) == 0u && !m_noinc(m, l);
}

/* The added line that has the sub-address. */
static const struct kw_i2c_line *m_added(const struct kw_i2c_map *m, uint32_t sub)
{
    const struct kw_i2c_dline *d;

    for (d = m->d->dyn; d != NULL; d = d->next)
        if (sub - d->line.sub <= d->line.span)
            return &d->line;
    return NULL;
}

/* The line of the table that has the sub-address. */
static const struct kw_i2c_line *m_search(const struct kw_i2c_map *m, uint32_t sub)
{
    uint32_t lo = 0, hi = m->n;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        const struct kw_i2c_line *l = &m->lines[mid];

        if (sub < l->sub)
            hi = mid;
        else if (sub - l->sub > l->span)
            lo = mid + 1u;
        else
            return l;
    }
    return NULL;
}

/* p->sub or the lines have changed: p->cur is the line that has it now. */
static void m_seek(struct kw_i2c_port *p)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l = m_added(m, p->sub), *cur = p->cur;

    if (l == NULL) {
        if (cur != NULL && p->sub - cur->sub <= cur->span)
            return;
        if (m->find == NULL) {                  /* else only the decoder knows what comes behind a line */
            uint32_t next = (uint32_t)((uintptr_t)cur - (uintptr_t)m->lines) / sizeof *cur + 1u;

            /* mostly the one behind the present line, if that is one of the table */
            l = next < m->n && m->lines[next].sub == p->sub ? &m->lines[next] : m_search(m, p->sub);
        }
    }
    p->cur = l;
}

/* The sub-address in p->key, of m->sub_len bytes. */
static void m_decode(struct kw_i2c_port *p)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l;
    uint32_t i, sub = 0;

    if (m->find != NULL) {
        p->sub = 0xFFFFFFFFu;                   /* what the decoder leaves when it has none */
        p->cur = m->find(p, p->key);
        l = m_added(m, p->sub);
        if (l != NULL)
            p->cur = l;
        return;
    }
    for (i = 0; i < m->sub_len; i++)
        sub |= (uint32_t)p->key[i] << 8 * ((m->flags & KW_I2C_MAP_SUB_LE) ? i : m->sub_len - 1u - i);
    p->sub = sub;
    l = m_added(m, sub);
    p->cur = l != NULL ? l : m_search(m, sub);
}

/* The block of a plain range: from the cell of p->sub to the last one, or to an added line that lies in the range. */
static void m_run(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    const struct kw_i2c_line *l = p->cur;
    uint32_t left = l->sub + l->span - p->sub;  /* cells behind this one */
    const struct kw_i2c_dline *d;

    for (d = p->map->d->dyn; d != NULL; d = d->next)
        if (d->line.sub - p->sub - 1u < left)
            left = d->line.sub - p->sub - 1u;
    x->buf = (uint8_t *)l->mem + (p->sub - l->sub);
    x->len = (uint16_t)(left < 0xFFFFu ? left + 1u : 0xFFFFu);
}

static int m_act(struct kw_i2c_port *p, uint32_t op, uint8_t *data, uint32_t n)
{
    const struct kw_i2c_line *l = p->cur;
    struct kw_i2c_acc a = { .port = p, .sub = p->sub, .data = data, .len = (uint16_t)n, .op = (uint8_t)op };

    return l->fn != NULL ? l->fn(l, &a) : KW_OK;
}

/* What an action has said, as the answer to the byte that was the reason for it. */
static int m_verdict(struct kw_i2c_port *p, int r)
{
    if (r < 0) {
        m_fail(p, KW_I2C_FAIL_REFUSED);
        return KW_I2C_T_NACK;
    }
    p->held = r == KW_I2C_T_HOLD;
    return r;
}

/* ---- the other controller writes ----------------------------------------------------------------------------- */
/* The next bytes are of kind ph, and each is an event. */
static void w_scratch(struct kw_i2c_port *p, struct kw_i2c_txn *x, uint32_t ph)
{
    p->ph = (uint8_t)ph;
    x->buf = p->key;
    x->len = 1;
}

/* The room for the value at p->sub. */
static void w_begin(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l = p->cur;

    p->n = 0;
    if (l == NULL) {
        w_scratch(p, x, PH_PAST);
    } else if (!(l->flags & KW_I2C_L_W)) {
        w_scratch(p, x, PH_RO);
    } else if (m_room(m, l) == 0u) {
        w_scratch(p, x, PH_CMD);
    } else if (m_is_run(m, l)) {
        m_run(p, x);
        p->ph = PH_RUN;
    } else if (m_room(m, l) > p->stage_len) {
        w_scratch(p, x, PH_PAST);               /* an added line that does not fit this port */
    } else if (l->flags & KW_I2C_L_COUNT) {
        x->buf = p->stage;
        x->len = 1;
        p->ph = PH_CNT;
    } else {
        x->buf = p->stage;
        x->len = (uint16_t)m_room(m, l);
        p->ph = PH_DATA;
    }
}

/* A value of n data bytes is in the stage, between its count byte and its check bytes. last: the exchange has ended. */
static int w_done(struct kw_i2c_port *p, struct kw_i2c_txn *x, uint32_t n, int last)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l = p->cur;
    uint8_t *data = p->stage + ((l->flags & KW_I2C_L_COUNT) ? 1 : 0);
    int r;

    if (m_chk(m, l) != 0u) {
        struct kw_i2c_acc a = { .port = p, .sub = p->sub, .data = p->stage, .len = (uint16_t)(data + n - p->stage),
                                .op = KW_I2C_OP_WRITE };

        if (m->check(&a) != KW_OK) {
            m_fail(p, KW_I2C_FAIL_CHECK);
            w_scratch(p, x, PH_REFUSE);
            return KW_I2C_T_NACK;
        }
    }
    if ((l->flags & KW_I2C_L_AT_END) && !last) {
        w_scratch(p, x, PH_PEND);
        p->n = (uint16_t)n;
        return KW_I2C_T_ACK;
    }
    if (l->mem != NULL) {
        uint8_t *mem = (uint8_t *)l->mem + (p->sub - l->sub) * l->len;

        memcpy(mem, data, n);
        data = mem;
    }
    r = m_verdict(p, l->len != 0u || (l->flags & KW_I2C_L_COUNT) ? m_act(p, KW_I2C_OP_WRITE, data, n) :
                                                                  m_act(p, KW_I2C_OP_CMD, NULL, 0u));
    if (r < 0) {
        w_scratch(p, x, PH_REFUSE);
        return r;
    }
    if (!m_noinc(m, l)) {
        p->sub++;
        m_seek(p);
    }
    if (!last)
        w_begin(p, x);
    return r;
}

/* The first n bytes of the block of a plain range are in their cells. */
static int w_run(struct kw_i2c_port *p, struct kw_i2c_txn *x, uint32_t n)
{
    int r = m_verdict(p, m_act(p, KW_I2C_OP_WRITE, x->buf, n));

    p->sub += n;
    m_seek(p);
    return r;
}

/* The sub-address is complete and p->cur its line: what follows is for it. */
static int w_named(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    int r = KW_I2C_T_ACK;

    w_begin(p, x);
    p->n = 1;
    if (p->ph == PH_CMD && (p->cur->flags & KW_I2C_L_NOW)) {
        p->n = 0;
        r = m_verdict(p, m_act(p, KW_I2C_OP_CMD, NULL, 0u));
        if (r < 0)
            w_scratch(p, x, PH_REFUSE);
    }
    return r;
}

static int ev_rx(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l = p->cur;
    uint32_t n;
    int r;

    switch (p->ph) {
    case PH_SUB:
        m_decode(p);
        if (p->cur == NULL) {
            m_fail(p, KW_I2C_FAIL_UNKNOWN);
            break;
        }
        return w_named(p, x);
    case PH_CNT:
        n = p->stage[0];
        if (n > l->len) {
            m_fail(p, KW_I2C_FAIL_LENGTH);
            break;
        }
        if (n + m_chk(m, l) == 0u)
            return w_done(p, x, 0u, 0);
        p->n = (uint16_t)n;
        x->buf = p->stage + 1;
        x->len = (uint16_t)(n + m_chk(m, l));
        p->ph = PH_DATA;
        return KW_I2C_T_ACK;
    case PH_DATA:
        return w_done(p, x, (l->flags & KW_I2C_L_COUNT) ? p->n : l->len, 0);
    case PH_RUN:                                /* full up to the last cell */
        r = w_run(p, x, x->len);
        if (r < 0)
            break;
        w_begin(p, x);
        return r;
    case PH_RO:
        m_fail(p, KW_I2C_FAIL_ACCESS);
        break;
    case PH_PAST:
        m_fail(p, KW_I2C_FAIL_UNKNOWN);
        break;
    case PH_CMD:
    case PH_PEND:
        m_fail(p, KW_I2C_FAIL_LENGTH);
        break;
    default:
        break;
    }
    w_scratch(p, x, PH_REFUSE);
    return KW_I2C_T_NACK;
}

/* A write has ended without an error, n bytes behind the last event. */
static void w_end(struct kw_i2c_port *p, struct kw_i2c_txn *x, uint32_t n)
{
    const struct kw_i2c_line *l = p->cur;
    uint32_t chk;

    switch (p->ph) {
    case PH_SUB:
        if (n != 0u)
            m_fail(p, KW_I2C_FAIL_LENGTH);
        break;
    case PH_RUN:
        if (n != 0u)
            (void)w_run(p, x, n);
        break;
    case PH_DATA:
        chk = m_chk(p->map, l);
        if ((l->flags & (KW_I2C_L_VAR | KW_I2C_L_COUNT)) == KW_I2C_L_VAR && n > chk)
            (void)w_done(p, x, n - chk, 1);
        else if (n != 0u || (l->flags & KW_I2C_L_COUNT) ||      /* also a count byte without all its data, */
                 (l->len == 0u && p->n != 0u && x->status == KW_I2C_END_STOP))  /* a command without its check bytes */
            m_fail(p, KW_I2C_FAIL_LENGTH);
        break;
    case PH_PEND:
        (void)w_done(p, x, p->n, 1);
        break;
    case PH_CMD:                                /* "sub-address, repeated START, read" is no command */
        if (p->n != 0u && x->status == KW_I2C_END_STOP)
            (void)m_verdict(p, m_act(p, KW_I2C_OP_CMD, NULL, 0u));
        break;
    default:
        break;
    }
}

/* ---- the other controller reads ------------------------------------------------------------------------------ */
/* The value of n bytes in the stage goes out. */
static void r_send(struct kw_i2c_port *p, const struct kw_i2c_line *l, uint32_t n)
{
    const struct kw_i2c_map *m = p->map;
    uint32_t cnt = (l->flags & KW_I2C_L_COUNT) ? 1u : 0u, chk = m_chk(m, l);

    if (cnt != 0u)
        p->stage[0] = (uint8_t)n;
    if (chk != 0u) {
        struct kw_i2c_acc a = { .port = p, .sub = p->sub, .data = p->stage, .len = (uint16_t)(cnt + n), .op = KW_I2C_OP_READ };

        (void)m->check(&a);
    }
    p->n = (uint16_t)(cnt + n + chk);
    p->ph = PH_RD;
}

/* A value of a->len bytes can be sent: without a count byte an empty one would look like none. */
static int r_fits(const struct kw_i2c_line *l, uint32_t n)
{
    return n <= l->len && (n != 0u || (l->flags & KW_I2C_L_COUNT));
}

/* The block for p->sub. first: the address of the read waits for it, so what cannot be read is counted. */
static int r_begin(struct kw_i2c_port *p, struct kw_i2c_txn *x, int first)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_i2c_line *l = p->cur;
    struct kw_i2c_acc a;
    int r;

    p->ph = PH_RDPAST;
    if (l == NULL || !(l->flags & KW_I2C_L_R) || (!m_is_run(m, l) && m_room(m, l) > p->stage_len)) {
        if (first)
            m_fail(p, l == NULL || (l->flags & KW_I2C_L_R) ? KW_I2C_FAIL_UNKNOWN : KW_I2C_FAIL_ACCESS);
        return KW_I2C_T_NACK;
    }
    if (m_is_run(m, l)) {
        m_run(p, x);
        p->ph = PH_RDRUN;
        return KW_I2C_T_ACK;
    }
    a.port = p;
    a.sub = p->sub;
    a.data = p->stage + ((l->flags & KW_I2C_L_COUNT) ? 1 : 0);
    a.len = l->len;
    a.op = KW_I2C_OP_READ;
    a.reserved = 0;
    if (l->mem != NULL)
        memcpy(a.data, (const uint8_t *)l->mem + (p->sub - l->sub) * l->len, l->len);
    if (l->fn != NULL) {
        r = l->fn(l, &a);
        if (r >= 0 && r != KW_I2C_T_HOLD && !r_fits(l, a.len))
            r = KW_EINVAL;
        r = m_verdict(p, r);
        if (r == KW_I2C_T_HOLD)
            p->ph = PH_RDHOLD;
        if (r != KW_I2C_T_ACK)
            return r;
    }
    r_send(p, l, a.len);
    x->buf = p->stage;
    x->len = p->n;
    return KW_I2C_T_ACK;
}

/* `sent` bytes of the block have gone out: the sub-address follows them, however far ahead the controller has fetched. */
static void r_advance(struct kw_i2c_port *p, uint32_t sent)
{
    if (sent == 0u)
        return;
    if (p->ph == PH_RD) {
        if (p->cur->flags & KW_I2C_L_SENT)
            (void)m_act(p, KW_I2C_OP_SENT, p->stage, sent);
        if (sent != p->n || m_noinc(p->map, p->cur))
            return;                             /* a value that went out in part is sent again */
        sent = 1;
    } else if (p->ph != PH_RDRUN) {
        return;
    }
    p->sub += sent;
    m_seek(p);
}

/* ---- the handler --------------------------------------------------------------------------------------------- */
static int ev_start(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    uint32_t read = (x->flags & KW_I2C_TF_READ) ? 1u : 0u;
    const struct kw_i2c_map *m = p->map;

    p->addr = (uint8_t)(x->addr << 1 | read);
    if (p->stale) {
        p->stale = 0;
        m_seek(p);
    }
    if (m->sub_len == 0u)
        m_decode(p);
    if (read)
        return r_begin(p, x, 1);
    if (m->sub_len != 0u) {
        p->ph = PH_SUB;
        x->buf = p->key;
        x->len = m->sub_len;
        return KW_I2C_T_ACK;
    }
    return w_named(p, x);
}

static void ev_end(struct kw_i2c_port *p, struct kw_i2c_txn *x)
{
    if (x->flags & KW_I2C_TF_READ) {
        r_advance(p, x->len);                   /* what went out has gone out, whatever has ended the exchange */
    } else if (x->status >= 0) {
        w_end(p, x, x->len);
    } else if (p->ph == PH_RUN) {
        p->sub += x->len;                       /* these bytes are in their cells; no action for them */
        m_seek(p);
    }
    if (x->status < 0)
        m_fail(p, KW_I2C_FAIL_ABORT);
    p->held = 0;                                /* nothing is left that could be held */
    p->ph = PH_IDLE;
}

int kw_i2c_map_event(void *port, uint32_t event, struct kw_i2c_txn *x)
{
    struct kw_i2c_port *p = port;
    int r = KW_I2C_T_ACK;
    M_LOCK(p->map);

    p->tok = x->token;
    p->held = 0;
    switch (event) {
    case KW_I2C_TEV_RX:
        r = ev_rx(p, x);
        break;
    case KW_I2C_TEV_START:
        r = ev_start(p, x);
        break;
    case KW_I2C_TEV_TX:
        r_advance(p, x->len);
        r = r_begin(p, x, 0);
        break;
    default:
        p->tok = 0;                             /* nothing can be held any more: who gets it has nobody to answer */
        ev_end(p, x);
        break;
    }
    M_UNLOCK(p->map);
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_map_event);

/* ---- answers from threads ------------------------------------------------------------------------------------ */
int kw_i2c_map_reply(struct kw_i2c_port *p, uint32_t token, int verdict, const void *data, uint32_t len)
{
    const struct kw_i2c_map *m = p->map;
    const struct kw_device *bus;
    const struct kw_i2c_line *l;
    uint32_t key = kw_spin_lock(&m->d->lock);
    int r = verdict < 0 ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    void *buf = NULL;
    uint32_t n = 0;

    if (!p->held || p->tok != token) {
        kw_spin_unlock(&m->d->lock, key);
        return KW_ENOENT;
    }
    p->held = 0;
    if (p->ph == PH_RDHOLD) {
        l = p->cur;
        if (r == KW_I2C_T_ACK && r_fits(l, len)) {
            if (len != 0u)
                memcpy(p->stage + ((l->flags & KW_I2C_L_COUNT) ? 1 : 0), data, len);
            r_send(p, l, len);
            buf = p->stage;
            n = p->n;
        } else {
            m_fail(p, KW_I2C_FAIL_REFUSED);
            r = KW_I2C_T_NACK;
            p->ph = PH_RDPAST;
        }
    } else if (r < 0) {
        m_fail(p, KW_I2C_FAIL_REFUSED);
        p->ph = PH_REFUSE;
        buf = p->key;                           /* what follows goes nowhere */
        n = 1;
    }
    bus = p->bus;                               /* behind the lock the port may be bound anew */
    kw_spin_unlock(&m->d->lock, key);
    /* Between the two locks the hold may have run out: then END has come, and this token is refused. */
    return kw_i2c_target_reply(bus, token, r, buf, n);
}
KW_EXPORT(i2c_map, kw_i2c_map_reply);

uint32_t kw_i2c_map_held(struct kw_i2c_port *p)
{
    const struct kw_i2c_map *m = p->map;
    uint32_t key = kw_spin_lock(&m->d->lock);
    uint32_t token = p->held ? p->tok : 0u;

    kw_spin_unlock(&m->d->lock, key);
    return token;
}
KW_EXPORT(i2c_map, kw_i2c_map_held);

void kw_i2c_map_get(const struct kw_i2c_map *m, void *dst, const void *mem, uint32_t len)
{
    uint32_t key = kw_spin_lock(&m->d->lock);

    memcpy(dst, mem, len);
    kw_spin_unlock(&m->d->lock, key);
}
KW_EXPORT(i2c_map, kw_i2c_map_get);

/* ---- ports --------------------------------------------------------------------------------------------------- */
/* Puts the map into the list, or takes it out when it has neither port nor added line. Both locks held. */
static void m_list(const struct kw_i2c_map *m)
{
    struct kw_i2c_map_data *d = m->d, **pd;

    if (d->map == NULL && (d->ports != NULL || d->dyn != NULL)) {
        d->map = m;
        d->next = maps;
        maps = d;
    } else if (d->map != NULL && d->ports == NULL && d->dyn == NULL) {
        for (pd = &maps; *pd != d; pd = &(*pd)->next)
            ;
        *pd = d->next;
        d->map = NULL;
    }
}

static uint32_t lock_all(const struct kw_i2c_map *m, uint32_t *key)
{
    uint32_t outer = kw_spin_lock(&maps_lock);

    *key = kw_spin_lock(&m->d->lock);
    return outer;
}

static void unlock_all(const struct kw_i2c_map *m, uint32_t outer, uint32_t key)
{
    kw_spin_unlock(&m->d->lock, key);
    kw_spin_unlock(&maps_lock, outer);
}

static void port_drop(struct kw_i2c_port *p)
{
    const struct kw_i2c_map *m = p->map;
    uint32_t key, outer = lock_all(m, &key);
    struct kw_i2c_port **pp;

    for (pp = &m->d->ports; *pp != NULL; pp = &(*pp)->next)
        if (*pp == p) {
            *pp = p->next;
            break;
        }
    p->held = 0;                                /* a late answer finds nothing */
    p->ph = PH_IDLE;
    m_list(m);
    unlock_all(m, outer, key);
}

/* The count byte can say how long the value is. */
static int line_ok(const struct kw_i2c_line *l) { return !(l->flags & KW_I2C_L_COUNT) || l->len <= 0xFFu; }

int kw_i2c_map_bind_target(struct kw_i2c_port *p, const struct kw_i2c_map *m, const struct kw_device *bus,
                           const struct kw_i2c_target *as, void *stage, uint32_t stage_len)
{
    uint32_t i, key, outer;
    int r;

    if (m->sub_len > KW_CFG_I2C_MAP_SUB_MAX || (m->sub_len > 4u && m->find == NULL) || stage_len > 0xFFFFu)
        return KW_EINVAL;
    for (i = 0; i < m->n; i++) {
        const struct kw_i2c_line *l = &m->lines[i];

        if ((i != 0u && (l->sub <= l[-1].sub || l->sub - l[-1].sub <= l[-1].span)) ||
            !line_ok(l) || (!m_is_run(m, l) && m_room(m, l) > stage_len))
            return KW_EINVAL;
    }
    /* A thread may be late with an answer to the time before: kw_i2c_map_reply() finds a map at every moment. */
    p->map = m;
    memset(&p->bus, 0, sizeof *p - offsetof(struct kw_i2c_port, bus));
    p->bus = bus;
    p->stage = stage;
    p->stage_len = (uint16_t)stage_len;
    p->tgt = *as;
    if (as->fn == NULL) {
        p->tgt.fn = kw_i2c_map_event;
        p->tgt.arg = p;
    }
    outer = lock_all(m, &key);
    m_seek(p);                                  /* sub-address 0 */
    p->next = m->d->ports;
    m->d->ports = p;
    m_list(m);
    unlock_all(m, outer, key);
    r = kw_i2c_target_register(bus, &p->tgt);
    if (r != KW_OK)
        port_drop(p);
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_map_bind_target);

int kw_i2c_map_bind(struct kw_i2c_port *p, const struct kw_i2c_map *m, const struct kw_device *bus, uint32_t addr,
                    void *stage, uint32_t stage_len)
{
    struct kw_i2c_target as = { .addr = (uint16_t)(addr <= 0x7Fu ? addr : 0xFFFFu) };       /* that one is refused */

    return kw_i2c_map_bind_target(p, m, bus, &as, stage, stage_len);
}
KW_EXPORT(i2c_map, kw_i2c_map_bind);

int kw_i2c_map_unbind(struct kw_i2c_port *p)
{
    int r = kw_i2c_target_unregister(p->bus, &p->tgt);

    if (r != KW_EISR)                           /* no event comes any more */
        port_drop(p);
    return r;
}
KW_EXPORT(i2c_map, kw_i2c_map_unbind);

/* ---- added lines --------------------------------------------------------------------------------------------- */
int kw_i2c_map_add(const struct kw_i2c_map *m, struct kw_i2c_dline *dl)
{
    const struct kw_i2c_dline *d;
    struct kw_i2c_port *p;
    uint32_t key, outer;

    if (!line_ok(&dl->line))
        return KW_EINVAL;
    outer = lock_all(m, &key);
    for (d = m->d->dyn; d != NULL; d = d->next)
        if (d == dl) {                          /* a second time would close the list to a ring */
            unlock_all(m, outer, key);
            return KW_EBUSY;
        }
    dl->next = m->d->dyn;
    m->d->dyn = dl;
    m_list(m);
    for (p = m->d->ports; p != NULL; p = p->next)
        p->stale = 1;                           /* looked up again by the next START */
    unlock_all(m, outer, key);
    return KW_OK;
}
KW_EXPORT(i2c_map, kw_i2c_map_add);

int kw_i2c_map_remove(const struct kw_i2c_map *m, struct kw_i2c_dline *dl)
{
    struct kw_i2c_map_data *d = m->d;
    uint32_t key, outer = lock_all(m, &key);
    const struct kw_i2c_target *t;
    const struct kw_device *bus;
    struct kw_i2c_dline **pp;
    struct kw_i2c_port *p;
    uint32_t busy;

    for (pp = &d->dyn; *pp != NULL && *pp != dl; pp = &(*pp)->next)
        ;
    if (*pp == NULL) {
        unlock_all(m, outer, key);
        return KW_ENOENT;
    }
    *pp = dl->next;
    m_list(m);
    unlock_all(m, outer, key);
    /* An exchange may be on the line: the controller moves bytes from or to its memory, or holds the clock for its value. (One
     * that begins on that port in this moment is refused as well.) */
    for (;;) {
        key = kw_spin_lock(&d->lock);
        for (p = d->ports; p != NULL && p->cur != &dl->line; p = p->next)
            ;
        if (p == NULL)
            break;
        busy = p->ph != PH_IDLE;
        p->ph = PH_IDLE;                        /* an event that comes before the cut is refused */
        p->held = 0;
        p->cur = NULL;
        m_seek(p);
        bus = p->bus;
        t = &p->tgt;                            /* only compared: the port may be unbound meanwhile */
        kw_spin_unlock(&d->lock, key);
        if (busy)
            (void)kw_i2c_target_cut(bus, t);
    }
    kw_spin_unlock(&d->lock, key);
    return KW_OK;
}
KW_EXPORT(i2c_map, kw_i2c_map_remove);

#if KW_CFG_MODULES
static int in_range(const void *a, uintptr_t lo, uintptr_t hi) { return (uintptr_t)a - lo < hi - lo; }

static int line_in(const struct kw_i2c_dline *dl, uintptr_t lo, uintptr_t hi)
{
    const struct kw_i2c_line *l = &dl->line;

    return in_range(dl, lo, hi) || in_range((const void *)(uintptr_t)l->fn, lo, hi) || in_range(l->obj, lo, hi) ||
           in_range(l->mem, lo, hi);
}

static int port_in(const struct kw_i2c_port *p, uintptr_t lo, uintptr_t hi)
{
    return in_range(p, lo, hi) || in_range(p->map, lo, hi) || in_range(p->stage, lo, hi) || in_range(p->tgt.arg, lo, hi) ||
           in_range((const void *)(uintptr_t)p->tgt.fn, lo, hi);
}

uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi)
{
    const struct kw_i2c_map *m;
    struct kw_i2c_map_data *d;
    struct kw_i2c_dline *dl;
    struct kw_i2c_port *p;
    uint32_t n = 0, key, outer;

    for (;;) {                                  /* one at a time: the calls below take the locks themselves */
        m = NULL;
        dl = NULL;
        p = NULL;
        outer = kw_spin_lock(&maps_lock);
        for (d = maps; d != NULL && dl == NULL && p == NULL; d = d->next) {
            m = d->map;
            key = kw_spin_lock(&d->lock);
            for (dl = d->dyn; dl != NULL && !line_in(dl, lo, hi) && !in_range(m, lo, hi); dl = dl->next)
                ;
            for (p = d->ports; p != NULL && !port_in(p, lo, hi); p = p->next)
                ;
            kw_spin_unlock(&d->lock, key);
        }
        kw_spin_unlock(&maps_lock, outer);
        if (dl != NULL)
            (void)kw_i2c_map_remove(m, dl);
        else if (p != NULL)
            (void)kw_i2c_map_unbind(p);
        else
            return n;
        n++;
    }
}
#endif

/* ---- ready-made actions -------------------------------------------------------------------------------------- */
/* 1: nothing to do for this access. */
static int act_skip(const struct kw_i2c_line *l, const struct kw_i2c_acc *a)
{
    return a->op == KW_I2C_OP_SENT || (a->op == KW_I2C_OP_READ && !(l->flags & KW_I2C_L_HOLD));
}

static int act_result(const struct kw_i2c_line *l, int r)
{
    return r < 0 ? r : (l->flags & KW_I2C_L_HOLD) ? KW_I2C_T_HOLD : KW_OK;
}

int kw_i2c_act_sem(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    if (act_skip(l, a))
        return KW_OK;
    (void)kw_sem_give(l->obj);
    return act_result(l, KW_OK);
}
KW_EXPORT(i2c_map, kw_i2c_act_sem);

int kw_i2c_act_notify(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    return act_skip(l, a) ? KW_OK : act_result(l, kw_thread_notify(l->obj, l->aux));
}
KW_EXPORT(i2c_map, kw_i2c_act_notify);

int kw_i2c_act_evt(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    return act_skip(l, a) ? KW_OK : act_result(l, kw_evt_set(l->obj, l->aux));
}
KW_EXPORT(i2c_map, kw_i2c_act_evt);

#if KW_CFG_WORKQ
int kw_i2c_act_work(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    if (act_skip(l, a))
        return KW_OK;
    (void)kw_work_submit(&kw_sys_workq, l->obj);
    return act_result(l, KW_OK);
}
KW_EXPORT(i2c_map, kw_i2c_act_work);
#endif

_Static_assert(KW_CFG_I2C_REC_MAX >= sizeof(struct kw_i2c_rec), "KW_CFG_I2C_REC_MAX: no room for the head of a message");

int kw_i2c_act_msgq(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    union { struct kw_i2c_rec rec; uint8_t raw[KW_CFG_I2C_REC_MAX]; } u;
    uint32_t n = a->op == KW_I2C_OP_WRITE ? a->len : 0u;
    uint32_t item = kw_msgq_item_size(l->obj);

    if (act_skip(l, a))
        return KW_OK;
    if (item > sizeof u || offsetof(struct kw_i2c_rec, data) + n > item)
        return KW_EINVAL;
    u.rec.port = a->port;
    u.rec.token = (l->flags & KW_I2C_L_HOLD) ? a->port->tok : 0u;
    u.rec.sub = a->sub;
    u.rec.len = a->len;
    u.rec.op = a->op;
    u.rec.reserved = 0;
    if (n != 0u)
        memcpy(u.raw + offsetof(struct kw_i2c_rec, data), a->data, n);
    return act_result(l, kw_msgq_send(l->obj, &u, KW_NO_WAIT));
}
KW_EXPORT(i2c_map, kw_i2c_act_msgq);

/* ---- ready-made checks --------------------------------------------------------------------------------------- */
int kw_i2c_check_sum8(const struct kw_i2c_acc *a)
{
    const struct kw_i2c_port *p = a->port;
    uint32_t i, s = 0;

    for (i = 0; i < p->map->sub_len; i++)
        s += p->key[i];
    for (i = 0; i < a->len; i++)
        s += a->data[i];
    if (a->op == KW_I2C_OP_READ) {
        a->data[a->len] = (uint8_t)(0u - s);
        return KW_OK;
    }
    return ((s + a->data[a->len]) & 0xFFu) == 0u ? KW_OK : KW_EIO;
}
KW_EXPORT(i2c_map, kw_i2c_check_sum8);

/* CRC-8, polynomial 0x07, four bits at a time: 16 bytes of table. */
static uint32_t crc8(uint32_t crc, const uint8_t *data, uint32_t len)
{
    static const uint8_t t[16] = { 0x00, 0x07, 0x0E, 0x09, 0x1C, 0x1B, 0x12, 0x15,
                                    0x38, 0x3F, 0x36, 0x31, 0x24, 0x23, 0x2A, 0x2D };

    while (len-- != 0u) {
        crc ^= *data++;
        crc = (crc << 4 & 0xF0u) ^ t[crc >> 4];
        crc = (crc << 4 & 0xF0u) ^ t[crc >> 4];
    }
    return crc;
}

int kw_i2c_check_pec(const struct kw_i2c_acc *a)
{
    const struct kw_i2c_port *p = a->port;
    uint32_t sub_len = p->map->sub_len, crc = 0;
    uint8_t out = p->addr & 0xFEu;

    if (sub_len != 0u) {
        crc = crc8(0u, &out, 1u);
        crc = crc8(crc, p->key, sub_len);
    }
    if (a->op == KW_I2C_OP_READ || sub_len == 0u)
        crc = crc8(crc, &p->addr, 1u);
    crc = crc8(crc, a->data, a->len);
    if (a->op == KW_I2C_OP_READ) {
        a->data[a->len] = (uint8_t)crc;
        return KW_OK;
    }
    return crc == a->data[a->len] ? KW_OK : KW_EIO;
}
KW_EXPORT(i2c_map, kw_i2c_check_pec);
KW_EXPORT_HEADER(i2c_map, "kw/drivers/i2c_map.h");
#endif /* KW_CFG_I2C_MAP */
