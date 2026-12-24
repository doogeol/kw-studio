# kw-rtos design, wave 2: class interfaces, bus layers and small subsystems (area `bus-class`)

Clock, I2C master / target, SPI + JEDEC SPI NOR, flash / block interface + partitions, UART + console, SPMI, hardware timer +
system tick source, watchdog, RAM disk.

Reading rules. Tags: **[V]** verified fact of the brief, **[meas]** / **[P]** measured (brief), **[E]** my estimate (no
measurement), **[A]** assumed, **[M]** from memory. Contexts: **T** thread, **I** interrupt handler, **B** boot (the
firmware before its scheduler runs). Sizes are bytes, "x / y" = Cortex-M0 / Cortex-M3, `-Os`. "Foundation" = the four
designs of wave 1 as digested in `briefs/foundation.md`; "AL", "DT", "TB", "MS", "SH" name them. Paths are relative to
`kw-rtos/`. **[meas-f]** (section 7) = measured on single functions as revised. "The first version" is this
document before the adversarial check of wave 2 (findings BC-01 to BC-38); where a rule exists because of a finding, the
text says what went wrong before.

Order of the owner of 2026-12-24 (`SEPARATION.md`): ROM code and BL1 are projects of their own and share nothing with
kw-rtos. This document therefore describes FIRMWARE only; every form for a boot image was removed from it.

Order of the owner of 2026-12-24, 11:20 and 11:24 (thin-layers): a class call is ONE jump through the table that hangs on the device (`dev->api->op`);
the common open, close, read, write and ioctl of devices are gone, and with them every file interface of a class, every `KW_*_IOC_*` number and ten
`KW_CFG_<CLASS>_FILE` options. `thin-layers.md` wins over this document; its section 12 is carried in here and every changed place is marked "(thin-layers)".
Places marked "(13:25)" carry the decisions of `decisions/shared.md` 21, entry 13:25, which win over `thin-layers.md`. Places marked "(INT-n)" carry the
corrections of the integration review of 2026-12-24 (drivers and storage); they win over older text of this document. "(OP-n)": the same for start,
update and operation (lines that must stay whole on the console, the watchdog of a trial start).

Nothing in this document states a fact about real hardware of the owner's chip. The UART, I2C, SPI, SPMI, timer, watchdog and
clock controller IPs are UNKNOWN. Every register of an `x*` driver below belongs to a **model IP** that exists only as a host
model (and as a peripheral of the emulated board); every address and number in a `kwref_*` file is a placeholder.

## 1. Decisions

Each: choice; reason; rejected; cost.

**D1. One shape for every class (foundation section 11), two layers for bus classes.**
A class is `struct kw_<class>_ops` + thin functions that jump through the table of the device, `KW_API(dev, type)->op(dev, ...)` (thin-layers). Classes with a bus core (i2c, spi,
spmi, serial) have two layers: *controller calls* `kw_<class>_ctlr_*()` (one jump, called by the core only, never exported) and the *consumer API* in
`<class>_core.c` (lock, state check, validation, chunking). Headers and drivers have one form.
Reason: drivers stay small because the core does everything that is not register work. Rejected: a
generic bus core with enumeration (out of scope, FRAME 3). Cost: 4 B per operation and device kind (table), one indirect call.

**D2. Unknown controllers: bus layer + host model, and the driver half of the model as a marked "model IP" driver `x<name>`.**
For UART, I2C, SPI, SPMI, timer and watchdog this area writes the class, a behavioural model `tests/models/x<name>_model.c`
with a small register interface *invented for the model*, and the driver `drivers/<class>/x<name>.c` for exactly that model
(`compatible = "kw,placeholder-<kind>"`, the names DT 3.4 already uses: `xuart xi2c xspi xspmi xwdt xtimer`, plus the bus child
`xpmic`). The driver obeys all driver rules, so (a) the class core and every consumer (SPI NOR, console, shell) are tested
unmodified on the host through `kw/reg.h`, (b) the same model objects give the emulated Cortex-M0 board real peripherals,
(c) the placeholder reference boards can be cross-compiled and measured, (d) the file is the worked example for the driver
of the real IP. Each file starts with the banner `MODEL IP: not the peripheral of any chip` and only a board whose root
has `kw,placeholder;` may name it (request R-DT-4). This is a deviation from the letter of FRAME 4 ("no invented
controller driver"): nothing is claimed about hardware, and without a driver the bus layers could only be tested through
mock functions that no real driver would resemble. Rejected: sim drivers that call the model by function (not runnable as
machine code, exempt from lint, bus fault sweeps and interrupt position sweeps impossible); drivers under `tests/` only
(emulator and reference boards could not link them). Cost: 0 in a product image (no node names them).

**D3. Consumer handle = `const struct kw_device *` of the bus + address / chip select / id per call** (foundation 11).
Reason: the generator already emits `cfg->bus` and the number; no second per-consumer object. Only SPI passes a
`const struct kw_spi_config *` (8 B: rate, mode, word size, chip select) because four values would not fit the registers.
Rejected: `dt_spec` structures per consumer (Zephyr): 4 to 8 B more rodata per consumer, a second naming scheme.

**D4. Synchronous operations; the controller driver waits with `kw_drv_wait()`** (blocks when it can, polls otherwise).
Reason: the same operation must work in a thread, before the scheduler and in the fault path; the foundation's
wait primitive already does that. Rejected: start + completion callback + semaphore in the core (Linux SPI / MMC style): a
second code path for polling, about +150 B per class [E], nothing here needs queued transfers.

**D5. One lock per bus: a recursive `kw_drv_mutex_t` in a class-owned structure at the start of the driver's data.**
`struct kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`, `kw_serial_port` are the FIRST member of `struct <driver>_data` of every
controller driver; the class core finds them as `dev->data`. The core tests `kw_dev_is_ready()` BEFORE it touches the lock
(the mutex of a controller that was never probed is not initialised), takes the lock around a whole transfer and tests
again after it (driver rule 6); the driver's `suspend` and `remove` take the same lock through
`kw_<class>_bus_lock()`. A consumer that needs several transfers in one piece takes it too (it is recursive): the SPI NOR
driver holds its bus for a whole program or erase, so partitions of one chip and the file system exclude each other without a
second mutex. The holder of `kw_spi_lock()` transfers with `kw_spi_transfer_held()`, which does not take the lock a second time (thin-layers; I2C and SPMI have no such form:
no consumer holds those buses over several transfers on a fast path). Rejected: a lock in the driver plus one in the core (+32 B RAM per bus); one
global bus lock (a slow erase would stop the I2C bus). Cost: 32 B RAM per bus (size of `kw_mutex_t`), about 40 B of code
per transfer function. Known limit: a thread that is aborted while it holds a bus lock leaves the bus locked (brief 6.13);
see R-MS-1.

**D6. No new result code.** Mapping for all classes (section 3.1). I2C address not acknowledged = `KW_ENODEV` ("not fitted"),
data not acknowledged = `KW_EIO`, arbitration lost = `KW_EAGAIN`, bus stuck = `KW_ETIMEOUT`; SPMI no response / parity / NACK
= `KW_EIO` (a v2.0 write cannot tell "absent" from "error", brief 2.7). Rejected: `KW_ENXIO` (-17): one more code in a file
this area does not own, for a distinction only I2C can make. Cost: a caller cannot tell an absent I2C device from a bus
controller that is not ready; both mean "do not retry".

**D7. No file interface (thin-layers; order of 11:24).** A class has no open, close, read, write or ioctl and no `/dev` path; the ten options `KW_CFG_<CLASS>_FILE` are gone. What an ioctl did is a function of the
class (thin-layers.md 2.4). Consumers, built in or loaded, call the class functions; a module finds its device with `kw_dev_find("<alias>")`. POSIX descriptors 0, 1, 2 use the functions of the serial class. What open and close of a device
file did: the reference to the device is `kw_dev_get()` / `kw_dev_put()` by a module that uses a device of a loadable driver; nobody starts or stops a port: its receive interrupt follows the receive ring and the callback (4.3; INT-07); a watchdog is started and stopped by
`kw_wdt_start()` / `_stop()` only.

**D8. Clock: reference `{device, id}` (foundation), a fixed clock is no device, ONE generic driver `clk_reg` for
register-described clocks.** A `kw,reg-clocks` node is one register block; each child is one clock = optional mux (up to 4
parents) -> optional divider -> optional gate, described by register offset, bit and field from the devicetree (18 B rodata
per clock). Provider table: `enable`, `disable`, `get_rate`, optional `set_rate`. Use count 1 B per clock (two consumers may
share a gate), parents are enabled first. A `kw,critical` clock is an enable that the controller makes at start for the
clock AND every gate on its way to the input, and that `disable` refuses to take back: neither the clock nor a parent it
shares with others is ever gated. `set_rate` programs only the clock's own
divider (highest rate not above the request), `get_rate` reads mux and divider back from the registers. All operations are
short, never block and may be called with interrupts masked (one spinlock). Divider encodings offered: value + 1, power of
two, value itself; any other encoding (tables, update bits, PLLs) needs a driver of the real controller. Rejected: one node
per gate (`#clock-cells = <0>`: 21 B device + state + configuration each); flat cell arrays (unreadable, unchecked);
Linux's prepare / enable split (nothing here sleeps); rate propagation to the parent and run-time re-parenting (unverifiable
without a real tree); gating unused clocks at the end of boot (risk, K6). Cost: 1,022 / 1,014 [P] + about 60 [E] in
firmware (set_rate 204, enable 184, hw_init 150, disable 144, get_rate 140, helpers 200 on M0).

**D9. PLL and clock tree set-up is a board hook, `int kw_board_clock_init(void)`**, defined by a board that sets
`KW_CFG_BOARD_CLOCK_INIT=1`; on every other board the call is an empty inline. (No weak default: its home would have to be
a file that every image links, and the clock class is not compiled on a board whose clocks are all fixed. It is declared
in `kw/board_clock.h`, which needs neither a clock device nor the driver model.) The firmware calls it itself, from
`kw_soc_early_init()`, at EVERY start, whatever the information block at the base of data RAM says (`shared.md` 21, 10:50 A.3; INT-10): a loader
that set the same CPU rate but other peripheral clocks would otherwise give wrong baud rates without a word. The hook first selects a source
that runs in every state of the chip, then programs the tree. `kw_pm_resume()` does not call it (4.14). The
devicetree describes the clocks *as the firmware runs*: the PLL output is a `fixed-clock` whose value is what the
hook programs (one place per board: the hook and the `.dts` line beside it), dividers and muxes behind it are read back by
`clk_reg`. `KW_CFG_CPU_HZ` is the PLL rate. A board without the hook runs on the clock it finds: only there `clk_hz` and flag 5 of the block are read (R-BT-1).
Rejected: an invented PLL driver; a hook that returns Hz (a second place for a rate that the devicetree states); rewriting
`fixed-clock` values at run time (they are rodata). Cost: 0 B of shared code.

**D10. Serial: three mandatory operations (`fifo_fill`, `fifo_read`, `configure`) and three optional interrupt ones
(`rx_irq`, `tx_irq`, `tx_idle`); the driver's handler only tells the core which direction is pending
(`kw_serial_rx_service()`, `kw_serial_tx_service()`), and the core moves the bytes with `fifo_fill` / `fifo_read`** (thin-layers: bulk operations in the place of `poll_in` / `poll_out`).
Both are "try" operations: they move bytes while the hardware takes or has them and never wait. The core calls every operation under the port spinlock. So a driver needs no lock of its own and no lock handling
in its handler, and "is there room / is there a byte" and the access that follows are ONE piece for every user of a
port: threads, handlers, several cores. (In the first version `poll_out` waited and wrote without a lock: two users
could both see the last free FIFO slot, and one byte was lost.) Rejected: Zephyr's interrupt API (10 slots, FIFO fill /
read in every consumer); per-byte up-calls from the driver's handler as in Linux (the driver's loop would have to take
the port lock itself); DMA / block transfers (no IP known). Cost: one indirect call and one lock round trip per 16 bytes, not per byte.

**D11. Serial buffers: `kw_ring` + `kw_sem` inside the port, sizes are two build options, both 0 by default.**
`KW_CFG_SERIAL_RX_RING` = 0: reads poll the hardware FIFO once per tick (enough to type, loses bytes at line rate);
> 0: the handler fills the ring, readers block on a semaphore, or a user callback takes every byte in the handler instead.
`KW_CFG_SERIAL_TX_RING` = 0: a write fills the FIFO and busy-waits for room; > 0: the handler drains the ring. **A write of at most 16 bytes that fits is one piece;
longer writes of two threads to one port may mix at 16-byte borders** (thin-layers; N4 accepted, 13:25; before, one mutex made every write of a thread atomic). The mutex `tx_lock` exists only in a port with a transmit ring, and only a
writer that must wait for the ring, flush and configure take it (without a ring nobody waits for one: INT-07). The receive interrupt of a ready port with interrupt operations is on exactly while
`KW_CFG_SERIAL_RX_RING > 0` or a receive callback is installed; there is no count of users, which a killed program would leave behind (INT-07). Wake-ups: the receive semaphore (maximum 1) is given after EVERY
handler entry that stored a byte, never only on the transition "empty to not empty"; a writer that finds the transmit
ring full is woken when half of it is free. At most 16 bytes are copied per lock hold (`KW_SERIAL_BURST`, was 32): the masked stretch. Rejected: `kw_pipe` (spinlock +
wake per byte in the handler); sizes per device from the devicetree (the binding format has no per-device RAM array:
request not made, all ports share the two sizes); no mutex at all with a count of waiters (lost wake-ups at stop and at kill [T]). Two threads that send framed data over one port need a lock of their own;
for the machine lines on the console there is `kw_serial_write_atomic()` (OP-07; 3.3, 4.3).
Cost: section 7.

**D12. Console = the device of `/chosen/stdout-path` (`KW_DT_CONSOLE`), used through `kw_console_*()`: polled, never
blocking, callable in threads, handlers and boot code, output only, byte-transparent.** A burst of up to 16 bytes takes the port
spinlock once (D10; thin-layers). Only the fault path, `kw_console_fault_putc()`, takes no lock at all: it
tests that the console is ready (a fault handler never touches an unclocked block), switches the transmit interrupt off
and marks the port; `kw_console_fault_end()` returns to normal after a fault that the system survives. No CR / LF
translation in the console or the serial core (the shell and `kw_fault_print()` already send CR LF; uploads are binary,
brief 2.6); the POSIX layer translates the line feed of its standard output itself (thin-layers). A board without `stdout-path`
gets empty inline functions: 0 B; `kw/console.h` includes the generated devicetree header itself, so which half a source
gets cannot depend on its include order. The shell gets an adapter (`kw_shell_serial_io()`, a source of the serial
class) that fills `kw_shell_io_t` and sleeps instead of spinning while the port is not usable. Rejected: a log buffer
drained by a thread (RAM, loses the last lines before a fault); translation in the console (CR CR LF with the shell).

**D13. I2C controller API: one target address per call, 8-byte messages `{buf, len, flags}`, result 0 or negative,
7-bit addresses, repeated START between messages, STOP at the end.** `kw_i2c_transfer(bus, addr, msgs, num)` plus
`kw_i2c_write`, `_read`, `_write_read`. Bus speed is a property of the bus (`clock-frequency`), changeable with
`kw_i2c_set_speed()`. Time limit per message = bus time-out (default 100 ms, `kw_i2c_set_timeout()`) + 9 bit times per
byte. No retry in the core. Controller limits are declared as capability bits and maxima; the core refuses what a
controller cannot do before any bus activity. Rejected: Linux's address per message (12 B messages, every controller must
handle address changes; "same address" is the usual hardware limit [V]); returning the number of messages; 10-bit addresses.

**D14. I2C target (slave) mode: optional (`KW_CFG_I2C_TARGET`, default 0), Linux's five events through ONE callback in
interrupt context, one own address per controller, registered at the class core.** The controller driver enables its
address match and reports events with `kw_i2c_target_event()`. While a target is registered the controller holds a device
reference and refuses `suspend` (`KW_EBUSY`). A target of a module that is unloaded is removed by `kw_i2c_target_purge()` (thin-layers).
Rejected: one callback per event (5 pointers of RAM); buffered target API (STOP can come at any byte, brief 2.3).

**D15. SPI: ONE controller operation, `transfer(dev, cfg, bufs, n)`: configuration by pointer per call, chip select asserted
for exactly the buffers of one call, full duplex per buffer, idle output 0xFF.** A controller compares the CONTENTS of the
configuration (8 bytes) with the copy it last applied and reprograms only on a difference (`kw_spi_cfg_is_new()`): +4 B
RAM per bus against remembering the pointer. The first version compared pointers and so kept a stale chip select, mode
or speed when an object was rewritten in place or when the object of a newly
loaded module landed at the address of an old one. Sequences of several calls are made atomic with `kw_spi_lock()`, and inside it `kw_spi_transfer_held()` transfers without a second lock round trip (thin-layers).
Rejected: `setup` + `xfer`
(per-device state in the controller); a `set_cs` operation and a "hold chip select" flag (no user; a controller that drops
chip select when its FIFO runs empty needs a GPIO class this plan does not have: stated in section 10); idle output 0x00 as Linux
(the existing NOR model and tests expect 0xFF).

(nor-user) A second, optional operation `mem()` takes one whole memory command (opcode, address, dummy clocks, data, lines per phase); the core serves a controller without it through `transfer()` (3.7).

**D16. SPI NOR: one command engine, two transports.** (nor-user: points (a) to (d) and the legacy transport stay; (e), the command set of `spi_nor.c` and the rejections of SFDP and of status register writes are replaced by `nor-user.md`.) `drivers/flash/spi_nor_cmd.h` holds the JEDEC sequences as `static`
functions over three functions the including file supplies (`nor_io()`, `nor_pause()`, `nor_state()`). `spi_nor.c`
instantiates it over the SPI class (devicetree device, class `flash`); `spinor_cb.c` instantiates it over the
`select` / `xfer` callbacks of today's `kw_spinor_t`, whose `kw_spinor_init()` and behaviour stay (FRAME 1; the type gains
one private byte in a place that was padding). Command set unchanged: 9Fh, 05h, 06h, 03h, 02h (256-byte pages), 20h
(4 KiB), 3-byte addresses, at most 16 MiB, capacity from the ID byte. Changes, all within the size budget:
(a) busy waits are limited by TIME (`kw,program-timeout-ms`, `kw,erase-timeout-ms` of the node, defaults 100 and 3000)
and sleep instead of yielding (fixes brief 6.1 and 6.2); the legacy transport with a caller's `wait` hook keeps today's
limit of 4,000,000 polls, because nobody knows how long a hook waits;
(b) detection: an invalid ID is read once more unless the status reads 0xFF, and after a wait of up to ten erase limits
when the status shows a busy chip. So a chip that was reset in the middle of an erase, a 64 KiB one included, or whose
erase ends during the probe, is not taken for absent (6.3). "Stays busy" is `KW_ETIMEOUT`; only "nobody answers" is
`KW_ENODEV`;
(c) bus errors of a real controller are returned;
(d) a program or erase whose wait timed out is remembered, and the next operation looks at the status before it trusts
the chip (a busy chip ignores 03h and the bus reads 0xFF, which a file system would take for data);
(e) three options, off by default: software reset 66h + 99h before the ID (`KW_CFG_SPI_NOR_SOFT_RESET`), fast read 0Bh
(`KW_CFG_SPI_NOR_FAST_READ`) on nodes with `m25p,fast-read`, 64 KiB erase D8h (`KW_CFG_SPI_NOR_ERASE_64K`) on nodes with
`kw,erase-64k`. What the fitted PART can do is a property of its node; whether the code is in the image is the option;
a fast-read node on an image without the option is refused instead of being read with 03h at the wrong speed.
Rejected: SFDP (5Ah): header, parameter header and basic table parsing is
about 250 B [E] and tells nothing the devicetree does not already say for a soldered part: not nearly free; 4-byte
addresses; status register writes (protection); a transport function pointer instead of two instantiations (indirect call
on every command, no inlining). Cost: 854 / 864 [P] + about 70 [E] against 638 / 614 today [meas].

**D17. `KW_CFG_SPI_NOR_READ_ONLY` (default 0) is for a firmware that must not write its NOR:** it removes program, erase and
the busy mark of D16 (d) (about -222 on M3 [meas, brief 5]).

**D18. Storage has three levels, each with one job.** (1) Class operations with the natural unit: `flash` = byte offsets
(NOR), `block` = block numbers (RAM disk), `mmc` = the eMMC area's. (2) The partition functions `kw_part_*()`: a partition is a window onto its
parent, with bounds and read-only checks; they branch on the class of the storage device and call its class function directly (thin-layers: no second table, no
`struct kw_storage_ops`, no glue functions; one jump instead of two). (3) `kw_blockdev_t` (unchanged) for littlefs, made from a partition by
`kw_blockdev_from_partition()`. Units are 32-bit: bytes on NOR (4 GiB), 512-byte blocks on eMMC (2 TiB). Programming
without an erase is part of the contract: on `flash` the result is the AND of old and new data (slot state words), on
other classes the new data. Rejected: `kw_blockdev_t` everywhere (36 B RAM and four
function pointers per device); 64-bit byte offsets (64-bit arithmetic in every storage call); one
storage class for everything (the eMMC host device is of class `mmc` by DT). Cost: partition layer 604 / 548 [P] (only with
`KW_CFG_STORAGE`); the branch replaces the tables at about the same size [E].

**D19. Void (thin-layers).** It described the whole-device files of flash and block devices. A partition is reached with `kw_part_*()`, which refuses a write or erase of a read-only partition with `KW_EPERM`; the
whole-device calls `kw_flash_write()` / `kw_block_write()` are not guarded and never were.

**D20. RAM disk: today's `kw_ramdisk_t` / `kw_ramdisk_init()` stay as they are (`drivers/block/ramdisk.c`, from F3); a
devicetree device `kw,ramdisk` (driver `ramdev`, class `block`, 512-byte blocks) is added**, its memory is an array in the
device data sized by `KW_CFG_RAMDISK_BYTES`. Rejected: memory from `reg` (a bus address is not a host pointer on the sim
board).

**D21. SPMI: three controller operations with the BASE opcode (Linux), a core that chunks, validates and locks.**
`kw_spmi_read / _write` choose the command per chunk and split at 0x100 (an 8-bit burst never crosses it), `kw_spmi_update`
is read-modify-write under one lock, `kw_spmi_command` sends reset / sleep / shutdown / wakeup, seven exact-command calls
exist for register 0 / short / extended / long forms. The slave id carries two flags (bit 7 group, bit 6 "v1.0, no ACK").
No retry (a repeated write may hit a write-one-to-clear register twice). Rejected: Linux's start-address-only rule;
a receive callback for slave-initiated traffic (unknown on this chip; can be appended).

**D22. Timer class = a SoC timer: free-running 32-bit up-counter, one one-shot alarm (absolute count, a past value fires at
once), optional periodic mode; consumer prefix `kw_hwtimer_`** (the kernel already owns `kw_timer_*`).

**D23. The kernel tick stays where AL D24 put it: SysTick per core in `arch/arm`, `mtimecmp` per hart in `arch/riscv`.**
They are per-core CPU peripherals started in core start-up and stopped in idle, needed before any probe; a device and a
table would add an indirect call per tick. This area adds what a board can choose: `/chosen/kw,system-timer` names a
timer-class device, and `drivers/timer/timer_sys.c` builds on it (a) the shared monotonic clock and one-shot alarm that
tickless mode needs on Arm (`kw_soc_clock_ticks()` / `kw_soc_alarm_set()` of AL map to `kw_systimer_ticks()` /
`kw_systimer_alarm_set()`), (b) with `KW_CFG_TICK_FROM_SYSTIMER` the periodic tick of a one-core chip whose CPU has no
SysTick (optional on ARMv6-M [V]). Both are started by ONE explicit call, `kw_systimer_start()`, which `kw_kernel_start()` makes on core 0 before
any core schedules (R-AL-1; INT-02); nothing is started lazily by the first reader (4.11). 64-bit time without a 64-bit division: a
seqlock-protected epoch and a 32-bit division of the distance (a shift when counts per tick is a power of two). This area
also supplies register models of SysTick and CLINT for the emulator and the host. Rejected: SysTick / CLINT as
timer-class devices that feed the kernel (conflicts with AL, slower tick); the kernel time base in counter units
(changes the kernel).

**D24. Delay service = `kw_drv_udelay()` (= `kw_arch_busy_wait()`, AL) everywhere, plus a requested `kw_drv_sleep()` that
sleeps when the caller may block** (R-DT-1). Rejected: counter-based delays through the timer class (needs an IP that is
unknown).

**D25. Watchdog: the table of foundation 11 (`start`, `feed`, `set_timeout`, optional `stop`) + three optional
operations (`get_timeout`, `time_left`, `status`); all times in milliseconds; `status` reports "hardware is counting" and
"the last reset was mine".** Reset cause is a watchdog operation because the bit lives in the watchdog on most IPs [A]; a
SoC with a central reset-cause register answers from its SoC code instead (boot area).

**D26. Feeding is the application's job by default; `KW_CFG_WDT_SERVICE` adds a feeder thread** with a caller-given stack
and priority (a low priority proves that threads get scheduled); `kw_wdt_service_stop()` joins it, so the stack is free
when the call returns. Rejected: feeding from a kernel timer callback (proves only that the tick interrupt runs).

**D27. A watchdog that runs already.** An earlier boot stage may have armed the watchdog before it jumped (boot contract).
The firmware's driver finds the hardware running (`status`), never stops it during `probe`, programs the
devicetree time-out and feeds once. Every watchdog is an early device (DT 4.1.6; INT-03), so this happens in `kw_dev_init(0)`. From then on somebody must feed, and
the rest of the probes can last longer than the time-out (SPI NOR up to 10 x `kw,erase-timeout-ms`, eMMC several seconds): a firmware whose loader may have armed the watchdog
starts the service in `main()`, between `kw_dev_init(0)` and `kw_kernel_start()` (3.12, 4.13).
**In a trial start the running watchdog is the deadline of the trial** (OP-10; boot-firmware F13): until `kw_update_confirm()` nothing of kw-rtos feeds, stops or reprograms it. `kw_wdt_trial_hold()` of the
class says so: the driver's `probe` leaves the hardware as it is, `suspend` answers `KW_EBUSY`, and `kw_wdt_service_start()` and `kw_sup_start()` answer `KW_EPERM`; the application calls them again after the
confirmation. The seconds of the trial therefore cover all probes and the self-test. Without the rule the probe would replace those seconds by the devicetree time-out, which nobody feeds yet, and a feeder would
keep an image alive that hangs before it confirms.

**D28. Suspend / resume per class** (section 4.14): bus controllers finish the running transfer (bus lock) and gate their
clock; the console and a watchdog that cannot stop are `kw,always-on`; a stoppable watchdog that was running is stopped
and started again by its driver on resume; a registered I2C target refuses. A resume assumes that registers are lost.

**D29. Derivatives (FRAME 8a).** Every difference this area knows is data: `reg`, `interrupts`, `clocks`, a property, a flag
`<vendor>,erratum-<name>` or the row list of a clock controller. No class file tests a chip or board name. Table in section
3.15, tests in 6.12.

**D30. Module ABI (thin-layers).** Exports are lines beside the functions, in two groups per class: `<class>` (what a consumer calls, the real copies of the one-jump functions included) and `<class>_drv`
(`kw_<class>_driver_register` + the calls a controller driver makes into the core, inside `#if KW_CFG_DRIVER_MODULES`). A group is in an image exactly when the class core is, so a derivative without a class still links. There is no class token: a consumer
compiles no table and no structure of a driver in, only the argument structures, and those are in the keys of the functions that take them. The table, `struct kw_driver` and the class part of a bus or port,
whose layout follows ring sizes and other board options, are in the key of the registration function,
which only driver modules import. An exported function exists whatever the options are (an option that is off leaves
`return KW_ENOTSUP`).

## 2. Files

`N` new, `M` modified, `MV` moved, `D` deleted. "(int)" = merged by the single integrator.

| | File | Content |
|---|---|---|
| N | `include/kw/drivers/clock.h` | clock class: table, `kw_clkdev_*`, `kw_clk_*` |
| N | `include/kw/board_clock.h` | `kw_board_clock_init()`: the clock hook of the board, or an empty inline (D9) |
| N | `include/kw/drivers/serial.h` | serial class: line settings, table, `kw_uart_*` controller calls, `struct kw_serial_port`, `kw_serial_*` |
| N | `include/kw/console.h` | `kw_console_*`; includes `devicetree_generated.h` itself; empty inlines without `KW_DT_CONSOLE` |
| N | `include/kw/serial_shell.h` | `kw_shell_serial_io()` (3.4) |
| N | `include/kw/drivers/i2c.h` | I2C class: messages, table, bus structure, controller and target API |
| N | `include/kw/drivers/spi.h` | SPI class: configuration, buffers, table, bus structure, API with `kw_spi_transfer_held()` (thin-layers) |
| N | `include/kw/drivers/flash.h` | flash class: table, `kw_flash_*` |
| N | `include/kw/drivers/block.h` | block class: table, `kw_block_*` |
| N | `include/kw/drivers/storage.h` | type shared by the storage classes: `struct kw_storage_geometry` (thin-layers: no `struct kw_storage_ops`) |
| N | `include/kw/storage.h` | partition layer: `kw_part_*`, `struct kw_part_blockdev`, `kw_blockdev_from_partition()`; `kw_storage_sync_all()` for the reset path (INT-01) |
| N | `include/kw/spinor.h` | `kw_spinor_t`, `kw_spinor_init()` taken unchanged out of `kw_fs.h` |
| N | `include/kw/drivers/spmi.h` | SPMI class: opcodes, slave id flags, wire encoder, table, API |
| N | `include/kw/drivers/timer.h` | timer class: table, `kw_hwtimer_*` |
| N | `include/kw/systimer.h` | `kw_systimer_start()`, `kw_systimer_ticks()`, `kw_systimer_alarm_set()` (included by a `kw_soc.h`) |
| N | `include/kw/drivers/watchdog.h` | watchdog class: table, `kw_wdt_*`, service |
| N | `drivers/clock/clock_core.c` | real copies of the one-jump functions, registration, export lines (thin-layers) |
| N | `drivers/clock/clk_reg.c`, `clk_reg.h` | generic register-described clocks; `struct clk_reg_data` |
| N | `drivers/serial/serial_core.c` | port, rings, read / write, the two handler services, `kw_serial_purge()`, export lines (thin-layers) |
| N | `drivers/serial/console.c` | `kw_console_*` (first line `#include "devicetree_generated.h"`, body inside `#if defined(KW_DT_CONSOLE)`) |
| N | `drivers/serial/serial_shell.c` | `kw_shell_serial_io()` (body inside `#if KW_CFG_SHELL`); a source of the serial class, not of the component `shell` |
| N | `drivers/serial/xuart.c`, `xuart.h` | MODEL IP driver; register names, `struct xuart_data` |
| N | `drivers/i2c/i2c_core.c` | lock, validation, helpers, target registry, `kw_i2c_target_purge()`, export lines |
| N | `drivers/i2c/xi2c.c`, `xi2c.h` | MODEL IP driver, controller and target role |
| N | `drivers/none/xpmic.c` | MODEL bus child on I2C (register read / write): example of a consumer device |
| N | `drivers/spi/spi_core.c` | lock, validation, `kw_spi_transfer_held()`, export lines |
| N | `drivers/spi/xspi.c`, `xspi.h` | MODEL IP driver, polled, 8-bit words |
| N | `drivers/flash/flash_core.c` | real copies, registration, export lines |
| N | `drivers/flash/spi_nor_cmd.h` | JEDEC command engine (static functions over `nor_io()` / `nor_pause()`) |
| N | `drivers/flash/spi_nor.c`, `spi_nor.h` | devicetree driver `jedec,spi-nor` over the SPI class; `struct spi_nor_data` |
| N | `drivers/flash/spinor_cb.c` | `kw_spinor_init()` and the `kw_blockdev_t` callbacks over `select` / `xfer` (engine instantiated a second time) |
| N | `drivers/block/block_core.c` | real copies, registration, export lines |
| N | `drivers/block/ramdev.c`, `ramdev.h` | devicetree RAM disk `kw,ramdisk` |
| - | `drivers/block/ramdisk.c` | exists from F3 (DT): `kw_ramdisk_init()` and callbacks, unchanged |
| N | `drivers/spmi/spmi_core.c` | lock, chunking, range checks, update, exact commands, export lines |
| N | `drivers/spmi/xspmi.c`, `xspmi.h` | MODEL IP driver |
| N | `drivers/timer/timer_core.c` | real copies, registration, `kw_hwtimer_us_to_counts()`, export lines |
| N | `drivers/timer/timer_mod.c` | only with `KW_CFG_MODULES`: `kw_hwtimer_set_alarm()` and `_set_periodic()` as modules see them (3.5; thin-layers) |
| N | `drivers/timer/timer_sys.c` | system timer glue (body inside `#if defined(KW_DT_SYSTEM_TIMER)`) |
| N | `drivers/timer/xtimer.c`, `xtimer.h` | MODEL IP driver |
| N | `drivers/watchdog/watchdog_core.c` | real copies, registration, feeder service, export lines |
| N | `drivers/watchdog/xwdt.c`, `xwdt.h` | MODEL IP driver; `struct xwdt_data` |
| N | `subsys/storage/CMakeLists.txt`, `kw_storage.c` | component `storage` (`ENABLE KW_CFG_STORAGE`, `KINDS firmware host`): `kw_part_*`, partition block device |
| N | `dts/bindings/clock/clk_reg.json`, `serial/xuart.json`, `i2c/xi2c.json`, `none/xpmic.json`, `spi/xspi.json`, `flash/spi_nor.json`, `block/ramdev.json`, `spmi/xspmi.json`, `timer/xtimer.json`, `watchdog/xwdt.json` | bindings (3.13) |
| N | `dts/bindings/none/arm_systick.json`, `riscv_clint.json` | `"driver": null`: `arm,armv7m-systick` / `arm,armv6m-systick`, `riscv,clint0` / `sifive,clint0` (facts only) |
| M | `dts/bindings/classes.json` (int) | the nine lines of 3.13 |
| M | `include/kw/kw_config.h` (int) | option block `/* ==== bus-class ==== */` (section 5) |
| M | `include/kw/kw_fs.h` | loses `kw_spinor_t`, `kw_spinor_init()`; gains `#include "kw/spinor.h"` |
| M | `subsys/fs/kw_fs.c` | loses the SPI NOR code (lines 299-438 of today's file); nothing else changes |
| M | `subsys/fs/CMakeLists.txt` (int, in the merge of W5) | component `fs` gains `drivers/flash/spinor_cb.c` (the legacy API has no other home) |
| M | `soc/kwref_arm/soc.dtsi`, `kwref_clocks.h`, derived `soc.dtsi` files (int, with DT, in the merge of W1) | `clkc` becomes `kw,reg-clocks` with one child per `KWREF_CLK_*`; the pinned generator outputs are regenerated in the same commit |
| M | `soc/emu_m0/soc.dtsi`, `boards/sim/board.dts` (int) | nodes of the model IPs the emulator and the host tests use |
| MV | `tests/subsys/fs/test_fs.c` lines 17-147 -> `tests/models/spi_nor_model.c`, `.h` | the chip model, byte for byte, now a shared object; `test_fs.c` includes it (no CHECK changes) |
| N | `tests/models/xuart_model.*`, `xi2c_model.*`, `i2c_regdev_model.*`, `xspi_model.*`, `xspmi_model.*`, `spmi_bus_model.*`, `xtimer_model.*`, `xwdt_model.*`, `clk_reg_model.*`, `systick_model.*`, `clint_model.*` | behavioural models (section 6) |
| N | `tests/drivers/<class>/CMakeLists.txt`, `test_<class>.c`, `<class>.overlay.dts` for `clock serial i2c spi flash block spmi timer watchdog` | host tests (section 6) |
| N | `tests/subsys/storage/CMakeLists.txt`, `test_storage.c`, `storage.overlay.dts` | partition layer |
| N | `tests/drivers/derived/CMakeLists.txt`, `moved.overlay.dts`, `rev.overlay.dts`, `small.overlay.dts` | the class suites again on derived descriptions (6.12) |
| N | `tests/drivers/headers/CMakeLists.txt`, `one_header.c` | every header of section 3 compiled alone (6.11) |

Nothing is deleted. `Makefile` targets are not touched by this area.

## 3. Interfaces

The declarations below are the text of the headers. Every header includes `<stdint.h>`, `<stddef.h>`, `kw/kw_err.h`,
`kw/device.h`, `kw/drv_os.h` and nothing of the kernel beyond what `drv_os.h` brings (`kw/board_clock.h`, `kw/systimer.h` and
`kw/console.h` say what they include). Every
class header has the same parts: constants, argument structures, the table of operations, the class part of a bus;
the one-jump functions (3.1), the API of the class core and, under
`#if KW_CFG_DRIVER_MODULES`, the registration function (thin-layers: no file operations, no token). Each header compiles alone (gate in 6.11; the
texts below were cut out of this document and compiled that way, with and without the optional features, by
arm-none-eabi-gcc for the Cortex-M0 and by the host compiler: `tmp-bus-class-w2/sep/hdr.sh`).

### 3.1 Rules common to all classes

**Result codes** (no new code; `kw/kw_err.h`):

| Code | Meaning in this area |
|---|---|
| `KW_OK` | done completely (functions that return a count say so) |
| `KW_EINVAL` | argument refused before any hardware access: range, alignment, length 0 where not allowed, no such clock / chip select, NULL buffer |
| `KW_ENOTSUP` | the controller or device cannot do this (optional operation absent, word size, zero-length message) |
| `KW_ENODEV` | the device is not ready (unbound, failed, suspended, being removed); I2C: nobody acknowledged the address; NOR: no chip answers |
| `KW_EIO` | the bus or device reported a failure: I2C data not acknowledged, SPMI no response / parity / NACK, flash write enable refused; legacy `kw_spinor_init()`: no chip or a chip that stays busy |
| `KW_ETIMEOUT` | the hardware did not finish in the allowed time (I2C clock held low, flash stays busy, also at probe and for the operation after a wait that timed out, controller never completes, a polled serial write that could not send one byte) |
| `KW_EAGAIN` | nothing available now (non-blocking read); I2C: arbitration lost (the caller may repeat) |
| `KW_EBUSY` | I2C bus busy before START, or a STOP is still owed; target already registered; suspend refused; watchdog cannot be stopped while running; a timer alarm set while a cancel waits; the 256th enable of a clock |
| `KW_EPERM` | write or erase of a read-only partition or device; `kw_wdt_stop()` with `KW_CFG_WDT_NOWAYOUT`; `kw_spi_transfer_held()` without the bus lock; a module's timer alarm without `kw_dev_get()` (thin-layers) |
| `KW_EISR` | the call would have to block and may not (handler, interrupts masked, spinlock held) |

**Firmware without the driver model** (`KW_CFG_DRIVER_MODEL=0`, a small firmware): it has no devices. No source of
`drivers/` that belongs to a class or a node is compiled (R-DT-9), and nothing includes a header of `include/kw/drivers/`: those
have one form, need the driver model and do not test the option. Four headers of this area serve such a firmware too and
compile without the model: `kw/console.h` (then the empty inlines), `kw/board_clock.h`, `kw/spinor.h` and `kw/storage.h` (then `kw_storage_sync_all()` is an empty inline,
so the reset path has no `#if`; of `include/kw/drivers/` it includes `storage.h` only, which holds nothing but one structure; INT-01).

**Three kinds of class functions (thin-layers; DT 3.12, thin-layers.md 2.2).** `KW_THIN` is in `kw/linker.h`: nothing in a module build, `inline __attribute__((always_inline))` in built-in code.

1. *One jump, for consumers*: one prototype line `KW_THIN int kw_x_op(...);` for both views, and under `#ifndef KW_MODULE_BUILD` the body `{ return KW_API(dev, struct kw_x_ops)->op(dev, ...); }`; the class core holds
   `KW_EXPORT_THIN(<class>, kw_x_op);` inside `#if KW_CFG_MODULES`. Built-in code gets two loads and one jump in place, a module calls the real function. Clock `kw_clkdev_enable disable get_rate set_rate` (the first two and the last for driver modules only: 3.14; INT-07); timer `kw_hwtimer_read get_freq set_alarm
   cancel_alarm set_periodic` (for a module two of them are the functions of `timer_mod.c`, 3.5); watchdog `kw_wdt_start feed set_timeout stop get_timeout time_left status`; flash the fourteen `kw_flash_read geometry info write erase protect protection sreg seal sec_read sec_write sec_erase uid cmd` (nor-user); block `kw_block_read write geometry sync`.
2. *One jump, called by a class core only*: `static inline __attribute__((always_inline))` inside `#ifndef KW_MODULE_BUILD`, never exported: `kw_uart_fifo_fill fifo_read configure rx_irq tx_irq tx_idle`, `kw_i2c_ctlr_*`, `kw_spi_ctlr_transfer`, `kw_spmi_ctlr_*`.
3. *Functions with a body in the class core*: real functions for everybody, exported by a line beside them; nothing is wrapped around them.

One-jump functions do not test the state of the device: a class with a core tests in the core, once, under the lock that protects the hardware; a class without one relies on driver rule 6. The user of a device that a loadable driver serves
calls `kw_dev_get()` before its first call and `kw_dev_put()` after its last when the class has no core lock (clock, timer, watchdog, flash, block).

**Registration**, in every `<class>_core.c`:

```c
#if KW_CFG_DRIVER_MODULES
int kw_<class>_driver_register(const struct kw_driver *drv, uint32_t compat) { return kw_driver_register(drv, compat); }
KW_EXPORT_ATTR(<class>_drv, kw_<class>_driver_register, kw_<class>_driver_register, "uses=kw_driver,kw_<class>_ops,<class part>");
#endif
```

In every `<class>_core.c` also, outside every `#if` (0 B; INT-13): a class call on a device that waits for a loadable driver indexes `kw_api_none[]` with the slot of its operation, so no table may be longer than that one.

```c
_Static_assert(sizeof(struct kw_<class>_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");
```

The class part is the structure that a driver embeds first in its data: `kw_serial_port`, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`; clock, timer, flash, block and watchdog have none. A driver has the table
`const struct kw_<class>_ops <driver>_api` with external linkage and `const struct kw_driver kw_drv_<driver> = { .isr, .probe, .remove, .suspend, .resume, .api = &<driver>_api }` (DT 3.12).

### 3.2 Clock: `include/kw/drivers/clock.h`

```c
/* Provider table of a clock controller. `id` is the number of the clock at this controller: the
 * cell of a `clocks = <&controller id>` reference. All four may be called in any context (thread,
 * handler, boot, interrupts masked) and never block; they may busy-wait for a bounded time. */
struct kw_clock_ops {
    /* Mandatory. */
    /* Switch the clock on, its parents first. Counted: n enables need n disables.
     * KW_OK; KW_EINVAL no such clock; KW_ENODEV controller not ready; KW_EBUSY 255 enables;
     * KW_ETIMEOUT it did not start. */
    int      (*enable)(const struct kw_device *dev, uint32_t id);
    /* Undo one enable; the hardware gate closes at the last one. A critical clock keeps the enable
     * that the controller made for it at start: its gate and the gates of its parents never close.
     * KW_OK; KW_EINVAL no such clock, not enabled, or only the floor of a critical clock is left. */
    int      (*disable)(const struct kw_device *dev, uint32_t id);
    /* Present rate in Hz, read from the hardware. 0: unknown or no such clock. */
    uint32_t (*get_rate)(const struct kw_device *dev, uint32_t id);
    /* Optional. */
    /* Program the clock's own divider to the highest rate that is not above hz. Parents are not
     * touched. KW_OK; KW_EINVAL hz is 0, below the lowest rate, or the parent's rate is unknown;
     * KW_ENOTSUP the clock has no divider. */
    int      (*set_rate)(const struct kw_device *dev, uint32_t id, uint32_t hz);
};

/* Controller calls: the operations above through the table of the controller's driver; same
 * results and contexts. kw_clkdev_set_rate() answers KW_ENOTSUP for a NULL slot. A program (module without a
 * driver) can link kw_clkdev_get_rate() only: an enable count has no owner that the unload of a program
 * could ask, while remove() of a driver always runs (3.14, INT-07). */
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id);
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id);
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id);
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->enable(dev, id);
}
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->disable(dev, id);
}
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->get_rate(dev, id);
}
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz)
{
    const struct kw_clock_ops *ops = KW_API(dev, struct kw_clock_ops);
    return ops->set_rate != NULL ? ops->set_rate(dev, id, hz) : KW_ENOTSUP;
}
#endif

