/* Driver xi2c: an I2C controller whose engine sends or receives one byte per command. THE IP IS INVENTED, see xi2c.h.
 *
 * A thread starts a chain of commands, one message or one STOP, and waits; the interrupt handler gives the engine the next
 * command until the chain ends. At most one command is in flight. Every command is written under irq_lock while the engine
 * is idle, and its end is taken by the handler only, never by a poll beside it. */
#include "i2c/xi2c.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xi2c.h>
#include <kw/reg.h>

/* xi2c_data.state */
enum { ST_IDLE, ST_ADDR, ST_WRITE, ST_READ, ST_STOP };

#define BUS_FREE_US  1000u          /* wait for another controller on the bus; a longer one is the caller's decision */
#define CAUSES       (XI2C_ST_DONE | XI2C_ST_ARB)
#define TGT_CAUSES   (XI2C_ST_T_ADDR | XI2C_ST_T_STOP)

static uintptr_t xi2c_base(const struct kw_device *dev) { return ((const struct xi2c_cfg *)dev->cfg)->res.base; }

/* ---- target role ----------------------------------------------------------------------------------------- */
#if KW_CFG_I2C_TARGET
/* An event for the registered target. Nobody is called once target_disable() has taken TGT_EN away, although the rest of
 * an exchange may still come: the registration ends there. */
static int xi2c_event(const struct kw_device *dev, uint32_t event, uint8_t *val)
{
    const struct xi2c_data *d = dev->data;

    return (d->ctrl & XI2C_CTRL_TGT_EN) ? kw_i2c_target_event(dev, event, val) : KW_ENODEV;
}

/* Part of the handler, irq_lock held. st: STATUS. Returns 1 if there was something to do. The IP holds SCL until each
 * answer is there, so the order is free of races: a STOP is reported before the address of the next exchange. */
static int xi2c_target(const struct kw_device *dev, uint32_t st)
{
    struct xi2c_data *d = dev->data;
    uintptr_t base = xi2c_base(dev);
    uint8_t v = 0xFF;                       /* what goes out if the target gives nothing */

    if (st & XI2C_ST_T_STOP) {
        kw_reg_write32(base + XI2C_STATUS, XI2C_ST_T_STOP);
        (void)xi2c_event(dev, KW_I2C_TARGET_STOP, &v);
        v = 0xFF;
    }
    if (st & XI2C_ST_T_ADDR) {
        if (st & XI2C_ST_T_READ) {
            (void)xi2c_event(dev, KW_I2C_TARGET_READ_REQUESTED, &v);
            kw_reg_write32(base + XI2C_TDATA, v);
        } else {
            d->tnack = xi2c_event(dev, KW_I2C_TARGET_WRITE_REQUESTED, &v) < 0;
        }
        kw_reg_write32(base + XI2C_STATUS, XI2C_ST_T_ADDR);         /* last: it lets SCL go */
    }
    if (st & XI2C_ST_T_RX) {
        v = (uint8_t)kw_reg_read32(base + XI2C_TDATA);
        kw_reg_write32(base + XI2C_TACK, d->tnack || xi2c_event(dev, KW_I2C_TARGET_WRITE_RECEIVED, &v) < 0);
    }
    if (st & XI2C_ST_T_TX) {
        v = 0xFF;
        (void)xi2c_event(dev, KW_I2C_TARGET_READ_PROCESSED, &v);
        kw_reg_write32(base + XI2C_TDATA, v);
    }
    return (st & (TGT_CAUSES | XI2C_ST_T_RX | XI2C_ST_T_TX)) != 0u;
}

static int xi2c_target_enable(const struct kw_device *dev, uint16_t own_addr)
{
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);

    kw_reg_write32(xi2c_base(dev) + XI2C_OWNADDR, own_addr);
    d->ctrl |= XI2C_CTRL_TGT_EN;
    kw_reg_write32(xi2c_base(dev) + XI2C_CTRL, d->ctrl);
    kw_drv_spin_unlock(&d->irq_lock, key);
    return KW_OK;
}

