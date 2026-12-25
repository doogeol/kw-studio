/* Driver xi2c: an I2C controller whose engine sends or receives one byte per command. THE IP IS INVENTED, see xi2c.h.
 *
 * A thread starts a chain of commands, one message or one STOP, and waits; the interrupt handler gives the engine the next
 * command until the chain ends. At most one command is in flight. Every command is written under irq_lock while the engine
 * is idle, and its end is taken by the handler only, never by a poll beside it.
 *
 * In the target role the IP holds the clock until each of its questions is answered, so no byte is ever lost, however late
 * the handler comes. */
#include "i2c/xi2c.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xi2c.h>
#include <kw/reg.h>

/* xi2c_data.state */
enum { ST_IDLE, ST_ADDR, ST_WRITE, ST_READ, ST_STOP };

#define BUS_FREE_US  1000u          /* wait for another controller on the bus; a longer one is the caller's decision */
#define CAUSES       (XI2C_ST_DONE | XI2C_ST_ARB)
#define TGT_ENDS     (XI2C_ST_T_STOP | XI2C_ST_T_RS | XI2C_ST_T_ERR)
#define TGT_WAITS    (XI2C_ST_T_ADDR | XI2C_ST_T_RX | XI2C_ST_T_TX)

static uintptr_t xi2c_base(const struct kw_device *dev) { return ((const struct xi2c_cfg *)dev->cfg)->res.base; }

/* ---- target role ----------------------------------------------------------------------------------------- */
#if KW_CFG_I2C_TARGET
enum { HELD_NONE, HELD_ADDR, HELD_RX, HELD_TX };       /* xi2c_data.held */

/* Keeps the clock: the cause stays set, so its interrupt is off until the answer comes. */
static void __attribute__((noinline)) xi2c_hold(const struct kw_device *dev, uint8_t what)
{
    struct xi2c_data *d = dev->data;

    d->held = what;
    d->ctrl &= ~XI2C_CTRL_TIE;
    kw_reg_write32(xi2c_base(dev) + XI2C_CTRL, d->ctrl);
}

static inline void xi2c_send(const struct kw_device *dev)
{
    int v = kw_i2c_target_tx(dev);

    if (v == KW_I2C_TX_HOLD)
        xi2c_hold(dev, HELD_TX);
    else
        kw_reg_write32(xi2c_base(dev) + XI2C_TDATA, (uint32_t)v);
}

static inline void xi2c_answer(const struct kw_device *dev, uint8_t what, int verdict)
{
    if (verdict == KW_I2C_T_HOLD)
        xi2c_hold(dev, what);
    else
        kw_reg_write32(xi2c_base(dev) + XI2C_TACK, verdict < 0);
}

static void xi2c_target_resume(const struct kw_device *dev, int verdict)
{
    struct xi2c_data *d = dev->data;
    uint8_t what = d->held;

    /* Behind an error nobody waits for the answer any more: it would go to the address that comes next. The handler is about
     * to report the end. */
    if (!(kw_reg_read32(xi2c_base(dev) + XI2C_STATUS) & TGT_ENDS)) {
        if (what == HELD_TX)
            xi2c_send(dev);
        else
            xi2c_answer(dev, what, verdict);
    }
    d->held = HELD_NONE;
    d->ctrl |= XI2C_CTRL_TIE;
    kw_reg_write32(xi2c_base(dev) + XI2C_CTRL, d->ctrl);
}

/* An exchange ends or begins: STATUS st has a bit of TGT_ENDS or T_ADDR. The end is reported first. Returns 1 if there was
 * something to do. Not inlined: the way of a byte through the handler stays short. */
