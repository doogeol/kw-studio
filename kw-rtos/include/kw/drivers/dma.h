/* DMA engine class (class "dma").
 *
 * A DMA controller moves data from memory to memory, or between memory and the data register
 * of a peripheral, without the CPU. It has channels. A consumer (a peripheral driver) claims
 * one channel with kw_dma_request() and then runs one transfer at a time on it:
 *
 *     kw_dma_map(buf, len, KW_DMA_FROM_DEVICE, &bus);              (kw/dma_map.h)
 *     x.src = (uint32_t)cfg->res.base + UART_DATA;  x.dst = bus;  x.len = len;
 *     x.dir = KW_DMA_DEV_TO_MEM;  x.width = 1;  x.burst = 1;  x.flags = 0;
 *     kw_dma_start(cfg->dma, cfg->dma_chan, &x);
 *     <switch the DMA request of the peripheral on>
 *     ... done(arg, status) is called by the controller's interrupt handler: it wakes the thread ...
 *     <switch the DMA request of the peripheral off>
 *     r = kw_dma_stop(cfg->dma, cfg->dma_chan, &left);     how it ended (and its end, if it still ran)
 *     kw_dma_unmap(buf, len, KW_DMA_FROM_DEVICE, bus);
 *     if (r == KW_ETIMEOUT)                                 the hardware did not confirm the stop: no DMA any more,
 *         kw_dma_release(cfg->dma, cfg->dma_chan);          the request stays off, the channel goes back
 *
 * Controller, channel and request line are devicetree data of the consumer's node:
 *
 *     dmas = <&dma0 CHANNEL REQUEST>;      ->  cfg->dma, cfg->dma_chan, cfg->dma_req
 *
 * Addresses are 32-bit BUS addresses. A buffer is mapped by its owner before the start and
 * unmapped after the transfer has ended: when kw_dma_start() has returned an error, or
 * kw_dma_stop() anything but KW_ETIMEOUT. Behind KW_ETIMEOUT only the buffer of a peripheral
 * transfer goes back, under the condition given at kw_dma_stop(). The data register of a peripheral is named by its
 * register address and is never mapped.
 *
 * Locking. Every controller has one spinlock. Each function below takes it, and the completion
 * callback is called with it held. Three rules follow:
 *   1. a callback is short, never blocks and calls no kw_dma_*() function of that controller
 *      (it records the status and wakes a thread: kw_drv_wake(), kw_sem_give());
 *   2. a consumer calls no kw_dma_*() function while it holds a spinlock that its callback takes
 *      (order: controller lock first, consumer lock second);
 *   3. when kw_dma_stop() or kw_dma_release() has returned, the callback of that channel is not
 *      running and will not be called for the transfer that was stopped. That also holds for a
 *      transfer which had finished in the hardware while its callback had not been called yet:
 *      the stop consumes that completion and reports it by left = 0.
 *
 * Waiting. No function here blocks. kw_dma_start(), kw_dma_stop() and the interrupt handler
 * busy-wait, with the lock held and interrupts masked, only while the hardware has not confirmed a
 * stop or taken a command: at most KW_CFG_DMA_TIMEOUT_US per call (the handler: per channel that
 * needs it). Hardware that works answers within a few bus cycles.
 */
#ifndef KW_DRIVERS_DMA_H
#define KW_DRIVERS_DMA_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/* ---- one transfer --------------------------------------------------------------------------------- */

/* Values of kw_dma_xfer.dir, the same as in Linux' enum dma_transfer_direction. */
#define KW_DMA_MEM_TO_MEM   0u  /* memory to memory: no request line, runs as fast as the bus allows */
#define KW_DMA_MEM_TO_DEV   1u  /* memory to the data register of a peripheral, paced by its request line */
#define KW_DMA_DEV_TO_MEM   2u  /* the data register of a peripheral to memory, paced by its request line */

