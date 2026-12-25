/* Driver for clock controllers whose clocks are plain register fields. A clock is a mux (up to four parents), then a
 * divider, then a gate; each part may be missing. The devicetree has one child node per clock, and the generator makes a
 * table of them: the driver knows no chip.
 *
 * What makes the counts right: a mux is written only by clk_reg_hw_init(), so a clock has the same parents at its enable
 * and at its disable; count[c] > 0 means that gate c is open; own[c] says how many of these enables disable(c) may take
 * back. The others belong to clocks behind c, or are the one that the controller has made for a critical clock: so a disable
 * too many never stops a clock that something else runs on. */
#include "clock/clk_reg.h"
#include <kw/drivers/clock.h>
#include <kw/reg.h>

#define MAX_DEPTH 8u    /* longest chain from a clock to an input. No recursion: handlers may call, and their stacks are small */

/* The row of clock `id`, or NULL: the number is too high, or the chip does not have it (a row of zeros). */
static const struct clk_reg_clocks_row *clk_row(const struct clk_reg_cfg *cfg, uint32_t id)
{
    return id < cfg->num_clocks && cfg->clocks[id].used != 0u ? &cfg->clocks[id] : NULL;
}

/* The mask of a field of `width` bits (0 to 16) at bit 0. */
static uint32_t clk_mask(uint32_t width) { return (1u << width) - 1u; }

/* Fills chain[] with the clock and its parents, as the muxes select them now, up to an input of the controller: *in.
 * Returns their number. 0: there is no such clock, or the chain meets a missing one or is longer than MAX_DEPTH. */
static uint32_t clk_chain(const struct clk_reg_cfg *cfg, uint32_t id, uint8_t chain[MAX_DEPTH], const struct kw_clk_ref **in)
{
    const struct clk_reg_clocks_row *r;
    uint32_t n = 0, sel;

    do {
        r = clk_row(cfg, id);
        if (r == NULL || n == MAX_DEPTH)
            return 0;
        chain[n++] = (uint8_t)id;
        sel = 0;
        if (r->mux_reg != CLK_REG_NO_REG)
            sel = (kw_reg_read32(cfg->res.base + r->mux_reg) >> r->mux_shift) & clk_mask(r->mux_width);
        id = sel == 0u ? r->parent0 : sel == 1u ? r->parent1 : sel == 2u ? r->parent2 : r->parent3;
    } while (id < CLK_REG_PARENT_IN1);
    *in = id == CLK_REG_PARENT_IN0 ? &cfg->res.clk : &cfg->in1;
    return n;
}

/* Opens (on = 1) or closes (0) the gate of clock `id`, which exists, if it has one. */
static void clk_gate(const struct clk_reg_cfg *cfg, uint32_t id, uint32_t on)
{
    const struct clk_reg_clocks_row *r = &cfg->clocks[id];

    if ((r->flags & CLK_REG_CLOCKS_F_GATE_LOW) != 0u)
        on ^= 1u;
    if (r->gate_reg != CLK_REG_NO_REG)
        kw_reg_update32(cfg->res.base + r->gate_reg, KW_BIT(r->gate_bit), on << r->gate_bit);
}

/* The counted enable. own: 1 for a caller, who may take it back; 0 for clk_reg_hw_init() and its critical clocks. */
static int clk_up(const struct kw_device *dev, uint32_t id, uint32_t own)
{
    const struct clk_reg_cfg *cfg = dev->cfg;
    struct clk_reg_data *d = dev->data;
    const struct kw_clk_ref *in;
    uint8_t chain[MAX_DEPTH];
    uint32_t n = clk_chain(cfg, id, chain, &in), k, key;
    int r;

    if (n == 0u)
        return KW_EINVAL;
    r = kw_clk_enable(in);              /* another controller: before the lock, so that no two locks are nested */
    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->lock);
    for (k = 0; k < n; k++)
        if (d->count[chain[k]] == UINT8_MAX)
            r = KW_EBUSY;
    for (k = n; r == KW_OK && k-- > 0u; )               /* the parents first */
        if (d->count[chain[k]]++ == 0u)
            clk_gate(cfg, chain[k], 1u);
    if (r == KW_OK)
        d->own[id] = (uint8_t)(d->own[id] + own);       /* never above count[id] */
    kw_drv_spin_unlock(&d->lock, key);
    if (r != KW_OK)
        (void)kw_clk_disable(in);
    return r;
}

