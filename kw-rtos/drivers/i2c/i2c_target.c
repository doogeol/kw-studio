/* Class core "i2c", target role: which own addresses exist, the exchange that is running, holds of the clock.
 *
 * bus.irq_lock guards all of it. The handler of the driver holds it from its first register access to its last one, so the
 * handler of a target runs with it held, and a thread that has it knows that no handler is anywhere. The lock is the
 * outermost one: behind it come the lock of the frames (i2c_map.c) and those of the kernel. */
#include <kw/drivers/i2c.h>
#include <kw/class.h>
#include <kw/kw_export.h>
#include "devicetree_generated.h"

#if KW_CFG_I2C_TARGET
/* The token that the handler has seen never matches again. */
static void t_new_token(struct kw_i2c_bus *b)
{
    if (++b->t.token == 0u)
        b->t.token = 1u;
}

/* The hold is over. */
static void t_unhold(struct kw_i2c_bus *b)
{
    b->t.st &= (uint8_t)~KW_I2C_TST_HELD;
    t_new_token(b);
    (void)kw_timer_stop(&b->hold);
}

/* The answer r to event ev takes effect; it is not KW_I2C_T_HOLD. Returns ACK or NACK for the driver. */
static int t_apply(struct kw_i2c_bus *b, uint32_t ev, int r)
{
    struct kw_i2c_txn *x = &b->t;

    if (ev == KW_I2C_TEV_RX)
        return r < 0 ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    x->pos = 0;
    if (ev == KW_I2C_TEV_START) {
        if (r >= 0)
            return KW_I2C_T_ACK;
        x->st = KW_I2C_TST_DEAD;
        x->len = 0;
        b->tstat.refused++;
        return KW_I2C_T_NACK;
    }
    if (r >= 0 && x->len != 0u)
        return KW_I2C_T_ACK;
    x->st = KW_I2C_TST_MUTE;
    x->len = 0;
    return KW_I2C_T_NACK;
}

/* Calls the handler for ev and lets its answer take effect. */
static int t_call(struct kw_i2c_bus *b, uint32_t ev)
{
    struct kw_i2c_txn *x = &b->t;
    const struct kw_i2c_target *t = b->tgt[x->slot];
    int r = t->fn(t->arg, ev, x);

    if (r == KW_I2C_T_HOLD) {
        if (b->tcaps & KW_I2C_TCAP_HOLD) {
            uint32_t ticks = KW_MS(t->hold_ms != 0u ? t->hold_ms : KW_CFG_I2C_TARGET_HOLD_MS) + 1u;

            x->st |= KW_I2C_TST_HELD;
            b->held_ev = (uint8_t)ev;
            b->hold_end = (uint32_t)kw_tick_get() + ticks;
            (void)kw_timer_start(&b->hold, ticks, 0u);
            return KW_I2C_T_HOLD;
        }
        if (ev != KW_I2C_TEV_START)         /* that one is counted below */
            b->tstat.refused++;
        r = KW_I2C_T_NACK;
    }
    return t_apply(b, ev, r);
}

/* ---- for the handler of the driver ----------------------------------------------------------------------- */
int kw_i2c_target_start(const struct kw_device *dev, uint32_t slot, uint32_t addr, uint32_t flags)
{
    struct kw_i2c_bus *b = dev->data;
    struct kw_i2c_txn *x = &b->t;

    if (x->st != KW_I2C_TST_IDLE)                   /* the address was refused, or the controller does not report the end */
        kw_i2c_target_end(dev, KW_I2C_END_RESTART, 0u);
    x->pos = 0;
    x->count = 0;
    x->addr = (uint8_t)addr;
    x->flags = (uint8_t)flags;
    x->slot = (uint8_t)slot;
    x->buf = &x->one;
    x->len = (flags & KW_I2C_TF_READ) ? 0u : 1u;
    if (slot >= b->tslots || b->tgt[slot] == NULL) {        /* unregistered since the controller saw it */
        x->st = KW_I2C_TST_DEAD;
        x->len = 0;
        return KW_I2C_T_NACK;
    }
    x->st = KW_I2C_TST_OPEN;
    return t_call(b, KW_I2C_TEV_START);
}