/* Bits of kw_dma_xfer.flags. An unknown bit, or one the build has not enabled: KW_ENOTSUP. */
#define KW_DMA_F_SRC_FIXED  0x01u   /* a MEMORY source does not advance: the unit at src is sent len / width times */
#define KW_DMA_F_DST_FIXED  0x02u   /* a MEMORY destination does not advance: every unit is written to dst (discard) */
#define KW_DMA_F_CYCLIC     0x04u   /* ring: at the end the transfer starts again at src / dst, until kw_dma_stop().
                                     * done(arg, KW_OK) says that one or more rounds have ended since the last call
                                     * (DMA-330: exactly one; PL080 and DMA-250 report rounds that end before the
                                     * handler runs as one): the position comes from kw_dma_status(), never from
                                     * counting callbacks. Needs KW_CFG_DMA_CYCLIC = 1 */
#define KW_DMA_F_DEV_FC     0x08u   /* reserved (the peripheral decides the length). Always KW_ENOTSUP */

/*
 * One transfer. Storage of the caller; kw_dma_start() reads it and keeps no pointer to it.
 * The data register of a peripheral (dst of KW_DMA_MEM_TO_DEV, src of KW_DMA_DEV_TO_MEM) never
 * advances, whatever the flags say.
 */
struct kw_dma_xfer {            /* 16 bytes, no padding */
    uint32_t src;               /* bus address of the first source unit (memory: from kw_dma_map()) */
    uint32_t dst;               /* bus address of the first destination unit */
    uint32_t len;               /* bytes to move: not 0, a multiple of width. Longest transfer: PL080
                                 * (KW_CFG_PL080_LLI + 1) x 4,095 units (when it needs several blocks, each is
                                 * rounded down to whole bursts); DMA-330 65,791 bursts; DMA-250 no limit */
    uint8_t  dir;               /* KW_DMA_MEM_TO_MEM, KW_DMA_MEM_TO_DEV or KW_DMA_DEV_TO_MEM */
    uint8_t  width;             /* bytes per unit, on BOTH sides: 1, 2 or 4; 8 on a controller with a 64-bit
                                 * data bus (DMA-330, DMA-250). src, dst and len are multiples of it */
    uint8_t  burst;             /* peripheral transfers: the units the controller moves for ONE burst request
                                 * of the peripheral. It must be a value that kw_dma_burst() returns for this
                                 * width (0 = 1), and the request threshold of the peripheral must be the same
                                 * number; any other value is KW_EINVAL, it is never rounded. Memory to
                                 * memory: an upper limit for the bus burst (PL080), else unused */
    uint8_t  flags;             /* KW_DMA_F_* */
};

#define KW_DMA_BUSY 1           /* kw_dma_status(): a transfer is running on the channel */

/* ---- calls of a consumer --------------------------------------------------------------------------- */

/*
 * Claim channel `chan` of controller `dev` for the caller.
 *   dev   the controller: cfg->dma of the consumer.
 *   chan  channel number, cell 0 of the `dmas` entry: below the channel count of the hardware and
 *         below KW_CFG_DMA_CHANNELS.
 *   req   cell 1 of the `dmas` entry, 0..255. Its meaning belongs to the controller: PL080 request
 *         line 0..15; DMA-330 peripheral request interface 0..31; DMA-250 priority of the channel
 *         0..15 (15 = most urgent). Its range is checked by kw_dma_start(); unused for memory to memory
 *         on PL080 and DMA-330.
 *   done  called when a transfer of this channel ends by itself. status KW_OK: every byte was moved
 *         (a ring: one or more rounds). KW_EIO: the controller reported a bus error or a fault; the transfer
 *         has ended and how much it moved is unknown. Not called for a transfer that kw_dma_stop() ended.
 *         Runs in interrupt context, or inside kw_dma_poll() / kw_dma_wait(), with the controller's
 *         lock held (rules 1 to 3 at the top). NULL: no callback, ask kw_dma_status().
 *   arg   handed to done().
 * Returns KW_OK; KW_EINVAL (no such channel, req above 255); KW_EBUSY (the channel is claimed, or it is
 * lost, see kw_dma_release(), and its hardware still does not stop: found out by a busy-wait of at most
 * KW_CFG_DMA_TIMEOUT_US, lock held); KW_ENODEV (the controller is not ready). A lost channel that has
 * stopped is taken over. While a channel is claimed the controller cannot be removed.
 * Context: thread or boot.
 */