/* What a consumer calls, with the reference from its generated configuration (struct kw_clk_ref,
 * kw/device.h). clk->dev == NULL is a fixed clock: it always runs and clk->id is its rate in Hz
 * (0 = the device has no clock). All four: any context. */
/* Switch the clock on (counted). KW_OK (always for a fixed clock); else as the enable operation. */
static inline int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_enable(clk->dev, clk->id);
}
/* Undo one kw_clk_enable(). KW_OK (always for a fixed clock); else as the disable operation. */
static inline int kw_clk_disable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_disable(clk->dev, clk->id);
}
/* Present rate in Hz; 0 = unknown, or the device has no clock. Never fails. */
static inline uint32_t kw_clk_get_rate(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? clk->id : kw_clkdev_get_rate(clk->dev, clk->id);
}
/* Set the rate to the highest one not above hz. Fixed clock: KW_OK if hz is its rate, else
 * KW_ENOTSUP. Else as the set_rate operation. The devices fed by the clock are idle or suspended
 * while it changes, and are configured again afterwards (4.2). */
static inline int kw_clk_set_rate(const struct kw_clk_ref *clk, uint32_t hz)
{
    if (clk->dev == NULL) {
        return hz == clk->id ? KW_OK : KW_ENOTSUP;
    }
    return kw_clkdev_set_rate(clk->dev, clk->id, hz);
}

#if KW_CFG_DRIVER_MODULES
/* What a loadable clock driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_clock_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

`include/kw/board_clock.h` (declared apart from the class: SoC code calls the hook before any device exists, and a firmware
without the driver model needs it too):

```c
#include "kw/kw_config.h"
#include "kw/kw_err.h"

/* Board hook: bring the chip's oscillators, PLLs and clock tree to the state the devicetree of the
 * firmware describes. Called by kw_soc_early_init() at every start of a firmware whose board has the
 * hook, whatever the information block says. It first selects a source that runs in every state the
 * chip can be in (reset state, any tree a loader left), then programs the tree that the devicetree
 * describes. Not called by kw_pm_resume(). Boot context, one core, interrupts masked. KW_OK or a
 * negative code (the caller stops the boot). A board that has the hook sets KW_CFG_BOARD_CLOCK_INIT=1 and defines the function; on every other
 * board the call is the empty inline (0 B, no weak symbol whose home would have to be linked into
 * every image). */
#if KW_CFG_BOARD_CLOCK_INIT
int kw_board_clock_init(void);
#else
static inline int kw_board_clock_init(void) { return KW_OK; }
#endif
```

`drivers/clock/clk_reg.h` (the generated `struct clk_reg_cfg` and its row type come from the binding, 3.13):

```c
#include "kw/dtcfg/clk_reg.h"       /* generated: struct clk_reg_cfg, the row type, CLK_REG_CLOCKS_F_*, CLK_REG_CLOCKS_MAX */
#ifndef CLK_REG_CLOCKS_MAX          /* until the generator emits it (R-DT-6): probe answers KW_ENOSPC above this */
#define CLK_REG_CLOCKS_MAX  64u
#endif

#define CLK_REG_NO_REG      0xFFFFu     /* row member *_reg: the clock has no such part */
#define CLK_REG_PARENT_IN0  255u        /* row member parent*: input clock 0 of the controller (cfg->res.clk) */
#define CLK_REG_PARENT_IN1  254u        /* input clock 1 (cfg->in1); other values: row number of the parent */
#define CLK_REG_NO_SELECT   255u        /* row member mux_sel: leave the mux as it is */

struct clk_reg_data {
    kw_drv_spin_t lock;                             /* gate registers and use counts */
    uint8_t count[CLK_REG_CLOCKS_MAX];              /* enables per clock. The size is generated: the largest clock
                                                     * table of the image (R-DT-6) */
};
/* Mux selections, then the chains of critical clocks (probe) or of every counted clock (resume);
 * re-runnable. KW_OK, or the error of a critical clock's enable. Boot or thread. */
int clk_reg_hw_init(const struct kw_device *dev);
```

### 3.3 Serial: `include/kw/drivers/serial.h`

```c
/* Line settings: 8 bytes, no padding. */
struct kw_uart_config {
    uint32_t baud;                  /* bits per second */
    uint8_t  data_bits;             /* 5..8; every driver supports 8 */
    uint8_t  parity;                /* KW_UART_PARITY_* */
    uint8_t  stop_bits;             /* 1 or 2 */
    uint8_t  flow;                  /* KW_UART_FLOW_* */
};
#define KW_UART_PARITY_NONE 0u
#define KW_UART_PARITY_ODD  1u
#define KW_UART_PARITY_EVEN 2u
#define KW_UART_FLOW_NONE   0u
#define KW_UART_FLOW_RTSCTS 1u

/* Receive status of one byte (*status of fifo_read, argument of the receive callback). */
#define KW_UART_RX_FRAME    0x01u   /* framing error */
#define KW_UART_RX_PARITY   0x02u   /* parity error */
#define KW_UART_RX_BREAK    0x04u   /* break condition (the byte is 0) */
#define KW_UART_RX_OVERRUN  0x08u   /* at least one byte before this one was lost in the hardware */

/* (thin-layers) The first three are mandatory. fifo_fill and fifo_read are "try" operations: they move bytes while the
 * hardware takes or has them, never wait and take no lock. The serial core calls every operation with the port lock held
 * (interrupts masked), so a status check and the access behind it cannot be torn apart by another user; the fault path
 * calls fifo_fill and tx_irq directly. */
struct kw_serial_ops {              /* mandatory-ops 3 */
    /* Put bytes into the transmit FIFO while it has room; returns how many (0: no room). Never waits. Port lock held. */
    uint32_t (*fifo_fill)(const struct kw_device *dev, const uint8_t *buf, uint32_t len);
    /* Take bytes out of the receive FIFO until it is empty, len is reached, or a byte came with a KW_UART_RX_* flag: that byte
     * is the last one stored and *status holds its flags (else 0). Returns how many. Port lock held. */
    uint32_t (*fifo_read)(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status);
    /* Apply line settings. KW_OK; KW_ENOTSUP for a setting the IP lacks; KW_EINVAL baud 0 or not
     * reachable within 3 %. Port lock held: short, never waits. */
    int  (*configure)(const struct kw_device *dev, const struct kw_uart_config *cfg);
    /* Optional, all three or none (an IP without interrupts has none). tx_irq(dev, 0) also by the fault path without the lock. */
    void (*rx_irq)(const struct kw_device *dev, int on);        /* on != 0: handler entered while received bytes or errors wait */
    void (*tx_irq)(const struct kw_device *dev, int on);        /* on != 0: handler entered while the transmit FIFO has room */
    int  (*tx_idle)(const struct kw_device *dev);               /* 1: transmit FIFO and shift register are empty; 0: not yet */
};
#define KW_SERIAL_BURST 16u         /* bytes per lock hold (was 32): the masked stretch */

#ifndef KW_MODULE_BUILD
/* Controller calls of the serial core and of console.c: one jump, port lock held (the fault path excepted). */
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_fill(dev, buf, len);
}
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len,
                                                                        uint32_t *status)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_read(dev, buf, len, status);
}
static inline __attribute__((always_inline)) int kw_uart_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    return KW_API(dev, struct kw_serial_ops)->configure(dev, cfg);
}
/* kw_uart_rx_irq(dev, on), kw_uart_tx_irq(dev, on), kw_uart_tx_idle(dev): the same one line with
 * their slot; the core calls them only on a port with KW_SERIAL_PF_IRQ. */
#endif

/* Handler-context callback for received bytes: status = KW_UART_RX_* of this byte. Runs in the
 * interrupt handler with no lock held (all handlers of one priority level share 184 B of stack in the
 * small profile, 4.11): store the byte and return. It must not call kw_serial_set_rx_callback(). */
typedef void (*kw_serial_rx_cb_t)(void *arg, uint8_t c, uint32_t status);

/* Class part of a port: FIRST member of struct <driver>_data of every serial driver. Written by
 * the serial core only. 32 B without rings; the receive ring adds 48 B + its size, the transmit ring
 * 80 B + its size (INT-07). What it holds (the receive callback, the settings in force) ends with the
 * binding: the data of a loadable driver is zeroed before every probe (INT-06). */
struct kw_serial_port {
    kw_drv_spin_t  lock;            /* everything below except tx_lock and panic, and EVERY access to the hardware
                                     * (fifo_fill, fifo_read, configure, rx_irq, tx_irq) */
    kw_serial_rx_cb_t rx_cb;        /* NULL: received bytes go to the ring (or are polled) */
    void    *rx_arg;
    struct kw_uart_config cfg;      /* settings in force */
    uint16_t rx_overruns;           /* bytes lost in the hardware (KW_UART_RX_OVERRUN seen) */
    uint16_t rx_dropped;            /* bytes lost because the receive ring was full */
    uint16_t rx_errors;             /* bytes with framing or parity error, and breaks */
    uint8_t  flags;                 /* KW_SERIAL_PF_*; under the lock */
    uint8_t  panic;                 /* 1 between kw_console_fault_putc() and _fault_end(): written by plain stores of
                                     * the fault path (a byte of its own, so no lock is needed), read under the lock */
    uint8_t  tx_wait;               /* a writer waits for room in the transmit ring: set by the holder of tx_lock, cleared by the
                                     * service when it gives the token; under the lock */
#if KW_CFG_SERIAL_RX_RING > 0
    kw_sem_t  rx_sem;               /* maximum 1; given after every handler entry that stored a byte */
    kw_ring_t rx_ring;
    uint8_t   rx_buf[KW_CFG_SERIAL_RX_RING];
#endif
#if KW_CFG_SERIAL_TX_RING > 0
    kw_drv_mutex_t tx_lock;         /* taken only by a writer that must wait for the ring, by flush and configure; suspend / remove
                                     * pass through it (thin-layers; only with a ring: INT-07) */
    kw_sem_t  tx_sem;               /* maximum 1; given when a waiting writer finds half of the ring free */
    kw_ring_t tx_ring;
    uint8_t   tx_buf[KW_CFG_SERIAL_TX_RING];
#endif
};
#define KW_SERIAL_PF_IRQ    0x01u   /* the driver has the three interrupt operations */
#define KW_SERIAL_PF_IN_CB  0x02u   /* the handler is delivering bytes to a receive callback */

/* ---- what a serial driver calls ---- */
/* probe, after the block is clocked: initialise the class part (the driver core zeroed the data)
 * and apply cfg with the driver's configure; with a receive ring switch the receive interrupt on (the
 * line of the device is still off). KW_OK or the result of configure. Boot or thread. */
int  kw_serial_port_init(const struct kw_device *dev, const struct kw_uart_config *cfg);
/* resume, after the block is clocked again: apply the settings that were in force (not the
 * devicetree's), switch the receive interrupt on if there is a receive ring or a callback,
 * the transmit interrupt if the ring holds bytes. Kernel objects and the callback are kept.
 * KW_OK or the result of configure. Thread. */
int  kw_serial_port_resume(const struct kw_device *dev);
/* First step of suspend and remove (the driver core has set the state to "stopping"): both
 * interrupts off; every blocked reader and writer wakes and returns KW_ENODEV; when it returns no
 * thread is inside a write and no context touches the hardware through the core any more, so the
 * driver may switch the block and its clock off. Thread; may block with a transmit ring (it passes
 * through the waiting writers' lock). */
void kw_serial_port_stop(const struct kw_device *dev);
/* From the interrupt handler when received bytes wait and the receive interrupt is enabled: takes
 * up to KW_SERIAL_BURST bytes out of the hardware with fifo_read and hands them to the callback or the ring. The
 * caller holds no lock. */
void kw_serial_rx_service(const struct kw_device *dev);
/* From the interrupt handler when the transmit FIFO has room and the transmit interrupt is
 * enabled: moves up to KW_SERIAL_BURST bytes from the transmit ring to the hardware with fifo_fill and switches
 * the transmit interrupt off when the ring is empty. The caller holds no lock. */
void kw_serial_tx_service(const struct kw_device *dev);

/* ---- consumer API ---- */
/* Nobody starts or stops a port (INT-07): with a receive ring it receives from its probe on, without
 * one it receives into its hardware FIFO, and with a callback the bytes go there. */
/* Read 1..len bytes. Returns as soon as at least one byte is there, with as many as are there.
 * timeout in ticks: KW_NO_WAIT, n, KW_FOREVER. A ring holds what arrived since probe or since the
 * last read; a reader that wants only new bytes first reads with KW_NO_WAIT until KW_EAGAIN. Without a
 * ring the call polls the hardware FIFO once per tick. Returns the count (>= 1); KW_EAGAIN (KW_NO_WAIT and nothing
 * there); KW_ETIMEOUT; KW_ENODEV (not ready, or stopped while waiting); KW_EISR (would block in a
 * context that may not); KW_EINVAL (len 0; a receive callback is installed, also when that happens
 * while the call waits). Thread; boot and handler with KW_NO_WAIT. */
int  kw_serial_read(const struct kw_device *dev, void *buf, uint32_t len, uint32_t timeout);
/* Write len bytes (thin-layers). len 0: returns 0. A write of at most KW_SERIAL_BURST bytes that fits
 * is one piece; longer writes of two threads may mix at borders of 16 bytes, so threads whose longer
 * messages must stay whole take a mutex of their own around the call (13:25). A thread blocks while the
 * transmit ring is full; without a ring, or in a caller that cannot wait (handler, boot, interrupts
 * masked), the call polls: it first moves the ring into the hardware, then its own bytes, so nothing
 * is lost and the order holds. Returns the number of bytes sent or queued: len, or fewer when the port
 * was stopped meanwhile or the transmitter took nothing for 20 ms; KW_ENODEV not ready; KW_ETIMEOUT not
 * even one byte could be sent; KW_EINVAL len above 0x7FFFFFFF. Any context except a fault handler. */
int  kw_serial_write(const struct kw_device *dev, const void *buf, uint32_t len);
/* kw_serial_write() for a line that must stay whole (OP-07): parameters and results of that call, but calls of THIS
 * function by threads never mix with each other: one mutex around the whole write. Bytes of other writers (a plain
 * kw_serial_write(), a handler, the fault output) may still fall in between. In a caller that cannot block it is
 * kw_serial_write(). Log lines, status lines and the shell stream use it. Not exported. */
int  kw_serial_write_atomic(const struct kw_device *dev, const void *buf, uint32_t len);
/* Send len bytes polled: bypasses the transmit ring, never blocks, may interleave with a thread's
 * output, takes the port spinlock once per burst of at most KW_SERIAL_BURST bytes (thin-layers). A byte for which the
 * transmitter has no room for 20 ms (flow control) ends the call. Returns the number of bytes sent
 * (0..len); nothing is sent on a device that is not ready. Any context except a fault handler. */
uint32_t kw_serial_write_polled(const struct kw_device *dev, const void *buf, uint32_t len);
/* Wait until everything written has left the shift register, at most timeout_ms (<= 60000).
 * KW_OK; KW_ETIMEOUT; KW_ENODEV; KW_EINVAL; KW_ENOTSUP a driver without interrupt operations
 * cannot tell. Thread. */
int  kw_serial_flush(const struct kw_device *dev, uint32_t timeout_ms);
/* Change the line settings; waits for the transmitter to drain first (at most 100 ms).
 * KW_OK; KW_ENOTSUP; KW_EINVAL; KW_ENODEV. Thread. */
int  kw_serial_configure(const struct kw_device *dev, const struct kw_uart_config *cfg);
/* Install (cb != NULL), replace or remove (cb == NULL) the receive callback. While one is installed
 * every received byte goes to cb in the handler and kw_serial_read() returns KW_EINVAL. When the
 * call returns, the previous callback is not running and will not be called again, and no callback
 * is ever called with another one's argument: the call waits for a handler that is still inside
 * the previous one (at most one handler entry). Needs a driver with interrupt operations:
 * KW_ENOTSUP otherwise. KW_OK; KW_ENODEV. Thread or boot; never from the callback itself. */
int  kw_serial_set_rx_callback(const struct kw_device *dev, kw_serial_rx_cb_t cb, void *arg);
/* Bytes waiting in the receive ring (0 without a ring). Never fails. Any context. */
uint32_t kw_serial_rx_avail(const struct kw_device *dev);

/* Copy of the settings in force, taken under the port lock (thin-layers). KW_OK; KW_ENODEV. Thread or boot. */
int  kw_serial_get_config(const struct kw_device *dev, struct kw_uart_config *cfg);
struct kw_uart_stats {              /* 8 bytes: counters since probe, not cleared */
    uint16_t rx_overruns;
    uint16_t rx_dropped;
    uint16_t rx_errors;
    uint16_t reserved;              /* 0 */
};
/* (thin-layers) KW_OK; KW_ENODEV. Thread or boot. */
int  kw_serial_get_stats(const struct kw_device *dev, struct kw_uart_stats *st);
#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge() (thin-layers): removes every receive callback whose function or
 * argument lies in [lo, hi), as kw_serial_set_rx_callback(dev, NULL, NULL) does. Returns their number. Thread. */
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
#endif
#if KW_CFG_DRIVER_MODULES
/* What a loadable serial driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_serial_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

Readers: a byte is delivered to exactly one reader. When two threads read one port, which of them gets a byte is not
defined; the fd 0 policy between the shell and a program is the POSIX area's (R-PX-2).

### 3.4 Console: `include/kw/console.h`, shell adapter

```c
#include "devicetree_generated.h"   /* FIRST line: KW_DT_CONSOLE below decides which half of this header a source
                                     * gets. Without this include a source that had not included the generated
                                     * header itself would silently get the empty inlines and lose all its output */
#include <stdint.h>                 /* the generated header does not bring it without the driver model */
#include "kw/kw_config.h"

#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)   /* /chosen/stdout-path names a serial device */
#include "kw/drivers/serial.h"
/* Send one byte, polled: returns when the byte is in the transmit FIFO; a byte for which the FIFO
 * has no room for 20 ms (flow control, dead line) is dropped. It takes the port
 * spinlock once (never a mutex: it does not block). No
 * translation ('\n' stays '\n'). Any context except a fault handler and the operations of the
 * console's own driver: thread, handler, boot, interrupts masked. Before the console is up, after
 * it failed and while it is suspended the byte is dropped. */
void kw_console_putc(char c);
/* The same for len bytes, in bursts of up to KW_SERIAL_BURST per lock hold (thin-layers) / for a string up to its NUL. */
void kw_console_write(const char *buf, uint32_t len);
void kw_console_puts(const char *s);
/* Output function for kw_fault_print(info, kw_console_fault_putc, NULL). Takes NO lock. Does
 * nothing while the console is not ready (not probed yet, failed, suspended). On first use it
 * switches the transmit interrupt of the console off and marks the port: from then on the transmit
 * ring is left alone and every output is polled, until kw_console_fault_end(). Fault handler only. */
void kw_console_fault_putc(void *ctx, char c);
/* End what kw_console_fault_putc() began, for a fault that the system survives
 * (KW_FAULT_KILL_THREAD): the transmit ring is used again; what it still holds goes out with the
 * next write or flush. Takes no lock, touches no hardware. Fault handler (the fault hook, before it
 * returns) or thread. */
void kw_console_fault_end(void);
#else                               /* no console on this board, or no driver model: 0 bytes */
static inline void kw_console_putc(char c) { (void)c; }
static inline void kw_console_write(const char *buf, uint32_t len) { (void)buf; (void)len; }
static inline void kw_console_puts(const char *s) { (void)s; }
static inline void kw_console_fault_putc(void *ctx, char c) { (void)ctx; (void)c; }
static inline void kw_console_fault_end(void) { }
#endif
```

The console needs no call of its own to come up: `kw_dev_init(0)` probes it before the scheduler
runs. It is output only; whoever reads the port uses `kw_serial_read()`, which with `KW_NO_WAIT` also works before the
scheduler runs.

A module source must not include `kw/console.h`: the header needs the firmware's `devicetree_generated.h`, which a module
build does not have. A module writes with `kw_serial_write()` on a device from `kw_dev_find()`, or with POSIX (thin-layers).

`include/kw/serial_shell.h` (new; implemented by `drivers/serial/serial_shell.c`, a source of the serial CLASS, body inside
`#if KW_CFG_SHELL`). The adapter lives with the class it calls, not in the component `shell`: the
shell component is also part of host test sets that have no devicetree and therefore no serial core, and a derivative
without any serial device must not keep a reference to `kw_serial_*` either.

```c
#include "kw/kw_shell.h"
#include "kw/device.h"

/* Fill io so that a shell talks over a serial device.
 * getc: kw_serial_read() of one byte with the shell's time-out in ticks. A time-out (KW_ETIMEOUT, or
 * KW_EAGAIN of a call that does not wait) returns its negative code at once. Any other failure (KW_ENODEV: the port is suspended, removed or failed;
 * KW_EINVAL: a receive callback is installed) is returned only after a sleep of 100 ms (at least one
 * tick), because the shell calls getc again immediately and would otherwise spin at its priority,
 * for example against the thread that is suspending the system.
 * putc and write (a line in one piece, systems.md R-SH-2): kw_serial_write_atomic() (OP-07).
 * KW_OK, also for a port that is not ready: getc then answers as above (INT-07). Thread or boot.
 * Typical: kw_shell_serial_io(&io, KW_DT_CONSOLE); kw_shell_init(&sh, &io); kw_shell_start(...). */
int kw_shell_serial_io(kw_shell_io_t *io, const struct kw_device *dev);
```

### 3.5 Timer: `include/kw/drivers/timer.h`, `include/kw/systimer.h`

```c
/* Alarm callback: interrupt handler context, no lock held; it may call kw_hwtimer_set_alarm(),
 * _set_periodic() and _cancel_alarm() of the same device. */
typedef void (*kw_hwtimer_cb_t)(void *arg);

/* A hardware timer: a free-running up-counter modulo 2^32 that runs while the device is ready, one
 * alarm. A driver of a narrower or down-counting IP presents this view. */
struct kw_timer_ops {
    /* Mandatory. */
    /* Present count. Any context, lock-free. */
    uint32_t (*read)(const struct kw_device *dev);
    /* Counts per second (after the prescaler); constant while the device is ready. Any context. */
    uint32_t (*get_freq)(const struct kw_device *dev);
    /* One-shot alarm: cb(arg) runs once in the handler when the counter reaches `count`, never
     * before. A count that is 0 to 2^31 - 1 steps behind the counter has passed: the callback is
     * then called as soon as possible (through the interrupt, never from inside this call).
     * Replaces a pending alarm or the periodic mode. KW_OK; KW_EINVAL cb NULL; KW_EBUSY a
     * cancel_alarm() is waiting for the running callback (nothing is armed); KW_ENODEV. Any context. */
    int (*set_alarm)(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
    /* Cancel alarm or periodic mode. When it returns the callback is not running on another core
     * and will not be called again, also if the callback was about to arm the next alarm. KW_OK
     * (also when nothing was pending). Thread, boot, or the alarm callback itself; NOT any other
     * handler (it could not wait for a callback that runs on another core). */
    int (*cancel_alarm)(const struct kw_device *dev);
    /* Optional. */
    /* cb(arg) every `period` counts (>= 2), first after one period, without drift. Replaces a
     * pending alarm. KW_OK; KW_EINVAL; KW_EBUSY as set_alarm; KW_ENODEV. Any context. */
    int (*set_periodic)(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
};

/* Consumer calls: the operations above through the table of the device's driver; same results and contexts. */
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev);
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev);
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev);
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev) { return KW_API(dev, struct kw_timer_ops)->read(dev); }
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_timer_ops)->get_freq(dev);
}
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev, count, cb, arg);
}
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev);
}
/* KW_ENOTSUP when the driver has no periodic mode (NULL slot). */
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);
    return ops->set_periodic != NULL ? ops->set_periodic(dev, period, cb, arg) : KW_ENOTSUP;
}
#endif

/* Microseconds -> counts of this timer, rounded up; saturates at 0x7FFFFFFF. Exact for every
 * frequency, 32-bit arithmetic only (4.10: seven divisions by constants, no 64-bit division).
 * Thread, boot or handler; set-up code, not a fast path on a Cortex-M0. */
uint32_t kw_hwtimer_us_to_counts(const struct kw_device *dev, uint32_t us);

#if KW_CFG_DRIVER_MODULES
/* What a loadable timer driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_timer_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* What a module gets under the names kw_hwtimer_set_alarm and kw_hwtimer_set_periodic (timer_mod.c, KW_EXPORT_AS;
 * thin-layers): KW_EPERM unless the module that contains cb holds the device (kw_dev_get(); IP-1); else the hold is marked and the table
 * call is made. Unloading the module cancels the alarm of every marked hold (kw_dev_cb_purge()). */
int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
#endif
```

`include/kw/systimer.h` (includes `<stdint.h>` only; a `kw_soc.h` includes it):

```c
/* The kernel's shared time base on top of the timer device of /chosen/kw,system-timer
 * (drivers/timer/timer_sys.c). A SoC whose tickless clock, or whose tick, is that device writes in
 * its kw_soc.h (assembly sources include that file too, so the C part stands behind the guard):
 *
 *     #ifndef __ASSEMBLER__
 *     #include "kw/systimer.h"
 *     #endif
 *     #define KW_SOC_HAS_SHARED_COUNTER 1
 *     #define kw_soc_clock_start()      kw_systimer_start()
 *     #define kw_soc_clock_ticks()      kw_systimer_ticks()
 *     #define kw_soc_alarm_set(tick)    kw_systimer_alarm_set(tick)
 */
/* Start the time base. Called ONCE by kw_kernel_start() on core 0, through kw_soc_clock_start(), in an
 * image with KW_CFG_TICKLESS or KW_CFG_TICK_FROM_SYSTIMER: boot context, interrupts masked, before core 0
 * goes online (R-AL-1, INT-02). kw_dev_init(0) must have run before kw_kernel_start(), else
 * kw_fatal_hook(5, NULL). main() may have released the other cores already: none schedules and none reads
 * the clock before core 0 is online (shared.md 10 rule 3). Without KW_CFG_TICK_FROM_SYSTIMER it starts the shared clock; with it (one core, not tickless) it makes
 * the timer device call kw_tick_isr() KW_CFG_TICK_HZ times per second. No result: it stops the boot
 * with kw_fatal_hook(5, NULL) when the timer device is not ready, when its rate is no multiple of
 * KW_CFG_TICK_HZ, or when it lacks the periodic mode that the tick needs. */
void     kw_systimer_start(void);
/* Ticks (1 / KW_CFG_TICK_HZ s) since kw_systimer_start(); 0 before it. Monotonic, the same on all
 * cores. Any context, takes no lock (readers retry while a writer updates the epoch). */
uint64_t kw_systimer_ticks(void);
/* Arrange for kw_alarm_isr() to run at `tick` (on core KW_CFG_IRQ_CORE, which wakes the others).
 * All ones cancels; a tick that has passed fires at once; an alarm set before kw_systimer_start()
 * is kept and armed by it. Called with the kernel lock held, any core. */
void     kw_systimer_alarm_set(uint64_t tick);
```

### 3.6 I2C: `include/kw/drivers/i2c.h`

```c
/* One message of a transfer: 8 bytes. A transfer is START, message 0, repeated START, message 1,
 * ..., STOP; every message begins with the address byte. */
struct kw_i2c_msg {
    uint8_t *buf;                   /* data to send, or room for the data to receive */
    uint16_t len;                   /* bytes; 0 = address only (needs KW_I2C_CAP_ZERO_LEN) */
    uint8_t  flags;                 /* KW_I2C_M_* */
    uint8_t  reserved;              /* 0 */
};
#define KW_I2C_M_WRITE 0x00u        /* controller -> target */
#define KW_I2C_M_READ  0x01u        /* target -> controller; the controller answers the last byte with NACK */

/* What a controller can do, told to the core in kw_i2c_bus_init(). */
#define KW_I2C_CAP_ZERO_LEN 0x01u   /* messages of length 0 */
#define KW_I2C_CAP_RECOVER  0x02u   /* has the recover operation */
#define KW_I2C_CAP_TARGET   0x04u   /* can act as a target */

/* Target (slave) mode events, values as in Linux. Delivered to the target's callback in interrupt
 * context (see kw_i2c_target_cb_t for what the callback may do). */
#define KW_I2C_TARGET_READ_REQUESTED  0u  /* own address + read: *val = first byte to send. Return ignored */
#define KW_I2C_TARGET_WRITE_REQUESTED 1u  /* own address + write, no data yet. Return 0, or a negative value:
                                           * the bytes that follow are answered with NACK until STOP */
#define KW_I2C_TARGET_READ_PROCESSED  2u  /* the previous byte is out, *val = next byte. It may never be sent
                                           * (the controller prefetches): keep it until STOP. Return ignored */
#define KW_I2C_TARGET_WRITE_RECEIVED  3u  /* *val = received byte. Return 0 = ACK, negative = NACK */
#define KW_I2C_TARGET_STOP            4u  /* STOP or repeated START ended the exchange: reset your state */
/* The one callback of a target. It runs in the interrupt handler of the controller, with interrupts
 * masked and possibly with the driver's handler lock held: return quickly and do NOT call any
 * kw_i2c_* function of the same bus from it. */
typedef int (*kw_i2c_target_cb_t)(void *arg, uint32_t event, uint8_t *val);

struct kw_i2c_ops {
    /* Mandatory. Called by the core with the bus lock held and the arguments checked. */
    /* Run the whole transfer for the 7-bit address addr. Each message may take
     * kw_i2c_msg_timeout_us() at most. KW_OK all messages done; KW_ENODEV address not acknowledged;
     * KW_EIO data byte not acknowledged; KW_EAGAIN arbitration lost; KW_EBUSY bus not free before
     * START; KW_ETIMEOUT. After any result but KW_EAGAIN the controller has sent STOP. If it could
     * not (the clock line is held) it has released the bus lines, and the next transfers return
     * KW_EBUSY until its STOP went out (it tries first thing in every transfer) or recover() freed
     * the bus. Thread or boot. */
    int (*xfer)(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
    /* Program the bus speed: the highest SCL rate the IP can make that is not above hz.
     * KW_OK; KW_EINVAL below what the IP can do. Thread or boot. */
    int (*set_speed)(const struct kw_device *dev, uint32_t hz);
    /* Optional. */
    /* Free a bus that a target holds (SDA low): up to 9 clock pulses, then STOP.
     * KW_OK the bus is free; KW_ETIMEOUT it is still held. Thread or boot. */
    int (*recover)(const struct kw_device *dev);
    /* Start / stop answering to the 7-bit address own_addr; events go to kw_i2c_target_event().
     * KW_OK; KW_EINVAL. Thread. NULL in a driver or image without target mode. */
    int (*target_enable)(const struct kw_device *dev, uint16_t own_addr);
    int (*target_disable)(const struct kw_device *dev);
};

/* Class part of a bus: FIRST member of struct <driver>_data of every I2C controller driver. */
struct kw_i2c_bus {
    kw_drv_mutex_t lock;            /* one transfer at a time (recursive) */
    uint32_t hz;                    /* speed in force */
    uint16_t timeout_ms;            /* allowance per message beyond its own bit times; default KW_CFG_I2C_TIMEOUT_MS */
    uint16_t byte_us;               /* 9 bit times in microseconds, rounded up (hz >= KW_I2C_MIN_HZ: fits) */
    uint16_t max_len;               /* longest message of the controller; 0 = 65535 */
    uint8_t  max_msgs;              /* most messages per transfer; 0 = no limit */
    uint8_t  caps;                  /* KW_I2C_CAP_* */
#if KW_CFG_I2C_TARGET
    kw_i2c_target_cb_t target_cb;   /* NULL: no target registered */
    void    *target_arg;
#endif
};
#define KW_I2C_MIN_HZ 138u          /* below it 9 bit times do not fit byte_us: refused by the core */

/* For controller drivers: time limit of one message of len bytes in microseconds, timeout_ms +
 * (len + 1) x 9 bit times (at most 60,000,000 + 65,536 x 65,535: fits 32 bits). Any context. */
static inline uint32_t kw_i2c_msg_timeout_us(const struct kw_i2c_bus *b, uint32_t len)
{
    return (uint32_t)b->timeout_ms * 1000u + (len + 1u) * b->byte_us;
}
/* Fill the class part and program the speed (calls the driver's set_speed). Called from probe.
 * caps: KW_I2C_CAP_*; max_len, max_msgs: limits of the controller, 0 = none.
 * KW_OK; KW_EINVAL hz below KW_I2C_MIN_HZ; else set_speed's error. Boot or thread. */
int  kw_i2c_bus_init(const struct kw_device *dev, uint32_t hz, uint32_t caps, uint32_t max_len, uint32_t max_msgs);

/* Controller calls of the core: the operations above through the table (bus lock held). The
 * optional ones answer KW_ENOTSUP for a NULL slot. */
#ifndef KW_MODULE_BUILD
static inline __attribute__((always_inline)) int kw_i2c_ctlr_xfer(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num)
{
    return KW_API(dev, struct kw_i2c_ops)->xfer(dev, addr, msgs, num);
}
static inline __attribute__((always_inline)) int kw_i2c_ctlr_set_speed(const struct kw_device *dev, uint32_t hz)
{
    return KW_API(dev, struct kw_i2c_ops)->set_speed(dev, hz);
}
static inline __attribute__((always_inline)) int kw_i2c_ctlr_recover(const struct kw_device *dev)
{
    const struct kw_i2c_ops *ops = KW_API(dev, struct kw_i2c_ops);
    return ops->recover != NULL ? ops->recover(dev) : KW_ENOTSUP;
}
#endif
/* kw_i2c_ctlr_target_enable(dev, own_addr), kw_i2c_ctlr_target_disable(dev): as kw_i2c_ctlr_recover()
 * with their slot. */

/* ---- what a controller driver calls ---- */
/* suspend, remove: wait for the running transfer and keep others out until kw_i2c_bus_unlock().
 * KW_OK; KW_EISR (not locked). The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_i2c_bus_lock(const struct kw_device *dev);
/* Release what kw_i2c_bus_lock() took. Thread. */
void kw_i2c_bus_unlock(const struct kw_device *dev);
/* suspend: 1 if a target is registered (the driver then returns KW_EBUSY), else 0. Thread. */
int  kw_i2c_bus_has_target(const struct kw_device *dev);
/* From the interrupt handler in target mode: hand one event to the registered target and return
 * its result. With no target registered: KW_ENODEV for KW_I2C_TARGET_WRITE_REQUESTED and
 * _WRITE_RECEIVED (the driver answers NACK), 0 for the other events with *val untouched (the driver
 * sends the 0xFF it preset). The driver may hold its handler lock while it calls. */
int  kw_i2c_target_event(const struct kw_device *dev, uint32_t event, uint8_t *val);

/* ---- controller-role API ---- */
/* Run a transfer of 1..num messages to the 7-bit address addr (0..0x7F). Takes the bus lock.
 * KW_OK; the results of xfer above; KW_EINVAL (addr > 0x7F, num 0, NULL buffer with len > 0);
 * KW_ENOTSUP (zero length, too long or too many messages for this controller); KW_ENODEV also when
 * the controller is not ready; KW_EISR. No retry. Thread or boot. */
int kw_i2c_transfer(const struct kw_device *bus, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
/* One write message: len bytes of buf to addr. Results as kw_i2c_transfer(); KW_EINVAL also for
 * len > 65535. Thread or boot. */
int kw_i2c_write(const struct kw_device *bus, uint16_t addr, const void *buf, uint32_t len);
/* One read message: len bytes from addr into buf. Results and contexts as kw_i2c_write(). */
int kw_i2c_read(const struct kw_device *bus, uint16_t addr, void *buf, uint32_t len);
/* A write of wlen bytes and, after a repeated START, a read of rlen bytes (the "register number,
 * then data" pattern). Results and contexts as kw_i2c_write(). */
int kw_i2c_write_read(const struct kw_device *bus, uint16_t addr, const void *wbuf, uint32_t wlen,
                      void *rbuf, uint32_t rlen);
/* Change the bus speed (Hz) for all devices of the bus. KW_OK; KW_EINVAL (below KW_I2C_MIN_HZ or
 * below what the controller can make); KW_ENODEV. Thread. */
int kw_i2c_set_speed(const struct kw_device *bus, uint32_t hz);
/* Change the allowance per message, 1..60000 ms. KW_OK; KW_EINVAL; KW_ENODEV. Thread. */
int kw_i2c_set_timeout(const struct kw_device *bus, uint32_t ms);
/* Clock a stuck target free. KW_OK; KW_ETIMEOUT; KW_ENOTSUP; KW_ENODEV. Thread. */
int kw_i2c_recover(const struct kw_device *bus);
/* Keep the bus for a sequence of transfers (the lock is recursive): nobody else transfers until
 * kw_i2c_unlock(). KW_OK; KW_ENODEV (not locked); KW_EISR (not locked). The result must be used.
 * Thread. */
__attribute__((warn_unused_result)) int kw_i2c_lock(const struct kw_device *bus);
/* Release what kw_i2c_lock() took: once per successful lock. Thread. */
void kw_i2c_unlock(const struct kw_device *bus);

/* ---- target-role API (KW_CFG_I2C_TARGET; without it both return KW_ENOTSUP) ---- */
/* Make the controller answer to own_addr (7 bit) and deliver the events to cb(arg, ...); what cb
 * may do stands at kw_i2c_target_cb_t. One target per controller. Takes a device reference
 * (kw_dev_get), so the controller cannot be removed and refuses to suspend. KW_OK; KW_EBUSY one is
 * registered; KW_ENOTSUP the controller cannot; KW_EINVAL; KW_ENODEV. Thread. */
int kw_i2c_target_register(const struct kw_device *bus, uint16_t own_addr, kw_i2c_target_cb_t cb, void *arg);
/* Stop answering. When it returns the callback is not running and will not be called again.
 * KW_OK; KW_EINVAL none registered. Thread (never from the callback). */
int kw_i2c_target_unregister(const struct kw_device *bus);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge() (thin-layers): kw_i2c_target_unregister() for every target whose
 * callback or argument lies in [lo, hi), which also gives back the reference that the core took for it. Returns their number. */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
#endif
#if KW_CFG_DRIVER_MODULES
/* What a loadable I2C controller driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_i2c_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

### 3.7 SPI: `include/kw/drivers/spi.h`

> **ORDER OF THE OWNER, 2026-12-24 15:05 (`decisions/shared.md` section 21, last entry): user programs access the SPI NOR flash by physical address without a file system; protection, quad mode and security registers
> are mandatory. `nor-user.md` holds the interfaces and wins over this section. Main sizes: 32, 64, 128 Mbit. Two example controllers (xspi, xqspi), DMA. The file exists and was checked: build from it; what it changes here is marked "(nor-user)". (nor-user)**


```c
/* How to talk to one device of the bus: 8 bytes. A controller compares the CONTENTS with what it
 * last programmed, so the object may live anywhere (also on the stack) and may change between two
 * transfers. */
