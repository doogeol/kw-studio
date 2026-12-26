# kw-rtos design: SPI controllers with DMA, two example controllers (`spi-dma.md`)

Orders: `decisions/shared.md` 21, entry 15:05 points 8 and 9, entry 16:20 point 6. Replaces the `xspi` table of bus-class 3.16, the body of bus-class 4.5
and the `kw,placeholder-spi` binding of 3.13. Changes nothing in `nor-user.md` and `dma.md`. Firmware only (SEPARATION).

Marks: **[I]** invented for the example, no real chip. **[T]** compiled and run here: `tmp-spidma/check/` (`spi_dma.c`, `xspi.c`, `xqspi.c`: the first draft of the
implementation; compiled against the kernel headers of the tree and the declarations of `dma.md` 3.1, `bus-class.md` 3.7 and `nor-user.md` 4.1, GCC 13.3 `-Os` for Cortex-M3, M0 and M7
and the host compiler, project warnings as errors; run on the host over `dma_core.c` of dma.md 4.1 with a stand-in controller and models of the two IPs: 6.4). The files directly in
`tmp-spidma/` are the superseded first sketch. **Never executed on a Cortex-M.** **[E]** estimate, to be measured on `emu_m3` and frozen as a limit test.

## 1. `xspi`: shift register with two FIFOs [I]