int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg);

/*
 * Give a claimed channel back. A running transfer is stopped first, as by kw_dma_stop(), and no other
 * thread can start one in between.
 * The channel has left the caller when the call returns, whatever the result: no callback of it runs or
 * will be called, and the caller makes no further call for it.
 * Returns KW_OK; KW_EINVAL (not claimed); KW_EPERM: as for kw_dma_stop(), the one result that changes nothing;
 * KW_ETIMEOUT: the hardware did not confirm the stop. The class
 * keeps the channel as lost: nobody can start it, its controller can be neither suspended nor removed until
 * a kw_dma_request() for it finds it stopped, and the buffers of the transfer follow the rule at kw_dma_stop().
 * Context: thread or boot.
 */
int kw_dma_release(const struct kw_device *dev, uint32_t chan);

/*
 * The burst to use for a peripheral transfer: the largest number of units, not above `want`, that
 * controller `dev` moves for one burst request when a unit has `width` bytes. A controller has only
 * a few such values (PL080: 1, 4, 8 .. 128; DMA-330: 1, 2, 4, 8, 16 as far as its FIFO share allows,
 * in bytes and, because units for a fixed address are not packed, in units;
 * DMA-250: 1, or 1, 2, 4 .. 128 with kw,trigger-blocks), and a derived chip may have other ones. A
 * consumer asks once (in its probe), programs the request threshold of its peripheral to the result
 * and passes the result as kw_dma_xfer.burst. A peripheral whose threshold differs from the burst
 * of the controller stalls at the end of a transfer or is served without a request.
 *   width  bytes per unit: 1, 2, 4 or 8.
 *   want   the most the peripheral can do (its FIFO depth, or the threshold it would like); 0 = 1.
 * Returns 1 .. 128; 1 also for a controller whose probe has failed. With a result above 1, a length that is
 * no multiple of it leaves a tail that the controller serves by single requests (PL080 receive,
 * DMA-330) or by one shorter burst (PL080 transmit; DMA-330 with arm,pl330-periph-burst): a
 * peripheral without single requests gets lengths that are multiples. DMA-330 r1p0 and r1p1: see the erratum at
 * kw_dma_stop() before a transfer with a result above 1 is stopped.
 * Context: any, behind a kw_dma_request() that has succeeded; reads no register.
 */
uint32_t kw_dma_burst(const struct kw_device *dev, uint32_t width, uint32_t want);

/*
 * Start one transfer on a claimed, idle channel. For a peripheral transfer, start the channel
 * first and switch the peripheral's DMA request on afterwards.
 * Returns
 *   KW_OK       the hardware runs; exactly one of done() and kw_dma_stop() will end the transfer;
 *   KW_EINVAL   channel not claimed; dir unknown; len 0; len, src or dst not a multiple of width; width
 *               not 1, 2, 4, 8 or wider than the controller's bus; req out of the controller's range;
 *               a peripheral transfer whose burst is not a value of kw_dma_burst(); a ring that the
 *               controller cannot run as one command (DMA-250 above 65,280 units); a memory address that
 *               advances beyond 0xFFFFFFFF;
 *   KW_EGUARD   a memory side is no memory that a bus master may touch in this direction, or on the host not
 *               mapped: kw_dma_ram_ok(). kw_dma_map() refuses such a buffer, so somebody went around it or
 *               memory is corrupt. Or the device side lies in a register block that is closed to DMA: that of an eMMC
 *               host, of an SPI controller with a flash, or of a DMA controller (devicetree_report.txt lists them); the
 *               data of a flash go through kw/drivers/flash.h. A trip (kw/guard.h), after which nobody writes to storage
 *               until a reset;
 *   KW_ENOTSUP  a flag that is unknown or not built in; a peripheral transfer on a DMA-250 without
 *               trigger inputs;
 *   KW_EBUSY    a transfer is running on the channel, or its hardware has not stopped yet;
 *   KW_ENOMEM   the transfer is longer than the controller can describe now: PL080 without enough free
 *               list items (KW_CFG_PL080_LLI), DMA-330 above 65,791 bursts;
 *   KW_ENODEV   the controller is suspended or has failed;
 *   KW_ETIMEOUT, KW_EIO  the controller did not accept the start (DMA-330: the debug interface was busy
 *               and nothing was written; manager fault).
 * After any error the transfer has not started, will not start later, and done() will not be called
 * (KW_EBUSY: what the channel was doing before goes on).
 * DMA-330: a start whose DMAGO was written and not taken in time returns KW_OK. The transfer moves no
 * data or all of it; kw_dma_stop() answers KW_ETIMEOUT until the controller has taken the instruction,
 * then KW_EIO. Never blocks;
 * busy-waits (at most KW_CFG_DMA_TIMEOUT_US in total, lock held) only when the hardware does not
 * answer at once.
 * Context: thread, boot, or an interrupt handler, but never from done() of the same controller.
 */