struct kw_spi_config {
    uint32_t hz;                    /* highest SCK rate the device takes (not 0); the controller uses the highest
                                     * it can make that is not above it */
    uint8_t  mode;                  /* KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST */
    uint8_t  bits;                  /* bits per word: 8; 16 and 32 if the controller can */
    uint8_t  cs;                    /* chip select line of the controller, 0.. */
    uint8_t  reserved;              /* 0 */
};
#define KW_SPI_CPHA      0x01u      /* sample on the second clock edge */
#define KW_SPI_CPOL      0x02u      /* clock idles high */
#define KW_SPI_MODE_0    0x00u
#define KW_SPI_MODE_3    0x03u
#define KW_SPI_CS_HIGH   0x04u      /* chip select is active high */
#define KW_SPI_LSB_FIRST 0x08u

/* One buffer of a transfer: 12 bytes. len bytes are clocked out and in at the same time. */
struct kw_spi_buf {
    const void *tx;                 /* NULL: send 0xFF */
    void       *rx;                 /* NULL: discard what comes in */
    uint32_t    len;                /* bytes; a multiple of the word size in bytes; words in CPU byte order */
};

/* (nor-user) One memory command. */
struct kw_spi_mem_op { /* 16 bytes, on the caller's stack */
    uint8_t  opcode; /* always on one line (no QPI) */
    uint8_t  addr_len; /* address bytes: 0, 3, or 4 (Macronix E0h, E1h; no 4-byte mode is entered) */
    uint8_t  dummy; /* clocks between address and data, mode clocks included. The lines of the address phase
        * are driven HIGH for at least the first two (a mode byte reads FFh), then high or released */
    uint8_t  flags; /* KW_SPI_MEM_*; bits 6, 7 belong to the caller, a controller ignores them */
    uint32_t addr;
    union { const void *out; void *in; } data;
    uint32_t len; /* data bytes; 0 = no data phase */
};
#define KW_SPI_MEM_ADDR_2 0x01u /* address and dummy phase on 2 lines; */
#define KW_SPI_MEM_ADDR_4 0x02u /* ... on 4; neither: 1 */
#define KW_SPI_MEM_DATA_2 0x04u /* data phase on 2 lines; */
#define KW_SPI_MEM_DATA_4 0x08u /* ... on 4; neither: 1 */
#define KW_SPI_MEM_OUT    0x10u /* data go to the device; else they are read */
#define KW_SPI_MEM_CHECK  0x20u /* touch nothing: KW_OK if this controller can run exactly this command with cfg, else KW_ENOTSUP;
                                 * data may be NULL */

struct kw_spi_ops {
    /* Mandatory. Program the controller for cfg if it differs from what is programmed (with the chip
     * select released), assert the chip select of cfg, exchange bufs[0..n-1] back to back, release
     * the chip select: also on an error. KW_OK; KW_ENOTSUP (word size, mode or chip select the
     * controller lacks); KW_EINVAL (hz 0 or below what it can make); KW_ETIMEOUT (the IP did not
     * finish a word). Called by the core with the bus lock held. Thread or boot. */
    int (*transfer)(const struct kw_device *dev, const struct kw_spi_config *cfg,
                    const struct kw_spi_buf *bufs, uint32_t n);
    /* (nor-user) Optional (NULL): one chip-select cycle for op; configuration handling, time-outs and
     * results as transfer. Bus lock held. A controller that runs only memory commands answers KW_ENOTSUP in transfer. */
    int (*mem)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
};

/* Class part of a bus: FIRST member of struct <driver>_data of every SPI controller driver. */
struct kw_spi_bus {
    kw_drv_mutex_t lock;            /* one transfer, or one locked sequence, at a time (recursive) */
    struct kw_spi_config cur;       /* CONTENTS of the configuration the hardware is programmed for; hz 0: none */
};

/* For a controller's transfer operation: 1 if cfg differs in any member from the configuration
 * last applied (a copy of cfg is then remembered), else 0. cfg->hz is not 0. Any context. */
static inline int kw_spi_cfg_is_new(struct kw_spi_bus *b, const struct kw_spi_config *cfg)
{
    if (b->cur.hz == cfg->hz && b->cur.mode == cfg->mode && b->cur.bits == cfg->bits && b->cur.cs == cfg->cs) {
        return 0;
    }
    b->cur = *cfg;
    return 1;
}
/* The hardware lost its settings (hw_init, resume) or refused cfg: the next transfer programs
 * again. Any context. */
static inline void kw_spi_cfg_forget(struct kw_spi_bus *b) { b->cur.hz = 0u; }

/* Controller call of the core: the operation above through the table; the bus lock is held. */
#ifndef KW_MODULE_BUILD
static inline __attribute__((always_inline)) int kw_spi_ctlr_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg,
                                       const struct kw_spi_buf *bufs, uint32_t n)
{
    return KW_API(dev, struct kw_spi_ops)->transfer(dev, cfg, bufs, n);
}
#endif

/* ---- what a controller driver calls ---- */
/* probe: initialise the class part (the lock; no configuration is in force). Boot or thread. */
void kw_spi_bus_init(const struct kw_device *dev);
/* suspend, remove: wait for the running transfer or locked sequence and keep others out until
 * kw_spi_bus_unlock(). KW_OK; KW_EISR (not locked). The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_spi_bus_lock(const struct kw_device *dev);
/* Release what kw_spi_bus_lock() took. Thread. */
void kw_spi_bus_unlock(const struct kw_device *dev);

/* ---- consumer API ---- */
/* One chip-select cycle with n buffers (n >= 1). Takes the bus lock. KW_OK; the results of the
 * operation above; KW_EINVAL (n 0, a len 0, cfg NULL, cfg->hz 0); KW_ENODEV; KW_EISR. Thread or boot. */
int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg,
                    const struct kw_spi_buf *bufs, uint32_t n);
/* Keep the bus for a sequence of transfers that nobody else may interleave (the lock is recursive;
 * the chip select is released between the transfers). KW_OK; KW_ENODEV (not locked); KW_EISR (not
 * locked). The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_spi_lock(const struct kw_device *bus);
/* Release what kw_spi_lock() took: once per successful lock. Thread. */
void kw_spi_unlock(const struct kw_device *bus);
/* For the holder of kw_spi_lock(bus): kw_spi_transfer() without its own lock round trip (thin-layers).
 * Parameters, argument checks and results of kw_spi_transfer(), but never KW_ENODEV: kw_spi_lock() found
 * the bus ready, and suspend and remove wait for that lock (4.1). KW_EPERM: the caller does not hold the bus lock (one compare with the owner that the
 * recursive mutex keeps). Thread. */
int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg,
                         const struct kw_spi_buf *bufs, uint32_t n);
/* (nor-user) Consumers: one memory command. kw_spi_mem() takes the bus lock; _held() is for the holder of kw_spi_lock() (KW_EPERM
 * otherwise). KW_OK; KW_ENOTSUP lines, dummy clocks or address length the controller cannot make; KW_EINVAL (op or cfg NULL,
 * hz 0, data NULL with len != 0); KW_ENODEV; KW_EISR; results of the controller. Thread or boot. */
int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

#if KW_CFG_DRIVER_MODULES
/* What a loadable SPI controller driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_spi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* Send tx_len bytes (>= 1), then receive rx_len bytes (may be 0), in one chip-select cycle. Results
 * and contexts as kw_spi_transfer(). */
static inline int kw_spi_write_then_read(const struct kw_device *bus, const struct kw_spi_config *cfg,
                                         const void *tx, uint32_t tx_len, void *rx, uint32_t rx_len)
{
    const struct kw_spi_buf bufs[2] = { { tx, NULL, tx_len }, { NULL, rx, rx_len } };
    return kw_spi_transfer(bus, cfg, bufs, rx_len != 0u ? 2u : 1u);
}
```

### 3.8 Storage types, flash class, SPI NOR

> **ORDER OF THE OWNER, 2026-12-24 15:05 (`decisions/shared.md` section 21, last entry): user programs access the SPI NOR flash by physical address without a file system; protection, quad mode and security registers
> are mandatory. `nor-user.md` holds the interfaces and wins over this section. Main sizes: 32, 64, 128 Mbit. Two example controllers (xspi, xqspi), DMA. The file exists and was checked: build from it; what it changes here is marked "(nor-user)". (nor-user)**


`include/kw/drivers/storage.h` (types shared by the storage classes `flash`, `block`, `mmc`):

```c
struct kw_storage_geometry {        /* 16 bytes */
    uint32_t unit;                  /* bytes per addressable unit: 1 (flash), 512 (eMMC, RAM disk) */
    uint32_t count;                 /* number of units */
    uint32_t erase_units;           /* units per erase block; 0: nothing needs erasing, a write replaces the data */
    uint32_t flags;                 /* KW_STORAGE_F_* */
};
#define KW_STORAGE_F_READ_ONLY 0x01u    /* no write, no erase */
#define KW_STORAGE_F_AND_WRITE 0x02u    /* a write without erase leaves old AND new (NOR flash) */

/* (thin-layers) There is no struct kw_storage_ops and no table per storage class: kw_part_*() (3.10) call the
 * functions of the class of the device. */
```

`include/kw/drivers/flash.h` (nor-user): the header of `nor-user.md` section 2, complete there: fourteen operations, of which `read`, `geometry`, `info` are the first three and mandatory; every other one answers `KW_ENOTSUP` when its slot is NULL. After the
declarations stand `struct kw_flash_ops`, the inline bodies in the form of 3.1, and `int kw_flash_driver_register(const struct kw_driver *drv, uint32_t compat);` under `#if KW_CFG_DRIVER_MODULES`.

`drivers/flash/spi_nor.h` (driver `spi_nor`, `compatible = "jedec,spi-nor"`):

```c
#define SPI_NOR_PAGE        256u        /* page program unit */
#define SPI_NOR_SECTOR      4096u       /* erase block of opcode 20h */
#define SPI_NOR_MAX_SIZE    0x01000000u /* 3 address bytes */

struct spi_nor_data {                   /* 32 bytes (nor-user) */
    struct kw_spi_config spi;           /* built by spi_nor_hw_init(); hz: the entry's limit or max_hz, whichever is lower */
    uint32_t size;                      /* bytes: 1 << id[2]; devicetree `size` only when the id does not tell */
    const struct spi_nor_family *fam;   /* what this maker does (spi_nor_parts.h); the empty family for an unknown chip */
    uint16_t erase_min;                 /* 4096 or 256 */
    uint8_t  id[3];                     /* manufacturer, type, capacity code */
    uint8_t  state;                     /* 0 not initialised; NOR_ST_READY; or-ed NOR_ST_BUSY: a wait timed out (4.6);
                                         * NOR_ST_OTP: the chip may still be in the Macronix OTP mode, C1h comes first */
    uint8_t  st[3];                     /* the STORED status registers (nor-user 3.2) */
    uint8_t  part;                      /* KW_NOR_*, 0 unknown */
    uint8_t  rd, wr;                    /* read and program command in use */
    uint8_t  ambiguous;                 /* shared id, no kw,part */
};
/* Bring-up (probe, resume): optional reset, read and check the ID (after a busy wait
 * if the status shows one), settle the size. KW_OK; KW_ENODEV no chip answers (the driver core takes
 * this as "not fitted"); KW_ETIMEOUT a chip answers but stays busy for 10 x kw,erase-timeout-ms;
 * KW_ENOTSUP a chip above 16 MiB; KW_ENODEV also kw,part names a chip with another id; KW_EPERM, KW_EPROT, KW_ERANGE
 * kw,protect-at-start cannot be set (nor-user 4.2, 4.3);
 * KW_EINVAL unknown capacity code with size 0, or the chip is smaller than the devicetree says; a
 * bus error of the controller is returned unchanged. Thread or boot. */
int spi_nor_hw_init(const struct kw_device *dev);
```

`include/kw/spinor.h` (unchanged from `kw_fs.h`; implemented by `drivers/flash/spinor_cb.c`):

```c
#include "kw/blockdev.h"

typedef struct kw_spinor {
    void (*select)(void *ctx, int on);          /* 1 asserts CS (low) */
    void (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len); /* tx NULL sends 0xFF; rx NULL discards */
    void (*wait)(void *ctx);                    /* optional: called between two status polls while the chip is busy.
                                                 * It may return at once (a yield) or sleep: with a hook the wait for
                                                 * the chip ends after 4,000,000 polls, as before. NULL: the driver
                                                 * sleeps itself and the wait ends after 100 ms (program) / 3000 ms
                                                 * (erase) */
    void *ctx;
    uint32_t size;              /* bytes; filled in by kw_spinor_init */
    uint8_t id[3];              /* manufacturer, type, capacity */
    uint8_t state;              /* private (4.6). Takes the place of a padding byte: size and member offsets unchanged */
    kw_blockdev_t dev;
} kw_spinor_t;
/* Probe the chip and fill nor->dev (4 KiB blocks, read and program size 1). size_bytes 0: capacity
 * from the ID. KW_OK; KW_EINVAL (NULL select or xfer, unknown capacity code, size not 16 KiB..16 MiB
 * or not a multiple of 4 KiB); KW_EIO (no chip, or it stays busy). Thread or boot. The callbacks of
 * nor->dev return 0 or a negative code; after a program or erase that timed out the next call
 * returns KW_ETIMEOUT instead of touching a chip that is still working. */
int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes);
```

### 3.9 Block class and RAM disk: `include/kw/drivers/block.h`

```c
#include "kw/drivers/storage.h"

/* A device of equal blocks that can be overwritten (no erase). Block numbers and counts in blocks. */
struct kw_block_ops {
    /* Mandatory. KW_OK; KW_EINVAL beyond the device; KW_ENODEV. Thread or boot. */
    int (*read)(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
    int (*write)(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
    /* unit = block size in bytes, count = blocks, erase_units 0. */
    int (*geometry)(const struct kw_device *dev, struct kw_storage_geometry *g);
    /* Optional: written data is safe. NULL: always is. */
    int (*sync)(const struct kw_device *dev);
};
/* Consumer calls: the operations above through the table of the device's driver, same results. Thread or boot. */
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
KW_THIN int kw_block_sync(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    return KW_API(dev, struct kw_block_ops)->read(dev, block, buf, count);
}
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    return KW_API(dev, struct kw_block_ops)->write(dev, block, buf, count);
}
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    return KW_API(dev, struct kw_block_ops)->geometry(dev, g);
}
/* KW_OK when the driver has no sync operation. */
KW_THIN int kw_block_sync(const struct kw_device *dev)
{
    const struct kw_block_ops *ops = KW_API(dev, struct kw_block_ops);
    return ops->sync != NULL ? ops->sync(dev) : KW_OK;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* What a loadable block driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_block_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

`drivers/block/ramdev.h` (driver `ramdev`, `compatible = "kw,ramdisk"`; contents are lost at reset and are NOT kept in
`.kw_noinit`):

```c
#define RAMDEV_BLOCK 512u
struct ramdev_data {
    uint8_t mem[KW_CFG_RAMDISK_BYTES];          /* a multiple of 512, checked by #error */
};
```

`kw_ramdisk_t` / `kw_ramdisk_init()` of `kw/blockdev.h` (F3) stay for callers that bring their own memory.

### 3.10 Partitions: `include/kw/storage.h` (component `storage`, `KW_CFG_STORAGE`)

```c
#include "kw/drivers/storage.h"
#include "kw/partition.h"
#include "kw/blockdev.h"

/* The partition with this kw,index, or NULL. The index is the number other images use (boot
 * request, boot information). Any context. */
const struct kw_partition *kw_part_find(uint32_t index);

/* A partition is a window onto its storage device: unit 0 is its first unit, units are those of the
 * device (bytes on NOR, 512-byte blocks on eMMC and RAM disk). All: KW_OK; KW_EINVAL when
 * [unit, unit + count) leaves the partition; KW_EPERM write or erase of a read-only partition;
 * else the result of the class. Thread or boot. */
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count);
int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count);
int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count);
int kw_part_sync(const struct kw_partition *p);
/* Geometry of the window: unit and erase_units of the device, count of the partition, flags with
 * KW_STORAGE_F_READ_ONLY added for a read-only partition. */
int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g);

/* A partition as a block device for kw_fs_mount() / kw_fs_format(): 44 bytes of RAM. */
struct kw_part_blockdev {
    kw_blockdev_t bd;                   /* hand &pb->bd to the file system */
    const struct kw_partition *part;
    uint32_t block_units;               /* units per file-system block */
};
/* Fill pb for partition p. block_bytes: size of a file-system block; 0 = the erase block of the
 * device, or 4096 on a device without erase. Result: read_size = prog_size = unit of the device,
 * block_size = block_bytes, block_count = whole blocks in the partition. KW_OK; KW_EINVAL: the
 * partition exceeds the capacity its device reports, block_bytes is no multiple of the unit and of
 * the erase block, or less than one block fits; KW_ENODEV. Thread or boot. The callbacks of pb->bd
 * return 0 or a negative code, never a positive value. */
int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes);

#if KW_CFG_STORAGE && KW_CFG_DRIVER_MODEL
/* Before a requested reset or power-off (INT-01): kw_block_sync() on every ready device of class block,
 * kw_emmc_quiesce() on every device of class mmc (afterwards every kw_emmc_*() call answers KW_ENODEV
 * until kw_emmc_restart() or the reset); flash: nothing, a write has returned only when the chip was
 * ready. With or without partitions. Every device is tried. KW_OK, or the first result that is neither
 * KW_OK nor KW_ENODEV (a host or device that is not ready is skipped). Thread. Not exported. */
int kw_storage_sync_all(void);
#else
static inline int kw_storage_sync_all(void) { return KW_OK; }
#endif
```

`kw/storage.h` also includes `kw/kw_config.h` and `kw/kw_err.h`. The caller is `kw_boot_reset()` (boot-firmware 4.1), which calls it without an `#if`.

The file system's cache size must be a multiple of `read_size`; with 512-byte units that is the fs / eMMC areas' choice
(bigger cache or a bouncing adapter of theirs, brief 6.5): this function reports the true geometry and `kw_fs_mount()` refuses
a cache that does not fit.

### 3.11 SPMI: `include/kw/drivers/spmi.h`

```c
/* Base opcodes (MIPI SPMI command frame; the low bits carry count - 1, an address or data). */
#define KW_SPMI_CMD_EXT_WRITE   0x00u   /* 8-bit address, 1..16 bytes */
#define KW_SPMI_CMD_RESET       0x10u
#define KW_SPMI_CMD_SLEEP       0x11u
#define KW_SPMI_CMD_SHUTDOWN    0x12u
#define KW_SPMI_CMD_WAKEUP      0x13u
#define KW_SPMI_CMD_EXT_READ    0x20u   /* 8-bit address, 1..16 bytes */
#define KW_SPMI_CMD_EXT_WRITEL  0x30u   /* 16-bit address, 1..8 bytes */
#define KW_SPMI_CMD_EXT_READL   0x38u   /* 16-bit address, 1..8 bytes */
#define KW_SPMI_CMD_WRITE       0x40u   /* 5-bit address, 1 byte */
#define KW_SPMI_CMD_READ        0x60u   /* 5-bit address, 1 byte */
#define KW_SPMI_CMD_ZERO_WRITE  0x80u   /* register 0, 7 data bits */

/* Slave id as passed to every call: bits 3:0 the id on the bus, plus */
#define KW_SPMI_SID_GROUP 0x80u     /* the id is a group id: writes and commands only; the ACK sense is reversed */
#define KW_SPMI_SID_NOACK 0x40u     /* v1.0 slave: it never drives the ACK bit, do not check it */

/* The command byte on the wire for the BASE opcode op. addr: register address (used by the 5-bit
 * forms); len: number of data bytes, 1..16 (1..8 for the long forms); d0: the 7 data bits of a
 * register-0 write (ignored by every other opcode). Returns the byte. A pure function: any context.
 * Shared by controllers that send raw frames and by the host model. */
static inline uint8_t kw_spmi_wire_cmd(uint8_t op, uint16_t addr, uint32_t len, uint8_t d0)
{
    if (op & 0x80u) return (uint8_t)(0x80u | (d0 & 0x7Fu));
    if (op & 0x40u) return (uint8_t)(op | (addr & 0x1Fu));
    if (op & 0x20u) return (uint8_t)(op | ((len - 1u) & ((op & 0x10u) ? 7u : 15u)));
    if (op & 0x10u) return op;
    return (uint8_t)(op | ((len - 1u) & 15u));
}

struct kw_spmi_ops {
    /* Mandatory. Called by the core with the bus lock held and all ranges checked. opcode is a BASE
     * opcode. KW_OK; KW_EIO (parity error, no response, NACK; with KW_SPMI_SID_GROUP: the reversed
     * bit was set); KW_ETIMEOUT the controller never finished; KW_ENOTSUP an opcode the IP cannot
     * send. Thread or boot. */
    /* KW_SPMI_CMD_RESET / SLEEP / SHUTDOWN / WAKEUP. */
    int (*cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid);
    /* KW_SPMI_CMD_READ, EXT_READ, EXT_READL: len bytes from addr. A frame with a parity error or
     * without response is KW_EIO, never data. */
    int (*read_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr,
                    uint8_t *buf, uint32_t len);
    /* KW_SPMI_CMD_WRITE, EXT_WRITE, EXT_WRITEL, ZERO_WRITE (addr 0, len 1, buf[0] = 7-bit value). */
    int (*write_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr,
                     const uint8_t *buf, uint32_t len);
};

/* Class part of a bus: FIRST member of struct <driver>_data of every SPMI controller driver. */
struct kw_spmi_bus {
    kw_drv_mutex_t lock;            /* one sequence, or one read-modify-write, at a time (recursive) */
};

/* Controller calls of the core: the operations above through the table; the bus lock is held. */
#ifndef KW_MODULE_BUILD
static inline __attribute__((always_inline)) int kw_spmi_ctlr_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid)
{
    return KW_API(dev, struct kw_spmi_ops)->cmd(dev, opcode, sid);
}
static inline __attribute__((always_inline)) int kw_spmi_ctlr_read_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr,
                                        uint8_t *buf, uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->read_cmd(dev, opcode, sid, addr, buf, len);
}
static inline __attribute__((always_inline)) int kw_spmi_ctlr_write_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr,
                                         const uint8_t *buf, uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->write_cmd(dev, opcode, sid, addr, buf, len);
}
#endif

/* ---- what a controller driver calls ---- */
/* probe: initialise the class part. Boot or thread. */
void kw_spmi_bus_init(const struct kw_device *dev);
/* suspend, remove: wait for the running sequence and keep others out until kw_spmi_bus_unlock().
 * KW_OK; KW_EISR (not locked). The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_spmi_bus_lock(const struct kw_device *dev);
/* Release what kw_spmi_bus_lock() took. Thread. */
void kw_spmi_bus_unlock(const struct kw_device *dev);

/* ---- bus API. All: thread or boot; take the bus lock; no retry. Range errors (KW_EINVAL) are
 * found before the controller is touched: sid id > 15 or unknown flag bits, addr + len > 0x10000,
 * len 0, a read with KW_SPMI_SID_GROUP. Other results: those of the operations above; KW_ENODEV. */
/* Read / write len registers (1..65536) starting at addr. The core splits the range into commands:
 * addresses up to 0xFF with the extended command (at most 16 bytes, never across 0x100), addresses
 * above with the extended long command (at most 8 bytes). A failure stops at the failing chunk;
 * earlier chunks of a write have landed. A write to a group id that no slave listens to returns
 * KW_OK: the reversed ACK bit cannot tell "all accepted" from "nobody there". */
int kw_spmi_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
int kw_spmi_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);
/* reg = (reg & ~mask) | (value & mask) as one locked read and write; the write is skipped when
 * nothing changes. Not for group ids. */
int kw_spmi_update(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t mask, uint8_t value);
/* Send KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN or _WAKEUP. KW_EINVAL for any other opcode. */
int kw_spmi_command(const struct kw_device *bus, uint8_t sid, uint8_t opcode);
/* Exactly one command of the named kind. KW_EINVAL: addr > 0x1F (reg), value > 0x7F (reg0),
 * len 0 or > 16 or addr + len > 0x100 (ext), len 0 or > 8 (extl). */
int kw_spmi_reg_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *value);
int kw_spmi_reg_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t value);
int kw_spmi_reg0_write(const struct kw_device *bus, uint8_t sid, uint8_t value);
int kw_spmi_ext_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *buf, uint32_t len);
int kw_spmi_ext_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, const uint8_t *buf, uint32_t len);
int kw_spmi_extl_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
int kw_spmi_extl_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);

#if KW_CFG_DRIVER_MODULES
/* What a loadable SPMI controller driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_spmi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

A device on the bus is `{ bus, sid }` in its generated configuration; a v1.0 slave gets `KW_SPMI_SID_NOACK` from the flag
property `kw,spmi-v1` of its node (the consumer's binding ORs it into `sid`).

### 3.12 Watchdog: `include/kw/drivers/watchdog.h`

```c
struct kw_watchdog_ops {
    /* Mandatory. */
    /* Start counting with the time-out in force. Running already: feeds. KW_OK; KW_ENODEV. Thread, boot. */
    int (*start)(const struct kw_device *dev);
    /* Restart the count. Never blocks. KW_OK; KW_ENODEV. Thread, handler, boot. */
    int (*feed)(const struct kw_device *dev);
    /* Set the time until reset in milliseconds, rounded UP to what the hardware can do, and feed if
     * running. KW_OK; KW_EINVAL (0 or above the hardware's maximum). Thread, boot. */
    int (*set_timeout)(const struct kw_device *dev, uint32_t ms);
    /* Optional. */
    /* Stop counting. Absent on hardware that cannot be stopped. KW_OK; KW_ENODEV. Thread, boot. */
    int (*stop)(const struct kw_device *dev);
    /* Time-out in force in ms (what set_timeout really achieved); 0 = unknown. Any context. */
    uint32_t (*get_timeout)(const struct kw_device *dev);
    /* Milliseconds until the reset; 0 = not running. Any context. */
    uint32_t (*time_left)(const struct kw_device *dev);
    /* KW_WDT_ST_* bits. Any context. */
    uint32_t (*status)(const struct kw_device *dev);
};
#define KW_WDT_ST_RUNNING     0x01u     /* the hardware is counting (perhaps started before the firmware) */
#define KW_WDT_ST_RESET_CAUSE 0x02u     /* the last reset of the chip came from this watchdog */

/* Consumer calls: the operations above through the table of the device's driver, same results and contexts. */
KW_THIN int kw_wdt_start(const struct kw_device *dev);
KW_THIN int kw_wdt_feed(const struct kw_device *dev);
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms);
KW_THIN int kw_wdt_stop(const struct kw_device *dev);
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev);
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev);
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_wdt_start(const struct kw_device *dev) { return KW_API(dev, struct kw_watchdog_ops)->start(dev); }
KW_THIN int kw_wdt_feed(const struct kw_device *dev) { return KW_API(dev, struct kw_watchdog_ops)->feed(dev); }
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms)
{
    return KW_API(dev, struct kw_watchdog_ops)->set_timeout(dev, ms);
}
/* The optional ones answer for a NULL slot: stop KW_ENOTSUP, the three queries 0. */
KW_THIN int kw_wdt_stop(const struct kw_device *dev)
{
#if KW_CFG_WDT_NOWAYOUT             /* in the inline form and in the real copy: no module can stop it either (thin-layers) */
    (void)dev;
    return KW_EPERM;
#else
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);
    return ops->stop != NULL ? ops->stop(dev) : KW_ENOTSUP;
#endif
}
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);
    return ops->get_timeout != NULL ? ops->get_timeout(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);
    return ops->time_left != NULL ? ops->time_left(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);
    return ops->status != NULL ? ops->status(dev) : 0u;
}
#endif

/* Feeder (KW_CFG_WDT_SERVICE; one per image): a thread of priority prio on the caller's stack that
 * starts the watchdog and feeds it every period_ms (use at most half the time-out). A low priority
 * proves that threads of that priority still run. KW_OK; KW_EBUSY already running; KW_EINVAL;
 * KW_ENODEV: the device is not ready. Thread or boot (before kw_kernel_start()).
 * A firmware whose loader may have armed the watchdog (KW_BOOT_F_WDT) calls it in main() between
 * kw_dev_init(0) and kw_kernel_start(), because kw_dev_init(1) can last longer than the time-out (SPI NOR
 * up to 10 x kw,erase-timeout-ms, eMMC several seconds). The longest stretch in which a probe polls
 * without sleeping is about 1 s (data time-out of the eMMC CMD8): on one core period_ms + 1 s must be below
 * the time-out, or the feeder runs above the priority of the thread that calls kw_dev_init(1) (INT-03).
 * KW_EPERM: kw_wdt_trial_hold(); nothing was started, call it again after kw_update_confirm() (OP-10). */
int kw_wdt_service_start(const struct kw_device *dev, uint32_t period_ms, void *stack,
                         uint32_t stack_size, uint8_t prio);
/* End the feeder thread and wait for it: when this returns the thread has ended and the stack given
 * to kw_wdt_service_start() may be reused. The watchdog keeps running: someone else must feed it
 * now. KW_OK; KW_EINVAL not running. Thread (not the feeder itself); blocks for at most one period. */
int kw_wdt_service_stop(void);
/* 1 while the watchdog that runs belongs to a trial start that nobody has confirmed (kw_boot_trial_pending() of
 * kw/boot.h and KW_BOOT_F_WDT in the information block): probe leaves it alone, suspend refuses, nothing starts a
 * feeder (OP-10). Else 0, always 0 with KW_CFG_BOOT=0. For watchdog drivers and supervision. Any context. */
int kw_wdt_trial_hold(void);

#if KW_CFG_DRIVER_MODULES
/* What a loadable watchdog driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

### 3.13 Devicetree: class lines, bindings, example nodes

`dts/bindings/classes.json` (ids are DT's; `mandatory-ops` = the first N slots of the tables above):

```json
  "clock":    {"id": 1,  "mandatory-ops": 3, "sources": ["clock/clock_core.c"]},
  "timer":    {"id": 2,  "mandatory-ops": 4, "sources": ["timer/timer_core.c", "timer/timer_sys.c", "timer/timer_mod.c"]},
  "serial":   {"id": 3,  "mandatory-ops": 3, "sources": ["serial/serial_core.c", "serial/console.c", "serial/serial_shell.c"]},
  "i2c":      {"id": 4,  "mandatory-ops": 2, "sources": ["i2c/i2c_core.c"]},
  "spi":      {"id": 5,  "mandatory-ops": 1, "sources": ["spi/spi_core.c"]},
  "spmi":     {"id": 6,  "mandatory-ops": 3, "sources": ["spmi/spmi_core.c"]},
  "flash":    {"id": 9,  "mandatory-ops": 3, "sources": ["flash/flash_core.c"]},
  "block":    {"id": 10, "mandatory-ops": 3, "sources": ["block/block_core.c"]},
  "watchdog": {"id": 11, "mandatory-ops": 3, "sources": ["watchdog/watchdog_core.c"]}
```

**`dts/bindings/clock/clk_reg.json`** (the only binding of this area that is not a model IP: it describes registers, it
does not define any):

```json
{
  "compatible": "kw,reg-clocks",
  "driver": "clk_reg",
  "class": "clock",
  "sources": ["clock/clk_reg.c"],
  "header": "clock/clk_reg.h",
  "data": "struct clk_reg_data",
  "fields": [
    {"name": "res", "type": "res", "clock": 0},
    {"name": "in1", "type": "clk", "clock": 1, "optional": true},
    {"name": "clocks", "type": "children", "fields": [
      {"name": "gate_reg",  "type": "u16", "prop": "kw,gate-reg",  "default": 65535, "hex": true},
      {"name": "div_reg",   "type": "u16", "prop": "kw,div-reg",   "default": 65535, "hex": true},
      {"name": "mux_reg",   "type": "u16", "prop": "kw,mux-reg",   "default": 65535, "hex": true},
      {"name": "gate_bit",  "type": "u8",  "prop": "kw,gate-bit",  "default": 0, "max": 31},
      {"name": "div_shift", "type": "u8",  "prop": "kw,div-shift", "default": 0, "max": 31},
      {"name": "div_width", "type": "u8",  "prop": "kw,div-width", "default": 0, "max": 16},
      {"name": "mux_shift", "type": "u8",  "prop": "kw,mux-shift", "default": 0, "max": 31},
      {"name": "mux_width", "type": "u8",  "prop": "kw,mux-width", "default": 0, "max": 2},
      {"name": "parent0",   "type": "u8",  "prop": "kw,parent",    "default": 255},
      {"name": "parent1",   "type": "u8",  "prop": "kw,parent1",   "default": 255},
      {"name": "parent2",   "type": "u8",  "prop": "kw,parent2",   "default": 255},
      {"name": "parent3",   "type": "u8",  "prop": "kw,parent3",   "default": 255},
      {"name": "mux_sel",   "type": "u8",  "prop": "kw,mux-select","default": 255},
      {"name": "flags", "type": "flags", "width": "u8",
       "bits": [["kw,gate-active-low", "GATE_LOW"], ["kw,div-power-of-two", "DIV_POW2"],
                ["kw,div-one-based", "DIV_ONE"], ["kw,critical", "CRITICAL"]]},
      {"name": "used", "type": "u8", "const": 1}
    ]},
    {"name": "num_clocks", "type": "count", "of": "clocks"}
  ],
  "doc": "Register-described clocks. One child per clock, unit address = clock number (#clock-cells = <1>). A clock is: mux (kw,mux-reg/-shift/-width; field value n selects kw,parent / kw,parent1..3) -> divider (kw,div-reg/-shift/-width; rate = parent / (value + 1), or / 2^value with kw,div-power-of-two (width at most 5), or / value with kw,div-one-based) -> gate (kw,gate-reg/-bit; 1 = on, 0 = on with kw,gate-active-low). Every part is optional. kw,parent: number of the parent clock, 255 = clocks entry 0 of the controller, 254 = entry 1. kw,mux-select: field value written at start. kw,critical: this clock and every gate on its way to the input are switched on at start and never off."
}
```

Generated from it (`kw/dtcfg/clk_reg.h`): `struct clk_reg_clocks_row` (18 bytes: the three `uint16_t`, the
twelve `uint8_t`), `struct clk_reg_cfg { struct kw_res res; struct kw_clk_ref in1; const struct
clk_reg_clocks_row *clocks; uint16_t num_clocks; }`, the row flags `CLK_REG_CLOCKS_F_GATE_LOW` 1, `_DIV_POW2` 2, `_DIV_ONE`
4, `_CRITICAL` 8 (the generator's names for flags of a row member, R-DT-5) and `CLK_REG_CLOCKS_MAX` (R-DT-6). A row of
zeros (`used == 0`) is a clock the chip does not have: every operation answers `KW_EINVAL` / rate 0.

```dts
	/* soc/kwref_arm/soc.dtsi. PLACEHOLDER: every offset, bit and number below is invented. */
	clkc: clock-controller@40000000 {
		compatible = "kw,reg-clocks";
		reg = <0x40000000 0x100>;
		clocks = <&osc>;			/* input 0: fixed-clock, 24 MHz */
		#clock-cells = <1>;
		#address-cells = <1>;
		#size-cells = <0>;

		clock@0 {				/* KWREF_CLK_BUS: divider on the oscillator, never gated */
			reg = <0>;
			kw,div-reg = <0x04>;
			kw,div-shift = <0>;
			kw,div-width = <4>;
			kw,critical;
		};
		clock@1 {				/* KWREF_CLK_UART0: a gate on the bus clock */
			reg = <KWREF_CLK_UART0>;
			kw,parent = <0>;
			kw,gate-reg = <0x10>;
			kw,gate-bit = <1>;
		};
		clock@4 {				/* KWREF_CLK_SPI0: mux (bus clock or oscillator), divider, gate */
			reg = <KWREF_CLK_SPI0>;
			kw,parent = <0>;
			kw,parent1 = <255>;
			kw,mux-reg = <0x08>;
			kw,mux-shift = <4>;
			kw,mux-width = <1>;
			kw,div-reg = <0x08>;
			kw,div-shift = <0>;
			kw,div-width = <3>;
			kw,div-power-of-two;
			kw,gate-reg = <0x10>;
			kw,gate-bit = <4>;
		};
		/* ... one node per KWREF_CLK_* ... */
	};
