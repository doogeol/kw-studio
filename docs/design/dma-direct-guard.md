# DMA direct guard: no DMA transfer reaches a storage controller past the class core; who may start or stop an SPI device

Kairos Works (kw). Design note for kw-rtos, written 2026-12-26 against `the kw-rtos tree`. No source was
edited. It extends `storage-guards.md` (M3), `spi-guard.md` and `emmc-cmd-guard.md`; their words (layer, trip, latch,
`KW_GUARD_CHECK`, mutant, door, pass, row) are used unchanged.

Decision of the owner: (1) a call of a DMA driver's functions (`((struct kw_dma_ops *)dma->api)->start()`, or any other
entry that skips the checks of `kw_dma_start()`) must not be able to write the registers of an eMMC host or of an SPI
controller that carries a flash; two or three layers. (2) `dev->drv->probe/resume/suspend/remove` of SPI controllers
and of `spi_nor`: confirm, and close what is open.

Tags: [V] read in the source, [P] measured on a stand-alone probe (`work/tmp-dma-direct-guard/probe.c`, `probe2.c`:
arm-none-eabi-gcc 13.3, `-Os`, Cortex-M3; cycles counted by hand from the disassembly: load and store 2, taken branch
3, other 1), [E] estimate, [A] assumption to confirm. Nothing of the tree was compiled or run for this note.

---

**Decisions on section 11 (2026-12-26).** Point 1: a loadable DMA controller driver stays refused on a board with a closed block;
boards without storage keep it and its test. Point 2: the latch for all storage stays. Point 5: `kw_dma_start()` does not judge the
device side outside the closed blocks, and this is documented as a rule for the consumer (a constant of the devicetree): the
register of a peripheral never advances, so a wrong one changes at most `width` bytes at one address, and the storage blocks are
closed. An allow list is work for later. Measured, against section 7: a flash data phase through the door costs about 450 cycles a channel, not 210.

**After verification (2026-12-26, step `dma-direct-guard-fix`).** Four ways through were found and closed. (1) `stop()` and `left()`
with a number that no channel has reach the registers of the block beside the controller; the design called them "never an
address". `KW_DMA_SLOT()` is their first statement now, against a constant. (2) The caller's `struct kw_dma_xfer` changed while
`kw_dma_start()` ran: the class core works on a copy in an image with a closed block; without one it still reads the structure
again, so it must not change until the call returns. (3) `kw_dma_stop()`, `kw_dma_release()` and a timed-out `kw_dma_wait()` of a
stranger cut a running data phase of a flash, and the flash driver took it for done: `KW_EPERM` now, unless the caller holds the
bus. (4) A forged pass of the door: `KW_DMA_ISSUE()` asks for the bus as well. Not closed, a limit of section 9: `lli_bus` and
`prog_bus` in the RAM of the drivers. The code and `doc/drivers.md` are right where this note differs.

---

## 1. Found on the tree [V]

### 1.1 Every entry that makes a DMA controller use an address

The only checks are in `kw_dma_start()` (`drivers/dma/dma_core.c`): arguments, M3 for the memory side, and the device
side against `kw_dt_mmc_reg()`, the blocks of class-mmc nodes only. The device side is not looked at otherwise.

| # | Entry | Today | Closed by |
|---|---|---|---|
| D1 | `kw_dma_start()`, public, export group `dma`. A claimed channel has no owner: anybody may start one that the SPI driver claimed | a register of an SPI controller with a flash, or of the DMA controller itself (a transfer that programs another channel), is started | C |
| D2 | `KW_API(dev, struct kw_dma_ops)->start`, `dev->api`: built-in code or a module; both structures are in the public `kw/drivers/dma.h` | no M3, no closed block, no lock, no slot state: any `src`, `dst`, `len`, also memory-to-memory onto a register, also a range that wraps | I; B for sources of the tree |
| D3 | the tables by name: `pl080_api`, `pl330_api`, `dma250_api`, `kw_drv_<driver>` (not static: the generated device object points at them) | same | B (objects), I |
| D4 | software that continues a transfer: `dma250_isr()` starts the next command of a long transfer with `d->left[chan]` from RAM (the addresses stay in the hardware); `pl330_isr()` starts the program of a ring again, with its address operands in `d->prog[chan]` in RAM. Reached by interrupt, `kw_dma_poll()`, `dev->drv->isr()` | no check: one changed word lengthens (DMA-250) or redirects (DMA-330) the transfer | R |
| D5 | list items of a PL080 (`d->lli[]` in RAM): the controller fetches them itself in a chain or ring. DMA-250: command links are not used (`LINKADDR` is written 0 at every start), a ring reloads from registers; its context memory (`cfg->ctx_base`) is RAM that the hardware reads | no software step in between | judged when `start()` builds them; afterwards section 9 |
| D6 | a DMA controller driver that is a loadable module (`kw_dma_driver_register()`, group `dma_drv`) | its `start()` is module code: no firmware check can sit in it | G1 |
| D7 | `kw_spi_dma_begin()` (`kw/drivers/spi_dma.h`, not exported): the only caller of `kw_dma_start()` in the firmware. Linkable by built-in code with a `struct kw_spi_dma` of its own | ends in D1 | door; B |
| D8 | `kw_dma_stop()`, `->stop`, `->left`, `kw_dma_release()`, `kw_dma_purge()`, `kw_dma_complete()`, `kw_dma_request()` | write registers of the DMA controller only, never an address; a transfer that is cut ends with an error at its consumer | nothing to close |
| D9 | `<driver>_hw_init()` by name, `dev->drv->probe/resume/suspend/remove` of a DMA controller | halts every channel; no address is written | section 5.3 |

