# DMA engine class and the PL080, DMA-330 and DMA-250 drivers (area `dma`): final design

Order of the owner of 2026-12-24 (`SEPARATION.md`): ROM code and BL1 are projects of their own and share nothing with
kw-rtos. This document therefore describes FIRMWARE only; every form for a boot image was removed from it.

Order of the owner of 2026-12-24, 11:20 and 11:24 (thin-layers): a driver call is one jump through the table that hangs on the device
(`dev->api->op`); devices have no open, close, read, write or ioctl; exports are lines beside the functions. `thin-layers.md` wins over this document; its section
12 is carried in here and every changed place is marked "(thin-layers)"; "(13:25)" marks the decisions of `decisions/shared.md` 21, entry 13:25, "(INT-n)" the corrections of the integration review of 2026-12-24. The changed parts of the C code of sections 3 and 4 were compiled again (header, core, tables and driver objects); the sizes
of section 7 were measured before.

Changed by `dma-ownership.md` (implemented 2026-12-25, step `dma-ownership`), which wins over this document: a channel whose
release is not confirmed is `KW_DMA_CH_LOST` (it belongs to nobody, no callback, counts as busy, keeps its reference, the next
`kw_dma_request()` retries the stop); behind `kw_dma_stop()` = `KW_ETIMEOUT` the buffer of a PERIPHERAL transfer goes back if its
request is off for good; a DMAGO that is written and not taken in time counts as a started transfer. Changed places are marked
"(own)".

Inputs: `FRAME.md`, `briefs/foundation.md` (the foundation digest, cited as **FD n**), `briefs/dma.md` (the checked facts, cited as
**B n**; its tags [V] [D] [A] [S] [M] and the note references P:, D3:, D2: are kept). Paths are relative to `kw-rtos/`.
There was no competing proposal. The C code of sections 3 and 4 is real: it lives in
`design/tmp-dma-w2/` (`sep/check.py` cuts it out of this text and builds it) and was compiled with the
project's warning flags for Cortex-M0, M3 and M7 (section 7); the DMA-330 program generator was run on the host and its
output executed by an independent interpreter (section 6.7). Revised after an adversarial check (findings DMA-01 to
DMA-24, all accepted; section 11 says what changed). The revised sources were compiled again and run against the checker's
own models on the simulated bus of the foundation prototype. Nothing was run on hardware; every [A], [D], [S] fact the
design leans on is isolated and listed in section 10.

Sizes are bytes; "x / y" = Cortex-M0 / Cortex-M3, `-Os`. Byte costs in section 1 are rounded; section 7 has the measured table.

## 1. Decisions

**D1. Channels are assigned in the devicetree, with the same two cells for all three controllers.**
Choice: every controller node has `#dma-cells = <2>`; a consumer writes `dmas = <&dma0 CHANNEL REQUEST>;` and its binding
turns that into `cfg->dma` (controller), `cfg->dma_chan` (cell 0) and `cfg->dma_req` (cell 1). The class never picks a
channel. Cell 1 belongs to the controller: PL080 request line 0..15, DMA-330 peripheral request interface 0..31, DMA-250
priority 0..15 of the channel (a DMA-250 channel owns its two trigger inputs, so there is nothing to select: B 2.0).
Why: on a DMA-250 the channel IS the peripheral; on a PL080 the channel number is the priority and memory-to-memory copies
belong on channels 6 / 7 (rule R16, B 2.1), which only the author of the SoC description knows; a DMA-330 does not care.
A fixed assignment costs no code, never runs out of channels while the system works, and a derived chip changes it in its
`.dtsi` only. What can be wrong is the description itself: one channel named by two consumers, or a channel at or above
`KW_CFG_DMA_CHANNELS` or above what the hardware has. The build refuses the first two if CR-7 is granted; in every case
`kw_dma_request()` refuses in the consumer's probe and that probe fails (4.5), so nothing falls back in silence.
Because the cells mean the same for all three, a consumer's binding and source do not change when a derivative
replaces a PL080 by a DMA-330 (FRAME 8a).
Rejected: (a) one cell = request line and a first-free allocator (Linux): about 50 B per driver, a run-time `KW_EBUSY`
path in every consumer, a priority policy to invent for the PL080, and impossible on the DMA-250; (b) upstream cell
layouts per controller (PL080 `<request master>`, DMA-330 `<request>`): the consumer's binding would depend on the controller
(the upstream PL080 layout also has two cells, so a node copied from an upstream description passes the cell-count
check of CR-5 with the wrong meaning: the binding's text warns, and the one placeholder that exists is converted, section 2);
(c) channel and request packed into one cell: unreadable.
Cost: 1 byte more in the configuration of each consumer; 0 B of code.

**D2. One call starts a transfer from one self-contained description; no configure / prepare / submit steps.**
Choice: `kw_dma_request()` (claim + callback), `kw_dma_start(dev, chan, &xfer)`, `kw_dma_stop()`, `kw_dma_status()`,
`kw_dma_release()`, `kw_dma_burst()` (D3), plus `kw_dma_poll()` / `kw_dma_wait()` for polling. `struct kw_dma_xfer` is
16 bytes and is not kept after the call. The call shape is `device, channel`, the vocabulary is Linux's (direction names and values,
"burst", "residue", cyclic).
Why: all three controllers must be programmed completely for every transfer anyway (PL080 rule R4 and advancing
address registers; DMA-330 addresses and counts are inside the program; DMA-250 rewrites 9 to 12 registers, B 2.3
"Hazard"), so a separate configure step would only cache words in RAM. One structure also keeps the operation table at
three entries.
Rejected: (a) `config()` + `start(src, dst, len)` (the notes' proposal, B 4): 16 B of RAM per channel slot for no saved
register write; (b) Linux `prep_*` / `submit` / `issue_pending` with descriptors and cookies: needs an allocator and a
queue; (c) block lists in the configuration: see D12.
Cost: a consumer fills 16 bytes per transfer (about 20 B of code at the call site).

**D3. One unit width for both sides; the burst of a peripheral transfer is exact and comes from a query.**
Choice: `width` (1, 2, 4 bytes; 8 on a controller with a 64-bit data bus: DMA-330, DMA-250) is the access size on the
source AND the destination. `src`, `dst` and `len` are multiples of it. For a peripheral transfer `burst` = the units the
controller moves for ONE burst request of the peripheral, and it must be a value the controller really has (PL080: 1, 4,
8 .. 128; DMA-330: 1, 2, 4, 8, 16 within its FIFO share; DMA-250: 1, or 1, 2, 4 .. 128 with `kw,trigger-blocks`, D17).
`kw_dma_burst(dev, width, want)` returns the largest such value not above `want`; the consumer asks once in its probe,
programs the request threshold of its peripheral to the result and passes the result in every transfer.
`kw_dma_start()` refuses any other peripheral burst with `KW_EINVAL`; nothing is rounded. For memory to memory `burst`
stays an upper limit for the bus burst (PL080) and is rounded down. Each driver describes its bursts by two numbers in
the class structure (`bursts`, `burst_bytes`), set by `<driver>_hw_init()`; the query and the check are class code.
Why: the DMA-250 has one size for both sides only; with one size the PL080 rules R5 / R6 (data stuck in the FIFO when
the narrow side does not fill a wide unit) and the DMA-330 "unaligned first beat" case (B 2.2) cannot occur, and erratum
735717 of the DMA-330 r1p0 is satisfied by construction. The burst must be exact because a peripheral raises its burst
request by ITS threshold. When the controller moves fewer units per request than that threshold, the end of a receive
stalls: fewer units than the threshold are left, no burst request comes, and single requests are ignored by PL080 flow
code 2 and dropped by `DMAWFP burst`. And when a DMA-330 falls back to its single forms, a burst request satisfies
every `DMAWFP single` without being consumed (B 2.2), so the controller reads an empty FIFO and reports no error. The
first form of this decision ("rounding down is always safe") was wrong on both counts. The query keeps FRAME 8a: a
consumer tuned on a PL080 gets another number, not another source file, when the derivative has a DMA-330 with a small
MFIFO.
Rejected: per-side widths (Linux `src_addr_width` / `dst_addr_width`): +2 fields, the packing rules of two controllers
and no known user; a fourth driver operation for the query (three bytes of data describe the three controllers).
Cost: `kw_dma_burst()` 42 B and the check in `kw_dma_start()` about 24 B, once; 0 B of RAM (the bytes were padding); a
byte-wide peripheral gets byte-wide memory accesses (speed, not size).

**D4. The caller maps; the class only sees 32-bit bus addresses.**
Choice: a consumer calls `kw_dma_map()` before `kw_dma_start()` and `kw_dma_unmap()` after the end (FD 10, driver rule 9);
the address of a peripheral register is its register address, unmapped. A controller driver maps only memory of its own
(PL080 list items, DMA-330 programs) once, keeps it mapped, and changes it between `kw_dma_sync_for_cpu()` and
`kw_dma_sync_for_device()` as FD 10 / DT 3.10 prescribe; the sync call is also the barrier before the register write
that starts the hardware.
Why: only the owner of a buffer knows its direction and whether it needs a bounce buffer; Linux does the same.
Rejected: mapping inside `kw_dma_start()`: the class would need the CPU pointer and the unmap on every ending path,
including the interrupt handler on another core (B 6.4: on a Cortex-M7 the invalidate must run where the data is read).
Cost: none in the class.

**D5. The class core owns the lock and the channel state; a driver supplies three hardware operations and its handler.**
Choice: `drivers/dma/dma_core.c` implements every consumer call: argument checks, the controller's spinlock, the state
of the channel slot, `kw_dev_get()` / `kw_dev_put()`. With the lock held it calls the driver:
`start` (program and start), `stop` (abort, clear, and say how much was not written or that an error was pending), `left`
(a snapshot of the bytes not yet written, for `kw_dma_status()`). The driver's interrupt handler
takes the same lock and reports with `kw_dma_complete()`. Every driver's data begins with `struct kw_dma_ctlr`.
`classes.json`: `"mandatory-ops": 3` (the placeholder said 4).
Why: the prologue (range, claimed, ready, busy) and the epilogue are identical for the three drivers; in the core they
exist once (about 45 B saved per operation and driver) and the locking is in one file that can be reviewed alone.
Rejected: inline wrappers that call the driver's table directly (the pattern of FD 11 for simple classes): each driver
repeats checks and locking; request / release would need two more table slots.
Cost: one more call level per operation (about 8 B, a few cycles); the layout rule "data begins with the class
structure", which the key of `kw_dma_driver_register()` covers for loadable drivers (thin-layers).

**D6. Completion and error: one callback, in interrupt context, with the controller's lock held.**
Choice: `done(arg, status)` with `KW_OK` (complete; a ring: one or more rounds, D12) or `KW_EIO` (bus error or controller fault).
It is called from the controller's handler (or from `kw_dma_poll()`), under the controller's spinlock. Rules for
consumers: the callback is short and calls no `kw_dma_*()` of that controller; a consumer calls no `kw_dma_*()` while
holding a spinlock that its callback takes (order: controller lock, then consumer lock); when `kw_dma_stop()` has
returned, the callback is not running and will not come for that transfer. A completion that the handler had not
served when the stop took the lock is consumed by the stop (`left` = 0, no callback). So every transfer that was
started is ended by exactly one of two things: its callback, or the `kw_dma_stop()` that returns.
Why: with the lock held, "stop" and "completion on the interrupt core" exclude each other, so the consumer can keep
driver rule 7 (stop the hardware after a time-out before it gives up its device lock) without a stale wake-up reaching its
next operation. The alternative (lock dropped around the callback, as Linux) cannot give that guarantee on several cores
without a second mechanism (sequence numbers or a wait-for-callback in stop, which deadlocks when the caller holds a
lock the callback needs).
Rejected: (a) two callbacks (complete, error): +4 B RAM per slot; (b) callback from a work queue: needs `KW_CFG_WORKQ`,
12 B per slot and a context switch; (c) allowing `kw_dma_start()` inside the callback: needs a
recursion mark in the lock path (about 40 B, 1 B RAM); no consumer in this project needs it (the hosts and bus layers run
one transfer per request); can be added later without changing a prototype.
Cost: while a callback runs, other cores wait for that controller's lock; callbacks are "record and wake".

**D7. Stop is a synchronous abort with bounded polling; it reports how the transfer ended; there is no pause.**
Choice: `kw_dma_stop(dev, chan, &left)` makes the channel idle and says how its transfer ended. A running transfer is
aborted; the call waits for the hardware to confirm and clears the channel's interrupt causes. Results: `KW_OK` with
`left` = bytes not written (0 = everything was written, also when the completion was still waiting for the handler:
it is consumed, no callback); `KW_EIO` = the transfer ended with an error, either reported by the callback before or
found pending in the hardware by the stop (each driver reads its error status before it clears it); `KW_ETIMEOUT` = the
hardware never confirmed: the channel stays busy and the buffers must stay mapped. `left` is written only with `KW_OK`.
An idle channel answers with the stored result of its last transfer, so "wait, then `kw_dma_stop()`" is the one way a
consumer learns the outcome (4.5). No callback for a stopped transfer (Linux `terminate_all` + `synchronize` in one
call, B 4).
Waiting: the three drivers poll the hardware with `kw_reg_poll32()` under the controller's lock, also in the handler
(DMA-330: a thread that must be killed after a fault; PL080: a channel at the end of its last block; DMA-250: before a
follow-up command and after an error). Driver rule 8 forbids that, so this area asks for an exception (CR-6) and keeps
it tight: every poll is for a confirmation that working hardware gives within bus cycles; the time-outs of all polls of
one `kw_dma_start()` or `kw_dma_stop()` add up to at most `KW_CFG_DMA_TIMEOUT_US` (default 500; DMA-330: a tenth per
poll, at most 8 polls and 8 us per start and 3 polls per stop; DMA-250: half per poll; PL080: one poll); a handler
waits at most that long per channel that needs it, and the DMA-330 handler does not wait again in a run once a kill
was not confirmed.
Why: PL080 pause (Halt) is forbidden by erratum 756020 and its drain wait is unbounded (B 2.1, 6.1); the DMA-330 has
no pause; only the DMA-250 has one. An abort exists on all three and is what a time-out path needs. Stop and
completion must exclude each other (D6): one lock does that, and a stop may be called from a consumer's handler, where
waiting outside the lock is no better than waiting inside.
Rejected: graceful PL080 Halt before the abort (Linux): 756020, a second time-out, and after it only the abort is
documented anyway; pause / resume in the class: one controller of three; a slot state "stopping" with the poll outside
the lock: three more paths in every driver (start, release and the handler against a half-stopped channel), and it
still polls in a handler when the consumer stops from one.
Cost: units the controller had read and not yet written are lost (PL080 at most 16 B, DMA-330 one burst, DMA-250 its
FIFO); the consumer switches the peripheral's request off first for device-to-memory. Interrupts are masked for up to
`KW_CFG_DMA_TIMEOUT_US` when, and only when, the hardware does not confirm.

**D8. Residue = bytes not yet written to the destination, read from the hardware when asked; its precision is stated.**
Choice: `left` comes from `kw_dma_stop()` (final) or `kw_dma_status()` (a snapshot while the transfer runs). After a
completion it is 0; after an error it is not available. Nothing is stored per channel for it. Precision:
- PL080: to the unit (the count the controller reads back is that of the destination side, B 2.1).
- DMA-330: to the burst, from SARn (memory to peripheral) or DARn, with two corrections. (a) Until the thread has
  executed its four `DMAMOV`, the registers hold the addresses of the transfer BEFORE (the end of the same buffer, if it
  is used again). So the driver reads CPCn first and reports the whole length while the counter is inside the moves; a
  stop takes CSRn, CPCn and the address before the kill and the address again after it. (b) Memory to peripheral, SARn
  counts what was LOADED. Unless the thread was waiting for a request (CSRn = 7) and the address did not move during
  the kill, one burst may be loaded and not stored; the kill drops it, so it is added to `left`. The value can
  therefore be one burst too high in that direction and is never too low. A pending event means "complete": 0.
- DMA-250: what the hardware reads back for a stopped channel, which its manual calls an approximation (section 10).
Rejected: a stored residue per slot (+4 B RAM each) so that it can be asked later; Linux' "granularity" attribute.
Cost: 0 B RAM; about 200 B more in the DMA-330 driver than a plain subtraction; DMA-330 with a fixed memory address
reports the whole length unless the transfer was complete (documented).

**D9. Polling uses the interrupt handler itself.**
Choice: `kw_dma_poll(dev)` runs the controller's handler in the caller's context; `kw_dma_wait(dev, chan, timeout_us)`
loops poll + status + 1 us delay and stops the transfer on a time-out. A consumer that waits with `kw_drv_wait()` passes a
service function that calls `kw_dma_poll()` before its own handler, so that the boot / probe form of the wait (FD 10) also
completes DMA transfers. Why: one completion path (status registers, clear, callback) for interrupt and polling; all three
controllers show a finished channel in the same registers whether or not the line is enabled at the interrupt controller.
Rejected: a separate polled start / wait implementation per driver (about 60 B each). Cost: `kw_dma_wait()` 68 / 74 B in
the core, linked only where called. `kw_dma_poll()` does not touch a controller that is not ready (suspended, failed): its
clock may be off.

**D10. Channel state lives in fixed slots of the controller's data: `KW_CFG_DMA_CHANNELS`.**
Choice: 12 bytes per slot (callback, argument, state, request, flags, result), `KW_CFG_DMA_CHANNELS` slots per controller
(default 8 = a whole PL080 or DMA-330; a SoC sets "highest channel in use + 1"). Channels the hardware does not have,
or above the slots, are refused by `kw_dma_request()` with `KW_EINVAL`.
Rejected: a handle object owned by the consumer (smaller with few users, but a dangling pointer when a consumer
forgets to release, and one more argument everywhere); per-driver slot counts (the class structure could not hold the
array).
Cost: RAM per controller 8 + 12 x slots, plus the driver's own (section 7): PL080 104 at 8 slots, DMA-250 140,
DMA-330 656 (its 64-byte program buffers); a board with two used channels sets 2 and a DMA-330 needs 176.

**D11. Long transfers use what each controller has; "too long" is `KW_ENOMEM`.**
Choice: PL080: linked list items (16 B each) from a pool per controller, `KW_CFG_PL080_LLI` items (default 0 = one block
of at most 4,095 units, never shortened; with n items one transfer may have n + 1 blocks, each a whole number of
bursts, D14 d). DMA-330: two nested loop counters, up to
65,791 bursts per transfer (a 256 KiB copy needs 4,096 bursts of 64 B). DMA-250: commands of at most 65,280 units, the
handler starts the next one (2 register writes, 4 B RAM per slot). A transfer the controller cannot describe is refused
by `kw_dma_start()` with `KW_ENOMEM` before any register is written.
Why: the list is the PL080's own gap-free mechanism; a pool sized by the SoC's longest transfer costs RAM only where a
long transfer exists (64 KiB at width 4 needs 4 items = 64 B). The DMA-250 chain would need descriptor memory and its
byte order is unknown (U7); re-arming needs none and a pending trigger simply waits (B 2.3).
Rejected: PL080 re-arm from the handler (a gap at every 4,095 units, 12 B RAM per slot, about the same code);
list memory supplied by the caller (the consumer would have to know the controller); per-channel list arrays
(RAM x slots).
Cost: `KW_CFG_PL080_LLI` = n: 16 n + 6 + 2 x slots B of RAM and the list builder (section 7); 0 when 0.

**D12. Rings (cyclic) are a build option, off by default; scatter lists are not supported.**
Choice: `KW_CFG_DMA_CYCLIC` (default 0) enables `KW_DMA_F_CYCLIC`: the transfer restarts at its first address when it
reaches the end, until `kw_dma_stop()`. `done(arg, KW_OK)` says that one or more rounds have ended: the terminal count
of the PL080 and STAT_DONE of the DMA-250 are single bits, so rounds that end before the handler runs arrive as one
callback (the DMA-330 gives exactly one per round, because its handler starts each round). A consumer takes its
position from `kw_dma_status()`, never from a count of callbacks. PL080: the last list item links to the first
(needs one item per block, the first included). DMA-250: auto-restart with reload of both addresses and the sizes,
one command (at most 65,280 units). DMA-330: the handler issues DMAGO again for the unchanged program (a gap of one
interrupt latency per round; a forever loop with two counted loops inside is [A], B 2.2). Without the option the flag
is `KW_ENOTSUP`.
Scatter lists: a consumer issues one transfer per piece. Buffers here are contiguous (no paging), no consumer needs them,
and on the DMA-330 every piece costs 12 to 18 program bytes.
Cost: option on: section 7; off: 0.

**D13. Peripheral flow control is not supported; its flag value is reserved.**
Choice: `KW_DMA_F_DEV_FC` is defined and always answered with `KW_ENOTSUP`. The length of every transfer is counted by
the controller.
Why: on the PL080 (TransferSize must be 0, rule R13) and on the DMA-330 (`DMAWFP periph` + forever loop) the hardware
then has NO length limit: a peripheral that sends more than the buffer holds overwrites memory. Add erratum 328551
(PL080, lists), the [A] loop nesting of the DMA-330, and no peripheral that is known to drive the "last" signals.
Only the DMA-250 bounds it (XSIZE). Reserving the bit keeps the structure and the keys stable if it is added.
Cost: 0.

**D14. PL080 / PL081: abort-only shutdown, errata worked around unconditionally, one driver for both.**
Choice: (a) stop = write 0 to the channel's Configuration (E = 0), poll `DMACEnbldChns`, clear both requests; Halt and the
Active bit are never used (756020; unbounded drain, B 2.1). (b) every read of a global register after a possible
channel-register write is done twice and the second value used (756021); all accesses are under the controller lock.
(c) a terminal count completes a transfer when the channel's enabled bit is 0, and also when the bit is still 1 but the
channel shows the end of its last block (`DMACCnLLI` = 0 and TransferSize = 0): the TRM raises the request first and
disables the channel afterwards, without giving a time (P:428-432 [V]), so the handler then writes E = 0, waits for the bit and
completes. A terminal count with anything else in the channel belongs to a block in the middle and is ignored, so
hardware that raises the request for blocks without the I bit (UNKNOWN, B 6.1) still gives one callback. (d) a transfer
of at most 4,095 units is one block; a longer one is cut into blocks of a whole number of bursts (4,095 rounded down),
so a peripheral that raises only burst requests has no tail at block boundaries (B 6.1 "receive tail"). (e) the PL081
is the same driver: the expected part number comes from the `compatible` string, the channel count
and the number of masters from PeriphID3. (f) AHB master per role (memory, peripheral, list fetch) from three boolean
properties; little-endian masters only; the Sync register is written with the property `kw,sync` (default 0 = reset
value), because the TRM contradicts itself about its polarity (B 2.1). (g) HPROT: privileged, not bufferable, not cacheable.
Rejected: errata as devicetree flags (a test and a branch cost more than the second read); a separate PL081 driver.
Cost: one extra bus read per interrupt and per start; PL081 support 4 B of configuration.

**D15. DMA-330 programs: generated per transfer into a 64-byte buffer per channel slot.**
Choice: the generator of section 4.3 emits, in this order: `DMAMOV DAR, 0` (erratum 619517, on every revision);
`DMAMOV SAR`, `DMAMOV DAR`, `DMAMOV CCR`; for a peripheral `DMAFLUSHP` once; the bulk as full nests
`DMALP lc0 / DMALP lc1 256 / body / DMALPEND lc1 / DMALPEND lc0` followed by one single-level loop for the rest; a tail;
`DMAWMB`, `DMASEV chan`, `DMAEND`. Body: memory `DMALD, DMAST`; peripheral `DMAWFP, DMALDP, DMAST` or
`DMAWFP, DMALD, DMASTP`, single forms when the caller's burst is 1, burst forms otherwise (the forms follow what the
peripheral raises, D3); tail of a burst transfer = single requests. The burst is a power of two <= 16 that fits the
channel's share of the MFIFO (CRD); for a peripheral it is the caller's `burst`, which the class has checked against
that share. The longest program is 63 bytes; the buffers are in the driver's data, aligned to
`KW_CFG_DMA_CACHE_LINE`, mapped once, synchronised per start, and rewritten only while the channel thread is Stopped.
Quirks as upstream boolean properties: `arm,pl330-broken-no-flushp`, `arm,pl330-periph-burst`.
Rejected: a program buffer supplied by the consumer; buffers from a pool (every active channel needs one anyway);
emitting the erratum prefix by revision (the test costs more than 6 program bytes); concatenated nests for more than
65,791 bursts (no transfer of this chip class is that long); an option for the buffer size.
Cost: 64 B RAM per slot; generator size in section 7.

**D16. DMA-330 control: event n belongs to channel n; faults are found in the handler; security follows CR0.**
Choice: usable channels = min(channels, events, slots); INTEN gets those bits at probe and keeps them. Start: wait for the
thread to be Stopped (kill it if it is not), build, sync, `DMAGO` through DBGINST0 / DBGINST1 / DBGCMD with the
DBGSTATUS busy check before and after, then FSRD (a manager fault is killed and reported as `KW_EIO` by the start call).
If DBGSTATUS is still busy after DBGCMD, the `DMAGO` may be taken later: the first byte of the program is overwritten
with `DMAEND`, the thread is killed if the instruction was taken meanwhile, and the start returns `KW_ETIMEOUT`.
Stop: CSRn, CPCn and the address register are read (D8), then `DMAKILL` through the same registers unless Stopped /
Killing / Completing, wait for Stopped, then INTCLR if the event is pending (INTEN still set); a thread that was
Faulting makes the stop return `KW_EIO`. Handler: INTMIS -> INTCLR -> complete; FSRC -> kill the faulted thread (that drops irq_abort) -> `KW_EIO`.
Security: channels run in the manager's state: CR0[2] = 1 selects `DMAGO ns` and the non-secure CCR bits. Revision
from periph_id_2: r1p0 and later are supported; probe refuses r0p0 with `KW_ENOTSUP`. That revision has nine errata
that need driver changes (4.3). The first version of this design carried an option for it with three workarounds; the
check found two more missing and one of the three breaking rings, and no model fact or hardware can confirm any of
them, so the option was dropped until a chip has that revision.
Rejected: event allocation; CR3 / CR4 checks at probe (a wrong integration shows as a channel fault = `KW_EIO`);
errata by build option per revision (the revision register is there).
Cost: section 7.

**D17. DMA-250: non-secure frame only, context memory from the devicetree, one command at a time.**
Choice: the driver uses DMANSECCTRL (0x0200), DMAINFO (0x0F00) and the channel frames; a build with TrustZone
(BUILDCFG2.HAS_TZ) is refused with `KW_ENOTSUP`. The context memory is a second `reg` entry named `"context"` in the
node: present = the driver writes its address to CNTXBASE (after stopping every enabled channel); absent = base and clear
are tied off. Every usable channel is made privileged (CHCFG.CHPRIV and TRANSCFG bit 11). A command moves at most
65,280 units; triggers: hardware, DMAC flow control, block size 1 (the only value the TRM backs, U15) unless the node
has `kw,trigger-blocks`; the memory side has no trigger; no command link, no descriptors; auto-restart only for rings.
A side whose address does not advance (a peripheral register, or memory with `KW_DMA_F_SRC_FIXED` /
`KW_DMA_F_DST_FIXED`) gets the Device attributes with burst 1: what the DMAC does with a zero increment and Normal
memory is not defined (U4), and a grouped access would overwrite what lies behind a dummy word. A context-memory error
ends every running transfer of the controller with `KW_EIO` (4.4).
CTRL: `DISMINPWR` = on, combined interrupt enabled. Every ERRATA? / UNKNOWN of the notes has a row in section 4.4.
Rejected: a context block in the driver's `.bss` (its size depends on the hardware's channel count and its alignment
rule is unknown, U5: a 4 KiB alignment would waste up to 4 KiB); the secure frame; command links for long transfers.
Cost: section 7; 16 B RAM per slot.

**D18. Probe identifies the IP and refuses a mismatch.**
PL080: (PeriphID & 0xFFFFF) = 0x41080 or 0x41081 as the `compatible` says; DMA-330: = 0x41330; DMA-250: (IIDR &
0xFFF00FFF) = 0x2500043B. Revision bits are masked. Mismatch: `KW_ENODEV`, the device is `KW_DEV_FAILED`, consumers
get `KW_ENODEV` from `kw_dma_request()`. Always compiled (about 40 B): a derived board with the wrong node must not
write to another IP.

**D19. The handler does not care which line fired.** `"isr": true`; a board lists the lines its SoC wires (PL080: the
combined line OR the TC and error lines; DMA-330: the lines of events 0 .. n-1 and irq_abort; DMA-250: the channel
lines OR the combined line; never both forms, or one of them only produces empty runs and is masked by the core after
100, FD 8). The handlers read status registers only.