static int __attribute__((noinline)) xi2c_edge(const struct kw_device *dev, uint32_t st)
{
    struct xi2c_data *d = dev->data;
    uintptr_t base = xi2c_base(dev);

    if (st & TGT_ENDS) {
        kw_reg_write32(base + XI2C_STATUS, st & TGT_ENDS);
        kw_i2c_target_end(dev, (st & XI2C_ST_T_ERR) ? KW_EIO : (st & XI2C_ST_T_STOP) ? KW_I2C_END_STOP : KW_I2C_END_RESTART,
                          (st & XI2C_ST_T_DROP) ? 1u : 0u);
        if (d->held != HELD_NONE) {         /* an error while the clock was held: the next address is to be seen again */
            d->held = HELD_NONE;
            d->ctrl |= XI2C_CTRL_TIE;
            kw_reg_write32(base + XI2C_CTRL, d->ctrl);
        }
    } else if (d->held != HELD_NONE) {
        return 0;                           /* that address belongs to target_resume() */
    }
    if (st & XI2C_ST_T_ADDR)
        xi2c_answer(dev, HELD_ADDR,
                    kw_i2c_target_start(dev, XI2C_ST_T_SLOT(st), XI2C_ST_T_MATCH(st),
                                        ((st & XI2C_ST_T_READ) ? KW_I2C_TF_READ : 0u) |
                                        ((st & XI2C_ST_T_RSA) ? KW_I2C_TF_RESTART : 0u) |
                                        ((st & XI2C_ST_T_GC) ? KW_I2C_TF_GENCALL : 0u)));
    return 1;
}

/* Part of the handler, irq_lock held. st: STATUS. Returns 1 if there was something to do. */
static inline int xi2c_target(const struct kw_device *dev, uint32_t st)
{
    const struct xi2c_data *d = dev->data;

    if (st & (TGT_ENDS | XI2C_ST_T_ADDR))
        return xi2c_edge(dev, st);
    if (!(st & TGT_WAITS) || d->held != HELD_NONE)      /* what is held belongs to target_resume() */
        return 0;
    if (st & XI2C_ST_T_RX)
        xi2c_answer(dev, HELD_RX, kw_i2c_target_rx(dev, kw_reg_read32(xi2c_base(dev) + XI2C_TDATA)));
    else
        xi2c_send(dev);
    return 1;
}

static int xi2c_target_set(const struct kw_device *dev, uint32_t slot, const struct kw_i2c_target *t)
{
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->bus.irq_lock);
    uint32_t own = 0u;

    if (t != NULL) {
        own = XI2C_OWN_ON | t->addr | (uint32_t)t->mask << 8 | ((t->flags & KW_I2C_TGT_GENCALL) ? XI2C_OWN_GC : 0u);
        d->own |= (uint8_t)(1u << slot);
        d->ctrl |= d->held != HELD_NONE ? XI2C_CTRL_TGT_EN : XI2C_CTRL_TGT_EN | XI2C_CTRL_TIE;
    } else {
        d->own &= (uint8_t)~(1u << slot);
        if (d->own == 0u)
            d->ctrl &= ~XI2C_CTRL_TGT_EN;   /* TIE stays for the rest of an exchange */
    }
    if (d->on) {                            /* else resume() does it: the registers have no clock */
        kw_reg_write32(xi2c_base(dev) + XI2C_OWN(slot), own);
        kw_reg_write32(xi2c_base(dev) + XI2C_CTRL, d->ctrl);
    }
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    return KW_OK;
}
#endif

/* ---- controller role ---------------------------------------------------------------------------------------- */
/* Ends the chain. irq_lock held. */
static void xi2c_finish(struct xi2c_data *d, int result)
{
    d->result = (int8_t)result;
    d->state = ST_IDLE;
    kw_drv_wake(&d->wait);
}