There is no memcpy helper, no queue of transfers, no list API for consumers, no shell or POSIX entry [V: the callers of
`kw_dma_start()`]. The internal DMA of an eMMC host is not this class: it is behind `kw_mmc_pass()` and `MMC_M3`.

### 1.2 Part (2): open on the tree

No life-cycle function of `xspi.c`, `xqspi.c` or `spi_nor.c` asks who calls. Through `dev->drv`, on a device in use,
with `KW_OK` and no trip:

- `xspi_probe()` / `xqspi_probe()`: `kw_spi_bus_init()` makes the bus lock anew under the thread that holds it;
  `*_resume()` writes `CTRL = 0`: the chip select falls in the middle of a command of the flash, and the clock is
  enabled a second time; with DMA the second `kw_spi_dma_init()` gets `KW_EBUSY`, and the controller is switched off
  under a device that stays "ready". `kw_spi_bus_init()` alone does the first of these, and it is public and exported
  (group `spi_drv`).
- `*_suspend()` / `*_remove()`: wait for the lock, then controller and clock off, the device still "ready": every flash
  call fails until the system is suspended and resumed, or reset.
- `spi_nor_hw_init()` (probe and resume; not static): `nor_renew()` sends RSTEN/RST to a chip that may be erasing or
  programming; `nor_known()` and `nor_protect()` write status registers; the driver closes its record of an erase in
  progress with `KW_EIO` and forgets an opened security register; `d->top` is sealed to `SPI_NOR_MAX_SIZE` until the
  size is read again. `spi_nor_suspend()` and `spi_nor_remove()` only wait and take the bus for a moment: harmless.

`steps/spi-guard.json` does not close this; `steps/emmc-cmd-guard-fix.json` names it as open. A step `spi-guard-fix`
exists only as a work copy (`work/tmp-spi-guard-fix/w3`, no file in `steps/`, not in the tree at the time of
writing): it has `KW_SPI_LIFE()` / `kw_spi_life()` in the four functions of both controllers and in
`kw_spi_bus_init()`, and `KW_SPI_HELD()` in every operation. It does not touch `spi_nor.c`. Section 5 takes its names
and adds the rest.

---

## 2. The closed register blocks: fixed by the build

A **closed block** is `reg` (every entry) of:

1. every node of class `mmc`, enabled or disabled (as `kw_dt_mmc_reg()` today);
2. every SPI controller node, enabled or disabled, with a child of class `flash`, enabled or disabled;
3. every node of class `dma`, enabled or disabled: a transfer into a channel register programs a second transfer.

The set is empty, and nothing of this note is compiled, unless the image has an enabled node of class `dma` **and** a
block of kind 1 or 2. Adjacent blocks are merged (`soc/kwref_arm/soc.dtsi` with a flash on `spi0`: `spi0`, `emmc_dw`,
`emmc_sdhci` and `dma0`, 0x40004000 to 0x40007FFF, are one row). Nothing registers at run time.

A **grant** is the one exception: the data register of an SPI controller of kind 2 for the channels that its own
`dmas` name. Row: `(owner = the controller, dma, chan, dir, reg)`. `reg` comes from a new key of the binding,
`"dma-data": {"<dma-names entry>": <offset in reg 0>}` (`xspi`: rx and tx 0x08, `xqspi`: rx-tx 0x14). An eMMC host
and a DMA controller have no grant.