```

**Model IP bindings** (all with `"doc": "MODEL IP ..."`; `res` = register block + its clock):

```json
{ "compatible": "kw,placeholder-uart", "driver": "xuart", "class": "serial",
  "sources": ["serial/xuart.c"], "header": "serial/xuart.h", "data": "struct xuart_data",
  "isr": true,
  "fields": [
    {"name": "res",   "type": "res"},
    {"name": "baud",  "type": "u32", "prop": "current-speed", "default": 115200, "min": 1200, "max": 4000000},
    {"name": "flags", "type": "flags", "width": "u8",
     "bits": [["hw-flow-control", "FLOW"], ["kw,erratum-tx-stall", "ERR_TX_STALL"]]} ] }

{ "compatible": "kw,placeholder-i2c", "driver": "xi2c", "class": "i2c", "bus": "i2c",
  "sources": ["i2c/xi2c.c"], "header": "i2c/xi2c.h", "data": "struct xi2c_data",
  "isr": true,
  "fields": [
    {"name": "res",    "type": "res"},
    {"name": "bus_hz", "type": "u32", "prop": "clock-frequency", "default": 100000, "min": 1000, "max": 1000000} ] }

{ "compatible": "kw,placeholder-pmic", "driver": "xpmic", "class": "none", "on-bus": "i2c",
  "sources": ["none/xpmic.c"],
  "fields": [
    {"name": "bus",  "type": "dev", "parent": true, "class": "i2c"},
    {"name": "addr", "type": "u8", "reg": 0, "local": true, "max": 127, "hex": true} ] }

{ "compatible": "kw,placeholder-spi", "driver": "xspi", "class": "spi", "bus": "spi",
  "sources": ["spi/xspi.c"], "header": "spi/xspi.h", "data": "struct xspi_data",
  "fields": [
    {"name": "res",    "type": "res"},
    {"name": "num_cs", "type": "u8", "prop": "num-cs", "default": 1, "min": 1, "max": 8} ] }

{ "compatible": "kw,placeholder-spmi", "driver": "xspmi", "class": "spmi", "bus": "spmi",
  "sources": ["spmi/xspmi.c"], "header": "spmi/xspmi.h", "data": "struct xspmi_data", "data-words": 16,
  "isr": true,
  "fields": [ {"name": "res", "type": "res"} ] }

{ "compatible": "kw,placeholder-timer", "driver": "xtimer", "class": "timer",
  "sources": ["timer/xtimer.c"], "header": "timer/xtimer.h", "data": "struct xtimer_data",
  "isr": true,
  "fields": [
    {"name": "res",      "type": "res"},
    {"name": "prescale", "type": "u32", "prop": "kw,prescale", "default": 1, "min": 1, "max": 65536} ] }

{ "compatible": "kw,placeholder-wdt", "driver": "xwdt", "class": "watchdog",
  "sources": ["watchdog/xwdt.c"], "header": "watchdog/xwdt.h", "data": "struct xwdt_data",
  "fields": [
    {"name": "res",        "type": "res"},
    {"name": "timeout_ms", "type": "u32", "prop": "timeout-sec", "scale": 1000, "default": 10000, "max": 32000} ] }
```

`<driver>_hw_init()` of these drivers is what `probe` and `resume` share. The generator does not declare it (it did so only for
bindings that a boot image could use): a driver declares it in its own header, as `clk_reg.h` and `spi_nor.h` do.

**`dts/bindings/flash/spi_nor.json`** (real part, public command set):

```json
{ "compatible": "jedec,spi-nor", "driver": "spi_nor", "class": "flash", "on-bus": "spi",
  "sources": ["flash/spi_nor.c"], "header": "flash/spi_nor.h", "data": "struct spi_nor_data",
  "partition-unit": 1,
  "fields": [
    {"name": "bus",      "type": "dev", "parent": true, "class": "spi"},
    {"name": "size",     "type": "u32", "prop": "size", "default": 0, "max": 16777216, "hex": true},
    {"name": "max_hz",   "type": "u32", "prop": "spi-max-frequency", "min": 1, "max": 1000000000},
    {"name": "prog_ms",  "type": "u16", "prop": "kw,program-timeout-ms", "default": 100,  "min": 1, "max": 60000},
    {"name": "erase_ms", "type": "u16", "prop": "kw,erase-timeout-ms",   "default": 3000, "min": 1, "max": 60000},
    {"name": "protect",    "type": "u32-array", "prop": "kw,protect-at-start", "optional": true},
    {"name": "n_protect",  "type": "count", "of": "protect"},
    {"name": "user_range", "type": "u32-array", "prop": "kw,user-range", "optional": true},
    {"name": "n_user_range", "type": "count", "of": "user_range"},
    {"name": "user_ops",    "type": "u32", "prop": "kw,user-opcodes", "default": 0, "hex": true},
    {"name": "user_access", "type": "u8",  "prop": "kw,user-access",  "default": 0, "max": 63},
    {"name": "part",     "type": "u8",  "prop": "kw,part", "default": 0},
    {"name": "rx_width", "type": "u8",  "prop": "spi-rx-bus-width", "default": 1, "enum": [1, 2, 4]},
    {"name": "tx_width", "type": "u8",  "prop": "spi-tx-bus-width", "default": 1, "enum": [1, 2, 4]},
    {"name": "cs",       "type": "u8",  "reg": 0, "local": true, "max": 7},
    {"name": "flags",    "type": "flags", "width": "u8",
     "bits": [["m25p,fast-read", "FAST_READ"], ["read-only", "RO"], ["kw,permanent-locks", "PERM"]]} ],
  "ignore": ["broken-flash-reset", "no-wp"],
  "doc": "SPI NOR flash with 3-byte addresses, 4 to 16 MiB; what the chip can do comes from the driver's table by its id (nor-user.md 4.2, 6). kw,part names the exact part where several share an id. size and the two time-outs count only for a chip without an entry. The two ranges have two cells, offset and length." }
```

**`dts/bindings/block/ramdev.json`**: `{ "compatible": "kw,ramdisk", "driver": "ramdev", "class": "block", "sources":
["block/ramdev.c"], "header": "block/ramdev.h", "data": "struct ramdev_data", "partition-unit": 512, "fields": [] }`.

**`dts/bindings/none/arm_systick.json`**, **`riscv_clint.json`**: `{ "compatible": ["arm,armv7m-systick",
"arm,armv6m-systick"], "driver": null, "doc": "..." }`, `{ "compatible": ["riscv,clint0", "sifive,clint0"], "driver": null }`:
a core file may name them so that `KW_DT_SYSTICK_REG_BASE` exists; a chip without SysTick has no such node (3.15).

Board side (`boards/ref_m3/board.dts` already has `uart0`, `i2c0` + `pmic`, `spi0` + `nor0` + partitions, `timer0`, `wdt0`;
DT 3.4). What this area adds to the vocabulary:

```dts
/ {
	aliases {
		uart0 = &uart0;			/* kw_dev_find("uart0") (thin-layers) */
		nor0 = &nor0;
		ram0 = &ramdisk0;
	};
	chosen {
		stdout-path = &uart0;		/* console: kw_console_*, shell, fault dump */
		kw,system-timer = &timer0;	/* kw_systimer_*: tickless clock and alarm (or the tick, 4.11) */
	};
	ramdisk0: ramdisk {
		compatible = "kw,ramdisk";	/* size: KW_CFG_RAMDISK_BYTES */
	};
};

&spi0 {
	status = "okay";
	nor0: flash@0 {
		compatible = "jedec,spi-nor";
		reg = <0>;				/* chip select */
		size = <KB(1024)>;
		spi-max-frequency = <50000000>;
		kw,erase-timeout-ms = <400>;		/* from the data sheet of the fitted part */
		/* partitions { compatible = "fixed-partitions"; ... } as in DT 3.4 */
	};
};

&spmi0 {
	status = "okay";
	#address-cells = <2>;
	#size-cells = <0>;
	/* A consumer's node: reg = <slave-id 0>. Its binding has
	 *   {"name": "bus", "type": "dev", "parent": true, "class": "spmi"},
	 *   {"name": "sid", "type": "u8", "reg": 0, "local": true, "max": 15}
	 * and its driver ORs KW_SPMI_SID_NOACK in when its flag property kw,spmi-v1 is set. */
};
```

### 3.14 Export lines (thin-layers: they replace the class manifests)

Each function has its line beside it (or, for the one-jump functions, in the block at the end of the class core), in the group `<class>` or `<class>_drv`; `KW_EXPORT_HEADER(<class>, "kw/drivers/<class>.h")` stands once per group. A group
is in an image exactly when the class core is compiled: a derivative that loses the last device of a class loses the group with it, no file is edited, and its firmware still links. The image chooses with `EXPORTS` and `EXPORTS_FOR` of `kw_add_image()` (thin-layers.md 4.1).

**What a key covers.** The declarations are taken in the module's view. A consumer calls real functions only, so its keys cover the prototypes and the argument structures of what it calls, not the table of operations and not the class part of a bus or
port. That layout follows `KW_CFG_SERIAL_RX_RING` / `_TX_RING`, `KW_CFG_I2C_TARGET` and the size of `kw_mutex_t` (a serial port
is 32 to 288 B); consumers never touch it; and a module that only USES a class must keep loading when a board changes a
ring size (the owner's requirement that modules survive a rebuilt firmware; FRAME 8a rule 6; 3.15 names exactly these
options as what a derived board changes) or when a class appends an operation. Only a controller DRIVER embeds that structure in its data and fills the table, so both are
in the key of `kw_<class>_driver_register`, which only driver modules import.

```c
/* drivers/i2c/i2c_core.c */
KW_EXPORT_HEADER(i2c, "kw/drivers/i2c.h");
KW_EXPORT(i2c, kw_i2c_transfer);            /* and kw_i2c_write _read _write_read _set_speed _set_timeout _recover _lock _unlock
                                             * _target_register _target_unregister, each behind its function */
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(i2c_drv, "kw/drivers/i2c.h");
KW_EXPORT_ATTR(i2c_drv, kw_i2c_driver_register, kw_i2c_driver_register, "uses=kw_driver,kw_i2c_ops,kw_i2c_bus");
KW_EXPORT(i2c_drv, kw_i2c_bus_init);        /* and kw_i2c_bus_lock _bus_unlock _bus_has_target, kw_i2c_target_event */
#endif
```

| Class | Group `<class>` (`T` = `KW_EXPORT_THIN`) | Group `<class>_drv`: `kw_<class>_driver_register` with `uses=kw_driver,` ...; functions |
|---|---|---|
| clock | T `kw_clkdev_get_rate` | `kw_clock_ops`; T `kw_clkdev_enable _disable _set_rate` (INT-07: only drivers gate clocks, and their `remove()` always runs; a count that a killed program left behind would keep a clock on for ever) |
| serial | `kw_serial_read _write _write_polled _flush _configure _get_config _get_stats _set_rx_callback _rx_avail` | `kw_serial_ops,kw_serial_port`; `kw_serial_port_init _port_resume _port_stop _rx_service _tx_service` |
| i2c | above; the messages behind `kw_i2c_transfer` need `uses=kw_i2c_msg` if the note `abi-link` names them | above |
| spi | `kw_spi_transfer _transfer_held _lock _unlock _mem _mem_held` (nor-user) | `kw_spi_ops,kw_spi_bus`; `kw_spi_bus_init _bus_lock _bus_unlock` |
| flash | (nor-user) group `flash`: T `kw_flash_read _geometry _info _write _erase _uid`; group `flash_prot`: T `_protect _protection _sreg _seal`; `flash_sec`: T `_sec_read _sec_write _sec_erase`; `flash_cmd`: T `_cmd` | `kw_flash_ops`; - |
| block | T `kw_block_read _write _geometry _sync` | `kw_block_ops`; - |
| spmi | `kw_spmi_read _write _update _command _reg_read _reg_write _reg0_write _ext_read _ext_write _extl_read _extl_write` | `kw_spmi_ops,kw_spmi_bus`; `kw_spmi_bus_init _bus_lock _bus_unlock` |
| timer | T `kw_hwtimer_read _get_freq _cancel_alarm`; `kw_hwtimer_us_to_counts`; `KW_EXPORT_AS` `kw_hwtimer_set_alarm`, `kw_hwtimer_set_periodic` (`timer_mod.c`) | `kw_timer_ops`; - |
| watchdog | T `kw_wdt_start _feed _set_timeout _stop _get_timeout _time_left _status`; `kw_wdt_service_start _stop` | `kw_watchdog_ops`; `kw_wdt_trial_hold` |

Group `storage` (`subsys/storage/kw_storage.c`, header `kw/storage.h`): `kw_part_find`, `kw_part_read`, `kw_part_write`, `kw_part_erase`,
`kw_part_sync`, `kw_part_geometry`, `kw_blockdev_from_partition` (keys cover `kw_partition`, `kw_storage_geometry`,
`kw_part_blockdev`). `kw_storage_sync_all()` (INT-01), `kw_console_*`, `kw_systimer_*` and the purge functions are not exported.

### 3.15 Derived chips, revisions and boards (FRAME 8a)

| What differs in the derivative | Where it is written | Shared code touched |
|---|---|---|
| a controller at another address, interrupt line or clock | the node is deleted and written again under its label (`reg`, `interrupts`, `clocks`) in the derived `soc.dtsi` | none |
| a device removed (no UART1, no watchdog, no SPMI), also the LAST device of a class | `status = "disabled"` / `/delete-node/`; consumers that named it fail to configure (generator) | none: the class core is not compiled when its last device is gone, and its export groups leave the image with it (thin-layers) |
| another console or system timer | `/chosen` of the board | none (`KW_DT_CONSOLE`, `KW_DT_SYSTEM_TIMER`); no console = empty inlines |
| more / fewer clocks, other gate bits, another divider encoding | child nodes of the `kw,reg-clocks` node (`/delete-node/ clock@5`, changed properties); a row of zeros answers `KW_EINVAL`; the count array follows the table (`CLK_REG_CLOCKS_MAX`); a deleted clock that is still somebody's parent is refused at probe | none |
| a real clock controller replaces the described one | same label, other `compatible`, its own binding and driver (`KW_EXTRA_ROOTS` possible) | none: consumers hold `{device, id}` |
| (nor-user) another flash part, also of another maker | nothing if its id is in the table and unique; `kw,part` for a shared id; `spi-max-frequency`; `kw,protect-at-start` is looked at again (range rules and size differ) | none |
| (nor-user) a part that is not in the table | `boards/<board>/nor_parts.c`; without it the chip works on one line with `size` and the time-outs of the node | none |
| (nor-user) fewer data lines on the board, or a controller without four lines | `spi-rx-bus-width`, `spi-tx-bus-width`; the controller's answer to `KW_SPI_MEM_CHECK` | none |
| other partition layout | the board's `partitions` node; `kw,index` keeps the meaning | none |
| an erratum of a silicon revision | a flag property `<vendor>,erratum-<name>` in the binding's `flags`, set by the revision's `soc.dtsi`; the driver tests `cfg->flags`. Example: `kw,erratum-tx-stall` of the model UART (invented, 4.3) | the one driver, +1 flag test |
| a UART / I2C / SPI IP variant (FIFO depth, missing feature) | `"by-compatible"` data or a property of the binding; class limits through `kw_i2c_bus_init()` caps | none |
| a CPU without SysTick | no `arm,armv6m-systick` node, `KW_SOC_HAS_SYSTICK 0` in `kw_soc.h`, `/chosen/kw,system-timer`, `KW_CFG_TICK_FROM_SYSTIMER=1` in the SoC's options | none (R-AL-1 once) |
| other RAM budget | `KW_CFG_SERIAL_RX_RING`, `_TX_RING`, `KW_CFG_RAMDISK_BYTES` in `KW_SOC_CONFIG` / `KW_BOARD_CONFIG`; modules that only use a class keep loading (3.14) | none |
| interrupt lines with more than one priority level among the devices | `interrupts` cells of the derived `soc.dtsi` and `KW_CFG_HANDLER_STACK_SIZE` of the SoC or board (4.11; INT-04); too small a stack does not compile | none |
| board revision with another PLL set-up | the board's `kw_board_clock_init()` (file-by-file inheritance, `KW_CFG_BOARD_CLOCK_INIT=1`) and the `fixed-clock` value beside it | none |
| no clock controller at all (every clock a `fixed-clock`), no partitions | the nodes are simply absent | none: `kw_board_clock_init()` is an empty inline unless the board sets `KW_CFG_BOARD_CLOCK_INIT`; `KW_CFG_STORAGE` leaves stubs (4.8) |

All of it is resolved at build time: 0 B on the target except the flag tests.

### 3.16 Registers of the model IPs

These tables define the virtual peripherals of the host and emulator models. **They describe no real chip.** Width 32 bit,
offsets from `res.base`; "W1C" = write 1 to clear; a write to a reserved bit or a read-only register is a model violation.

`xuart` (`drivers/serial/xuart.h`: `XUART_DATA` ...):

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `DATA` | RW | read: [7:0] oldest received byte, [8] `FE`, [9] `PE`, [10] `BRK`, [11] `OE` (a byte before this one was lost); the read removes it; reading an empty FIFO is a violation. write: [7:0] byte to send; writing a full FIFO is a violation and loses the byte |
| 0x04 | `STATUS` | RO | [0] `RXNE` received data waiting, [1] `TXNF` transmit FIFO has room, [2] `TXIDLE` FIFO and shifter empty |
| 0x08 | `CTRL` | RW | [0] `EN`, [1] `RXIE`, [2] `TXIE`, [3] `PAREN`, [4] `PARODD`, [5] `STOP2`, [6] `FLOW`, [9:8] data bits - 5 |
| 0x0C | `BAUDDIV` | RW | [19:0] input clock / baud, rounded to nearest, >= 1 |

Interrupt level = `EN && ((RXIE && RXNE) || (TXIE && TXNF))`.

`xi2c` (byte-level engine; one command at a time):

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN`, [1] `IE`, [2] `TGT_EN` answer to `OWNADDR` |
| 0x04 | `CLKDIV` | RW | [15:0] SCL rate = input clock / (4 x (`CLKDIV` + 1)) |
| 0x08 | `DATA` | RW | controller role: byte to send / byte received |
| 0x0C | `CMD` | WO | [0] `START` (START or repeated START, then send `DATA` as the address byte), [1] `WRITE` (send `DATA`), [2] `READ` (receive into `DATA`), [3] `STOP`, [4] `NACK` (with `READ`: answer the byte with NACK), [5] `RECOVER` (9 SCL pulses, then STOP), [6] `ABORT` (ends the running command at once: SCL and SDA are released, `ACTIVE` clears, no `DONE` is raised; `BUSBUSY` keeps following the bus lines). Exactly one of bits 0, 1, 2, 3, 5, 6 per write. Any write but `ABORT` while `ACTIVE` is a violation; `STOP` and `RECOVER` are accepted whenever the engine is not `ACTIVE`, also on a bus that was left without a STOP |
| 0x10 | `STATUS` | R / W1C | [0] `DONE` command finished (W1C), [1] `NACK` the byte sent was not acknowledged (valid with `DONE`, cleared by the next command), [2] `ARB` arbitration lost (W1C; the command ended, the bus is released), [3] `BUSBUSY` (RO) between a START and a STOP of anyone, [4] `SCLLOW` (RO), [5] `ACTIVE` (RO); target role: [8] `T_ADDR` own address matched (W1C), [9] `T_READ` (RO) direction of that match, [10] `T_RX` a byte waits in `TDATA` (cleared by writing `TACK`), [11] `T_TX` a byte is needed (cleared by writing `TDATA`), [12] `T_STOP` STOP or repeated START seen (W1C) |
| 0x14 | `OWNADDR` | RW | [6:0] |
| 0x18 | `TDATA` | RW | target role data |
| 0x1C | `TACK` | WO | [0] 0 = acknowledge the received byte, 1 = NACK |

Interrupt level = `EN && IE && (DONE || ARB || T_ADDR || T_RX || T_TX || T_STOP)`. While `T_ADDR`, `T_RX` or `T_TX` is set the
IP holds SCL low (clock stretching) until the driver has answered.

`xspi` (polled, 8-bit words):

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN`, [1] `CPHA`, [2] `CPOL`, [3] `LSBF`, [4] `CSHIGH`, [10:8] chip select number, [16] `CSON` chip select asserted while 1 |
| 0x04 | `CLKDIV` | RW | [15:0] SCK = input clock / (2 x (`CLKDIV` + 1)) |
| 0x08 | `DATA` | RW | write: starts the exchange of one byte (violation while `BUSY` or without `CSON`); read: the byte received, clears `RXVALID` |
| 0x0C | `STATUS` | RO | [0] `BUSY`, [1] `RXVALID` |

`xspmi`:

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN`, [1] `IE` |
| 0x04 | `CMD` | WO | [7:0] command byte as on the wire (`kw_spmi_wire_cmd()`), [11:8] slave or group id, [12] `GROUP`; the write starts the sequence. [16] `ABORT` (written alone): ends a running sequence at once, `BUSY` clears, no `DONE` is raised. Any other write while `BUSY` is a violation |
| 0x08 | `ADDR` | RW | [15:0] register address of the extended and long forms |
| 0x0C-0x18 | `WDATA0..3` | RW | bytes 0..15 to write, byte 0 in bits [7:0] of `WDATA0` |
| 0x1C-0x28 | `RDATA0..3` | RO | bytes read, same order |
| 0x2C | `STATUS` | R / W1C | [0] `DONE` (W1C), [1] `BUSY` (RO), [2] `ACKBIT` (RO) the ACK/NACK bit sampled after a write or command frame, [3] `RDERR` (RO) a read data frame had wrong parity or nobody answered |

Interrupt level = `EN && IE && DONE`.

`xtimer`:

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN` counter runs, [1] `IE`, [2] `PERIODIC`: whenever `MATCH` becomes set (also through `FORCE`) `CMP += PERIOD` |
| 0x04 | `PRESCALE` | RW | [15:0] count rate = input clock / (`PRESCALE` + 1) |
| 0x08 | `COUNT` | RO | 32-bit up-counter, wraps |
| 0x0C | `CMP` | RW | `MATCH` is set when `COUNT` becomes equal to `CMP` |
| 0x10 | `PERIOD` | RW | |
| 0x14 | `STATUS` | R / W1C | [0] `MATCH` |
| 0x18 | `FORCE` | WO | [0] sets `MATCH` |

Interrupt level = `IE && MATCH`.

`xwdt` (counts milliseconds of its own 1 kHz clock, independent of the CPU clock):

| Offset | Name | Access | Bits |
|---|---|---|---|
| 0x00 | `CTRL` | RW | [0] `EN`. Clearing it works only directly after `KEY = 0x57D7` and only in a "stoppable" instance; otherwise the bit stays and a violation is counted |
| 0x04 | `LOAD` | RW | [11:0] time-out in units of 8 ms, 1..4095 |
| 0x08 | `FEED` | WO | 0xA5 restarts the count; any other value is a violation |
| 0x0C | `COUNT` | RO | milliseconds left; 0 when stopped |
| 0x10 | `CAUSE` | R / W1C | [0] `WDT` the last reset came from this watchdog |
| 0x14 | `KEY` | WO | see `CTRL` |

When `COUNT` reaches 0 the model records an expiry (4.13: it does not end the process) and sets `CAUSE.WDT` for the next
"boot".

### 3.17 Tools and file formats

This area adds no Python tool and no file format. The only byte layouts it defines are the model registers (thin-layers: there are no ioctl argument structures).

## 4. Algorithms

### 4.1 Shape of every bus-core entry

```c
/* One body with two entries (thin-layers): held = 1 is kw_spi_transfer_held(). */
static int spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg,
                        const struct kw_spi_buf *bufs, uint32_t n, int held)
{
    struct kw_spi_bus *b = bus->data;
    int r;

    if (cfg == NULL || cfg->hz == 0u || n == 0u) {  /* plus: every bufs[i].len != 0 */
        return KW_EINVAL;                           /* 1. arguments, no hardware touched */
    }
    if (held) {
        if (the owner of b->lock is not kw_thread_self()) {
            return KW_EPERM;                        /* one compare; the owner is a field of the recursive mutex */
        }
        return kw_spi_ctlr_transfer(bus, cfg, bufs, n);     /* no state test: kw_spi_lock() made it under this lock (a) */
    }
    if (!kw_dev_is_ready(bus)) {                    /* 2. state BEFORE the lock: one load */
        return KW_ENODEV;
    }
    r = kw_drv_mutex_lock(&b->lock);                /* 3. the bus lock; KW_EISR is returned, never ignored */
    if (r != KW_OK) {
        return r;
    }
    r = kw_dev_is_ready(bus) ? kw_spi_ctlr_transfer(bus, cfg, bufs, n) : KW_ENODEV;   /* 4. state, under the lock */
    kw_drv_mutex_unlock(&b->lock);
    return r;
}
```

`kw_spi_transfer()` = lock, that body, unlock; the entries of I2C and SPMI have the same shape without the `held` form.

Invariants. (a) The driver core sets the state to `KW_DEV_STOPPING` before it calls `suspend` / `remove`, and those take the
bus lock: a transfer that holds the lock finishes on live hardware, every later one sees "not ready" in step 4. The holder of `kw_spi_lock()` has step 4 behind it, so its whole
locked sequence runs on live hardware and is not cut in the middle by a suspend request; the held entry reads no state (simplified, INT). (b) A
controller operation is entered only with the lock held, so a controller driver needs no lock of its own for its transfer
state; it needs the spinlock of driver rule 5 only for what it shares with its handler. For a loadable controller driver the same lock is what keeps the module loaded while a call is inside it: no reference per user is needed (thin-layers). (c) `kw_<class>_lock()` is steps 2
to 4 without the call (on "not ready" after the lock it unlocks and returns `KW_ENODEV`). (d) A device's own `probe` talks
to its hardware through the controller calls, not through the core (its state is `KW_DEV_STARTING`). (e) Step 2 is not an
optimisation. The data of a controller that was never probed (its clock provider failed, its probe failed before
`kw_<class>_bus_init()`, or its driver is a module that is not loaded yet, the plan for `xspmi`) is zeroed RAM: the mutex
in it never saw `kw_mutex_init()`, and two threads that meet on it make the kernel follow a NULL list pointer with the
kernel lock held (the checker's run on the real kernel). A device becomes ready only after its probe, which initialised
the lock; so nothing touches the mutex of a device that is not ready, and step 4 remains the test that decides.
I2C and SPMI add their range checks in step 1 (3.6, 3.11).

### 4.2 `clk_reg`

```c
#define CLK_REG_MAX_DEPTH 8u    /* longest chain of parents; no recursion (handler stacks are 184 B) */

/* Row of clock id, or NULL (number too high, or a row of zeros). */
static const struct clk_reg_clocks_row *clk_row(const struct kw_device *dev, uint32_t id);
/* Parent the mux selects now: field value 0..3 -> parent0..parent3; no mux -> parent0. */
static uint32_t clk_parent(const struct kw_device *dev, const struct clk_reg_clocks_row *r);
/* Fill chain[0] = id, chain[1] = its parent ... until an input (>= CLK_REG_PARENT_IN1); returns the
 * length, *in = that input. 0: no such clock, an empty row on the way, or longer than MAX_DEPTH. */
static uint32_t clk_chain(const struct kw_device *dev, uint32_t id, uint8_t chain[CLK_REG_MAX_DEPTH], uint32_t *in);
static void clk_gate(const struct kw_device *dev, const struct clk_reg_clocks_row *r, int on)
{   /* no gate: nothing. bit = on XOR GATE_LOW */
    if (r->gate_reg != CLK_REG_NO_REG) {
        if ((on != 0) != ((r->flags & CLK_REG_CLOCKS_F_GATE_LOW) != 0u)) kw_reg_set32(base + r->gate_reg, KW_BIT(r->gate_bit));
        else                                                             kw_reg_clear32(base + r->gate_reg, KW_BIT(r->gate_bit));
    }
}

static int clk_up(dev, id):                         /* the counted enable; also what hw_init runs for a critical clock */
    n = clk_chain(dev, id, chain, &in);             if (n == 0) return KW_EINVAL
    r = kw_clk_enable(in == IN0 ? &cfg->res.clk : &cfg->in1);   if (r != KW_OK) return r   /* another controller: its lock
                                                     * nests inside nothing of ours */
    key = kw_drv_spin_lock(&d->lock)
    for (k = n; k-- > 0; )                          /* root first, the clock itself last */
        if (d->count[chain[k]] == 255) -> undo the ones done (close a gate whose count returns to 0), unlock,
                                          kw_clk_disable(input), return KW_EBUSY
        if (d->count[chain[k]]++ == 0) clk_gate(dev, row(chain[k]), 1)
    unlock;  return KW_OK
enable(dev, id):   return kw_dev_is_ready(dev) ? clk_up(dev, id) : KW_ENODEV

disable(dev, id):
    n = clk_chain(...);                             if (n == 0) return KW_EINVAL
    lock;  floor = (row(id)->flags & CLK_REG_CLOCKS_F_CRITICAL) ? 1 : 0
    if (d->count[id] <= floor) -> unlock, return KW_EINVAL      /* not enabled, or only the floor of a critical clock is
                                                     * left: nobody may take that, whoever calls */
    for (k = 0; k < n; k++)                         /* the clock itself first, root last */
        if (--d->count[chain[k]] == 0) clk_gate(dev, row(chain[k]), 0)
    unlock;  kw_clk_disable(input);  return KW_OK

get_rate(dev, id):
    n = clk_chain(...);                             if (n == 0) return 0
    hz = kw_clk_get_rate(input)
    for (k = n; k-- > 0; ) hz = hz / clk_div(dev, row(chain[k]))
    return hz
clk_div(r): no divider -> 1;  v = (read32(base + r->div_reg) >> r->div_shift) & ((1u << r->div_width) - 1u)
            DIV_POW2 -> 1u << v;   DIV_ONE -> (v != 0 ? v : 1);   else v + 1

set_rate(dev, id, hz):
    r = clk_row(id); if (r == NULL || hz == 0) return KW_EINVAL;  if (r->div_reg == CLK_REG_NO_REG) return KW_ENOTSUP
    p = rate of the parent (get_rate of chain[1], or of the input);  if (p == 0) return KW_EINVAL    /* unknown rate */
    want = hz >= p ? 1 : (p - 1) / hz + 1           /* smallest divisor whose result is not above hz; cannot overflow,
                                                     * and "as fast as possible" (0xFFFFFFFF) gives 1 */
    encode: plain v = want - 1 (want <= 2^width); DIV_ONE v = want (want <= 2^width - 1);
            DIV_POW2 v = smallest v with (1u << v) >= want (v <= 2^width - 1; width <= 5 is checked at probe, so the
            shift is defined);  not representable -> KW_EINVAL
    lock;  kw_reg_update32(base + r->div_reg, ((1u << r->div_width) - 1u) << r->div_shift, v << r->div_shift);  unlock
    return KW_OK                                    /* kw_reg_update32, not KW_REG_FIELD_SET32: the mask comes from the
                                                     * devicetree and is no compile-time constant */

clk_reg_hw_init(dev):                               /* probe, resume; re-runnable */
    for every used row: mux_sel != CLK_REG_NO_SELECT -> kw_reg_update32(base + mux_reg, mask << mux_shift, mux_sel << mux_shift)
    for every used row with count > 0 (resume): open the gates of its chain, root first (the writes of clk_up, no counting)
    for every used row with CRITICAL and count == 0 (probe): r = clk_up(dev, id);  r != KW_OK -> return r
probe, before hw_init: num_clocks > CLK_REG_CLOCKS_MAX -> KW_ENOSPC (possible only with the fallback constant of R-DT-6);
    each of these -> KW_EINVAL: a parent number of a used row that is neither
    an input nor the number of a USED row; DIV_POW2 with div_width > 5; mux_width != 0 without a mux register
```

Invariants: mux fields are written only in `clk_reg_hw_init()`, so the chain of a clock is the same at enable and disable
and the counts stay balanced; a gate register is changed only under the lock; `count[c] > 0` implies gate `c` is open;
the count of a clock is the number of enables of itself and of every clock below it, and a critical clock is one such
enable made by `hw_init` that `disable` refuses to take back. So a critical clock AND every gate on its way to the input
stay open whatever other clocks behind the same gates do (the first version forced only the critical clock's own count,
and a neighbour's enable / disable pair closed the shared parent: the checker's run). A derived clock table cannot
overflow the counts (`CLK_REG_CLOCKS_MAX` is generated from it, R-DT-6) and a parent that the derivative deleted is found
at probe, not at the first enable.

Rates. `clk_reg` restores no divider on resume (4.14). A rate that feeds a device must not change while that device is
ready: UART, I2C, SPI and timer drivers compute their dividers when they are configured and would not notice. The rate of
a controller's input clock is therefore changed by the board hook before the drivers start, or by the device's own
driver, or with the device suspended (its resume programs everything again); glitch behaviour of a real divider is
unknown anyway.

### 4.3 Serial core, model UART driver, console

Rule of the whole core: **every access to the hardware goes through `fifo_fill`, `fifo_read`, `configure`, `rx_irq`,
`tx_irq`, with the port lock held and after a readiness test made under that lock.** A status check and the data access
that follows it are therefore one piece, whoever else uses the port (a thread, a handler, another core), and after
`kw_serial_port_stop()` nobody touches the block. The only exception is the fault path. `p` is `dev->data`; `spin_lock`
is `kw_drv_spin_lock(&p->lock)`. (Listing changed: thin-layers.) Constants: `KW_SERIAL_BURST 16` (bytes per lock hold and per handler entry; it was 32),
`KW_SERIAL_POLL_STEP_US 50`, `KW_SERIAL_POLL_TIMEOUT_US 20000` (two byte times at 1200 baud).

```c
void kw_serial_rx_service(dev)                              /* handler; one lock hold per burst; uint8_t b[KW_SERIAL_BURST] on its stack */
    wake = 0
    key = spin_lock
    n = kw_uart_fifo_read(dev, b, KW_SERIAL_BURST, &status)     /* status belongs to the last byte; a flagged byte ends the burst */
    bad = (status & (FRAME | PARITY | BREAK)) != 0
    if (status & KW_UART_RX_OVERRUN) sat_inc(p->rx_overruns)
    if (bad) sat_inc(p->rx_errors)
    cb = p->rx_cb;  arg = p->rx_arg                         /* the pair, under the lock */
    if (cb != NULL && n != 0) p->flags |= KW_SERIAL_PF_IN_CB
#if KW_CFG_SERIAL_RX_RING > 0
    if (cb == NULL && n != 0)                               /* a byte with an error is counted, not stored */
        put = kw_ring_put(&p->rx_ring, b, n - bad);  p->rx_dropped = saturated(p->rx_dropped + (n - bad - put));  wake = put != 0
#endif
    spin_unlock
    if (cb != NULL && n != 0)                               /* no lock held */
        for (i = 0; i < n; i++) cb(arg, b[i], i == n - 1 ? status : 0)
        key = spin_lock;  p->flags &= ~KW_SERIAL_PF_IN_CB;  spin_unlock
    if (wake) (void)kw_sem_give(&p->rx_sem)                 /* after EVERY entry that stored a byte; the maximum is 1 */
    /* bytes that still wait bring the interrupt again */

int kw_serial_read(dev, buf, len, timeout)
    if (len == 0) return KW_EINVAL
    deadline = (timeout is a number) ? kw_tick_get() + timeout : none;  got = 0
    for (;;)
        do                                                  /* at most KW_SERIAL_BURST bytes per lock hold */
            key = spin_lock;  want = min(len - got, KW_SERIAL_BURST)
            if (!kw_dev_is_ready(dev))      n = KW_ENODEV
            else if (p->rx_cb != NULL)      n = KW_EINVAL
            else if (ring configured && (p->flags & KW_SERIAL_PF_IRQ))
                n = kw_ring_get(&p->rx_ring, buf + got, want)
            else                                            /* no ring, or no interrupt: drain the hardware FIFO */
                n = kw_uart_fifo_read(dev, buf + got, want, &status);  count overrun and errors as above
                if (status & (FRAME | PARITY | BREAK)) { n--; again = 1; }      /* the flagged byte is the last one: not delivered;
                                                             * go round again while the FIFO is not empty, never KW_EAGAIN with data waiting */
            spin_unlock
            if (n > 0) got += n
        while ((n == KW_SERIAL_BURST || again) && got < len)    /* again is 0 at the start of every round */
        if (got > 0) return got
        if (n < 0) { ring: (void)kw_sem_give(&p->rx_sem);  return n; }   /* stopped, or a callback took over: hand the
                                                             * wake-up on to the next blocked reader (a chain) */
        if (timeout == KW_NO_WAIT) return KW_EAGAIN
        left = deadline - now;  if (deadline passed) return KW_ETIMEOUT
        ring:   r = kw_sem_take(&p->rx_sem, left)           /* KW_OK = a token: look again; KW_ETIMEOUT; KW_EISR */
        polled: r = kw_drv_can_block() ? kw_thread_sleep(1) : KW_EISR
        if (r != KW_OK) return r