**1.1 Registers** (32 bit, offsets from `res.base`; the bits of bus-class 3.16 keep their places).

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN` (0: FIFOs emptied, shifter stopped, request lines low), [1] `CPHA`, [2] `CPOL`, [3] `LSBF`, [4] `CSHIGH`, [10:8] chip select number, [13:12] `LINES` = log2 of the lines: 0 one (IO0 out, IO1 in, full duplex), 1 two, 2 four (half duplex), [14] `DIROUT` (with `LINES` != 0: 1 = the lines are driven with the transmit word, nothing is received; 0 = released and sampled, a transmit word only makes the clocks of one word), [15] `RXDIS` received words are dropped (instances with `CAPS.RXDIS`), [16] `CSON`. Changing [15:12] while `BUSY`: violation |
| 0x04 | `CLKDIV` | RW | [15:0] SCK = input clock / (2 x (`CLKDIV` + 1)) |
| 0x08 | `DATA` | RW | byte access allowed (DMA). write: push (violation: full, or `CSON` 0); read: pop (violation: empty) |
| 0x0C | `STATUS` | R / W1C | [0] `BUSY` shifter active or transmit FIFO not empty, [1] `RXVALID` receive FIFO not empty, [2] `TXNF`, [3] `RXOVR` (W1C) a word arrived with the receive FIFO full and was lost, [13:8] `RXLVL`, [21:16] `TXLVL` |
| 0x10 | `FIFOCFG` | RW | [5:0] `RXTHR`, [13:8] `TXTHR`, [16] `RXDMAEN`, [17] `TXDMAEN`. The thresholds act on the request lines only; one write may set them together with the enables |
| 0x14 | `CAPS` | RO | [7:0] depth of each FIFO (4..32), [9:8] most lines (as `LINES`), [10] `RXDIS` exists |

Request lines: `rx_breq = RXDMAEN && RXLVL >= RXTHR`, `tx_breq = TXDMAEN && depth - TXLVL >= TXTHR`; single-request lines (`RXVALID`, `TXNF`) exist
in the model and are not relied on. The shifter takes the next word as soon as one is there: **the clock never waits for the receiver**, so the
receive FIFO can overrun (as in a classic SSP). No interrupt line.

**1.2 Declarations** (`drivers/spi/xspi.h`).

```c
struct xspi_data {
    struct kw_spi_bus bus;          /* first: the class part */
#if XSPI_ANY_DMA
    struct kw_spi_dma dma;          /* section 3; 24 bytes on M3 */
#endif
    uint32_t ctrl;                  /* CTRL of the configuration in force, chip select released */
    uint32_t byte_us;               /* 100 + two byte times at the rate in force (bus-class 4.5) */
    uint8_t  depth, caps;           /* CAPS[7:0]; CAPS[15:8]: bits 1:0 most lines, bit 2 RXDIS */
};
struct xspi_cfg {                   /* generated: kw/dtcfg/xspi.h */
    struct kw_res res;
    const struct kw_device *dma;    /* NULL: no dmas, or the DMA controller is disabled */
    uint16_t dma_min;               /* kw,dma-min */
    uint8_t  num_cs, dma_rx_chan, dma_rx_req, dma_tx_chan, dma_tx_req;     /* chan 255: no such entry */
};
int xspi_hw_init(const struct kw_device *dev);  /* probe (ONCE: it counts the clock), resume: clock on, CTRL 0, FIFOCFG 0, read CAPS, forget cfg */
extern const struct kw_driver kw_drv_xspi;
```

**1.3 Driver.** `xspi_setup()` is the first half of bus-class 4.5; only `sck == 0` becomes `sck < 16` (the limit of a piece, 3.2, then fits 32 bits). One function moves one
phase (388 B [T]); `transfer` and `mem` are sequences of it.

```c
/* One phase of the running chip-select cycle. mode: CTRL[15:12] of the phase. tx NULL: send FFh; rx NULL: drop. */
static int xspi_move(const struct kw_device *dev, uint32_t mode, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    if ((d->caps & XSPI_CAP_RXDIS) == 0u) mode &= ~XSPI_CTRL_RXDIS;     /* a revision without it receives and drops */
    rxon = (mode & (XSPI_CTRL_RXDIS | XSPI_CTRL_DIROUT)) == 0u;
    r = kw_reg_poll32(base + XSPI_STATUS, XSPI_ST_BUSY, 0u, d->byte_us * d->depth);    /* lines change on an idle wire */
    if (r != KW_OK) return r;
    kw_reg_write32(base + XSPI_CTRL, d->ctrl | XSPI_CTRL_CSON | mode);
#if XSPI_ANY_DMA
    j = (struct kw_spi_dma_job){ .tx = tx, .rx = rx, .len = len, .reg = (uint32_t)base + XSPI_DATA,
                                 .sides = KW_SPI_DMA_TX | rxon };                       /* KW_SPI_DMA_RX is 1 */
    while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {                                 /* 0: the loop below */
        kw_reg_write32(base + XSPI_FIFOCFG, d->dma.burst * 0x101u | XSPI_FC_TXDMAEN | (rxon << 16));   /* requests on AFTER the starts */
        r = kw_drv_wait(&d->dma.wait, d->dma.dma, kw_dma_poll, 1000u + n * (d->byte_us - 99u));        /* the DMA controller's lines wake */
        kw_reg_write32(base + XSPI_FIFOCFG, 0u);                                        /* requests off BEFORE the stops */
        r = kw_spi_dma_end(&d->dma, &j, r);
        if (r != KW_OK) return r;                                                       /* xspi_end() empties the FIFOs */
    }
    tx = j.tx; rx = j.rx; len = j.len;                                                  /* the tail, or everything */
#endif
    sent = 0u; got = rxon ? 0u : len; bit = rxon ? XSPI_ST_RXVALID : XSPI_ST_TXNF;
    while (got < len || sent < len) {
        st = kw_reg_read32(base + XSPI_STATUS);
        k = rxon ? XSPI_ST_RXLVL(st) : 0u;                                  /* words to take */
        got += k;                                                           /* they are taken before the next are given */
        room = d->depth - (rxon ? sent - got : XSPI_ST_TXLVL(st));          /* words to give: never more on the way than the */
        if (room > len - sent) room = len - sent;                           /* receive FIFO holds */
        if (k == 0u && room == 0u) {
            r = kw_reg_poll32(base + XSPI_STATUS, bit, bit, d->byte_us);    /* KW_ETIMEOUT: the IP did not finish a word */
            if (r != KW_OK) return r;
            continue;
        }
        /* pop k words: *rx++ = DATA, or read and drop */
        sent += room;   /* push room words: DATA = *tx++, or FFh. Four loops, the NULL tests outside: 36 B [T] for 7 cycles a byte (counted) */
    }
    return KW_OK;       /* no look at RXOVR: a lost word is a missing word, which every path above answers with KW_ETIMEOUT */
}
```

- `xspi_end(dev, r)`: `KW_OK` → wait for `BUSY` 0 (the end of a transmit on the wire). Error → `CTRL = ctrl & ~EN` (FIFOs empty),
  clear `RXOVR`. Last on every path: `CTRL = ctrl` (chip select off).
- `transfer`: `xspi_setup()`; per buffer `xspi_move(dev, rx == NULL ? RXDIS : 0, tx, rx, len)`; `xspi_end()`. One line, full duplex.
- `mem`: `al = flags & 3`, `dl = (flags >> 2) & 3` (log2 of the lines), `db = dummy << al` (dummy bits on the wire). `KW_ENOTSUP` before any
  register access: `al` or `dl` 3 or above `CAPS`; `db` no multiple of 8 or above 64 (the FIFO type sends dummy clocks as whole FFh bytes on the
  address lines, so the mode byte reads FFh by construction); `addr_len` not 0, 3, 4; `bits` != 8; chip select above `num-cs`.
  `KW_SPI_MEM_CHECK` returns here. Header `h[13]` = opcode, address (high byte first), `db / 8` x FFh: `h[0]` on one line, `h[1..]` on the address
  lines (one phase when `al` is 0), always by the loop (13 is below the binding minimum 16 of `kw,dma-min`: static assertion). Data: out
  `xspi_move(dev, dl ? dl << 12 | DIROUT : RXDIS, out, NULL, len)`, in `xspi_move(dev, dl << 12, NULL, in, len)`.
- So a read (1, 2 or 4 lines) runs two channels: receive into the buffer, transmit from a fixed FFh byte that makes the clocks. A program runs
  one. A free transfer with `tx` and `rx` runs both with data. The DMA does not know lines: the phase is in `CTRL` before, bytes are bytes.

- `probe`: `xspi_hw_init()`, `kw_spi_dma_init()` (refused: clock off again, its result), `kw_spi_bus_init()`. `suspend`: bus lock, `CTRL` 0, clock off, unlock. `remove`: `suspend`, then
  `kw_spi_dma_exit()`. `resume` = `xspi_hw_init`. The same four in `xqspi`.

## 2. `xqspi`: command controller [I]

**2.1 Registers.**

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN`, [1] `MODE3` (else mode 0), [4] `DONEIE`, [5] `ERRIE`, [10:8] chip select number (asserted by the hardware for the command, active low) |
| 0x04 | `CLKDIV` | RW | as `xspi` |
| 0x08 | `CMD` | RW | [7:0] opcode (one line), [9:8] `ADDRLEN` 0 none, 1 three bytes, 2 four, [11:10] `ALINES` log2 of the lines of address and dummy, [13:12] `DLINES`, [14] `DIROUT`, [20:16] `DUMMY` clocks 0..31 (the address lines are high during the first two, then released), [30] `ABORT` (written alone: the command ends at once, chip select released, FIFO emptied, no `DONE`), [31] `GO`: select, opcode, address, dummy, `LEN` data bytes, release. `GO` while `BUSY`: violation |
| 0x0C, 0x10 | `ADDR`, `LEN` | RW | address; data bytes (32 bit, 0 = no data phase) |
| 0x14 | `DATA` | RW | the ONE data FIFO, byte access allowed: read pops (in), write pushes (out) |
| 0x18 | `STATUS` | R / W1C | [0] `BUSY`, [1] `DONE` (W1C) the command ended on the wire, [2] `ERR` (W1C) a FIFO access that could not be served (read empty, write full; CPU or DMA): the command ended as by `ABORT`, [3] `RXNE`, [4] `TXNF`, [13:8] `LVL` |
| 0x1C | `FIFOCFG` | RW | [5:0] `THR`, [16] `DMAEN` |
| 0x20 | `CAPS` | RO | [7:0] FIFO depth, [9:8] most lines |