| Copy | Where | Reader |
|---|---|---|
| C1 immediates | `devicetree_generated.h`: `KW_DT_DMA_CLOSED` (rows), `static inline int kw_dt_dma_closed(uint32_t first, uint32_t last)`, a compare chain; replaces `kw_dt_mmc_reg()` | entry, `kw_dma_start()` |
| C2 immediates | `kw/dtcfg/<driver>.h` of every class-dma driver: `<DRV>_ANY_CLOSED` 0/1, `<DRV>_CLOSED_LO`, `_HI` (lowest and highest closed address); 0 in a loadable build | hot half of the issue check, in the driver |
| C3 tables | `devicetree_generated.c`: `kw_dma_closed[] = { base, size }`, `kw_dma_grants[] = { owner, dma, reg, chan, dir }`; the same in `devicetree_generated.json` | cold half of the issue check and the door, `dma_core.c` |

All are constants of the image (limit as in `spi-guard.md` section 2: code RAM). Generator refusals, each with a
message in `tests/tools/kwdt_messages.txt`:

| # | Case | Result |
|---|---|---|
| G1 | the driver of a class-dma node is a loadable module and the set is not empty | error: the issue check is firmware code (open point 1) |
| G2 | an SPI controller of kind 2 has `dmas` and its binding no `"dma-data"` entry for each of them, or an offset outside `reg` 0 | error |
| G3 | a closed block overlaps a `memory` node | error [A: "register ranges overlap" may already cover it] |

`devicetree_report.txt` gets a block "register blocks closed to DMA" with each row, its nodes and its grants.

---

## 3. The layers

| Layer | When | Where | Looks at | Refusal |
|---|---|---|---|---|
| **B build** | build | generator (G1 to G3), `kwcheck.py`, `kwlint.py`, export table | names, sources, undefined symbols of every object | the build fails; a module does not load |
| **C entry** | every `kw_dma_start()` | `dma_core.c`, with the M3 look, before the lock | the device side that the caller named, against C1 | `KW_EGUARD`, trip, nothing touched |
| **D door** | a start by an SPI controller driver | `dma_core.c`, `kw_dma_start_owner()` | the grant row of the owner: controller, channel, direction, exact register; the caller holds that bus | `KW_EPERM`; `KW_EGUARD`, trip |
| **I issue** | every `start()` of a controller driver | the driver, first statement | (a) the pass: the call came through the class core; (b) both addresses and their spans as the driver will write them, against C2 and C3 | `KW_EGUARD`, trip, nothing touched |
| **R reissue** | before software continues or repeats a transfer (D4) | the driver's handler | the addresses that the hardware or the program holds now, against C2 and C3 | channel stopped, `done(KW_EIO)`, trip |

What stops what:

| Call | Layers |
|---|---|
| `kw_dma_start()` with a closed device side (application, module) | C, then I(b) with another copy |
| `->start()` or a table by name, any address | B (sources and objects of the tree), I(a) |
| the same with a closed address, from a module that follows `dev->api` (B does not see it) | I(a) and I(b): two run-time layers that share no word |
| the SPI driver's data phase | D, I(a) in its owner form, I(b) against the grant |

Independent because: C judges what the caller said and never runs for D2/D3; I(a) knows nothing of addresses and
holds when the tables are wrong; I(b) knows nothing of the caller, uses other copies than C, and holds when the pass
is forged or a slot is corrupt; B is about names and holds when RAM is corrupt.

---

## 4. The checks, exactly

**C.** `dma_is_mmc()` becomes `dma_is_closed()`: for a peripheral transfer, `kw_dt_dma_closed(reg, reg + width - 1)`.
Its own layer name, `KW_GUARD_CHECK(DMA_ENTRY, ...)`, so that it has its own mutant. No exception here: the public call
never reaches a closed block, also not the SPI data register.

**The pass.** `struct kw_dma_ctlr` has three bytes of padding behind `marks` [V]; two become `uint16_t pass`: no
RAM, no change of size or offsets. Open is `(((uintptr_t)x >> 2 ^ chan << 11) & 0x3FFEu) | 1u` (never 0), plus bit 15
when the start came through the door. `kw_dma_start()` writes it under the lock of the controller, directly before
`DMA_OP(dev, start)`, and writes 0 on every return. The lock masks interrupts, so no thread identity is needed and a
start from a handler works as today; a caller on another core would have to bring the same `x` and channel.

**I.** In `kw/drivers/dma.h`, "for the drivers of controllers":

```c
/* The FIRST statement of start(): before a register, a list item or a byte of a program is written.
 *   any     <DRV>_ANY_CLOSED of kw/dtcfg/<drv>.h
 *   lo, hi  <DRV>_CLOSED_LO, <DRV>_CLOSED_HI
 * KW_OK; KW_EGUARD: the call did not come through kw_dma_start(), or a byte that the transfer would read or
 * write lies in a register block that is closed to DMA: a trip (kw/guard.h). The driver returns it and has
 * touched nothing. Costs nothing with any == 0. A loadable driver has no check: the generator refuses it in
 * an image with a closed block. */
#define KW_DMA_ISSUE(any, dev, chan, x, lo, hi)
/* Before a handler starts the next command, or the next round, of a transfer that runs. y: src and dst as the
 * hardware or the program holds them now, len: the bytes of the piece, dir and flags of the transfer.
 * KW_EGUARD: the driver stops the channel and reports KW_EIO with kw_dma_complete(). */
#define KW_DMA_REISSUE(any, dev, chan, y, lo, hi)
```