uint32_t kw_serial_write_polled(dev, buf, len)              /* any context but the fault handler; returns bytes sent */
    for (done = 0, idle = 0; done < len; )
        key = spin_lock
        n = kw_dev_is_ready(dev) ? kw_uart_fifo_fill(dev, buf + done, min(len - done, KW_SERIAL_BURST)) : KW_ENODEV   /* one piece */
        spin_unlock
        if (n < 0) break
        if (n > 0) { done += n;  idle = 0;  continue }
        if (idle >= KW_SERIAL_POLL_TIMEOUT_US) break        /* the transmitter took nothing for 20 ms (flow control): give up;
                                                             * nothing is ever written into a full FIFO */
        kw_drv_udelay(KW_SERIAL_POLL_STEP_US);  idle += KW_SERIAL_POLL_STEP_US
    return done

static uint32_t serial_tx_pump(dev)                         /* port lock held: ring to FIFO, only what the driver took is dropped; 0 without a ring */
    q = kw_ring_span(&p->tx_ring, &avail)                   /* contiguous filled part */
    n = kw_uart_fifo_fill(dev, q, min(avail, KW_SERIAL_BURST));  kw_ring_skip(&p->tx_ring, n);  return n

int kw_serial_write(dev, buf, len)                          /* thin-layers.md 6.1 */
    if (len == 0) return 0                                      /* len > 0x7FFFFFFF: KW_EINVAL, as before */
    done = 0;  held = 0;  poll = 0;  idle = 0
    for (;;)
        key = spin_lock(&p->lock)                               /* a zeroed spinlock is open: no state test before it */
        moved = 0
        ringmode = ring configured && PF_IRQ && !p->panic && !poll          /* decided on every round: stop and panic are seen */
        if (!kw_dev_is_ready(dev))  n = KW_ENODEV
        else if (ringmode)
            n = kw_ring_put(&p->tx_ring, buf + done, min(len - done, KW_SERIAL_BURST));  kw_uart_tx_irq(dev, 1)
            if (held) p->tx_wait = (n == 0)                     /* only the holder of tx_lock writes the flag */
        else                                                    /* polled: no ring, no interrupt, panic, or a caller that cannot wait */
            moved = serial_tx_pump(dev)                         /* ring to FIFO first: older bytes stay in front; 0 without a ring */
            n = moved != 0 || kw_ring_used(&p->tx_ring) != 0 ? 0 : kw_uart_fifo_fill(dev, buf + done, min(len - done, KW_SERIAL_BURST))
        spin_unlock
        if (n < 0) break
        done += n;  if (done == len) break                      /* the fast path ends here: one lock hold, one jump */
        if (n != 0 || moved != 0) { idle = 0;  continue }
        /* nothing moved: the slow path */
        if (!ringmode)                                          /* polled wait, at most KW_SERIAL_POLL_TIMEOUT_US without progress */
            idle += KW_SERIAL_POLL_STEP_US;  if (idle > KW_SERIAL_POLL_TIMEOUT_US) break
            kw_drv_udelay(KW_SERIAL_POLL_STEP_US)
        /* the rest of the round, and `held`, are compiled only with a transmit ring: without one ringmode is always 0 (INT-07) */
        else if (held) (void)kw_sem_take(&p->tx_sem, ticks of 1 s)          /* token or safety time-out: look again */
        else if (!kw_drv_can_block()) poll = 1                  /* handler, interrupts masked, boot: this call drains the ring itself */
        else { n = kw_drv_mutex_lock(&p->tx_lock);  if (n != KW_OK) break;  held = 1 }  /* one waiter per port; the next round sets tx_wait */
    if (held) kw_drv_mutex_unlock(&p->tx_lock)
    return done != 0 ? done : n < 0 ? n : KW_ETIMEOUT           /* nothing sent and no error: KW_ETIMEOUT as in bus-class, never 0 */

static kw_drv_mutex_t serial_line = { .waitq = { &serial_line.waitq, &serial_line.waitq } };      /* what kw_mutex_init() makes; one for all ports */
int kw_serial_write_atomic(dev, buf, len)                   /* (OP-07) works with and without a transmit ring: a port without one has no mutex (INT-07) */
    held = kw_drv_can_block() && kw_drv_mutex_lock(&serial_line) == KW_OK
    n = kw_serial_write(dev, buf, len)
    if (held) kw_drv_mutex_unlock(&serial_line)
    return n                                                /* 60 B on M0 and M3, 32 B of data [compiled]; dropped by the linker when nobody calls it */

void kw_serial_tx_service(dev)                              /* handler; one lock hold per interrupt */
    wake = 0;  key = spin_lock
#if KW_CFG_SERIAL_TX_RING > 0
    if (!p->panic)                                          /* the fault path owns the transmitter and switched the interrupt off */
        serial_tx_pump(dev);  used = kw_ring_used(&p->tx_ring)
        if (used == 0) kw_uart_tx_irq(dev, 0)               /* ring empty: interrupt off, under the lock */
        if (p->tx_wait && used <= KW_CFG_SERIAL_TX_RING / 2u) { p->tx_wait = 0;  wake = 1; }   /* the flag goes exactly with the token */
#else
    kw_uart_tx_irq(dev, 0)                                  /* no ring: nobody should have switched it on */
#endif
    spin_unlock;  if (wake) (void)kw_sem_give(&p->tx_sem)

static void serial_rx_irq_update(dev)                       /* port lock held; the ONE rule for the receive interrupt (INT-07) */
    if (p->flags & KW_SERIAL_PF_IRQ) kw_uart_rx_irq(dev, KW_CFG_SERIAL_RX_RING > 0 || p->rx_cb != NULL)
int kw_serial_set_rx_callback(dev, cb, arg):
    if (!kw_dev_is_ready(dev)) return KW_ENODEV;  if (!(p->flags & KW_SERIAL_PF_IRQ)) return KW_ENOTSUP
    key = spin_lock;  p->rx_cb = cb;  p->rx_arg = arg;  if (kw_dev_is_ready(dev)) serial_rx_irq_update(dev);  spin_unlock   /* the pair in one piece */
    ring: (void)kw_sem_give(&p->rx_sem)                     /* blocked readers find the callback and return KW_EINVAL */
    for (;;) { key = spin_lock;  busy = p->flags & KW_SERIAL_PF_IN_CB;  spin_unlock;  if (!busy) return KW_OK;  kw_drv_udelay(1); }
    /* a handler that copied the OLD pair is still inside rx_service; when the flag is clear every later byte is
     * delivered with the new pair. Bounded by one handler entry (KW_SERIAL_BURST bytes). */
int kw_serial_flush(dev, timeout_ms):                       /* timeout_ms > 60000: KW_EINVAL */
    if (!kw_dev_is_ready(dev)) return KW_ENODEV             /* 4.1 (e): the mutex and the flags of a port that was never probed are zeroed RAM (INT-11) */
    if (!(p->flags & KW_SERIAL_PF_IRQ)) return KW_ENOTSUP   /* no tx_idle operation: "empty" cannot be seen */
    ring: r = kw_drv_mutex_lock(&p->tx_lock);  if (r != KW_OK) return r     /* here and below, "ring:" of tx_lock = with a transmit ring; else there is no mutex */
    for (waited = 0; ; waited += 1000)
        key = spin_lock
        if (!kw_dev_is_ready(dev)) r = KW_ENODEV
        else
            ring: if (ring not empty && !p->panic) kw_uart_tx_irq(dev, 1)   /* also restarts after a panic */
            r = (ring empty && kw_uart_tx_idle(dev)) ? KW_OK : (waited >= timeout_ms * 1000 ? KW_ETIMEOUT : KW_EAGAIN)
        spin_unlock
        if (r != KW_EAGAIN) break
        kw_drv_sleep(1000)
    ring: kw_drv_mutex_unlock(&p->tx_lock)
    return r
int kw_serial_configure(dev, cfg):
    if (!kw_dev_is_ready(dev)) return KW_ENODEV             /* as in flush, whose result the next line drops (INT-11) */
    (void)kw_serial_flush(dev, 100)                         /* best effort: a line held by flow control must not
                                                             * make a reconfiguration impossible */
    ring: r = kw_drv_mutex_lock(&p->tx_lock);  if (r != KW_OK) return r
    key = spin_lock;  r = kw_dev_is_ready(dev) ? kw_uart_configure(dev, cfg) : KW_ENODEV;  if (r == KW_OK) p->cfg = *cfg;  spin_unlock
    ring: kw_drv_mutex_unlock(&p->tx_lock)
    return r
int kw_serial_get_config(dev, cfg), kw_serial_get_stats(dev, st):       /* thin-layers: in the place of two ioctls */
    key = spin_lock;  r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;  if (r == KW_OK) copy p->cfg / the three counters;  spin_unlock;  return r
uint32_t kw_serial_purge(lo, hi):                           /* thin-layers; KW_CFG_MODULES */
    for every i below KW_DT_NUM_DEVICES with kw_dev_class[i] == KW_CLASS_SERIAL, dev = kw_devices[i] (13:25):
        read the pair under the port lock;  rx_cb or rx_arg in [lo, hi) -> kw_serial_set_rx_callback(dev, NULL, NULL), counted;
        its KW_ENODEV (suspended, stopped: no handler runs) -> rx_cb = NULL, rx_arg = NULL under the port lock, counted

int kw_serial_port_init(dev, cfg):                          /* probe; the driver core zeroed *p before EVERY probe (DT 3.15 rule 2; INT-06) */
    ring: kw_drv_mutex_init(&p->tx_lock);  semaphores (initial 0, maximum 1) and rings;  the zeroed spinlock is unlocked
    if (the table has rx_irq, tx_irq and tx_idle) p->flags = KW_SERIAL_PF_IRQ
    key = spin_lock;  r = kw_uart_configure(dev, cfg);  if (r == KW_OK) { p->cfg = *cfg;  serial_rx_irq_update(dev); }  spin_unlock;  return r
                                                            /* the core switches the line of the device on only after probe */
int kw_serial_port_resume(dev):                             /* resume, after the driver's hw_init; nothing is initialised again */
    key = spin_lock;  r = kw_uart_configure(dev, &p->cfg)   /* the settings in force, not the devicetree's */
    if (r == KW_OK && (p->flags & KW_SERIAL_PF_IRQ))
        serial_rx_irq_update(dev)
        ring: if (ring not empty) kw_uart_tx_irq(dev, 1)
    spin_unlock;  return r
void kw_serial_port_stop(dev):                              /* suspend, remove: the state is "stopping" already */
    key = spin_lock                                         /* waits for a hardware access that is in progress */
    if (p->flags & KW_SERIAL_PF_IRQ) { kw_uart_rx_irq(dev, 0);  kw_uart_tx_irq(dev, 0); }
    spin_unlock                                             /* from here on every access of the core sees "not ready" */
    rings: (void)kw_sem_give(&p->rx_sem);  (void)kw_sem_give(&p->tx_sem)   /* first link of the reader chain; the writer */
    ring: r = kw_drv_mutex_lock(&p->tx_lock);  if (r == KW_OK) kw_drv_mutex_unlock(&p->tx_lock)   /* the waiting writer has left; those that
                                                             * queue for the mutex get it one after the other and see "not ready" */
```

Why this is free of lost wake-ups and lost bytes (the receive and the transmit path as written here were also run through
an exhaustive interleaving model, `tmp-bus-class-w2/rev/races.py`: 0 stuck states for 4 to 8 bytes with 1 to 3 readers
and for transmit rings of 2 to 16 bytes; the transmit path of thin-layers in `tmp-thin/design/exp/tx_wait_lock.py`: 1 to 3 writers, rings of 2 to 8 bytes,
with and without stop and with the kill of a writer that holds no mutex, 48 configurations, 0 stuck states).
- **Receive.** A reader blocks only after it saw an empty ring under the port lock. Every byte that is put after that
  moment is followed by a give at the end of the same handler entry; the semaphore (maximum 1) keeps the token if the
  reader is not blocked yet. The first version gave only on the transition "empty to not empty", computed before the put:
  a reader on another core could empty the ring and block between the two steps, and then no later byte was announced
  either: a permanent hang (the checker's model and runs on the real kernel). A token without a byte is harmless: the
  reader looks again.
- **Transmit.** `tx_wait` is written by the writer and read by the handler under the port lock only. The one writer that holds `tx_lock` sets it
  when its put stored nothing, that is while the ring is full; the handler tests it after every burst it moves,
  so the test passes at the latest when the ring has drained to half. The waiter holds a mutex, so the unload scan does not abort it between the token and its next look (thin-layers). A writer puts first and
  enables the interrupt afterwards, both under the lock; the handler disables under the same lock only when the ring is
  empty. The 1 s time-out of the writer is a safety net that no test may ever see expire (6.2).
- **Polled users.** `fifo_fill` and `fifo_read` check before every access; the core calls them under the port lock, the
  handler's bursts included, so two users can never both see the same free FIFO slot or the same received byte, on one
  core or on several. A polled byte that finds no room for 20 ms is dropped, never forced into a full FIFO.
- **Stop.** After the first lock hold of `kw_serial_port_stop()` no context touches the hardware through the core. One
  give per semaphore wakes one waiter; a reader that finds "not ready" gives the semaphore on before it returns, so any
  number of readers wake one after the other. A thread inside a write tests readiness under the port lock on every round
  and leaves; taking `tx_lock` (with a transmit ring) waits for the writer that waits for the ring. Without one nobody waits for a writer: writer, flush and configure test
  readiness under the port lock on every round and touch nothing of the port between two rounds. The driver then switches the block and its clock off.
- **Receiving without a reader** (INT-07). With a receive ring the port receives from its probe on. A port that nobody reads takes one interrupt per burst while bytes arrive, and
  bytes that find the ring full are counted in `rx_dropped`; a board disables the node of a port it does not use. Nothing of this can be left behind by a program that is killed.
- **Rings** are single-producer / single-consumer: the handler on one side, threads serialised by the port lock on the
  other; here both sides hold the port lock anyway. No more than `KW_SERIAL_BURST` bytes are copied per lock hold, so
  interrupts are masked for a bounded, short time whatever the length of a read or write.

Model UART (`xuart.c`, `struct xuart_data { struct kw_serial_port port; }`):

```c
int xuart_isr(const struct kw_device *dev)                 /* no lock and no byte moved here: the core does it
                                                            * with fifo_read / fifo_fill under the port lock */
    ctrl = read32(CTRL);  st = read32(STATUS);  work = 0
    if ((ctrl & XUART_CTRL_RXIE) && (st & XUART_ST_RXNE)) { kw_serial_rx_service(dev); work = 1; }
    if ((ctrl & XUART_CTRL_TXIE) && (st & XUART_ST_TXNF)) { kw_serial_tx_service(dev); work = 1; }
    return work

xuart_fifo_fill(dev, buf, len):  for (n = 0; n < len && (read32(STATUS) & TXNF); n++) write32(DATA, buf[n]);  return n      /* thin-layers */
xuart_fifo_read(dev, buf, len, status):  *status = 0
                        for (n = 0; n < len && (read32(STATUS) & RXNE); )
                            v = read32(DATA);  buf[n++] = v & 0xFF;  *status = (v >> 8) & 0xF    /* bits 11:8 = OE BRK PE FE = KW_UART_RX_* */
                            if (*status != 0) break                                              /* the flagged byte is the last one */
                        return n
xuart_rx_irq(dev, on):  kw_reg_update32(CTRL, RXIE, on ? RXIE : 0)       xuart_tx_irq: the same with TXIE
xuart_tx_idle(dev):     (read32(STATUS) & TXIDLE) != 0
xuart_configure(dev, c): data bits 5..8, parity, stop 1..2, flow -> CTRL fields (KW_ENOTSUP otherwise);  baud 0 -> KW_EINVAL
                        rate = kw_clk_get_rate(&cfg->res.clk);  div = (rate + c->baud / 2) / c->baud
                        div 0 or > 0xFFFFF or rate / div off by more than 3 % -> KW_EINVAL
                        write32(CTRL, 0); write32(BAUDDIV, div); write32(CTRL, new | EN | kept RXIE / TXIE);
                        if (cfg->flags & XUART_F_ERR_TX_STALL) write32(BAUDDIV, div)       /* erratum, below */
xuart_hw_init(dev):     kw_clk_enable(&cfg->res.clk); xuart_configure(dev, {cfg->baud, 8, none, 1, flow flag})
probe:                  kw_clk_enable(&cfg->res.clk);  kw_serial_port_init(dev, &{cfg->baud, 8, none, 1, flow flag})
suspend, remove:        kw_serial_port_stop(dev);  kw_reg_poll32(STATUS, TXIDLE, TXIDLE, 100000);  write32(CTRL, 0);  clock off
resume:                 kw_clk_enable(&cfg->res.clk);  kw_serial_port_resume(dev)
```

The file ends with the table `xuart_api` and the driver object `kw_drv_xuart` (3.1; thin-layers).
`kw,erratum-tx-stall` is an INVENTED erratum of the model IP that shows the mechanism of FRAME 8a rule 5: on the affected
revision the transmitter does not start after `EN` rises until `BAUDDIV` is written once more. The driver tests the flag;
it never asks for a chip.

Console (`console.c`, first line `#include "devicetree_generated.h"`). `kw_console_putc(c)` is
`kw_serial_write_polled(KW_DT_CONSOLE, &c, 1)` of the core: readiness,
room and write under the port lock, the byte dropped after 20 ms without room; `kw_console_write()` is the same call with its length, up to 16 bytes per lock hold (thin-layers). The fault path
(`ops` = `KW_API(KW_DT_CONSOLE, struct kw_serial_ops)`):

```c
void kw_console_fault_putc(void *ctx, char c)
    if (!kw_dev_is_ready(KW_DT_CONSOLE)) return            /* not probed yet, failed or suspended: a fault handler never
                                                            * touches a block whose clock may be off */
    if (!p->panic) {                                       /* first byte of a dump */
        p->panic = 1;                                      /* a plain store of its own byte, no lock: the lock's owner
                                                            * may be the faulted context */
        if (ops->tx_irq != NULL) ops->tx_irq(KW_DT_CONSOLE, 0);
    }
    b = (uint8_t)c
    for (n = 0; ops->fifo_fill(KW_DT_CONSOLE, &b, 1) == 0 && n < 400; n++) kw_drv_udelay(50);
void kw_console_fault_end(void)
    p->panic = 0                                           /* a plain store again; no hardware access */
```

While `panic` is set the handler takes nothing out of the transmit ring (it tests `panic` under the port lock before every
burst; at most the one burst whose lock hold was in progress still leaves) and thread writers go the polled way (they
decide on every round). What the ring held stays there and is sent in order after `kw_console_fault_end()` by the next
write or `kw_serial_flush()`; if the system halts after the dump, it is lost. Two limits are stated, not hidden: (1) on
several cores the other cores keep running during a dump, and what they write through the polled path can appear
between the characters of the dump (section 10 item 17); (2) the fault path's `tx_irq(dev, 0)` and its `fifo_fill` run
without the port lock and can collide with a lock holder on another core; the price is at worst one damaged character,
which is accepted for a path that must never block. Without a call to `kw_console_fault_end()` after a fault the system
survives (`KW_FAULT_KILL_THREAD`), output stays polled: correct, but slow (R-KN-1).

### 4.4 I2C core and model controller

Core checks before the lock: `addr > 0x7F` or `num == 0` or (`len != 0` and `buf == NULL`) -> `KW_EINVAL`; `len == 0` without
`KW_I2C_CAP_ZERO_LEN`, `len > max_len`, `num > max_msgs` -> `KW_ENOTSUP`. `kw_i2c_bus_init()` and `kw_i2c_set_speed()` refuse
`hz < KW_I2C_MIN_HZ` (138) with `KW_EINVAL` before the driver is called: below it 9 bit times do not fit the 16 bits of
`byte_us` and the time limit would be shorter than the transfer. After `set_speed` succeeded they store `hz` and
`byte_us = (9000000 + hz - 1) / hz`.

Model controller, `struct xi2c_data { struct kw_i2c_bus bus; kw_drv_spin_t irq_lock; struct kw_drv_wait wait;
const struct kw_i2c_msg *msg; uint32_t ctrl; uint16_t pos; uint8_t state; int8_t result; uint8_t tnack; uint8_t need_stop; }`:

```c
xi2c_xfer(dev, addr, msgs, num):                    /* bus lock held by the core */
    if (d->need_stop && xi2c_stop(dev) != KW_OK) return KW_EBUSY     /* an earlier transfer still owes its STOP: SCL is held */
    if (read32(STATUS) & BUSBUSY)                   /* someone else is on the bus */
        if (kw_reg_poll32(STATUS, BUSBUSY, 0, 1000) != KW_OK) return KW_EBUSY     /* longer waits belong to the caller */
    r = KW_OK
    for (i = 0; i < num && r == KW_OK; i++)         /* i > 0: a repeated START */
        r = xi2c_run(dev, ST_ADDR, &msgs[i], (addr << 1) | (msgs[i].flags & KW_I2C_M_READ), XI2C_CMD_START,
                     kw_i2c_msg_timeout_us(&d->bus, msgs[i].len))
    if (r != KW_EAGAIN)                             /* arbitration lost: the bus is not ours, no STOP */
        s = xi2c_stop(dev);  if (r == KW_OK) r = s
    return r

static int xi2c_run(dev, state, msg, data, cmd, limit_us):   /* ONE command chain: started under irq_lock, ended by the handler */
    key = spin_lock(&d->irq_lock)
    d->msg = msg; d->pos = 0; d->result = KW_OK; d->state = state
    kw_drv_wait_prepare(&d->wait, dev)
    if (state == ST_ADDR) write32(DATA, data)
    write32(CMD, cmd)
    spin_unlock
    if (kw_drv_wait(&d->wait, dev, xi2c_isr, limit_us) == KW_OK) return d->result
    key = spin_lock(&d->irq_lock)                   /* driver rule 7: the command may still be ACTIVE */
    d->state = ST_IDLE
    write32(CMD, XI2C_CMD_ABORT)                    /* the only write allowed while ACTIVE: ends the command and
                                                     * releases SCL and SDA (3.16) */
    write32(STATUS, DONE | ARB)                     /* a completion that came in between is dropped */
    spin_unlock
    return KW_ETIMEOUT
static int xi2c_stop(dev):                          /* STOP goes through the handler like every other command */
    r = xi2c_run(dev, ST_STOP, NULL, 0, XI2C_CMD_STOP, 4 * d->bus.byte_us)
    d->need_stop = (r != KW_OK)                     /* SCL held: the STOP is owed and sent before the next transfer */
    return r

xi2c_isr(dev):                                      /* handler, or the poll service of kw_drv_wait() */
    key = spin_lock(&d->irq_lock)
    st = read32(STATUS);  work = xi2c_target(dev, st)                   /* below; only with KW_CFG_I2C_TARGET */
    if (st & (DONE | ARB))
        write32(STATUS, st & (DONE | ARB));  work = 1                   /* clear exactly what was read */
        m = d->msg
        if (d->state == ST_IDLE)       ;                                /* nobody waits */
        else if (st & ARB)             finish(KW_EAGAIN)
        else switch (d->state)
        ST_ADDR:  if (st & NACK)            finish(KW_ENODEV)
                  else if (m->len == 0)     finish(KW_OK)
                  else if (m->flags & READ) { d->state = ST_READ;  write32(CMD, READ | (m->len == 1 ? NACK : 0)); }
                  else                      { d->state = ST_WRITE; write32(DATA, m->buf[0]); write32(CMD, WRITE); }
        ST_WRITE: if (st & NACK)            finish(KW_EIO)
                  else if (++d->pos == m->len) finish(KW_OK)
                  else                      { write32(DATA, m->buf[d->pos]); write32(CMD, WRITE); }
        ST_READ:  m->buf[d->pos++] = read32(DATA)
                  if (d->pos == m->len)     finish(KW_OK)
                  else                      write32(CMD, READ | (d->pos == m->len - 1 ? NACK : 0))
        ST_STOP:                            finish(KW_OK)               /* STOP or RECOVER is out */
    spin_unlock;  return work
finish(r): d->result = r; d->state = ST_IDLE; kw_drv_wake(&d->wait)
```

Invariants: at most one command is in flight; EVERY command, the STOP included, is written under `irq_lock` while the
engine is not `ACTIVE`, and its `DONE` is taken by the handler, never by a poll beside the handler (the first version
polled for the `DONE` of the STOP, which the handler had already cleared: 4 byte times lost after every transfer). The
one write made while a command may be `ACTIVE` is `ABORT` after a time-out. `state` changes only under `irq_lock`;
between two messages the controller holds the bus (no STOP), so the next `START` is a repeated START. After any result
but `KW_EAGAIN` a STOP has been sent, or, when the clock line is held, the lines are released (`ABORT`), `need_stop` is
set and the STOP goes out before the next transfer; while it cannot, transfers return `KW_EBUSY` and `kw_i2c_recover()`
is the way out. `set_speed`: `div = ceil(rate / (4 x hz)) - 1`, `KW_EINVAL` above 0xFFFF or with rate 0. `recover`:
`xi2c_run(dev, ST_STOP, NULL, 0, XI2C_CMD_RECOVER, 20 x byte_us)`, then `KW_ETIMEOUT` if `STATUS.BUSBUSY` or `SCLLOW`
stays, else `need_stop = 0` and `KW_OK`.

Target role (inside `xi2c_isr`, same lock; the IP stretches the clock until each answer):

```c
xi2c_target(dev, st):
    if (st & T_STOP) { write32(STATUS, T_STOP); kw_i2c_target_event(dev, KW_I2C_TARGET_STOP, &v); d->tnack = 0; }
    if (st & T_ADDR)
        write32(STATUS, T_ADDR)
        if (st & T_READ) { v = 0xFF; kw_i2c_target_event(dev, KW_I2C_TARGET_READ_REQUESTED, &v); write32(TDATA, v); }
        else             d->tnack = (kw_i2c_target_event(dev, KW_I2C_TARGET_WRITE_REQUESTED, &v) < 0)
    if (st & T_RX)   { v = read32(TDATA)
                       nack = d->tnack || kw_i2c_target_event(dev, KW_I2C_TARGET_WRITE_RECEIVED, &v) < 0
                       write32(TACK, nack); }
    if (st & T_TX)   { v = 0xFF; kw_i2c_target_event(dev, KW_I2C_TARGET_READ_PROCESSED, &v); write32(TDATA, v); }
    return any of the four bits was set
```

A STOP is reported before the address of the next exchange. `READ_PROCESSED` is raised when the controller on the bus
acknowledged the previous byte; the byte fetched then may never be sent (STOP instead): the backend counts on `STOP`, not
on events. `kw_i2c_target_register()`: bus lock, `KW_EBUSY` if `target_cb != NULL`, `kw_dev_get()`, store `cb` / `arg`
(pointer and argument are stored before `target_enable` is called), `target_enable`; on its failure undo.
`kw_i2c_target_purge(lo, hi)` (thin-layers; `KW_CFG_MODULES` and `KW_CFG_I2C_TARGET`): `kw_i2c_target_unregister()` for every device `kw_devices[i]` with
`kw_dev_class[i] == KW_CLASS_I2C` (13:25) whose `cb` or `arg` lies in the range; returns their number.
`kw_i2c_target_unregister()`: `target_disable` (the driver clears `TGT_EN` and the causes under `irq_lock`: no handler
is inside the callback afterwards, because the handler calls it with that lock held), clear `cb`, `kw_dev_put()`.
The target callback therefore runs with the driver's `irq_lock` held and interrupts masked: it is short and must not
call the I2C API of the same bus (3.6 says so at the type). `kw_i2c_target_event()` with no target registered returns
`KW_ENODEV` for the two write events, so the driver answers NACK, and 0 for the others (`*val` untouched: 0xFF is sent).

```c
xi2c_hw_init(dev):        kw_clk_enable(&cfg->res.clk);  write32(CTRL, 0);  write32(STATUS, DONE | ARB | T_ADDR | T_STOP)
                          d->ctrl = EN | IE;  write32(CTRL, d->ctrl);  d->state = ST_IDLE;  d->need_stop = 0
                          return d->bus.hz != 0 ? xi2c_set_speed(dev, d->bus.hz) : KW_OK   /* resume: speed in force */
probe:                    hw_init, then kw_i2c_bus_init(dev, cfg->bus_hz, KW_I2C_CAP_ZERO_LEN | KW_I2C_CAP_RECOVER |
                          (KW_CFG_I2C_TARGET ? KW_I2C_CAP_TARGET : 0), 0, 0). The zeroed data is a free irq_lock and an idle
                          wait object; the class part (mutex, time-out) is set up once, here, and never again on resume
target_enable(dev, own):  own > 0x7F -> KW_EINVAL;  lock;  write32(OWNADDR, own);  d->ctrl |= TGT_EN;  write32(CTRL, d->ctrl);  unlock
target_disable(dev):      lock;  d->ctrl &= ~TGT_EN;  write32(CTRL, d->ctrl);  write32(STATUS, T_ADDR | T_STOP);  d->tnack = 0;  unlock
```

`kw_i2c_bus_init()` is called once, in probe; a resume only programs the speed in force again.

### 4.5 SPI model controller

> **ORDER OF THE OWNER, 2026-12-24 15:05 (`decisions/shared.md` section 21, last entry): user programs access the SPI NOR flash by physical address without a file system; protection, quad mode and security registers
> are mandatory. `nor-user.md` holds the interfaces and wins over this section. Main sizes: 32, 64, 128 Mbit. Two example controllers (xspi, xqspi), DMA. The file exists and was checked: build from it; what it changes here is marked "(nor-user)". (nor-user)**


```c
struct xspi_data { struct kw_spi_bus bus; uint32_t ctrl; uint32_t byte_us; };

xspi_transfer(dev, cfg, bufs, n):                   /* bus lock held */
    if (cfg->bits != 8 || cfg->cs >= dcfg->num_cs) return KW_ENOTSUP
    if (cfg->hz == 0) return KW_EINVAL              /* the core checks it too; a direct controller call has no core */
    if (kw_spi_cfg_is_new(&d->bus, cfg))            /* compares CONTENTS (3.7) */
        rate = kw_clk_get_rate(&dcfg->res.clk);  half = rate / 2 + (rate & 1)                    /* ceil(rate / 2) */
        div = cfg->hz >= half ? 1 : (half - 1) / cfg->hz + 1          /* SCK = rate / (2 x div) <= hz; no overflow for any hz */
        sck = div <= 0x10000 ? rate / (2 * div) : 0
        if (sck == 0) { kw_spi_cfg_forget(&d->bus); return KW_EINVAL; }   /* no clock, or below what CLKDIV can make */
        write32(CLKDIV, div - 1)
        d->byte_us = 100 + 16000000 / sck           /* two byte times + 100 us: follows the rate in force */
        d->ctrl = EN | mode bits (CPHA, CPOL, LSBF, CSHIGH) | (cfg->cs << 8)
        write32(CTRL, d->ctrl)                      /* mode, polarity and chip select number settle with the chip
                                                     * select RELEASED: no clock edge at the moment of selection */
    write32(CTRL, d->ctrl | XSPI_CTRL_CSON);  r = KW_OK
    for each buffer, for each byte i:
        write32(DATA, tx != NULL ? tx[i] : 0xFFu)
        r = kw_reg_poll32(STATUS, RXVALID, RXVALID, d->byte_us);  if (r != KW_OK) goto out
        v = read32(DATA);  if (rx != NULL) rx[i] = (uint8_t)v
out: write32(CTRL, d->ctrl)                         /* chip select off on every path */
    return r
xspi_hw_init(dev):  kw_clk_enable(&cfg->res.clk);  write32(CTRL, 0);  kw_spi_cfg_forget(&d->bus)
probe:              hw_init, kw_spi_bus_init(dev)
```

A real driver follows the same two-step rule (configuration with the chip select released, then the select) and derives
every time limit from the rate in force, never from a constant.

(nor-user) `xspi` also has `mem`: the phases opcode, address, dummy, data of ONE chip-select cycle, each with its number of lines; in the dummy phase the lines of the address phase are high for at least two clocks. With `KW_SPI_MEM_CHECK` it returns before any register access.

### 4.6 SPI NOR command engine (`spi_nor_cmd.h`)

> **ORDER OF THE OWNER, 2026-12-24 15:05 (`decisions/shared.md` section 21, last entry): user programs access the SPI NOR flash by physical address without a file system; protection, quad mode and security registers
> are mandatory. `nor-user.md` holds the interfaces and wins over this section. Main sizes: 32, 64, 128 Mbit. Two example controllers (xspi, xqspi), DMA. The file exists and was checked: build from it; what it changes here is marked "(nor-user)". (nor-user)**


(nor-user) This engine stays as written for transport 2 (`spinor_cb.c`), and `nor_wait_ready()`, `nor_busy()`, `nor_settle()`, `nor_write_enable()`, `nor_detect()`, `nor_size()` for both. In transport 1 `nor_io()` becomes one `kw_spi_mem_held()`; read, program and erase take opcode, lines, dummy clocks
and limits from the entry, test the protection before each piece and release the bus between pieces (nor-user 3.5, 7); `spi_nor_hw_init()` is nor-user 4.3; `nor_settle()` also ends a Macronix OTP mode. The options `FAST_READ` and `ERASE_64K` and the property `kw,erase-64k` below are gone.

The including file defines `nor_dev_t`, `static int nor_io(nor_dev_t d, const uint8_t *hdr, uint32_t hdr_len,
const void *tx, void *rx, uint32_t len)` (ONE chip-select cycle: send `hdr`, then, if `len != 0`, exchange `len` data bytes),
`static uint32_t nor_pause(nor_dev_t d, uint32_t us)` (wait; returns the microseconds known to have passed) and
`static uint8_t *nor_state(nor_dev_t d)` (one byte of the device: 0 not initialised, `NOR_ST_READY 1`, `NOR_ST_BUSY 2`).
Opcodes: `NOR_OP_WREN 0x06`, `NOR_OP_RDSR 0x05`, `NOR_OP_RDID 0x9F`,
`NOR_OP_READ 0x03`, `NOR_OP_FAST_READ 0x0B`, `NOR_OP_PP 0x02`, `NOR_OP_SE4K 0x20`, `NOR_OP_BE64K 0xD8`, `NOR_OP_RSTEN 0x66`,
`NOR_OP_RST 0x99`; status bits `NOR_SR_WIP 0x01`, `NOR_SR_WEL 0x02`.

```c
static int nor_cmd(nor_dev_t d, uint8_t op) { return nor_io(d, &op, 1u, NULL, NULL, 0u); }
static int nor_status(nor_dev_t d, uint8_t *sr) { uint8_t op = NOR_OP_RDSR; return nor_io(d, &op, 1u, NULL, sr, 1u); }

/* Poll the status register until WIP is clear. Never gives up before limit_ms have been waited and
 * reads once more after the last pause. Ten polls 100 us apart, then one per millisecond.
 * nor_pause() returns the time that is KNOWN to have passed: us, or 0 when a hook of the caller
 * did the waiting (transport 2), whose duration nobody knows; that transport defines NOR_MAX_POLLS. */
static int nor_wait_ready(nor_dev_t d, uint32_t limit_ms)
{
    uint32_t waited = 0u, step = 100u;
#ifdef NOR_MAX_POLLS
    uint32_t polls = 0u;
#endif
    uint8_t sr;

    for (;;) {
        int r = nor_status(d, &sr);
        if (r != KW_OK) return r;
        if ((sr & NOR_SR_WIP) == 0u) return KW_OK;
        if (waited >= limit_ms * 1000u) return KW_ETIMEOUT;        /* limit_ms <= 600,000: no overflow */
#ifdef NOR_MAX_POLLS
        if (++polls > NOR_MAX_POLLS) return KW_ETIMEOUT;
#endif
        waited += nor_pause(d, step);
        if (waited >= 1000u) step = 1000u;
    }
}
#if !KW_CFG_SPI_NOR_READ_ONLY
/* A program or erase whose wait timed out leaves the chip working: it ignores 03h and the bus then
 * reads 0xFF. *nor_state(d) remembers that; the next operation looks at the status first. */
static int nor_busy(nor_dev_t d, int r)                     /* filter for the waits of program and erase */
{
    if (r == KW_ETIMEOUT) *nor_state(d) = NOR_ST_BUSY;
    return r;
}
static int nor_settle(nor_dev_t d)                          /* first step of read, program and erase */
{
    uint8_t sr;
    int r;

    if (*nor_state(d) != NOR_ST_BUSY) return KW_OK;
    r = nor_status(d, &sr);
    if (r != KW_OK) return r;
    if ((sr & NOR_SR_WIP) != 0u) return KW_ETIMEOUT;        /* still at it: one status read, no data, no second wait */
    *nor_state(d) = NOR_ST_READY;
    return KW_OK;
}
#else
#define nor_settle(d) KW_OK                                 /* an image that never writes has nothing to remember */
#endif
static int nor_write_enable(nor_dev_t d)                    /* 06h, then the status must show WEL */
{
    uint8_t sr;
    int r = nor_cmd(d, NOR_OP_WREN);
    if (r == KW_OK) r = nor_status(d, &sr);
    return r != KW_OK ? r : ((sr & NOR_SR_WEL) != 0u ? KW_OK : KW_EIO);
}
static void nor_hdr(uint8_t h[5], uint8_t op, uint32_t a) { h[0] = op; h[1] = a >> 16; h[2] = a >> 8; h[3] = a; h[4] = 0xFFu; }

nor_read(d, off, buf, len, fast):
    r = nor_settle(d);  if (r != KW_OK) return r
    nor_hdr(h, fast ? 0x0B : 0x03, off);  return nor_io(d, h, fast ? 5 : 4, NULL, buf, len)
nor_program(d, off, src, len, limit_ms):
    r = nor_settle(d);  if (r != KW_OK) return r
    while (len != 0)
        n = SPI_NOR_PAGE - (off & (SPI_NOR_PAGE - 1));  if (n > len) n = len     /* never across a page */
        r = nor_write_enable(d);                         if (r != KW_OK) return r
        nor_hdr(h, NOR_OP_PP, off);  r = nor_io(d, h, 4, src, NULL, n);           if (r != KW_OK) return r
        r = nor_busy(d, nor_wait_ready(d, limit_ms));    if (r != KW_OK) return r
        off += n; src += n; len -= n
nor_erase(d, off, len, limit_ms, big):                   /* off, len multiples of 4096, checked by the caller;
                                                          * big != 0: this part erases exactly 64 KiB with D8h */
    r = nor_settle(d);  if (r != KW_OK) return r
    while (len != 0)
        op = NOR_OP_SE4K; n = 4096; lim = limit_ms
        #if KW_CFG_SPI_NOR_ERASE_64K
        if (big && (off & 0xFFFFu) == 0 && len >= 0x10000u) { op = NOR_OP_BE64K; n = 0x10000u; lim = 10u * limit_ms; }
        #endif
        r = nor_write_enable(d);  nor_hdr(h, op, off);  r = nor_io(d, h, 4, NULL, NULL, 0)
        r = nor_busy(d, nor_wait_ready(d, lim))          (return at the first r != KW_OK);  off += n; len -= n
nor_detect(d, id, ready_ms):       /* KW_OK; KW_ENODEV no chip answers; KW_ETIMEOUT a chip answers but stays busy;
                                    * bus errors unchanged */
    #if KW_CFG_SPI_NOR_SOFT_RESET
    nor_cmd(d, NOR_OP_RSTEN); nor_cmd(d, NOR_OP_RST); nor_pause(d, NOR_RESET_US (100))
    #endif
    for (attempt = 0; ; attempt++)
        op = NOR_OP_RDID;  r = nor_io(d, &op, 1, NULL, id, 3);                    if (r != KW_OK) return r
        if (!((id[0] == 0x00 && id[1] == 0x00) || (id[0] == 0xFF && id[1] == 0xFF))) break
        if (attempt == 1) return KW_ENODEV               /* invalid twice */
        r = nor_status(d, &sr);                                                  if (r != KW_OK) return r
        if (sr == 0xFF) return KW_ENODEV                 /* nobody drives the line: no second ID, no waiting */
        if (sr & NOR_SR_WIP) { r = nor_wait_ready(d, ready_ms);  if (r != KW_OK) return r; }
                                                         /* reset in the middle of an erase: let it finish. WIP clear
                                                          * (also 0x00: the erase may have ended between the two reads):
                                                          * the ID is simply read once more */
    return nor_wait_ready(d, ready_ms)
nor_size(id, given):  given != 0 -> given;  0x10 <= id[2] <= 0x18 -> 1u << id[2];  else 0 (unknown)
```