SCK **pauses** while the FIFO is full (in) or empty (out): nothing is lost, a command never ends early. One request line:
`dreq = DMAEN && (in: LVL >= THR; out: BUSY && depth - LVL >= THR while bytes are wanted)`. A receive must NOT need `BUSY`: the last burst lies in the FIFO when the
command has ended on the wire, and would never be requested [T: time-out of every read whose length is a multiple of the burst]. Interrupt level = `(DONEIE && DONE) || (ERRIE && ERR)`.

**2.2 Declarations** (`drivers/spi/xqspi.h`).

```c
struct xqspi_data { struct kw_spi_bus bus;
#if XQSPI_ANY_DMA
    struct kw_spi_dma dma;
    kw_drv_spin_t lock;             /* xqspi_isr() against the end of a failed command (driver rules 5, 7) */
#endif
    uint32_t ctrl, byte_us; uint8_t depth, lines; };
struct xqspi_cfg { struct kw_res res; const struct kw_device *dma; uint16_t dma_min; uint8_t num_cs, dma_chan, dma_req; };
int xqspi_hw_init(const struct kw_device *dev);     /* clock on, CTRL 0, CMD = ABORT, FIFOCFG 0, read CAPS, forget cfg */
extern const struct kw_driver kw_drv_xqspi;         /* .isr = xqspi_isr, always: the dispatch calls it untested. Without XQSPI_ANY_DMA it is "return 0" */
```

**2.3 Driver** (`xqspi_mem()` 672 B, the rest 322 B [T]).

```c
checks (below) -> KW_ENOTSUP;  KW_SPI_MEM_CHECK -> KW_OK;  hz 0 -> KW_EINVAL        /* no register touched so far */
cfg new: CLKDIV, byte_us, d->ctrl = EN | MODE3? | cs << 8 | (XQSPI_ANY_DMA ? ERRIE : 0), CTRL = d->ctrl
limit = d->byte_us * (depth + 16)       /* every poll below: a full FIFO, and the header of up to 71 clocks before the first data byte */
STATUS = DONE | ERR (W1C);  ADDR = op->addr;  LEN = op->len
go = GO | opcode | (addr_len ? addr_len - 2 : 0) << 8 | al << 10 | dl << 12 | (out ? DIROUT : 0) | dummy << 16
j = { .tx = out ? data.out : NULL, .rx = out ? NULL : data.in, .len = op->len, .reg = base + DATA, .sides = out ? TX : RX }
while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0) {          /* the channel runs BEFORE the command starts */
    FIFOCFG = d->dma.burst | DMAEN;
    if (go != 0) CMD = go;  go = 0;                         /* later pieces: the command runs already, SCK was pausing */
    r = kw_drv_wait(&d->dma.wait, dev, xqspi_service, 1000u + n * (d->byte_us - 99u));
    FIFOCFG = 0;
    r = kw_spi_dma_end(&d->dma, &j, r);  if (r != KW_OK) goto fail;
}
if (go != 0) CMD = go;
while (j.len != 0) {                                        /* the tail, or everything */
    k = LVL(STATUS);  if (out) k = depth - k;
    if (k == 0) { r = kw_reg_poll32(STATUS, out ? TXNF : RXNE, same, limit);  if (r != KW_OK) goto fail;  continue; }
    k = min(k, j.len);  j.len -= k;  move k bytes between DATA and the buffer       /* one loop per direction */
}
r = kw_reg_poll32(STATUS, DONE | ERR, DONE, limit);         /* the end on the wire. ERR set: never KW_OK */
if (r == KW_OK) return KW_OK;
fail:                                                       /* the three writes under d->lock (without DMA: only ABORT, no lock) */
CMD = ABORT;  STATUS = ERR;  CTRL = d->ctrl;                /* select released, FIFO empty, cause cleared, ERRIE on again */
return r;
```

**Refused** (`KW_ENOTSUP`): every free transfer (`xqspi_transfer()` is `return KW_ENOTSUP;`: only memories sit on this bus, and the generator says so
at build time, 4); `bits` != 8; a mode other than 0 and 3; LSB first; active-high select; chip select above `num-cs`; lines above `CAPS`; `dummy`
above 31; `addr_len` not 0, 3, 4. It runs every command of nor-user 4.1, EBh with 6 or 10 dummy clocks included.

**Interrupt.** The driver uses one cause, `ERR`: a FIFO fault (burst and threshold apart, wrong request line) while a DMA piece runs wakes the thread at once instead of at the
time-out. `ERRIE` stays on: the polled loop never causes `ERR`, so nothing is switched per piece and a good command takes no lock for it. `xqspi_isr()` (64 B): under `d->lock`, if
`STATUS.ERR`: `CTRL = d->ctrl & ~ERRIE` (the line falls; `ERR` stays, so the command cannot end with `KW_OK`), `kw_drv_wake(&d->dma.wait)`, return 1; else 0. `ERR` always leads to
`fail`, which clears it under the same lock: no handler of this command reaches the next one. `xqspi_service()`, what `kw_drv_wait()` polls: `kw_dma_poll()`, then `xqspi_isr()`. A
fault in the last burst of a piece, where the channel completes all the same, ends by `limit` with `KW_ETIMEOUT`. FIFO work by interrupt is not built: the polled loop is faster on the
M3, and DMA is the way to free the CPU.

## 3. The shared DMA part