Hot half, inline in the driver [P: `probe.c`]: `c->pass == open(chan, x)`, then `c->pass = 0`, then for `src` and for
`dst`: `a <= hi && (a >= lo || lo - a < x->len)`. Both false: `KW_OK`. The window test is conservative (it takes
`len` also for a side that does not advance); anything inside it goes to the cold half. Cold half, `dma_core.c`, no
export line: `kw_dma_issue_cold(dev, chan, x, again)`: a pass that is neither open nor owner-open is
`kw_guard_trip(KW_GUARD_SITE_DMA_PASS, dev, chan)`; then per side the exact span (`width` for a device side or a
fixed memory side, else `len`), `len == 0` or a wrap: trip; a span that meets a row of `kw_dma_closed[]`: trip, unless
the start is owner-open, the side is the device side, and `(dev, chan, dir, address)` is a row of `kw_dma_grants[]`.
The memory side is never granted. `KW_GUARD_CHECK(DMA_PASS, ...)` and `KW_GUARD_CHECK(DMA_ISSUE, ...)`.

It sits in `start()` because that is the one function in which D1, D2, D3 and D7 all end, and the last code before an
address leaves for a register, a list item or a program: nothing earlier sees a direct call, nothing later exists in
software. The hot half is inline and has no call, the constants are immediates, and with `any == 0` the macro is
`KW_OK`, the pass is not written, and `dma_core.c` has none of the cold code.

Sites: `pl080_start()`, `pl330_start()`, `dma250_start()`, `tests/drivers/dma/simdma.c` and the bench controllers,
`scripts/kwcli/templates/driver/dma.c.in`.

**R.** `again = 1`: no pass; "owner" is the bit `KW_DMA_F_OWNER 0x80` that `kw_dma_start_owner()` leaves in
`kw_dma_chan.flags` (refused in `x->flags` as an unknown flag). The bit alone opens nothing: the grant row must match.
- `dma250_isr()`, before `dma250_command()`: `y` from `CH_SRCADDR`, `CH_DESADDR`, `CH_XADDRINC`, `CH_CTRL` read back,
  `len` = the next command. Once per 65,280 units.
- `pl330_isr()`, before `pl330_go()` of a ring: `y` from the operands at `PL330_PROG_SAR_IMM` and `_DAR_IMM` and the
  recorded end. Once per round.
- PL080: no software step exists (D5).
R is about closed blocks. That a continued transfer stays inside the buffer it was given is M3 and is not changed.

**D.**

```c
/* drivers/dma/dma_owner.h. Not under include/, no export line. For drivers/spi/spi_dma.c.
 * kw_dma_start() for the data phase of SPI controller `owner`. If the devicetree gives `owner` no grant, it IS
 * kw_dma_start(). Else the caller holds the bus of `owner`, and the transfer is exactly a row of the grant:
 * this controller, this channel, this direction, the data register as device side.
 *   KW_EPERM   the caller does not hold the bus of owner (a handler never does): nothing touched, no trip
 *   KW_EGUARD  not a row of the grant: a trip (kw/guard.h), nothing touched
 *   else       as kw_dma_start(). Thread. */
int kw_dma_start_owner(const struct kw_device *owner, const struct kw_device *dev, uint32_t chan,
                       const struct kw_dma_xfer *x);
```

`KW_GUARD_CHECK(DMA_OWNER, ...)`. The bus question is `spi_is_mine()` of `spi_core.c` (what `KW_SPI_HELD()` of
`spi-guard-fix` asks, too), offered to `dma_core.c` by a function declared in `drivers/spi/spi_owner.h`.
`kw_spi_dma_init()` gets the controller as a new argument and keeps it in
`struct kw_spi_dma`; `kw_spi_dma_begin()` calls the door. A refusal by the door does not give DMA up: the piece goes
by the CPU loop, else a stranger's call would cost the bus its DMA until the next start.