**D20. Host models are C models behind the simulated bus; the DMA-330 model interprets the generated program.**
Three models (`tests/models/`), a small FIFO peripheral model that raises request lines, and a RAM model for the DMA-250
context port. One controller-independent test suite runs on all three controllers through overlays that give the
controller the same label: this is also the proof for derivatives. A Python disassembler (`scripts/kwpl330.py`) reads
programs for people.

**D21. Derivatives change devicetree and option values only** (FRAME 8a): section 3.7.

**D22. Loadable drivers and modules (thin-layers):** `kw_dma_driver_register()`, whose key covers the table, `struct kw_driver` and `struct kw_dma_ctlr`; two groups of export lines
(`dma` for consumers, `dma_drv` for controller drivers); no class token. 8 B per export, only in images with modules. A module that is unloaded loses its channels by `kw_dma_purge()`.

**D23. No file interface (thin-layers: no device has one).** 0 B.

**D24. Fault words for people:** with `KW_CFG_DRIVER_DEBUG` (an option of the driver core) the DMA-330 keeps FTRn and
CPCn, read before the kill, and the DMA-250 keeps CH_ERRINFO, read before the clear, in its data. 0 B when off.

## 2. Files

Created (the tree has no DMA code, B 3; where step F3 left a stand-in under one of these names, for example a
placeholder `dts/bindings/dma/pl080.json` or an empty `drivers/dma/`, the file below replaces it).

| File | Content |
|---|---|
| `include/kw/drivers/dma.h` | the class: transfer description, consumer calls, the part for controller drivers (section 3.1) |
| `drivers/dma/dma_core.c` | consumer calls, lock, channel state, `kw_dma_complete()`, `kw_dma_id4()`, `kw_dma_purge()`, registration, export lines (4.1, 3.6; thin-layers) |
| `drivers/dma/pl080.h`, `pl080.c` | PL080 / PL081 driver (3.2, 4.2) |
| `drivers/dma/pl330.h`, `pl330.c` | DMA-330 driver with the program generator (3.3, 4.3) |
| `drivers/dma/dma250.h`, `dma250.c` | DMA-250 driver (3.4, 4.4) |
| `dts/bindings/dma/pl080.json`, `pl330.json`, `dma250.json` | bindings (3.5) |
| `scripts/kwpl330.py` | DMA-330 program disassembler (3.8) |
| `tests/tools/test_kwpl330.py` | tool test: golden programs of 6.7 |
| `tests/models/pl080_model.c`, `.h` | PL080 / PL081 model (6.2) |
| `tests/models/pl330_model.c`, `.h` | DMA-330 model with the program interpreter (6.3) |
| `tests/models/dma250_model.c`, `.h` | DMA-250 model (6.4) |
| `tests/models/dmadev_model.c`, `.h` | FIFO peripheral that raises DMA requests (6.1) |
| `tests/models/ram_model.c`, `.h` | plain memory region (DMA-250 context port, list / program fetch checks) (6.1) |
| `tests/drivers/dma/CMakeLists.txt` | the host test areas of 6.5 |
| `tests/drivers/dma/dma_suite.c`, `dma_bench.h` | controller-independent suite and what a bench must provide |
| `tests/drivers/dma/bench_pl080.c`, `bench_pl330.c`, `bench_dma250.c` | per controller: model set-up, stepping, fault knobs |
| `tests/drivers/dma/test_pl080.c`, `test_pl330.c`, `test_dma250.c` | controller-specific cases |
| `tests/drivers/dma/dma_smp.c` | stop against completion on the real kernel, 2 and 4 cores |
| `tests/drivers/dma/unpaced_pl330.c` | negative control: single forms against a peripheral that raises burst requests must end with violations (6.5) |
| `tests/drivers/dma/*.overlay.dts` | `pl080`, `pl081`, `pl330`, `pl330_small` (4 channels, 2 events), `dma250`, `dma250_tied`, `dma250_ram` (a derivative whose data RAM covers the context region: the generator must refuse it, 6.9) |
| `tests/drivers/dma/bindings/dmatest.json`, `dmadev.json` | test consumer with a `dmas` reference; the peripheral's register block (`"driver": null`) |
| `tests/target/dma/CMakeLists.txt`, `main.c`, `dma_all.overlay.dts` | cross-compile, lint and size image with all three drivers (`main.c` is the consumer: no consumer node) |
| `tests/emu/drv/dma_pl330/` | Cortex-M0 machine code of the generator under `kwemu` with the C model (6.8) |

Changed by the single integrator (section 9): `include/kw/kw_config.h` (the block of section 5 under `/* ==== dma ==== */`),
`dts/bindings/classes.json` (the `dma` line: `"mandatory-ops": 3`), the `soc.dtsi` of the reference SoCs (one placeholder
controller node each, 3.5). In ONE commit with the bindings of 3.5, because
the cells change their meaning without changing their number: `soc/kwref_arm/soc.dtsi` (the placeholder PL080 node says
`#dma-cells = <2>` with the upstream meaning "request line, AHB master"; the master moves to the `*-bus-interface-ahb2`
properties), `boards/ref_m3/board.dts` (`dmas = <&dma0 3 0>` meant request line 3: it becomes `<&dma0 CHANNEL 3>`), and
`dts/bindings/mmc/dw_mshc.json` with every other consumer binding (fields `dma`, `dma_chan`, `dma_req`, CR-4). A `dmas`
entry that is not converted still generates: request line 3 would silently become channel 3, request 0.

## 3. Interfaces

### 3.1 `include/kw/drivers/dma.h` (complete; its comments are the reference manual)

No new result code is needed: all values are those of `kw/kw_err.h` (FD 6).

```c
/*
 * kw/drivers/dma.h - DMA engine class (class "dma", id 7).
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
 *     kw_dma_unmap(buf, len, KW_DMA_FROM_DEVICE, bus);      unless r is KW_ETIMEOUT
 *
 * Controller, channel and request line are devicetree data of the consumer's node:
 *
 *     dmas = <&dma0 CHANNEL REQUEST>;      ->  cfg->dma, cfg->dma_chan, cfg->dma_req
 *
 * Addresses are 32-bit BUS addresses. A buffer is mapped by its owner before the start and
 * unmapped after the transfer has ended: when kw_dma_start() has returned an error, or
 * kw_dma_stop() anything but KW_ETIMEOUT. The data register of a peripheral is named by its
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
#include "kw/kw_config.h"
#include "kw/kw_err.h"
#include "kw/device.h"
#include "kw/drv_os.h"

/* ====================================================================== transfer description */

/* kw_dma_xfer.dir: the values of Linux' enum dma_transfer_direction. */
#define KW_DMA_MEM_TO_MEM   0u  /* memory to memory: no request line, runs as fast as the bus allows */
#define KW_DMA_MEM_TO_DEV   1u  /* memory to the data register of a peripheral, paced by its request line */
#define KW_DMA_DEV_TO_MEM   2u  /* the data register of a peripheral to memory, paced by its request line */

/* kw_dma_xfer.flags. An unknown bit, or one the build has not enabled: KW_ENOTSUP. */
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

/* ====================================================================== calls of a consumer */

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
 * Returns KW_OK; KW_EINVAL (no such channel, req above 255); KW_EBUSY (the channel is claimed);
 * KW_ENODEV (the controller is not ready). While a channel is claimed the controller cannot be removed.
 * Context: thread or boot.
 */
int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg);

/*
 * Give a claimed channel back. A running transfer is stopped first, as by kw_dma_stop().
 * Returns KW_OK; KW_EINVAL (not claimed); KW_ETIMEOUT (the hardware did not stop: still claimed).
 * Context: thread or boot.
 */
int kw_dma_release(const struct kw_device *dev, uint32_t chan);

/*
 * The burst to use for a peripheral transfer: the largest number of units, not above `want`, that
 * controller `dev` moves for one burst request when a unit has `width` bytes. A controller has only
 * a few such values (PL080: 1, 4, 8 .. 128; DMA-330: 1, 2, 4, 8, 16 as far as its FIFO share allows;
 * DMA-250: 1, or 1, 2, 4 .. 128 with kw,trigger-blocks), and a derived chip may have other ones. A
 * consumer asks once (in its probe), programs the request threshold of its peripheral to the result
 * and passes the result as kw_dma_xfer.burst. A peripheral whose threshold differs from the burst
 * of the controller stalls at the end of a transfer or is served without a request.
 *   width  bytes per unit: 1, 2, 4 or 8.
 *   want   the most the peripheral can do (its FIFO depth, or the threshold it would like); 0 = 1.
 * Returns 1 .. 128; 1 also when the controller is not ready. With a result above 1, a length that is
 * no multiple of it leaves a tail that the controller serves by single requests (PL080 receive,
 * DMA-330) or by one shorter burst (PL080 transmit; DMA-330 with arm,pl330-periph-burst): a
 * peripheral without single requests gets lengths that are multiples.
 * Context: any; reads no register.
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
 *               controller cannot run as one command (DMA-250 above 65,280 units);
 *   KW_ENOTSUP  a flag that is unknown or not built in; a peripheral transfer on a DMA-250 without
 *               trigger inputs;
 *   KW_EBUSY    a transfer is running on the channel, or its hardware has not stopped yet;
 *   KW_ENOMEM   the transfer is longer than the controller can describe now: PL080 without enough free
 *               list items (KW_CFG_PL080_LLI), DMA-330 above 65,791 bursts;
 *   KW_ENODEV   the controller is suspended or has failed;
 *   KW_ETIMEOUT, KW_EIO  the controller did not accept the start (DMA-330: debug interface busy,
 *               manager fault).
 * After any error the transfer has not started, will not start later, and done() will not be called
 * (KW_EBUSY: what the channel was doing before goes on). Never blocks;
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
 *         Precision. PL080: to the unit. DMA-330: to the burst; memory to peripheral the value may also
 *         count one burst as not written that has been written (never the other way round); with a
 *         fixed address on the memory side (KW_DMA_F_SRC_FIXED, KW_DMA_F_DST_FIXED) it is the whole
 *         length unless the transfer was complete. DMA-250: what the hardware reads back, which its
 *         manual calls an approximation.
 * Returns
 *   KW_OK       the channel is idle: the transfer was stopped by this call, or it had completed
 *               (done(KW_OK) has run), or there was none;
 *   KW_EIO      the channel is idle and the transfer ended with an error: reported by done(KW_EIO)
 *               before this call, or found pending in the hardware by this call (then done() is not
 *               called). How much was moved is unknown;
 *   KW_ETIMEOUT the hardware did not confirm the abort: the channel stays busy and the controller may
 *               still use the buffers. Keep them mapped; call again, or treat the controller as failed;
 *   KW_EINVAL   not claimed.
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
 * says KW_DMA_BUSY, the hardware did not confirm the stop: see kw_dma_stop()); KW_EINVAL (not claimed).
 * Busy-waits. Context: boot, or a thread.
 */
int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us);

/* ====================================================================== for controller drivers */

/* kw_dma_chan.state */
#define KW_DMA_CH_FREE  0u      /* not claimed */
#define KW_DMA_CH_IDLE  1u      /* claimed, no transfer */
#define KW_DMA_CH_BUSY  2u      /* a transfer runs (a ring stays here until it is stopped) */

/* One channel slot. Written under the controller's lock only. */
struct kw_dma_chan {            /* 12 bytes on a 32-bit CPU */
    void (*done)(void *arg, int status);    /* the consumer's callback or NULL */
    void   *arg;
    uint8_t state;              /* KW_DMA_CH_* */
    uint8_t req;                /* cell 1 of the consumer's reference */
    uint8_t flags;              /* KW_DMA_F_* of the running transfer */
    int8_t  result;             /* how the last transfer ended: KW_OK or KW_EIO */
};

/* FIRST member of the data of every DMA controller driver: the class core finds it at dev->data. */
struct kw_dma_ctlr {            /* 8 + 12 x KW_CFG_DMA_CHANNELS bytes */
    kw_drv_spin_t lock;         /* registers shared by the channels, the slots, the driver's own data */
    uint8_t nchan;              /* usable channels: min(hardware, KW_CFG_DMA_CHANNELS); set by <driver>_hw_init() */
    uint8_t bursts;             /* bit of value b (1, 2, 4 .. 128) set: a peripheral burst of b units exists */
    uint16_t burst_bytes;       /* the most bytes one burst may hold, 0xFFFF = no limit; both set by hw_init */
    struct kw_dma_chan ch[KW_CFG_DMA_CHANNELS];
};

/*
 * Operations of a controller driver. All three are mandatory. The class core calls them with the
 * controller's lock held, the channel claimed and (start) idle, (stop, left) busy. They never block,
 * busy-wait at most KW_CFG_DMA_TIMEOUT_US per call in total, and call no callback.
 */
struct kw_dma_ops {
    /* Program the channel and start it. x has passed the checks of the class (dir, flags, len and
     * alignment; the burst of a peripheral transfer is one of `bursts` within `burst_bytes`);
     * wl = log2(x->width), 0..3. KW_OK or an error of kw_dma_start(); after an error the hardware of
     * the channel is idle, stays idle, and nothing of the driver's memory is taken. */
    int (*start)(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl);
    /* Abort the channel, wait (bounded) until the hardware confirms, clear its interrupt causes, free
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

/* 1 if a channel of the controller is busy, else 0 (for suspend). Lock held. */
int kw_dma_busy(const struct kw_dma_ctlr *c);

/* The four ID bytes of an Arm PrimeCell at addr, addr + 4, + 8, + 12 (PeriphID0..3 at 0xFE0),
 * byte 0 in bits 7:0. Boot or thread. */
uint32_t kw_dma_id4(uintptr_t addr);

#if KW_CFG_DRIVER_MODULES
/*
 * Register the driver of a DMA controller that lives in a module. It is kw_driver_register() under a
 * name of its own, so that its export key covers struct kw_driver, struct kw_dma_ops and struct kw_dma_ctlr and a
 * module built for another layout is refused when it is loaded.
 *   drv     the driver object of the module; its api points to a struct kw_dma_ops (thin-layers), and the
 *           data of its devices begins with a struct kw_dma_ctlr.
 *   compat  the compatible id the driver binds to, as for kw_driver_register().
 * Returns what kw_driver_register() returns (kw/device.h). Context: the init function of a module.
 */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/*
 * For the unload of a module, called by kw_dev_cb_purge() (thin-layers): every channel whose callback
 * or argument lies in [lo, hi) is stopped and released, with the reference that kw_dma_request() took.
 * Returns their number. Context: thread.
 */
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);
#endif

#endif /* KW_DRIVERS_DMA_H */
```

### 3.2 PL080 / PL081: `drivers/dma/pl080.h` and what the generator writes into `kw/dtcfg/pl080.h`

```c
/* drivers/dma/pl080.h - per-device RAM of the PL080 / PL081 driver. */
#ifndef KW_DMA_PL080_H
#define KW_DMA_PL080_H

#include <stdint.h>
#include "kw/kw_config.h"
#include "kw/dma_map.h"
#include "kw/drivers/dma.h"

#define PL080_SLOTS (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)

struct pl080_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it */
#if KW_CFG_PL080_LLI > 0
    uint32_t lli_bus;                       /* bus address of lli[]; 0 = not mapped yet */
    uint16_t lli_free;                      /* bit i = 1: list item i is free */
    uint16_t lli_used[PL080_SLOTS];         /* the items of each channel's current (or last) chain */
    /* The pool: item i = lli[4 i .. 4 i + 3] = SrcAddr, DestAddr, LLI, Control. Read by the controller. */
    uint32_t lli[KW_DMA_SIZE(16u * KW_CFG_PL080_LLI) / 4u] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
#endif
};

/*
 * Bring the controller up: `probe` and `resume` of the driver. Can run again at any time.
 * Returns KW_OK; the error of kw_clk_enable(); KW_ENODEV (PeriphID is not the IP the node names, or
 * it reports more than 8 channels); KW_EINVAL (the node asks for AHB master 2 of a controller that
 * has one master); KW_EIO (a channel that an earlier image left running does not stop); the error of
 * kw_dma_map() for the list items. After an error the clock is off again and nothing is mapped.
 * Context: boot, or the driver core (thread). Never a handler.
 */
int pl080_hw_init(const struct kw_device *dev);

#endif
```

```c
#define PL080_F_MEM_M2 0x01u
#define PL080_F_PER_M2 0x02u
#define PL080_F_LLI_M2 0x04u
struct pl080_cfg {
    struct kw_res res;      /* reg 0; clocks 0 */
    uint32_t periph_id;     /* by compatible: arm,pl080 0x00041080, arm,pl081 0x00041081 */
    uint32_t sync;          /* kw,sync */
    uint8_t  flags;         /* PL080_F_* */
};
extern const struct kw_driver kw_drv_pl080;
```

### 3.3 DMA-330: `drivers/dma/pl330.h` and `kw/dtcfg/pl330.h`

```c
/* drivers/dma/pl330.h - per-device RAM of the DMA-330 driver. */
#ifndef KW_DMA_PL330_H
#define KW_DMA_PL330_H

#include <stdint.h>
#include "kw/kw_config.h"
#include "kw/dma_map.h"
#include "kw/drivers/dma.h"

#define PL330_SLOTS         (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)
#define PL330_PROG_BYTES    64u     /* per channel; the longest program the generator emits has 63 */

struct pl330_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it */
    uint32_t prog_bus;                      /* bus address of prog[]; 0 = not mapped yet */
    uint32_t end[PL330_SLOTS];              /* memory side of the running transfer: last address + 1 */
#if KW_CFG_DRIVER_DEBUG
    uint32_t fault[2];                      /* FTRn and CPCn of the last channel fault, read before the kill */
#endif
    uint8_t  bus_bytes;                     /* 4, 8 or 16: widest unit */
    uint8_t  nperiph;                       /* peripheral request interfaces, 0 = none */
    uint8_t  ns;                            /* 1: the manager is non-secure, and so are the channels */
    uint8_t  by_sar;                        /* bit n: the residue of channel n follows SARn, else DARn */
    /* One program per channel, fetched by the controller as instructions. */
    uint8_t  prog[PL330_SLOTS][PL330_PROG_BYTES] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
};

/*
 * Bring the controller up: `probe` and `resume` of the driver. Can run again at any time.
 * Returns KW_OK; the error of kw_clk_enable(); KW_ENODEV (periph_id is not a DMA-330: also the
 * non-secure register window of a secure manager, which reads 0); KW_ENOTSUP (revision r0p0); KW_EIO
 * (a manager fault cannot be removed, or a thread that an earlier image left running does not stop);
 * the error of kw_dma_map() for the programs. After an error the clock is off again and nothing is
 * mapped that was not mapped before the call.
 * Context: boot, or the driver core (thread). Never a handler.
 */
int pl330_hw_init(const struct kw_device *dev);

#endif
```

```c
#define PL330_F_NO_FLUSHP    0x01u
#define PL330_F_PERIPH_BURST 0x02u
struct pl330_cfg {
    struct kw_res res;      /* reg 0; clocks 0 */
    uint8_t  flags;         /* PL330_F_* */
};
extern const struct kw_driver kw_drv_pl330;
```

### 3.4 DMA-250: `drivers/dma/dma250.h` and `kw/dtcfg/dma250.h`

```c
/* drivers/dma/dma250.h - per-device RAM of the DMA-250 driver. */
#ifndef KW_DMA_DMA250_H
#define KW_DMA_DMA250_H

#include <stdint.h>
#include "kw/kw_config.h"
#include "kw/drivers/dma.h"

struct dma250_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it */
    uint32_t left[KW_CFG_DMA_CHANNELS];     /* bytes of the transfer that follow the command in progress */
#if KW_CFG_DRIVER_DEBUG
    uint32_t errinfo;                       /* CH_ERRINFO of the last error, read before it was cleared */
#endif
    uint8_t  bus_log2;                      /* log2 of the widest unit (DMA_BUILDCFG0) */
    uint8_t  has_trig;                      /* 1: the build has trigger inputs */
};

/*
 * Bring the controller up: `probe` and `resume` of the driver. Can run again at any time.
 * Returns KW_OK; the error of kw_clk_enable(); KW_ENODEV (IIDR is not a DMA-250, or it reports more
 * than 32 channels); KW_ENOTSUP (a build with TrustZone); KW_EIO (a channel that an earlier image or
 * boot_en left running does not stop); KW_EINVAL (the "context" region is smaller than 64 bytes per
 * channel of the hardware). After an error the clock is off again.
 * Context: boot, or the driver core (thread). Never a handler.
 */
int dma250_hw_init(const struct kw_device *dev);

#endif
```

```c
#define DMA250_F_TRIG_BLOCKS 0x01u
struct dma250_cfg {
    struct kw_res res;      /* reg "regs"; clocks 0 */
    uintptr_t ctx_base;     /* reg "context": 0 = base and clear are tied off */
    uint32_t ctx_size;      /* reg "context", size */
    uint8_t  flags;         /* DMA250_F_* */
};
extern const struct kw_driver kw_drv_dma250;
```

### 3.5 Devicetree

Common to the three controllers: `#dma-cells = <2>` (cell 0 channel, cell 1 as D1), `interrupts` lists the lines the
SoC wires (D19), `clocks` is optional (absent = always on). `"driver"` names give `kw_drv_pl080`, `kw_drv_pl330`,
`kw_drv_dma250`; `<driver>_hw_init()` is declared by the driver's own header.

`dts/bindings/dma/pl080.json` (0x41080 = 266368, 0x41081 = 266369: JSON has no hexadecimal):
```json
{
  "compatible": ["arm,pl080", "arm,pl081"],
  "driver": "pl080",
  "class": "dma",
  "cells": {"dma": 2},
  "sources": ["dma/pl080.c"],
  "header": "dma/pl080.h",
  "data": "struct pl080_data",
  "isr": true,
  "fields": [
    {"name": "res",       "type": "res", "optional": true},
    {"name": "periph_id", "type": "u32", "by-compatible": {"arm,pl080": 266368, "arm,pl081": 266369}, "hex": true},
    {"name": "sync",      "type": "u32", "prop": "kw,sync", "default": 0, "max": 65535, "hex": true},
    {"name": "flags",     "type": "flags", "width": "u8",
     "bits": [["mem-bus-interface-ahb2", "MEM_M2"], ["kw,periph-bus-interface-ahb2", "PER_M2"],
              ["lli-bus-interface-ahb2", "LLI_M2"]]}
  ],
  "ignore": ["lli-bus-interface-ahb1", "mem-bus-interface-ahb1", "memcpy-burst-size", "memcpy-bus-width",
             "dma-channels", "dma-requests"],
  "doc": "Arm PL080 (8 channels, 2 AHB masters) / PL081 (2 channels, 1 master). dmas = <&node CHANNEL REQUEST-LINE>. This is NOT the upstream layout <REQUEST-LINE MASTER>, which has the same number of cells: rewrite every entry taken from an upstream description. Channel 0 has the highest priority; put memory-to-memory copies on the last two channels (PL081: channel 1). kw,sync: value of the Sync register (one bit per request line), default 0 = reset value. *-bus-interface-ahb2: that role uses AHB master 2 instead of 1 (not on a PL081). interrupts: the combined line, or the terminal-count line and the error line, not both forms."
}
```

`dts/bindings/dma/pl330.json`:
```json
{
  "compatible": "arm,pl330",
  "driver": "pl330",
  "class": "dma",
  "cells": {"dma": 2},
  "sources": ["dma/pl330.c"],
  "header": "dma/pl330.h",
  "data": "struct pl330_data",
  "isr": true,
  "fields": [
    {"name": "res",   "type": "res", "optional": true},
    {"name": "flags", "type": "flags", "width": "u8",
     "bits": [["arm,pl330-broken-no-flushp", "NO_FLUSHP"], ["arm,pl330-periph-burst", "PERIPH_BURST"]]}
  ],
  "ignore": ["dma-channels", "dma-requests"],
  "doc": "Arm CoreLink DMA-330. reg: the register window that matches the security state of the manager thread (through the non-secure window of a secure manager every register reads 0 and the driver reports KW_ENODEV). dmas = <&node CHANNEL PERIPHERAL-REQUEST-INTERFACE>. interrupts: the lines of events 0 .. channels-1 (event n serves channel n) and irq_abort, or the one line the SoC combines them into. arm,pl330-broken-no-flushp: the request interface does not answer DMAFLUSHP, do not emit it. arm,pl330-periph-burst: the peripherals raise burst requests only."
}
```

`dts/bindings/dma/dma250.json` (`arm,dma-250` is a project-local string: there is no upstream binding, U12):
```json
{
  "compatible": "arm,dma-250",
  "driver": "dma250",
  "class": "dma",
  "cells": {"dma": 2},
  "sources": ["dma/dma250.c"],
  "header": "dma/dma250.h",
  "data": "struct dma250_data",
  "isr": true,
  "fields": [
    {"name": "res",      "type": "res", "reg": "regs", "optional": true},
    {"name": "ctx_base", "type": "addr", "reg": "context", "optional": true},
    {"name": "ctx_size", "type": "u32", "reg": "context", "part": "size", "default": 0},
    {"name": "flags",    "type": "flags", "width": "u8", "bits": [["kw,trigger-blocks", "TRIG_BLOCKS"]]}
  ],
  "doc": "Arm CoreLink DMA-250, build without TrustZone. reg-names = \"regs\" (16 KiB) and, unless the SoC ties off the context base AND its clear pin, \"context\": the context memory as the context port of the DMAC addresses it, at least 64 bytes per channel of the hardware, outside every memory that /chosen gives to an image (never cleared, tested or allocated by software; a derived chip with another RAM size moves it together with the RAM). dmas = <&node CHANNEL PRIORITY>: a channel owns its source and destination trigger input; PRIORITY 0..15, 15 most urgent. interrupts: the channel lines, or the combined line, not both. kw,trigger-blocks: a request moves a block of `burst` units (the BLKSIZE encoding 'units - 1' is not confirmed); without it one unit per request, and kw_dma_burst() returns 1."
}
```

Example nodes. Every address, line and request number is a TEMPORARY placeholder (FRAME 0).
```dts
	dma0: dma@40020000 {
		compatible = "arm,pl080";
		reg = <0x40020000 0x1000>;
		interrupts = <8 2>;			/* DMACINTR, the combined line */
		clocks = <&clkc 5>;
		#dma-cells = <2>;			/* <channel request-line> */
	};

	dma0: dma@40020000 {
		compatible = "arm,pl330";
		reg = <0x40020000 0x1000>;
		interrupts = <8 2>, <9 2>, <10 2>, <11 2>, <12 2>;	/* irq[0..3], irq_abort: one priority for all (INT-04) */
		clocks = <&clkc 5>;
		#dma-cells = <2>;			/* <channel peripheral-request-interface> */
	};

	dma0: dma@40020000 {
		compatible = "arm,dma-250";
		reg = <0x40020000 0x4000>, <0x2000F000 0x1000>;
		reg-names = "regs", "context";
		interrupts = <8 2>;			/* the combined line */
		clocks = <&clkc 5>;
		#dma-cells = <2>;			/* <channel priority> */
	};

	uart1: serial@40004000 {			/* a consumer */
		/* ... */
		dmas = <&dma0 0 2>, <&dma0 1 3>;
		dma-names = "rx", "tx";
	};
```
The context region of the DMA-250 example is the last 4 KiB of the placeholder data RAM, so the memory node that
`/chosen` names as `kw,data-ram` must end below it. Only the SoC author ties the two together, and the commonest
derivative, a chip with more or less RAM, breaks the tie: the region then lies inside the RAM of an image (the DMAC
writes channel contexts into kernel data) or behind the end of the RAM. CR-8 makes the generator refuse a `reg` range
of an enabled device that overlaps a memory of `/chosen`; a derivative rewrites both ranges (3.7). An address behind
the real RAM cannot be seen at build time: at run time the first context access fails, the controller raises its
context error, and every transfer ends with `KW_EIO` (4.4, test Q15) instead of hanging.

Fields in the binding of a consumer (three per channel; `dma` may be shared when both entries name one controller):
```json
    {"name": "dma",         "type": "dev", "phandles": "dmas", "entry": "rx", "class": "dma", "optional": true},
    {"name": "dma_rx_chan", "type": "u8",  "phandles": "dmas", "entry": "rx", "cell": 0, "default": 0},
    {"name": "dma_rx_req",  "type": "u8",  "phandles": "dmas", "entry": "rx", "cell": 1, "default": 0},
```
`cfg->dma == NULL` (no `dmas`, or the controller removed by a derivative): the consumer works without DMA.