Bus traffic for the cases the existing model sees is as today (ID, status polls, 06h + status, 02h in two buffers, 20h),
so its counters `programs`, `erases`, `max_page_run` and the power-cut points do not move; an absent chip (all ones) is
refused after ID + one status read, without waiting. Detection: the callers pass `ready_ms` = 10 x the limit of a 4 KiB
erase, the allowance of a 64 KiB erase, whatever the options of the image are: the erase that a reset interrupted may
have been started by another image (the firmware that ran before, with another setting of the option). The wait costs time only
when the status really shows WIP. A chip that stays busy is `KW_ETIMEOUT`, not "absent": the driver core counts the
device as failed and the reason can be read from the state.

Transport 1, `spi_nor.c` (devicetree device):

```c
typedef const struct kw_device *nor_dev_t;
static int nor_io(nor_dev_t dev, const uint8_t *hdr, uint32_t hdr_len, const void *tx, void *rx, uint32_t len)
{
    const struct spi_nor_cfg *cfg = dev->cfg;
    struct spi_nor_data *d = dev->data;
    const struct kw_spi_buf bufs[2] = { { hdr, NULL, hdr_len }, { tx, rx, len } };

    return kw_spi_transfer_held(cfg->bus, &d->spi, bufs, len != 0u ? 2u : 1u);   /* under the bus lock of the caller (thin-layers) */
}
static uint32_t nor_pause(nor_dev_t dev, uint32_t us) { (void)dev; kw_drv_sleep(us); return us; }
static uint8_t *nor_state(nor_dev_t dev) { return &((struct spi_nor_data *)dev->data)->state; }
#include "spi_nor_cmd.h"

int spi_nor_hw_init(dev):
    d->spi = (struct kw_spi_config){ cfg->max_hz, KW_SPI_MODE_0, 8, cfg->cs, 0 };  d->state = 0
    #if !KW_CFG_SPI_NOR_FAST_READ
    if (cfg->flags & SPI_NOR_F_FAST_READ) return KW_ENOTSUP      /* max_hz was chosen for 0Bh: never 03h at that rate */
    #endif
    r = kw_spi_lock(cfg->bus);  if (r != KW_OK) return r     /* nor_io() needs the bus lock (thin-layers) */
    r = nor_detect(dev, d->id, 10 * cfg->erase_ms);  kw_spi_unlock(cfg->bus);  if (r != KW_OK) return r
    d->size = nor_size(d->id, cfg->size);       if (d->size == 0) return KW_EINVAL
    if (cfg->size != 0 && d->id[2] >= 0x10 && d->id[2] <= 0x18 && (1u << d->id[2]) < cfg->size) return KW_EINVAL
    d->state = NOR_ST_READY;  return KW_OK

static int spi_nor_op(dev, off, len, kind, buf):         /* read, write and erase share this frame */
    if (off > d->size || len > d->size - off) return KW_EINVAL
    if (kind != READ && (cfg->flags & SPI_NOR_F_RO)) return KW_EPERM
    if (kind == ERASE && ((off | len) & (SPI_NOR_SECTOR - 1))) return KW_EINVAL
    r = kw_spi_lock(cfg->bus);                           if (r != KW_OK) return r   /* the whole operation, D5; its transfers are
                                                             * kw_spi_transfer_held(): one mutex round trip per operation (thin-layers) */
    r = !kw_dev_is_ready(dev) ? KW_ENODEV : (the engine function of `kind`:
            nor_read(dev, off, buf, len, fast), nor_program(dev, off, buf, len, cfg->prog_ms),
            nor_erase(dev, off, len, cfg->erase_ms, big))
    kw_spi_unlock(cfg->bus);  return r
    /* fast = KW_CFG_SPI_NOR_FAST_READ && (cfg->flags & SPI_NOR_F_FAST_READ);
     * big  = KW_CFG_SPI_NOR_ERASE_64K && (cfg->flags & SPI_NOR_F_ERASE_64K): both are facts of the fitted part */
suspend, remove:  r = kw_spi_bus_lock(cfg->bus);  if (r == KW_OK) kw_spi_bus_unlock(cfg->bus);   /* wait for a running operation */
geometry:  { 1, d->size, SPI_NOR_SECTOR, KW_STORAGE_F_AND_WRITE | (RO ? KW_STORAGE_F_READ_ONLY : 0) }
```

Transport 2, `spinor_cb.c` (`kw_spinor_t`): defines `NOR_MAX_POLLS 4000000u` (today's `NOR_BUSY_POLLS`) before it includes
the engine. `nor_io` = `select(ctx, 1)`, `xfer(ctx, hdr, NULL, hdr_len)`, `if (len) xfer(ctx, tx, rx, len)`, `select(ctx,
0)`, returns `KW_OK`. `nor_pause(nor, us)`: with the hook set `nor->wait(nor->ctx); return 0;`, else `kw_drv_sleep(us);
return us;`. A hook may return at once (today's hook yields): with a hook the wait is therefore bounded by the poll
count exactly as today, never by the time limits, and a slow erase behind a yielding hook does not time out early;
without a hook it is bounded by time. `nor_state(nor)` = `&nor->state`. `kw_spinor_init()`: NULL `select` / `xfer` ->
`KW_EINVAL`; `nor_detect(nor, nor->id, 30000)`, whose `KW_ENODEV` and `KW_ETIMEOUT` become `KW_EIO` (the result today's
callers test); `nor_size()`, 0 -> `KW_EINVAL`; size outside 16 KiB..16 MiB or not a multiple of 4096 -> `KW_EINVAL`; fills
`dev` with `read` (0, or the negative result of the busy check after a program or erase that timed out),
`prog` (limit 100 ms), `erase` (limit 3000 ms, never D8h), `sync = NULL`, sizes 1 / 1 / 4096 / size / 4096.

### 4.7 Flash and block class cores

(thin-layers) The cores hold the real copies of the one-jump functions, the registration and the export lines. The file read and write, `file_ro()` and the
tables `kw_flash_storage_ops`, `kw_block_storage_ops` with their glue functions are gone. The static assertion of 3.1 on `KW_API_NONE_OPS` matters here most: the flash table
of `nor-user.md` is the longest of all classes (14 operations; INT-13).

`ramdev`: `read` / `write` = bounds check + `memcpy` on `d->mem`, geometry `{512, KW_CFG_RAMDISK_BYTES / 512, 0, 0}`.

### 4.8 Partition layer (`kw_storage.c`)

```c
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    const struct kw_device *dev = kw_storage[p->storage];

    if (unit > p->count || count > p->count - unit) {
        return KW_EINVAL;                           /* the window: no overflow, no access outside */
    }
    switch (kw_storage_class[p->storage]) {         /* (thin-layers, 13:25) one branch, then the class function: one jump, no second table */
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_read(dev, p->start + unit, buf, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_read(dev, p->start + unit, buf, count);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_read(dev, p->hw_part, p->start + unit, buf, count);
#endif
    default:             return KW_ENOTSUP;
    }
}
/* kw_part_write, kw_part_erase: the same, after  if (p->flags & KW_PART_RO) return KW_EPERM;
 *
 *           flash                 block               mmc
 * write     kw_flash_write        kw_block_write      kw_emmc_write (a single block is made reliable there, emmc.md 4.6; INT-08):
 *                                                     case KW_CLASS_MMC: return kw_emmc_write(dev, p->hw_part, p->start + unit, buf, count);
 * erase     kw_flash_erase        KW_OK, nothing      KW_OK, nothing
 * sync      KW_OK                 kw_block_sync       kw_emmc_sync
 * geometry  kw_flash_geometry     kw_block_geometry   unit 512, count = sec_count or boot_blocks of kw_emmc_get_info(), erase_units 0,
 *                                                     flags 0; KW_EINVAL for an area the device lacks                              */

kw_part_find(index):  linear search of kw_partitions[0..KW_DT_NUM_PARTITIONS) for .index == index

kw_blockdev_from_partition(p, pb, block_bytes):
    r = geometry of the DEVICE, by the same branch, into g;      if (r != KW_OK) return r
    if (p->start > g.count || p->count > g.count - p->start)     return KW_EINVAL   /* exceeds the device */
    eb = g.erase_units * g.unit
    if (block_bytes == 0) block_bytes = eb != 0 ? eb : 4096
    if (block_bytes % g.unit != 0 || (eb != 0 && (block_bytes % eb != 0 || p->start % g.erase_units != 0))) return KW_EINVAL
    pb->block_units = block_bytes / g.unit;                      if (p->count / pb->block_units == 0) return KW_EINVAL
    pb->part = p
    pb->bd = (kw_blockdev_t){ pb_read, pb_prog, pb_erase, pb_sync, pb, g.unit, g.unit, block_bytes, p->count / pb->block_units }
pb_read(ctx, block, off, buf, size):  kw_part_read(pb->part, block * pb->block_units + off / unit, buf, size / unit)
pb_prog: the same with kw_part_write;  pb_erase(ctx, block): kw_part_erase(pb->part, block * pb->block_units, pb->block_units)
pb_sync: kw_part_sync(pb->part)
```

The call of the reset path (INT-01). It walks the devices, not `kw_storage[]`, which does not exist without partitions; it stands outside the partition part of the file:

```c
int kw_storage_sync_all(void)
{
    int first = KW_OK;
#if KW_DT_CLASS_BLOCK > 0 || KW_DT_CLASS_MMC > 0
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        int r;

        switch (kw_dev_class[i]) {
#if KW_DT_CLASS_BLOCK > 0
        case KW_CLASS_BLOCK:
            r = kw_dev_get(dev);                /* KW_ENODEV unless ready; holds a loadable driver during the call */
            if (r == KW_OK) {
                r = kw_block_sync(dev);
                kw_dev_put(dev);
            }
            break;
#endif
#if KW_DT_CLASS_MMC > 0
        case KW_CLASS_MMC:
            r = kw_emmc_quiesce(dev);           /* tests the state itself, before and under the host lock */
            break;
#endif
        default:
            continue;
        }
        if (r != KW_OK && r != KW_ENODEV && first == KW_OK)
            first = r;
    }
#endif
    return first;
}
```

**No reference for a partition** (INT-09). flash and block are one-jump classes: whoever uses a device that a module drives holds `kw_dev_get()` (DT 4.3 R3), and neither the partition layer nor a file system mounted
through `kw_blockdev_from_partition()` does. So every device of `kw_storage[]` has a built-in driver: the generator refuses a storage device with partitions that waits for a loadable
one (DT 4.1.3). A loadable flash or block driver stays possible for users that call `kw_flash_*()` / `kw_block_*()` themselves, under `kw_dev_get()`.

The class of the storage device is the generated byte `kw_storage_class[]`, parallel to `kw_storage[]` (13:25; DT 3.4, 4.1.7); `struct kw_partition` (DT 3.7.3) keeps its 12 bytes.

The eMMC hardware area is passed with every call, so nobody depends on which area the previous user selected; the class
that owns the device switches under its own lock (eMMC area).

A devicetree without partitions (`KW_DT_NUM_PARTITIONS == 0`: a derivative that inherited `KW_CFG_STORAGE=1`) has no
`kw_partitions[]`, no `kw_storage[]` and no `kw_storage_class[]`. `kw_storage.c` then compiles `kw_part_find()` as `return NULL`
and every other function as `return KW_EINVAL` (nobody can hold a partition pointer; they must exist because
the group `storage` exports them): no table is referenced and the image links. `kw_storage_sync_all()` keeps its body there: a RAM disk or an eMMC without partitions is synced too.

### 4.9 SPMI core and model controller

```c
static int spmi_rw(bus, sid, addr, buf, len, write):
    if ((sid & 0x30u) != 0 || len == 0 || len > 0x10000u - addr || (!write && (sid & KW_SPMI_SID_GROUP))) return KW_EINVAL
    lock (4.1);  r = KW_OK
    while (len != 0)
        if (addr <= 0xFFu) { n = min(len, 16, 0x100u - addr); op = write ? KW_SPMI_CMD_EXT_WRITE  : KW_SPMI_CMD_EXT_READ;  }
        else               { n = min(len, 8);                 op = write ? KW_SPMI_CMD_EXT_WRITEL : KW_SPMI_CMD_EXT_READL; }
        r = write ? kw_spmi_ctlr_write_cmd(bus, op, sid, addr, buf, n) : kw_spmi_ctlr_read_cmd(bus, op, sid, addr, buf, n)
        if (r != KW_OK) break
        addr += n; buf += n; len -= n
    unlock;  return r
kw_spmi_update(bus, sid, addr, mask, value):  GROUP -> KW_EINVAL;  lock;  r = spmi_rw(read 1 byte -> old)
    new = (old & ~mask) | (value & mask);  if (r == KW_OK && new != old) r = spmi_rw(write 1 byte);  unlock
```

Model controller: `struct xspmi_data { struct kw_spmi_bus bus; kw_drv_spin_t irq_lock; struct kw_drv_wait wait;
uint32_t status; }`:

```c
xspmi_seq(dev, op, sid, addr, wbuf, rbuf, len):     /* cmd, read_cmd and write_cmd end here */
    wire = kw_spmi_wire_cmd(op, addr, len, wbuf != NULL ? wbuf[0] : 0)
    key = spin_lock(&d->irq_lock);  kw_drv_wait_prepare(&d->wait, dev)
    write32(ADDR, addr);  for a write: pack wbuf[0..len) into WDATA0..3
    write32(CMD, wire | ((sid & 15u) << 8) | ((sid & KW_SPMI_SID_GROUP) ? KW_BIT(12) : 0))
    spin_unlock
    r = kw_drv_wait(&d->wait, dev, xspmi_isr, XSPMI_TIMEOUT_US (20000))
    if (r != KW_OK)                                 /* driver rule 7: the sequence may still be BUSY */
        key = spin_lock(&d->irq_lock)
        write32(CMD, XSPMI_CMD_ABORT)               /* the only write allowed while BUSY: ends the sequence (3.16) */
        write32(STATUS, DONE)                       /* a completion that came in between is dropped */
        spin_unlock;  return KW_ETIMEOUT            /* the controller is idle: the next sequence may start */
    st = d->status
    read:   if (st & RDERR) return KW_EIO;  unpack RDATA0..3 into rbuf
    others: if (!(sid & KW_SPMI_SID_NOACK))
                ack = (st & ACKBIT) != 0
                if ((sid & KW_SPMI_SID_GROUP) ? ack : !ack) return KW_EIO     /* group: 1 = a member failed */
    return KW_OK
xspmi_isr(dev):  lock;  st = read32(STATUS);  if (!(st & DONE)) { unlock; return 0; }
                 d->status = st;  write32(STATUS, DONE);  kw_drv_wake(&d->wait);  unlock;  return 1
xspmi_hw_init(dev):  kw_clk_enable(&cfg->res.clk);  write32(CTRL, 0);  write32(STATUS, DONE)
                     write32(CTRL, EN | IE)          /* before the line is on (boot, probe) kw_drv_wait() polls xspmi_isr */
probe:           hw_init, kw_spmi_bus_init(dev)        /* the zeroed data is a free irq_lock and an idle wait object */
```

### 4.10 Model timer

```c
struct xtimer_data { kw_drv_spin_t lock; kw_hwtimer_cb_t cb; void *arg; uint8_t periodic; uint8_t in_cb; uint8_t cancelling; };

xtimer_set_alarm(dev, count, cb, arg):
    if (cb == NULL) return KW_EINVAL
    key = spin_lock(&d->lock)
    if (d->cancelling) { unlock; return KW_EBUSY; } /* a cancel waits for the running callback: nothing is armed behind it */
    d->cb = cb; d->arg = arg; d->periodic = 0
    write32(CTRL, EN)                               /* no interrupt while reprogramming */
    write32(CMP, count)                             /* FIRST the new compare value ... */
    write32(STATUS, MATCH)                          /* ... THEN drop a match: it can only belong to the old value */
    write32(CTRL, EN | IE)
    now = read32(COUNT)
    if ((int32_t)(count - now) <= 0 && !(read32(STATUS) & MATCH)) write32(FORCE, 1)    /* has passed: fire now */
    spin_unlock;  return KW_OK
xtimer_set_periodic(dev, period, cb, arg):
    if (cb == NULL || period < 2) return KW_EINVAL
    key = spin_lock(&d->lock)
    if (d->cancelling) { unlock; return KW_EBUSY; }
    d->cb = cb; d->arg = arg; d->periodic = 1
    write32(CTRL, EN);  write32(PERIOD, period);  first = read32(COUNT) + period
    write32(CMP, first);  write32(STATUS, MATCH);  write32(CTRL, EN | IE | PERIODIC)
    if ((int32_t)(first - read32(COUNT)) <= 0 && !(read32(STATUS) & MATCH)) write32(FORCE, 1)   /* period shorter than this path */
    spin_unlock;  return KW_OK
xtimer_isr(dev):
    key = spin_lock(&d->lock)
    if (!(read32(STATUS) & MATCH)) { unlock; return 0; }
    write32(STATUS, MATCH);  cb = d->cb;  arg = d->arg
    if (!d->periodic) { d->cb = NULL; write32(CTRL, EN); }
    d->in_cb = 1;  spin_unlock
    if (cb != NULL) cb(arg)                          /* no lock held: it may set the next alarm or cancel */
    key = spin_lock(&d->lock);  d->in_cb = 0;  spin_unlock
    return 1
xtimer_cancel_alarm(dev):                            /* thread, boot, or the callback itself */
    key = spin_lock(&d->lock);  d->cb = NULL;  write32(CTRL, EN);  write32(STATUS, MATCH)
    if (!kw_is_in_isr())                             /* a thread: wait for a callback that runs on the interrupt core */
        d->cancelling = 1;  spin_unlock
        for (;;) { key = spin_lock(&d->lock);  busy = d->in_cb;  if (!busy) d->cancelling = 0;  spin_unlock
                   if (!busy) return KW_OK;  kw_drv_udelay(1); }
    spin_unlock;  return KW_OK                       /* the callback itself: nothing else can run */
```

Invariants. (a) No early alarm: once `CMP` holds the new value, `MATCH` can only be set by the NEW count; the clear that
follows removes a match of the old value (or a stale one). If the new count is reached between the `CMP` write and the
clear, the clear takes it away, but then `count - now <= 0` holds in the later read and `MATCH` is forced: exactly one
callback follows, never one before `count` (the checker's sweep over all counter positions: 0 early, 0 missing with this
order; 297 of 6,804 early with the order of the first version). A one-shot handler switches `IE` off and equality cannot
recur for 2^32 counts. (b) Cancel keeps its promise also against a callback that arms the next alarm: while a thread
waits in `cancel_alarm()`, `set_alarm()` / `set_periodic()` answer `KW_EBUSY` and arm nothing, so when the cancel returns
no callback runs and none is pending. (c) A handler other than the alarm callback must not cancel (it could not wait for
a callback on another core); the header says so.
`get_freq` = `kw_clk_get_rate(&cfg->res.clk) / cfg->prescale`; `hw_init` writes `PRESCALE = prescale - 1`, `CTRL = EN`.

`timer_mod.c` (thin-layers, 13:25; only with `KW_CFG_MODULES`): `kw_timer_mod_set_alarm()` and `kw_timer_mod_set_periodic()` call `kw_dev_hold_mark()` of the driver core (`drivers/core/kw_core.h`, DT 4.2) with the address of the callback (IP-1: a return address does not name the caller when the call is the last statement of a function), which finds
the hold on the device of the module that contains the callback and sets its alarm mark (bit 0 of `base` in `kw_dev_holds[]`). `KW_ENOENT` (no hold): `KW_EPERM`; else they make the table call:

```c
/* drivers/timer/timer_mod.c */
int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    if (kw_dev_hold_mark(dev, (const void *)(uintptr_t)cb) != KW_OK)
        return KW_EPERM;
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev, count, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_alarm, kw_timer_mod_set_alarm);
int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    if (ops->set_periodic == NULL)
        return KW_ENOTSUP;
    if (kw_dev_hold_mark(dev, (const void *)(uintptr_t)cb) != KW_OK)
        return KW_EPERM;
    return ops->set_periodic(dev, period, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_periodic, kw_timer_mod_set_periodic);
```

`kw_dev_cb_purge()` calls `cancel_alarm()` for every marked hold of the range. `kw_dev_put()` drops the reference of a marked entry but keeps the
entry until the purge; the next `kw_dev_get()` of the same module on that device uses it again. Built-in code keeps the one-jump form and pays nothing. The alarm of a timer device has one user.

`kw_hwtimer_us_to_counts()` (`timer_core.c`), exact for every frequency below 2^32 Hz, with 32-bit arithmetic only:

```c
    f = kw_hwtimer_get_freq(dev);  a = f / 1000;  b = f % 1000;  c = us / 1000;  d = us % 1000
    if (a != 0 && c > 0x7FFFFFFFu / a) return 0x7FFFFFFF         /* the product us x f / 10^6 would not fit */
    t1 = c * b;  t2 = d * a                                      /* each below 2^32: 4,294,967 x 999 */
    n = c * a + t1 / 1000 + t2 / 1000 + ((t1 % 1000 + t2 % 1000) * 1000 + d * b + 999999) / 1000000
    return n > 0x7FFFFFFF ? 0x7FFFFFFF : n
```

(us x f = c a 10^6 + (c b + d a) 10^3 + d b; the last term of `n` is the rounded-up fraction.) No 64-bit division: that
would add `__aeabi_uldivmod`, 744 to 904 B on the M0. The cost is seven 32-bit divisions by constants: multiplications
on the M3, calls of `__udivsi3` on the M0 (about 1,000 cycles in all [E]): a helper for set-up code, not for a fast path.

### 4.11 System timer (`timer_sys.c`)

```c
#define DEV KW_DT_SYSTEM_TIMER
static struct {                 /* 48 B */
    kw_drv_spin_t lock;         /* writers: start, alarm_set and the callback */
    kw_atomic_t   seq;          /* odd while base / mark change */
    uint64_t base;              /* ticks at counter value `mark` */
    uint32_t mark;
    uint64_t deadline;          /* the kernel's alarm; all ones = none */
    uint32_t cpt;               /* counts per tick = frequency / KW_CFG_TICK_HZ */
    uint32_t max_ticks;         /* 0x7FFFFFFF / cpt: longest distance programmed in one go */
    uint8_t  shift;             /* log2(cpt), or 0xFF: divide */
    uint8_t  up;                /* set once by kw_systimer_start(), before any core schedules */
} st = { .deadline = UINT64_MAX };

static uint32_t to_ticks(uint32_t counts) { return st.shift != 0xFFu ? counts >> st.shift : counts / st.cpt; }

void kw_systimer_start(void)                        /* ONCE: from kw_kernel_start() on core 0, boot, interrupts masked,
                                                     * after kw_dev_init(0), before core 0 is online (R-AL-1, INT-02) */
    f = kw_dev_is_ready(DEV) ? kw_hwtimer_get_freq(DEV) : 0
    if (f < KW_CFG_TICK_HZ || f % KW_CFG_TICK_HZ != 0) kw_fatal_hook(5, NULL)      /* no device, or a rate the tick does
                                                     * not divide: the image cannot keep time; does not return */
#if KW_CFG_TICK_FROM_SYSTIMER
    if (kw_hwtimer_set_periodic(DEV, f / KW_CFG_TICK_HZ, tick_cb, NULL) != KW_OK) kw_fatal_hook(5, NULL)
#else                                               /* tick_cb = kw_tick_isr() */
    key = spin_lock(&st.lock)
    st.cpt = f / KW_CFG_TICK_HZ;  st.max_ticks = 0x7FFFFFFF / st.cpt;  st.shift = power of two ? log2(st.cpt) : 0xFF
    st.mark = kw_hwtimer_read(DEV);  st.base = 0;  st.up = 1
    arm()                                           /* a deadline the kernel set before the start is kept */
    spin_unlock
#endif

uint64_t kw_systimer_ticks(void)                    /* no lock: retry while a writer is inside */
    if (!st.up) return 0                            /* before the start time stands at 0; nobody starts it from here */
    do { s = kw_atomic_get(&st.seq);  base = st.base;  mark = st.mark;  c = kw_hwtimer_read(DEV); }
    while ((s & 1u) != 0u || s != kw_atomic_get(&st.seq));
    return base + to_ticks(c - mark)

static void epoch(void)                             /* st.lock held: move (base, mark) forward by whole ticks */
    n = to_ticks(kw_hwtimer_read(DEV) - st.mark)
    kw_atomic_inc(&st.seq);  st.base += n;  st.mark += n * st.cpt;  kw_atomic_inc(&st.seq)
static void arm(void)                               /* st.lock held, st.up set */
    d = st.deadline <= st.base ? 0 : st.deadline - st.base         /* all ones is simply far away */
    if (d > st.max_ticks) d = st.max_ticks                         /* guard hop: keeps the epoch fresh */
    (void)kw_hwtimer_set_alarm(DEV, st.mark + (uint32_t)d * st.cpt, systimer_cb, NULL)

void kw_systimer_alarm_set(uint64_t tick)           /* kernel lock held by the caller */
    key = spin_lock(&st.lock);  st.deadline = tick;  if (st.up) { epoch(); arm(); }  spin_unlock
static void systimer_cb(void *arg)                  /* handler of the timer device, no lock held */
    key = spin_lock(&st.lock);  epoch()
    due = st.deadline <= st.base
    if (due) st.deadline = ~(uint64_t)0             /* the kernel sets its next alarm itself */
    arm();  spin_unlock
    if (due) kw_alarm_isr()
```

Invariants. (1) `(base, mark)` always describe the same instant; a writer changes both between two increments of `seq`,
so a reader that saw an even, unchanged `seq` has a consistent pair: the result is monotonic across epochs because
`base' + to_ticks(c - mark') == base + to_ticks(c - mark)` when `mark' - mark` is a whole number of ticks. (2) An alarm
is always armed at most `2^31` counts ahead, and every callback moves the epoch, so `c - mark < 2^32` whenever a reader
looks: the 32-bit counter is extended to 64 bits without ever missing a wrap. (3) A deadline in the past gives `d == 0`,
a count that has passed, and the timer class fires at once. (4) Lock order: kernel lock -> `st.lock` -> the timer driver's
lock; the callback calls `kw_alarm_isr()` (which takes the kernel lock) only after it has released both. (5) No 64-bit
division; one 32-bit division per call unless `cpt` is a power of two (the M0 pays a library call of about 100 to 200
cycles [E]; a SoC that cares chooses its prescaler so that `cpt` is a power of two). (6) The time base starts at exactly
one place and on one core. The first version started it lazily from whoever read the clock first; on several cores the
first readers come at the same instant without the kernel lock (`kw_tick_isr()`, `kw_tick_get()`), and the second one
would have reset `base`, `mark` and `deadline` behind the first one's alarm. Now `up`, `cpt`, `shift` are written once
before any core schedules (`kw_kernel_start()` calls the start before it marks core 0 online, and the other cores wait for that mark, AL 4.7; INT-02), and everything else only under `st.lock`. A missing or unsuitable device stops the boot
with `kw_fatal_hook(5, NULL)` instead of leaving a system whose time stands still.

`KW_CFG_TICK_FROM_SYSTIMER`: `kw_systimer_start()` makes the device call `kw_tick_isr()` `KW_CFG_TICK_HZ` times per second.
Conditions, checked by `#error` (section 5): one core, not tickless. The board gives the timer's interrupt the least urgent
level, so the tick does not preempt the switch handler (kernel invariant I16).

**Handler stack.** With `kw,system-timer` the kernel's time events (`kw_alarm_isr()`, or `kw_tick_isr()` with all timer
callbacks) run INSIDE the handler of the timer device, two frames deeper (`xtimer_isr`, `systimer_cb` / `tick_cb`: about
48 B [E]) than when SysTick starts them, and a more urgent device handler can nest on top. AL's budget of 512 B (232 B
high-water mark, 184 B for device handlers) was measured with SysTick as the source and does not cover this: an image with
`kw,system-timer` needs 640 B [E: 512 + 2 frames + one more nesting level of 32 B, rounded up]; the number is replaced by the high-water mark the emulator measures (6.9, R-AL-4).

**One rule for the handler stack** (INT-04), in ONE place, `drivers/core/kw_irq.c` (DT 4.2 has the text; `timer_sys.c` tests nothing any more). The 184 B are the budget of ONE priority level of device lines, because a
handler of another level nests on top with its own 184 B and an exception frame. The generator counts the levels (`KW_DT_IRQ_DEV_LEVELS`, without the IPI and the lines of the system timer), and on Arm the
build demands 512 B (640 with `kw,system-timer`) for one level and 216 B (288 with the FPU) for each further one. No design of the project needs two levels: the reference SoC gives every device line the same
priority, and a chip or board that wants two states the larger stack in its options.

### 4.12 Delays

| Need | Call | Where |
|---|---|---|
| short bounded wait on a register | `kw_reg_poll32()` (foundation) | any context |
| wait for the device's interrupt | `kw_drv_wait()` (foundation): blocks or polls | thread, boot |
| busy delay | `kw_drv_udelay(us)` = `kw_arch_busy_wait()`: at least `us`, calibrated with `KW_CFG_CPU_HZ` | any context |
| "come back later" (flash busy, serial polling) | `kw_drv_sleep(us)` (R-DT-1): sleeps whole ticks when `kw_drv_can_block()`, else busy-waits | thread, boot |

No wait of this area needs a timer device, and every one is bounded by one of the four.

### 4.13 Watchdog

```c
struct xwdt_data { kw_drv_spin_t lock; uint16_t load; uint8_t resume_start; };   /* 8 B */

xwdt_set_timeout(dev, ms):  if (ms == 0 || ms > 4095u * 8u) return KW_EINVAL
                            key = spin_lock(&d->lock);  d->load = (ms + 7u) / 8u;  write32(LOAD, d->load)
                            if (read32(CTRL) & EN) write32(FEED, 0xA5);  spin_unlock;  return KW_OK
xwdt_start(dev):            if (d->load == 0) (void)xwdt_set_timeout(dev, cfg->timeout_ms)      /* the probe left a trial's watchdog alone (OP-10) */
                            lock;  write32(CTRL, EN);  write32(FEED, 0xA5);  unlock;  return KW_OK
xwdt_feed(dev):             lock;  write32(FEED, 0xA5);  unlock;  return KW_OK       /* handler-safe: a spinlock, a few cycles */
xwdt_stop(dev):             lock;  write32(KEY, 0x57D7);  write32(CTRL, 0);  en = read32(CTRL) & EN;  unlock
                            return en ? KW_ENOTSUP : KW_OK      /* the lock keeps a feed from another context out of the key sequence */
xwdt_get_timeout(dev):      d->load != 0 ? read32(LOAD) * 8u : cfg->timeout_ms      /* 0: what start will put in force (OP-10) */
                            xwdt_time_left(dev): read32(COUNT)
xwdt_status(dev):           ((CTRL & EN) ? KW_WDT_ST_RUNNING : 0) | ((CAUSE & WDT) ? KW_WDT_ST_RESET_CAUSE : 0)
xwdt_hw_init(dev):          kw_clk_enable(&cfg->res.clk)
                            if (d->load == 0 && kw_wdt_trial_hold() && (read32(CTRL) & EN)) return KW_OK    /* the deadline of a trial (OP-10) */
                            return xwdt_set_timeout(dev, d->load != 0 ? d->load * 8u : cfg->timeout_ms)
                            /* never starts and never stops: a watchdog armed before the firmware keeps running and is fed here;
                             * on resume the time-out in force comes back, not the devicetree's */
probe:                      xwdt_hw_init(dev)          /* the zeroed data is a free lock and "no time-out set yet" */
suspend:                    if (kw_wdt_trial_hold()) return KW_EBUSY
                            running = read32(CTRL) & EN;  if (running && xwdt_stop(dev) != KW_OK) return KW_EBUSY
                            d->resume_start = running != 0;  kw_clk_disable(&cfg->res.clk);  return KW_OK
resume:                     r = xwdt_hw_init(dev);  if (r == KW_OK && d->resume_start) r = xwdt_start(dev);  return r
```

Every `kw_clk_enable()` of `hw_init` is matched by the `kw_clk_disable()` of `suspend`, so the clock's use count does not
grow with the number of suspend cycles.

Feeder service (`watchdog_core.c`, `KW_CFG_WDT_SERVICE`): state `{ kw_thread_t thread; kw_sem_t wake; const struct
kw_device *dev; uint32_t period; uint8_t run; }`. Thread: `(void)kw_wdt_start(dev); while (run) { (void)kw_wdt_feed(dev);
(void)kw_sem_take(&wake, period in ticks, at least 1); }` (a feed while the device is suspended returns `KW_ENODEV` and is
ignored; the driver restarts the watchdog on resume). `kw_wdt_service_stop()`: `run = 0`, `kw_sem_give(&wake)`,
`kw_thread_join(&thread, KW_FOREVER)`: when it returns the thread has ended and the caller may reuse the stack.
`kw_wdt_service_start()` answers `KW_EPERM` first when `kw_wdt_trial_hold()` (`watchdog_core.c`: `return kw_boot_trial_pending() && (kw_boot_info()->flags & KW_BOOT_F_WDT) != 0`; OP-10).
(thin-layers) No file starts, feeds or stops a watchdog; `KW_CFG_WDT_NOWAYOUT` acts in `kw_wdt_stop()` (3.12), and the driver's own `suspend` calls its static `xwdt_stop()`.

Hand-over. An earlier stage may have armed the watchdog as its last step before the jump (boot contract). `probe` (=
`xwdt_hw_init`) feeds a running watchdog and
sets the devicetree time-out, in `kw_dev_init(0)`, because every watchdog is an early device (DT 4.1.6; INT-03). In a trial start it does neither before the confirmation (D27, OP-10): the application calls the service behind
`kw_update_confirm()`. In every other start a firmware that may find a running watchdog (`KW_BOOT_F_WDT`: one that runs from reset, or that a loader started) calls `kw_wdt_service_start()` in `main()` between `kw_dev_init(0)` and `kw_kernel_start()`, or starts a thread there that feeds, because `kw_dev_init(1)` can last longer than the
time-out: `spi_nor` may sleep 10 x `kw,erase-timeout-ms` on a chip that was reset in an erase, an eMMC attach may take `KW_CFG_EMMC_RETRIES + 1` sequences of several seconds. Those waits sleep, so on one core the
feeder runs in between; the longest stretch in which a probe polls without sleeping is about 1 s (data time-out of the eMMC CMD8), so the feeder period plus 1 s must be below the time-out, or the feeder runs above
the priority of the thread that calls `kw_dev_init(1)`. If
`kw_wdt_status()` shows `KW_WDT_ST_RESET_CAUSE`, the information block says the same (its field). The model records an
expiry instead of ending the test process (6.10).

### 4.14 Suspend and resume

| Class / driver | `suspend` | `resume` |
|---|---|---|
| `clk_reg` | none (consumers are suspended first and have released their clocks) | `clk_reg_hw_init()`: mux selections, then the gates of every clock with a count, parents first (critical clocks always have one). Dividers are not restored by `clk_reg`: a driver that set a rate sets it again in its `hw_init`. Code that puts the chip into a state that loses the clock tree calls `kw_board_clock_init()` itself after the wake-up and before `kw_pm_resume()`; such a board has no always-on device on that tree (R-DT-8 withdrawn; INT-10) |
| serial (`xuart`) | `kw_serial_port_stop()` (4.3), wait for `tx_idle` (100 ms), `CTRL = 0`, clock off. Bytes still in the transmit ring stay there. The console is `kw,always-on` on a board that prints while suspended | `hw_init`, then `kw_serial_port_resume()`: the settings in force, receive interrupt on with a receive ring or a callback (INT-07), transmit interrupt on if the ring holds bytes |
| I2C (`xi2c`) | `kw_i2c_bus_has_target()` -> `KW_EBUSY`; `kw_i2c_bus_lock()`, `CTRL = 0`, clock off, unlock | `hw_init` with the speed in force (`d->bus.hz`); an owed STOP is forgotten, the engine starts idle |
| SPI (`xspi`) | `kw_spi_bus_lock()`, `CTRL = 0`, clock off, unlock | `hw_init`, `kw_spi_cfg_forget()` |
| `spi_nor` | take and release the bus lock (waits for a running program / erase). No deep power-down command (unverified) | `spi_nor_hw_init()` |
| SPMI (`xspmi`) | `kw_spmi_bus_lock()`, `CTRL = 0`, clock off, unlock; no SLEEP command is ever sent by the bus layer | `hw_init` |
| timer (`xtimer`) | `KW_EBUSY` while an alarm or the periodic mode is active; else `CTRL = 0`, clock off. The system timer must be `kw,always-on` | `hw_init` |
| watchdog (`xwdt`) | running: `xwdt_stop()`; if that fails `KW_EBUSY` (the node then needs `kw,always-on` and something must wake up to feed). Then: remember "was running", clock off | `hw_init` (clock on, the time-out in force), then `xwdt_start()` if it was running: no resume leaves the system without its watchdog |
| `ramdev`, `xpmic` | none | none |

`remove` of every bus controller: bus lock, stop the IP, clear its causes under the handler lock, clock off, unlock. It never meets a
registered I2C target: that one holds a device reference, and an unbind refuses while `refs != 0`.

## 5. Configuration