/* The command of the chain has ended with STATUS st: gives the next one, or ends the chain. irq_lock held. */
static void __attribute__((noinline)) xi2c_next(const struct kw_device *dev, uint32_t st)
{
    struct xi2c_data *d = dev->data;
    const struct kw_i2c_msg *m = d->msg;
    uintptr_t base = xi2c_base(dev);

    kw_reg_write32(base + XI2C_STATUS, st & CAUSES);    /* exactly what was seen */
    if (d->state == ST_IDLE)                            /* nobody waits for it */
        return;
    if (st & XI2C_ST_ARB) {
        xi2c_finish(d, KW_EAGAIN);
        return;
    }
    if (d->state == ST_STOP) {
        xi2c_finish(d, KW_OK);
        return;
    }
    if (d->state != ST_READ && (st & XI2C_ST_NACK)) {
        xi2c_finish(d, d->state == ST_ADDR ? KW_ENODEV : KW_EIO);
        return;
    }
    if (d->state == ST_READ)
        m->buf[d->pos] = (uint8_t)kw_reg_read32(base + XI2C_DATA);
    if (d->state == ST_ADDR)
        d->state = (m->flags & KW_I2C_M_READ) ? ST_READ : ST_WRITE;
    else
        d->pos++;
    if (d->pos == m->len) {
        xi2c_finish(d, KW_OK);
    } else if (d->state == ST_READ) {
        kw_reg_write32(base + XI2C_CMD, d->pos + 1u == m->len ? XI2C_CMD_READ | XI2C_CMD_NACK : XI2C_CMD_READ);
    } else {
        kw_reg_write32(base + XI2C_DATA, m->buf[d->pos]);
        kw_reg_write32(base + XI2C_CMD, XI2C_CMD_WRITE);
    }
}

/* Interrupt handler; kw_drv_wait() calls it for polling, too. The lines go off only when suspend() has returned: an entry that
 * began before may stand in front of the lock until the block has no clock any more. */
static int xi2c_isr(const struct kw_device *dev)
{
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->bus.irq_lock);
    uint32_t st;
    int work = 0;

    if (!d->on) {                                   /* suspended meanwhile; an address that was seen waits for resume() */
        kw_drv_spin_unlock(&d->bus.irq_lock, key);
        return 1;
    }
    st = kw_reg_read32(xi2c_base(dev) + XI2C_STATUS);
#if KW_CFG_I2C_TARGET
    work = xi2c_target(dev, st);
#endif
    if (st & CAUSES) {
        xi2c_next(dev, st);
        work = 1;
    }
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    return work;
}

/* Runs one chain that begins with cmd: a message (state ST_ADDR; data: the address byte) or a STOP (ST_STOP). Bus lock
 * held. The result of the chain; KW_ETIMEOUT or KW_EISR: the engine was stopped and has released the lines. */
static int xi2c_run(const struct kw_device *dev, uint8_t state, const struct kw_i2c_msg *msg, uint32_t data, uint32_t cmd,
                    uint32_t limit_us)
{
    struct xi2c_data *d = dev->data;
    uintptr_t base = xi2c_base(dev);
    uint32_t key = kw_drv_spin_lock(&d->bus.irq_lock);
    int r;

    d->msg = msg;
    d->pos = 0;
    d->state = state;
    kw_drv_wait_prepare(&d->wait, dev);
    if (state == ST_ADDR)
        kw_reg_write32(base + XI2C_DATA, data);
    kw_reg_write32(base + XI2C_CMD, cmd);
    kw_drv_spin_unlock(&d->bus.irq_lock, key);

    r = kw_drv_wait(&d->wait, dev, xi2c_isr, limit_us);
    if (r == KW_OK)
        return d->result;
    /* The command may still be running, and the handler may be about to give the next one. */
    key = kw_drv_spin_lock(&d->bus.irq_lock);
    d->state = ST_IDLE;
    kw_reg_write32(base + XI2C_CMD, XI2C_CMD_ABORT);
    kw_reg_write32(base + XI2C_STATUS, CAUSES);         /* also of a command that ended in between */
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    return r;
}

static int xi2c_stop(const struct kw_device *dev)
{
    struct xi2c_data *d = dev->data;
    int r = xi2c_run(dev, ST_STOP, NULL, 0u, XI2C_CMD_STOP, 4u * d->bus.byte_us);

    d->need_stop = r != KW_OK;
    return r;
}