int kw_i2c_target_rx_block(const struct kw_device *dev, uint32_t byte)
{
    struct kw_i2c_bus *b = dev->data;
    struct kw_i2c_txn *x = &b->t;

    if (x->st != KW_I2C_TST_OPEN || x->len == 0u)
        return KW_I2C_T_NACK;
    x->buf[x->pos] = (uint8_t)byte;
    x->count = (uint16_t)(x->count + x->len);
    x->pos = 0;
    return t_call(b, KW_I2C_TEV_RX);
}

int kw_i2c_target_tx_block(const struct kw_device *dev)
{
    struct kw_i2c_bus *b = dev->data;
    struct kw_i2c_txn *x = &b->t;
    int r;

    if (x->st == KW_I2C_TST_OPEN) {
        x->count = (uint16_t)(x->count + x->len);
        r = t_call(b, KW_I2C_TEV_TX);
        if (r == KW_I2C_T_HOLD)
            return KW_I2C_TX_HOLD;
        if (r == KW_I2C_T_ACK) {
            x->pos = 1;
            return x->buf[0];
        }
    }
    b->tstat.fill++;
    return 0xFF;
}

/* The one END of an exchange. n: bytes of the present block. */
static void t_tell_end(struct kw_i2c_bus *b, int status, uint32_t n)
{
    struct kw_i2c_txn *x = &b->t;
    const struct kw_i2c_target *t = b->tgt[x->slot];

    x->count = (uint16_t)(x->count + n);
    x->len = (uint16_t)n;
    x->status = (int8_t)status;
    (void)t->fn(t->arg, KW_I2C_TEV_END, x);
    t_new_token(b);             /* a handler that has passed it on all the same does not answer the next exchange with it */
}

void kw_i2c_target_end(const struct kw_device *dev, int status, uint32_t unsent)
{
    struct kw_i2c_bus *b = dev->data;
    struct kw_i2c_txn *x = &b->t;
    uint32_t n = x->pos;
    int tell = kw_i2c_target_active(b);

    if (x->st == KW_I2C_TST_IDLE)
        return;
    if (x->st & KW_I2C_TST_HELD) {                     /* only an error ends an exchange whose clock is held */
        t_unhold(b);
        n = 0;                              /* its block was reported, or never began */
    }
    x->st = KW_I2C_TST_IDLE;
    if (status < 0)
        b->tstat.errors++;
    if (tell) {
        if (x->flags & KW_I2C_TF_READ)
            n = n > unsent ? n - unsent : 0u;
        t_tell_end(b, status, n);
    }
    x->pos = 0;
    x->len = 0;
}

/* ---- holds ------------------------------------------------------------------------------------------------ */
/* The rest of the exchange is refused and its buffers are not touched again; a clock that is held is let go. tell: the handler
 * gets END with KW_ETIMEOUT. irq_lock held. */
static void t_break(const struct kw_device *dev, int tell)
{
    struct kw_i2c_bus *b = dev->data;
    struct kw_i2c_txn *x = &b->t;
    uint32_t held = x->st & KW_I2C_TST_HELD;

    if (held)
        t_unhold(b);
    if (tell)
        t_tell_end(b, KW_ETIMEOUT, 0u);
    x->st = KW_I2C_TST_DEAD;
    x->pos = 0;
    x->len = 0;
    if (held)
        kw_i2c_ctlr_target_resume(dev, KW_I2C_T_NACK);
}