int kw_dma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x);

/*
 * End the transfer of a channel now and report how it ended. A running transfer is aborted, and the
 * call waits until the hardware has stopped (busy-wait, at most KW_CFG_DMA_TIMEOUT_US in total, lock
 * held). done() is not called for a transfer that this call ends.
 *   left  NULL, or where to store, when the result is KW_OK, the bytes of the transfer that were NOT
 *         written to the destination. With any other result *left is not written: preset it with the
 *         length to read "nothing was moved". 0 = nothing is left: every byte was written, whether
 *         done() has been called for it or not (a completion that the handler had not served yet is
 *         consumed by this call and done() will not come), or no transfer was running.
 *         Units the controller had read but not yet written are lost and count as not written (PL080:
 *         at most 16 bytes; DMA-330: one burst; DMA-250: its FIFO); for KW_DMA_DEV_TO_MEM switch the
 *         request of the peripheral off before the stop.
 *         Precision. PL080: to the unit. DMA-330: exact for a peripheral transfer that waited for a
 *         request, as a receive does whose data have stopped to come. Else the value may count data as
 *         not written that have been written, never the other way round: one burst of a peripheral
 *         transfer; of a copy as many bursts as the write queue of the controller holds, 1 to 16. With a
 *         fixed address on the memory side (KW_DMA_F_SRC_FIXED, KW_DMA_F_DST_FIXED) it is the whole
 *         length unless the transfer was complete. DMA-250: what the hardware reads back, which its
 *         manual calls an approximation.
 *         DMA-330 r1p0 and r1p1 (erratum 784573): behind a stop of a transfer with a burst above 1 that
 *         waited for a request, the controller ignores the single requests of that peripheral until it
 *         raises a burst request. A following transfer that is shorter than one burst then never ends.
 *         On these revisions use burst 1 for a peripheral whose transfers are stopped, or lengths of at
 *         least one burst.
 * Returns
 *   KW_OK       the channel is idle: the transfer was stopped by this call, or it had completed
 *               (done(KW_OK) has run), or there was none;
 *   KW_EIO      the channel is idle and the transfer ended with an error: reported by done(KW_EIO)
 *               before this call, or found pending in the hardware by this call (then done() is not
 *               called). How much was moved is unknown;
 *   KW_ETIMEOUT the hardware did not confirm the abort: the channel stays busy. The buffer of a peripheral
 *               transfer whose request the consumer switched off at the peripheral before this call, and
 *               keeps off, is the consumer's again: the controller has had the time of this call to write
 *               what it had loaded and gets nothing more. Every other buffer may still be read and
 *               written: keep it mapped. Call again, or release the channel;
 *   KW_EINVAL   not claimed;
 *   KW_EPERM    the data of a flash go through this channel now, and the caller does not hold the bus of its SPI
 *               controller: nothing has changed. Else the driver of the flash would take a page that was cut for
 *               a complete one.
 * Context: as kw_dma_start().
 */