static int xi2c_xfer(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num)
{
    struct xi2c_data *d = dev->data;
    uintptr_t status = xi2c_base(dev) + XI2C_STATUS;
    uint32_t i;
    int r = KW_OK, s;

    if (d->need_stop && xi2c_stop(dev) != KW_OK)
        return KW_EBUSY;                            /* the clock line is still held */
    if ((kw_reg_read32(status) & XI2C_ST_BUSBUSY) != 0u &&
        kw_reg_poll32(status, XI2C_ST_BUSBUSY, 0u, BUS_FREE_US) != KW_OK)
        return KW_EBUSY;
    for (i = 0; i < num && r == KW_OK; i++)         /* the bus is kept in between: a repeated START */
        r = xi2c_run(dev, ST_ADDR, &msgs[i], ((uint32_t)addr << 1) | (msgs[i].flags & KW_I2C_M_READ), XI2C_CMD_START,
                     kw_i2c_msg_timeout_us(&d->bus, msgs[i].len));
    if (r != KW_EAGAIN) {                           /* after a lost arbitration the bus is not ours to end */
        s = xi2c_stop(dev);
        if (r == KW_OK)
            r = s;
    }
    return r;
}

static int xi2c_set_speed(const struct kw_device *dev, uint32_t hz)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    uint32_t rate = kw_clk_get_rate(&cfg->res.clk);
    uint32_t quarter = rate / 4u + (rate % 4u != 0u);   /* rounded up; 4 x hz might not fit */
    uint32_t div;

    if (quarter == 0u || hz == 0u)
        return KW_EINVAL;
    div = (quarter - 1u) / hz;                      /* the smallest that gives a rate of hz or less */
    if (div > XI2C_CLKDIV_MAX)
        return KW_EINVAL;
    kw_reg_write32(cfg->res.base + XI2C_CLKDIV, div);
    return KW_OK;
}

static int xi2c_recover(const struct kw_device *dev)
{
    struct xi2c_data *d = dev->data;
    int r = xi2c_run(dev, ST_STOP, NULL, 0u, XI2C_CMD_RECOVER, 20u * d->bus.byte_us);

    if (r != KW_OK)
        return r;
    if (kw_reg_read32(xi2c_base(dev) + XI2C_STATUS) & (XI2C_ST_BUSBUSY | XI2C_ST_SCLLOW))
        return KW_ETIMEOUT;                         /* no STOP came out: a line is still held */
    d->need_stop = 0;
    return KW_OK;
}

/* ---- life cycle --------------------------------------------------------------------------------------------------- */
/* Switches the IP off. Bus lock held, or nobody uses the device yet. */
static void xi2c_off(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    struct xi2c_data *d = dev->data;
    uint32_t key;

    if (!d->on)
        return;                                     /* its registers may have no clock */
    key = kw_drv_spin_lock(&d->bus.irq_lock);
    d->ctrl = 0u;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, 0u);
    kw_reg_write32(cfg->res.base + XI2C_STATUS, CAUSES | TGT_ENDS);
    d->on = 0;                                      /* before the clock goes, under the lock of the handler */
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    (void)kw_clk_disable(&cfg->res.clk);
}

/* Brings the hardware up and can be repeated: probe and resume use it. An owed STOP is forgotten: the engine is new. */
static int xi2c_hw_init(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    struct xi2c_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);
#if KW_CFG_I2C_TARGET
    uint32_t i;
#endif

    if (r != KW_OK)
        return r;
    d->on = 1;
    d->state = ST_IDLE;
    d->need_stop = 0;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, 0u);
    if (kw_reg_read32(cfg->res.base + XI2C_CTRL) != 0u) {
        xi2c_off(dev);
        return KW_ENODEV;                           /* nothing answers at this address */
    }
    kw_reg_write32(cfg->res.base + XI2C_STATUS, CAUSES | TGT_ENDS);
#if KW_CFG_I2C_TARGET
    for (i = 0; i < XI2C_OWNS; i++)
        kw_reg_write32(cfg->res.base + XI2C_OWN(i), 0u);
    d->held = HELD_NONE;