**3.1 Helper, not pattern: by bytes.** Helper 614 B once on M3 (begin 282, init 120, end 102, stop 48, exit 40, callback 22; M0 654 [T]); a driver adds
198 B (`xspi`) or 322 B (`xqspi`, with its handler) against its build without DMA [T]. The same sequence inside a driver is about 450 B [E]: with one controller in the image
the helper costs about 150 B, with two it saves. It is taken because order, outcome, dead channel and unmap rules then exist once and are tested
once, and the real driver is three register writes around two calls. `include/kw/drivers/spi_dma.h` (controller drivers only, not exported):

```c
#define KW_SPI_DMA_RX   1u      /* job.sides: the receive channel runs */
#define KW_SPI_DMA_TX   2u      /* ... the transmit channel */
#define KW_SPI_DMA_MAX  4095u   /* most bytes of a piece: one block of a PL080, which every controller takes without a list */

struct kw_spi_dma {             /* per controller, RAM: 24 bytes on M3 */
    const struct kw_device *dma;        /* NULL: none */
    struct kw_drv_wait wait;            /* what the driver hands to kw_drv_wait(); a handler of its own wakes it on an error */
    uint32_t min;                       /* shortest piece for DMA; UINT32_MAX: no DMA (none, or given up) */
    uint8_t  chan[2];                   /* [0] receive, [1] transmit; equal: one request line for both directions */
    uint8_t  burst;                     /* units per request = FIFO threshold of the controller */
    uint8_t  pending;                   /* channels that have not completed; guarded by the lock of the DMA controller */
    KW_DMA_BUF(scratch, 1u);            /* fixed source (FFh) or sink */
};
struct kw_spi_dma_job {         /* one data phase, on the driver's stack: 32 bytes */
    const uint8_t *tx;          /* NULL with KW_SPI_DMA_TX: FFh from scratch (KW_DMA_F_SRC_FIXED) */
    uint8_t *rx;                /* NULL with KW_SPI_DMA_RX: into scratch (KW_DMA_F_DST_FIXED) */
    uint32_t len;               /* bytes still to move; kw_spi_dma_end() advances tx, rx and len */
    uint32_t reg;               /* bus address of the data register */
    uint32_t sides;             /* KW_SPI_DMA_RX | KW_SPI_DMA_TX */
    uint32_t n, bus[2];         /* helper: bytes and mapped addresses of the running piece */
};
/* probe, the data of the device zeroed. rx, tx: channel | request << 8; equal: one channel. Claims the channels, burst =
 * kw_dma_burst(dma, 1, depth / 2). dma NULL: KW_OK, no DMA. Else the result of kw_dma_request(): the probe of the SPI
 * controller fails with it (dma.md 4.5) and nothing is claimed. Thread or boot. */
int kw_spi_dma_init(struct kw_spi_dma *s, const struct kw_device *dma, uint32_t rx, uint32_t tx, uint32_t depth, uint32_t min);
/* remove, no transfer runs or can start: release the channels. Thread. */
void kw_spi_dma_exit(struct kw_spi_dma *s);
/* Start a piece of j: map and start receive, then transmit. Returns its bytes (a multiple of burst and KW_DMA_ALIGN, at
 * most KW_SPI_DMA_MAX), or 0 = move the data yourself: no DMA, j->len < min, tx or rx not aligned to KW_DMA_ALIGN, the
 * thread cannot block, both sides with tx == rx, kw_dma_map() refused, a start refused (gives DMA up). After 0 nothing
 * runs and nothing is mapped, but for a receive channel that did not confirm its stop: DMA is given up then, its buffer
 * is unmapped, too: its request lines are off for good (own, `dma-ownership.md` D6). After another value the driver switches its request lines on
 * and calls kw_drv_wait(&s->wait, ...). Thread, bus lock held, request lines off, no spinlock held. */
uint32_t kw_spi_dma_begin(struct kw_spi_dma *s, struct kw_spi_dma_job *j);
/* After the wait, request lines OFF: stop transmit, stop receive, unmap, decide. r: result of the wait. KW_OK: all
 * bytes of the piece moved, j advanced. KW_EIO: a channel reported an error, the wait was ended by the handler of the
 * driver with bytes left, or a channel did not stop (own: its buffer is unmapped all the same). KW_ETIMEOUT: bytes were left. After any
 * error DMA is given up. Thread, no spinlock held. */
int kw_spi_dma_end(struct kw_spi_dma *s, struct kw_spi_dma_job *j, int r);
```

Body (`tmp-spidma/check/spi_dma.c` [T]). `begin`: the tests; `n = min(len, 4095)` rounded down to burst and `KW_DMA_ALIGN`; `pending` = channels;
`kw_drv_wait_prepare(&s->wait, s->dma)`; per side, receive first: map (the buffer with `n`, or `scratch` with its whole size, set to FFh when it is the source),
`kw_dma_start()` with `{ reg / bus, n, width 1, burst, FIXED flag }`; a failed second start stops and unmaps the first. Callback, static: an error, or the last
`KW_OK`, wakes. `end`: per side, transmit first: `st = kw_dma_stop(.., &left)`; `KW_ETIMEOUT` → `KW_EIO`, no unmap; else unmap; other error → it; `left != 0` → the
wait's error, or `KW_EIO` when the wait said `KW_OK`; `KW_EIO` of one side wins over the time-out of the other. The outcome has one source, the stop (dma.md 4.5, all five rows of
its table).

**3.2 Rules.**