**B.**
- Export table: no line for `kw_dma_start_owner`, `kw_dma_issue_cold`, `kw_spi_flash_life`, `kw_dma_life`.
- `kwcheck.py`, rule `dma-direct`: `KW_API(..., struct kw_dma_ops)` only in `dma_core.c`; `dma_owner.h` and
  `kw_dma_start_owner` only in `drivers/dma/`, `drivers/spi/spi_dma.c` and `tests/`; every function named as `.start`
  of a `struct kw_dma_ops` has `KW_DMA_ISSUE(` before anything else; `->drv->` followed by `probe`, `resume`,
  `suspend` or `remove` only in `drivers/core/` and `tests/`. No source rule can find a reload path: R is held by
  T7 and by the text of the template and of `doc/drivers.md`.
- `kwlint.py`: `DOORS` gets `kw_dma_start_owner` and `kw_spi_dma_begin`, `_end`, `_init`, `_exit` (class `spi`),
  `kw_dma_issue_cold` (class `dma`), `kw_spi_flash_life` (class `flash`). New finding "driver tables": an undefined
  reference to `kw_drv_<driver>`, `<driver>_api` or `<driver>_hw_init` of a built-in driver of class `dma`, `spi` or
  `flash` from an object that does not define `kw_devices` and is not the driver's own [A: no other user; the
  implementer confirms on every image]. This sees a prototype written by hand.

---

## 5. Life cycle (part 2)

As `kw_mmc_life()`: the state of a device has one writer, the driver core, which sets `KW_DEV_STARTING` before
`probe()` and `resume()` and `KW_DEV_STOPPING` before `suspend()` and `remove()` [V: `kw_device.c`]. Each check also
asks that the device is one of the image, so that a copy of the device object with a state of its own is refused.

### 5.1 SPI controllers

`KW_SPI_LIFE(any, dev, flash_cs, what)` and `kw_spi_life()` exactly as the work copy of `spi-guard-fix` has them:
first statement of `probe()` and `resume()` (`KW_SPI_LIFE_START`), `suspend()` and `remove()` (`KW_SPI_LIFE_STOP`;
a start state passes, too: `remove()` behind a refused line); `kw_spi_bus_init()` asks the same by itself; a bus
without a flash has no check. If that step is not merged when this note is implemented, the implementer of this note
makes it, with these names, in `xspi.c`, `xqspi.c`, the template and the test kinds `spiplain` and `spimemonly`.

### 5.2 The flash driver (new)

```c
/* drivers/spi/spi_owner.h, spi_core.c, no export line. The FIRST statement of probe() and resume() of a flash
 * driver on SPI (KW_SPI_LIFE_START), before the bus is taken, and of suspend() and remove() (KW_SPI_LIFE_STOP).
 * KW_OK: the driver core starts or stops this device now. KW_EGUARD: `flash` has no row of kw_spi_flash_cs[], or
 * somebody called by dev->drv: a trip (kw/guard.h); the driver returns it and has sent nothing and changed
 * nothing of its data. Any context. */
int kw_spi_flash_life(const struct kw_device *flash, uint32_t what);
```

`KW_GUARD_CHECK(SPI_LIFE, ...)`. In `spi_nor_hw_init()`, `spi_nor_suspend()`, `spi_nor_remove()` and
`templates/driver/flash.c.in`. `spi_nor_hw_init` becomes static if no test needs the name [A]. `kwcheck.py`, rule
`driver-life`: the four functions named in the `struct kw_driver` of a source of a class-spi binding begin with
`KW_SPI_LIFE(`, those of a class-flash binding with `"on-bus": "spi"` with `kw_spi_flash_life(`.

### 5.3 DMA controllers (not asked for; the same entry, smaller harm)

`KW_DMA_LIFE(any, dev, what)` / `kw_dma_life()` in `dma_core.c`, same shape, compiled with `<DRV>_ANY_CLOSED`: first
statement of `<driver>_hw_init()`, `suspend()` and `remove()`. Without it a stranger can end the data phase of a flash
early; its driver reports the error, no address goes wrong. Recommended, 3 lines a driver.

Not covered: `kw_dev_init()`, `kw_pm_suspend()`, `kw_pm_resume()` are the public way to start and stop devices and
stay so. Other storage drivers (`ramdev`) have a `probe()` that the same call reaches; not looked at here.

---

## 6. Result codes, trip, latch

- C: `KW_EGUARD` by `kw_guard_trip(KW_GUARD_SITE_DMA /* 9 */, address, bytes)`, as for an eMMC host today.
- D: `KW_EPERM` without a trip (the caller does not hold the bus: a mistake, as in `kw_spi_mem_owner()`); a transfer
  that is no row: `KW_EGUARD`, site 9.
- I(a): `KW_EGUARD` by `kw_guard_trip(KW_GUARD_SITE_DMA_PASS /* 14, new */, address of the struct kw_device of the
  controller, channel)`. I(b) and R: site 9, address and bytes of the side that was refused.
