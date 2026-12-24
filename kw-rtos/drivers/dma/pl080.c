/* TEMPORARY stand-in for driver pl080 ("arm,pl080"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/pl080.h"
#include "pl080.h"

static int pl080_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int pl080_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* Never called: a controller whose probe failed has no claimed channel. */
static int pl080_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    (void)dev; (void)chan; (void)x; (void)wl;
    return KW_ENODEV;
}

static int pl080_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    (void)dev; (void)chan; (void)left;
    return KW_ETIMEOUT;
}

static uint32_t pl080_left(const struct kw_device *dev, uint32_t chan)
{
    (void)dev; (void)chan;
    return 0u;
}

const struct kw_dma_ops pl080_api = { .start = pl080_start, .stop = pl080_stop, .left = pl080_left };

const struct kw_driver kw_drv_pl080 = {
    .isr = pl080_isr, .probe = pl080_probe, .api = &pl080_api,
};