| Question | Rule |
|---|---|
| Which pieces | `len >= kw,dma-min` (default 128 = the break-even of 6.5); buffer aligned to `KW_DMA_ALIGN` (4; 32 with a data cache); `kw_drv_can_block()` is 1 (before the scheduler, in a handler, interrupts masked: the FIFO loop); controller present and not given up |
| Alignment, tail | `kw_dma_map()` refuses a start or a length that is no multiple of `KW_DMA_ALIGN`: a buffer at another address goes by the loop, whole (`kw_flash_read()` into an odd address uses no DMA: say so in the guide). Width 1, any length: the DMA part is a multiple of the burst and of `KW_DMA_ALIGN`; the tail (below every request threshold, or below 32 with a cache) goes by the FIFO loop in the same chip-select cycle. No driver relies on single requests, on `arm,pl330-periph-burst` or on the PL080 tail forms |
| Long transfers | pieces of at most 4,095 bytes rounded down (4,088 with burst 8) inside one cycle: the longest block that every controller takes without list memory, so a start never answers `KW_ENOMEM`. 4 KiB = one piece and 8 bytes by the loop. `xspi` makes no clock without a transmit word, `xqspi` pauses SCK |
| Cache | `kw_dma_map()` does the cache work; M0, M3: no cache. `scratch` has its own cache line and is mapped with its whole size (length 1 would be refused) |
| Both directions | both channels with data. `tx == rx` (in place, or both NULL on a revision without `RXDIS`): the loop |
| One direction | `xspi` read: receive + transmit of the fixed FFh byte; `xspi` write: transmit only, on a revision without `RXDIS` + receive into the fixed byte; `xqspi`: one channel, the hardware counts |
| Thresholds | `RXTHR = TXTHR = burst` (`xqspi`: `THR`), written with the enables from the ONE stored number, so thresholds and burst cannot differ; the loop reads fill levels and needs none. Depth 16: PL080 8, DMA-330 8, DMA-250 1 (8 with `kw,trigger-blocks`). Depth 4: PL080 1 (it has no 2), DMA-330 2. A DMA-330 with burst 1 would wait for single requests (dma.md D3): the smallest depth of 4 excludes it |
| Overrun (`xspi`) | with `RXTHR = depth / 2` the receive channel may be late by `depth / 2` word times; the board gives it the more urgent channel (4). Seen as `RXOVR`: the receive channel never completes, `KW_ETIMEOUT`, DMA given up. The loop cannot overrun |
| Who wakes | the interrupt lines of the DMA controller: `kw_drv_wait_prepare()` gets the DMA controller, not the SPI controller, because it blocks only if the device it is given has its lines on; `xspi` has none and would spin for the whole transfer [T] |
| End of a transmit | DMA done = the last byte is in the FIFO, not on the wire. `xspi_end()` and the head of the next `xspi_move()` poll `BUSY` 0 (limit `depth` x `byte_us`), `xqspi` polls `DONE`. Select and lines never change earlier |
| Time-out | of a piece: `1000 + n x (1 + 16,000,000 / sck)` us = at least twice the wire time + 1 ms (4 KiB above 16 MHz: 5.1 ms), from the rate in force; `kw_drv_wait()` adds up to two ticks |
| Errors | DMA: `done(KW_EIO)` or an error found by the stop → `KW_EIO`; stop not confirmed → `KW_EIO`, buffer unmapped (own, `dma-ownership.md` D6: the request lines are off for good; they MUST be low while their enables are off). SPI: `RXOVR` above; `xqspi` `ERR` → woken, `KW_EIO` (2.3); polled phases `KW_ETIMEOUT` as before |
| After a failure | the transfer returns its error, select released, FIFOs empty. The driver does NOT repeat it (a page program needs a new write enable; the NOR driver passes the error on). The channels go back to the DMA controller (`kw_spi_dma_exit()`, own), `min = UINT32_MAX`: from the next transfer on the controller moves its data itself, same results, until the next start of the system. No log line (a driver has no log call): the error of that one transfer is the sign. A wrong request number on a derived board costs one failed read, not the device |
| Probe | a channel that is claimed, missing or named without its partner: `kw_dma_request()` refuses, the probe fails (dma.md 4.5) and gives back only what it has claimed itself |
| Suspend | `suspend()` of the SPI controller takes the bus lock (bus-class 4.1): it waits for the running transfer, no channel is busy. Channels stay claimed. The SPI controller has the DMA controller as a `dev` member: suspended before it, resumed after it; `resume` = `hw_init` |
| Contexts, locks | Thread with the bus mutex: `begin`, wait, `end`; no spinlock held when `kw_dma_*()` is called (dma.md rule 2). The callback of both channels runs with the lock of the DMA controller held: that lock guards `pending` and the wake-up, no second one is taken (a round trip costs up to 200 cycles with the software lock); it calls no `kw_dma_*()` (rule 1). The thread writes `pending` only while no channel of it runs. `xqspi_isr()` takes `d->lock`, never a DMA call under it. `kw_dma_stop()` in the thread ends the callbacks (rule 3), and `fail` ends the handler of the SPI controller (2.3): no event of a finished piece reaches the next one, also with thread and handlers on different cores [T]. Lock round trips of a 4 KiB read [T]: `xqspi` 3, `xspi` 6, all in `kw_dma_start()`, handler and `kw_dma_stop()` |
| NOR driver | `kw_spi_mem_held()` as before: same results and the same bytes, lines and clocks on the wire with and without DMA (6.2 compares traces) |
| Two controllers, two chips | all state is in `dev->data`, no file-scope variable: instances of one driver, or of both, run at the same time on their own channels of one DMA controller or of two. Two chips on one bus take turns by the bus lock; mode, rate and select change between commands only |

## 4. Devicetree

Fields added to `dts/bindings/spi/xspi.json` (`xqspi.json`: compatible `kw,placeholder-qspi`, `"isr": true`, one entry `"rx-tx"` → `dma_chan`,
`dma_req`):