- Life: `KW_EGUARD`, site 11 (`KW_GUARD_SITE_SPI_CS`) with count 0x102 or 0x103 and the device as start, as
  `spi-guard-fix`; DMA controllers: site 14 with the same counts.
- As every trip: recorded, counted, and with `KW_CFG_STORAGE_GUARD_LATCH` every write and erase of all storage is
  refused until reset; reads go on. A refused start has touched no register, the slot stays idle, `done()` is not
  called. A refused reissue ends the transfer with `KW_EIO`.
- New layers in `kw/guard.h`: `KW_GUARD_DMA_ENTRY`, `KW_GUARD_DMA_OWNER`, `KW_GUARD_DMA_PASS`, `KW_GUARD_DMA_ISSUE`,
  `KW_GUARD_DMA_LIFE`; `KW_GUARD_SPI_LIFE` comes with `spi-guard-fix` (44 layers in the tree, 46 with that step, 51
  then; the mask has 64 bits). No new result code, no option. `cmake/kw_image.cmake` adds component `guard` when
  `KW_DT_DMA_CLOSED > 0` (such an image has storage code, so it has it already [A]).

---

## 7. Cost on Cortex-M3

| Image | Code | Constants | RAM | Cycles per `kw_dma_start()` |
|---|---|---|---|---|
| no eMMC host and no flash on SPI, or no DMA controller | 0 | 0 | 0 | 0 |
| a DMA controller and a closed block | hot half 110 a driver, cold half 260, pass in `kw_dma_start()` 34, C about 12 more than today [P]; door about 120 [E] | 8 a closed row, 16 a grant | 0 | 47 in the driver + 13 in the class core = **60** [P]; C: 5 for each row after the first |
| + life: `kw_spi_life` (with `spi-guard-fix`), `kw_spi_flash_life`, `kw_dma_life` | about 76 each, 20 a checked function [P] | | 0 | none on a transfer |

`kw_dma_start` of 64 bytes is 1,087 cycles on a Cortex-M3 [V: `doc/generated/paths.md`]: 60 are 5.5 %. A device above
the highest closed address costs 9 less. A start through the door (a data phase of a flash by DMA, at least
`kw,dma-min` bytes on the wire) takes the cold half: about 150 more [E]. No new lock, wait or jump through a pointer.
Stack: none on the hot path; the cold half is one frame below `start()`.

Where the cycles can still go down, if `emu.paths` shows more: a pass without `x` (10 less, and the pass then says
only "the core is in a start of this channel"); the hot half as one function in `dma_core.c` saves 100 bytes for each
further driver and costs about 25 cycles [P: `probe2.c`].

`tests/tools/test_zero_cost.py` holds the first row; `budgets.tsv`, `paths.md` and `doc/SIZES.md` replace [P] and [E].

---

## 8. Tests

Host, simulated bus. Judge that does not know the guard: the bus master of the DMA models (`pl080_model`,
`pl330_model`, `dma250_model`, `simdma_model`) gets `dma_model_closed(base, size)`: every access of the master inside
is a `kw_sim_violation()`; `dma_bench_accesses() == 0` says that a refusal touched no register of the controller. For
the grant the SPI models count every write by a bus master that is not to their data register. For the life checks:
the clock model (enable count), the SPI models (a write of the control register while a chip select is asserted) and
`nor_chip_model` (RSTEN or RST while the chip is busy). Matrix: PL080, DMA-330, DMA-250, the synthetic controller.