`dts/bindings/classes.json`: `"dma": {"id": 7, "mandatory-ops": 3, "sources": ["dma/dma_core.c"]},`

### 3.6 Export lines (thin-layers: they replace `dma.exp`, `dma_drv.exp`)

In `drivers/dma/dma_core.c`, each line behind its function:

```c
KW_EXPORT_HEADER(dma, "kw/drivers/dma.h");
KW_EXPORT(dma, kw_dma_request);         /* and kw_dma_release _burst _start _stop _status _poll _wait */
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(dma_drv, "kw/drivers/dma.h");
KW_EXPORT_ATTR(dma_drv, kw_dma_driver_register, kw_dma_driver_register, "uses=kw_driver,kw_dma_ops,kw_dma_ctlr");
KW_EXPORT(dma_drv, kw_dma_complete);    /* and kw_dma_busy, kw_dma_id4 */
#endif
```

A group is in an image exactly when the class core is; a derivative without a controller has neither. `KW_CFG_DMA_CHANNELS` fixes the layout of `struct kw_dma_ctlr`, so it is part of the key of the registration: a DRIVER module built for
another slot count is refused at load time; a module that only uses the class compiles no such structure and keeps loading. There is therefore no `const` rule on the option (13:25): it would refuse programs, too. 8 B per export: 64 + 32 B, only in images with modules. A built-in driver that is
to be loadable needs `"data-words"` in its binding = `sizeof(struct <driver>_data) / sizeof(uintptr_t)` of that build
(section 7); none of the three sets it by default.

### 3.7 Derived chips, revisions and boards (FRAME 8a)

No source of this area names a SoC or a board; everything below is devicetree text or an option value of the derivative.

| Change in the derivative | What the derivative writes | What happens |
|---|---|---|
| controller on another line or clock | `&dma0 { interrupts = <...>; clocks = <...>; };` | new configuration structure, same code |
| controller at another address | `/delete-node/ &dma0;` and the node written again under the label `dma0` (a node is named after its address, DT 4.1: overriding `reg` alone is refused) | new configuration structure, same code |
| more or less RAM on a chip with a DMA-250 context region | the memory node and the `"context"` entry together: `&dma0 { reg = <REGS>, <NEW-CONTEXT>; };` (the first address stays, so this is an override) | new `ctx_base`; an overlap with a memory of `/chosen` is a build error (CR-8) |
| other bursts (a DMA-330 with a small MFIFO instead of a PL080; a DMA-250 without `kw,trigger-blocks`) | nothing | `kw_dma_burst()` returns another number; the consumer programs its threshold from it (D3) |
| request lines wired differently | the `dmas` of the consumers | new `cfg->dma_req` |
| PL080 replaced by PL081 | `&dma0 { compatible = "arm,pl081"; };` and channels 0 / 1 in `dmas` | `periph_id` by compatible; channel count from PeriphID3; `KW_CFG_DMA_CHANNELS=2` saves RAM |
| controller replaced by another IP (PL080 -> DMA-330 -> DMA-250) | `/delete-node/ &dma0;` and a new node with the label `dma0`; `dmas` rewritten | the other driver is compiled; consumers' source and binding unchanged (same cells, same calls) |
| fewer channels, events or request interfaces (DMA-330 CR0, DMA-250 BUILDCFG0) | nothing, or lower channel numbers in `dmas` | read at probe; a `dmas` entry that names a missing channel fails `kw_dma_request()` with `KW_EINVAL` in the consumer's probe (the test of 6.6 C17) |
| no DMA controller | `/delete-node/ &dma0;` and no `dmas` | no driver and no class core compiled; consumers see `cfg->dma == NULL` (section 8, CR-1) |
| silicon revision of the IP | nothing | DMA-330: revision read from periph_id_2; r1p0 and later work, r0p0 is refused by probe (`KW_ENOTSUP`, D16); PL080: both errata worked around on every revision |
| integration quirk | a boolean property (`arm,pl330-broken-no-flushp`, `arm,pl330-periph-burst`, `kw,trigger-blocks`), `kw,sync`, `*-bus-interface-ahb2`, a `"context"` region or none | a bit in `cfg->flags` |
| fewer used channels, longer transfers | `KW_CFG_DMA_CHANNELS`, `KW_CFG_PL080_LLI` in `KW_SOC_CONFIG` / `KW_BOARD_CONFIG` | sizes of the data structures |
| a controller outside the tree | `dts/bindings/dma/<driver>.json` + `drivers/dma/<driver>.c` under `KW_EXTRA_ROOTS` | the class is used as it is; its data begins with `struct kw_dma_ctlr` |

### 3.8 `scripts/kwpl330.py` and the layout of a DMA-330 program

```
kwpl330.py dis   [--base ADDR] (--hex HEXDIGITS | FILE)
kwpl330.py check [--max 64] [--chan N] (--hex HEXDIGITS | FILE)
```
`FILE` holds the raw bytes of one program (a dump of `prog[n]`), `--hex` two hexadecimal digits per byte without
separators. `dis` prints one line per instruction, `OFFSET: BYTES  MNEMONIC OPERANDS` (the listings of 6.7), and stops with
status 1 at an undefined opcode or an operand that runs past the end. `check` applies the layout rules below and prints
the first one that is broken; exit 0 good, 1 wrong, 2 usage (FD 4). Python 3.12, standard library. The prototype of the
decoder is `tmp-dma-w2/host/pl330chk.py`.

Layout of every program the driver writes (bytes; operands little-endian; `p` = request interface, `c` = channel):

| Offset | Bytes | Instruction | Present |
|---|---|---|---|
| 0 | `BC 02 00 00 00 00` | DMAMOV DAR, 0 | always (erratum 619517) |
| 6 | `BC 00` + src | DMAMOV SAR, src | always; operand at offset 8 |
| 12 | `BC 02` + dst | DMAMOV DAR, dst | always; operand at offset 14 |
| 18 | `BC 01` + ccr | DMAMOV CCR | always |
| 24 | `35 p<<3` | DMAFLUSHP p | peripheral, unless `arm,pl330-broken-no-flushp` |
| then | `20 a-1 22 FF` body `3C n 38 n+4` | a nests of 256 runs | whole bursts >= 256; n = length of the body |
| then | `20 b-1` body `38 n` | b runs | whole bursts mod 256 != 0 |
| then | tail | see 4.3 | units mod burst != 0 |
| end - 4 | `13 34 c<<3 00` | DMAWMB, DMASEV c, DMAEND | always |

Bodies: memory `04 08`; peripheral to memory `30|k p<<3, 25|k p<<3, 09|k`; memory to peripheral
`30|k p<<3, 05|k, 29|k p<<3`, with k = 0 for single requests and k = 2 for burst requests. Longest program: 63 bytes.

## 4. Algorithms

The four sources below are complete and compile without warnings (`-std=c11 -Wall -Wextra -Werror -Wshadow
-Wstrict-prototypes -Werror=undef`) for Cortex-M0, M3 and M7 in the seven configurations of section 7. They follow the
driver rules of FD 11 (registers only through `kw/reg.h`, no file-scope variables, `<driver>_hw_init()` re-runnable)
with ONE exception, which section 8 requests as CR-6: they call `kw_reg_poll32()` under the controller's lock and in
the handler, bounded as D7 says.

### 4.1 Class core: `drivers/dma/dma_core.c`

```c
/* drivers/dma/dma_core.c - DMA engine class: everything the controller drivers share. */
#include <stddef.h>
#include "kw/reg.h"
#include "kw/drivers/dma.h"

/* A call on a device that waits for its driver indexes kw_api_none[] (bus-class 3.1; INT-13). */
_Static_assert(sizeof(struct kw_dma_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#define DMA_OP(dev, op)     (KW_API(dev, struct kw_dma_ops)->op)       /* one jump, the core only (thin-layers) */
#define DMA_SERVICE(dev)    ((dev)->drv->isr(dev))

#if KW_CFG_DMA_CYCLIC
#define DMA_FLAGS_OK    (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED | KW_DMA_F_CYCLIC)
#else
#define DMA_FLAGS_OK    (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED)
#endif

/* The slot of a claimed channel, or NULL. Lock held. */
static struct kw_dma_chan *dma_chan(const struct kw_device *dev, uint32_t chan)
{
    struct kw_dma_ctlr *c = dev->data;

    if (chan >= c->nchan || c->ch[chan].state == KW_DMA_CH_FREE)
        return NULL;
    return &c->ch[chan];
}

int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key;
    int r;

    r = kw_dev_get(dev);                /* KW_ENODEV unless ready; pins the controller and its driver */
    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&c->lock);
    if (chan >= c->nchan || req > 255u) {
        r = KW_EINVAL;
    } else if (c->ch[chan].state != KW_DMA_CH_FREE) {
        r = KW_EBUSY;
    } else {
        ch = &c->ch[chan];
        ch->done = done;
        ch->arg = arg;
        ch->req = (uint8_t)req;
        ch->result = KW_OK;
        ch->state = KW_DMA_CH_IDLE;
        r = KW_OK;
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (r != KW_OK)
        kw_dev_put(dev);
    return r;
}

int kw_dma_release(const struct kw_device *dev, uint32_t chan)
{
    struct kw_dma_ctlr *c = dev->data;
    uint32_t key;
    int r;

    r = kw_dma_stop(dev, chan, NULL);   /* KW_EINVAL: not claimed; KW_ETIMEOUT: the hardware still runs */
    if (r != KW_OK && r != KW_EIO)      /* KW_EIO: idle, the last transfer had failed */
        return r;
    key = kw_drv_spin_lock(&c->lock);
    c->ch[chan].state = KW_DMA_CH_FREE;
    c->ch[chan].done = NULL;
    kw_drv_spin_unlock(&c->lock, key);
    kw_dev_put(dev);
    return KW_OK;
}

uint32_t kw_dma_burst(const struct kw_device *dev, uint32_t width, uint32_t want)
{
    const struct kw_dma_ctlr *c = dev->data;
    uint32_t b = 128u;

    /* The largest burst the controller has that is not above want and fits its limit. */
    while (b > 1u && (b > want || (c->bursts & b) == 0u || b * width > c->burst_bytes))
        b >>= 1;
    return b;
}

int kw_dma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, wl = 0u;
    int r;

    while ((1u << wl) != x->width) {            /* 1, 2, 4, 8 -> 0..3 */
        if (++wl > 3u)
            return KW_EINVAL;
    }
    if (x->dir > KW_DMA_DEV_TO_MEM || x->len == 0u ||
        ((x->src | x->dst | x->len) & (x->width - 1u)) != 0u)
        return KW_EINVAL;
    if ((x->flags & ~DMA_FLAGS_OK) != 0u)
        return KW_ENOTSUP;
    /* A peripheral and its controller must mean the same burst: never round (kw_dma_burst()). */
    if (x->dir != KW_DMA_MEM_TO_MEM &&
        kw_dma_burst(dev, x->width, x->burst) != (x->burst != 0u ? x->burst : 1u))
        return KW_EINVAL;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (!kw_dev_is_ready(dev)) {
        r = KW_ENODEV;                          /* suspended (driver rule 6) */
    } else if (ch->state != KW_DMA_CH_IDLE) {
        r = KW_EBUSY;
    } else {
        r = DMA_OP(dev, start)(dev, chan, x, wl);
        if (r == KW_OK) {
            ch->flags = x->flags;
            ch->state = KW_DMA_CH_BUSY;         /* before the lock is released: the handler needs the lock */
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    return r;
}

int kw_dma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, n = 0u;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (ch->state != KW_DMA_CH_BUSY) {
        r = ch->result;                         /* how the last transfer ended; nothing is left */
    } else {
        r = DMA_OP(dev, stop)(dev, chan, &n);
        if (r != KW_ETIMEOUT) {                 /* stopped: KW_OK, or KW_EIO for an error that was pending */
            ch->result = (int8_t)r;
            ch->state = KW_DMA_CH_IDLE;         /* a completion that was pending is gone: no callback */
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (r == KW_OK && left != NULL)
        *left = n;
    return r;
}

int kw_dma_status(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, n = 0u;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (ch->state == KW_DMA_CH_BUSY) {
        r = KW_DMA_BUSY;
        n = DMA_OP(dev, left)(dev, chan);
    } else {
        r = ch->result;
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (left != NULL)
        *left = n;
    return r;
}

int kw_dma_poll(const struct kw_device *dev)
{
    if (!kw_dev_is_ready(dev))
        return 0;                               /* suspended or failed: its clock may be off */
    return DMA_SERVICE(dev);
}

int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us)
{
    uint32_t left = 0u;
    int r;

    for (;;) {
        (void)kw_dma_poll(dev);
        r = kw_dma_status(dev, chan, NULL);
        if (r != KW_DMA_BUSY)
            return r;
        if (timeout_us == 0u)
            break;
        timeout_us--;
        kw_drv_udelay(1u);
    }
    r = kw_dma_stop(dev, chan, &left);          /* left 0: it has completed after all */
    return (r == KW_OK && left != 0u) ? KW_ETIMEOUT : r;
}

void kw_dma_complete(struct kw_dma_ctlr *c, uint32_t chan, int status)
{
    struct kw_dma_chan *ch = &c->ch[chan];

    ch->result = (int8_t)status;
#if KW_CFG_DMA_CYCLIC
    if (status != KW_OK || (ch->flags & KW_DMA_F_CYCLIC) == 0u)
#endif
        ch->state = KW_DMA_CH_IDLE;
    if (ch->done != NULL)
        ch->done(ch->arg, status);
}

int kw_dma_busy(const struct kw_dma_ctlr *c)
{
    uint32_t i;

    for (i = 0u; i < c->nchan; i++)
        if (c->ch[i].state == KW_DMA_CH_BUSY)
            return 1;
    return 0;
}

uint32_t kw_dma_id4(uintptr_t addr)
{
    uint32_t id = 0u, i;

    for (i = 0u; i < 4u; i++)
        id |= (kw_reg_read32(addr + 4u * i) & 0xFFu) << (8u * i);
    return id;
}

#if KW_CFG_DRIVER_MODULES
/* A function of its own so that its export key covers struct kw_driver, kw_dma_ops and kw_dma_ctlr (3.6). */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
#endif
```

`kw_dma_purge(lo, hi)` (thin-layers; `KW_CFG_MODULES`): for every device `kw_devices[i]` with `kw_dev_class[i] == KW_CLASS_DMA` (13:25), for every channel below `nchan`: read the slot under the lock; claimed, and `done` or `arg` in the range: after the unlock `kw_dma_release(dev, chan)` (it stops
the transfer, frees the slot and gives the reference back); counted. A release that answers `KW_ETIMEOUT` is counted as well: the unload loop comes again.

Invariants (each is checked by a test of 6.6):

1. A slot, and every word of the driver's data, changes only under `ctlr.lock`. The lock masks interrupts, so on the
   interrupt core a handler never meets its own lock.
2. `KW_DMA_CH_BUSY` means: the hardware channel was started and neither the handler nor `stop` has finished with it. A
   handler acts only on busy channels, so a cause that is left over after a stop is cleared and ignored.
3. `start` of the driver runs only for an idle slot, under the lock, and the slot becomes busy before the lock is
   released: a channel that completes at once is seen by the handler as busy; a running channel is never reprogrammed
   (PL080 rule R1, DMA-330 "rewrite only when Stopped", DMA-250 locked registers).
4. `stop` of the driver reads the channel's error status and then clears its interrupt causes, before the lock is
   released: after `kw_dma_stop()` there is no callback (rule 3 of the header). A transfer that had finished in the
   hardware while the handler had not run yet is ended by the stop: `left` is 0 and its callback never comes. If the
   handler had run, the callback has been called, and the stop finds the slot idle and returns the stored result. So for
   every `kw_dma_start()` that returned `KW_OK`, exactly one of two things ends the transfer: its callback, once, or
   the `kw_dma_stop()` that returns. Tests count this per transfer (6.6 C9, S1).
5. The callback runs under the lock. Lock order: controller lock, then any consumer lock. The class never takes a
   consumer's lock and never sleeps.
6. `kw_dma_request()` holds a reference on the controller (`kw_dev_get()`; a call of the firmware, so it is not noted for the module that asked), `kw_dma_release()` drops it,
   and `kw_dma_purge()` does so for a module that dies (thin-layers): `remove()` and `kw_driver_unregister()` never meet a claimed channel, and a consumer of a failed controller gets `KW_ENODEV`.
7. Suspend: the driver's `suspend()` refuses with `KW_EBUSY` while a slot is busy, checked under the lock;
   `kw_dma_start()` tests `kw_dev_is_ready()` under the same lock, so no transfer starts on a suspended controller.
   `resume()` is `<driver>_hw_init()`: claimed slots keep their owners.
8. All interrupt lines of devices are served by one core (`KW_CFG_IRQ_CORE`, FD 8): two handlers never run at the same
   time, so "consumer handler, then `kw_dma_stop()`" on that core cannot interleave with a completion callback.
9. Every wait is a `kw_reg_poll32()`. The time-outs of all polls of one `kw_dma_start()` or `kw_dma_stop()` add up to at
   most `KW_CFG_DMA_TIMEOUT_US` (+ 8 us on the DMA-330); a handler run waits at most that long per channel that needs it.
10. A handler returns 1 only if it ended a transfer, reported a round of a ring, started the next command of a transfer
   or removed a fault. A line it cannot serve (a dead controller, a kill that is never confirmed, a stale cause)
   therefore counts as an empty run and is masked by the driver core after `KW_IRQ_IDLE_LIMIT` runs in a row (FD 8).
11. A peripheral transfer runs with exactly the burst the consumer named, and that burst is one `kw_dma_burst()`
   returns: the class checks it before the driver is called, so no driver rounds it.

### 4.2 PL080 / PL081: `drivers/dma/pl080.c`

```c
/* drivers/dma/pl080.c - Arm PrimeCell DMA controller PL080 (8 channels, 2 masters) and PL081 (2 channels, 1 master). */
#include <stddef.h>
#include <stdint.h>
#include "kw/kw_err.h"
#include "kw/device.h"
#include "kw/reg.h"
#include "kw/drv_os.h"
#include "kw/dma_map.h"
#include "kw/drivers/clock.h"
#include "kw/drivers/dma.h"
#include "kw/dtcfg/pl080.h"
#include "pl080.h"

/* Global registers (one bit per channel in the status and clear registers). */
#define PL080_INT_STATUS        0x000u  /* RO  masked terminal count OR masked error */
#define PL080_INT_TC_STATUS     0x004u  /* RO  terminal count requests that pass Configuration.ITC */
#define PL080_INT_TC_CLEAR      0x008u  /* WO  write 1: clear the terminal count request */
#define PL080_INT_ERR_STATUS    0x00Cu  /* RO  error requests that pass Configuration.IE */
#define PL080_INT_ERR_CLEAR     0x010u  /* WO  write 1: clear the error request */
#define PL080_RAW_ERR_STATUS    0x018u  /* RO  error requests before the IE mask */
#define PL080_ENBLD_CHNS        0x01Cu  /* RO  1 = channel enabled */
#define PL080_CONFIG            0x030u  /* RW  bit 0 E: controller on; bits 1, 2: big-endian masters (left 0) */
#define PL080_SYNC              0x034u  /* RW  synchroniser per request line */
#define PL080_PERIPH_ID0        0xFE0u  /* RO  PeriphID0..3 at 0xFE0, 0xFE4, 0xFE8, 0xFEC, one byte each */

/* Channel registers. */
#define PL080_CH(n)             (0x100u + 0x20u * (n))
#define PL080_CH_SRC            0x00u
#define PL080_CH_DST            0x04u
#define PL080_CH_LLI            0x08u   /* 31:2 next list item, 0 = none; bit 0: master that fetches it */
#define PL080_CH_CONTROL        0x0Cu
#define PL080_CH_CONFIG         0x10u

#define PL080_CONFIG_E          KW_BIT(0)

#define PL080_CTL_I             KW_BIT(31)      /* the end of this block raises the terminal count request */
#define PL080_CTL_PRIV          KW_BIT(28)      /* HPROT: privileged; bufferable (29) and cacheable (30) stay 0 */
#define PL080_CTL_DI            KW_BIT(27)      /* destination address increments */
#define PL080_CTL_SI            KW_BIT(26)      /* source address increments */
#define PL080_CTL_D_M2          KW_BIT(25)      /* destination through AHB master 2 */
#define PL080_CTL_S_M2          KW_BIT(24)      /* source through AHB master 2 */
#define PL080_CTL_DWIDTH        KW_MASK(23, 21) /* 0 = 8, 1 = 16, 2 = 32 bit */
#define PL080_CTL_SWIDTH        KW_MASK(20, 18)
#define PL080_CTL_DBSIZE        KW_MASK(17, 15) /* burst: 0 = 1, 1 = 4, 2 = 8 ... 7 = 256 transfers */
#define PL080_CTL_SBSIZE        KW_MASK(14, 12)
#define PL080_CTL_SIZE          KW_MASK(11, 0)  /* write: transfers of this block; read: transfers left */

#define PL080_CC_ITC            KW_BIT(15)      /* pass the terminal count request on */
#define PL080_CC_IE             KW_BIT(14)      /* pass the error request on */
#define PL080_CC_FLOW           KW_MASK(13, 11) /* 0 mem-mem, 1 mem-periph, 2 periph-mem, DMAC counts: = kw_dma_xfer.dir */
#define PL080_CC_DST_PERIPH     KW_MASK(9, 6)   /* request line of the destination */
#define PL080_CC_SRC_PERIPH     KW_MASK(4, 1)   /* request line of the source */
#define PL080_CC_E              KW_BIT(0)       /* channel enable */

#define PL080_LLI_M2            KW_BIT(0)

#define PL080_ID_MASK           0x000FFFFFu     /* part number and designer; the revision is not compared */
#define PL080_ID_TWO_MASTERS    KW_BIT(27)      /* PeriphID3 bit 3 */
#define PL080_ID_CHANNELS(id)   (2u << (((id) >> 24) & 7u))     /* PeriphID3 bits 2:0 */

/* Read a global register. Erratum 756021: a read in the bus cycle after a write to a channel register
 * may have bits of the PREVIOUS content of that register OR-ed in, so read twice and use the second
 * value. */
static uint32_t pl080_glb(uintptr_t base, uint32_t off)
{
    (void)kw_reg_read32(base + off);
    return kw_reg_read32(base + off);
}

/* Abort a channel: E = 0 (erratum 756020: never write E = 1 to a running channel, so no Halt),
 * wait until the bus transfer in flight has ended, drop both interrupt requests. KW_OK; KW_EIO:
 * stopped, and an error request of the channel was pending (the write took the IE mask bit away, so
 * the raw register is read); KW_ETIMEOUT. A false 1 from erratum 756021 only costs one more round
 * of the poll, and the raw register is read after that poll, not after a channel write. */
static int pl080_halt(uintptr_t base, uint32_t chan)
{
    int r;

    kw_reg_write32(base + PL080_CH(chan) + PL080_CH_CONFIG, 0u);
    r = kw_reg_poll32(base + PL080_ENBLD_CHNS, KW_BIT(chan), 0u, KW_CFG_DMA_TIMEOUT_US);
    if (r == KW_OK && (kw_reg_read32(base + PL080_RAW_ERR_STATUS) & KW_BIT(chan)) != 0u)
        r = KW_EIO;
    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    return r;
}

#if KW_CFG_PL080_LLI > 0
/* Take the lowest free list item; KW_CFG_PL080_LLI when the pool is empty. */
static uint32_t pl080_lli_get(struct pl080_data *d)
{
    uint32_t i;

    for (i = 0u; i < KW_CFG_PL080_LLI; i++) {
        if ((d->lli_free & (1u << i)) != 0u) {
            d->lli_free = (uint16_t)(d->lli_free & ~(1u << i));
            break;
        }
    }
    return i;
}
#endif

/* Give the items of a channel's chain back. Their content stays until another start takes them. */
static void pl080_lli_put(struct pl080_data *d, uint32_t chan)
{
#if KW_CFG_PL080_LLI > 0
    d->lli_free |= d->lli_used[chan];   /* lli_used stays: pl080_left() of a stopped ring needs it */
#else
    (void)d; (void)chan;
#endif
}

int pl080_hw_init(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, n, i;
    int r;

    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    id = kw_dma_id4(base + PL080_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL080_ID_MASK) != cfg->periph_id)
        goto fail;                              /* not the IP the node names */
    r = KW_EINVAL;
    if ((id & PL080_ID_TWO_MASTERS) == 0u && cfg->flags != 0u)
        goto fail;                              /* the node asks for master 2 of a one-master controller */
    n = PL080_ID_CHANNELS(id);
    r = KW_ENODEV;
    if (n > 8u)
        goto fail;
    kw_reg_write32(base + PL080_CONFIG, PL080_CONFIG_E);    /* controller on, both masters little-endian */
    r = KW_EIO;
    for (i = 0u; i < n; i++)                    /* whatever an earlier image left running */
        if (pl080_halt(base, i) == KW_ETIMEOUT) /* an old error request (KW_EIO) is only cleared */
            goto fail;
    kw_reg_write32(base + PL080_SYNC, cfg->sync);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus == 0u) {                     /* once: the pool stays mapped until remove */
        r = kw_dma_map(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, &d->lli_bus);
        if (r != KW_OK)
            goto fail;
        d->lli_free = (uint16_t)((1u << KW_CFG_PL080_LLI) - 1u);
    }
#endif
    d->ctlr.bursts = 0xFDu;                     /* 1, 4, 8, 16, 32, 64, 128 units */
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)(n < PL080_SLOTS ? n : PL080_SLOTS);
    return KW_OK;
fail:
    kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl080_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch = base + PL080_CH(chan);
    uint32_t req = d->ctlr.ch[chan].req;
    uint32_t units = x->len >> wl;
    uint32_t src = x->src, dst = x->dst;
    uint32_t first[4];                  /* the first block goes into the channel registers */
    uint32_t *head = first;             /* a ring: its first block is a list item as well */
    uint32_t *item = first;
    uint32_t ring = 0u;                 /* LLI word of the last block */
    uint32_t ctl, bcode, blk, n, sinc, dinc;
#if KW_CFG_PL080_LLI > 0
    uint32_t lm = (cfg->flags & PL080_F_LLI_M2) != 0u ? PL080_LLI_M2 : 0u;
    uint32_t used = 0u, i;
#endif

    if (wl > 2u || (x->dir != KW_DMA_MEM_TO_MEM && req > 15u))
        return KW_EINVAL;
    if ((pl080_glb(base, PL080_ENBLD_CHNS) & KW_BIT(chan)) != 0u)
        return KW_EBUSY;

    /* Burst code: the largest of 1, 4, 8 .. 128 that is not above x->burst (the burst of a peripheral
     * transfer is one of them: the class has checked it). */
    for (bcode = 0u; bcode < 7u && (4u << bcode) <= x->burst; bcode++)
        ;
    /* One block holds 4,095 units. A transfer that needs several is cut into whole bursts, so that a
     * peripheral which raises only burst requests has no tail at a block boundary (flow code 2 serves
     * a tail by single requests only). */
    blk = PL080_CTL_SIZE;
    if (units > blk && bcode != 0u)
        blk &= ~((2u << bcode) - 1u);

    sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    ctl = PL080_CTL_PRIV | KW_FIELD_PREP(PL080_CTL_DWIDTH, wl) | KW_FIELD_PREP(PL080_CTL_SWIDTH, wl) |
          KW_FIELD_PREP(PL080_CTL_DBSIZE, bcode) | KW_FIELD_PREP(PL080_CTL_SBSIZE, bcode);
    if (sinc != 0u)
        ctl |= PL080_CTL_SI;
    if (dinc != 0u)
        ctl |= PL080_CTL_DI;
    if ((cfg->flags & (x->dir == KW_DMA_DEV_TO_MEM ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_S_M2;
    if ((cfg->flags & (x->dir == KW_DMA_MEM_TO_DEV ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_D_M2;

#if KW_CFG_PL080_LLI > 0
    kw_dma_sync_for_cpu(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI)
            return KW_ENOMEM;
        used = 1u << i;
        ring = (d->lli_bus + 16u * i) | lm;
        head = item = &d->lli[4u * i];
    }
#endif
#elif KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u)
        return KW_ENOMEM;               /* a ring needs a list item */
#endif

    for (;;) {
        n = units < blk ? units : blk;
        units -= n;
        item[0] = src;
        item[1] = dst;
        item[3] = ctl | n;
        if (units == 0u)
            break;
#if KW_CFG_PL080_LLI > 0
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI) {
            d->lli_free |= (uint16_t)used;
            return KW_ENOMEM;
        }
        used |= 1u << i;
        item[2] = (d->lli_bus + 16u * i) | lm;
        item = &d->lli[4u * i];
        if (sinc != 0u)
            src += n << wl;
        if (dinc != 0u)
            dst += n << wl;
#else
        return KW_ENOMEM;               /* more than one block and no list items */
#endif
    }
    item[2] = ring;                     /* 0: the chain ends here */
    item[3] |= PL080_CTL_I;             /* one terminal count per transfer (per round of a ring) */
#if KW_CFG_PL080_LLI > 0
    d->lli_used[chan] = (uint16_t)used;
    kw_dma_sync_for_device(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#endif

    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    kw_reg_write32(ch + PL080_CH_SRC, head[0]);
    kw_reg_write32(ch + PL080_CH_DST, head[1]);
    kw_reg_write32(ch + PL080_CH_LLI, head[2]);
    kw_reg_write32(ch + PL080_CH_CONTROL, head[3]);
    /* Both request fields get the line: the field of a memory side is ignored by the controller. */
    kw_reg_write32(ch + PL080_CH_CONFIG, PL080_CC_E | PL080_CC_ITC | PL080_CC_IE |
                   KW_FIELD_PREP(PL080_CC_FLOW, x->dir) |
                   KW_FIELD_PREP(PL080_CC_DST_PERIPH, req) | KW_FIELD_PREP(PL080_CC_SRC_PERIPH, req));
    return KW_OK;
}

static uint32_t pl080_left(const struct kw_device *dev, uint32_t chan);

static int pl080_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    const struct pl080_cfg *cfg = dev->cfg;
    int r = pl080_halt(cfg->res.base, chan);

    if (r != KW_ETIMEOUT) {
        *left = pl080_left(dev, chan);          /* the count reads 0 behind the last block */
        pl080_lli_put(dev->data, chan);
    }
    return r;
}

/* Units left = the count of the running block + the counts of the blocks behind it. */
static uint32_t pl080_left(const struct kw_device *dev, uint32_t chan)
{
    const struct pl080_cfg *cfg = dev->cfg;
    uintptr_t ch = cfg->res.base + PL080_CH(chan);
    uint32_t lli, ctl, units;

    do {                                /* a block boundary between the two reads: read again */
        lli = kw_reg_read32(ch + PL080_CH_LLI);
        ctl = kw_reg_read32(ch + PL080_CH_CONTROL);
    } while (lli != kw_reg_read32(ch + PL080_CH_LLI));
    units = ctl & PL080_CTL_SIZE;
#if KW_CFG_PL080_LLI > 0
    {
        const struct pl080_data *d = dev->data;
        uint32_t end = 0u;              /* a chain ends at LLI = 0, a ring at its first item */
        uint32_t i, idx;

#if KW_CFG_DMA_CYCLIC
        if ((d->ctlr.ch[chan].flags & KW_DMA_F_CYCLIC) != 0u) {
            /* The first item of a ring was taken first, so it is the lowest of the chain. */
            for (i = 0u; i < KW_CFG_PL080_LLI - 1u && (d->lli_used[chan] & (1u << i)) == 0u; i++)
                ;
            end = d->lli_bus + 16u * i;
        }
#endif
        for (i = 0u; i < KW_CFG_PL080_LLI && (lli & ~3u) != end; i++) {    /* bounded: a dead controller reads anything */
            idx = ((lli & ~3u) - d->lli_bus) / 16u;
            if (idx >= KW_CFG_PL080_LLI)
                break;
            units += d->lli[4u * idx + 3u] & PL080_CTL_SIZE;
            lli = d->lli[4u * idx + 2u];
        }
    }
#endif
    return units << KW_FIELD_GET(PL080_CTL_SWIDTH, ctl);
}

/* Interrupt handler for every line of the controller (combined, or terminal count and error).
 * Returns 1 only if it ended a transfer or reported a round of a ring. */
static int pl080_isr(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, tc, err, en, c;
    int r, n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if (pl080_glb(base, PL080_INT_STATUS) != 0u) {
        tc = kw_reg_read32(base + PL080_INT_TC_STATUS);     /* after a read: no erratum 756021 */
        err = kw_reg_read32(base + PL080_INT_ERR_STATUS);
        kw_reg_write32(base + PL080_INT_TC_CLEAR, tc);      /* exactly what was read */
        kw_reg_write32(base + PL080_INT_ERR_CLEAR, err);
        /* Read after the clears: what the channels show now is not older than the requests that were
         * dropped, and a request that comes from now on raises the line again. */
        en = kw_reg_read32(base + PL080_ENBLD_CHNS);
        for (c = 0u; c < d->ctlr.nchan; c++) {
            if (((tc | err) & KW_BIT(c)) == 0u || d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
                continue;
            r = KW_OK;
            if ((err & KW_BIT(c)) != 0u) {
                r = KW_EIO;                                 /* the controller has disabled the channel */
            } else if ((en & KW_BIT(c)) != 0u) {
#if KW_CFG_DMA_CYCLIC
                if ((d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u) {
                    kw_dma_complete(&d->ctlr, c, KW_OK);    /* a ring has wrapped; it stays busy */
                    n = 1;
                    continue;
                }
#endif
                /* A terminal count, and the channel is still on. The controller raises the request
                 * first and switches the channel off afterwards, and gives no time for that: at the
                 * end of the last block nothing is linked and nothing is left to move. Anything else
                 * is a block in the middle (hardware that reports those): ignored. */
                ch = base + PL080_CH(c);
                if (kw_reg_read32(ch + PL080_CH_LLI) != 0u ||
                    (kw_reg_read32(ch + PL080_CH_CONTROL) & PL080_CTL_SIZE) != 0u)
                    continue;
                if (pl080_halt(base, c) != KW_OK)           /* E = 0 and wait: it is switching off anyway */
                    r = KW_EIO;
            }
            pl080_lli_put(d, c);
            kw_dma_complete(&d->ctlr, c, r);
            n = 1;
        }
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl080_suspend(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    int r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;

    if (r == KW_OK)
        kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);   /* controller off: no channel is enabled */
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        kw_clk_disable(&cfg->res.clk);
    return r;
}

static void pl080_remove(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    uint32_t i;

    for (i = 0u; i < d->ctlr.nchan; i++)
        (void)pl080_halt(cfg->res.base, i);
    kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);
    d->ctlr.nchan = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus != 0u) {
        kw_dma_unmap(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, d->lli_bus);
        d->lli_bus = 0u;
    }
#endif
    kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl080_api = {             /* external name: the generated device object points to it (thin-layers) */
    .start = pl080_start, .stop = pl080_stop, .left = pl080_left,
};

const struct kw_driver kw_drv_pl080 = {
    .isr = pl080_isr, .probe = pl080_hw_init, .remove = pl080_remove, .suspend = pl080_suspend, .resume = pl080_hw_init,
    .api = &pl080_api,
};
```