int kw_dma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left);

/*
 * State of a channel.
 *   left  NULL, or where to store the bytes not yet written to the destination: while a transfer runs
 *         a snapshot taken during the call, with the precision given at kw_dma_stop() (DMA-330: the
 *         whole length until its thread has loaded the addresses, and when the memory side has a fixed
 *         address); 0 when the channel is idle.
 * Returns KW_DMA_BUSY (a transfer runs); KW_OK (idle: the last transfer completed, was stopped, or
 * there was none); KW_EIO (idle: the last transfer ended with an error); KW_EINVAL (not claimed).
 * Context: any.
 */
int kw_dma_status(const struct kw_device *dev, uint32_t chan, uint32_t *left);

/*
 * Do the work of the controller's interrupt handler once, in the caller's context: for code that
 * runs before the scheduler and for waits that poll (pass a service function that calls this to
 * kw_drv_wait()). Callbacks of finished transfers run inside. A controller that is not ready (suspended, failed,
 * removed) is not touched, because its clock may be off: the result is 0.
 * Returns 1 (a transfer ended, a ring finished a round, or a fault was removed) or 0.
 * Context: any, but never from done() of the same controller.
 */
int kw_dma_poll(const struct kw_device *dev);

/*
 * Poll until the channel is idle: kw_dma_poll(), kw_dma_status(), 1 us of kw_drv_udelay(), again.
 *   timeout_us  microseconds after which the transfer is stopped as by kw_dma_stop().
 * Returns KW_OK (complete; when the completion is only found by the final stop, done() is not called);
 * KW_EIO (ended with an error); KW_ETIMEOUT (not finished in time: stopped. If kw_dma_status() still
 * says KW_DMA_BUSY, the hardware did not confirm the stop: see kw_dma_stop()); KW_EINVAL (not claimed);
 * KW_EPERM (not finished in time, and not stopped: see kw_dma_stop()).
 * Busy-waits. Context: boot, or a thread.
 */
int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us);

/* ---- for the drivers of controllers ---------------------------------------------------------------- */

/* Values of kw_dma_chan.state. */
#define KW_DMA_CH_FREE  0u      /* not claimed */
#define KW_DMA_CH_IDLE  1u      /* claimed, no transfer */
#define KW_DMA_CH_BUSY  2u      /* a transfer runs (a ring stays here until it is stopped) */
#define KW_DMA_CH_LOST  3u      /* released while the hardware did not confirm the stop: it belongs to nobody, counts as
                                 * busy, and no callback is called for it */
_Static_assert(KW_DMA_CH_IDLE == 1u && KW_DMA_CH_BUSY == 2u && KW_DMA_CH_LOST == 3u, "dma_core.c compares these");

/* One channel slot. Written under the controller's lock only. */
struct kw_dma_chan {            /* 12 bytes on a 32-bit CPU */
    void (*done)(void *arg, int status);    /* the consumer's callback or NULL */
    void   *arg;
    uint8_t state;              /* KW_DMA_CH_* */
    uint8_t req;                /* cell 1 of the consumer's reference */
    uint8_t flags;              /* KW_DMA_F_* of the running transfer */
    int8_t  result;             /* how the last transfer ended: KW_OK or KW_EIO. While one runs: KW_EIO once the driver has
                                 * seen a fault of it but no stop that is confirmed; the stop then returns KW_EIO */
};

/* Bits of kw_dma_ctlr.marks. */
#define KW_DMA_M_ON     0x01u   /* set at the end of <driver>_hw_init(), taken away by suspend() and remove() with the lock
                                 * held, before the clock goes off: without it the handler touches no register */
#define KW_DMA_M_LATE   0x02u   /* a stop or a poll has done the work of an interrupt whose handler may still come */

/* FIRST member of the data of every DMA controller driver: the class core finds it at dev->data. All zero
 * before the first probe(), which is right for every member. */