```json
    {"name": "dma",         "type": "dev", "phandles": "dmas", "entry": "rx", "class": "dma", "optional": true},
    {"name": "dma_min",     "type": "u16", "prop": "kw,dma-min", "default": 128, "min": 16},
    {"name": "dma_rx_chan", "type": "u8",  "phandles": "dmas", "entry": "rx", "cell": 0, "default": 255},
    {"name": "dma_rx_req",  "type": "u8",  "phandles": "dmas", "entry": "rx", "cell": 1, "default": 0},
    {"name": "dma_tx_chan", "type": "u8",  "phandles": "dmas", "entry": "tx", "cell": 0, "default": 255},
    {"name": "dma_tx_req",  "type": "u8",  "phandles": "dmas", "entry": "tx", "cell": 1, "default": 0}
```

```dts
	/* soc/kwref_arm/soc.dtsi. PLACEHOLDER: every address, line, channel and request number is invented. */
	spi0: spi@40006000 {
		compatible = "kw,placeholder-spi";
		reg = <0x40006000 0x100>;  clocks = <&clkc KWREF_CLK_SPI0>;  num-cs = <2>;
		dmas = <&dma0 2 4>, <&dma0 3 5>;	/* PL080 <channel request-line>: receive on the more urgent channel */
		dma-names = "rx", "tx";
	};
	qspi0: spi@40007000 {
		compatible = "kw,placeholder-qspi";
		reg = <0x40007000 0x100>;  interrupts = <13 2>;  clocks = <&clkc KWREF_CLK_QSPI0>;
		dmas = <&dma0 4 6>;  dma-names = "rx-tx";  status = "disabled";
	};
	/* soc/kwref_arm_b/soc.dtsi: derived chip, a DMA-330 in the place of the PL080. Only the differences (dma.md 3.7: another IP = a new node). */
	/delete-node/ &dma0;
	dma0: dma@40020000 { compatible = "arm,pl330"; /* reg, clocks, #dma-cells as before */ interrupts = <8 2>, <9 2>, <10 2>, <11 2>, <12 2>; };
	&spi0 { dmas = <&dma0 2 7>, <&dma0 3 8>; };	/* cell 1 is now the peripheral request interface */
	&qspi0 { dmas = <&dma0 4 9>; };
	/* boards/ref_m3/board.dts: one controller, two chips on its two selects (shared.md 21, 16:20 points 7, 8, form a). */
	&spi0 { nor0: flash@0 { reg = <0>; /* Winbond 128 Mbit */ }; nor1: flash@1 { reg = <1>; /* Puya 64 Mbit */ }; };
	/* boards/ref_m3_pio/board.dts: the board of the base without DMA for the flash. */
	&spi0 { /delete-property/ dmas; /delete-property/ dma-names; };	/* all users at once: &dma0 { status = "disabled"; }; */
	/* boards/ref_m3_q/board.dts: two controllers at work, one chip on each (form b). */
	/delete-node/ &nor0;  &qspi0 { status = "okay"; nor0: flash@0 { /* as before */ }; };	/* nor1 stays on spi0 */
```

Derivatives without a change of shared code: another DMA controller, other channels or request numbers, no DMA: the lines above. Another FIFO
depth, fewer lines, no `RXDIS` (a chip revision): the driver reads `CAPS`; a real IP without such a register gets binding properties
(`fifo-depth`, flags) with the same members. A quirk of a variant: a flag property and a `flags` member, as `kw,erratum-tx-stall` of `xuart`.
`kw,dma-min`: a board whose DMA start is dearer (DMA-330) raises it. One line wired: `spi-rx-bus-width` of the flash node (nor-user 4.2).

The generator checks (new ones are CR-2): each `dmas` entry has `#dma-cells` cells and a name the binding knows; `xspi`: "rx" and "tx" both or
neither (one alone fails the probe: channel 255); all entries of a node name ONE controller; no two entries of the tree name the same channel of a controller (today `KW_EBUSY` at probe);
`kw,dma-min` at least 16; a child of a `kw,placeholder-qspi` bus has a binding marked `"spi-mem": true` (`spi_nor.json` gets the mark). Controller
disabled or absent: member NULL, channels 255, one note in the build log, no error. It writes `XSPI_ANY_DMA` / `XQSPI_ANY_DMA` (CR-1). `spi/spi_dma.c` stands in the sources of class `spi`, its body inside
`#if KW_DT_CLASS_DMA`; the link drops it when no driver calls it. It cannot
check the meaning of cell 1 or the urgency of "rx" against "tx": rule in the guide, test F4.

## 5. From an example to the driver of the real controller (text for `doc/drivers/spi-port.md`)

Choose: the IP takes a whole command in registers → start from `xqspi`; software writes every byte → `xspi`; it has both forms → `mem` from
`xqspi`, `transfer` from `xspi`, in one driver. Copy driver, header, binding and model; rename; then these places, in this order:

| Place | Question about the IP |
|---|---|
| register header | offsets, access widths; does `DATA` take byte accesses (DMA width 1)? If 32 bit only: width 4, the DMA part a multiple of 4, byte order in the word |
| `hw_init` | reset or abort bit; FIFO depth: fixed, a register, per revision; what a ROM or an earlier image may leave; a memory-mapped (XIP) mode that must be off |
| `setup` | divider formula, limits, even divisors only; mode bits; is a sample delay needed at high rates |
| chip select | a software bit (stays low while the FIFO is empty?) or driven per command; how many; polarity |
| phases / command | lines per phase and direction; largest dummy count, address bytes, width of the length register |
| dummy clocks | are the lines high, low or released? The mode byte must read FFh (nor-user 4.5): if the IP cannot hold them high, send FFh as one more address byte and take 8 / lines clocks off the dummy count |
| interrupt lines | none: pass the DMA controller to `kw_drv_wait()` and `kw_dma_poll` as service (`xspi`). Some: a handler and a service function that polls both (`xqspi`) |
| receive clocks | made by transmit words (`xspi`: fixed FFh source) or by a count (`xqspi`: one channel)? |
| FIFO loop | fill levels or only flags; does SCK pause on a full receive or an empty transmit FIFO? If not: the overrun rule of 3.2, and what an empty transmit FIFO does in the middle of a byte stream |
| request enables | one line or two; burst only or single too; meaning of the threshold ("at least n" or "more than n", level or free space); does the line need an acknowledge from the DMA controller; is it low while disabled; **does it still rise for the last words when the command or the clock has ended** (2.1)? Thresholds in a register of their own: write them in `probe` behind `kw_spi_dma_init()` and in `resume` |
| `dmas` in `soc.dtsi` | which controller, channels and request numbers on each chip; which bus master of the DMA reaches the SPI (PL080 `kw,periph-bus-interface-ahb2`) |
| idle test | the flag that says "last bit shifted", or an interrupt for it |
| errors, abort | causes, how they are cleared, how FIFOs are emptied, the state after an abort; is the interrupt line shared |
| model | written from the specification of the IP, not from the driver; request lines as 6.1 |