Register-level sequences (order from the TRM, B 2.1 "Sequences"):

| Operation | Accesses, in this order |
|---|---|
| bring-up | PeriphID0..3 (4 reads); `DMACConfiguration` = 1; per channel of the hardware: `DMACCnConfiguration` = 0, poll `DMACEnbldChns` bit = 0, `DMACRawIntErrorStatus` (an old error is only cleared), `DMACIntTCClear` = `DMACIntErrClr` = bit; `DMACSync` = `kw,sync` |
| start | `DMACEnbldChns` (twice) must show the channel off; list items written and synchronised; `DMACIntTCClear`, `DMACIntErrClr` = bit; `DMACCnSrcAddr`; `DMACCnDestAddr`; `DMACCnLLI`; `DMACCnControl`; `DMACCnConfiguration` with E, ITC, IE, flow code = `dir`, both request fields |
| completion | `DMACIntStatus` (twice), `DMACIntTCStatus`, `DMACIntErrorStatus`; `DMACIntTCClear` = tc; `DMACIntErrClr` = err; `DMACEnbldChns` (after the clears); per channel: error -> `KW_EIO`; terminal count with the channel off -> `KW_OK`; terminal count with the channel on -> a ring's round; else `DMACCnLLI` and `DMACCnControl`: 0 and count 0 -> the stop sequence without the residue, then `KW_OK` (`KW_EIO` if it fails); anything else -> ignored |
| stop | `DMACCnConfiguration` = 0; poll `DMACEnbldChns` bit = 0 (<= `KW_CFG_DMA_TIMEOUT_US`); `DMACRawIntErrorStatus` (bit set -> `KW_EIO`); both clears; residue from `DMACCnLLI`, `DMACCnControl` and the items behind |
| suspend / remove | every channel off; `DMACConfiguration` = 0 |