struct kw_dma_ctlr {            /* 12 + 12 x KW_CFG_DMA_CHANNELS bytes */
    kw_drv_spin_t lock;         /* registers shared by the channels, the slots, the driver's own data */
    uint8_t nchan;              /* usable channels: min(hardware, KW_CFG_DMA_CHANNELS); set by <driver>_hw_init() */
    uint8_t bursts;             /* bit of value b (1, 2, 4 .. 128) set: a peripheral burst of b units exists */
    uint16_t burst_bytes;       /* the most bytes one burst may hold, 0xFFFF = no limit; both set by hw_init */
    uint8_t marks;              /* KW_DMA_M_* */
    uint16_t pass;              /* not 0: kw_dma_start() is in start() of the driver now (KW_DMA_ISSUE); else 0, always in an
                                 * image without a register block that is closed to DMA */
    struct kw_dma_chan ch[KW_CFG_DMA_CHANNELS];
};

/*
 * Operations of a controller driver. All three are mandatory. The class core calls them with the
 * controller's lock held, the channel claimed and (start) idle, (stop, left) busy; stop also when it is lost. They never block,
 * busy-wait at most KW_CFG_DMA_TIMEOUT_US per call in total, and call no callback.
 */
struct kw_dma_ops {
    /* Program the channel and start it. x has passed the checks of the class (dir, flags, len and
     * alignment; the burst of a peripheral transfer is one of `bursts` within `burst_bytes`);
     * wl = log2(x->width), 0..3. KW_OK or an error of kw_dma_start(); after an error the hardware of
     * the channel is idle, stays idle, and nothing of the driver's memory is taken. Its first statement asks
     * KW_DMA_ISSUE(): nobody but the class core may call it. */
    int (*start)(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl);
    /* stop and left: their first statement asks KW_DMA_SLOT().
     * Abort the channel, wait (bounded) until the hardware confirms, clear its interrupt causes, free
     * its descriptors. KW_OK: stopped, *left = bytes not written to the destination (0 when the
     * transfer had finished). KW_EIO: stopped, and an error of the transfer was pending in the
     * hardware. KW_ETIMEOUT: not confirmed, nothing is freed. */
    int (*stop)(const struct kw_device *dev, uint32_t chan, uint32_t *left);
    /* Bytes not yet written to the destination, for kw_dma_status(): a snapshot of a running transfer. */
    uint32_t (*left)(const struct kw_device *dev, uint32_t chan);
};

/*
 * Report from the driver's interrupt handler, lock held, for a channel whose state is
 * KW_DMA_CH_BUSY: the transfer has ended (status KW_OK or KW_EIO), or a ring has finished a round
 * (KW_OK). Sets the slot idle (a ring with KW_OK stays busy), stores the result, calls done().
 */
void kw_dma_complete(struct kw_dma_ctlr *c, uint32_t chan, int status);

/*
 * What the interrupt handler of a driver returns, lock held. n: 1 if this run has ended a transfer, reported a
 * round of a ring or removed a fault, else 0. A run without work returns 1, once, when a stop or a poll has done
 * the work: an interrupt that the interrupt controller has latched still brings the handler, and the driver core
 * masks a line whose handler says 0 too often in a row.
 */
static inline int kw_dma_handled(struct kw_dma_ctlr *c, int n)
{
    if (n == 0 && (c->marks & KW_DMA_M_LATE) != 0u) {
        c->marks = (uint8_t)(c->marks & ~KW_DMA_M_LATE);
        n = 1;
    }
    return n;
}

/* 1 if a channel of the controller is busy or lost, else 0 (for suspend). Lock held. */
int kw_dma_busy(const struct kw_dma_ctlr *c);

/* The four ID bytes of an Arm PrimeCell at addr, addr + 4, + 8, + 12 (PeriphID0..3 at 0xFE0),
 * byte 0 in bits 7:0. Boot or thread. */
uint32_t kw_dma_id4(uintptr_t addr);