static int clk_reg_enable(const struct kw_device *dev, uint32_t id)
{
    return kw_dev_is_ready(dev) ? clk_up(dev, id, 1u) : KW_ENODEV;
}

static int clk_reg_disable(const struct kw_device *dev, uint32_t id)
{
    const struct clk_reg_cfg *cfg = dev->cfg;
    struct clk_reg_data *d = dev->data;
    const struct kw_clk_ref *in;
    uint8_t chain[MAX_DEPTH];
    uint32_t n, k, key;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    n = clk_chain(cfg, id, chain, &in);
    if (n == 0u)
        return KW_EINVAL;
    key = kw_drv_spin_lock(&d->lock);
    if (d->own[id] == 0u) {
        kw_drv_spin_unlock(&d->lock, key);
        return KW_EINVAL;
    }
    d->own[id]--;
    for (k = 0; k < n; k++)                             /* the clock itself first */
        if (--d->count[chain[k]] == 0u)
            clk_gate(cfg, chain[k], 0u);
    kw_drv_spin_unlock(&d->lock, key);
    (void)kw_clk_disable(in);
    return KW_OK;
}

/* Rate behind the divider of a clock with this row, for the rate `hz` in front of it. */
static uint32_t clk_divided(const struct clk_reg_cfg *cfg, const struct clk_reg_clocks_row *r, uint32_t hz)
{
    uint32_t v;

    if (r->div_reg == CLK_REG_NO_REG)
        return hz;
    v = (kw_reg_read32(cfg->res.base + r->div_reg) >> r->div_shift) & clk_mask(r->div_width);
    if ((r->flags & CLK_REG_CLOCKS_F_DIV_POW2) != 0u)
        return hz >> v;                                 /* v <= 31: probe() has checked the width */
    if ((r->flags & CLK_REG_CLOCKS_F_DIV_ONE) == 0u)
        v++;
    return hz / (v != 0u ? v : 1u);
}

/* Rate of clock `id` in Hz (skip = 0), or in front of its divider (skip = 1). 0: unknown, no such clock. */
static uint32_t clk_rate(const struct clk_reg_cfg *cfg, uint32_t id, uint32_t skip)
{
    const struct kw_clk_ref *in;
    uint8_t chain[MAX_DEPTH];
    uint32_t n = clk_chain(cfg, id, chain, &in), hz;

    if (n == 0u)
        return 0;
    hz = kw_clk_get_rate(in);
    while (n-- > skip)
        hz = clk_divided(cfg, &cfg->clocks[chain[n]], hz);
    return hz;
}

static uint32_t clk_reg_get_rate(const struct kw_device *dev, uint32_t id)
{
    return kw_dev_is_ready(dev) ? clk_rate(dev->cfg, id, 0u) : 0u;
}

static int clk_reg_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz)
{
    const struct clk_reg_cfg *cfg = dev->cfg;
    const struct clk_reg_clocks_row *r = clk_row(cfg, id);
    struct clk_reg_data *d = dev->data;
    uint32_t p, want, v, mask, key;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (r == NULL || hz == 0u)
        return KW_EINVAL;
    if (r->div_reg == CLK_REG_NO_REG)
        return KW_ENOTSUP;
    p = clk_rate(cfg, id, 1u);
    if (p == 0u)
        return KW_EINVAL;
    want = (p - 1u) / hz + 1u;          /* the smallest divisor whose result is not above hz; 1 for every hz >= p */
    if ((r->flags & CLK_REG_CLOCKS_F_DIV_POW2) != 0u) {
        v = 0;
        while (v < 32u && (1u << v) < want)
            v++;
    } else {
        v = (r->flags & CLK_REG_CLOCKS_F_DIV_ONE) != 0u ? want : want - 1u;
    }
    mask = clk_mask(r->div_width);
    if (v > mask)
        return KW_EINVAL;               /* below the lowest rate */
    key = kw_drv_spin_lock(&d->lock);   /* gates and dividers of other clocks may lie in the same register */
    kw_reg_update32(cfg->res.base + r->div_reg, mask << r->div_shift, v << r->div_shift);
    kw_drv_spin_unlock(&d->lock, key);
    return KW_OK;
}