Done when suites S, F and N-data of section 6 pass unchanged on the new model with each DMA case, and on silicon a scope shows select, the count of
clocks and FFh in the mode byte of EBh. Nothing in `spi_dma.c`, the SPI core, the NOR driver or a DMA driver is touched.

## 6. Models and tests

**6.1 Models** (`tests/models/xspi_model.c`, `xqspi_model.c`; the same as devices of `scripts/kwemu`). Register file with a violation counter; a
virtual clock (a word takes `8 x 2 x (CLKDIV + 1) / lines` input clocks); the wire side calls the device model (`spi_nor_model`, or an echo device)
per phase and writes a trace record (select, lines, direction, bytes, clocks). Request lines are levels, `int xspi_model_dreq(const void *m,
unsigned line)` (0 receive burst, 1 transmit burst, 2 and 3 the single lines; `xqspi`: 0 burst, 1 single); the test board wires them to the request
inputs of the DMA model named by cell 1 (DMA-250: to the trigger inputs of the channel), and the DMA models access `DATA` through the register
access function of the CPU with one byte. Instance parameters: depth 4 / 16, lines 1 / 4, `RXDIS`. Injection: `ERR` or `RXOVR` at byte k; a
request line stuck low or high; a word that never ends; a CPU that pauses for up to 600 clocks between two accesses (without it an overrun of the loop is not seen [T]).

**6.2 Matrix:** 2 controllers x (no DMA, PL080, DMA-250, DMA-330) x (1, 4 lines) = 16 builds of one test source, each under 0.1 s on the host
(`ctest -j 2`); on `emu_m3` the row with PL080 and four lines only.

| Suite | Runs on | Content |
|---|---|---|
| S | all 16 | read and program of 1, 7, 127, 128, 129, 255, 256, 4,095, 4,096, 4,099 and 70,000 bytes at odd flash addresses, buffers at offset 0 to 3; `xspi` also `transfer` with `tx`, with `rx`, with both, in place, two devices with different rates on one bus. Expected: data right, violations 0, maps balanced, channels idle, and **the wire trace equals the trace of the same call without DMA**; calls of `kw_dma_start()` as predicted (0 below 128, before the scheduler and for a buffer off the grid of `KW_DMA_ALIGN`; else 2 per piece `xspi` read, 1 `xqspi`; 4,096 bytes are one piece, 70,000 are 18); the thread slept (`kw_drv_wait()` did not poll) |
| S2 | (a) one `xspi`, two chips, selects 0 and 1; (b) `xspi` + `xqspi`, (c) two `xspi`, (d) two `xqspi`, a chip on each; each with every DMA controller and without | two threads on two cores read and program at the same time; in (b) to (d) one erases while the other reads. Data right, violations 0; an error injected on one controller fails one transfer there and none on the other |
| N-data | all 16 | rows 1, 2, 4, 9 of the table in nor-user 10 that move data (probe, read, program, erase, quad, security registers), unchanged |
| N-rest | `xspi` + PL080 and `xqspi` + DMA-330, 4 lines | the rest of nor-user 10 (protection, seals, cuts, isolation): bus-independent |
| F | 6 builds with DMA, 4 lines | error injection, below |

| F | Injection | Expected |
|---|---|---|
| 1 | bus error of the DMA at EVERY unit k of the receive, then of the transmit channel | `KW_EIO`, select released, both channels idle, unmapped; the next read succeeds with 0 starts |
| 2 | a channel does not confirm its stop, after an error and in the start path (second start refused) | (own: `dma-ownership.md`) `KW_EIO`; the buffer is unmapped, the channel is lost, `dma == NULL`; the bus works by the loop |
| 3 | request number wrong (line never rises); line that stops at every unit k | `KW_ETIMEOUT` after the limit of 3.2, then as F1 |
| 4 | `xspi`: receive channel served late by `depth` words | `RXOVR`, `KW_ETIMEOUT`, loop from then on; with the channels swapped back: no overrun |
| 5 | `xqspi`: `ERR` at every byte k; the handler on another core at every register access and lock | woken at once (virtual time far below the limit), `KW_EIO` (last burst: `KW_ETIMEOUT`), never `KW_OK`; `CMD.ABORT` written, `ERRIE` on again; no late wake-up of the next piece |
| 6 | `kw_dma_map()` refuses; `kw_dma_start()` refuses the first, the second channel; channel claimed by another node, first and second entry | loop, DMA kept; loop, `KW_OK`, DMA given up; probe fails with `KW_EBUSY`, the owner keeps his channel, the reference count of the controller is as before |
| 7 | suspend during a 70,000-byte read, then resume and read; thread on core 1 with handlers on core 0; three threads on two devices | suspend returns after the transfer, order SPI then DMA; data right; enables and disables of the clock balanced; one bus-lock round trip per call |
| 8 | derivatives: `kwref_arm_b`, `ref_m3_pio`, `ref_m3_q`, a revision with depth 4, one line, no `RXDIS` | S and N-data pass from the same source; no shared file differs |
| 9 | the last burst becomes possible at T + x, T = the end of the wait, x in steps of one clock from well before to behind it, handler quick and late | `KW_OK` with all data, or `KW_ETIMEOUT`; nothing written to the buffer afterwards; the next transfer right |
| 10 | SCK 4, 25, 100, 400 kHz with the longest header, both controllers | `KW_OK` |