| # | Test | Fails when this is removed |
|---|---|---|
| T1 | `kw_dma_start()` with the device side in each closed block (eMMC host, disabled twin, SPI controller with a flash and its data register, the DMA controller itself), both directions, widths 1 to 8: `KW_EGUARD`, site 9, model quiet | mutant `DMA_ENTRY`: still `KW_EGUARD`, now counted in `seen[DMA_ISSUE]`; with `DMA_ISSUE` too: violation (proves that the judge sees) |
| T2 | `KW_API(dev, struct kw_dma_ops)->start()` and `<driver>_api.start` on every driver: (a) RAM to RAM: `KW_EGUARD`, site 14; (b) a closed destination, peripheral and memory-to-memory; (c) a range that begins below a closed block and runs into it; (d) a range that wraps; (e) `len` 0; (f) a copy of the device object with data of its own, all zero: `KW_EGUARD`, site 14 | mutant `DMA_PASS`: (a) is `KW_OK`, (b) to (e) stay `KW_EGUARD` by `DMA_ISSUE`. Mutant `DMA_ISSUE` alone: all stay refused by the pass. Both: violation |
| T3 | the pass is closed after every return of `kw_dma_start()` (success, `KW_EINVAL` and `KW_EBUSY` of the driver, `KW_ENOMEM`): a direct call right behind is `KW_EGUARD` | source mutant: the closing line |
| T4 | a start stalls inside the driver (hook of the model); another thread calls `->start()` with its own `x`: `KW_EGUARD`, and the first start still ends `KW_OK` | source mutant: a pass that is a constant; a pass that is cleared on a mismatch |
| T5 | all SPI and flash suites that use DMA (both SPI controllers, three DMA controllers, two chips on one bus) run with `trips == 0` and no refusal counted in the new layers | a grant row or the door is wrong; a false trip |
| T6 | the door: without the bus: `KW_EPERM`, no trip; the control register instead of the data register, another channel, another controller, the rx channel with memory-to-device: `KW_EGUARD`; an owner without a grant and a closed device side: `KW_EGUARD` by C | mutant `DMA_OWNER`: stopped by `DMA_ISSUE`; with both: the SPI model sees the write |
| T7 | reissue. DMA-250: `d->left[chan]` changed between two commands so that the next one reaches a closed block: `done(KW_EIO)`, trip, model quiet. DMA-330: the DAR operand of a ring changed between two rounds: the same | the `KW_DMA_REISSUE` line of that driver: violation |
| T8 | limit, stated as a test: a list item of a PL080 changed while its chain runs reaches the closed block. The test expects the violation and names section 9 | nothing: it fails when somebody claims the limit is gone |
| T9 | life: `dev->drv->probe`, `resume`, `suspend`, `remove` of `xspi`, `xqspi`, both test kinds and `spi_nor`, on an idle device, under a transfer that stalls in its data phase, under an erase, and with a copy of the device object whose state says "starting"; `kw_spi_bus_init()` alone: `KW_EGUARD`, site 11, 0x102 / 0x103; no register, no clock, lock and `d->top` unchanged, no reset at the chip model, the stalled transfer ends byte-exact | mutant `SPI_LIFE`: RST at a busy chip, or the control register under an asserted line. The same shape for `DMA_LIFE` |
| T10 | the driver core still starts and stops: `kw_dev_init()`, `kw_pm_suspend()` / `kw_pm_resume()`, `remove()` behind a refused line, the unregister of a module: existing suites, `trips == 0` | a life check that refuses the core |
| T11 | generator: G1 to G3 refuse their tree; a property test builds random trees and compares C1, C2, C3, the grants and the report from the JSON | a refusal or a copy left out |
| T12 | `test_kwcheck.py`: a `start()` without `KW_DMA_ISSUE` or with a statement before it, `KW_API(..., struct kw_dma_ops)` in an application, `dev->drv->probe(` outside the core, a `spi_nor` life function without its check; `test_kwlint.py`: planted objects with an undefined `pl080_api`, `kw_drv_xspi`, `spi_nor_hw_init`, `kw_dma_start_owner`, `kw_spi_dma_begin`; `test_build_exports.py` / `test_build_modules.py`: no new name in the table with `EXPORTS ALL`, a module that imports one gets `KW_ENOSYM` | each rule removed: its plant passes |
| T13 | `test_zero_cost.py`: an image without a closed block has none of the new symbols, and `dma_core`, each DMA driver, `spi_core`, `xspi` and `spi_nor` have their recorded size | a compile switch |
| T14 | Cortex-M3 (`emu_m3`, QEMU), once: T1, T2 (a) and (b), one `kw_flash_read()` by DMA through the door, T9 for `probe`; the same source as a built-in application and as a loaded module that follows `dev->api`; `emu.paths`: `kw_dma_start` 64 B with a closed block | 32-bit arithmetic of window and pass; the claim about modules |

`tests/drivers/dma/test_dma_mmc.c` becomes T1. Tests that call `->start()` of a controller on purpose
(`test_pl080.c`, `test_pl330.c`, `test_dma250.c`, the benches) go through `kw_dma_start()` or open the pass with a
host-only helper, as `kw_mmc_door_plain`. `test_dma_module.c` (a loadable DMA driver) keeps its image, which has no
closed block, and gets the generator test of G1.

---

## 9. What software cannot stop without an MPU

Code that is linked into the firmware or loaded as a module can still:

1. write the registers of the DMA controller with the CPU (a channel by hand; DBGINST and DBGCMD of a DMA-330; a
   command link of a DMA-250), or those of the storage controller itself;
2. change RAM that the DMA hardware reads by itself after the last check: list items of a PL080 during a chain or
   ring; the program of a DMA-330 between the check and the fetch (a ring reads its operands again every round); the
   context memory of a DMA-250. One word redirects a running transfer and the hardware asks nobody;
3. forge on purpose: the pass; the state byte of a device, then call `probe()` (the life checks, `kw_mmc_life()`
   included, rest on that one byte: open point 4); constants in the code RAM;