All options live in `include/kw/kw_config.h` under the banner `/* ==== bus-class ==== */`, in the form of TB 3.1.1. One
written out, the rest as a table (same form). The options `KW_CFG_CLOCK_FILE SERIAL_FILE I2C_FILE SPI_FILE FLASH_FILE BLOCK_FILE SPMI_FILE TIMER_FILE WATCHDOG_FILE` are gone (thin-layers):

```c
/* @kwopt KW_CFG_SERIAL_RX_RING int 0..4096
 * Bytes of receive ring in every serial port (0 or a power of two). 0: no ring: reads poll the
 * hardware FIFO once per tick. Cost when on: the value + 48 B of RAM per port, about 300 B of code
 * once. */
#ifndef KW_CFG_SERIAL_RX_RING
#define KW_CFG_SERIAL_RX_RING 0
#endif

```

| Option | Type | Default | Effect | Cost when on (M0 / M3; off = 0 B) |
|---|---|---|---|---|
| `KW_CFG_BOARD_CLOCK_INIT` | bool | 0 | the board defines `kw_board_clock_init()` (D9); 0: the call is an empty inline | the board's function |
| `KW_CFG_SERIAL_RX_RING` | int 0..4096 | 0 | above | code about 300 [E]; RAM value + 48 per port |
| `KW_CFG_SERIAL_TX_RING` | int 0..4096 | 0 | transmit ring (0 or a power of two); 0: a write fills the FIFO and busy-waits for room | code about 240 [E]; RAM value + 48 per port |
| `KW_CFG_I2C_TARGET` | bool | 0 | target (slave) mode: registry in the core, the two operations in the drivers | core about 110 [E], model driver about 180 [E]; 8 B RAM per bus |
| `KW_CFG_I2C_TIMEOUT_MS` | int 1..60000 | 100 | allowance per message until `kw_i2c_set_timeout()` changes it | 0 |
| `KW_CFG_SPI_NOR_READ_ONLY` | bool | 0 | `spi_nor` without program, erase, status writes and busy mark (the writing slots NULL) | saves about 4 KB [E] (nor-user) |
| `KW_CFG_SPI_NOR_SOFT_RESET` | bool | 0 | 66h + 99h and 100 us before the ID; the pair AFTER the ID, sent to an idle known chip, is no option (nor-user 4.3) | about 36 [E] |
| `KW_CFG_SPI_NOR_MAKERS` (nor-user) | bit mask | 0x0F | Winbond 1, GigaDevice 2, Macronix 4, Puya 8: table lines and code of the makers | without Macronix about -0.9 KB |
| `KW_CFG_SPI_NOR_SFDP` (nor-user) | bool | 1 | 5Ah for size and 4 KiB erase of a chip without entry | about 200 [E] |
| `KW_CFG_RAMDISK_BYTES` | int 2048..1048576 | 8192 | memory of each `kw,ramdisk` device (multiple of 512); used only when such a node is enabled | the value, in `.bss`, per device |
| `KW_CFG_STORAGE` | bool | 0 | component `storage`: `kw_part_*`, `kw_blockdev_from_partition()`, `kw_storage_sync_all()`. On a devicetree without partitions only refusing stubs and `kw_storage_sync_all()` remain (4.8); without the option that one is an empty inline | 604 / 548 [P] |
| `KW_CFG_TICK_FROM_SYSTIMER` | bool | 0 | the kernel tick comes from the device of `kw,system-timer` instead of the CPU's timer (one core, not tickless) | about 60 [E]; the system timer glue itself is compiled only when `kw,system-timer` exists: about 360 [E], 48 B RAM |
| `KW_CFG_WDT_NOWAYOUT` | bool | 0 | `kw_wdt_stop()` returns `KW_EPERM`, for built-in code and for modules (thin-layers) | 0 |
| `KW_CFG_WDT_SERVICE` | bool | 0 | feeder thread (3.12) | about 190 [E]; one thread object, one semaphore + the caller's stack |

The refusal of an `m25p,fast-read` node is the one piece that exists with its option off: one flag test in
`spi_nor_hw_init()`, about 8 B [E], counted in the numbers of section 7.

**Options and the driver model.** An option of this list that needs the driver model (both
ring sizes, `KW_CFG_I2C_TARGET`, `KW_CFG_WDT_SERVICE`, `KW_CFG_STORAGE`) has NO EFFECT in a firmware without it: no source
that tests it is compiled there (3.1), and the body of `kw_storage.c` stands inside `#if KW_CFG_DRIVER_MODEL`. No `#error`
ties such an option to the model, because the board and SoC layers apply to every image of a board (TB 1.2 point 8:
the same trap as `KW_CFG_TICK_CORE`); a board may therefore switch POSIX and any option of this list on although one of its
firmware images leaves the driver model out (tested in 6.11). The one exception is `KW_CFG_TICK_FROM_SYSTIMER`: without the
timer device nobody would make the tick, so it is an error without the driver model.

`#error` rules at the end of the block: `KW_CFG_SERIAL_RX_RING` / `_TX_RING` not 0 and not a power of two;
`KW_CFG_RAMDISK_BYTES % 512 != 0`; `KW_CFG_TICK_FROM_SYSTIMER && (!KW_CFG_DRIVER_MODEL || KW_CFG_NUM_CORES > 1 ||
KW_CFG_TICKLESS)`. The rule on `KW_CFG_HANDLER_STACK_SIZE` stands in `drivers/core/kw_irq.c`, where the devicetree is visible (4.11, DT 4.2; INT-04).

A class as a whole costs nothing on a board that enables no node of it (the generator selects class and driver sources).
No option of this list is in a profile or a pin; host test sets pass what they need as `CONFIG`.

## 6. Test plan

### 6.0 Conventions

Every class has a directory `tests/drivers/<class>/` with `kw_add_host_test(drv_<class> ...)`, an overlay of
`boards/sim/board.dts` and the skeleton of foundation 12: `kw_sim_bus_reset()`, model init with `&kw_sim_host_env`,
`kw_sim_bus_map()` at `KW_DT_<LABEL>_REG_BASE`; life cycle (probe, use, suspend, resume, remove); fault sweep (the device
dies or sticks after register access n, for every n of one reference operation: the call returns an error or `KW_OK`, never
hangs, the bus lock is free afterwards); interrupt position sweep (`kw_sim_at_access()` delays the line by 0..N accesses);
a caller buffer at an odd address; final `kw_sim_violations == 0 && kw_sim_dma_live() == 0`. Each class runs on two
platforms of DT 3.13: (1) the **kernel simulation** (real kernel on `arch/sim`, variants `c01 c04`): every functional
case. It is the only platform for the serial core, the watchdog service, the partition layer and whatever sleeps or
blocks on a semaphore, because the stand-in has neither `kw_sem_*`, `kw_ring_*` nor `kw_thread_create()`. (2) The **kernel
stand-in** (one host thread): the deterministic fault and interrupt-position sweeps of clock, I2C, SPI, SPMI, flash and
timer, whose code needs nothing beyond the stand-in's list plus `kw_thread_sleep()` (R-DT-7); the sweeps of the serial
driver run on the kernel simulation with one core, where `kw_sim_at_access()` works the same way. Models never sleep on
host time: busy phases follow `kw_sim_time_us()`. No test leaves a runnable helper thread or an armed timer behind.

### 6.1 Clock (`clk_reg_model`: 64 plain 32-bit registers, read-back of every bit; helper `clk_reg_model_bit(m, reg, bit)`)

Overlay: a controller with input 24 MHz and clocks 0 (divider 4 bit, critical), 1 (gate, parent 0), 2 (gate active low,
parent 0), 3 (mux 1 bit parent 0 / input, divider 3 bit power of two, gate), 4 (divider one-based), 6 (gate, parent 3);
clock 5 missing (row of zeros).

| Case | Expected |
|---|---|
| probe | no gate bit changes except in the chains of critical clocks (clock 0 has no gate and hangs on the input: no write); its count is 1; mux of clock 3 written only if `kw,mux-select` |
| enable 1 twice, disable twice | bit set at the first enable, still set after the first disable, clear after the second; a third disable `KW_EINVAL` |
| enable 2 (active low) | bit CLEAR while enabled |
| enable 6 | gates of 3 and 6 set, 3 first (model log order); disable 6 clears 6 then 3 |
| enable 1 and 6 (mux of 3 on clock 0), disable 6 | gate 1 untouched; count of clock 0 is 2 (critical floor + clock 1) |
| critical clock behind a shared gate (second overlay: clock 0 critical and clock 1, both behind gate 2): probe; enable(1) and disable(1); disable(0) by a caller that never enabled it | after probe gate 2 is open, counts 1 0 1; after the pair gate 2 is STILL open, counts 1 0 1; `KW_EINVAL`, counts unchanged |
| get_rate: divider field of clock 0 = 2 | clock 1 reports 8,000,000; clock 3 with mux = 1 (input), field 3 -> 3,000,000; clock 4 with field 0 -> parent rate |
| set_rate(3, 5,000,000), mux on input | field 3 (24 MHz / 8 = 3 MHz, the highest not above); set_rate(3, 100) `KW_EINVAL`; set_rate(1, x) `KW_ENOTSUP`; set_rate(0, 0xFFFFFFFF) writes field 0 (divisor 1: "as fast as possible"); set_rate of a clock whose parent reports rate 0 `KW_EINVAL` |
| clock 5, clock 99 | enable / disable `KW_EINVAL`, get_rate 0 |
| 256th enable of one clock | `KW_EBUSY`, counts unchanged |
| fixed clock reference `{NULL, 24000000}` | enable `KW_OK`, rate 24,000,000, set_rate(24000000) `KW_OK`, other `KW_ENOTSUP`, no register access |
| resume after the model lost all registers | mux selections and the gates of every clock with a count are back, parents first, critical clocks included; a divider is back only where its owner programs it again (4.14) |
| derived tables: `/delete-node/` of a clock that another clock names as its parent; `kw,div-power-of-two` with `kw,div-width = <6>` | probe `KW_EINVAL`, device `KW_DEV_FAILED`, its consumers `KW_ENODEV`. A node with more clocks only makes `CLK_REG_CLOCKS_MAX` larger: there is no run-time limit to hit |
| two threads on two cores enable / disable clocks sharing parent 3, 10,000 rounds | final counts 0, gate 3 clear, no violation |

### 6.2 Serial (`xuart_model`)

State: registers of 3.16, receive and transmit FIFO (depth = `param[0]`, default 16), a shifter that sends one byte per
10 bit times of virtual time at the programmed divider, `OE` when a byte arrives with a full FIFO, the interrupt level
formula of 3.16. Test API: `xuart_model_feed(m, bytes, n)` (returns how many fitted), `xuart_model_feed_err(m, byte,
flags)`, `xuart_model_take(m, buf, max)` (bytes that left the shifter), `xuart_model_baud(m)`. Injection: `param[1]` =
erratum mode (transmitter waits for a second `BAUDDIV` write), `link[0]` = clock model + `param[2]` = clock number:
a `DATA` write while that clock is off is a violation.

| Case | Expected |
|---|---|
| probe with `current-speed = <115200>`, clock 8 MHz | `BAUDDIV` 69, `xuart_model_baud()` within 3 %; `configure` to 1,000,000 with a 1 MHz clock `KW_OK`, to 3,000,000 `KW_EINVAL`; 9 data bits `KW_ENOTSUP` |
| `kw_console_write("hello\n", 6)` before the scheduler | model took exactly `68 65 6c 6c 6f 0a` (no CR added); no interrupt enabled |
| polled read, ring 0: feed 5 bytes, `kw_serial_read(buf, 16, KW_NO_WAIT)` | returns 5; again `KW_EAGAIN`; with time-out 3 ticks and nothing fed `KW_ETIMEOUT` after >= 3 ticks |
| ring 64: reader blocks `KW_FOREVER`, feed 1 byte | reader returns 1; `STATUS.RXNE` drained by the handler; the count of `rx_sem` never exceeds 1 |
| ring 64: 20 bytes fed after the probe and before the first `kw_serial_read()`; ring 0, no callback; a callback installed and removed (INT-07) | the 20 bytes are read in order (`RXIE` set by the probe); `RXIE` clear; set while the callback is installed |
| ring 64: a thread of a program blocks in `kw_serial_read(KW_FOREVER)` and is killed; then another thread reads (INT-07) | `RXIE` unchanged, `KW_EBUSY` never appears, the second reader gets every byte that is fed after the kill: nothing was left behind |
| `kw_serial_configure()` and `kw_serial_flush()`, each from two threads at once, on a port that waits for its driver and on a port whose probe failed; ring 0 and ring 16 (INT-11) | `KW_ENODEV` every time, no register access, the mutex is never touched |
| ring 64: feed 300 bytes in bursts of 16 while a reader copies | all 300 in order, `rx_dropped == 0`; with the reader stopped: 64 kept, `rx_dropped == 236` |
| RX wake-up stress: ring 64, 2 simulated cores, one reader with `KW_FOREVER`, 10^6 bytes fed in bursts of 1 to 3 with the handler line delayed by 0..8 accesses; again with 2 readers | every byte is delivered exactly once and in order; no reader stays blocked while the ring holds a byte (a monitor thread checks every 10 ms of virtual time) |
| model FIFO overflow (handler line held back by `kw_sim_at_access`) | `KW_UART_RX_OVERRUN` reported once, `rx_overruns == 1` |
| `feed_err(0x41, FE)`, `feed_err(0, BRK)`; an error byte in front of good ones (thin-layers: the read goes round again instead of `KW_EAGAIN`) | not delivered to `kw_serial_read`, `rx_errors == 2`; with a callback installed: callback sees both with status |
| receive callback installed, replaced and removed while bytes arrive (two cores, 10,000 rounds) | every byte arrives in the handler with its status; `kw_serial_read` `KW_EINVAL`, also for a reader that was blocked before the install; after `kw_serial_set_rx_callback()` has returned the previous function is never entered again and no function ever sees another one's argument; after removal reads work |
| TX ring 16: write 1000 bytes from a thread | all 1000 taken in order; the transmit interrupt is off at the end; the writer blocked at least once |
| TX wake-up sweep: handler line delayed by n accesses, n = 0..40, transmit rings of 2, 4 and 16 bytes | every run completes and the writer's 1 s safety time-out never expires (counted by the test) |
| two threads on two cores write 200 lines each, of 16 and of 40 bytes (thin-layers) | lines of at most 16 bytes are never split when they fit, every byte arrives once (ring 0 and ring 16) |
| the same with `kw_serial_write_atomic()` and lines of 120 bytes, ring 0 and ring 16; a third thread uses `kw_serial_write()`; a call from a handler; suspend during a write (OP-07) | the lines of the two are never split by each other; every byte arrives once; the handler does not block; the writers leave with their count or `KW_ENODEV` and the mutex is free |
| interleaving model of the transmit path as a test (`tmp-thin/design/exp/tx_wait_lock.py`; thin-layers) | 1 to 3 writers, rings of 2 to 8 bytes, bursts of 2 and 4, with and without stop, with and without the kill of a writer that holds no mutex: 48 configurations, 0 stuck states |
| polled writes from a handler with ring 0 and with a FULL ring 16 (thin-layers) | no byte is lost: the call moves the ring into the hardware first, then its own bytes; the order holds |
| 16 bytes, one lock hold (thin-layers) | one call of `fifo_fill`, one spinlock round trip, one state test (counted by the model driver) |
| polled writes from a handler (`kw_sim_isr`) and from a second core while a thread writes, ring 0 and ring 16, with an interrupt after EVERY register access of the driver | every writer gets its len, no byte is lost, 0 violations (no `DATA` write into a full FIFO); the order between the writers is not checked |
| two threads read a port without ring while 1,000 bytes are fed | every byte delivered exactly once, 0 violations (no `DATA` read from an empty FIFO) |
| flow control holds the line: polled write of 40 bytes with a FIFO of 16; `kw_console_putc()` | returns 16 after 20 ms without progress; the console byte is dropped; nothing is written into the full FIFO |
| `kw_console_fault_putc` while 10 bytes wait in the TX ring and the handler core keeps running | `TXIE` clear after the first call; at most one burst of the ring leaves after it (thin-layers); the fault bytes come out complete and in order; a thread's write during the dump goes out polled; after `kw_console_fault_end()` the next write or `kw_serial_flush()` sends what the ring still holds and the flush returns `KW_OK` |
| `kw_console_fault_putc` before the console is probed, after its probe failed, and while it is suspended | no register access at all (clock model linked: 0 violations) |
| `kw_serial_flush(100)` after 32 bytes | `KW_OK` once `TXIDLE`; with the model's shifter frozen `KW_ETIMEOUT` |
| suspend while TWO readers block `KW_FOREVER` and a thread is inside a polled write of 100 bytes (ring 0) | both readers return `KW_ENODEV`, the writer its count so far, all before `CTRL = 0`; no register access after the clock is off (clock model linked, 0 violations); after resume `BAUDDIV` and `CTRL` hold the settings in force and the receive interrupt is on again |
| `kw_serial_get_config()`, `kw_serial_configure()`, `kw_serial_get_stats()` (thin-layers) | 115200 8N1; 57600 changes the divider; the counters match; `KW_ENODEV` on a suspended port |
| `kw_serial_purge()` with a callback inside and one outside the range (thin-layers) | the first is removed and counted, the second still gets bytes; the same on a suspended port: no call after the resume (13:25) |
| shell over `kw_shell_serial_io()`: feed `"help\r"`; then `kw_pm_suspend()` and resume while the shell reads, the shell MORE urgent than the suspending thread, one core | the shell's answer appears on the model (existing shell checks unchanged, driven through the UART instead of `sh_type`); the suspend completes (after a failed read the adapter sleeps 100 ms instead of returning at once); after resume the shell answers again |
| erratum mode without / with `kw,erratum-tx-stall` | without: `kw_serial_flush()` `KW_ETIMEOUT` (negative control); with: bytes leave |

### 6.3 I2C (`xi2c_model`, `i2c_regdev_model`)

`xi2c_model`: the byte engine of 3.16 with a wire-level bus object: up to 4 attached targets (`link[]`: objects with
`start(addr, read) -> ack`, `write(byte) -> ack`, `read(ack_of_previous) -> byte`, `stop()`), SCL timing from `CLKDIV` in
virtual time, and an external controller for target-mode tests: `xi2c_model_ext_start(m, addr, read)`, `_ext_write(m,
byte) -> ack`, `_ext_read(m, ack) -> byte`, `_ext_stop(m)` (each advances virtual time until the driver answered or 10 ms
passed). Injection: lose arbitration at byte n, hold SCL low for t us or for ever, SDA stuck low until k clock pulses,
bus busy at START. `i2c_regdev_model`: 256 registers, first written byte = register pointer, further bytes written with
auto-increment, reads from the pointer with auto-increment; options: NACK its address, NACK data byte n, stretch t us.

| Case | Expected |
|---|---|
| `kw_i2c_write_read(bus, 0x2D, {0x10}, 1, buf, 4)` | wire log: START, 0x5A, 0x10, repeated START, 0x5B, 4 data bytes (ACK ACK ACK NACK), STOP; buf = registers 0x10..0x13 |
| `kw_i2c_write(bus, 0x2D, {0x20, 1, 2, 3}, 4)` | registers 0x20..0x22 = 1, 2, 3; one STOP |
| address 0x2E (nobody) | `KW_ENODEV`; STOP sent; the next transfer works |
| data NACK at byte 2 of 4 | `KW_EIO`; STOP sent; bytes 0, 1 landed |
| arbitration lost at byte 1 | `KW_EAGAIN`; no STOP driven; next transfer works after the model frees the bus |
| SCL held low for ever | `KW_ETIMEOUT` not before `timeout_ms + (len + 1) x byte_us` of virtual time; the command is ended with `ABORT` (0 violations: no other `CMD` write while `ACTIVE`); later transfers `KW_EBUSY`; `kw_i2c_recover()` with SDA stuck for 5 pulses `KW_OK`, stuck for ever `KW_ETIMEOUT` |
| SCL held low during one transfer and released afterwards | that transfer `KW_ETIMEOUT`; the next one first sends the owed STOP, then runs: `KW_OK` without `kw_i2c_recover()` |
| time from `CMD = STOP` to the return of `kw_i2c_write()`, interrupts on, 100 kHz | one STOP time of the model (10 us) plus the wake-up; never the 4 byte times of the limit |
| bus busy at START | `KW_EBUSY` after 1 ms, no command issued |
| 0x80 as address, 0 messages, NULL buffer; zero-length message without the capability; 70,000 bytes | `KW_EINVAL` x3, `KW_ENOTSUP`, `KW_EINVAL`; zero register accesses in all of them |
| `kw_i2c_set_speed(400000)` with a 16 MHz clock | `CLKDIV` 9; SCL period in the model 2.5 us; `byte_us` 23; speed 100 Hz `KW_EINVAL` from the core (below `KW_I2C_MIN_HZ`), no register access |
| two threads on two cores, each 500 write_read to its own register | every read sees its own value (transfers never interleave) |
| `kw_i2c_lock()` held by thread A, B transfers | B blocks until A unlocks |
| interrupt position sweep over a 4 + 4 byte write_read | every position: `KW_OK`, same wire log |
| fault sweep (model dead after access n) | `KW_ETIMEOUT` or `KW_OK`; lock free; no violation |
| two threads on two cores call `kw_i2c_transfer()` and `kw_i2c_lock()` on a bus whose driver is not bound (data all zero), 1,000 rounds; the same for SPI and SPMI | every call `KW_ENODEV`; no fault: the mutex is never touched before the device is ready |
| target: register at 0x42; external write of 3 bytes | events WRITE_REQUESTED, WRITE_RECEIVED x3 (values), STOP; all acknowledged |
| target callback returns -1 for the 2nd byte | external controller sees ACK, NACK; event STOP still delivered |
| WRITE_REQUESTED returns -1 | address ACKed, every data byte NACKed |
| `kw_i2c_target_event()` called with no target registered | `WRITE_REQUESTED` and `WRITE_RECEIVED` return a negative value (the driver answers NACK); the read events leave `*val` as it is (0xFF goes out); `STOP` returns 0 |
| external read of 2 bytes then STOP | READ_REQUESTED (byte 0), READ_PROCESSED (byte 1), READ_PROCESSED (byte 2, never on the wire), STOP: the backend's counter shows 3 fetched, the wire 2 |
| STOP directly after the address | WRITE_REQUESTED, STOP |
| second register, unregister, register on a controller without the capability | `KW_EBUSY`; after unregister the address is not acknowledged and no event comes; `KW_ENOTSUP` |
| suspend with a registered target; `KW_CFG_I2C_TARGET=0` build | `kw_pm_suspend()` returns `KW_EBUSY` and undoes; register `KW_ENOTSUP` |
| controller and target role on one controller in turn | a controller transfer works between two target exchanges |
| `kw_i2c_target_purge()` with a registered target inside and outside the range (thin-layers) | unregistered and its device reference given back, result 1; outside: 0, still registered |
| `xpmic` child (bus + addr from the devicetree) | its register read = `kw_i2c_write_read(cfg->bus, cfg->addr, ...)` |

### 6.4 SPI (`xspi_model`)

State: registers of 3.16, up to 8 chip selects each with a slave `{ select(ctx, on), xfer(ctx, tx, rx, len), ctx }` (the
interface of the existing NOR model), a byte takes 8 SCK periods of virtual time. Violations: `DATA` written while busy or
without chip select, chip select changed while busy, mode changed while selected.

| Case | Expected |
|---|---|
| transfer of 2 buffers (3 + 5 bytes) to a loop-back slave | slave saw select, 8 bytes, deselect once; rx = what the slave sent; tx NULL sends 0xFF |
| two configurations (cs 0 mode 0 1 MHz, cs 1 mode 3 4 MHz) alternating, each passed as a fresh copy on the stack; one object changed in place between two transfers | `CLKDIV` and `CTRL` reprogrammed exactly at each change of CONTENT, not between equal ones; mode and chip select number are written with the chip select released and `CSON` in a second write (0 violations of "mode changed while selected") |
| hz above the clock / 2; hz 0; hz 0x80000000 and 0xFFFFFFFF; 16-bit words; cs 5 of 2 | highest possible rate used; `KW_EINVAL`; highest possible rate (no wrap-around); `KW_ENOTSUP`; `KW_ENOTSUP` |
| model never finishes a byte at SCK 1 MHz; a healthy model at SCK 4 kHz | `KW_ETIMEOUT` after 100 us + two byte times per byte, chip select released; the slow transfer completes with `KW_OK` |
| `kw_spi_lock()` across three transfers, second thread transfers | the second thread's transfer comes after the third |
| `kw_spi_transfer_held()` (thin-layers) | without the lock `KW_EPERM`, no register access; under `kw_spi_lock()` as `kw_spi_transfer()`, with no lock round trip and no state read of its own; on a suspended bus `kw_spi_lock()` answers `KW_ENODEV` and the held call `KW_EPERM`; `kw_pm_suspend()` from another thread in the middle of a locked sequence: every transfer of the sequence is `KW_OK`, the suspend returns after the unlock |
| (nor-user) `kw_spi_mem()` on a controller without `mem`: 03h, 0Bh with 8 dummy clocks, E0h with four address bytes, 05h; four lines; 6 dummy clocks | one `transfer` with the header bytes and FFh per dummy byte; `KW_ENOTSUP` x2 without register access |
| (nor-user) `KW_SPI_MEM_CHECK`, data NULL; the same command without the flag | `KW_OK` or `KW_ENOTSUP`, no register access; `KW_EINVAL` for NULL data |
| (nor-user) a controller with `mem` only (`xqspi`) | every row of 6.5 passes; `kw_spi_transfer()` `KW_ENOTSUP`; without the lock `kw_spi_mem_held()` `KW_EPERM` |

### 6.5 Flash and SPI NOR (`spi_nor_model`: the existing chip model, moved; behaviour byte for byte as brief 7)

Existing tests, unchanged CHECK conditions, now in `tests/subsys/fs/test_fs.c` against `drivers/flash/spinor_cb.c`:
`test_ramdisk`, `test_spinor` (violations 0, programs > 100, erases > 10, `max_page_run <= 256`, absent chip `KW_EIO`, ID
`EF 40 12`, 64 blocks of 4096), `test_power_loss` (same printed line as before the move, cuts >= 3), `test_fs_threads`. Additions to the model (new fields,
default off, so the old tests see the old chip): busy time per program / erase in virtual time, a `dead_busy` mode (status
0x03 for ever), status 0xFF / ID FF for "absent", counting of polls, a busy chip that ignores every command but 05h
(03h and 9Fh then read 0xFF), and a busy phase that ends at a chosen bus position. New tests `tests/drivers/flash/test_flash.c`, the model
behind `xspi_model`:

| Case | Expected |
|---|---|
| probe | `KW_OK`; geometry `{1, 262144, 4096, AND_WRITE}`; with `size = <KB(512)>` on the 256 KiB model `KW_EINVAL`; with `size` absent the ID decides |
| absent chip (all ones); lines stuck low (all zeros) | probe `KW_ENODEV` after exactly one ID and one status read (no waiting); `KW_ENODEV` after two ID reads and one status read |
| chip busy at probe for 30 ms with ID reading FF; busy with a 64 KiB erase that needs 1.2 s more while `kw,erase-timeout-ms = <400>`; the erase ends between the ID read and the status read (swept over every bus position of the probe) | the probe waits where the status shows WIP, reads the ID again, `KW_OK` in all three |
| chip busy for ever at probe (`dead_busy`); a controller that reports a bus error during the probe | `KW_ETIMEOUT` after 10 x `kw,erase-timeout-ms`, device `KW_DEV_FAILED` and counted as a failure, not as "not fitted"; the bus error is returned unchanged |
| write 700 bytes at offset 200 | four page programs of 56, 256, 256, 132 bytes (chunks end at page boundaries), each preceded by 06h + status; read back equal; `violations == 0` |
| write across a page with the fixed page-wrap check of the model (new check, brief 6.11) | 0 violations with the driver; a hand-made 300-byte program at offset 200 gives violations (the check works) |
| write 0x0C over 0x3C without erase | reads 0x0C; no violation (the data only clears bits: the unchanged model counts every attempt to turn a 0 into a 1) |
| erase(4096, 8192); erase(100, 4096); erase(0, 100) | two 20h commands; `KW_EINVAL` x2 without bus traffic |
| `KW_CFG_SPI_NOR_SOFT_RESET` | 66h, 99h precede 9Fh |
| chip stays busy (program) | `KW_ETIMEOUT` not before `kw,program-timeout-ms` of virtual time; polls: 10 fast + about 1 per ms |
| erase limit 40 ms, the erase takes 45 ms; then a read of ANOTHER sector at once, and again 10 ms later | erase `KW_ETIMEOUT`; first read `KW_ETIMEOUT` after one status read (no 03h sent, nothing returned as data); second read `KW_OK` with the true contents |
| legacy `kw_spinor_t` with a `wait` hook that returns at once, an erase of 45 ms at SCK 10 MHz; the same on a `dead_busy` chip | `KW_OK` (with a hook the wait counts polls, 4,000,000 as today, not time); a negative result after 4,000,000 polls |
| write enable refused (model ignores 06h) | `KW_EIO`, no 02h sent |
| read-only node (`read-only;`) and `KW_CFG_SPI_NOR_READ_ONLY` | write / erase `KW_EPERM`; `KW_ENOTSUP` |
| thread A erases 16 blocks, thread B reads on another core | B's read comes between two erase commands or after, never inside a WREN / erase pair; both `KW_OK` |
| power cut sweep through `kw_fs` on the device path (partition block device, 6.7) | the same invariant as `test_power_loss`: after every cut point the file is the old or the new one |
| suspend during an erase | `kw_pm_suspend()` returns after the erase finished |
| (nor-user) all rows of `nor-user.md` section 10 | as there; they replace the rows for fast read and 64 KiB erase |
| locks (thin-layers) | one bus-lock round trip per read and per PIECE of a program (4 KiB) or erase (one command) (nor-user), whatever the number of transfers; the same results when the NOR is alone on the bus and beside a second device (base and derivative) |

### 6.6 Block class and RAM disk

`ramdev` with `KW_CFG_RAMDISK_BYTES=16384`: geometry `{512, 32, 0, 0}`; write 3 blocks at 5, read back; block 32 and count
past the end `KW_EINVAL`; a littlefs on it through
`kw_blockdev_from_partition()` with `KW_CFG_FS_CACHE=512` mounts, writes, remounts. `kw_ramdisk_init()` path: the existing
`test_ramdisk` unchanged.

### 6.7 Partition layer (`tests/subsys/storage`)

Overlay: NOR with partitions `a` (0, 64 KiB, read-only, index 1), `b` (64 KiB, 128 KiB, index 3); RAM disk with one
partition (index 7).

| Case | Expected |
|---|---|
| `kw_part_find(3)`, `(9)` | row of `b`; NULL |
| `kw_part_read(b, 0, buf, 16)` | bytes of device offset 65536 |
| read / write at `unit = count`, `count = 1`; `unit = 0xFFFFFFF0`, `count = 0x20` | `KW_EINVAL` (no wrap-around), no device access |
| write / erase on `a` | `KW_EPERM` |
| `kw_part_geometry(a)` | `{1, 65536, 4096, AND_WRITE or READ_ONLY}` |
| `kw_blockdev_from_partition(b, &pb, 0)` | read / prog size 1, block 4096, 32 blocks; mount + file round trip; erase of block 31 touches device offsets 192512..196607 only |
| block_bytes 6000; a partition that starts at 1000; a partition larger than the model chip; block_bytes 8192 | `KW_EINVAL` x3; `KW_OK` with 16 blocks |
| RAM disk partition | read / prog size 512, block 4096, erase is a no-op |
| two file systems on two partitions of one chip, two threads | both pass their round trips (bus lock) |
| `kw_storage_sync_all()` (INT-01): NOR + a block device of the test whose table has a counting `sync`; that device failed at its probe; its `sync` returns `KW_EIO` in front of a second one; NOR only; no storage device at all; `KW_CFG_STORAGE=0`; a devicetree without partitions | `KW_OK`, one sync, no command to the NOR; `KW_OK`, no call; `KW_EIO` and the second device is synced all the same; `KW_OK`; `KW_OK`; links and returns `KW_OK`; the block device is synced. The rows with an eMMC are C14 of emmc.md 6.5 |
| every function on every storage class of the image (thin-layers) | the branch reaches the right class; one indirect jump per call; an image without class `mmc` holds no reference to `kw_emmc_*` |

### 6.8 SPMI (`spmi_bus_model` + `xspmi_model`)

`spmi_bus_model` works on sequences: input `{sid, group flag, wire command, address, data out, n}`, output `{data in,
parity per frame, responded, ack bit}`. Up to 16 slaves, each: id, group ids, v1.0 / v2.0, sparse 64 KiB registers with
reset values and read-only masks, address + 1 per byte, power state (ACTIVE / SLEEP / SHUTDOWN, changed by 0x10..0x13; a
shut-down slave does not answer). ACK: v2.0 with a clean write = 1, error or absent = 0; group write = 1 only if a member
saw an error; v1.0 never drives. Read from nobody: zeros with wrong parity. Injection: parity error at frame n, no completion
(busy for ever). The model fails the test on a sequence that starts while one is in flight and on an 8-bit burst that
would cross 0x100. Trace `{opcode, sid, addr, len, data, result}`. `xspmi_model` is the register front of 3.16.

| Case | Expected |
|---|---|
| encoder: ext write slave 3 reg 0xB5 2 bytes; ext read slave 12 reg 0x0E 4 bytes; ext read long slave 15 reg 0x4744 7 bytes; register-0 write slave 8 value 0x25 | wire bytes 0x01, 0x23, 0x3E, 0xA5 [V, brief 2.7]; exhaustive: every opcode / length / address decodes back in the model |
| `kw_spmi_write` / `_read` of 1, 8, 9, 16, 17 bytes at 0x00, 0xF8, 0xFF, 0x100, 0xFFF8 | data round trip; chunks per the rule: e.g. 17 at 0xF8 = ext 8 (0xF8..0xFF) + long 8 + long 1; 17 at 0x00 = ext 16 + ext 1 |
| every range error: sid 0x10 / 0x20, len 0, addr 0xFFFF len 2, read with GROUP, reg addr 0x20, reg0 value 0x80, ext len 17, ext 0xF8 len 9, extl len 9, command 0x14 | `KW_EINVAL`, trace empty |
| absent slave: read; write; write with NOACK | `KW_EIO` (never data); `KW_EIO`; `KW_OK` |
| v1.0 slave without NOACK | write `KW_EIO` (documents why the flag exists) |
| parity error in each frame position of a 4-byte read and write | `KW_EIO`; for a write the register is unchanged |
| group write to two slaves | both changed, `KW_OK`; with one slave rejecting: `KW_EIO` (reversed sense) |
| RESET / SLEEP / SHUTDOWN / WAKEUP | state changes in the model; a read from a shut-down slave `KW_EIO` |
| `kw_spmi_update` from two threads on two cores on different bits of one register, 2,000 rounds | both bits correct (no lost update); an update that changes nothing sends no write |
| busy for ever | `KW_ETIMEOUT` after 20 ms of virtual time; the sequence is ended with `ABORT` (0 violations: no other `CMD` write while `BUSY`); the next sequence works |
| controller without `cmd` (NULL slot refused by the generator's `mandatory-ops`) | build error, not a test |

### 6.9 Timer, system timer, SysTick and CLINT models

`xtimer_model`: counter = virtual time x (clock / prescale), 32-bit wrap, `MATCH` at equality, `FORCE`, periodic reload,
interrupt level. Injection: start value of the counter (`param[0]`, e.g. 0xFFFFFF00 to cross the wrap).

| Case | Expected |
|---|---|
| alarm 1000 counts ahead | callback once, at 1000 +- 1 counts, in handler context |
| alarm in the past (now - 5), and exactly now | callback once, within one interrupt delivery; `FORCE` written in the first case |
| early-alarm sweep: a pending alarm at count A is replaced by one at A + 1000 while the counter passes A at every register access of `set_alarm` | the callback never runs before A + 1000 and runs exactly once |
| alarm across the wrap (start 0xFFFFFF00, ahead 0x200) | fires at count 0x100 |
| replace a pending alarm; cancel; cancel from the callback; set from the callback | only the last one fires; none; no deadlock; periodic-by-hand works |
| a thread on core 1 cancels while the callback on core 0 is inside and arms the next alarm, 10,000 rounds | the callback's `set_alarm` returns `KW_EBUSY`; `cancel_alarm()` returns after the callback has ended; no callback afterwards |
| periodic 100 counts, 50 periods; a period of 2 counts on a counter as fast as the bus (the first match has passed before `CMP` is written) | 50 callbacks, the 50th at 5000 +- 1 counts (no drift); the first callback is forced and none waits for 2^32 counts |
| suspend with a pending alarm | `KW_EBUSY` |
| system timer, clock 1 MHz, `TICK_HZ` 1000 (`cpt` 1000, division) and clock 1,024,000 (`cpt` 1024, shift) | `kw_systimer_ticks()` = virtual ms; monotonic over 10^6 random reads from 4 threads while alarms are set |
| counter starts at 0xFFFFF000; run 3 x 2^32 counts with no kernel alarm | ticks stay exact (guard hops: one callback per 2^31 counts, `kw_alarm_isr()` not called) |
| `kw_systimer_alarm_set(t)` for t = now + 5, now, now - 3, all ones | `kw_alarm_isr()` once at tick now + 5; at once; at once; never |
| kernel suite `c01t c04t` with the tickless clock on `xtimer` (R-AL-3: the sim port maps `kw_arch_clock_ticks` / `_alarm_set` to `kw_systimer_*` in this set) | every existing tickless check passes |
| `kw_systimer_start()` with the timer device failed; with a clock that is no multiple of `TICK_HZ`; under `KW_CFG_TICK_FROM_SYSTIMER` with a driver without `set_periodic` | `kw_fatal_hook(5, NULL)` each (hook replaced by the test). Before the start `kw_systimer_ticks()` is 0 and an alarm set early is kept and fires after the start |
| place of the start (INT-02): 1 and 2 cores, tickless, the secondary core released before `kw_kernel_start()`; `main()` without `kw_dev_init(0)` | `kw_systimer_start()` runs once, on core 0, while `kw_cores_online()` is 0, and time runs on both cores; `kw_fatal_hook(5, NULL)` |
| 4 simulated cores read `kw_systimer_ticks()` and set alarms from their first instruction on | time never steps back; no alarm is lost: each fires within one tick of its time, none waits for a guard hop |
| `kw_hwtimer_us_to_counts()`: 1 MHz x 1 s; 32,768 Hz x 1,000,000 us; 32,768 Hz x 1 us; 3 MHz x 0xFFFFFFFF us; 999,999 Hz x 999,999 us | 1,000,000; 32,768; 1 (rounded up); 0x7FFFFFFF (saturated); 999,999 (exact value 999,998.000001); equal to 64-bit arithmetic for 10^6 random pairs |
| emulator, Cortex-M0, system timer as the tickless clock: handler stack high-water mark | at least 64 B below `KW_CFG_HANDLER_STACK_SIZE`; the measured mark replaces the 640 of the rule in `kw_irq.c` (4.11, R-AL-4) |
| `KW_CFG_TICK_FROM_SYSTIMER` (c01) | `kw_tick_isr()` called 1000 times per virtual second; kernel suite `c01` passes on it |

`systick_model` (registers and bits of brief 2.8 [V]: `CSR` ENABLE / TICKINT / CLKSOURCE / COUNTFLAG with clear-on-read,
`RVR` 24 bit, `CVR` write clears it and COUNTFLAG, `CALIB`) and `clint_model` (`msip[h]`, `mtimecmp[h]` 64 bit not reset,
`mtime` at 0xBFF8, MTIP while `mtime >= mtimecmp`) get self-tests on the host bus (reload, COUNTFLAG clear-on-read, the
RV32 three-write update of `mtimecmp` never raising a spurious early interrupt) and are the timers of the emulated boards:
the arch tick code of AL runs against `systick_model` in `tests/emu`. The RISC-V code cannot run here.

### 6.10 Watchdog (`xwdt_model`)

State: 3.16; counts down in virtual time while `EN`; at 0: `expired++`, `CAUSE.WDT = 1`, counting stops (the "reset");
`xwdt_model_reboot(m)` keeps `CAUSE` and clears the rest; `param[0]` = stoppable, `param[1]` = running at boot with n ms.

| Case | Expected |
|---|---|
| probe with `timeout-sec = <5>` | `LOAD` 625; not started; `kw_wdt_get_timeout()` 5000 |
| `set_timeout(1001)` / `(0)` / `(40000)` | in force 1008 (rounded up); `KW_EINVAL`; `KW_EINVAL` |
| start, feed every 4 s for 20 s, then stop feeding | no expiry while fed; `time_left` falls; exactly one expiry 5 s after the last feed |
| stop on a stoppable / non-stoppable instance | `KW_OK`, no expiry later / `KW_ENOTSUP`, still running, 0 violations beyond the documented one |
| running at boot with 2000 ms: probe | not stopped, `LOAD` reprogrammed, fed (count back to the new time-out); `status` = RUNNING |
| the watchdog is an early device (INT-03): running at boot with 2000 ms, `timeout-sec = <2>`, NOR model busy for 5 s at its detection in `kw_dev_init(1)`, one core; with `kw_wdt_service_start(.., 500, ..)` in `main()` between `kw_dev_init(0)` and `kw_kernel_start()`; without it | no expiry, the NOR is ready; one expiry (negative control) |
| `kw_wdt_service_start()` before `kw_dev_init(0)`, and on a watchdog that waits for a loadable driver | `KW_ENODEV` |
| (OP-10) trial start with flag 2 and 10 s in the hardware, `timeout-sec = <2>`: probe, `kw_wdt_service_start()`, `kw_pm_suspend()`; then `kw_boot_trial_end()` and the service again; the same without a confirmation; flag 2 in a confirmed start | no register write but the clock, `LOAD` still 10 s, `KW_EPERM`, `KW_EBUSY`; the devicetree time-out in force and fed, no expiry; one expiry 10 s after the start; as the row "running at boot" |
| reboot after an expiry | `status` has RESET_CAUSE |
| feed from a handler | `KW_OK` |
| service: period 1 s, priority lowest; then a higher-priority thread spins for 6 s | no expiry in 30 s of normal run; expiry while the spinner runs (the service proves scheduling); `kw_wdt_service_stop()` returns only after the thread has ended (the test overwrites the stack at once) |
| service running, stoppable instance: `kw_pm_suspend()` and resume, twice | stopped while suspended and the watchdog's clock off (0 violations in the clock model); `RUNNING` again after each resume with the time-out in force (also one set by `kw_wdt_set_timeout()`, not the devicetree's); clock count of the watchdog back at its value; no expiry in the 30 s that follow |
| `kw_wdt_feed()` from a handler placed at every register access of `kw_wdt_stop()` | stop returns `KW_OK` every time and the watchdog is stopped (the key sequence is never split), 0 violations |
| `kw_wdt_stop()` with `KW_CFG_WDT_NOWAYOUT=1`, from built-in code and from a module (thin-layers) | `KW_EPERM`, the watchdog still runs; `kw_pm_suspend()` of a stoppable instance still stops it |
| suspend, non-stoppable, without `kw,always-on` | `KW_EBUSY` |