**6.3 Path budget** (4 KiB read, `xqspi` + PL080; limits to freeze): 1 bus-lock round trip; indirect calls `read`, `mem`, DMA `start`, callback: 4;
1 sleep, 1 DMA interrupt, 3 spinlock round trips (`xspi` 6) [T], 0 copies, 0 status reads before the tail; driver + helper outside kernel and DMA class at most 260 instructions on M3 [E] (`xspi`: 6
indirect calls, 2 interrupts, 420 [E]).

**6.4 What was run here** [T] (`tmp-spidma/check/host.sh`, `test.c`, `sim.c`): both drivers, `spi_dma.c`, `dma_core.c` of dma.md 4.1 and `kw_drv_wait.c` of the tree, with random delays of the
DMA, the interrupt and the CPU, the handler on the same and on another core. Every length 1 to 600 at buffer offsets 0 to 3, both directions, one and four lines, burst sets of
the three controllers, depth 16 and depth 4 without `RXDIS`, each against its trace without DMA; `transfer` with tx, rx, both, in place, neither; lengths to 65,536; F1 to F6, F9 and F10 at every
unit with a second transfer behind each failure; two controllers, two threads and the handlers interleaved at every register access and lock. About 262,000 test runs, 2.4 million checks, 0 failed;
clean with the address and undefined-behaviour sanitizers. 15 deliberately wrong drivers (`mutants.py`): all seen. Not run: the real three DMA drivers, the NOR driver on top, suspend against a running
transfer, two chips on one bus at the same time (the bus lock is a stub there), any Cortex-M.

**6.5 CPU cycles of a 4 KiB read, Cortex-M3** [E: from the listing [T] (28 instructions per FIFO batch; instructions per byte counted, bus wait states not) and
guessed costs of start, stop, handler and sleep; all to be measured]. Wire: EBh 8,212 clocks, 0Bh 32,808.

| Path | Cycles | Remark |
|---|---|---|
| `xspi`, loop | about 85,000 | 18 per byte (take 11, give FFh 7) + 45 per batch of 16; the thread spins for at least the wire time |
| `xqspi`, loop | about 40,000 | 8 per byte + 25 per batch |
| `xspi` + PL080 or DMA-250 | about 1,900 | 2 starts, 1 sleep, 2 completions, 2 stops, header phases 300 |
| `xspi` + DMA-330 | about 2,500 | the start writes a channel program |
| `xqspi` + PL080 or DMA-250; + DMA-330 | about 1,200; 1,500 | 1 channel |

Break-even: `xspi` about 100 bytes, `xqspi` about 140: default `kw,dma-min` 128. The two bus accesses per byte of the DMA are not CPU cycles.

## 7. Bytes, options, packages

M3 [T], against the headers of the tree, with probe, suspend, resume, remove and tables: helper 614; `xspi` 1,222 (1,024 without DMA); `xqspi` 994 (672 without). M0: 654; 1,280
(1,082); 1,064 (732). RAM on M3 per controller, all of it: `xspi` 76 (52 without DMA), `xqspi` 80 (52); stack: job 32, helper 40. An image without `dmas` on any SPI controller: no helper, no `dma`
member. **No build option.**

Step D-flash delivers (nor-user): `struct kw_spi_mem_op`, `kw_spi_mem()` / `_held()` with the fallback of the core, `spi_nor` with the four makers,
`spi_nor_model`, and `xspi` with `mem` and lines in its one-word form. Remaining, in order:

| Package | Content | Needs |
|---|---|---|
| S1 | `xspi` registers of 1.1 in model and driver, FIFO loop, `CAPS`; suites S and N without DMA | D-flash |
| S2 | `spi_dma.c`, `spi_dma.h` from `tmp-spidma/check/`, unit test against a scripted DMA class (outcome table, order, counters, F6, F9) | `dma_core.c` |
| S3 | `xspi` with DMA, binding fields, generator checks (CR-1, CR-2), matrix row PL080, S2 (a) and (c), F1 to F4, F6, F7, F9, F10 | S1, S2, PL080 |
| S4 | `xqspi`: model, driver, binding, board `ref_m3_q`; then DMA and `ERR` handler, S2 (b) and (d), F5 | S2, S3 |
| S5 | rows DMA-250 and DMA-330, derived chip and boards (F8) | their drivers |
| S6 | `doc/drivers/spi-port.md` (section 5), cycles measured on `emu_m3`, limits frozen | emulator M3 |

**Change requests.** CR-1 (generator): `<DRIVER>_ANY_DMA` in `kw/dtcfg/<driver>.h`, 1 if an enabled instance has a `dmas` entry to an enabled
controller. Without it the helper is linked whenever one of the drivers is (about 0.8 KB). CR-2 (generator): the checks of section 4. CR-3
(bus-class): 3.16 `xspi`, 4.5 and the `xspi` binding point here; `xqspi` joins the list of model IPs; `"mandatory-ops": 1` for class `spi`. CR-4 (dma.md 6): the DMA models take request
levels from a peripheral model as in 6.1. CR-5 (lint, dt-driver-model 6.5): rule `wake-lock` accepts a file that hands its callback to `kw_dma_request()`: the
lock of the DMA controller is held there and does what driver rule 5 asks for.