static void t_hold_expired(void *arg)
{
    const struct kw_device *dev = arg;
    struct kw_i2c_bus *b = dev->data;
    uint32_t key = kw_drv_spin_lock(&b->irq_lock);

    /* Since the timer has run out a reply may have ended that hold, and another one may have begun. */
    if ((b->t.st & KW_I2C_TST_HELD) && (int32_t)((uint32_t)kw_tick_get() - b->hold_end) >= 0) {
        b->tstat.hold_timeout++;
        t_break(dev, 1);
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
}

int kw_i2c_target_reply(const struct kw_device *bus, uint32_t token, int verdict, void *buf, uint32_t len)
{
    struct kw_i2c_bus *b = bus->data;
    int r = KW_ENOENT;
    uint32_t key;

    if (verdict == KW_I2C_T_HOLD || len > 0xFFFFu)
        return KW_EINVAL;
    if (b == NULL)                          /* a device that no driver has ever served */
        return KW_ENOENT;
    key = kw_drv_spin_lock(&b->irq_lock);
    if ((b->t.st & KW_I2C_TST_HELD) && b->t.token == token) {
        t_unhold(b);
        if (buf != NULL) {
            b->t.buf = buf;
            b->t.len = (uint16_t)len;
        }
        kw_i2c_ctlr_target_resume(bus, t_apply(b, b->held_ev, verdict));
        r = KW_OK;
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
    return r;
}
KW_EXPORT(i2c, kw_i2c_target_reply);

int kw_i2c_target_cut(const struct kw_device *bus, const struct kw_i2c_target *t)
{
    struct kw_i2c_bus *b = bus->data;
    int r = KW_ENOENT;
    uint32_t key;

    if (b == NULL || t == NULL)
        return KW_ENOENT;
    key = kw_drv_spin_lock(&b->irq_lock);
    if (kw_i2c_target_active(b) && b->tgt[b->t.slot] == t) {
        t_break(bus, 0);
        r = KW_OK;
    }
    kw_drv_spin_unlock(&b->irq_lock, key);
    return r;
}
KW_EXPORT(i2c, kw_i2c_target_cut);

int kw_i2c_target_get_stats(const struct kw_device *bus, struct kw_i2c_tstat *out)
{
    struct kw_i2c_bus *b = bus->data;
    uint32_t key;

    if (b == NULL)
        return KW_ENODEV;
    key = kw_drv_spin_lock(&b->irq_lock);
    *out = b->tstat;
    kw_drv_spin_unlock(&b->irq_lock, key);
    return KW_OK;
}
KW_EXPORT(i2c, kw_i2c_target_get_stats);

/* ---- registration ------------------------------------------------------------------------------------------ */
void kw_i2c_target_init(const struct kw_device *dev, uint32_t tcaps, uint32_t slots)
{
    struct kw_i2c_bus *b = dev->data;

    if (b->t.bus == NULL) {                 /* the class part is new; else timer and token stay as they are */
        b->t.bus = dev;
        b->t.token = 1u;
        kw_timer_init(&b->hold, t_hold_expired, (void *)(uintptr_t)dev);
    }
    b->tcaps = (uint8_t)tcaps;
    b->tslots = (uint8_t)(slots > KW_CFG_I2C_TARGET_SLOTS ? KW_CFG_I2C_TARGET_SLOTS : slots);
    b->t.st = KW_I2C_TST_IDLE;
}

int kw_i2c_target_suspend(const struct kw_device *dev)
{
    const struct kw_i2c_bus *b = dev->data;
    uint32_t i;

    if (b->nreg == 0u)
        return 0;
    if (kw_i2c_target_active(b))
        return KW_EBUSY;
    for (i = 0; i < b->tslots; i++)
        if (b->tgt[i] != NULL && !(b->tgt[i]->flags & KW_I2C_TGT_WAKE))
            return KW_EBUSY;
    return 1;
}

/* What a controller must be able to do for t. */
static uint32_t t_needs(const struct kw_i2c_target *t)
{
    return (t->mask != 0u ? KW_I2C_TCAP_MASK : 0u) | ((t->flags & KW_I2C_TGT_GENCALL) ? KW_I2C_TCAP_GENCALL : 0u) |
           ((t->flags & KW_I2C_TGT_WAKE) ? KW_I2C_TCAP_WAKE : 0u);
}

/* A general call is meant for t: it asked for it, or address 0 is one of its own. */
static int t_general(const struct kw_i2c_target *t)
{
    return (t->flags & KW_I2C_TGT_GENCALL) || (t->addr & ~(uint32_t)t->mask) == 0u;
}

int kw_i2c_target_register(const struct kw_device *bus, const struct kw_i2c_target *t)
{
    struct kw_i2c_bus *b = bus->data;
    uint32_t i, slot, key;
    int r;

    if (t == NULL || t->fn == NULL || t->addr > 0x7Fu || t->mask > 0x7Fu ||
        (t->flags & ~(KW_I2C_TGT_GENCALL | KW_I2C_TGT_WAKE)) != 0u)
        return KW_EINVAL;
    r = kw_i2c_lock(bus);
    if (r != KW_OK)
        return r;
    if (b->tslots == 0u || (t_needs(t) & ~(uint32_t)b->tcaps) != 0u)
        r = KW_ENOTSUP;
    for (i = slot = b->tslots; r == KW_OK && i-- > 0u; ) {
        const struct kw_i2c_target *o = b->tgt[i];

        if (o == NULL)
            slot = i;                       /* the lowest free one */
        else if (o == t || ((o->addr ^ t->addr) & ~(uint32_t)(o->mask | t->mask)) == 0u ||
                 (t_general(o) && t_general(t)))
            r = KW_EBUSY;                   /* two would answer to one address */
    }
    if (r == KW_OK && slot == b->tslots)
        r = KW_ENOMEM;
    if (r == KW_OK)
        r = kw_dev_get(bus);                /* until t_drop(): the driver stays */
    if (r == KW_OK) {
        key = kw_drv_spin_lock(&b->irq_lock);
        b->tgt[slot] = t;                   /* before the first event can come */
        kw_drv_spin_unlock(&b->irq_lock, key);
        r = kw_i2c_ctlr_target_set(bus, slot, t);
        if (r == KW_OK) {
            b->nreg++;
        } else {
            b->tgt[slot] = NULL;
            kw_dev_put(bus);
        }
    }
    kw_i2c_unlock(bus);
    return r;
}
KW_EXPORT(i2c, kw_i2c_target_register);

static int in_range(uintptr_t a, uintptr_t lo, uintptr_t hi) { return a - lo < hi - lo; }

/* Unregisters the target `one` or, if it is NULL, each that lies in [lo, hi) or refers to it. Their number, or KW_EISR. */
static int t_drop(const struct kw_device *bus, const struct kw_i2c_target *one, uintptr_t lo, uintptr_t hi)
{
    struct kw_i2c_bus *b = bus->data;
    uint32_t i, key;
    int n = 0, r;

    /* A bus with a target has been probed, so its mutex exists. Its state is not asked: a suspended one may have targets. */
    if (b == NULL || b->nreg == 0u)
        return 0;
    r = kw_drv_mutex_lock(&b->lock);
    if (r != KW_OK)
        return r;
    for (i = 0; i < b->tslots; i++) {
        const struct kw_i2c_target *t = b->tgt[i];

        if (t == NULL || (one != NULL ? t != one : !in_range((uintptr_t)t, lo, hi) && !in_range((uintptr_t)t->fn, lo, hi) &&
                                                   !in_range((uintptr_t)t->arg, lo, hi)))
            continue;
        key = kw_drv_spin_lock(&b->irq_lock);
        if (b->t.slot == i && kw_i2c_target_active(b))
            t_break(bus, 0);
        b->tgt[i] = NULL;                   /* from here on nobody is called, whatever still comes for this address */
        kw_drv_spin_unlock(&b->irq_lock, key);
        (void)kw_i2c_ctlr_target_set(bus, i, NULL);
        b->nreg--;
        kw_dev_put(bus);
        n++;
    }
    kw_drv_mutex_unlock(&b->lock);
    return n;
}

int kw_i2c_target_unregister(const struct kw_device *bus, const struct kw_i2c_target *t)
{
    int n = t != NULL ? t_drop(bus, t, 0u, 0u) : 0;

    return n > 0 ? KW_OK : n < 0 ? n : KW_ENOENT;
}
KW_EXPORT(i2c, kw_i2c_target_unregister);

#if KW_CFG_MODULES
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t i, n = 0;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        if (kw_dev_class[i] == KW_CLASS_I2C) {
            int k = t_drop(kw_devices[i], NULL, lo, hi);

            n += k > 0 ? (uint32_t)k : 0u;
        }
    return n;
}
#endif

/* ---- drivers in modules ------------------------------------------------------------------------------------- */
#if KW_CFG_DRIVER_MODULES
KW_EXPORT(i2c_drv, kw_i2c_target_init);
KW_EXPORT(i2c_drv, kw_i2c_target_start);
KW_EXPORT(i2c_drv, kw_i2c_target_rx_block);
KW_EXPORT(i2c_drv, kw_i2c_target_tx_block);
KW_EXPORT(i2c_drv, kw_i2c_target_end);
KW_EXPORT(i2c_drv, kw_i2c_target_suspend);
#endif
#endif /* KW_CFG_I2C_TARGET */