### 6.11 Headers, options, cross-compilation, modules

- Headers: every header of section 3 is compiled alone (a translation unit that includes nothing else) by
  arm-none-eabi-gcc and by the host compiler, with the warning flags of the tree; `kw/console.h`, `kw/board_clock.h`,
  `kw/spinor.h` and `kw/storage.h` (a unit that calls `kw_storage_sync_all()`; INT-01) also with `KW_CFG_DRIVER_MODEL=0`. Two more units include `kw/console.h` as the first and as the last header
  and call `kw_console_puts()`: both objects must hold the undefined symbol (the call may not be compiled away).
- Option layers: a firmware of `ref_m0` with `KW_CFG_DRIVER_MODEL=0` is built once more with `KW_CFG_POSIX=1`,
  `KW_CFG_WDT_SERVICE`, `KW_CFG_I2C_TARGET` and both ring sizes set in `KW_BOARD_CONFIG`: it
  builds, and its map holds no driver and no class core (an option that needs the driver model has no effect without it,
  section 5).
- Cross-compile: every source of this area builds warning-free for `cortex-m0`, `m3`, `m4f`, `m7f` through the firmware of the
  placeholder reference boards (`ref_m0`, `ref_m3`, `ref_m4f`, `ref_m7f`)
  and its sizes appear in `size.json`; `ref_rv32` is reported `FRONT END ONLY` / `NOT BUILT` (no compiler). The
  target compiler matters: `warn_unused_result` is not silenced by a cast in GCC (the host compiler accepts it).
- `kwdtgen.py lint` (driver rules) over `drivers/` of this area: no `volatile`, no literal address, waits with the handler
  lock (`xi2c`, `xspmi`), `probe` and `api` in the driver object, the table `<driver>_api` by designated initialiser (thin-layers).
- Module ABI (thin-layers): `kwmod.py check` on the export groups of 3.14; a driver module `xspmi` (DT 3.4 already plans it as loadable)
  loads, binds, unloads; after changing `struct kw_spmi_ops` in a test build the old driver module is refused with `KW_ENOSYM`, and a module that only USES the class still loads.
  A CONSUMER module that calls `kw_serial_read()` and `kw_i2c_transfer()`, built against a firmware with
  `KW_CFG_SERIAL_RX_RING=64`, loads into a firmware with ring 128 and with `KW_CFG_I2C_TARGET=1`
  (its keys do not cover the bus structures); a DRIVER module `xuart` built against ring 64 is refused by the firmware
  with ring 128, one built with ring 0 by the firmware with ring 64.
- Clock of a module (INT-07): a program that calls `kw_clk_enable()` is refused at build time by `kwmod.py check` in an image without `KW_CFG_DRIVER_MODULES` (group `clock` has `kw_clkdev_get_rate` only); a driver module that
  calls it loads into one with the option, and after its unload the count of its clock is back.
- Timer alarm of a module (thin-layers): `kw_hwtimer_set_alarm()` without `kw_dev_get()` `KW_EPERM`; with it the alarm runs, also when the call is the last statement of the alarm callback (IP-1); unloading the module cancels it, and the device's reference count is back at 0.
- Paths (thin-layers.md 10): each package adds its rows to `tests/emu/paths/budgets.tsv`.

### 6.12 Derivatives (FRAME 8a)

`tests/drivers/derived` runs the suites of 6.1 to 6.3 and 6.9 again on changed descriptions, with unchanged C files:

| Overlay | Change | Expected |
|---|---|---|
| `moved.overlay.dts` | I2C controller, UART and timer at other addresses and interrupt lines; another clock number | all cases pass; the models are mapped at the new `KW_DT_*_REG_BASE` |
| `small.overlay.dts` | `/delete-node/` of clocks 4 and 6, UART1 and the watchdog disabled | clock cases for 4 and 6 now expect `KW_EINVAL` / rate 0; `CLK_REG_CLOCKS_MAX` follows the smaller table; the watchdog class is not compiled (checked in the map); nothing else changes |
| `rev.overlay.dts` | `kw,erratum-tx-stall;` on the UART, model in erratum mode | serial suite passes; without the property the flush case fails as recorded (negative control, TB gap 3) |

Build proof on the in-tree derivatives: `ref_m3_s` (I2C moved, UART1 removed, no watchdog: same sources, class `watchdog`
absent from its map; its firmware is built WITH `KW_CFG_MODULES` and `KW_CFG_DRIVER_MODULES` and links, because the export
groups follow the class cores, thin-layers; `EXPORTS ALL` builds without an edit), `ref_m3_r2` (erratum flag on `uart0`), `emu_m0_s` (smaller ring options through
`KW_SOC_CONFIG`), one board outside the tree with its own NOR size and partition table, and one test board without any
clock controller node (every `clocks` entry is a `fixed-clock`), without partitions and with `KW_CFG_STORAGE=1`:
the firmware configures and links (`kw_board_clock_init()` is an inline, the partition functions are the stubs of 4.8).
Acceptance as FRAME 8a rule 9: no file outside the derivative's directory changes.

Two drivers of one class (thin-layers, `tests/drivers/serial/derived/`): a base board with one UART driver and a derivative whose second port has another driver, the same C files: every port reaches its own driver.

### 6.13 What cannot be verified without hardware

Every real controller (UART, I2C, SPI, SPMI, timer, watchdog, clock): register behaviour, timing, interrupt behaviour, FIFO
depths. Electrical facts: SPI chip-select hold between buffers, I2C clock stretching and bus recovery on real targets,
SPMI timing and the unknowns of brief 6.25. A real NOR part: busy times, behaviour of 9Fh while busy, protection bits,
reset command, the 03h speed limit. Real watchdog reset and reset-cause bits. Clock glitches when a divider changes, PLL
lock. Baud rate accuracy. Handler stack use on the target (estimated from the M0 build, measured only in the emulator).
RISC-V builds of all of it.

## 7. Size estimates

Tags of this section: **[meas-f]** = single functions of section 4 as revised, written out line by line and measured in a
test program without the driver core (`tmp-bus-class-w2/rev/`; arm-none-eabi-gcc 13.3 `-Os`);
**[P]** = measured before this revision on the prototype `tmp-bus-class-w2/proto.c` (stand-in foundation headers, no LTO);
where this revision changed a piece, the change is added as an estimate; [meas] = today's code (brief 5); [E] = estimate.
Code + rodata, Cortex-M0 / Cortex-M3. Cortex-M4 and M7 use the M3 numbers (same instruction set for this code); RISC-V
RV32IMC is not measured, expect the M3 numbers + 10 to 20 % [A]. Every number here is replaced by a `size.json` value
when its package lands (section 9); none of them is a gate.

Per driver add its object: 24 + 4 per class operation; per device 25 +
configuration + 4 B RAM (thin-layers). In an image with modules each exported one-jump function has a real copy: about 15 B + 8 B of table on M0 [E].

| Piece | M0 / M3 | RAM |
|---|---|---|
| `clk_reg` (enable 184, disable 144, get_rate 140, set_rate 204, hw_init 150, helpers 200) | 1,022 / 1,014 [P] + about 60 [E] (chains of critical clocks, floor, checks at probe) | 4 + 1 per clock row (`CLK_REG_CLOCKS_MAX`); rodata 18 per clock |
| `kw_serial_write_atomic()` (linked only where log, status lines or the shell stream use it; OP-07) | 60 / 60 [compiled] | 32 once |
| serial core: polled read / write, port init / resume / stop, callback, flush, configure | about 300 [E] (INT-07: 420 with the count of users and the mutex) | 32 per port [meas] |
| + receive ring / + transmit ring | about 300 / about 290 [E] | + 48 + ring / + 80 + ring per port [meas] (32 of the 80: the mutex of a waiting writer; `kw_sem_t` 32, `kw_ring_t` 16) |
| console (`kw_console_*`) | about 100 [E] | 0 |
| `xuart` (model): configure 220 / 200 [meas-f], hw_init 58, fifo_fill and fifo_read (not measured; the two poll functions were 22 each), handler, interrupt operations, suspend / resume, table | about 480 [E] | 0 beyond the port |
| I2C core: transfer + write / read / write_read | 264 / 252 [P] + about 30 [E] | 44 per bus |
| + set_speed, set_timeout, recover, lock, bus_init | about 120 [E] | |
| + target mode (core / `xi2c`) | about 110 / 180 [E] | + 8 per bus |
| `xi2c` (model). The checker's build of the first version without target mode, suspend, remove and recover was 658 / 614 + 72 of objects; with STOP through the state machine, abort and the owed STOP | about 800 [E] | 28 |
| SPI core: transfer with its held entry (thin-layers), lock, unlock | 156 / 148 [P] + about 20 [E] | 40 per bus |
| `xspi` (model, polled): transfer 308 / 292, hw_init 24 / 20 [meas-f]; + table, suspend, resume | about 420 [E] | 8 |
| (nor-user) `spi_nor` with protection, quad, security registers, tables of four makers: 7,150 / 7,184 [T sketch] + range rules 302 / 300 [T] + detection 200, SFDP 200 [E] | about 7,850 / 7,880 | 32 |
| (nor-user) SPI core: `kw_spi_mem()`, `kw_spi_mem_held()` with the way through `transfer` | 298 / 304 [T] | 0 |
| `spinor_cb.c` (legacy API; linked only where `kw_spinor_init()` is called) | about 730 [E] | in `kw_spinor_t` (60, unchanged) |
| flash core / block core + `ramdev` (thin-layers: no storage tables) | 0 / about 110 [E], without the real copies | `KW_CFG_RAMDISK_BYTES` per RAM disk |
| partition layer (`KW_CFG_STORAGE`) | 604 / 548 [P] | 44 per mounted partition |
| `kw_storage_sync_all()` (INT-01) | 92 / 96 [meas] with classes block and mmc, 4 without both | |
| SPMI core: read, write, update, command | 462 / 440 [P] + about 20 [E] | 32 per bus |
| + the seven exact-command calls (linked only when called or exported) | about 200 [E] | |
| `xspmi` (model; with the handler lock and abort) | about 330 [E] | 16 beyond the bus (48 B in all; the binding reserves 16 words = 64 B for a module-loaded driver, so a larger `kw_mutex_t` still fits) |
| timer core + `xtimer` (model); `kw_hwtimer_us_to_counts()` about 150 of it on M0 | about 380 [E] | 16 |
| system timer glue (only with `kw,system-timer`) | about 360 [E] | 48 |
| `xwdt` (model) / feeder service | about 200 / about 190 [E] | 8 / thread object + semaphore + the caller's stack |

A firmware with clock controller, console with a 64-byte receive ring, I2C, SPI + NOR, partitions and a watchdog: about 5.9 KB of code and about 370 B of RAM on M0 [P + E], 5.2 % of the 114,688-byte budget; with SPMI, timer,
system timer, target mode and both rings about 8 KB (thin-layers: no file operations). The research target was 30,000 for all drivers.

**The areas added up** (INT-15; sum of the numbers of all documents, [E] unless marked, Cortex-M3, one core), for an image with kernel, shell, console, NOR, eMMC, file system, loader, POSIX and update:

| Part | Code + rodata | | Part | Data RAM |
|---|---|---|---|---|
| kernel, shell, littlefs, loader (`modhost` as measured by modules-symbols, [C]) | 36.5 KB | | static data | 3 KB |
| driver core and tables | 3.2 KB | | drivers | 0.8 KB |
| clock, console with a 64-byte ring, I2C, SPI + NOR, partitions, watchdog; timer and system timer | 6.0 + 0.7 KB | | file system: 1.3 KB per mount, 616 B per open file, because the eMMC forces the 512-byte cache on every mount (two mounts, four files) | 5.1 KB |
| eMMC with one host (cache, reliable write, notification + 0.45) | 5.2 KB | | update | 1.6 KB |
| POSIX tier 1 with files | 3.1 KB | | handler stacks, 640 B per core | 0.6 KB |
| update | 3.3 KB | | threads: 900 B above `kw_dev_init(1)` for the first one, about 2.6 KB for each one with file I/O on the eMMC, shell 3 KB | about 9 KB |
| flash by physical address with protection, quad and security registers (nor-user: measured on a sketch; 1 KB of it stood in the row "SPI + NOR" already) | about 7.2 KB | | | |
| export table and real copies of the class groups | 1.5 KB | | | |
| **sum** | **63 to 66 KB = 55 to 58 % of 114,688 B**; Cortex-M0 about 2 KB more | | **sum** | **about 20 KB = 30 % of 65,472 B**; about 45 KB stay for the module arena |

It fits. Three things move it: `EXPORTS ALL` (+ 8 to + 14 KB on `modhost`, tree-build 7.1), the 2.6 KB of stack per thread with eMMC file I/O, and every option together (isolation 2.9, DMA with a PL080 2.5, SPMI 0.8,
field profile 4.6: about 91 KB of code). The gate is the image `samples/product` (package W11).

**Modules.** A driver module carries its driver (for example `xspmi` about 330 + 64 object) and imports the core through the
two groups of its class: 8 B of export table per exported symbol in the firmware (I2C: 18 symbols = 144 B when both groups are
part of the image; thin-layers).

## 8. Requires from other areas / Change requests to foundation designs

**Change requests (smallest change needed).**

- **R-DT-1 (`kw/drv_os.h`).** Two helpers: `int kw_drv_can_block(void)` (1: thread context on a core that schedules,
  interrupts not masked, no spinlock held) and `void kw_drv_sleep(uint32_t us)` (waits at
  least `us`: `kw_thread_sleep()` of whole ticks when `kw_drv_can_block()`, else `kw_drv_udelay()`). Why: a flash erase
  lasts tens of milliseconds and must neither spin a thread nor block before the scheduler runs (brief 6.1, 6.2); the serial
  write path must know whether it may wait. `kw_drv_wait()` already contains the test. Cost about 40 B once. Until
  granted: both are `static inline` in `drivers/flash/spi_nor.c` / `serial_core.c` on `kw_is_in_isr()` and
  `kw_cores_online()` (they then misjudge "interrupts masked in a thread").
- **R-DT-2 (generator; changed by thin-layers).** `kw_storage_ops[]` is not emitted: `kw_part_*()` branch on the class of the storage device (4.8). What stays: `KW_DT_NUM_PARTITIONS` is
  defined (as 0) also for a tree without partitions, and `KW_DT_CLASS_<CLASS>` counts the devices of a class, so that an arm exists only for a class the image has. New (13:25): `const uint8_t kw_dev_class[]`, one byte per entry of `kw_devices[]` (the class purges), and `const uint8_t kw_storage_class[]`, one byte per entry of `kw_storage[]` (4.8).
- **R-DT-3 (placeholder SoC).** `soc/kwref_arm/soc.dtsi`: `clkc` becomes `compatible = "kw,reg-clocks"` with one child per
  `KWREF_CLK_*` (3.13); `timer0` and `wdt0` gain RAM data; the pinned
  generator outputs of DT 6 are regenerated in that commit. The sample drivers `clkc`, `xuart` ... of DT 3.4 are this
  area's files with the structures of 3.13.
- **R-DT-4 (generator check).** Refuse a node whose `compatible` starts with `kw,placeholder-` unless the root has
  `kw,placeholder;`. Also: `stdout-path` must name a device of class `serial`, `kw,system-timer` one of class `timer` that
  is `kw,always-on` or never suspended. `devicetree_generated.h` exists for every object set, also for one without a
  board (`DTS none`: then without `KW_DT_CONSOLE` and `KW_DT_SYSTEM_TIMER`), because `kw/console.h` includes it.
- **R-DT-5 (settled by the reference generator, no change).** Child nodes consumed by a `children` field need no
  `compatible`; the row type is `struct <driver>_<member>_row`; the flag constants of a row are
  `<DRIVER>_<MEMBER>_F_<CONSTANT>` (`CLK_REG_CLOCKS_F_GATE_LOW`). This document uses these names.
- **R-DT-6 (generator).** For every `children` member also emit `#define <DRIVER>_<MEMBER>_MAX <n>` in
  `kw/dtcfg/<driver>.h`, n = the largest row count of an enabled node of this driver in the image (at least 1). Why:
  `clk_reg` sizes its count array with `CLK_REG_CLOCKS_MAX`, so a derived clock table can neither overflow at run time nor
  waste RAM, and the option `KW_CFG_CLK_REG_MAX_CLOCKS` of the first version is gone. Cost: one generated line. Until
  granted: `clk_reg.h` defines `CLK_REG_CLOCKS_MAX 64` itself and probe answers `KW_ENOSPC` above it.
- **R-DT-7 (host platforms).** `tests/harness/kw_stub_kernel` gains `kw_thread_sleep()` (virtual time passes tick by tick,
  as for a blocked thread): `kw_drv_sleep()` needs it. Nothing else is added: suites that need semaphores, rings or threads
  run on the kernel simulation (6.0).
- **R-DT-8: withdrawn (INT-10).** It asked `kw_pm_resume()` to call `kw_board_clock_init()`. That cannot be right: the system timer must be `kw,always-on` (R-DT-4), by invariant I5 of DT 4.2 its clock
  controller stays on with it, so `kw_pm_suspend()` never loses the clock tree, and a hook that switches the source would change the rate under a running time base and console (`cpt` of 4.11 is computed once). Code that puts the
  chip into a state that does lose the tree calls the hook itself (4.14). `clk_reg` restores mux selections and gates; every driver programs its own dividers again in its `hw_init`.
- **R-DT-9 (firmware without the driver model; follows from the order of the owner).** With `KW_CFG_DRIVER_MODEL=0` the
  generator still writes `devicetree_generated.h` (facts, partition constants, no device object) and selects no driver and
  no class source. `kw/drv_os.h` has one form: `kw_drv_udelay()`, `kw_drv_can_block()` and `kw_drv_sleep()` work on the kernel
  in every firmware, because `spinor_cb.c` (component `fs`) uses them without any device. Why: the only image without the
  driver model is now a small firmware WITH a kernel; the empty locks and polling waits of the old second form are wrong
  there.
- **R-AL-1 (`arch/arm`, kernel start).** (a) A feature macro `KW_SOC_HAS_SYSTICK` (default 1) and the option
  `KW_CFG_TICK_FROM_SYSTIMER`: when the option is 1 the port neither programs nor stops SysTick; `KW_SOC_HAS_SYSTICK == 0`
  without the option is an `#error` in an image with the kernel port. (b) ONE call (place corrected: INT-02), in `kw_kernel_start()` of the kernel, after a core other than 0 has waited for core 0 and before
  `kw_lock()`, that is before core 0 is marked online and before `kw_arch_start()` programs the tick of the core:

  ```c
  #if defined(kw_soc_clock_start) && (KW_CFG_TICKLESS || KW_CFG_TICK_FROM_SYSTIMER)
      if (kw_arch_core_id() == 0u)
          kw_soc_clock_start();       /* kw_soc.h maps it to kw_systimer_start() (3.5) */
  #endif
  ```

  Not in `kw_arch_start()`, where SysTick is programmed: core 0 is online by then and the others may already read the clock. Not in `main()`: `kw_dev_init(0)` and `kw_arch_start_secondaries()` are calls of the application, and no
  code of the architecture runs between them. The test of the two options lets a board without `/chosen/kw,system-timer` link on a SoC whose `kw_soc.h` has the recipe. `kw_dev_init(0)` before `kw_kernel_start()` is therefore
  mandatory on a board with a system timer (DT 3.7.2). Compiled in the kernel of today for Cortex-M0 and the host, 1 and 2 cores [T]. Four `#if`. Why: SysTick is optional on
  ARMv6-M [V] and a derived chip without it must still tick (FRAME 8a); a time base that the first reader starts lazily is
  a race on several cores (4.11). Everything else of AL D24 stays.
- **R-AL-2 (emulator).** `scripts/kwemu` maps one `systick_model` object per core at 0xE000E010 (or keeps its own SysTick
  and this area's model is used on the host only): to be agreed with the owner of the emulator.
- **R-AL-3 (`arch/sim`).** `kw_arch_clock_ticks()`, `kw_arch_alarm_set()` and `kw_arch_clock_skip()` are functions of
  `kw_arch_sim.c`. For the tickless row of 6.9 the sim port needs a compile option (proposal `KW_SIM_CLOCK_FROM_SOC`) that
  maps the first two to `kw_soc_clock_ticks()` / `kw_soc_alarm_set()` as `arch/arm` does; the call of R-AL-1 (b) is made by `kw_kernel_start()` there too, once `kw_soc.h` of the simulation defines `kw_soc_clock_start` with that option.
  Without it that row is dropped and the system timer is proven by the timer suite and the emulator only.
- **R-AL-4 (handler stack).** AL's budget (high-water mark 232 B with time events that SysTick starts, 184 B left for
  device handlers) does not cover time events that start inside a device handler. With `/chosen/kw,system-timer`
  the rule of `drivers/core/kw_irq.c` starts from 640 B instead of 512 (4.11) [E]; AL confirms or corrects the number with
  the emulator measurement of 6.9. The 184 B are per priority level of device lines (INT-04).

**Requires (no change to a design, but a decision or a symbol of the other area).**

- **R-TB-1 (integrator).** Option block of section 5; the lines of `classes.json`, package by package (section 9);
  component `storage`; `spinor_cb.c` into component `fs` with W5; test areas `drv_*`, `storage`, `drv_derived`. Nothing of
  this area joins the component `shell` (the adapter of 3.4 is a source of the serial class).
- **R-TB-2: void (thin-layers).** There are no class manifests. A group of export lines is in an image exactly when its class core is compiled; `kw_add_image(... EXPORTS ALL | <group>... [EXPORTS_FOR <module>...])` chooses.
- **R-MS-1 (modules / kernel).** A thread must not be aborted while it holds a driver mutex (bus lock, serial write lock):
  unload must stop threads only at points where they hold none, or the kernel must release the mutexes of an aborted
  thread. Otherwise an unloaded program can leave a bus locked for good (brief 6.13).
- **R-PX-1: void (thin-layers).** No descriptor of a device exists; a read with a time-out is `kw_serial_read()`. What the POSIX console needs from the serial class: `kw_serial_read() _write()` (INT-07: no start, no stop).
- **R-PX-2 (POSIX).** Policy for descriptor 0 when the shell and a program both read the console.
- **R-EM-1 (eMMC; thin-layers: no table, the arm of 4.8 calls `kw_emmc_*()`).** Unit 512, the hardware area chosen per call
  under the eMMC lock (never left selected across a hand-over), `erase_units` 0 or its erase group; the choice between a
  512-byte littlefs cache and a bouncing adapter (brief 6.5).
- **R-BT-1 (boot contract; data only, no code of a boot loader).** (a) `kw_soc_early_init()` calls `kw_board_clock_init()` at every start of a firmware whose board has the hook, whatever the information
  block says (D9; `shared.md` 21, 10:50 A.3; INT-10). `clk_hz` and flag 5 of the block are read only on a board without the hook: a rate other than `KW_CFG_CPU_HZ` is fatal there (`kw_boot_clock_ready()`,
  boot-firmware F18). The information block tells the firmware (b) the reset cause,
  if an earlier stage read and cleared it; else `kw_wdt_status()` shows it. Whether the watchdog runs is read from the
  hardware (D27). (a) is tested by the start tests of kw-rtos (the hook started from the reset state and from a foreign tree; a board without the hook) with their stub that writes the block
  (`SEPARATION.md` 3).
- **R-FS-1 (file system).** `kw_fs.c` keeps only the littlefs glue; mounts on partitions go through
  `kw_blockdev_from_partition()`; a cache that is no multiple of `read_size` is refused by `kw_fs_mount()`.
- **R-KN-1 (kernel fault path).** A `kw_fault_hook()` that prints through `kw_console_fault_putc()` and then returns
  `KW_FAULT_KILL_THREAD` calls `kw_console_fault_end()` first (4.3); the sample hook does.

## 9. Work packages

All packages need F3 (generator with `children` rows, `kw_err.h`, `reg.h`, simulated bus), F5 and the driver core of thin-layers (its package TL1); W2 needs `kw_ring_span()` and `kw_ring_skip()` (the memory functions of TL2, done now: 13:25); export lines
need TL3a (`kw_export.h`, `kwmod.py exports` and `table`); purges and `timer_mod.c` need the loader half of F6; the tickless test of W8 needs F4 and R-AL-3. Every package is self-contained: besides its own files it brings its
own hunks of the shared files (its line of `classes.json`, its nodes in `soc/kwref_arm/soc.dtsi`, `soc/emu_m0/soc.dtsi`
and `boards/sim/board.dts`, its component line), and the single integrator commits those hunks in the merge of that
package. So no shared file names a source, a binding or a node before the commit that creates it: the tree configures and
all existing suites pass after every merge. W0 holds only what compiles alone.

| Package | Files | Depends on |
|---|---|---|
| **W0 integration** (single integrator) | option block in `kw_config.h` (every option of section 5; none has an effect yet), `include/kw/drivers/storage.h`; R-DT-1, R-DT-2, R-DT-6, R-DT-7 with the DT owner | F3, F5 |
| **W1 clock** | `kw/drivers/clock.h`, `kw/board_clock.h`, `drivers/clock/*`, `clk_reg.json`, `clk_reg_model.*`, `tests/drivers/clock/*`. Shared hunks: `classes.json` line `clock`; `clkc` as `kw,reg-clocks` in `soc/kwref_arm/soc.dtsi` with `kwref_clocks.h` and the regenerated pinned outputs (R-DT-3) | W0 |
| **W2 serial + console** | `kw/drivers/serial.h`, `kw/console.h`, `kw/serial_shell.h`, `drivers/serial/*` (with `serial_shell.c`), `xuart.json`, `xuart_model.*`, `tests/drivers/serial/*`. Shared hunks: line `serial`, UART nodes | W0 |
| **W3 I2C** | `kw/drivers/i2c.h`, `drivers/i2c/*`, `drivers/none/xpmic.c`, bindings, `xi2c_model.*`, `i2c_regdev_model.*`, `tests/drivers/i2c/*`. Shared hunks: line `i2c`, nodes | W0 |
| **W4 SPI** | `kw/drivers/spi.h`, `drivers/spi/*`, `xspi.json`, `xspi_model.*`, `tests/drivers/spi/*`. Shared hunks: line `spi`, nodes | W0 |
| **W5 flash + NOR** | `kw/drivers/flash.h`, `kw/spinor.h`, `drivers/flash/*`, `spi_nor.json`, move of the chip model to `tests/models/spi_nor_model.*`, `tests/drivers/flash/*`; in ONE commit: the SPI NOR code leaves `kw_fs.c` / `kw_fs.h`, `test_fs.c` includes the moved model, and `spinor_cb.c` enters the component `fs` (hunk of `subsys/fs/CMakeLists.txt`), so `kw_spinor_init()` is defined exactly once at every commit. Shared hunks: line `flash`, NOR node | merged after W4 (the work can start against W4's header) |
| **W6 block + partitions** | `kw/drivers/block.h`, `kw/storage.h` with `kw_storage_sync_all()` (3.10, 4.8: `kw_boot_reset()` of the boot area needs it; INT-01), `drivers/block/block_core.c`, `ramdev.*`, `ramdev.json`, `subsys/storage/*`, `tests/drivers/block/*`, `tests/subsys/storage/*`. Shared hunks: line `block`, component `storage` in `subsys/CMakeLists.txt`, RAM disk node | W0 (R-DT-2); merged after W5 (NOR cases) |
| **W7 SPMI** | `kw/drivers/spmi.h`, `drivers/spmi/*`, `xspmi.json`, `spmi_bus_model.*`, `xspmi_model.*`, `tests/drivers/spmi/*`. Shared hunks: line `spmi`, nodes | W0 |
| **W8 timer** | `kw/drivers/timer.h`, `kw/systimer.h`, `drivers/timer/*`, `xtimer.json`, `arm_systick.json`, `riscv_clint.json`, `xtimer_model.*`, `systick_model.*`, `clint_model.*`, `tests/drivers/timer/*`; R-AL-1 (with its lines in `kernel/kw_kernel.c`), R-AL-3, R-AL-4 with the AL owner. Shared hunks: line `timer`, nodes | W0, F4 |
| **W9 watchdog** | `kw/drivers/watchdog.h`, `drivers/watchdog/*`, `xwdt.json`, `xwdt_model.*`, `tests/drivers/watchdog/*`. Shared hunks: line `watchdog`, nodes | W0; `kw_wdt_trial_hold()` and the row (OP-10) of 6.10 after boot-firmware W1b (until then the function returns 0); the row of 6.10 with the busy NOR after W5 and the early set of DT 4.1.6 |
| **W10 cross-cutting proof** | `tests/drivers/derived/*`, `tests/drivers/headers/*`, the header and option-layer builds of 6.11, size table in `doc/` | W1 to W9 |
| **W11 product image** (INT-15) | `samples/product` for the placeholder SoC as Cortex-M3 and Cortex-M0: kernel, shell, console with a 64-byte ring, `clk_reg`, SPI + NOR with partitions, eMMC with the DW host and littlefs on its `fs` partition, loader, POSIX tier 1 with 4 files, update, watchdog with feeder (started as 4.13 says), `EXPORTS_FOR` two sample programs. Lines `product` in `budgets.conf` of the two boards until the first measurement: `load=72000 ram=22000` (M3), `load=75000 ram=22000` (M0), without the module arena, which is the unused rest; then the measured value + 3 % as for every image. `doc/BUILD.md`: `EXPORTS ALL` is for development images on a chip with 128 KB of code RAM | W1 to W9; emmc E3, E4; TL5; POSIX tier 1; the loader half of F6; boot-firmware W3 |

Order: W0 first. W1, W2, W3, W4, W7, W8 and W9 are then worked on in parallel: their own files are disjoint and their
shared hunks are separate lines, merged one package at a time. W5 is merged after W4, W6 after W5, W10 after all of them; W11 waits for packages of other areas and blocks none. Files that
only the integrator commits: `dts/bindings/classes.json`, `include/kw/kw_config.h`, `subsys/fs/CMakeLists.txt`,
`subsys/CMakeLists.txt`, the placeholder SoC files, `boards/sim/board.dts`, the pinned generator outputs,
`tests/check-inventory.*` (no CHECK is removed; new ones are added by each package). `include/kw/kw_fs.h` and
`subsys/fs/kw_fs.c` are edited by W5 alone. `include/kw/kw_shell.h` and the component `shell` are not touched by this area.

Definition of done per package: its host suite passes in all its variants with 0 violations, the existing suites still
pass (1 / 2 / 4 / 16 cores, tickless) at the merge commit of the package, its headers compile alone (6.11),
`kwdtgen.py lint` and `kwcheck.py sources` are clean, the four Arm CPUs compile, the size numbers of section 7 are replaced
by `size.json` values.

## 10. Needs confirmation

Each with the default this design uses until the owner answers.

1. **Controller IPs** of UART, I2C, SPI, SPMI, timer and watchdog (vendor, version, register documents). Default: none
   assumed; class layers + model IPs only; real drivers are written against 3.x when the documents exist.
2. **Clock controller.** Are gates, dividers (value + 1, power of two, value) and muxes of at most 4 inputs at plain
   register fields enough, or does the chip need update bits, tables, fractional dividers, PLL sequences? Default: the
   generic description + the board hook; anything else is a SoC driver behind the same `{device, id}` references.
3. **Clocks when the firmware starts.** Does an earlier stage set oscillators, PLLs and dividers, or the firmware? Default:
   the firmware, always, when its board has the clock hook; without the hook it runs on what it finds (R-BT-1; INT-10).
4. **NOR part.** (nor-user) Which part of which maker is fitted on each board (table of `nor-user.md` 6; the exact part where the id is shared), and whether CS# has a pull-up. Limits, dummy clocks and opcodes come from the table.
5. **"No chip" rule.** An invalid ID together with a status of 0xFF is taken as "no flash fitted" without waiting; with
   any other status the ID is read once more, after the busy wait when the status shows WIP [A]. Confirm that the fitted
   part cannot show status 0xFF while it is busy.
6. **SPI chip select.** Does the controller hold chip select across the buffers of one transfer (also when its FIFO runs
   empty)? Default: yes. If not, a GPIO chip select is needed and with it a GPIO class this plan does not contain.
7. **I2C.** Bus speeds, longest clock stretch of the fitted targets (default allowance 100 ms per message), whether the
   product needs target (slave) mode and on which address (default: compiled out), whether 10-bit addresses occur
   (default: no).
8. **SPMI.** v1.0 or v2.0 slaves (default: v2.0, ACK checked; `kw,spmi-v1` per slave), bus clock, behaviour of an 8-bit
   burst past 0xFF (default: never sent), whether a slave initiates traffic (default: no receive path). Assumed from the
   research notes and not verified [A]: (a) every write and command frame carries the ACK bit, also the 5-bit register
   write (0x40), the register-0 write and reset / sleep / shutdown / wakeup; if one of them does not, every such call to a
   v2.0 slave returns `KW_EIO` and the consumer has to pass `KW_SPMI_SID_NOACK` for it; (b) the register address advances
   by one per byte of a burst; (c) the 8-bit and the 16-bit commands address one register space, so `kw_spmi_read()` /
   `_write()` may change the command at 0x100; (d) a group write that no member hears looks like success (`KW_OK`): the
   reversed bit cannot tell "all accepted" from "nobody there".
9. **Console.** 115200 8N1 without flow control (default); receive ring 0 by default: a product that uploads modules over
   the console needs `KW_CFG_SERIAL_RX_RING` >= 64 and an interrupt-capable driver.
10. **Shared counter.** Is there a SoC timer all cores see, with an alarm, usable for tickless mode on Arm, and is its rate
    a multiple of the tick rate? Does every CPU variant have SysTick? Defaults: no tickless on Arm; SysTick present.
11. **Watchdog.** Can it be stopped, range and step of the time-out, its clock, where the reset cause is recorded,
    and does it already run when the firmware starts? Defaults: the driver copes with both; time-out from `timeout-sec`
    (10 s when absent); feeding by the application.
12. **Suspend.** Which devices stay on (`kw,always-on`): console, watchdog, system timer? Default: none marked; a
    non-stoppable watchdog refuses suspend. Does the chip lose the registers of the clock controller and of the peripherals
    in its sleep state? Default: every device resume reprograms its own registers; `kw_pm_suspend()` itself never loses the clock tree, and code that enters a deeper state calls the clock hook after the wake-up (4.14; INT-10).
13. Settled (11:24): no `/dev` nodes. Settled (13:25, N4): serial writes of two threads longer than 16 bytes may mix; the comment of `kw_serial_write()` (3.3) says so.
14. **RAM disk.** Needed in a product? Default: test and sample device only, 8 KiB.
15. **Reset state of a NOR left in a special mode** by the previous run (4-byte mode, continuous read): this design never
    enters such a mode; is the flash reset together with the chip? Default: yes.
16. **Handler stack with a system timer** (R-AL-4, 4.11). The demand of 640 B is an estimate until the emulator measurement
    of 6.9 exists.
17. **Fault output on several cores.** While one core prints a fault dump the others keep running and may print through
    the polled path; their bytes can appear between the characters of the dump (4.3). Should the other cores be stopped
    during a dump (kernel, AL)? Default: no.