static int xi2c_target_disable(const struct kw_device *dev)
{
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);      /* the handler calls the target with it held */

    d->ctrl &= ~XI2C_CTRL_TGT_EN;
    kw_reg_write32(xi2c_base(dev) + XI2C_CTRL, d->ctrl);
    kw_reg_write32(xi2c_base(dev) + XI2C_STATUS, TGT_CAUSES);
    kw_drv_spin_unlock(&d->irq_lock, key);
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
static void xi2c_next(const struct kw_device *dev, uint32_t st)
{
    struct xi2c_data *d = dev->data;
    const struct kw_i2c_msg *m = d->msg;
    uintptr_t base = xi2c_base(dev);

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

/* Interrupt handler; kw_drv_wait() calls it for polling, too. */
static int xi2c_isr(const struct kw_device *dev)
{
    struct xi2c_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    uint32_t st = kw_reg_read32(xi2c_base(dev) + XI2C_STATUS);
    int work = 0;

#if KW_CFG_I2C_TARGET
    work = xi2c_target(dev, st);
#endif
    if (st & CAUSES) {
        kw_reg_write32(xi2c_base(dev) + XI2C_STATUS, st & CAUSES);      /* exactly what was seen */
        if (d->state != ST_IDLE)                    /* else nobody waits for it */
            xi2c_next(dev, st);
        work = 1;
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    return work;
}

/* Runs one chain that begins with cmd: a message (state ST_ADDR; data: the address byte) or a STOP (ST_STOP). Bus lock
 * held. The result of the chain; KW_ETIMEOUT or KW_EISR: the engine was stopped and has released the lines. */
static int xi2c_run(const struct kw_device *dev, uint8_t state, const struct kw_i2c_msg *msg, uint32_t data, uint32_t cmd,
                    uint32_t limit_us)
{
    struct xi2c_data *d = dev->data;
    uintptr_t base = xi2c_base(dev);
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    int r;

    d->msg = msg;
    d->pos = 0;
    d->state = state;
    kw_drv_wait_prepare(&d->wait, dev);
    if (state == ST_ADDR)
        kw_reg_write32(base + XI2C_DATA, data);
    kw_reg_write32(base + XI2C_CMD, cmd);
    kw_drv_spin_unlock(&d->irq_lock, key);

    r = kw_drv_wait(&d->wait, dev, xi2c_isr, limit_us);
    if (r == KW_OK)
        return d->result;
    /* The command may still be running, and the handler may be about to give the next one. */
    key = kw_drv_spin_lock(&d->irq_lock);
    d->state = ST_IDLE;
    kw_reg_write32(base + XI2C_CMD, XI2C_CMD_ABORT);
    kw_reg_write32(base + XI2C_STATUS, CAUSES);         /* also of a command that ended in between */
    kw_drv_spin_unlock(&d->irq_lock, key);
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
    key = kw_drv_spin_lock(&d->irq_lock);
    d->ctrl = 0u;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, 0u);
    kw_reg_write32(cfg->res.base + XI2C_STATUS, CAUSES | TGT_CAUSES);
    kw_drv_spin_unlock(&d->irq_lock, key);
    (void)kw_clk_disable(&cfg->res.clk);
    d->on = 0;
}

/* Brings the hardware up and can be repeated: probe and resume use it. An owed STOP is forgotten: the engine is new. */
static int xi2c_hw_init(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    struct xi2c_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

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
    kw_reg_write32(cfg->res.base + XI2C_STATUS, CAUSES | TGT_CAUSES);
    d->ctrl = XI2C_CTRL_EN | XI2C_CTRL_IE;
    kw_reg_write32(cfg->res.base + XI2C_CTRL, d->ctrl);
    return KW_OK;
}

static int xi2c_probe(const struct kw_device *dev)
{
    const struct xi2c_cfg *cfg = dev->cfg;
    int r = xi2c_hw_init(dev);

    if (r == KW_OK) {
        r = kw_i2c_bus_init(dev, cfg->bus_hz,
                            KW_I2C_CAP_ZERO_LEN | KW_I2C_CAP_RECOVER | (KW_CFG_I2C_TARGET ? KW_I2C_CAP_TARGET : 0u), 0u, 0u);
        if (r != KW_OK)
            xi2c_off(dev);
    }
    return r;
}

static int xi2c_resume(const struct kw_device *dev)
{
    const struct xi2c_data *d = dev->data;
    int r = xi2c_hw_init(dev);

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
    if (kw_i2c_bus_has_target(dev))
        r = KW_EBUSY;
    else
        xi2c_off(dev);
    kw_i2c_bus_unlock(dev);
    return r;
}

/* A registered target holds a reference on the device, so there is none here. */
static void xi2c_remove(const struct kw_device *dev)
{
    (void)xi2c_suspend(dev);
}

const struct kw_i2c_ops xi2c_api = {                /* not static: the generated device objects point to it */
    .xfer = xi2c_xfer, .set_speed = xi2c_set_speed, .recover = xi2c_recover,
#if KW_CFG_I2C_TARGET
    .target_enable = xi2c_target_enable, .target_disable = xi2c_target_disable,
#endif
};

const struct kw_driver kw_drv_xi2c = {
    .isr = xi2c_isr, .probe = xi2c_probe, .remove = xi2c_remove, .suspend = xi2c_suspend, .resume = xi2c_resume,
    .api = &xi2c_api,
};