#endif
    d->ctrl = XI2C_CTRL_EN | XI2C_CTRL_IE;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, d->ctrl);
    return KW_OK;
}

#if KW_CFG_I2C_TARGET
/* Leaves nothing but the comparison of the own addresses on. Returns what kw_i2c_target_suspend() says. Bus lock held. */
static int xi2c_doze(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->bus.irq_lock);
    int r = kw_i2c_target_suspend(dev);

    if (r > 0) {
        d->ctrl = XI2C_CTRL_EN | XI2C_CTRL_TGT_EN | XI2C_CTRL_WAKE;
        kw_reg_write32(cfg->res.base + XI2C_CTRL, d->ctrl);
        d->on = 0;
    }
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    if (r > 0)
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

/* Undoes xi2c_doze(). An address that was seen meanwhile still holds the clock, and its interrupt comes now. */
static int xi2c_undoze(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    struct xi2c_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);
    uint32_t i, key;

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->bus.irq_lock);
    d->on = 1;
    for (i = 0; i < XI2C_OWNS; i++)
        if (!(d->own & (1u << i)))
            kw_reg_write32(cfg->res.base + XI2C_OWN(i), 0u);        /* unregistered meanwhile */
    d->ctrl = XI2C_CTRL_EN | XI2C_CTRL_IE | XI2C_CTRL_TGT_EN | XI2C_CTRL_TIE;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, d->ctrl);
    kw_drv_spin_unlock(&d->bus.irq_lock, key);
    return KW_OK;
}
#endif

static int xi2c_probe(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    int r = xi2c_hw_init(dev);

    if (r == KW_OK) {
        r = kw_i2c_bus_init(dev, cfg->bus_hz, KW_I2C_CAP_ZERO_LEN | KW_I2C_CAP_RECOVER, 0u, 0u);
        if (r != KW_OK)
            xi2c_off(dev);
#if KW_CFG_I2C_TARGET
        else
            kw_i2c_target_init(dev, KW_I2C_TCAP_HOLD | KW_I2C_TCAP_ADDR_NACK | KW_I2C_TCAP_BYTE_NACK | KW_I2C_TCAP_MASK |
                                    KW_I2C_TCAP_GENCALL | KW_I2C_TCAP_WAKE | KW_I2C_TCAP_SENT, XI2C_OWNS);
#endif
    }
    return r;
}

static int xi2c_resume(const struct kw_device *dev)
{
    const struct xi2c_data *d = dev->data;
    int r;

#if KW_CFG_I2C_TARGET
    if (d->own != 0u)
        return xi2c_undoze(dev);
#endif
    r = xi2c_hw_init(dev);
    if (r == KW_OK) {
        r = xi2c_set_speed(dev, d->bus.hz);         /* the speed in force, not that of the devicetree */
        if (r != KW_OK)
            xi2c_off(dev);
    }
    return r;
}

static int xi2c_suspend(const struct kw_device *dev)
{
    int r = kw_i2c_bus_lock(dev);                   /* waits for a transfer that is running */

    if (r != KW_OK)
        return r;
#if KW_CFG_I2C_TARGET
    r = xi2c_doze(dev);
#endif
    if (r == KW_OK)
        xi2c_off(dev);
    kw_i2c_bus_unlock(dev);
    return r < 0 ? r : KW_OK;
}

/* A registered target holds a reference on the device, so there is none here. */
static void xi2c_remove(const struct kw_device *dev)
{
    (void)xi2c_suspend(dev);
}

const struct kw_i2c_ops xi2c_api = {                /* not static: the generated device objects point to it */
    .xfer = xi2c_xfer, .set_speed = xi2c_set_speed, .recover = xi2c_recover,
#if KW_CFG_I2C_TARGET
    .target_set = xi2c_target_set, .target_resume = xi2c_target_resume,
#endif
};

const struct kw_driver kw_drv_xi2c = {
    .isr = xi2c_isr, .probe = xi2c_probe, .remove = xi2c_remove, .suspend = xi2c_suspend, .resume = xi2c_resume,
    .api = &xi2c_api,
};