/*
 * The register blocks that are closed to DMA. A transfer into a register of an eMMC host or of an SPI controller with a flash
 * sends commands to that memory past every check of kw/guard.h, and one into a register of a DMA controller programs such a
 * transfer. kw_dma_start() refuses them, but struct kw_dma_ops is public: whoever has dev->api can jump past it. So each driver
 * asks once more, against copies of the list that kw_dma_start() does not use. With any == 0 (no such block in the image)
 * all of it costs nothing. A loadable driver has no check: the generator refuses it in an image with a closed block.
 *
 * KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi): the FIRST statement of start(), before a register, a list item or a byte of a
 * program is written; dev, chan, x and wl are its arguments.
 *   any     <DRV>_ANY_CLOSED of kw/dtcfg/<drv>.h
 *   lo, hi  <DRV>_CLOSED_LO, <DRV>_CLOSED_HI
 * KW_OK; KW_EGUARD: the call did not come through kw_dma_start(), or a byte that the transfer would read or write is closed: a
 * trip (kw/guard.h). The driver returns it and has touched nothing. Lock held.
 *
 * KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi): before a handler starts the next command, or the next round, of a transfer that
 * runs. y: src and dst as the hardware or the program holds them NOW, len: the bytes of the piece, dir and flags of the transfer.
 * KW_EGUARD: as above; the driver stops the channel and reports KW_EIO with kw_dma_complete(). Lock held.
 *
 * KW_DMA_SLOT(any, dev, chan, slots): the FIRST statement of stop() and left(), which have an address as well: that of the registers
 * of the channel. For a number that the class core never gives they are those of another device, and a stop writes.
 *   slots  a constant: the channels for which the driver has data. Not nchan, which is RAM.
 * KW_OK; KW_EGUARD: no such channel, so somebody has called past the class: a trip. The driver has touched nothing. Lock held.
 *
 * KW_DMA_LIFE(any, dev, what): the first question of probe() and resume(), with KW_DMA_LIFE_START, and of suspend() and remove(),
 * with KW_DMA_LIFE_STOP. Is it the driver core that calls? Somebody who has found the function in dev->drv would stop the channels
 * in the middle of the data of a flash. KW_OK; KW_EGUARD: this device is not being started, or stopped, now: a trip. The driver
 * has touched nothing, no clock either. Any context.
 */
