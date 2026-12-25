/* A firmware that copies a block with every DMA controller it has, by every function of class dma that a consumer calls: one
 * program for three drivers, which differ in the numbers of the table only. */
#include <kw/kw.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"

/* The cells of a `dmas` entry. */
struct user {
    const struct kw_device *dev;
    uint8_t chan, req;
};
static const struct user users[] = {
    { &kw_dev_dma_a, 7u, 0u },          /* PL080: copies belong on the last channels */
    { &kw_dev_dma_b, 0u, 0u },
    { &kw_dev_dma_c, 7u, 15u },         /* DMA-250: the second cell is a priority */
};

static uint32_t from[16] __attribute__((aligned(32))), to[16] __attribute__((aligned(32)));
KW_USED volatile int results[sizeof users / sizeof users[0]];   /* for a debugger */
static volatile uint32_t ended;
static kw_thread_t thread;
static uint32_t stack[256];

static void done(void *arg, int status)
{
    (void)arg;
    (void)status;
    ended++;
}

static int copy(const struct user *u)
{
    struct kw_dma_xfer x = { .len = sizeof to, .width = 4u, .burst = (uint8_t)kw_dma_burst(u->dev, 4u, 8u) };
    uint32_t left = 0u;
    int r;

    if (kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK)
        return KW_EINVAL;
    r = kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst);
    if (r == KW_OK) {
        r = kw_dma_start(u->dev, u->chan, &x);
        if (r == KW_OK)
            r = kw_dma_wait(u->dev, u->chan, 1000u);
        if (kw_dma_status(u->dev, u->chan, NULL) == KW_DMA_BUSY || kw_dma_stop(u->dev, u->chan, &left) == KW_ETIMEOUT)
            return KW_ETIMEOUT;                 /* the buffers stay mapped */
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    }
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
    return r;
}

static void first(void *arg)
{
    uint32_t i;

    (void)arg;
    (void)kw_dev_init(1);
    for (i = 0; i < sizeof users / sizeof users[0]; i++) {
        results[i] = kw_dma_request(users[i].dev, users[i].chan, users[i].req, done, NULL);
        if (results[i] == KW_OK) {
            results[i] = copy(&users[i]);
            (void)kw_dma_release(users[i].dev, users[i].chan);
        }
    }
}

int main(void);
int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    (void)kw_thread_create(&thread, "first", first, NULL, stack, sizeof stack, 1, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}