int clk_reg_hw_init(const struct kw_device *dev)
{
    const struct clk_reg_cfg *cfg = dev->cfg;
    const struct clk_reg_data *d = dev->data;
    const struct clk_reg_clocks_row *r;
    const struct kw_clk_ref *in;
    uint8_t chain[MAX_DEPTH];
    uint32_t id, n;
    int err;

    for (id = 0; id < cfg->num_clocks; id++) {          /* all muxes before the first gate: they decide who the parents are */
        r = &cfg->clocks[id];
        if (r->used != 0u && r->mux_sel != CLK_REG_NO_SELECT)
            kw_reg_update32(cfg->res.base + r->mux_reg, clk_mask(r->mux_width) << r->mux_shift, (uint32_t)r->mux_sel << r->mux_shift);
    }
    for (id = 0; id < cfg->num_clocks; id++) {
        if (d->count[id] != 0u) {                       /* resume: the counts are still right, the gates may be lost */
            n = clk_chain(cfg, id, chain, &in);
            while (n-- > 0u)
                clk_gate(cfg, chain[n], 1u);
        } else if ((cfg->clocks[id].flags & CLK_REG_CLOCKS_F_CRITICAL) != 0u) {     /* probe, or a parent has its count already */
            err = clk_up(dev, id, 0u);
            if (err != KW_OK)
                return err;
        }
    }
    return KW_OK;
}

/* 1 if a parent is an input or a clock that exists. */
static uint32_t clk_parent_ok(const struct clk_reg_cfg *cfg, uint32_t parent)
{
    return parent >= CLK_REG_PARENT_IN1 || clk_row(cfg, parent) != NULL;
}

/* A description that cannot be right is refused here, not at the first enable: a derived chip may have deleted a clock that
 * is still the parent of another one. */
static int clk_reg_probe(const struct kw_device *dev)
{
    const struct clk_reg_cfg *cfg = dev->cfg;
    const struct clk_reg_clocks_row *r;
    uint32_t id;

    if (cfg->num_clocks > CLK_REG_CLOCKS_MAX)
        return KW_ENOSPC;
    for (id = 0; id < cfg->num_clocks; id++) {
        r = &cfg->clocks[id];
        if (r->used == 0u)
            continue;
        if (!clk_parent_ok(cfg, r->parent0) || !clk_parent_ok(cfg, r->parent1) || !clk_parent_ok(cfg, r->parent2) ||
            !clk_parent_ok(cfg, r->parent3))
            return KW_EINVAL;
        if ((r->flags & CLK_REG_CLOCKS_F_DIV_POW2) != 0u && r->div_width > 5u)
            return KW_EINVAL;           /* a shift by more than 31 */
        if (r->mux_reg == CLK_REG_NO_REG && (r->mux_width != 0u || r->mux_sel != CLK_REG_NO_SELECT))
            return KW_EINVAL;           /* a mux without a register */
        if (r->mux_sel != CLK_REG_NO_SELECT && r->mux_sel > clk_mask(r->mux_width))
            return KW_EINVAL;           /* a selection that the field cannot hold */
    }
    return clk_reg_hw_init(dev);
}

const struct kw_clock_ops clk_reg_api = {
    .enable = clk_reg_enable, .disable = clk_reg_disable, .get_rate = clk_reg_get_rate, .set_rate = clk_reg_set_rate,
};

/* No suspend(): the devices behind the clocks are suspended first and have given their enables back. */
const struct kw_driver kw_drv_clk_reg = { .probe = clk_reg_probe, .resume = clk_reg_hw_init, .api = &clk_reg_api };