4. use a legal transfer as a wild write: `kw_dma_start()`, memory to memory, onto the RAM of a pass, of a cached
   control word or of a device state. M3 allows data RAM;
5. aim the device side at a register outside the closed blocks: the clock controller, the watchdog, another device.

An MPU of the CPU does not bound a bus master. What it gives: with modules and applications unprivileged, regions
that keep them from the registers of the DMA and storage controllers, from the RAM of point 2 and 3 and from the
code; then only kernel code reaches the entries of section 1, and points 1 to 4 are closed for unprivileged code.
Against privileged firmware code it gives nothing. Only a filter on the bus (a protection unit per master, or
peripherals that honour the privilege bit of the access) would bound the DMA master itself [A: none on this chip].

The guard stops every call of an API or of a driver function, by mistake or on purpose, every forged prototype of
the tree (at build), and the corruption of one word that software reads again. What the devices enforce themselves
stays: `kw,protect-at-start` and the protection bits of a flash, `KW_CFG_EMMC_BOOT_WP`.

---

## 10. What changes where (for the implementer; one package)

`scripts/kwdt/model.py`, `emit.py`, `binding.py` (closed set, grants, C1 to C3, `"dma-data"`, G1 to G3, report,
JSON); `dts/bindings/spi/xspi.json`, `xqspi.json` and the test bindings; `include/kw/drivers/dma.h` (`pass`,
`KW_DMA_F_OWNER`, the three macros, the text on `KW_EGUARD`); `drivers/dma/dma_core.c`, new `dma_owner.h`,
`pl080.c`, `pl330.c`, `dma250.c`; `drivers/spi/spi_dma.c`, `include/kw/drivers/spi_dma.h`, `spi_core.c`,
`spi_owner.h`, `xspi.c`, `xqspi.c` (the new argument of `kw_spi_dma_init()`); `drivers/flash/spi_nor.c`;
`include/kw/guard.h` (site 14, layers); `scripts/kwcheck.py`, `kwlint.py`, the templates `dma.c.in` and `flash.c.in`;
`tests/models/*dma*`, `nor_chip_model`, the SPI models; `tests/drivers/dma/*`, `tests/tools/*`; documents:
`doc/drivers.md` (how a DMA driver asks, reissue), `doc/drivers/mmc.md` (the sentence "소프트웨어가 막지 못하는 것" no
longer names the function table), `doc/spi-flash.md`, `doc/storage.md`, `doc/devicetree.md` (`"dma-data"`, the
report), `doc/generated/*`.

`guard.h`, `kwcheck.py`, `kwlint.py`, `model.py`, `kw_image.cmake`, `spi_core.c`, `spi.h`, `xspi.c`, `xqspi.c`,
`budgets.tsv` and `paths.md` are also changed by the unmerged `spi-guard-fix`: merge by patch, after it.

---

## 11. Open

1. **A DMA controller driver as a loadable module is refused in an image with a closed block (G1).** It is allowed
   and tested today (`test_dma_module.c`). Keeping it leaves C as the only run-time layer for that controller. Owner
   to confirm, as for G1 of the eMMC guard.
2. **A trip at I latches all storage writes**, also when a module called `->start()` on purpose with harmless
   addresses. As `spi-guard.md` open point 3.
3. **Every binding of an SPI controller with `dmas`** outside this tree needs `"dma-data"` once it carries a flash;
   `struct kw_dma_ctlr` gets a named member in its padding, so loadable DMA drivers are built again (export key).
4. **The life checks rest on one byte.** The driver core could record the thread of the sequence that runs (4 bytes
   of RAM) and `kw_mmc_life()`, `kw_spi_life()`, `kw_spi_flash_life()` ask for both. Also: while the core has a device
   in its `probe()`, a second caller of that `probe()` passes. Not designed here.
5. **Found, not asked for** [V]: `kw_dma_start()` does not judge the device side outside the closed blocks, so a
   peripheral transfer may name an address in RAM or in the load image as its "register" and write it past M3
   (`dma_memory()` looks at the memory side only). A generated chain over the `memory` nodes, in C, closes it; it
   belongs to every image with DMA, so it is outside the zero-cost rule of this note. Owner to decide.
6. **5.3 (life of DMA controllers)** is a recommendation; without it nothing of the owner's decision is open.
7. The general rule of `dma-ownership.md` (a channel reaches only the register block of the node that names it) would
   replace the closed set by an allow list and cost every image with DMA; not chosen because of the zero-cost rule.
8. Cost: 60 cycles a start is [P] by hand count. If `emu.paths` shows more than a few percent on SPI transfers by
   DMA, the candidates are the two savings of section 7, not a layer.