Words that tests compare (from the TRM's field positions; [A] for the worked values, B 2.1): 32-bit copy of 16 words:
Control `0x9C480010`, Configuration `0x0000C001`. Receive of 100 bytes from request line 3, burst 1: Control
`0x98000064`, Configuration `0x0000D0C7` (0xD001 + source line 3 << 1 + destination field 3 << 6, which a memory
destination ignores).

Facts the code relies on and how:

- A transfer of at most 4,095 units is one block, whatever its burst. A longer one has blocks of `4095 & ~(burst - 1)`
  units: 4,095 / 4,092 / 4,088 / 4,080 / 4,064 / 4,032 / 3,968 for burst 1 / 4 / 8 / 16 / 32 / 64 / 128. Longest transfer
  = (free items + 1) blocks; a ring = free items blocks.
- End of a block (P:428-432 [V]): the terminal count is raised first; then the next item is loaded, or the channel is
  disabled. No time is given for the second step, so a handler can see the terminal count of the LAST block while
  `DMACEnbldChns` still shows the channel. The handler therefore reads the enabled bits after its clears; for a channel
  that is still enabled it reads `DMACCnLLI` and `DMACCnControl`: nothing linked and count 0 is the end of the last
  block (the count is that of the destination, so every unit is written). It then writes E = 0, waits for the bit and
  completes. Before this rule a completion sampled in that window was cleared, ignored and lost for ever.
- `DMACRawIntErrorStatus` (0x018) is read once per stop, behind the poll of `DMACEnbldChns` (so it never follows a
  channel write: erratum 756021 cannot touch it). The masked register would not do: writing 0 to the Configuration
  clears IE with E. That the raw bit of a channel stays set until `DMACIntErrClr` is [A] (section 10).
- Erratum 756021 ORs the PREVIOUS content of the channel register that was written into a global read in the next bus
  cycle (not the value written). Reading twice covers it whatever the content was.
- Only the last block has the I bit; its LLI word is 0 (a ring: the bus address of the ring's first item). List items are
  fetched privileged by the master of `lli-bus-interface-ahb2` or master 1.
- `pl080_left()` reads LLI, Control, LLI and repeats when LLI moved; it then adds the counts of the items the hardware
  has not loaded yet. The walk is bounded and index-checked because a dead controller reads anything.
- Zero length never reaches the hardware (rule R12: it would hang); addresses are unit-aligned (R9) by the class check.

What a consumer of a PL080 must know (also in the class header where it is general): the controller pulses its
terminal-count signal to the peripheral at the end of EVERY block, so a transfer in several blocks shows the peripheral
several "ends" (B 6.1); the burst is one that `kw_dma_burst()` returns (1, 4, 8 .. 128), and the threshold of the
peripheral equals it; with burst > 1 and a length that is no multiple of the burst the tail of a receive needs single
requests from the peripheral (a transmit tail is requested as a burst); a memory-to-peripheral channel reads ahead into its 4-word FIFO as soon as it starts.

Deliberately not supported: peripheral-to-peripheral and peripheral flow control (flow codes 3 to 7), Halt / pause and
the Active bit, software requests (`DMACSoft*Req`), locked transfers (L), big-endian masters, different widths per side,
bufferable / cacheable HPROT, a master choice per request line (one master for all peripherals), the 32-request-line
variant, the test registers.

### 4.3 DMA-330: `drivers/dma/pl330.c`

```c
/* drivers/dma/pl330.c - Arm CoreLink DMA-330 (PL330): the driver writes a program per transfer. */
#include <stddef.h>
#include <stdint.h>
#include "kw/kw_err.h"
#include "kw/device.h"
#include "kw/reg.h"
#include "kw/drv_os.h"
#include "kw/dma_map.h"
#include "kw/drivers/clock.h"
#include "kw/drivers/dma.h"
#include "kw/dtcfg/pl330.h"
#include "pl330.h"

#define PL330_INTEN         0x020u  /* RW  bit n = 1: event n drives irq[n] */
#define PL330_INTMIS        0x028u  /* RO  irq[n] active */
#define PL330_INTCLR        0x02Cu  /* WO  write 1: clear irq[n]; works only while INTEN[n] = 1 */
#define PL330_FSRD          0x030u  /* RO  bit 0: the manager thread is Faulting */
#define PL330_FSRC          0x034u  /* RO  bit n: channel thread n is Faulting (completing) */
#define PL330_FTR(n)        (0x040u + 4u * (n))     /* RO  fault type of channel n */
#define PL330_CSR(n)        (0x100u + 8u * (n))     /* RO  3:0 state of channel thread n */
#define PL330_CPC(n)        (0x104u + 8u * (n))     /* RO  its program counter */
#define PL330_SAR(n)        (0x400u + 0x20u * (n))  /* RO  next source address */
#define PL330_DAR(n)        (0x404u + 0x20u * (n))  /* RO  next destination address */
#define PL330_DBGSTATUS     0xD00u  /* RO  bit 0: the debug instruction has not been taken yet */
#define PL330_DBGCMD        0xD04u  /* WO  0: execute DBGINST0 / DBGINST1. Never read */
#define PL330_DBGINST0      0xD08u  /* WO  31:24 byte 1, 23:16 byte 0, 10:8 channel, bit 0: 1 = channel thread */
#define PL330_DBGINST1      0xD0Cu  /* WO  bytes 5..2 */
#define PL330_CR0           0xE00u  /* RO  21:17 events - 1, 16:12 interfaces - 1, 6:4 channels - 1, 2 manager ns, 0 interfaces exist */
#define PL330_CRD           0xE14u  /* RO  29:20 MFIFO lines - 1, 2:0 log2 of the bus bytes */
#define PL330_PERIPH_ID0    0xFE0u

#define PL330_ID_MASK       0x000FFFFFu
#define PL330_ID_VALUE      0x00041330u

#define PL330_CSR_STATE     0xFu
#define PL330_ST_STOPPED    0x0u
#define PL330_ST_WAIT_PERIPH 0x7u   /* in DMAWFP: nothing is loaded that is not stored */
#define PL330_ST_KILLING    0x8u
#define PL330_ST_COMPLETING 0x9u
#define PL330_ST_FAULTING   0xEu    /* Faulting completing; 0xF is Faulting */

/* CCR, written by DMAMOV only. Cache bits and the endian swap stay 0. */
#define PL330_CCR_SRC_PRIV  KW_BIT(8)
#define PL330_CCR_SRC_NS    KW_BIT(9)
#define PL330_CCR_DST_PRIV  KW_BIT(22)
#define PL330_CCR_DST_NS    KW_BIT(23)

/* Debug instructions. */
#define PL330_DBG_KILL_MANAGER  0x00010000u                         /* DMAKILL, manager thread */
#define PL330_DBG_KILL(n)       (0x00010001u | ((uint32_t)(n) << 8))    /* DMAKILL, channel thread n */
#define PL330_DBG_GO(n, ns)     (((uint32_t)(n) << 24) | ((0xA0u | ((uint32_t)(ns) << 1)) << 16))  /* DMAGO n, <DBGINST1> */

/* Registers of DMAMOV. */
#define PL330_MOV_SAR       0u
#define PL330_MOV_CCR       1u
#define PL330_MOV_DAR       2u

/* Where things are in every program (see pl330_build()). */
#define PL330_PROG_SAR_IMM  8u      /* operand of DMAMOV SAR */
#define PL330_PROG_DAR_IMM  14u     /* operand of DMAMOV DAR */
#define PL330_PROG_CCR_IMM  20u     /* operand of DMAMOV CCR */
#define PL330_PROG_BODY     24u     /* first byte behind the four moves */

/* Time a thread gets to execute its DMAEND after the event, before it is killed instead. */
#define PL330_END_US        8u
/* Time-out of one poll. A start has at most eight polls (and PL330_END_US), a stop three, so that no
 * call waits longer than KW_CFG_DMA_TIMEOUT_US in total. */
#define PL330_POLL_US       (KW_CFG_DMA_TIMEOUT_US / 10u)

/* ---------------------------------------------------------------- program generator */

static uint8_t *pl330_mov(uint8_t *p, uint32_t rd, uint32_t imm)
{
    p[0] = 0xBCu;                       /* DMAMOV rd, imm32: operand little-endian, any alignment */
    p[1] = (uint8_t)rd;
    p[2] = (uint8_t)imm;
    p[3] = (uint8_t)(imm >> 8);
    p[4] = (uint8_t)(imm >> 16);
    p[5] = (uint8_t)(imm >> 24);
    return p + 6;
}

static uint8_t *pl330_put(uint8_t *p, const uint8_t *body, uint32_t blen)
{
    while (blen-- != 0u)
        *p++ = *body++;
    return p;
}

/* count (0 .. 65,791) runs of body: full nests of 256 runs each, then one loop for the rest. */
static uint8_t *pl330_loop(uint8_t *p, uint32_t count, const uint8_t *body, uint32_t blen)
{
    uint32_t nests = count >> 8;
    uint32_t rest = count & 0xFFu;

    if (nests != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, nests */
        *p++ = (uint8_t)(nests - 1u);
        *p++ = 0x22u;                   /* DMALP lc1, 256 */
        *p++ = 0xFFu;
        p = pl330_put(p, body, blen);
        *p++ = 0x3Cu;                   /* DMALPEND lc1: back to the first byte of the body */
        *p++ = (uint8_t)blen;
        *p++ = 0x38u;                   /* DMALPEND lc0: back to DMALP lc1 */
        *p++ = (uint8_t)(blen + 4u);
    }
    if (rest != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, rest */
        *p++ = (uint8_t)(rest - 1u);
        p = pl330_put(p, body, blen);
        *p++ = 0x38u;
        *p++ = (uint8_t)blen;
    }
    return p;
}

/* Body of a peripheral loop. cb = 0: single forms (one unit per request), 2: burst forms. */
static void pl330_dev_body(uint8_t *b, uint32_t dir, uint32_t p3, uint32_t cb)
{
    b[0] = (uint8_t)(0x30u | cb);       /* DMAWFP p, single / burst */
    b[1] = (uint8_t)p3;
    if (dir == KW_DMA_DEV_TO_MEM) {
        b[2] = (uint8_t)(0x25u | cb);   /* DMALDPS / DMALDPB p: load and acknowledge */
        b[3] = (uint8_t)p3;
        b[4] = (uint8_t)(0x09u | cb);   /* DMASTS / DMASTB */
    } else {
        b[2] = (uint8_t)(0x05u | cb);   /* DMALDS / DMALDB */
        b[3] = (uint8_t)(0x29u | cb);   /* DMASTPS / DMASTPB p: store and acknowledge */
        b[4] = (uint8_t)p3;
    }
}

static uint32_t pl330_ccr(const struct pl330_data *d, uint32_t beats, uint32_t wl, uint32_t sinc, uint32_t dinc)
{
    uint32_t ccr = PL330_CCR_SRC_PRIV | PL330_CCR_DST_PRIV |
                   ((beats - 1u) << 4) | (wl << 1) | sinc |             /* source: length, size, increment */
                   ((beats - 1u) << 18) | (wl << 15) | (dinc << 14);    /* destination */

    if (d->ns != 0u)
        ccr |= PL330_CCR_SRC_NS | PL330_CCR_DST_NS;     /* a non-secure channel must not ask for secure accesses */
    return ccr;
}

/* Write the program of one transfer into the channel's buffer. KW_OK or KW_ENOMEM (too many bursts). */
static int pl330_build(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint8_t *p = d->prog[chan];
    uint8_t body[5];
    uint32_t p3 = (uint32_t)d->ctlr.ch[chan].req << 3;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t beats = 16u, bs = 4u;      /* units per burst and its log2 */
    uint32_t units = x->len >> wl;
    uint32_t tail, cb;

    /* The burst: a power of two that fits the MFIFO share. For a peripheral it is the caller's value,
     * which the class has checked against the same share. */
    while (beats > 1u && ((beats << wl) > d->ctlr.burst_bytes || (x->dir != KW_DMA_MEM_TO_MEM && beats > x->burst))) {
        beats >>= 1;
        bs--;
    }
    tail = units & (beats - 1u);        /* units after the last whole burst */
    units >>= bs;                       /* whole bursts */
    if (units > 65791u)
        return KW_ENOMEM;

    p = pl330_mov(p, PL330_MOV_DAR, 0u);            /* erratum 619517 (r1p0); harmless on later revisions */
    p = pl330_mov(p, PL330_MOV_SAR, x->src);        /* operand at PL330_PROG_SAR_IMM */
    p = pl330_mov(p, PL330_MOV_DAR, x->dst);        /* operand at PL330_PROG_DAR_IMM */
    p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, beats, wl, sinc, dinc));
    if (x->dir == KW_DMA_MEM_TO_MEM) {
        body[0] = 0x04u;                            /* DMALD */
        body[1] = 0x08u;                            /* DMAST */
        p = pl330_loop(p, units, body, 2u);
        if (tail != 0u) {                           /* one shorter burst */
            p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
            p = pl330_put(p, body, 2u);
        }
    } else {
        /* Burst or single forms: by what the peripheral raises, never by what fits the MFIFO. */
        cb = (x->burst > 1u || (cfg->flags & PL330_F_PERIPH_BURST) != 0u) ? 2u : 0u;
        if ((cfg->flags & PL330_F_NO_FLUSHP) == 0u) {
            *p++ = 0x35u;                           /* DMAFLUSHP p: the peripheral sends its request level again */
            *p++ = (uint8_t)p3;
        }
        pl330_dev_body(body, x->dir, p3, cb);
        p = pl330_loop(p, units, body, 5u);
        if (tail != 0u) {
            if ((cfg->flags & PL330_F_PERIPH_BURST) != 0u) {
                /* The peripheral raises burst requests only: one request moves the rest. */
                p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
                p = pl330_put(p, body, 5u);
            } else {
                pl330_dev_body(body, x->dir, p3, 0u);   /* single requests: always one unit, whatever CCR says */
                p = pl330_loop(p, tail, body, 5u);
            }
        }
    }
    *p++ = 0x13u;                       /* DMAWMB: every write of this channel has finished */
    *p++ = 0x34u;                       /* DMASEV chan: event n belongs to channel n */
    *p++ = (uint8_t)(chan << 3);
    *p++ = 0x00u;                       /* DMAEND */
    return KW_OK;
}

/* ---------------------------------------------------------------- debug instructions, kill, go */

/* Execute one instruction through the debug registers. KW_OK; KW_ETIMEOUT: the interface was busy
 * and nothing was written; KW_EBUSY: written, but not taken in time, so it may still be executed. */
static int pl330_exec(uintptr_t base, uint32_t inst0, uint32_t inst1)
{
    /* A write while the previous instruction is pending would be ignored. */
    if (kw_reg_poll32(base + PL330_DBGSTATUS, 1u, 0u, PL330_POLL_US) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_write32(base + PL330_DBGINST0, inst0);
    kw_reg_write32(base + PL330_DBGINST1, inst1);
    kw_reg_write32(base + PL330_DBGCMD, 0u);
    return kw_reg_poll32(base + PL330_DBGSTATUS, 1u, 0u, PL330_POLL_US) == KW_OK ? KW_OK : KW_EBUSY;
}

/* Bring a channel thread to Stopped from any state and drop its event. ev: NULL, or where to store
 * whether the event was pending, that is, whether the program had executed its DMASEV. KW_OK or
 * KW_ETIMEOUT. */
static int pl330_kill(const struct kw_device *dev, uint32_t chan, uint32_t *ev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t st = kw_reg_read32(base + PL330_CSR(chan)) & PL330_CSR_STATE;
    uint32_t e;
    int r = KW_OK;

    if (st != PL330_ST_STOPPED) {
        if (st != PL330_ST_KILLING && st != PL330_ST_COMPLETING)
            r = pl330_exec(base, PL330_DBG_KILL(chan), 0u);     /* also the only way out of Faulting */
        r = r != KW_OK ? KW_ETIMEOUT :
            kw_reg_poll32(base + PL330_CSR(chan), PL330_CSR_STATE, PL330_ST_STOPPED, PL330_POLL_US);
    }
    /* After Stopped, so that a DMASEV which raced the kill is gone too. INTMIS shows an event only
     * while its INTEN bit is 1, and only then INTCLR works (the model objects otherwise). */
    e = kw_reg_read32(base + PL330_INTMIS) & KW_BIT(chan);
    if (e != 0u)
        kw_reg_write32(base + PL330_INTCLR, e);
    if (ev != NULL)
        *ev = e;
    return r;
}

/* DMAGO: start channel thread chan at its program. KW_OK, KW_ETIMEOUT or KW_EIO; after an error the
 * thread does not run and will not run. */
static int pl330_go(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES;
    int r;

    r = pl330_exec(base, PL330_DBG_GO(chan, d->ns), pbus);
    if (r == KW_EBUSY) {
        /* The DMAGO is pending and may be taken at any time. Let it find a program that ends at
         * once (the next pl330_build() writes this byte again), and if it has been taken meanwhile,
         * stop the thread. */
        kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->prog[chan][0] = 0x00u;                               /* DMAEND */
        kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        if ((kw_reg_read32(base + PL330_DBGSTATUS) & 1u) == 0u)
            (void)pl330_kill(dev, chan, NULL);
        return KW_ETIMEOUT;
    }
    if (r == KW_OK && (kw_reg_read32(base + PL330_FSRD) & 1u) != 0u) {
        (void)pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u);     /* the manager refused the DMAGO */
        r = KW_EIO;
    }
    return r;
}

/* Stopped is the only state in which the program may be rewritten and DMAGO is not ignored. After
 * its event a thread still has to execute DMAEND: give it a moment, then kill. */
static int pl330_settle(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;

    if (kw_reg_poll32(cfg->res.base + PL330_CSR(chan), PL330_CSR_STATE, PL330_ST_STOPPED, PL330_END_US) == KW_OK)
        return KW_OK;
    return pl330_kill(dev, chan, NULL);
}

/* ---------------------------------------------------------------- operations */

int pl330_hw_init(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, cr0, crd, nch, nev, lines, share, n, c;
    int r;

    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    /* All zero = the non-secure window of a secure manager: KW_ENODEV as well. */
    id = kw_dma_id4(base + PL330_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL330_ID_MASK) != PL330_ID_VALUE)
        goto fail;
    r = KW_ENOTSUP;
    if (((id >> 20) & 0xFu) == 0u)
        goto fail;                              /* r0p0: its errata need changes this driver does not have */
    cr0 = kw_reg_read32(base + PL330_CR0);
    crd = kw_reg_read32(base + PL330_CRD);
    nch = ((cr0 >> 4) & 7u) + 1u;
    nev = ((cr0 >> 17) & 0x1Fu) + 1u;
    d->nperiph = (uint8_t)((cr0 & 1u) != 0u ? ((cr0 >> 12) & 0x1Fu) + 1u : 0u);
    d->ns = (uint8_t)((cr0 >> 2) & 1u);
    d->bus_bytes = (uint8_t)(1u << (crd & 7u));
    /* MFIFO lines per channel of the hardware; one line is kept for a destination that is not
     * bus-aligned. No division: the helper of libgcc is not worth a call. */
    lines = ((crd >> 20) & 0x3FFu) + 1u;
    for (share = 0u; lines >= nch; lines -= nch)
        share++;
    d->ctlr.bursts = 0x1Fu;                     /* 1, 2, 4, 8, 16 units, as far as they fit: */
    d->ctlr.burst_bytes = (uint16_t)((share > 1u ? share - 1u : 1u) * d->bus_bytes);

    r = KW_EIO;
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) != 0u && pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u) != KW_OK)
        goto fail;
    for (c = 0u; c < nch; c++)                  /* whatever an earlier image left running or faulted */
        if (pl330_kill(dev, c, NULL) != KW_OK)
            goto fail;
    if (d->prog_bus == 0u) {                    /* once, and the last step that can fail: mapped until remove */
        r = kw_dma_map(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, &d->prog_bus);
        if (r != KW_OK)
            goto fail;
    }
    n = nch < nev ? nch : nev;
    if (n > PL330_SLOTS)
        n = PL330_SLOTS;
    kw_reg_write32(base + PL330_INTCLR, kw_reg_read32(base + PL330_INTEN));     /* while the old enables are set */
    kw_reg_write32(base + PL330_INTEN, (1u << n) - 1u);     /* events 0 .. n-1 are interrupts, for good */
    kw_reg_write32(base + PL330_INTCLR, (1u << n) - 1u);    /* an event that was pending without its enable */
    d->ctlr.nchan = (uint8_t)n;
    return KW_OK;
fail:
    kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl330_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    struct pl330_data *d = dev->data;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES;
    int r;

    if ((1u << wl) > d->bus_bytes || (x->dir != KW_DMA_MEM_TO_MEM && d->ctlr.ch[chan].req >= d->nperiph))
        return KW_EINVAL;
    if (pl330_settle(dev, chan) != KW_OK)
        return KW_EBUSY;
    kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
    r = pl330_build(dev, chan, x, wl);
    kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);   /* also the barrier before DBGCMD */
    if (r != KW_OK)
        return r;
    if (x->dir == KW_DMA_MEM_TO_DEV) {
        d->end[chan] = x->src + x->len;
        d->by_sar |= (uint8_t)(1u << chan);
    } else {
        d->end[chan] = x->dst + x->len;
        d->by_sar &= (uint8_t)~(1u << chan);
    }
    return pl330_go(dev, chan);
}

/* Length of the running transfer: its end - the address operand of its program. */
static uint32_t pl330_len(const struct pl330_data *d, uint32_t chan)
{
    const uint8_t *imm = &d->prog[chan][((d->by_sar >> chan) & 1u) != 0u ? PL330_PROG_SAR_IMM : PL330_PROG_DAR_IMM];

    return d->end[chan] - ((uint32_t)imm[0] | ((uint32_t)imm[1] << 8) | ((uint32_t)imm[2] << 16) | ((uint32_t)imm[3] << 24));
}

/* The register that follows the memory side: SARn for memory to peripheral, else DARn. */
static uintptr_t pl330_areg(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return cfg->res.base + (((d->by_sar >> chan) & 1u) != 0u ? PL330_SAR(chan) : PL330_DAR(chan));
}

/* Program counter of the thread as an offset into its program. */
static uint32_t pl330_pc(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return kw_reg_read32(cfg->res.base + PL330_CPC(chan)) - (d->prog_bus + chan * PL330_PROG_BYTES);
}

/* Bytes left = end of the memory side - the address the thread has reached. Until the thread has
 * executed its four moves, SARn and DARn hold the addresses of the transfer BEFORE this one (the end
 * of the same buffer, if it is used again): then the whole length is left. */
static uint32_t pl330_left(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_data *d = dev->data;
    uint32_t len = pl330_len(d, chan);
    uint32_t left;

    if (pl330_pc(dev, chan) < PL330_PROG_BODY)  /* the counter first, the address afterwards */
        return len;
    left = d->end[chan] - kw_reg_read32(pl330_areg(dev, chan));
    return left > len ? len : left;
}

static int pl330_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;
    uintptr_t areg = pl330_areg(dev, chan);
    uint32_t len = pl330_len(d, chan);
    /* Before the kill: afterwards the thread is Stopped and its program counter means nothing. */
    uint32_t st = kw_reg_read32(cfg->res.base + PL330_CSR(chan)) & PL330_CSR_STATE;
    uint32_t pc = pl330_pc(dev, chan);
    uint32_t a0 = kw_reg_read32(areg);
    uint32_t a1, ev, ccr, n;
    int r;

    r = pl330_kill(dev, chan, &ev);
    if (r != KW_OK)
        return r;
    if (st >= PL330_ST_FAULTING)
        return KW_EIO;                          /* the transfer had ended with a fault */
    a1 = kw_reg_read32(areg);
    if (ev != 0u) {
        n = 0u;                                 /* the program had passed DMAWMB and DMASEV: all is written */
    } else if (pc < PL330_PROG_BODY && a1 == a0) {
        n = len;                                /* the moves have not run: an address of the transfer before */
    } else {
        n = d->end[chan] - a1;
        /* Memory to peripheral: SARn counts what was loaded. Unless the thread was waiting for a
         * request and has not moved since, one burst may be loaded and not stored: the kill has
         * dropped it, so count it as not written. */
        if (((d->by_sar >> chan) & 1u) != 0u && (st != PL330_ST_WAIT_PERIPH || a1 != a0)) {
            ccr = d->prog[chan][PL330_PROG_CCR_IMM];
            n += (((ccr >> 4) & 0xFu) + 1u) << ((ccr >> 1) & 7u);
        }
        if (n > len)
            n = len;
    }
    *left = n;
    return KW_OK;
}

/* Interrupt handler for every line: the event lines and irq_abort. Returns 1 only if it ended a
 * transfer, reported a round of a ring, or removed a fault. */
static int pl330_isr(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t key, ev, flt, c;
    int n = 0, stuck = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    ev = kw_reg_read32(base + PL330_INTMIS);
    flt = kw_reg_read32(base + PL330_FSRC);
    if (ev != 0u)
        kw_reg_write32(base + PL330_INTCLR, ev);            /* exactly what was read */
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if (((ev | flt) & KW_BIT(c)) == 0u)
            continue;
        if ((flt & KW_BIT(c)) != 0u) {
#if KW_CFG_DRIVER_DEBUG
            d->fault[0] = kw_reg_read32(base + PL330_FTR(c));   /* unknown after the kill */
            d->fault[1] = kw_reg_read32(base + PL330_CPC(c));
#endif
            /* The kill leaves Faulting, and irq_abort drops. One kill that is not confirmed means
             * the debug interface is stuck: do not wait for it again in this run. */
            if (stuck == 0 && pl330_kill(dev, c, NULL) == KW_OK)
                n = 1;
            else
                stuck = 1;
        }
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        n = 1;
        if ((flt & KW_BIT(c)) != 0u) {
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            continue;
        }
        kw_dma_complete(&d->ctlr, c, KW_OK);
#if KW_CFG_DMA_CYCLIC
        /* A ring: the same program again (a callback calls no kw_dma_*(), so the slot is still busy). */
        if ((d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u &&
            (pl330_settle(dev, c) != KW_OK || pl330_go(dev, c) != KW_OK)) {
            d->ctlr.ch[c].flags = 0u;
            kw_dma_complete(&d->ctlr, c, KW_EIO);
        }
#endif
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl330_suspend(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    int r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;

    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        kw_clk_disable(&cfg->res.clk);          /* every thread is Stopped; resume programs INTEN again */
    return r;
}

static void pl330_remove(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    uint32_t c;

    for (c = 0u; c < d->ctlr.nchan; c++)
        (void)pl330_kill(dev, c, NULL);
    kw_reg_write32(cfg->res.base + PL330_INTEN, 0u);
    d->ctlr.nchan = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (d->prog_bus != 0u) {
        kw_dma_unmap(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, d->prog_bus);
        d->prog_bus = 0u;
    }
    kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl330_api = {             /* external name: the generated device object points to it (thin-layers) */
    .start = pl330_start, .stop = pl330_stop, .left = pl330_left,
};

const struct kw_driver kw_drv_pl330 = {
    .isr = pl330_isr, .probe = pl330_hw_init, .remove = pl330_remove, .suspend = pl330_suspend, .resume = pl330_hw_init,
    .api = &pl330_api,
};
```

Program shapes (bytes per part in 3.8; examples with bytes in 6.7):

| Transfer | Program after the four `DMAMOV` |
|---|---|
| memory to memory | [`DMALP lc0 a` `DMALP lc1 256` LD ST `LPEND lc1` `LPEND lc0`] [`DMALP lc0 b` LD ST `LPEND lc0`] [`DMAMOV CCR` (t beats) LD ST]; `a x 256 + b` whole bursts, t = units left over (the lengths are multiples of the width, so there is no byte tail) |
| peripheral, burst 1 | `DMAFLUSHP`; the same loops around `DMAWFP single`, `DMALDPS` / `DMALDS`, `DMASTS` / `DMASTPS` |
| peripheral, burst B > 1 | `DMAFLUSHP`; the loops around `DMAWFP burst`, `DMALDPB` / `DMALDB`, `DMASTB` / `DMASTPB` with CCR length B; tail: `DMALP lc0 t` around the single forms (they move one unit whatever CCR says) |
| ... with `arm,pl330-periph-burst` | burst forms also for B = 1; tail: `DMAMOV CCR` (t beats) and one burst-form body |
| every program ends | `DMAWMB`, `DMASEV chan`, `DMAEND` |

Rules the code keeps, with their source:

- Burst of a memory copy = largest power of two <= 16 with `burst x width <= burst_bytes`. Burst of a peripheral
  transfer = `x->burst`: the class refuses a value that `kw_dma_burst()` would not return (`bursts` = 1, 2, 4, 8, 16
  within `burst_bytes`), so the forms of a program follow the consumer's burst and never the MFIFO share.
  `burst_bytes` = (MFIFO lines / channels of the hardware - 1) x bus bytes, at least one bus word: one burst plus the line a
  destination that is not bus-aligned needs fits a channel's share ([V] rule and the stricter per-channel policy, B 2.2).
  A power of two keeps the driver free of a division.
- Request types (D3:739-740 [V]): `DMAWFP single` is satisfied by any request but consumes only a single one; a burst
  request stays, and every later `DMAWFP single` passes at once. `DMAWFP burst` drops single requests. So single forms
  are right only for a peripheral that raises single requests (burst 1, and tails), burst forms for one that raises
  burst requests; `arm,pl330-periph-burst` says that the peripherals of the SoC raise burst requests only.
- Beat size <= bus width (`KW_EINVAL`); the same size on both sides and unit-aligned addresses (class check), so no
  burst has a short first beat and erratum 735717 does not apply.
- Two counted loop levels, never a forever loop; back-jumps are 2..9 bytes. More than 65,791 whole bursts: `KW_ENOMEM`.
- The program buffer is rewritten only after `pl330_settle()`: the thread is Stopped (it was given `PL330_END_US` to
  execute `DMAEND` after its event) or it has been killed. The buffer is synchronised (`kw_dma_sync_for_device()`,
  which is also the barrier) before DBGCMD. The controller fetches it as privileged instruction reads in the
  channel's security state: the memory must be readable that way (section 10).
- A `DMAGO` that was written but not taken within its poll (`pl330_exec()` = `KW_EBUSY`) may be taken at any later
  time. `pl330_go()` then overwrites byte 0 of the program with `DMAEND` and synchronises it, so that a late start
  ends at once. (own) The start returns `KW_OK` and the bit of the channel in `late` is set: the slot is busy, so channel,
  program, buffers and the reference of the controller stay until a stop finds the debug interface free (`KW_EIO`).
  `pl330_build()` writes byte 0 again for the next transfer, and `pl330_go()` clears the bit.
- The program buffers are mapped as the LAST step of `pl330_hw_init()` that can fail, so a failed probe leaves no
  mapping (driver rules 4 and 9); a resume finds the mapping of the probe and keeps it.
- Debug registers: DBGSTATUS is polled to 0 before DBGINST0, DBGINST1, DBGCMD are written (a write while busy is ignored:
  `KW_ETIMEOUT`, nothing was written) and after (the instruction has been taken; else `KW_EBUSY`: written, still
  pending); the three writes are under the controller lock. Write-only registers are never read. `DMAGO` words:
  channel 0 non-secure `0x00A20000`, channel 2 non-secure `0x02A20000`, channel 2 secure `0x02A00000`; `DMAKILL` channel
  n `0x00010001 + (n << 8)`, manager `0x00010000` (B 2.2).
- Time: one poll has `PL330_POLL_US` = `KW_CFG_DMA_TIMEOUT_US` / 10. A stop has at most 3 polls (debug interface free,
  instruction taken, Stopped). A start has at most 8 and the 8 us of `pl330_settle()`: kill of an old thread (3), `DMAGO`
  (2), and either the kill of a faulted manager (2) or the kill after a late `DMAGO` (3).
- INTEN bits 0 .. n-1 are set at probe and never change, so INTCLR always works and `INTMIS` shows a finished channel
  also when the lines are off (polling). After a kill, and only after Stopped, INTMIS is read and a pending event is
  cleared; that it was pending tells the stop that the program had passed `DMAWMB` and `DMASEV`: the transfer was
  complete.
- Faults: FSRC in the handler (irq_abort is one of its lines; without that line a fault is found when the consumer's
  time-out calls `kw_dma_stop()`, which kills from any state and returns `KW_EIO` because CSRn showed Faulting before
  the kill). A manager fault can only come from the driver's own DMAGO and is handled by `pl330_go()`. A handler run
  tries one kill that is not confirmed and no more; the slot still ends with `KW_EIO`, and the line is masked by the
  driver core when the fault cannot be removed (invariant 10 of 4.1).
- Security: channel state = manager state (CR0 bit 2): `DMAGO` with ns, CCR bits 9 and 23. Events and interfaces the SoC
  marked secure (CR3, CR4) then fault a non-secure channel: reported as `KW_EIO`, not checked at probe.
- Residue (D8): `end - SARn` (memory to peripheral) or `end - DARn`, capped at the length. The registers hold the
  addresses of the transfer before until the thread has executed its moves, so `pl330_left()` reads CPCn first and
  reports the whole length while `CPCn - program < 24` (the four moves). `pl330_stop()` reads CSRn, CPCn and the address
  before the kill and the address again after it: an event that was pending = 0 left; counter inside the moves and the
  address unchanged = the whole length; memory to peripheral and not (waiting for a request, address unchanged) = one
  burst more, taken from the CCR operand of the program. After a kill the address registers keep their values ([S]:
  Linux reads them after its pause = kill) and the counter means nothing; both, and "an instruction below CPCn is
  complete", are in section 10.

Errata by revision (B 6.2) and what the driver does:

| Erratum | Revisions | Driver |
|---|---|---|
| 619517 MFIFO reservation leak | r1p0, r0p0 | `DMAMOV DAR, 0` first, on every revision |
| 735717 corrupt data on channels 1..7 | r1p0 | cannot occur: one beat size, aligned addresses |
| 784573 singles ignored after a kill in `WFP burst` | r1p1 and older | not avoidable by the driver: burst forms are used only when the consumer's burst is above 1 (or the quirk says so), i.e. for peripherals that raise burst requests; noted for consumers |
| 638719, 680017, 716336 lock-up / data loss in loops | r0p0 | r0p0 is refused. A driver for it needs `DMARMB`, `DMAWMB` in memory bodies; the per-channel MFIFO share is used on every revision |
| 723172 kill leaves the thread unusable | r0p0 | refused. Needed: a one-byte `DMAEND` program after every kill, and byte 0 of the real program written again before that program is started once more (a ring) |
| 719340 request before the thread waits | r0p0 | refused. Needed: after `DMAGO` of a peripheral transfer wait for CSRn = 7 before the request of the peripheral is switched on; the bound, and the result when the state is not reached, are open |
| 723164 event lost at INTCLR | r0p0 | refused. Needed: the handler repeats its INTMIS read until it is 0 |
| 658419 CCR reset value | r0p0 | every program writes CCR |
| 490518, 673669, 726945 mixed security | r0p0 | a channel is only ever started in the manager's state |

The r0p0 rows say what a port to that revision has to add; nothing of it is in the driver (D16).

Deliberately not supported: `DMASTZ`, endian swap, `DMAADDH` / `DMAADNH`, events between channels (`DMAWFE`),
peripheral flow control (`DMAWFP periph`, forever loops), AxCACHE bits, non-secure channels under a secure manager,
event allocation, the watchdog register (left at reset: abort on lock-up), scatter lists, more than 65,791 bursts,
revision r0p0.

### 4.4 DMA-250: `drivers/dma/dma250.c`

```c
/* drivers/dma/dma250.c - Arm CoreLink DMA-250, non-secure control frame (a build without TrustZone). */
#include <stddef.h>
#include <stdint.h>
#include "kw/kw_err.h"
#include "kw/device.h"
#include "kw/reg.h"
#include "kw/drv_os.h"
#include "kw/drivers/clock.h"
#include "kw/drivers/dma.h"
#include "kw/dtcfg/dma250.h"
#include "dma250.h"

/* Unit registers: frame DMANSECCTRL at 0x0200, the only control frame of a build without TrustZone. */
#define DMA250_CHINTRSTATUS0    0x0200u /* RO  bit n: an enabled interrupt of channel n is pending */
#define DMA250_STATUS           0x0208u /* W1C bit 20 STAT_CTXERR; 19, 18: never write back (resume / cancel) */
#define DMA250_CTRL             0x020Cu /* RW  31:30 DISMINPWR, bit 0 INTREN_ANYCHINTR */
#define DMA250_CNTXBASE         0x0210u /* RW  context memory base; a write clears every channel */
#define DMA250_CHPTR            0x0214u /* RW  5:0 channel shown in CHCFG */
#define DMA250_CHCFG            0x0218u /* RW  bit 17 CHPRIV */
#define DMA250_STATUSPTR        0x02F0u /* RW  0: STATUSVAL shows the enabled channels */
#define DMA250_STATUSVAL        0x02F4u /* RO */
/* Frame DMAINFO at 0x0F00. */
#define DMA250_BUILDCFG0        0x0FB0u /* RO  18:16 log2 bus bytes, 9:4 channels - 1 */
#define DMA250_BUILDCFG1        0x0FB4u /* RO  8:0 trigger inputs, 0 = none */
#define DMA250_BUILDCFG2        0x0FB8u /* RO  bit 8 HAS_TZ */
#define DMA250_IIDR             0x0FC8u /* RO  31:20 product 0x250, 11:0 implementer 0x43B */
/* Channel frame n at 0x1000 + 0x100 n (n >= 16 is derived, not printed in the TRM: E1). */
#define DMA250_CH(n)            (0x1000u + 0x100u * (n))
#define DMA250_CH_CMD           0x00u
#define DMA250_CH_STATUS        0x04u
#define DMA250_CH_INTREN        0x08u
#define DMA250_CH_CTRL          0x0Cu
#define DMA250_CH_SRCADDR       0x10u
#define DMA250_CH_DESADDR       0x18u
#define DMA250_CH_XSIZE         0x20u   /* 31:16 destination, 15:0 source units; always written equal (E6, E12) */
#define DMA250_CH_SRCTRANSCFG   0x28u
#define DMA250_CH_DESTRANSCFG   0x2Cu
#define DMA250_CH_XADDRINC      0x30u   /* 31:16 destination, 15:0 source increment in units */
#define DMA250_CH_SRCTRIGINCFG  0x4Cu
#define DMA250_CH_DESTRIGINCFG  0x50u
#define DMA250_CH_AUTOCFG       0x74u
#define DMA250_CH_LINKADDR      0x78u
#define DMA250_CH_ERRINFO       0x90u

#define DMA250_IIDR_MASK        0xFFF00FFFu     /* variant and revision are not compared */
#define DMA250_IIDR_VALUE       0x2500043Bu
#define DMA250_HAS_TZ           KW_BIT(8)
#define DMA250_STAT_CTXERR      KW_BIT(20)
#define DMA250_CTRL_INIT        (0x80000000u | KW_BIT(0))   /* DISMINPWR = on (registers are never lost), ANYCHINTR */
#define DMA250_CHCFG_CHPRIV     KW_BIT(17)

#define DMA250_CMD_ENABLE       KW_BIT(0)       /* W1S; reads 1 while the command runs, waits or is paused */
#define DMA250_CMD_STOP         KW_BIT(3)       /* W1S; ignored when the channel is not enabled */
#define DMA250_STAT_DONE        KW_BIT(16)
#define DMA250_STAT_ERR         KW_BIT(17)
#define DMA250_STAT_ALL         0x000F0000u     /* DONE, ERR, DISABLED, STOPPED: W1C */
#define DMA250_INT_DONE_ERR     0x00000003u     /* CH_INTREN: done, error */

#define DMA250_CTRL_COPY        (1u << 9)       /* XTYPE = copy */
#define DMA250_CTRL_DONE_END    (1u << 21)      /* DONETYPE: at the end of the command */
#define DMA250_CTRL_DONE_CYCLE  (3u << 21)      /* DONETYPE: at every auto-restart cycle */
#define DMA250_CTRL_RELOAD_ALL  (7u << 18)      /* REGRELOADTYPE: both addresses and the sizes */
#define DMA250_CTRL_SRCTRIG     KW_BIT(25)      /* use the source trigger input */
#define DMA250_CTRL_DESTRIG     KW_BIT(26)      /* use the destination trigger input */
/* CH_*TRANSCFG. An address that advances: bursts up to 16, privileged, non-secure, Normal non-cacheable.
 * An address that stays (a peripheral register, or memory with a FIXED flag): one access per unit,
 * privileged, non-secure, Device; with a zero increment anything else is not defined (U4). */
#define DMA250_TRANSCFG_MEM     0x000F0C44u
#define DMA250_TRANSCFG_DEV     0x00000C00u
#define DMA250_TRIG_HW_DMAC     0x00000A00u     /* hardware trigger, DMAC flow control, block of 1 unit */
#define DMA250_AUTO_FOREVER     KW_BIT(16)

/* Units of one command: below the 16-bit limit and a multiple of every block size up to 256. */
#define DMA250_CHUNK            65280u
/* Time-out of one poll: a stop has one, the handler at most two per channel. */
#define DMA250_POLL_US          (KW_CFG_DMA_TIMEOUT_US / 2u)

/* Abort a channel and clear its flags. STOPCMD is ignored by an idle channel; "finished" is
 * ENABLECMD = 0 and nothing else (STAT_STOPPED is not raised when the command had just ended).
 * KW_OK; KW_EIO: stopped, and STAT_ERR was pending; KW_ETIMEOUT. */
static int dma250_halt(uintptr_t base, uint32_t chan)
{
    uintptr_t ch = base + DMA250_CH(chan);
    int r;

    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_STOP);
    r = kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US);
    if (r == KW_OK && (kw_reg_read32(ch + DMA250_CH_STATUS) & DMA250_STAT_ERR) != 0u)
        r = KW_EIO;
    kw_reg_write32(ch + DMA250_CH_STATUS, DMA250_STAT_ALL);
    return r;
}

int dma250_hw_init(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t b0, nch, en, n;
    int r;

    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    r = KW_ENODEV;
    if ((kw_reg_read32(base + DMA250_IIDR) & DMA250_IIDR_MASK) != DMA250_IIDR_VALUE)
        goto fail;
    r = KW_ENOTSUP;
    if ((kw_reg_read32(base + DMA250_BUILDCFG2) & DMA250_HAS_TZ) != 0u)
        goto fail;                              /* a TrustZone build needs a secure-side set-up first */
    b0 = kw_reg_read32(base + DMA250_BUILDCFG0);
    nch = ((b0 >> 4) & 0x3Fu) + 1u;
    r = KW_ENODEV;
    if (nch > 32u)
        goto fail;
    d->bus_log2 = (uint8_t)((b0 >> 16) & 7u);
    d->has_trig = (uint8_t)((kw_reg_read32(base + DMA250_BUILDCFG1) & 0x1FFu) != 0u);

    /* Stop what an earlier image, or a boot_en tie-off, left running: the context memory must not
     * be initialised under an active channel. An enabled channel has a valid context by definition. */
    kw_reg_write32(base + DMA250_STATUSPTR, 0u);
    en = kw_reg_read32(base + DMA250_STATUSVAL);
    r = KW_EIO;
    for (n = 0u; n < nch; n++)
        if ((en & KW_BIT(n)) != 0u && dma250_halt(base, n) == KW_ETIMEOUT)
            goto fail;
    if (cfg->ctx_base != 0u) {
        r = KW_EINVAL;
        if (cfg->ctx_size < 64u * nch)
            goto fail;                          /* 64 bytes of context per channel of the hardware */
        kw_reg_write32(base + DMA250_CNTXBASE, (uint32_t)cfg->ctx_base);
    }
    if (nch > KW_CFG_DMA_CHANNELS)
        nch = KW_CFG_DMA_CHANNELS;
    for (n = 0u; n < nch; n++) {
        kw_reg_write32(base + DMA250_CHPTR, n);
        kw_reg_write32(base + DMA250_CHCFG, DMA250_CHCFG_CHPRIV);  /* frame and transfers privileged */
        kw_reg_write32(base + DMA250_CH(n) + DMA250_CH_STATUS, DMA250_STAT_ALL);
    }
    kw_reg_write32(base + DMA250_CTRL, DMA250_CTRL_INIT);
    /* One unit per request; blocks of 1, 2, 4 .. 128 units only when the node vouches for BLKSIZE. */
    d->ctlr.bursts = (uint8_t)((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u ? 0xFFu : 0x01u);
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)nch;
    return KW_OK;
fail:
    kw_clk_disable(&cfg->res.clk);
    return r;
}

/* Start the next command of a transfer: units = what is left of it, in units. */
static void dma250_command(const struct kw_device *dev, uint32_t chan, uint32_t units, uint32_t wl)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    uint32_t n = units < DMA250_CHUNK ? units : DMA250_CHUNK;

    d->left[chan] = (units - n) << wl;
    kw_reg_write32(ch + DMA250_CH_XSIZE, n * 0x00010001u);
    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE);
}

static int dma250_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    uint32_t prio = d->ctlr.ch[chan].req;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_END;
    uint32_t trig = DMA250_TRIG_HW_DMAC;
    uint32_t autocfg = 0u, b;

    if (wl > d->bus_log2 || prio > 15u)
        return KW_EINVAL;
    if (x->dir != KW_DMA_MEM_TO_MEM && d->has_trig == 0u)
        return KW_ENOTSUP;
    if ((kw_reg_read32(ch + DMA250_CH_CMD) & DMA250_CMD_ENABLE) != 0u)
        return KW_EBUSY;
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        if ((x->len >> wl) > DMA250_CHUNK)
            return KW_EINVAL;                   /* a ring is one command */
        ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_CYCLE | DMA250_CTRL_RELOAD_ALL;
        autocfg = DMA250_AUTO_FOREVER;
    }
#endif
    if ((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u) {
        for (b = 1u; b * 2u <= x->burst; b *= 2u)
            ;
        trig |= (b - 1u) << 16;                 /* BLKSIZE = units - 1: the notes' reading, unconfirmed (U15) */
    }

    /* Every register the command depends on: nothing is trusted to hold a reset value (U1, U18). */
    if (x->dir == KW_DMA_DEV_TO_MEM) {
        ctrl |= DMA250_CTRL_SRCTRIG;
        kw_reg_write32(ch + DMA250_CH_SRCTRIGINCFG, trig);
    } else if (x->dir == KW_DMA_MEM_TO_DEV) {
        ctrl |= DMA250_CTRL_DESTRIG;
        kw_reg_write32(ch + DMA250_CH_DESTRIGINCFG, trig);
    }
    kw_reg_write32(ch + DMA250_CH_CTRL, ctrl);
    kw_reg_write32(ch + DMA250_CH_SRCADDR, x->src);
    kw_reg_write32(ch + DMA250_CH_DESADDR, x->dst);
    kw_reg_write32(ch + DMA250_CH_XADDRINC, (dinc << 16) | sinc);
    kw_reg_write32(ch + DMA250_CH_SRCTRANSCFG, sinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_DESTRANSCFG, dinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_AUTOCFG, autocfg);
    kw_reg_write32(ch + DMA250_CH_LINKADDR, 0u);
    kw_reg_write32(ch + DMA250_CH_INTREN, DMA250_INT_DONE_ERR);     /* before ENABLECMD (E5) */
    dma250_command(dev, chan, x->len >> wl, wl);
    return KW_OK;
}

static uint32_t dma250_left(const struct kw_device *dev, uint32_t chan);

static int dma250_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    const struct dma250_cfg *cfg = dev->cfg;
    int r = dma250_halt(cfg->res.base, chan);

    if (r == KW_OK)
        *left = dma250_left(dev, chan);
    return r;
}

/* Bytes left = units the command has not written + what follows the command. */
static uint32_t dma250_left(const struct kw_device *dev, uint32_t chan)
{
    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);

    return ((kw_reg_read32(ch + DMA250_CH_XSIZE) >> 16) << (kw_reg_read32(ch + DMA250_CH_CTRL) & 7u)) + d->left[chan];
}

/* Interrupt handler for every line: the channel lines or the combined line. Returns 1 only if it
 * ended a transfer, reported a round of a ring, or started the next command of a transfer. */
static int dma250_isr(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, pend, ctx, s, c, wl;
    int n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    pend = kw_reg_read32(base + DMA250_CHINTRSTATUS0);
    /* A context-memory error: while this flag is set the controller sends EVERY channel a stop
     * request, also one that is enabled later, and a channel that is stopped that way raises none of
     * the interrupts enabled here (E3, E4). So clear the flag first, then end every transfer that
     * runs: none of them will report by itself, and their context is not to be trusted. */
    ctx = kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR;
    if (ctx != 0u)
        kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if ((pend & KW_BIT(c)) == 0u && ctx == 0u)
            continue;
        ch = base + DMA250_CH(c);
        s = kw_reg_read32(ch + DMA250_CH_STATUS) & DMA250_STAT_ALL;
#if KW_CFG_DRIVER_DEBUG
        if ((s & DMA250_STAT_ERR) != 0u)
            d->errinfo = kw_reg_read32(ch + DMA250_CH_ERRINFO);     /* cleared together with STAT_ERR */
#endif
        kw_reg_write32(ch + DMA250_CH_STATUS, s);           /* exactly what was read */
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        if (ctx != 0u || (s & DMA250_STAT_ERR) != 0u) {     /* with or without DONE, STOPPED, DISABLED (U3, U16) */
            (void)dma250_halt(base, c);                     /* whatever the error left enabled */
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            n = 1;
        } else if ((s & DMA250_STAT_DONE) != 0u) {
            n = 1;
            if (d->left[c] == 0u) {
                kw_dma_complete(&d->ctlr, c, KW_OK);        /* a ring stays busy: the hardware has restarted */
            } else if (kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US) != KW_OK) {
                (void)dma250_halt(base, c);                 /* DONE, but the command does not end (U3) */
                kw_dma_complete(&d->ctlr, c, KW_EIO);
            } else {                                        /* next command; the address registers point behind the last */
                wl = kw_reg_read32(ch + DMA250_CH_CTRL) & 7u;
                dma250_command(dev, c, d->left[c] >> wl, wl);
            }
        }
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int dma250_suspend(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    int r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;

    if (r == KW_OK)
        kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);    /* no interrupt; the unit may power down */
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        kw_clk_disable(&cfg->res.clk);
    return r;
}

static void dma250_remove(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    uint32_t c;

    for (c = 0u; c < d->ctlr.nchan; c++)
        (void)dma250_halt(cfg->res.base, c);
    kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);
    d->ctlr.nchan = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops dma250_api = {             /* external name: the generated device object points to it (thin-layers) */
    .start = dma250_start, .stop = dma250_stop, .left = dma250_left,
};

const struct kw_driver kw_drv_dma250 = {
    .isr = dma250_isr, .probe = dma250_hw_init, .remove = dma250_remove, .suspend = dma250_suspend, .resume = dma250_hw_init,
    .api = &dma250_api,
};
```

Register values that tests compare (B 2.3): 32-bit copy of 16 units on channel 1, priority 0: `CH_CTRL 0x00200202`,
`CH_SRCADDR`, `CH_DESADDR`, `CH_XADDRINC 0x00010001`, both `CH_*TRANSCFG 0x000F0C44`, `CH_AUTOCFG 0`, `CH_LINKADDR 0`,
`CH_INTREN 0x3`, `CH_XSIZE 0x00100010`, `CH_CMD 0x1` (last). Bytes from a peripheral: `CH_SRCTRIGINCFG 0x00000A00`,
`CH_CTRL 0x02200200`, `CH_XADDRINC 0x00010000`, `CH_SRCTRANSCFG 0x00000C00`. Bytes to a peripheral: `CH_DESTRIGINCFG
0x00000A00`, `CH_CTRL 0x04200200`, `CH_XADDRINC 0x00000001`, `CH_DESTRANSCFG 0x00000C00`. A copy with
`KW_DMA_F_DST_FIXED`: `CH_XADDRINC 0x00000001` and `CH_DESTRANSCFG 0x00000C00` (a fixed address is never given burst
attributes).

Virtual and physical channels: software sees the virtual channels only; the 1, 2 or 4 physical channels and the one
FIFO are shared by priority (`CH_CTRL.CHPRIO` = cell 1 of the reference). A low-priority channel may wait as long as a
higher one runs: consumers' time-outs must allow for it. `CH_CTRL` bit 8 (lock to a physical channel) stays 0.

What the build-configuration registers tell the driver: `DMA_BUILDCFG0` the number of channels (frames beyond it are
never touched) and the widest unit; `DMA_BUILDCFG1` whether trigger inputs exist; `DMA_BUILDCFG2` bit 8 TrustZone
(refused). The number of physical channels, the FIFO depth and the context tie-offs are not readable or not needed.

Every ERRATA? (E) and UNKNOWN (U) of the notes (B 6.3) and what the driver does about it:

| Note | Driver |
|---|---|
| E1 frames of channels 16..31 are derived | computed as 0x1000 + 0x100 n for every n; reached only when a board sets more than 16 slots; proven on the model only |
| E2 position of CTXERR in CH_ERRINFO | CH_ERRINFO is not decoded: any STAT_ERR ends the transfer with `KW_EIO` (kept for people with `KW_CFG_DRIVER_DEBUG`) |
| E3, E4 unit STATUS bit 20 and its interrupt | read at the start of every handler run and, when 1, cleared BEFORE any channel is touched (while it is set the controller stops every channel, also one enabled later); then every busy channel is stopped and ends with `KW_EIO`, because a channel stopped for this reason raises only STAT_STOPPED, which is no enabled interrupt, and its context is not to be trusted. The unit's context-error interrupt enable stays 0: the channel that was hit raises its own error interrupt (and the position of the enable is U19) |
| E5 CH_INTREN locked while enabled | written before ENABLECMD at every start, never later |
| E6, E12 the two halves of CH_XSIZE | always `n x 0x00010001` |
| E7 SIGNALPTR values | not used |
| E8 reserved bits | every value written consists of documented fields; the model holds the writable masks (B 7.3) |
| E9 CH_IIDR | identification by the unit IIDR only |
| E10 HAS_VCH | not read |
| E11, E15 editorial slips of the TRM | nothing to do: the corrected reading of the notes is used |
| E13 write strobes | 32-bit accesses only |
| E14 privilege | CHCFG.CHPRIV = 1 and TRANSCFG bit 11 = 1 on both sides: right under either reading |
| U1 values after CLEARCMD, CNTXBASE, CHPRIV | CLEARCMD is never used; every start writes all registers the command depends on |
| U2 FIFO content on STOP | counted as not written (destination half of CH_XSIZE); the manual calls the read-back of a stopped channel an approximation, and the driver passes it on as it is (D8, section 10) |
| U3 DONE with auto-restart, DONE with DISABLED | the handler accepts any combination; before the next command it waits for ENABLECMD = 0; rings are an option and marked unverified |
| U4 attributes to HPROT, burst shapes, zero increment | an address that advances: Normal non-cacheable (0x44), bursts up to 16; an address that stays (a peripheral register, or memory with a FIXED flag): Device (0x00), burst 1: one access per unit. AHB has no fixed-address burst and the DMAC's behaviour with a zero increment is not described |
| U5 CNTXBASE alignment, write while active | address and size are the SoC's devicetree data; written with no channel enabled, once per bring-up |
| U6, U7 context layout, descriptor byte order | the context is never read; no descriptors |
| U8 trigger registers without triggers | not written for memory to memory; a peripheral transfer is `KW_ENOTSUP` |
| U9 interrupt when an enable is set late | enables never change while a command runs |
| U10 STOP racing completion | "finished" = ENABLECMD = 0 only; all four flags cleared afterwards under the lock; no pause |
| U11 APB wait states | nothing to do: an access simply takes longer, with the lock held (section 10) |
| U12 .. U14 no public driver, no silicon | host model only |
| U15 BLKSIZE encoding | field 0 (one unit, the only backed value) unless `kw,trigger-blocks` |
| U16 STOPPED together with errors | any flag set that contains STAT_ERR is an error |
| U17, U18 privilege without PRIVATTR, registers before the context is valid | CHPRIV at bring-up after CNTXBASE; nothing is read before it is written, except CH_CMD of channels that STATUSVAL shows enabled |
| U19 position of INTR_CTXERR | neither enabled nor read |
| U20 software trigger written with a command | no software triggers |
| U21 triggers on both sides | never: at most one side has a trigger |

Deliberately not supported: TrustZone builds and the secure frames, command links and descriptors, software triggers,
trigger outputs, GPO, pause / resume, DISABLECMD, CLEARCMD, the all-channel stop / pause, peripheral flow control,
trigger blocks above one unit without the flag, flushing a pending trigger through SIGNALPTR / SIGNALVAL, power states
other than "on" while the driver is bound.

### 4.5 How a consumer uses the class (pattern for the host and bus drivers)

The outcome of a transfer has ONE source: `kw_dma_stop()` after the wait. If the callback has run, the channel is idle
and the stop returns what the callback was told; if not, the stop ends the transfer and says how much was missing. The
callback only wakes. (The first version of this pattern stored the status in the callback and never read it, took
`left` from a stop whose result it threw away, and unmapped a buffer that the controller still owned.)

```c
/* Probe, after kw_dma_request(): the threshold of the peripheral follows the controller. */
d->dma_burst = (uint8_t)kw_dma_burst(cfg->dma, 4u, XXX_FIFO_DEPTH / 2u);
<peripheral: program its DMA request threshold to d->dma_burst units>

/* Thread, the consumer's device mutex held. */
if (cfg->dma == NULL || d->dma_dead != 0u || kw_dma_map(buf, len, KW_DMA_FROM_DEVICE, &bus) != KW_OK)
    return xxx_read_pio(dev, buf, len);         /* no controller, one that has failed, or a buffer DMA may not take */
kw_drv_wait_prepare(&d->wait, dev);
x = (struct kw_dma_xfer){ .src = (uint32_t)cfg->res.base + XXX_DATA, .dst = bus, .len = len,
                          .dir = KW_DMA_DEV_TO_MEM, .width = 4, .burst = d->dma_burst };
r = kw_dma_start(cfg->dma, cfg->dma_chan, &x);
if (r == KW_OK) {
    <peripheral: switch its DMA request on>     /* after the start */
    r = kw_drv_wait(&d->wait, dev, xxx_service, timeout_us);
    key = kw_drv_spin_lock(&d->irq_lock);
    <peripheral: switch its DMA request off, clear its causes>      /* driver rule 7; harmless after a completion */
    kw_drv_spin_unlock(&d->irq_lock, key);
    left = len;                                 /* stays if the stop does not return KW_OK */
    s = kw_dma_stop(cfg->dma, cfg->dma_chan, &left);    /* NOT under irq_lock; no callback after this */
    if (s == KW_ETIMEOUT) {                     /* (own) the request is off and stays off: buf goes back below, */
        d->dma_dead = 1u;                       /* this device uses no DMA any more, the caller gets an error */
        (void)kw_dma_release(cfg->dma, cfg->dma_chan);      /* no callback of the channel comes any more; not again in remove() */
        r = KW_EIO;
    } else if (s != KW_OK)
        r = s;                                  /* KW_EIO: the callback was told so, or the error was still pending */
    else if (left == 0u)
        r = KW_OK;                              /* complete, whatever the wait said: by callback, or found by the stop */
    else if (r == KW_OK)
        r = d->dev_status;                      /* woken by xxx_isr() for a reason of the peripheral, which it recorded */
    /* else: r is the time-out of the wait, and len - left bytes are in buf */
}
kw_dma_unmap(buf, len, KW_DMA_FROM_DEVICE, bus);

/* Callback: the controller's lock is held. The status is not kept: kw_dma_stop() returns it. */
static void xxx_dma_done(void *arg, int status)
{
    const struct kw_device *dev = arg;
    struct xxx_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);  /* order: controller lock, then this one */

    (void)status;
    kw_drv_wake(&d->wait);
    kw_drv_spin_unlock(&d->irq_lock, key);
}

/* What kw_drv_wait() polls when it cannot block (boot, probe). */
static int xxx_service(const struct kw_device *dev)
{
    const struct xxx_cfg *cfg = dev->cfg;
    int n = kw_dma_poll(cfg->dma);              /* before the own lock is taken */

    return xxx_isr(dev) | n;
}
```
The outcomes, as the tests C18, C19 and S2 of 6.6 check them:

| After the wait | `kw_dma_stop()` returns | Result of the operation | Buffer |
|---|---|---|---|
| the callback was told `KW_OK` | `KW_OK`, left 0 | `KW_OK` | unmapped |
| the callback was told `KW_EIO`, or an error is pending in the hardware | `KW_EIO` | `KW_EIO` | unmapped |
| time-out; the transfer had finished in the hardware | `KW_OK`, left 0, no callback | `KW_OK` | unmapped |
| time-out; the transfer was running | `KW_OK`, left > 0 | `KW_ETIMEOUT`, `len - left` bytes valid | unmapped |
| time-out; the hardware does not stop | `KW_ETIMEOUT` | `KW_EIO`, no DMA for this device any more | unmapped: fence (own) |

(own) The last row: with the request of the peripheral switched off for good the controller gets nothing more, and it has had
the time of the stop to write what it had loaded. A memory-to-memory transfer has no such fence: its buffers stay mapped, and a
consumer that copies into buffers it does not own takes them from a pool of its own.

Probe of the consumer: `kw_dma_request(cfg->dma, cfg->dma_chan, cfg->dma_req, xxx_dma_done, (void *)dev)`, then
`kw_dma_burst()` as above. A refusal of the request (`KW_EINVAL`: the channel does not exist on this chip or is at or
above `KW_CFG_DMA_CHANNELS`; `KW_EBUSY`: another consumer names it; `KW_ENODEV`: the controller has failed) is an error
of the description, and the consumer's probe returns it: the device fails where a test and the bring-up see it,
instead of running without DMA for ever. A board that wants the consumer without DMA deletes its `dmas`
(`cfg->dma == NULL`). `remove()`: `kw_dma_release()`. Code that runs before the scheduler, without a callback:
`kw_dma_request(dev, chan, req, NULL, NULL)`, `kw_dma_start()`, `kw_dma_wait(dev, chan, timeout_us)`.

## 5. Configuration

Block for `include/kw/kw_config.h` under the banner `/* ==== dma ==== */` (format of FD 2). No feature is on by default;
"cost" = code on Cortex-M0 / M3 from section 7.

```c
/* ==== dma ==== */

/* @kwopt KW_CFG_DMA_CHANNELS int 1..32
 * Channel slots that a DMA controller driver keeps: channels 0 .. N-1 of a controller can be
 * claimed, a higher channel number is refused with KW_EINVAL. Set it to the highest channel
 * number in use + 1 (a PL080 that copies memory on channel 7 needs 8). The value is part of
 * the key that a loadable DMA controller driver imports (3.6; thin-layers).
 * RAM per controller: 8 + 12 N, plus per slot (at most 8 for PL080 and DMA-330): PL080 2 (only
 * with list items), DMA-250 4, DMA-330 68. N = 8: PL080 104, DMA-250 140, DMA-330 656.
 * N = 2: 32, 44, 176.
 */
#ifndef KW_CFG_DMA_CHANNELS
#define KW_CFG_DMA_CHANNELS 8
#endif

/* @kwopt KW_CFG_DMA_TIMEOUT_US int 80..100000
 * Longest busy-wait, in microseconds, of ONE call of kw_dma_start() or kw_dma_stop() for the
 * controller to confirm a stop or to take a debug instruction: all polls of the call together
 * (DMA-330: a tenth of the value per poll; DMA-250: half; PL080: one poll). An interrupt handler
 * waits at most as long per channel that needs it. The wait runs with the controller's lock held
 * and interrupts masked, and only while the hardware does not answer; hardware that works
 * answers within bus cycles. 500 cannot lose a tick of 1 kHz. Arm gives no value.
 * Cost: none.
 */
#ifndef KW_CFG_DMA_TIMEOUT_US
#define KW_CFG_DMA_TIMEOUT_US 500
#endif

/* @kwopt KW_CFG_DMA_CYCLIC bool
 * 1: KW_DMA_F_CYCLIC (rings: the transfer restarts at its first address until it is stopped; the
 * callback reports one or more finished rounds).
 * PL080: needs list items, one per block of the ring. DMA-330: restarted by the interrupt
 * handler. DMA-250: auto-restart, at most 65,280 units; unverified (DONE timing, U3).
 * Cost when 1: class 22 / 28, PL080 154 / 178 (54 / 32 without list items), DMA-330 68 / 66,
 * DMA-250 44 / 20. 0: the flag is answered with KW_ENOTSUP, 0 bytes.
 */
#ifndef KW_CFG_DMA_CYCLIC
#define KW_CFG_DMA_CYCLIC 0
#endif

/* @kwopt KW_CFG_PL080_LLI int 0..16
 * PL080 / PL081: linked list items per controller, shared by its channels. A transfer has one
 * block of at most 4,095 units per item + 1 (with more than one block, each is rounded down to
 * a multiple of the burst); with 0 a longer transfer is refused with KW_ENOMEM. 64 KiB in
 * 32-bit units needs 4.
 * Cost when n > 0: code 358 / 326; RAM 16 n + 6 + 2 per slot, rounded up to the DMA alignment
 * (n = 4, 8 slots: 88). 0: 0 bytes.
 */
#ifndef KW_CFG_PL080_LLI
#define KW_CFG_PL080_LLI 0
#endif
```
Used, not owned: `KW_CFG_DRIVER_DEBUG` (driver core, default 0): DMA-330 keeps FTRn / CPCn (+44 / +36 code, 8 B RAM),
DMA-250 keeps CH_ERRINFO (+28 / +14, 4 B RAM). `KW_CFG_DMA_CACHE_LINE` (driver core): alignment of the PL080 pool and
of the DMA-330 programs. `KW_CFG_MODULES`, `KW_CFG_DRIVER_MODULES`: export lines, `kw_dma_purge()` and registration (thin-layers). A firmware
without the driver model (`KW_CFG_DRIVER_MODEL=0`) has no devices and compiles no source of this area.
Where they are set: a SoC sets `KW_CFG_DMA_CHANNELS` and `KW_CFG_PL080_LLI` in `KW_SOC_CONFIG` (they describe its
controller and its consumers); a board or an image may override (FD 2). There is no option for a revision of an IP:
revisions are read from the hardware.

## 6. Test plan

### 6.1 Common pieces

**Request lines** (64 levels per bus, FD 12). A controller model gets the number of its first line in a `param[]`;
request r uses two levels: `first + 2 r` = "a whole burst (block) can be served", `first + 2 r + 1` = "one unit can be
served". DMA-250: channel n, source = `first + 4 n` / `+ 1`, destination = `first + 4 n + 2` / `+ 3`; the 64 levels are
enough for 16 channels, so the model wires trigger inputs for channels 0 .. `param[8]` - 1 only (at most 16): a
peripheral transfer on a channel above is an error of the test, memory transfers use every channel. A test may drive
any line itself with `kw_sim_req_set()`. A PL080 and a DMA-250 look at the levels; a DMA-330 takes requests from them
by a handshake (6.3).

**`dmadev_model`**: a peripheral with one data register. `cfg.param[0]` unit bytes (1, 2, 4), `[1]` FIFO depth in
units, `[2]` burst threshold, `[3]` line pair for receive requests, `[4]` line pair for transmit requests. Register
0x00 DATA: a read pops the receive FIFO, a write pushes the transmit FIFO. Violations: an access of another width or
offset, a read of an empty FIFO, a write to a full one (the controller moved data without a request: an UNPACED access,
counted by itself and allowed by no test but the negative control of 6.5). Levels are
recomputed after every access and feed: receive burst = fill >= threshold, receive single = fill >= 1; transmit burst =
free >= threshold, transmit single = free >= 1. Test calls: `dmadev_feed(model, data, units)`,
`dmadev_drain(model, buf, max_units)`, `dmadev_requests(model, rx_on, tx_on)`, `dmadev_singles(model, on)` (a peripheral
without single requests), `dmadev_count(model, what)`.

**`ram_model`**: a region backed by an array (`param[0]` fill byte); counts the bytes written. It stands at the
DMA-250 `"context"` address and, in fetch tests, proves that nothing but a live mapping is read as list or program.

**`dma_bench.h`**: what each `bench_<controller>.c` gives the common suite:
```c
struct dma_bench_caps {
    uint32_t nchan;             /* channels the model is built with */
    uint32_t max_units;         /* longest transfer in units at burst 1 in this configuration, 0 = no limit */
    uint16_t burst_bytes;       /* what the driver must report for this build: bytes per burst, 0xFFFF = no limit */
    uint8_t  bursts;            /* likewise: bit of value b set = a peripheral burst of b units exists */
    uint8_t  max_width;         /* 4 or 8 */
    uint8_t  mem_chan, dev_chan, dev_req;   /* as the test consumer's node names them */
    uint8_t  lost_on_stop;      /* units that may be lost when a device-to-memory transfer is stopped */
    uint8_t  over_on_stop;      /* units a stopped memory-to-device transfer may have written beyond len - left */
};
extern struct dma_bench_caps dma_bench_caps;    /* of the hardware build that dma_bench_reset() set up last */
void dma_bench_extra(void);                 /* the cases of test_<controller>.c; called by main() of dma_suite.c */
void dma_bench_hold(int on);                /* 1: the controller's interrupt lines are not delivered (handler held back) */
void dma_bench_reset(uint32_t variant);     /* kw_sim_bus_reset(), map the models at the KW_DT_* addresses, probe;
                                             * variant: 0 normal, else a derived hardware build of that bench */
void dma_bench_step(uint32_t units);        /* the model may move at most this many units in total, then waits */
void dma_bench_run(void);                   /* advance virtual time until the model has no work */
void dma_bench_fail(uint32_t bus, uint32_t len);    /* data accesses in this range answer with a bus error */
void dma_bench_stuck(int on);               /* 1: the hardware never confirms a stop */
uint32_t dma_bench_written(void);           /* bytes written to the destination since the last start */
```

### 6.2 PL080 model (`tests/models/pl080_model.c`; register behaviour of B 2.1 and B 7.1)

- Wiring: `irq[0]` combined line, `irq[1]` terminal count, `irq[2]` error (0 = not wired); `param[0]` 0x80 or 0x81,
  `param[1]` first request line, `param[2]` PeriphID2 (0 -> 0x14).
- State: per channel SrcAddr, DestAddr, LLI, Control, Configuration, units left, FIFO fill (0..4 units), enabled,
  ticks until the enabled bit drops; raw_tc, raw_err, DMACConfiguration, Sync; the content a channel register had before
  its last write (erratum 756021).
- Registers: status registers computed from raw bits and the channel's ITC / IE, the two raw status registers (0x014,
  0x018) from the raw bits alone; clears are write-1; Control reads the
  units left in bits 11:0; Configuration bit 17 reads FIFO != 0; PeriphID / PCellID as the variant; a PL081 has two
  channel blocks and status bits 1:0.
- Start (Configuration write with E 0 -> 1) checks, each a violation: controller off, widths above 32 bit, address not
  unit-aligned, reserved bits, flow code above 2, Halt / Lock, burst or width fields differing between the sides
  (this driver never does), PL081 master bits. Count 0 with flow 0..2: no violation, the channel hangs (rule R12).
- Tick, per enabled channel, at most `STEP` units: flow 0 moves units; flow 1 fills the FIFO from memory at once and
  writes min(burst, owed) units while the destination's burst level is up; flow 2 moves a burst while the source's burst
  level is up and a whole burst is owed, one unit on the single level when less is owed. Memory through
  `env->mem_read / mem_write`, the peripheral through `env->master_read / master_write` with the unit width. A list item
  is fetched with `mem_read` (16 bytes at LLI & ~3): an item that was not synchronised reads as its old shadow.
- End of block: terminal-count pulse counted per request line; raw_tc if the I bit (or the knob); then, `TC_LEAD` register
  accesses later (0 = in the same step), the next item is loaded in the order src, dst, lli, control, or enabled := 0:
  the TRM gives this order and no time between the steps. Bus error (`mem_read` = -1 or the fault range): raw_err, FIFO
  dropped, enabled := 0.
- Lines: `irq_set()` after every access and tick: combined = DMACIntStatus != 0, the others their status register.
- Violations besides the checks: write to a channel register while enabled (except Configuration with E = 0), write of E =
  1 to an enabled channel (counted: erratum 756020), controller switched off with a channel enabled, software request
  registers written, test registers or reserved offsets touched, an access that is not 32 bits wide.
- Knobs (`pl080_model_set(model, knob, value)`): `STEP`; `DISABLE_DELAY` (ticks an abort takes, ~0 = never); `TC_LEAD`
  (register accesses between the terminal count of the last block and the enabled bit dropping); `ERRATUM_756021` (a read
  of a global register that directly follows a write to a channel register returns the true value OR the content that
  channel register had BEFORE the write: after the abort write of 0 this corrupts the first poll of `DMACEnbldChns`
  with the old Configuration); `TC_EVERY_BLOCK`; `FAIL_ADDR` / `FAIL_LEN`; `SREQ_EARLY` (erratum 313733: single requests
  served while bursts are owed).
  Counters (`pl080_model_get()`): terminal-count pulses, 756020 writes, corrupted reads, units written, FIFO fill.

### 6.3 DMA-330 model (`tests/models/pl330_model.c`; B 2.2 and B 7.2)

- Wiring: `irq[0]` line of event 0 (event n = `irq[0] + n`; `param[5]` = 1: all events on `irq[0]`), `irq[1]`
  irq_abort (0 = not wired); `param[0]` CR0, `[1]` CRD, `[2]` revision 0..3, `[3]` first request line.
- State: manager and channel threads (state, pc, ns, SAR, DAR, CCR, lc0, lc1, request type, fault type, bytes in the
  MFIFO); INTEN, pending events; DBGINST0 / 1, busy count; per interface one request (none, single, burst), "waiting
  for acknowledge" and "flush pending".
- Registers of B 2.2; write-only registers read = violation; reserved offsets = violation.
- DBGCMD: decodes DBGINST0 / 1; accepts DMAGO (manager), DMAKILL (manager or channel); anything else = manager fault
  `dbg_instr`. DBGSTATUS reads 1 for `DBG_BUSY_READS` reads, then the instruction takes effect.
- **Interpreter**, per tick at most `STEP` instructions per thread: fetches bytes with `env->mem_read` from the DMA window
  (only a live, synchronised mapping holds the program); executes every instruction of B 2.2's table; `DMALDP` /
  `DMASTP` are matched before the `DMALPEND` pattern. Faults (thread -> Faulting completing -> Faulting, FSRC bit,
  irq_abort level): undefined opcode, operand out of range, beat above the bus, load above the MFIFO, store without
  data, non-secure channel with secure CCR bits, event or interface above CR0, data access with a bus error
  (`data_read_err` / `data_write_err`), `DMAKILL` or `DMAGO` inside a program.
- **Peripheral requests** are a handshake, not levels (D3:730-751 [V], B 7.2). Before the threads run in a tick, an
  interface with no request, no acknowledge outstanding and no flush pending takes a request from the two levels of its
  line pair: burst if the burst level is up, else single if the single level is up. `DMAWFP single` waits for any
  request: a single one is consumed (the interface then waits for its acknowledge), a burst request STAYS. `DMAWFP
  burst` waits for a burst request and drops single ones. `DMALDPx` / `DMASTPx` run only for the request type they are
  written for (else they are NOPs), access the peripheral with `master_read / write` in beats of the CCR size (the S
  forms: one beat) and send the acknowledge, which removes a request of that type: only then does the interface take
  the next one. `DMAFLUSHP` removes the request and sets "flush pending", which the next tick clears unless
  `NO_FLUSH_ACK`; while it is set no request is taken. A program that waits with the single form for a peripheral that
  raises burst requests is therefore not paced after its first wait, and `dmadev_model` reports the reads of an empty
  FIFO. (The first version let `DMAWFP` look at the levels, which made exactly this fault invisible.)
- Events and the end of a program:
  `DMASEV n`: pending[n]; with INTEN[n] the line goes up until INTCLR. `DMAEND`: `END_DELAY` ticks in Completing, then
  Stopped.
- Violations (driver bugs): a debug write while busy; DMAGO for a thread that is not Stopped; INTCLR for a bit whose
  INTEN is 0; program bytes that differ between two fetches while the thread is not Stopped; a program that does not start
  with `DMAMOV DAR, 0` or does not end `DMAWMB, DMASEV own channel, DMAEND` (except a program whose first byte is
  `DMAEND`: the one that a late `DMAGO` is meant to find, 4.3); more than one burst held in the MFIFO. An access to
  the peripheral that no request paced is reported by `dmadev_model`.
- Knobs: `STEP`, `DBG_BUSY_READS` (~0 = stuck), `END_DELAY`, `KILL_DELAY`, `NO_FLUSH_ACK`, `FAIL_ADDR` / `FAIL_LEN`,
  `KEEP_FTR` (fault registers kept or cleared by the kill), `RESET_STATE` (a channel running, a channel faulted, an
  interrupt pending, the manager faulted when the test starts), `GO_LATE` (a DMAGO is taken this many ticks after the
  last poll of DBGSTATUS gave up: the late start of 4.3), `REQ_BURST_ONLY` (every raised level becomes a burst request:
  the peripherals of `arm,pl330-periph-burst`).

### 6.4 DMA-250 model (`tests/models/dma250_model.c`; B 2.3 and B 7.3)

- Wiring: `irq[0]` combined line, `irq[1]` line of channel 0 (channel n = `irq[1] + n`, 0 = not wired); `param[0]`
  channels, `[1]` log2 bus bytes, `[2]` trigger inputs (0 / 1), `[3]` HAS_TZ, `[4]` first request line, `[5]` 1 =
  context base tied off, `[6]` FIFO depth, `[7]` 1 = channel 0 runs at reset (boot_en), `[8]` channels with trigger
  inputs (0 .. 16, see 6.1).
- State: unit CTRL, STATUS, CNTXBASE, CHPTR, STATUSPTR, context valid; per channel every register of B 2.3 with the
  writable masks of B 7.3, the reload copies, the FSM state, units read and written, the FIFO.
- Channel FSM in the order of B 7.3: ENABLE clears the four flags and CH_ERRINFO; wait for the used trigger;
  configuration check (unit above the bus, unequal halves of XSIZE, reserved encodings, flow control on a side that
  moves nothing); transfer per block with the answer table of B 2.3; DONE by DONETYPE; reload and restart with AUTOCFG,
  else disabled. STOPCMD in any state -> STAT_STOPPED after `STOP_DELAY` ticks, ENABLECMD := 0. Memory through
  `mem_read / mem_write`; a peripheral through `master_read / write`, one access of the unit size per unit when the
  attribute is Device (else a violation). A side whose increment is 0 with another attribute than Device, or with
  MAXBURSTLEN != 0, is a violation (U4).
- CNTXBASE write: every channel register cleared, context := valid; in the next `tick()` (a master access is legal only
  there, FD 12) 64 bytes per channel are written to that address with `master_write` (the `ram_model` region). If no
  model answers there, the first channel that is enabled is hit as by the `CTXERR` knob. Violations: the write while a channel is enabled or with `param[5]`; a channel
  frame touched before the context is valid (except CH_CMD of a channel enabled at reset); a locked register written
  while enabled; reserved bits written 1; unit STATUS bits 18 / 19 written; a frame at or above the channel count; an
  access that is not 32 bits wide.
- Interrupts: channel INTR bit latches when the STAT bit rises with its enable set; channel line = any INTR;
  CHINTRSTATUS0 bit n likewise; combined line = (CHINTRSTATUS0 != 0) with CTRL bit 0.
- Knobs: `STEP`, `EAGER` (the command runs to its end inside the CH_CMD write; memory to memory only, because a
  peripheral needs master accesses), `STOP_DELAY` (~0 = never), `FAIL_ADDR` / `FAIL_LEN` (BUSERR), `CFGERR` (the next
  command fails its check), `CTXERR` (the channel that is hit raises STAT_ERR, and unit STATUS bit 20 is set; while that
  bit is set every enabled channel, and every channel that is enabled later, receives a stop request and ends with
  STAT_STOPPED alone and ENABLECMD = 0: D2:710, D2:1340 [V]), `TRIG_TYPE` (what a raised level means: single or
  block), `DONE_EARLY` (STAT_DONE one tick before ENABLECMD drops: U3).

### 6.5 Host test areas (`tests/drivers/dma/CMakeLists.txt`)

Each area is an overlay of `boards/sim/board.dts` that adds `dma0` (one of the three controllers, always this label),
`dmadev0` (`"driver": null`: its register block), and `dmatest0` (binding `dmatest.json`: class `test`, fields `dma`,
`dma_chan`, `dma_req` for the entries `"mem"` and `"dev"`), built without the kernel on the stand-in of FD 12. The lists
name every source that no component brings: `dma_suite.c` owns `main()` (it runs the common cases and then
`dma_bench_extra()` of `test_<controller>.c`), `tests/harness/kw_stub_kernel.c` is the kernel stand-in; the driver
core, the drivers that the devicetree names and the simulated bus come with `COMPONENTS arch DTS full`. `dma_smp.c` and
`unpaced_pl330.c` own their `main()`.
```cmake
set(m ${KW_ROOT}/tests/models)
set(stub ${KW_ROOT}/tests/harness/kw_stub_kernel.c)
set(common dma_suite.c ${stub} ${m}/dmadev_model.c ${m}/ram_model.c)
set(pl080 SOURCES ${common} bench_pl080.c test_pl080.c ${m}/pl080_model.c VARIANTS c01 COMPONENTS arch DTS full)
set(pl330 SOURCES ${common} bench_pl330.c test_pl330.c ${m}/pl330_model.c VARIANTS c01 COMPONENTS arch DTS full)
set(dma250 SOURCES ${common} bench_dma250.c test_dma250.c ${m}/dma250_model.c VARIANTS c01 COMPONENTS arch DTS full)
kw_add_host_test(dma_pl080 ${pl080} DT_OVERLAYS pl080.overlay.dts
    CONFIG KW_CFG_PL080_LLI=4 KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_pl080_min ${pl080} DT_OVERLAYS pl080.overlay.dts)                      # header defaults
kw_add_host_test(dma_pl080_l32 ${pl080} DT_OVERLAYS pl080.overlay.dts
    CONFIG KW_CFG_PL080_LLI=3 KW_CFG_DMA_CACHE_LINE=32)
kw_add_host_test(dma_pl081 ${pl080} DT_OVERLAYS pl080.overlay.dts pl081.overlay.dts
    CONFIG KW_CFG_DMA_CHANNELS=2 KW_CFG_PL080_LLI=2)
kw_add_host_test(dma_pl330 ${pl330} DT_OVERLAYS pl330.overlay.dts CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_pl330_min ${pl330} DT_OVERLAYS pl330.overlay.dts)
kw_add_host_test(dma_pl330_l32 ${pl330} DT_OVERLAYS pl330.overlay.dts CONFIG KW_CFG_DMA_CACHE_LINE=32)
kw_add_host_test(dma_pl330_small ${pl330} DT_OVERLAYS pl330.overlay.dts pl330_small.overlay.dts)
kw_add_host_test(dma_pl330_unpaced SOURCES unpaced_pl330.c ${stub} bench_pl330.c ${m}/pl330_model.c
    ${m}/dmadev_model.c ${m}/ram_model.c VARIANTS c01 COMPONENTS arch DTS full DT_OVERLAYS pl330.overlay.dts EXPECT FAIL)
kw_add_host_test(dma_dma250 ${dma250} DT_OVERLAYS dma250.overlay.dts
    CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DMA_CHANNELS=32 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_dma250_min ${dma250} DT_OVERLAYS dma250.overlay.dts dma250_tied.overlay.dts)
kw_add_host_test(dma_smp SOURCES dma_smp.c bench_pl080.c ${m}/pl080_model.c ${m}/dmadev_model.c ${m}/ram_model.c
    VARIANTS c02 c04 COMPONENTS kernel arch arch_kernel soc DTS full DT_OVERLAYS pl080.overlay.dts)
```
(`arch_common` joins the last list with step F4, FD 4.) The benches build the models of `dma_pl330` and `dma_dma250`
with a 64-bit data bus (CRD, DMA_BUILDCFG0), so that width 8 is run; the `_min` areas have 32 bits and must refuse it.
`dma_pl330_unpaced` is the negative control of D3 (`EXPECT FAIL`, decisions/shared.md 21, decision 3): the model's
peripheral raises burst requests only (`REQ_BURST_ONLY`), the node has no `arm,pl330-periph-burst`, the consumer uses
burst 1; the single forms are then not paced and the test must end by itself with the violations of `dmadev_model`.
If that area passes, the suite cannot see the fault that the exact burst prevents. Every other test ends with
`kw_sim_violations == 0 && kw_sim_dma_live() == 0` after `remove()`.

### 6.6 Test cases and expected results

Common suite `dma_suite.c`, run unchanged on every area (C = all controllers). Every peripheral case takes its burst
from `kw_dma_burst()` and gives `dmadev_model` the same threshold; after every case the suite checks
`kw_sim_violations == 0`, which includes "no unpaced access".

| # | Case | Expected |
|---|---|---|
| C1 | request channel twice; a channel >= channel count; release twice; start / stop / status on a free channel | `KW_OK`, `KW_EBUSY`; `KW_EINVAL`; `KW_OK`, `KW_EINVAL`; `KW_EINVAL` each, no register access |
| C2 | memory copy 256 B, width 4, callback set | data equal; callback once, `KW_OK`, in handler context; status `KW_OK`, left 0; a stop afterwards `KW_OK`, left 0 |
| C3 | memory copies, width 1 / 2 / 4, and 8 where `dma_bench_caps.max_width` is 8; lengths 1, 2, 3, 4,095, 4,096, 65,536, 70,000 units | data equal, or `KW_ENOMEM` exactly when the length exceeds `dma_bench_caps.max_units`; then no register was written; width 8 on a 32-bit build: `KW_EINVAL` |
| C4 | len 0; len 6 at width 4; odd address at width 2; width 3; dir 3; a peripheral burst that `kw_dma_burst()` does not return (3, and twice the largest); flag 0x80; `KW_DMA_F_DEV_FC`; ring without the option | `KW_EINVAL` x 7; `KW_ENOTSUP` x 3; access counter unchanged |
| C5 | peripheral to memory, 300 units fed in pieces, burst 1 and `kw_dma_burst(dev, width, 4)` | exactly 300 units at the right addresses; the peripheral saw only accesses of its width; no violation |
| C6 | memory to peripheral, 300 units; again with `KW_DMA_F_SRC_FIXED` | drained data equal; second run: 300 copies of the first unit |
| C7 | burst = `kw_dma_burst(dev, width, 4)`, 301 units | completes: a tail moves on single requests (there is no tail where the burst is 1); with `dmadev_singles(0)` and a burst above 1 it never completes and `kw_dma_stop()` returns `KW_OK` with left = the tail |
| C8 | stop after `dma_bench_step(k)` for k = 0, 1, 7, half, all - 1, in the three directions; each twice with the same buffers | `KW_OK`; `len - left` <= bytes written <= `len - left` + `over_on_stop`; device to memory: units taken from the peripheral - units written <= `lost_on_stop`; k = 0 of the second run: left = len (a DMA-330 still shows the end of the first run in its registers); no callback during 1,000 further ticks; the next transfer on the channel works |
| C9 | interrupt position sweep: the completion becomes visible at every register access of `kw_dma_start()` and `kw_dma_stop()` (`kw_sim_at_access`) | per transfer at most one callback; with a callback the stop returns `KW_OK` and left 0; without one, bytes written = `len - left`, and left is 0 when the completion was pending (the stop consumed it); callbacks + transfers ended by their stop = starts; never a callback after a stop returned; slot idle at the end |
| C10 | bus error in the source, in the destination; the same with the handler held back (`dma_bench_hold(1)`) until `kw_dma_stop()` | callback once with `KW_EIO`, status `KW_EIO`, a later stop `KW_EIO`; held back: the stop itself returns `KW_EIO`, a preset `left` is untouched, no callback comes; next transfer `KW_OK` |
| C11 | polling: lines off, `kw_dma_wait()`; a peripheral that never requests; `kw_dma_poll()` on a suspended controller | `KW_OK`; `KW_ETIMEOUT` after the given time, channel idle, hardware stopped; 0 without a register access |
| C12 | fault sweep: from register access n on (n = 1 .. all accesses of probe, start, stop) the device reads 0, reads all ones, or ignores writes | every call returns; results only `KW_OK`, `KW_ENODEV`, `KW_EIO`, `KW_EBUSY`, `KW_ETIMEOUT`, `KW_EINVAL`; no `kw_dma_start()` or `kw_dma_stop()` takes longer than `KW_CFG_DMA_TIMEOUT_US` of virtual time (+ 8 us on the DMA-330); a failed probe leaves `kw_sim_dma_live() == 0`; a line that cannot be served is masked after 100 empty runs (no interrupt storm); the driver causes no access outside a live mapping |
| C13 | suspend while busy; suspend idle; start; resume; start | `KW_EBUSY`; `KW_OK`; `KW_ENODEV`; `KW_OK`; `KW_OK` with the slot still claimed |
| C14 | ring of 64 units, 200 units fed (areas with the option); then 5 rounds with the handler held back | 3 callbacks `KW_OK`; left follows the model; held back: 1 callback for the 5 rounds on PL080 and DMA-250 (the DMA-330 runs one round per interrupt), left still right; stop ends it; no callback afterwards |
| C15 | `dma_bench_stuck(1)`: stop; then `dma_bench_stuck(0)`: stop. (own) With a release while stuck: OWN-C1 to C3 of `dma-ownership.md` | `KW_ETIMEOUT`, slot still busy and claimed, a preset `left` untouched; `KW_OK` |
| C16 | probe against a model with a wrong identification; against an empty region | `KW_ENODEV`; device failed; `kw_dma_request()` = `KW_ENODEV` |
| C17 | derivative: the hardware has fewer channels than the consumer's `dmas` names (`dma_bench_reset(1)`) | probe `KW_OK`; `kw_dma_request()` = `KW_EINVAL`; channels below the count work |
| C18 | the pattern of 4.5 (`suite_read()`, the code of that section): completion; bus error on the last unit with the controller's line on, with the line off (polling), and with a service function that does not poll the controller; bus error in the middle; data that stops halfway; completion with the handler held back past the time-out | `KW_OK`; `KW_EIO` x 4; `KW_ETIMEOUT` with exactly `len - left` units in the buffer; `KW_OK`; the buffer is unmapped every time |
| C19 | the pattern with `dma_bench_stuck(1)` and no data; then the peripheral delivers | (own) `KW_EIO`; the buffer unmapped, the channel lost; the next call of the consumer uses no DMA; nothing is written and no violation when the data arrives |
| C20 | `kw_dma_burst()` for every width and want 0 .. 255, on the normal and on the derived hardware build (`dma_bench_reset(1)`: a smaller MFIFO share, no `kw,trigger-blocks`) | what `dma_bench_caps.bursts` and `.burst_bytes` of that build give; a receive of 64 units with the threshold = the result completes on both builds with the same consumer code (FRAME 8a) |
| C21 | `kw_dma_purge()` (thin-layers): one busy and one idle channel whose callback or argument lies in the range, one channel outside | both stopped and released, their references given back, result 2; no callback afterwards; the third channel still claimed and working |

PL080 / PL081 (`test_pl080.c`):

| # | Case | Expected |
|---|---|---|
| P1 | register words of two transfers | the four words of 4.2; write order of the start sequence |
| P2 | 3 x 4,095 + 5 units, width 1, 4 items | registers = block 0; three items linked in order; addresses advance by 4,095; only the last has I and LLI 0; one callback; pool free again |
| P3 | burst 16, 10,000 units; without list items: burst 4 with 4,093 and 4,095 units, burst 128 with 3,969 units | blocks of 4,080, SBSize = DBSize = 3; one block each and `KW_OK` (a single block is never rounded) |
| P4 | pool exhausted (two long transfers) | second start `KW_ENOMEM`, free mask and channel registers unchanged |
| P5 | knob `ERRATUM_756021` on, whole suite | identical results: no false completion; the model's counter of corrupted reads is above 0 (the knob does hit the poll after an abort) |
| P6 | counter of E = 1 writes to an enabled channel | 0 in every test |
| P7 | knob `TC_EVERY_BLOCK`, chain of 3 blocks | one callback |
| P8 | residue: chain of 3 blocks stepped unit by unit; ring of 2 blocks | left = model's count at every step, also across block boundaries and after a stop of the ring |
| P9 | `dma_pl081`: channels, identification, a node with `mem-bus-interface-ahb2` | 2 channels; PeriphID 0x41081 accepted and 0x41080 refused; probe `KW_EINVAL` |
| P10 | wiring: only the combined line; only the terminal-count and error lines | same results |
| P11 | `kw,sync = <0x00F0>`; suspend | DMACSync = 0xF0 after probe; DMACConfiguration = 0 after suspend, 1 after resume |
| P12 | terminal-count pulses of a 3-block receive | 3 (documents the hazard of 4.2) |
| P13 | knob `TC_LEAD` = 1, 2, 3 accesses: one block; a chain of 3; the handler already running for another channel | one callback each, slot idle, the channel's enabled bit 0 afterwards (without the rule of D14 c: no callback, slot busy for ever) |
| P14 | stop with an error request pending and the handler held back | `KW_EIO`; the raw error status is read after the poll and before the clears |
| P15 | registers of the handler | `DMACEnbldChns` is read after both clear writes; a stale terminal count on an idle channel is cleared and the handler returns 0 |

DMA-330 (`test_pl330.c`):

| # | Case | Expected |
|---|---|---|
| D1 | the four programs of 6.7 | byte-identical |
| D2 | sweep: 3 directions x width 1, 2, 4 (8 on the 64-bit build) x burst 0..17, 255 x 40 lengths x 2 quirk flags x MFIFO 2, 16, 128 lines | a peripheral burst that `kw_dma_burst()` does not return: `KW_EINVAL`; every other program <= 63 bytes, accepted by the interpreter without a fault or violation (no unpaced access with the handshake of 6.3), data equal |
| D3 | DMAGO words | `0x00A20000`, `0x02A20000` with a non-secure manager; `0x02A00000` with a secure one |
| D4 | `DBG_BUSY_READS` 5; stuck; `GO_LATE` (the DMAGO is taken after the driver gave up) | start `KW_OK`; start `KW_ETIMEOUT`, slot idle, no DBGINST write while busy; (own) start `KW_OK`, slot busy, byte 0 of the program is `DMAEND`; stop `KW_ETIMEOUT` until the instruction is taken, then `KW_EIO` |
| D5 | bus error in a transfer, irq_abort wired; not wired | callback `KW_EIO`, thread Stopped, irq_abort low, FTRn / CPCn in `fault[]` (debug area); without the line: the consumer's `kw_dma_stop()` returns `KW_EIO` from the Faulting state and leaves the thread Stopped |
| D6 | stop while the thread waits for a request | Stopped; INTCLR written after Stopped with INTEN set |
| D7 | `END_DELAY` 3: start directly after the callback's wake-up | the program is not rewritten before the thread is Stopped (no violation); transfer correct |
| D8 | CR0 with a non-secure manager | CCR bits 9 and 23 set in every program |
| D9 | MFIFO of 2 lines, 8 channels; 16 lines of 32 bit, 8 channels (`dma_bench_reset(1)`) | CCR burst length 1; no `mfifo_err`; `kw_dma_burst(dev, 4, 8)` = 1 and a peripheral start with burst 8 = `KW_EINVAL` |
| D10 | revision 0 (r0p0); revisions 1 to 3 | probe `KW_ENOTSUP`, clock off, nothing mapped; `KW_OK` |
| D11 | the two quirk properties | no `35` byte in a program; only burst forms |
| D12 | `RESET_STATE`: a running channel, a faulted channel, a pending interrupt, a faulted manager; a channel that cannot be killed | after probe: all Stopped, INTMIS 0, FSRD 0, INTEN = mask; probe `KW_EIO` with `kw_sim_dma_live() == 0` |
| D13 | CR0: 8 channels, 2 events; `dma_pl330_small`: 4 channels and a consumer on channel 5 | 2 usable channels; `kw_dma_request()` = `KW_EINVAL` (C17) |
| D14 | identification 0, CR0 = CRD = 0 (wrong window) | `KW_ENODEV` |
| D15 | ring: 5 rounds; `kw_dma_stop()` between rounds | 5 callbacks; DMAGO only when Stopped |
| D16 | residue, memory to peripheral, burst 8, 32 units: stop after every instruction of the interpreter (`STEP` 1) | at every position: bytes reported as written (`len - left`) <= bytes written <= that + one burst; never left = 0 before the last store |
| D17 | the same buffer twice: status and stop of the second transfer before its thread has executed an instruction; the three directions | status `KW_DMA_BUSY` with left = len; stop `KW_OK` with left = len, 0 bytes written |
| D18 | stop while the event is pending (handler held back): after the last store; a kill that lands between `DMASEV` and `DMAEND` | left 0, no callback; INTMIS 0 afterwards |
| D19 | a faulted channel whose kill is never confirmed, irq_abort wired | one callback `KW_EIO`; each further handler run waits for one poll and returns 0; the line is masked after 100 runs; the next start is `KW_EBUSY` |

DMA-250 (`test_dma250.c`):

| # | Case | Expected |
|---|---|---|
| Q1 | register values and order of the transfers of 4.4, the copy with `KW_DMA_F_DST_FIXED` among them | as listed; CH_INTREN before CH_CMD; CH_CMD last; no violation "zero increment with burst attributes" |
| Q2 | 70,000 units, width 1 | two commands (65,280 + 4,720), XSIZE and CMD only for the second; one callback; left across the boundary correct |
| Q3 | stop in the middle | STOPCMD; left = destination half x width + rest; flags cleared |
| Q4 | bus error; configuration error (`CFGERR`) | `KW_EIO` each; CH_ERRINFO in `errinfo` (debug area); ENABLECMD 0 afterwards |
| Q5 | context: normal; `dma250_tied`; region too small | CNTXBASE written once before any channel frame, value = the `"context"` address, 64 x channels bytes arrive in `ram_model`; no CNTXBASE write; probe `KW_EINVAL` |
| Q6 | `param[7]`: channel 0 running at reset | stopped (through STATUSVAL) before CNTXBASE; no violation |
| Q7 | HAS_TZ; IIDR with other revision bits; other product | `KW_ENOTSUP`; `KW_OK`; `KW_ENODEV` |
| Q8 | `EAGER`; `DONE_EARLY` with a 2-command transfer | one callback each; no locked-register violation |
| Q9 | 32 channels, transfer on channel 31, priority 15 | frame 0x2F00 used; CHPRIO = 15 |
| Q10 | `CTXERR` on one channel while a second channel copies and a third runs a two-command transfer | three callbacks `KW_EIO`, one per channel; unit STATUS bit 20 is cleared before a channel frame is written; bits 18 / 19 never written; ENABLECMD 0 on all three; the next transfers work |
| Q11 | `kw,trigger-blocks`, burst 8, block requests; without the property | BLKSIZE field 7, 8 units per request; `kw_dma_burst()` = 1, a start with burst 8 is `KW_EINVAL`, field 0 |
| Q12 | wiring: combined line only; channel lines only | same results |
| Q13 | peripheral transfer on a build without triggers | `KW_ENOTSUP`, no register written |
| Q14 | ring of 64 units | CH_AUTOCFG `0x00010000`, CH_CTRL with reload 7 and DONETYPE 3; one callback per round when the handler runs after each |
| Q15 | derivative with less RAM that kept the `"context"` address: no model answers at the region | probe `KW_OK`; the first transfer ends with `KW_EIO` through the context error; nothing hangs |
| Q16 | stop with STAT_ERR pending and the handler held back | `KW_EIO`; flags cleared; no callback |

Several cores, real kernel (`dma_smp.c`, 2 and 4 cores): S1 a thread on another core than `KW_CFG_IRQ_CORE` runs
10,000 x { start, then stop after a random number of model steps } while the handler completes transfers. Per
transfer: the callback counter moves by 0 or 1 between the start and the return of the stop; with a callback the stop
returns `KW_OK` and left 0; without one, bytes written = `len - left` (left may be 0: the stop consumed the completion).
Callbacks + transfers ended by their stop = starts; no callback after a stop returned; no deadlock (bounded by the
harness' time limit). S2 the pattern of 4.5 with `kw_drv_wait()`, time-outs and errors injected: every operation ends
with the result that the table of 4.5 gives; a wake-up never reaches the following operation.

### 6.7 Golden programs of the DMA-330 generator

Produced by the prototype generator (`tmp-dma-w2/host/gen_test.c`), executed and disassembled by the independent
interpreter `tmp-dma-w2/host/pl330chk.py`, which was written from the instruction table of B 2.2. The interpreter
ran 5,962 pseudo-random programs of all three directions (the peripheral ones with bursts that `kw_dma_burst()` returns), checking
for each: bytes loaded = bytes stored = length; final SAR / DAR; every loop end jumps to its `DMALP`; one request per
load / store pair; burst within the MFIFO share and the caller's limit; CCR fields; `DMAWMB`, `DMASEV own channel`,
`DMAEND` at the end; length <= 63. 42 requests above 65,791 bursts were refused with `KW_ENOMEM`. The four vectors
below are byte-identical before and after the revision. V1: memory copy of
65,536 bytes in words, secure, 64-byte share, channel 0. V2: 4,102 bytes from interface 3, burst 4, non-secure,
channel 1. V3: 16 words to interface 5 one by one, secure, channel 2. V4: the longest program (interface 31,
`arm,pl330-periph-burst`, 300 bursts of 8 words + 3 words, channel 6).

```
V1 (38 bytes) bc0200000000bc0000100080bc0200200080bc01f5417d00200322ff04083c02380613340000
    00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
    06: bc 00 00 10 00 80  DMAMOV SAR, 0x80001000
    0c: bc 02 00 20 00 80  DMAMOV DAR, 0x80002000
    12: bc 01 f5 41 7d 00  DMAMOV CCR, 0x007D41F5
    18: 20 03              DMALP lc0, 4
    1a: 22 ff              DMALP lc1, 256
    1c: 04                 DMALD
    1d: 08                 DMAST
    1e: 3c 02              DMALPEND lc1, back 2
    20: 38 06              DMALPEND lc0, back 6
    22: 13                 DMAWMB
    23: 34 00              DMASEV 0
    25: 00                 DMAEND
V2 (61 bytes) bc0200000000bc0000100040bc0200300080bc013043cc003518200322ff321827180b3c0538092000321827180b380520013018251809380513340800
    00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
    06: bc 00 00 10 00 40  DMAMOV SAR, 0x40001000
    0c: bc 02 00 30 00 80  DMAMOV DAR, 0x80003000
    12: bc 01 30 43 cc 00  DMAMOV CCR, 0x00CC4330
    18: 35 18              DMAFLUSHP 3
    1a: 20 03              DMALP lc0, 4
    1c: 22 ff              DMALP lc1, 256
    1e: 32 18              DMAWFP burst, 3
    20: 27 18              DMALDPB 3
    22: 0b                 DMASTB
    23: 3c 05              DMALPEND lc1, back 5
    25: 38 09              DMALPEND lc0, back 9
    27: 20 00              DMALP lc0, 1
    29: 32 18              DMAWFP burst, 3
    2b: 27 18              DMALDPB 3
    2d: 0b                 DMASTB
    2e: 38 05              DMALPEND lc0, back 5
    30: 20 01              DMALP lc0, 2
    32: 30 18              DMAWFP single, 3
    34: 25 18              DMALDPS 3
    36: 09                 DMASTS
    37: 38 05              DMALPEND lc0, back 5
    39: 13                 DMAWMB
    3a: 34 08              DMASEV 1
    3c: 00                 DMAEND
V3 (39 bytes) bc0200000000bc0000400080bc0200200040bc01050141003528200f3028052928380513341000
    00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
    06: bc 00 00 40 00 80  DMAMOV SAR, 0x80004000
    0c: bc 02 00 20 00 40  DMAMOV DAR, 0x40002000
    12: bc 01 05 01 41 00  DMAMOV CCR, 0x00410105
    18: 35 28              DMAFLUSHP 5
    1a: 20 0f              DMALP lc0, 16
    1c: 30 28              DMAWFP single, 5
    1e: 05                 DMALDS
    1f: 29 28              DMASTPS 5
    21: 38 05              DMALPEND lc0, back 5
    23: 13                 DMAWMB
    24: 34 10              DMASEV 2
    26: 00                 DMAEND
V4 (63 bytes) bc0200000000bc0004100040bc0200500080bc017443dd0035f8200022ff32f827f80b3c053809202b32f827f80b3805bc012443c90032f827f80b13343000
    00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
    06: bc 00 04 10 00 40  DMAMOV SAR, 0x40001004
    0c: bc 02 00 50 00 80  DMAMOV DAR, 0x80005000
    12: bc 01 74 43 dd 00  DMAMOV CCR, 0x00DD4374
    18: 35 f8              DMAFLUSHP 31
    1a: 20 00              DMALP lc0, 1
    1c: 22 ff              DMALP lc1, 256
    1e: 32 f8              DMAWFP burst, 31
    20: 27 f8              DMALDPB 31
    22: 0b                 DMASTB
    23: 3c 05              DMALPEND lc1, back 5
    25: 38 09              DMALPEND lc0, back 9
    27: 20 2b              DMALP lc0, 44
    29: 32 f8              DMAWFP burst, 31
    2b: 27 f8              DMALDPB 31
    2d: 0b                 DMASTB
    2e: 38 05              DMALPEND lc0, back 5
    30: bc 01 24 43 c9 00  DMAMOV CCR, 0x00C94324
    36: 32 f8              DMAWFP burst, 31
    38: 27 f8              DMALDPB 31
    3a: 0b                 DMASTB
    3b: 13                 DMAWMB
    3c: 34 30              DMASEV 6
    3e: 00                 DMAEND
5962 programs executed, 42 refused as too long, longest 63 bytes, longest per direction {0: 52, 2: 63, 1: 63}
```

### 6.8 Emulator test (real Cortex-M0 machine code)

`tests/emu/drv/dma_pl330/`: the Cortex-M0 build of `dma_core.c` + `pl330.c` with a 30-line `main()`, the driver core and the
one-thread kernel stand-in (as program `core` of DT 6.6) runs under `kwemu` with `pl330_model.c` attached through
`tests/emu/kwsim.py` (FD 12). It starts V1 and V2 and compares the program bytes in emulated RAM with 6.7, then lets the
model run the transfer. This is the one place where machine code matters: the generator writes 32-bit operands at odd
addresses, which a Cortex-M0 only survives when the compiler emits byte stores (it does: `pl330_mov()` stores bytes).
Label `emu`. `kwemu` cannot hold a level interrupt line (B 3): the test polls with `kw_dma_wait()`.

### 6.9 Cross-compile, lint and size

`tests/target/dma/`: `kw_add_image(dma_all KIND firmware ... DT_OVERLAYS dma_all.overlay.dts SOURCES main.c)` with
all three controllers at placeholder addresses (labels `dma0`, `dma1`, `dma2`) and NO consumer node: the bindings below
`tests/drivers/*/bindings` are visible in host trees only (tree-build: `KW_EXTRA_BINDINGS` gets them for `KW_ARCH` = sim alone), so a test consumer would stop every
target configuration. `main.c` is the consumer: it calls the class with the three device references and literal
channel numbers. Built for every board of every CPU kind by
`kwbuild.py --boards all`, so that the drivers pass `kwlint.py` (no forbidden instruction, no division helper), the
discard check and `kwsize.py` on Cortex-M0, M0+, M3, M4F and M7F. `kwcheck.py sources` (no chip or
board name, `#if` only) covers the four sources. RISC-V: written in portable C11, not compiled here (FRAME 8).
Derived RAM (with CR-8, a case of the generator's tool test): the DMA-250 overlay plus `dma250_ram.overlay.dts`, which
enlarges `kw,data-ram` over the context region, must end with the overlap message; with the `"context"` entry moved
behind the larger RAM it generates, and `ctx_base` follows.

### 6.10 What cannot be verified without hardware

Every timing (how long a stop, a kill or `DMAEND` takes; the APB stalls of the DMA-250); the real request / acknowledge
handshakes of the SoC's peripherals, including `DMAFLUSHP` and single versus burst requests; whether the errata behave
as described; the [A] / [D] / [S] items of section 10 (HPROT bit numbering, residue registers after a kill, CPCn
against the moves of a program, the raw error status after a disable, the time between terminal count and disable, the
read-back of a stopped DMA-250 channel and its zero-increment behaviour, IIDR value,
frames of channels 16..31, BLKSIZE, DONE with auto-restart); bus-filter and security behaviour for list, program and
context fetches; cache maintenance on a Cortex-M7 (`KW_CFG_DMA_CACHE_LINE` = 32 is only compiled and run on the host's
shadow model); barriers; RISC-V. The models are written from the same notes as the drivers, so they prove that driver
and notes agree, not that the notes are right; QEMU's PL080 and PL330 differ from the TRMs in known points (B 2.1, B 6.2)
and are not used.

## 7. Size estimates

Measured: the prototype sources of section 4, `arm-none-eabi-gcc 13.3 -Os -ffunction-sections -fdata-sections`, per
object, code + read-only data (the drivers have no `.data` and no `.bss`: all RAM is the per-device data). Cortex-M4 =
the Cortex-M3 column (same instruction set); RISC-V not compiled. LTO was not used. Configurations: `lli4` =
`KW_CFG_PL080_LLI=4`; `cyclic` = `KW_CFG_DMA_CYCLIC=1`; `debug` = `KW_CFG_DRIVER_DEBUG=1`; `all2ch` = 16 items, rings, 2
slots; `line32+mod` = cache line 32, modules, 3 items, 32 slots.

```
cpu        config        dma_core     pl080     pl330    dma250
cortex-m0  default            818       970      2268      1264
cortex-m0  lli4               818      1328      2268      1264
cortex-m0  cyclic             840      1024      2336      1308
cortex-m0  lli4+cyclic        840      1482      2336      1308
cortex-m0  debug              818       970      2312      1292
cortex-m0  all2ch             840      1464      2338      1308
cortex-m0  line32+mod         827      1388      2372      1260
cortex-m3  default            824       976      2220      1184
cortex-m3  lli4               824      1302      2220      1184
cortex-m3  cyclic             852      1008      2286      1204
cortex-m3  lli4+cyclic        852      1480      2286      1204
cortex-m3  debug              824       976      2256      1198
cortex-m3  all2ch             852      1444      2290      1212
cortex-m3  line32+mod         829      1348      2278      1180
cortex-m7  default            822       978      2218      1184
cortex-m7  lli4               822      1302      2218      1184
cortex-m7  cyclic             850      1004      2284      1208
cortex-m7  lli4+cyclic        850      1480      2284      1208
cortex-m7  debug              822       978      2254      1196
cortex-m7  all2ch             850      1444      2288      1216
cortex-m7  line32+mod         827      1350      2280      1180
```

Per image (Cortex-M0 / M3, header defaults):

| Image | With a PL080 | With a DMA-330 | With a DMA-250 | Without a controller node |
|---|---|---|---|---|
| firmware: class + driver | 1,788 / 1,800 | 3,086 / 3,044 | 2,082 / 2,008 | 0 |
| + device object and configuration (thin-layers: 25 + cfg) | 49 | 41 | 49 | 0 |
| + exports with modules (3.6; thin-layers) | 64 (+32 with loadable drivers) | same | same | 0 |
| module that is a consumer | 0 in the module beyond its calls (imports: 4 B per used function) | | | |

Largest functions on Cortex-M0 (defaults): class `kw_dma_start` 212, `kw_dma_stop` 106, `kw_dma_request` 100,
`kw_dma_status` 86, `kw_dma_wait` 68 (linked only where called), `kw_dma_release` 60, `kw_dma_burst` 42; PL080
`pl080_start` 352 (596 with lists and rings), `pl080_isr` 172, `pl080_hw_init` 148, `pl080_halt` 54, driver object +
table 64, suspend + remove 112; DMA-330 `pl330_start` with the generator and `pl330_go` inlined 896 + `pl330_loop` 110 +
`pl330_ccr` 48, `pl330_hw_init` 316, `pl330_stop` 212, `pl330_isr` 156, `pl330_kill` 100, `pl330_left` 92, `pl330_exec`
84, `pl330_len` 66; DMA-250 `dma250_hw_init` 344, `dma250_start` 312, `dma250_isr` 300. The corrections after the check
cost, on Cortex-M0 with the defaults: class +94, PL080 +110, DMA-330 +346, DMA-250 +48. Against the project's target of
30,000 B for all drivers (B 5) one controller takes 6 to 10 %.
Known reductions, not designed in: the DMA-250 start as a table of {offset, value} pairs (about -60), no quirk flags in
the DMA-330 (about -40), the length of a DMA-330 transfer kept in RAM instead of read back from its program (-66, +4 B
of RAM per slot), no `kw_dma_wait()` users (-68, automatic).

RAM = the per-device data (zeroed; measured with `sizeof`), nothing else:

| Slots (`KW_CFG_DMA_CHANNELS`) | class part | PL080 | PL080, 4 items | DMA-330 | DMA-250 |
|---|---|---|---|---|---|
| 8 (default) | 104 | 104 | 192 | 656 | 140 |
| 2 | 32 | 32 | 108 | 176 | 44 |
| 32, 16 items, cache line 32 | 392 | - | 672 | 960 | 524 |

DMA-250 context memory: 64 B per channel of the hardware, outside the image (devicetree region), 0 B of the image's RAM.
Stack (Cortex-M0, `-fstack-usage`, everything on): handler paths `pl330_isr` 56 + `pl330_go` 32 + `pl330_kill` 24 +
`pl330_exec` 24 = 136 before `kw_reg_poll32()` (a ring whose restart is taken late; a fault: 56 + 24 + 24 = 104);
`pl080_isr` 48 + `pl080_halt` 16, `dma250_isr` 56 + `dma250_halt` 8; the callback is entered 56 to 64 B below the
handler's entry. All inside the 184 B of one priority level (FD 15; the lines of all devices have one priority, a second level needs 216 B of handler stack more: dt-driver-model 4.2, INT-04) as long as the poll helper needs less than about 48.
Thread paths: `kw_dma_start` 40 + `pl080_start` 104, or + `pl330_start` 88 + `pl330_go` 32 + `pl330_kill` 24 +
`pl330_exec` 24 = 208; `kw_dma_stop` 40 + `pl330_stop` 56 + `pl330_kill` 24 + `pl330_exec` 24 = 144.

## 8. Requires from other areas / Change requests to foundation designs

Requires (no change, only use):

- **Devicetree generator (F3):** `dmas` with `#dma-cells = <2>` and `"cell": 0 / 1`; `"by-compatible"`; several
  `interrupts` entries all delivered to the one `isr`; `"type": "addr"` with a named, optional second `reg`, and a `u32`
  field with `"reg": "context", "part": "size", "default": 0` (if `default` is not accepted for a `reg` source, the DMA-250
  binding needs that one generator rule: an absent optional register block has size 0).
- **Driver core:** `kw_dev_get()` / `kw_dev_put()`, `kw_reg_poll32()`, `kw_drv_spin_*()`, the six default callbacks,
  `KW_CFG_DRIVER_DEBUG`, `kw_dma_map()` / `kw_dma_sync_*()` usable for memory in `dev->data` that stays mapped; the idle
  guard of the interrupt dispatch (`KW_IRQ_IDLE_LIMIT` empty runs in a row mask a line, FD 8), which is what ends the
  handler runs of a controller that cannot be served.
- **Clock class:** `int kw_clk_enable(const struct kw_clk_ref *)`, `int kw_clk_disable(const struct kw_clk_ref *)` in
  `kw/drivers/clock.h`, callable from `<driver>_hw_init()` (boot or thread).
- **Host bus (F3):** `mem_read` / `mem_write` through the shadows of live mappings, `master_read` / `master_write` to
  other models from `tick()`, the 64 request levels, `kw_sim_at_access()`, one `tick()` per `kw_sim_time_advance()`;
  `EXPECT FAIL` of `kw_add_host_test()` for the negative control.
- **Consumers (eMMC hosts, serial / SPI / I2C layers):** three binding fields per channel (`dma`, `dma_chan` = cell 0,
  `dma_req` = cell 1): the example of FD 9 (`dma_req` from cell 0) changes accordingly, and so do the `dmas` entries
  that exist (section 2); the rules of the class header (lock order, short callback, start before the peripheral's
  request, service function with `kw_dma_poll()`); the burst from `kw_dma_burst()` and the request threshold of the
  peripheral programmed from it; the outcome of every transfer from `kw_dma_stop()`, and no unmap after `KW_ETIMEOUT`
  (4.5); a probe that fails when `kw_dma_request()` refuses; `#if KW_DT_CLASS_DMA` around the DMA path (CR-1); no
  transfer longer than the SoC's controller describes, or `KW_CFG_PL080_LLI` sized for it.
- **SoC descriptions:** one placeholder controller node per reference SoC (proposal: PL080 on the Cortex-M3 reference
  SoC and its revision derivative, no controller on the reduced derivative as FD 14 already says, DMA-330 on the
  Cortex-M7 one, DMA-250 on the Cortex-M0 one), `KW_CFG_DMA_CHANNELS` in `KW_SOC_CONFIG`, and for a DMA-250 the
  `"context"` region outside every memory that `/chosen` names (CR-8).
- **Modules (thin-layers):** nothing is written into the `EXPORTS` of an image for this class: the groups `dma` and `dma_drv` exist when the class core is compiled, and the image takes `ALL`, a list of groups, or what the modules of
  `EXPORTS_FOR` import.

Change requests. CR-1 to CR-5 were granted (decisions/shared.md section 21, decision 10) and are kept for reference;
CR-6 to CR-8 are new with this revision.

- **CR-1 (devicetree generator, 0 bytes; granted, F3):** `devicetree_generated.h` defines `KW_DT_CLASS_<CLASS>` = number of
  enabled devices of each class of `classes.json` (0 = none). A consumer with an optional `dmas` reference writes
  `#if KW_DT_CLASS_DMA` around its DMA path; without the macro its calls of `kw_dma_request()` would not link on a board
  without a controller (the class core is compiled only when the class has a device).
- **CR-2 (classes.json; granted):** `"dma": {"id": 7, "mandatory-ops": 3, ...}` instead of the placeholder 4.
- **CR-3 (driver rule 3, wording; granted):** `<driver>_hw_init()` may also fill those fields of the device's data that it
  reads from the hardware (channel count, bursts and MFIFO share) and map the driver's own descriptor memory once.
  It is both `probe` and `resume`, so without this each driver would need a second function. It stays
  re-runnable and free of kernel calls.
- **CR-4 (digest FD 11, text; granted):** "DMA request: `cfg->dma` + `cfg->dma_req`" becomes "`cfg->dma` + `cfg->dma_chan` +
  `cfg->dma_req`".
- **CR-5 (generator check; granted):** a provider binding states its cell count (`"cells": {"dma": 2}`, in the three
  bindings of 3.5), so that a controller node with another `#dma-cells` is an error at generation time. It cannot see
  a node that kept two cells with the upstream meaning: section 2 lists the files to convert.
- **CR-6 (driver rule 8, an exception for class `dma`):** a DMA controller driver may call `kw_reg_poll32()` under its
  controller lock and in its interrupt handler, to wait for the hardware to confirm a stop or to take a debug
  instruction. Conditions: the time-outs of all polls of one `kw_dma_start()` or `kw_dma_stop()` add up to at most
  `KW_CFG_DMA_TIMEOUT_US`; a handler run waits at most that long per channel that needs it; there is no other wait
  under the lock. A mechanical lint of rule 8 gets the three file names. If the exception is refused, the stop has to
  be split (a slot state "stopping", the poll outside the lock, `kw_dma_stop()` not callable from a handler), which
  D7 rejects for the reasons given there; the prototypes of 3.1 would stay.
- **CR-7 (generator check, optional, 0 bytes):** for providers of class `dma`: two `dmas` entries of enabled nodes that
  name the same controller and the same cell 0 are an error, and `devicetree_generated.h` defines `KW_DT_DMA_SLOTS` =
  the highest cell 0 named by an enabled consumer + 1 (0 if none), so that `dma_core.c` can refuse
  `KW_DT_DMA_SLOTS > KW_CFG_DMA_CHANNELS` with `#error`. Without it both mistakes are found when the consumer's probe
  fails (4.5): later, but not in silence.
- **CR-8 (generator check, 0 bytes):** to the checks of the whole board (DT 4.1.3): no `reg` range of an enabled device
  overlaps a memory node that `/chosen` names (`kw,data-ram`, `kw,code-ram`, `kw,shared-ram`). Today only the ranges of
  two devices are compared, so a DMA-250 context region inside the RAM of an image generates without a message (3.5).
  If refused: the driver cannot check it (it does not know the memories of the image) and the rule stays a sentence
  of the binding.

## 9. Work packages

| WP | Content | Files | Needs | Can run in parallel with |
|---|---|---|---|---|
| A | class: header, core, export lines | `include/kw/drivers/dma.h`, `drivers/dma/dma_core.c` (sections 3.1, 3.6, 4.1 verbatim, in the form of thin-layers) | F3 (`device.h` of thin-layers TL1, `reg.h`, `drv_os.h`, `dma_map.h`), F5 for `kw_dev_get()`, TL3a for the lines | E |
| E | common test pieces: `dmadev_model`, `ram_model`, `dma_bench.h`, `dma_suite.c` (with the pattern of 4.5 as `suite_read()`), test bindings, `tests/drivers/dma/CMakeLists.txt` | as named | F3 host bus; nothing of B, C, D | A |
| B | PL080 / PL081: driver, binding, model, bench, `test_pl080.c`, overlays `pl080`, `pl081`; `dma_smp.c` (it is built on this bench and model) | `drivers/dma/pl080.*`, `dts/bindings/dma/pl080.json`, `tests/models/pl080_model.*`, `tests/drivers/dma/*pl080*`, `pl081.overlay.dts`, `tests/drivers/dma/dma_smp.c` | A, E (`dma_bench.h` first) | C, D |
| C | DMA-330: driver with generator, binding, model with interpreter and request handshake, bench, `test_pl330.c`, the negative control `unpaced_pl330.c`, overlays, `scripts/kwpl330.py`, its tool test, the emulator test | `drivers/dma/pl330.*`, `dts/bindings/dma/pl330.json`, `tests/models/pl330_model.*`, `tests/drivers/dma/*pl330*`, `scripts/kwpl330.py`, `tests/tools/test_kwpl330.py`, `tests/emu/drv/dma_pl330/` | A, E | B, D |
| D | DMA-250: driver, binding, model, bench, `test_dma250.c`, overlays | `drivers/dma/dma250.*`, `dts/bindings/dma/dma250.json`, `tests/models/dma250_model.*`, `tests/drivers/dma/*dma250*` | A, E | B, C |
| I | integration; `tests/target/dma/` (it needs the three drivers and their bindings) | see below | A .. E | - |

Order: A and E first (two people, no common file; E compiles against the header of A and needs no driver), then B, C,
D in parallel; each of B, C, D hands its `kw_add_host_test()` lines to the owner of E, who is the only one to edit
`tests/drivers/dma/CMakeLists.txt`. Single integrator (I) for the shared files: `include/kw/kw_config.h` (the block of
section 5), `dts/bindings/classes.json` (CR-2), the `soc.dtsi` files and `KW_SOC_CONFIG` of the reference SoCs, the
conversion of the `dmas` entries and consumer bindings that exist, in the same commit as the bindings of 3.5 (section
2; acceptance: every `dmas` of the tree has been read against the new meaning of the cells),
`tests/target/dma/`, `tests/check` labels if any, and what CR-7 and CR-8 need in the generator if they
are granted (with the case `dma250_ram.overlay.dts` in the generator's tool test). CR-1 and CR-5 arrive with F3.
Acceptance per package: its host areas pass alone and under the CPU cap (`-j 2`), `kw_sim_violations == 0`, the size
image stays within the numbers of section 7 + 5 %, `kwcheck.py sources` is clean.

## 10. Needs confirmation

Questions for the hardware owner; the design works with the default until the answer comes.

| # | Question | Default chosen |
|---|---|---|
| 1 | Which DMA controller(s) does the chip have (PL080 / PL081, DMA-330, DMA-250), at which address, on which interrupt lines, with which clock? | placeholders in the reference SoCs, marked TEMPORARY; all three drivers exist |
| 2 | Which peripheral is on which request line (PL080), request interface (DMA-330) or channel trigger (DMA-250)? | placeholder `dmas` cells |
| 3 | Interrupt wiring: PL080 combined or two lines; DMA-330 one line per event, how many, is irq_abort wired; DMA-250 channel lines or the combined line? | the handlers work with any; boards list the lines |
| 4 | PL080: polarity of the Sync register (the TRM contradicts itself, B 2.1); are the request lines synchronous to the DMAC clock? | register left at its reset value 0 (`kw,sync` overrides) |
| 5 | PL080: HPROT bit numbering of Control bits 30:28 ([A], B 2.1) and whether the bus needs privileged accesses | bit 28 = privileged, set |
| 6 | PL080: do the two AHB masters reach different memories or peripherals? | master 1 for everything (three properties select master 2 per role) |
| 7 | PL080: does any peripheral use the terminal-count signal (it pulses per block), raise only burst requests (tails), or lack single requests at burst 1 (UNKNOWN, B 6.1)? Revision (errata 328551, 313733)? | lengths are the consumer's business; the blocks of a transfer that needs several are whole bursts; the burst itself is exact (D3) |
| 8 | PL080: is a terminal count raised for blocks without the I bit (UNKNOWN)? | handled either way (D14 c); a ring would then call back per block |
| 9 | DMA-330: revision (probe refuses r0p0: say so if the chip has it); CR0 / CRD values; is the manager secure; which register window is at `reg`? | r1p0 or later; read at probe; state from CR0 bit 2 |
| 10 | DMA-330: can the DMAC fetch its program from data RAM as a privileged instruction read (bus filter, security)? Must data accesses be privileged? | yes; privileged CCR bits set |
| 11 | DMA-330: does the request interface answer `DMAFLUSHP`; which request type does each peripheral raise at a threshold of 1 unit and above, and does it raise single requests for a tail? | flush once per program; single requests at burst 1 and for tails, burst requests above (two quirk properties change this) |
| 12 | DMA-330: do SARn / DARn keep their values after `DMAKILL` ([S], Linux relies on it)? Is every instruction below the address in CPCn complete (the residue trusts SARn / DARn once CPCn is behind the four moves)? Does CSRn = 7 mean that nothing is loaded and not stored? How long does `DMAEND` take after `DMASEV`? | yes, three times (D8); 8 us, then the thread is killed |
| 13 | DMA-250: is the IP built without TrustZone; if not, which security state has the CPU's access? | without; a TrustZone build is refused |
| 14 | DMA-250: is the context base tied off (and its clear pin)? Else: address, size and alignment of the context memory as the context port sees it (U5) | a `"context"` region in the devicetree = written to CNTXBASE; none = tied off |
| 15 | DMA-250: IIDR value ([D] 0x2500043B), channel count, frames of channels 16..31 ([D]), trigger inputs present? | as derived; read at probe |
| 16 | DMA-250: BLKSIZE encoding (U15) and whether peripherals raise block or single requests | one unit per request; `kw,trigger-blocks` after confirmation |
| 17 | DMA-250: DONE with auto-restart (U3), flags together with errors (U16), arbitration between channels of equal priority, bound of the APB stalls (U11, they happen with the controller lock held) | rings off by default; any flag combination accepted; priority 0 for all unless the `dmas` cell says more |
| 18 | DMA-250: can the DMAC be powered down by the SoC (DISMINPWR), is boot_en tied high? | kept on while bound; a running channel 0 is stopped at probe |
| 19 | Class: does any consumer need rings, a restart from the callback, different widths per side, peripheral flow control (is a "last" signal wired anywhere) or pause? | no (rings: option; the others not supported, D6, D3, D13, D7) |
| 20 | Class: the longest single transfer of each consumer (sizes `KW_CFG_PL080_LLI`), and how long a controller may take to confirm a stop or to take a debug instruction (`KW_CFG_DMA_TIMEOUT_US`: interrupts are masked that long when it does not answer) | 0 items (4,095 units); 500 us for all polls of one call |
| 21 | Is a 16-byte / one-burst / FIFO loss on a stopped device-to-memory transfer acceptable for every consumer? And a residue that can be one burst too high for a stopped DMA-330 transmit, and approximate on a DMA-250? | yes: consumers switch the peripheral's request off first, and none resumes a stopped transfer |
| 22 | Cortex-M7 with the data cache on, and RISC-V: both paths are compiled (M7) or only written (RISC-V), never run | accepted as "not verified" |
| 23 | PL080: does `DMACRawIntErrorStatus` keep the error of a channel after the channel is disabled, until `DMACIntErrClr` ([A])? How long after the terminal count of the last block does the enabled bit drop? | yes; the handler writes E = 0 and waits up to `KW_CFG_DMA_TIMEOUT_US` |
| 24 | DMA-250: how far off can CH_XSIZE and the address registers of a stopped channel be (the manual says "approximate")? What does the DMAC do with a zero address increment on Normal memory (U4)? Does a context error stop the other channels with STAT_STOPPED alone? | the read-back is passed on as it is; a fixed address always gets Device attributes with burst 1; a context error ends every running transfer with `KW_EIO` |
| 25 | Which memories can a derivative resize, and does the DMA-250 context region lie in a RAM that images use? | the `"context"` entry is moved together with the RAM by the author of the derivative; CR-8 refuses an overlap |

## 11. Changes after the adversarial check

All 24 findings were accepted. D = a decision changed, I = an interface changed.

| Finding | Change | Where |
|---|---|---|
| DMA-01 | `kw_dma_stop()` reports how the transfer ended: `KW_EIO` for an error that was reported or is still pending (each driver reads its error status before it clears it), `left` written only with `KW_OK`, an idle channel answers with its stored result; the pattern of 4.5 takes the outcome from the stop alone and keeps the buffer mapped after `KW_ETIMEOUT` (D, I) | D7, 3.1, 4.1 to 4.5, C10, C18, C19 |
| DMA-02 | the burst of a peripheral transfer is exact: `kw_dma_burst()`, `KW_EINVAL` for any other value, `bursts` / `burst_bytes` in the class structure; the forms of a DMA-330 program follow the consumer's burst (D, I) | D3, 3.1, 4.1, 4.3, C4, C5, C7, C20 |
| DMA-03 | the DMA-330 model takes requests by the handshake of the TRM; a negative control proves that the suite sees an unpaced access | 6.1, 6.3, 6.5 |
| DMA-04 | PL080: a terminal count with the channel still enabled completes the transfer when the channel shows the end of its last block; model knob `TC_LEAD` (D) | D14, 4.2, 6.2, P13 |
| DMA-05 | DMA-330: the residue trusts SARn / DARn only behind the four moves (CPCn), also across the kill | D8, 4.3, C8, D17 |
| DMA-06 | DMA-330, memory to peripheral: a burst that may be loaded and not stored counts as not written; the precision is stated per controller; nothing is called exact for the DMA-250 (D) | D8, 3.1, 4.3, C8, D16, section 10 |
| DMA-07 | invariant 4 and the header say what the code does (a pending completion is consumed by the stop); C9 and S1 count per transfer | 3.1, 4.1, C9, S1 |
| DMA-08 | DMA-250: a context error is cleared first and ends every running transfer with `KW_EIO` | D17, 4.4, 6.4, Q10 |
| DMA-09 | DMA-250: a side with a fixed address always gets Device attributes with burst 1 | D17, 4.4, 6.4, Q1 |
| DMA-10 | the context region against the memories of an image: CR-8, a row in 3.7, a run-time error instead of silence | 3.5, 3.7, 8, 6.9, Q15 |
| DMA-11 | an exception to driver rule 8 is requested (CR-6); `KW_CFG_DMA_TIMEOUT_US` is the budget of all polls of one call, default 500; the bounds in header and option are true (D) | D7, 3.1, 4.1, 4.3, 5, 8 |
| DMA-12 | DMA-330: the program buffers are mapped as the last step that can fail | 4.3, C12, D12 |
| DMA-13 | DMA-330: a `DMAGO` that is not taken in time finds a program that ends at once | D16, 4.3, D4 |
| DMA-14 | PL080: a transfer of one block is never shortened | D11, D14, 4.2, 5, P3 |
| DMA-15 | erratum 756021 with its real mechanism, in the comment and in the model | 4.2, 6.2, P5 |
| DMA-16 | another address = the node deleted and written again | 3.7 |
| DMA-17 | the files whose cells change their meaning are listed and converted in one commit; a warning in the binding; `"cells"` in the three bindings | D1, 2, 3.5, 8, 9 |
| DMA-18 | D1 claims only what holds; the consumer's probe fails when its request is refused; CR-7 (D) | D1, 4.5, 8 |
| DMA-19 | probe refuses r0p0; `KW_CFG_PL330_R0P0` and its code are gone (D) | D16, 3.3, 3.7, 4.3, 5 |
| DMA-20 | a handler returns 1 only for work it did, so a line that cannot be served is masked | 4.1 (invariant 10), 4.2 to 4.4, C12, D19 |
| DMA-21 | a ring callback means "one or more rounds" | D12, 3.1, C14 |
| DMA-22 | the comments of the public functions are complete; `kw_dma_poll()` leaves a controller that is not ready alone; width 8 in text and tests | 3.1 to 3.4, 4.1, C3, C11 |
| DMA-23 | packages, source lists, the size image without a consumer node, trigger lines within 64 levels, master accesses in `tick()` | 6.1, 6.4, 6.5, 6.9, 9 |
| DMA-24 | `kw_devstate` in the class token (gone since thin-layers); CR-1 to CR-5 marked as granted | 3.6, 8 |

Cost on Cortex-M0 with the header defaults: class +94 B, PL080 +110 B, DMA-330 +346 B, DMA-250 +48 B of code; 4 B of
RAM less per DMA-330. The golden programs of 6.7 did not change.