#define KW_DMA_LIFE_START   0x102u
#define KW_DMA_LIFE_STOP    0x103u
#ifdef KW_MODULE_BUILD
#define KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi)     ((void)(chan), (void)(wl), KW_OK)
#define KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi)   ((void)(y), KW_OK)
#define KW_DMA_SLOT(any, dev, chan, slots)              ((void)(chan), KW_OK)
#define KW_DMA_LIFE(any, dev, what)                     KW_OK
#else
#define KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi)     KW_DMA_ISSUE_(any, dev, chan, x, wl, lo, hi)
#define KW_DMA_ISSUE_(any, dev, chan, x, wl, lo, hi)    KW_DMA_ISSUE_##any(dev, chan, x, wl, lo, hi)
#define KW_DMA_ISSUE_0(dev, chan, x, wl, lo, hi)        ((void)(chan), (void)(wl), KW_OK)
#define KW_DMA_ISSUE_1(dev, chan, x, wl, lo, hi)        kw_dma_issue(dev, chan, x, wl, lo, hi)
#define KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi)   KW_DMA_REISSUE_(any, dev, chan, y, wl, lo, hi)
#define KW_DMA_REISSUE_(any, dev, chan, y, wl, lo, hi)  KW_DMA_REISSUE_##any(dev, chan, y, wl, lo, hi)
#define KW_DMA_REISSUE_0(dev, chan, y, wl, lo, hi)      ((void)(y), KW_OK)
#define KW_DMA_REISSUE_1(dev, chan, y, wl, lo, hi)      kw_dma_reissue(dev, chan, y, wl, lo, hi)
#define KW_DMA_SLOT(any, dev, chan, slots)              KW_DMA_SLOT_(any, dev, chan, slots)
#define KW_DMA_SLOT_(any, dev, chan, slots)             KW_DMA_SLOT_##any(dev, chan, slots)
#define KW_DMA_SLOT_0(dev, chan, slots)                 ((void)(chan), KW_OK)
#define KW_DMA_SLOT_1(dev, chan, slots)                 ((chan) < (slots) ? KW_OK : kw_dma_no_slot(dev, chan))
#define KW_DMA_LIFE(any, dev, what)                     KW_DMA_LIFE_(any, dev, what)
#define KW_DMA_LIFE_(any, dev, what)                    KW_DMA_LIFE_##any(dev, what)
#define KW_DMA_LIFE_0(dev, what)                        KW_OK
#define KW_DMA_LIFE_1(dev, what)                        kw_dma_life(dev, what)
/* Private: the cold half of the first two, and the others. how: wl, and KW_DMA_AGAIN for a transfer that runs. */
#define KW_DMA_AGAIN        0x100u
int kw_dma_issue_cold(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how);
int kw_dma_no_slot(const struct kw_device *dev, uint32_t chan);
int kw_dma_life(const struct kw_device *dev, uint32_t what);
/* A start of the data phase of a flash. In kw_dma_chan.flags only, never in kw_dma_xfer.flags; it opens nothing by itself. */
#define KW_DMA_F_OWNER      0x80u
#define KW_DMA_PASS_OWNER   0x8000u         /* the same in kw_dma_ctlr.pass */
/* The open pass names the transfer and the channel. Bit 0 is set: it is never 0. */
static inline uint32_t kw_dma_pass_open(const struct kw_dma_xfer *x, uint32_t chan)
{
    return (((uint32_t)(uintptr_t)x >> 2 ^ chan << 10) & 0x7FFEu) | 1u;
}
/* 0: no byte of [at, at + len) lies from lo to hi, also when the range goes around the end of the address space. An address that does
 * not advance is asked with len, too: 1 only means that the cold half has to look. */
static inline int kw_dma_near(uint32_t at, uint32_t len, uint32_t lo, uint32_t hi)
{
    return at - lo <= hi - lo || lo - at < len;
}
static inline __attribute__((always_inline))
int kw_dma_issue(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl, uint32_t lo, uint32_t hi)
{
    struct kw_dma_ctlr *c = dev->data;

    if (c->pass != kw_dma_pass_open(x, chan) || kw_dma_near(x->src, x->len, lo, hi) || kw_dma_near(x->dst, x->len, lo, hi))
        return kw_dma_issue_cold(dev, chan, x, wl);
    c->pass = 0u;                           /* for one start */
    return KW_OK;
}
static inline __attribute__((always_inline))
int kw_dma_reissue(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *y, uint32_t wl, uint32_t lo, uint32_t hi)
{
    return kw_dma_near(y->src, y->len, lo, hi) || kw_dma_near(y->dst, y->len, lo, hi) ? kw_dma_issue_cold(dev, chan, y, wl | KW_DMA_AGAIN) : KW_OK;
}
#endif

#if KW_CFG_DRIVER_MODULES
/*
 * Register the driver of a DMA controller that lives in a module. It is kw_driver_register() under a
 * name of its own, so that its export key covers struct kw_driver, struct kw_dma_ops and struct kw_dma_ctlr and a
 * module built for another layout is refused when it is loaded.
 *   drv     the driver object of the module; its api points to a struct kw_dma_ops, and the data of its
 *           devices begins with a struct kw_dma_ctlr.
 *   compat  the compatible id the driver binds to, as for kw_driver_register().
 * Returns what kw_driver_register() returns (kw/device.h). Context: the init function of a module.
 */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/*
 * For the unload of a module, called by kw_dev_cb_purge(): every channel whose callback or argument lies in
 * the block [lo, hi) of the module is stopped and released, with the reference that kw_dma_request() took.
 * Returns their number, those included whose hardware did not stop: they are still claimed, and the caller
 * asks again. Context: thread.
 */
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);
#endif

#endif /* KW_DRIVERS_DMA_H */
