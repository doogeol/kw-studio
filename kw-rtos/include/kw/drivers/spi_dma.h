/* One data phase of an SPI controller by DMA: what the drivers of controllers with a data FIFO and DMA request lines have in
 * common. For controller drivers of class "spi" in the firmware; it is not exported to loadable modules.
 *
 * A phase is moved in pieces, all in one chip-select cycle. The driver writes its registers around two calls:
 *
 *     struct kw_spi_dma_job j = { .tx = .., .rx = .., .len = .., .reg = <bus address of the data register>, .sides = .. };
 *     while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {
 *         <thresholds = d->dma.burst, request lines on>              AFTER the start of the channels
 *         r = kw_drv_wait(&d->dma.wait, d->dma.dma, kw_dma_poll, <limit for n bytes>);
 *         <request lines off>                                        BEFORE their stop
 *         r = kw_spi_dma_end(&d->dma, &j, r);
 *         if (r != KW_OK) <end the cycle, return r>;
 *     }
 *     <move the j.len bytes from j.tx to j.rx that are left with the CPU>
 *
 * The outcome of a piece comes from one place: what kw_dma_stop() says about the channels. After an error DMA is given up: the
 * channels go back to their controller, d->dma.dma is NULL, and every later kw_spi_dma_begin() answers 0 until the next probe,
 * so that the CPU moves the data. A driver uses d->dma.dma only between a kw_spi_dma_begin() that returned a piece and its
 * kw_spi_dma_end(). */
#ifndef KW_DRIVERS_SPI_DMA_H
#define KW_DRIVERS_SPI_DMA_H

#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/drv_os.h>

/* Bits of kw_spi_dma_job.sides. */
#define KW_SPI_DMA_RX   1u          /* the receive channel runs */
#define KW_SPI_DMA_TX   2u          /* the transmit channel runs */
#define KW_SPI_DMA_MAX  4095u       /* most bytes of a piece: what every DMA controller takes in one block, without a list */

/* State of the DMA of one SPI controller: a member of the data of its device. Guarded by the lock of the bus, but for what the
 * comments say. */
struct kw_spi_dma {
    const struct kw_device *dma;        /* the DMA controller; NULL: none, or given up */
    struct kw_drv_wait wait;            /* for kw_drv_wait(). A handler of the driver wakes it when its controller has an error */
    uint32_t min;                       /* shortest phase for DMA, bytes; UINT32_MAX: no DMA (none, or given up) */
    uint8_t  chan[2];                   /* [0] receive, [1] transmit; equal: one channel serves both directions in turn */
    uint8_t  burst;                     /* bytes per request: the threshold that the driver programs for both FIFOs */
    uint8_t  pending;                   /* channels that have not completed; guarded by the lock of the DMA controller */
    KW_DMA_BUF(scratch, 1u);            /* the byte that is sent when there is no data, or that takes what nobody wants */
};

/* One data phase, on the stack of the driver. The driver fills in the first five members; the rest belongs to the calls. */
struct kw_spi_dma_job {
    const uint8_t *tx;                  /* bytes to send; NULL with KW_SPI_DMA_TX: FFh is sent */
    uint8_t *rx;                        /* where received bytes go; NULL with KW_SPI_DMA_RX: they are dropped */
    uint32_t len;                       /* bytes still to move. kw_spi_dma_end() advances tx and rx and reduces len */
    uint32_t reg;                       /* bus address of the data register, which takes accesses of one byte */
    uint32_t sides;                     /* KW_SPI_DMA_RX | KW_SPI_DMA_TX */
    uint32_t n;                         /* bytes of the running piece */
    uint32_t bus[2];                    /* mapped addresses of the running piece: [0] receive, [1] transmit */
};

/* Claims the channels. For probe(), with the data of the device zeroed and the controller switched on.
 *   dma    the DMA controller of the node, or NULL: KW_OK, and the driver works without DMA
 *   rx     channel | request << 8 of the receive direction: cells 0 and 1 of its dmas entry
 *   tx     the same for the transmit direction; equal to rx: one channel for both
 *   depth  bytes in each FIFO, at least 4. s->burst becomes the largest burst of the DMA controller up to half of it
 *   min    shortest phase in bytes for which DMA pays, at least 16: headers then never use it
 * Returns KW_OK, or the result of kw_dma_request(): KW_EBUSY, KW_EINVAL, KW_ENODEV; then nothing is claimed and the probe of
 * the driver fails with it. Thread or boot. */
int kw_spi_dma_init(struct kw_spi_dma *s, const struct kw_device *dma, uint32_t rx, uint32_t tx, uint32_t depth, uint32_t min);

/* Releases the channels, unless that is done: DMA is given up. Always completes. A channel whose stop the hardware does not
 * confirm is lost (kw_dma_release()): no callback of it reaches s, and a new kw_spi_dma_init() answers KW_EBUSY until it has
 * stopped. For remove(), when no transfer runs or can start. Thread or boot. */
void kw_spi_dma_exit(struct kw_spi_dma *s);

/* Starts the next piece of j: maps the buffers, then starts the receive and the transmit channel.
 * Returns the bytes of the piece: at most KW_SPI_DMA_MAX, a multiple of the burst and of KW_DMA_ALIGN. The driver switches its
 * request lines on now and calls kw_drv_wait().
 * Returns 0: the CPU has to move all that is left. DMA is not used, because there is none or it was given up, j->len is below
 * the minimum, tx or rx is not aligned to KW_DMA_ALIGN, the caller cannot block, or tx and rx are the same buffer (or both
 * NULL) and both sides run; or a buffer cannot be mapped; or the controller refused a start, which gives DMA up. Nothing is
 * mapped then, and no channel gets a request.
 * Thread or boot, the bus locked, the request lines off, no spinlock held. */
uint32_t kw_spi_dma_begin(struct kw_spi_dma *s, struct kw_spi_dma_job *j);

/* Ends the piece that kw_spi_dma_begin() started, behind the wait and with the request lines OFF: stops transmit, then receive,
 * and unmaps the buffers. r: the result of kw_drv_wait().
 * Both request enables are off before this call, and the request lines of the controller are low while they are off. That is what
 * keeps a channel that does not confirm its stop from the buffer, which is the caller's again. A controller whose lines can rise
 * without the enable must not use this helper.
 *   KW_OK        every byte of the piece was moved, also when r is a time-out that the end just outran; j is advanced
 *   KW_ETIMEOUT  bytes are left (any other r is returned the same way)
 *   KW_EIO       a channel had a bus error; or bytes are left although the wait was ended (the handler of the driver saw an
 *                error); or a channel did not confirm its stop; the buffers are unmapped all the same
 * After an error DMA is given up, and what a receive buffer holds is undefined. Thread or boot, no spinlock held. */
int kw_spi_dma_end(struct kw_spi_dma *s, struct kw_spi_dma_job *j, int r);

#endif /* KW_DRIVERS_SPI_DMA_H */
