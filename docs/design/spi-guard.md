# SPI guard: the chip select of a flash is closed to the bus API

Kairos Works (kw). Design note for kw-rtos, written 2026-12-26 against `the kw-rtos tree`. No source was
edited. It extends `storage-guards.md`, whose words (layer, trip, latch, `KW_GUARD_CHECK`, mutant) are used unchanged.

Decision of the owner: a bus call (`kw_spi_mem()`, `kw_spi_transfer()` and relatives) on a chip select that belongs to a
flash device **fails**. A flash is reached through its driver only; `kw_flash_cmd()` stays the way to send a vendor
command, with its checks. Two or three independent layers.

Tags: [V] read in the source, [P] measured on a stand-alone probe (the shapes below, arm-none-eabi-gcc 13.3, `-Os`,
Cortex-M3; cycles counted from its disassembly: load 2, other 1), [E] estimate, [A] assumption. Nothing of the tree was
compiled or run for this note.

---

**After verification (2026-12-26, step `spi-guard-fix`).** Attack programs found two ways past the layers below; two checks were
added. `KW_SPI_HELD()` in every operation of a controller: the calling thread holds the bus and is no handler. Without it a jump
by `dev->api` with a free chip select was overtaken by the flash driver, and its bytes went to the flash. `KW_SPI_LIFE()` in
`probe()`, `resume()`, `suspend()` and `remove()`: the driver core is starting or stopping this device now. Without it a call by
`dev->drv` let the chip select fall under a page program. The flash driver has the same question (`kw_spi_flash_life()`, step
`dma-direct-guard`). Decided on open points 1 to 3: the refusal of a loadable flash driver, the closed line of a disabled flash
node and the latch for all storage stay. Point 6 is closed by `emmc-cmd-guard.md`. The code and `doc/spi-flash.md` are right where
this note differs.

---

## 1. What is there today [V]

- `include/kw/drivers/spi.h`: six calls, all synchronous: `kw_spi_transfer`, `_transfer_held`, `kw_spi_mem`,
  `_mem_held`, `kw_spi_lock`, `kw_spi_unlock`; the inline `kw_spi_write_then_read`. No asynchronous call, no flag that
  keeps a chip select asserted between two calls, no GPIO chip select (the tree has no GPIO class).
- The chip select is `cfg->cs`, a byte the caller writes. `spi_core.c` checks arguments and the lock, nothing else. The
  header says so itself ("reach a flash chip past every check of its driver").
- `kw_spi_ctlr_transfer()` is an inline of the public header, and `dev->api` is readable: built-in code can jump into
  `xspi_transfer()` / `xspi_mem()` / `xqspi_mem()` without the class core.
- A controller keeps the chip-select number in a cached word (`d->ctrl`) and writes it again only when
  `kw_spi_cfg_is_new()` says so. The number that is asserted is the cached one, not `cfg->cs`.
- `spi_nor.c` sends every command through one function, `nor_raw()` -> `kw_spi_mem_held()`, with `d->spi.cs` copied
  from the devicetree into RAM at start.
- Loadable modules get the six calls (export group `spi`). `spi_dma.h` is not exported. There is no POSIX layer and no
  shell command that sends SPI data (`subsys/` has neither).
- The generator already refuses two enabled nodes on one chip select (`check_bus_addresses`) and two enabled nodes over
  one register block. A flash node whose driver is a loadable module is allowed when it has no partitions.

---

## 2. The closed set comes from the devicetree, at build time

A **row** is made for every node, enabled or `status = "disabled"`, whose binding has `"class": "flash"` and
`"on-bus": "spi"` and whose parent is an enabled SPI controller: `(bus, cs = reg[0], owner)`. `owner` is the device of
the node, or none when the node is disabled. Nothing registers at run time; there is no call that adds or removes a row.

The generator writes the same list three times, for three readers that share no storage:

| Copy | Where | Reader |
|---|---|---|
| C1 immediates | `devicetree_generated.h`: `static inline uint32_t kw_dt_spi_flash_cs(const struct kw_device *bus)`, a compare chain that returns the mask of closed lines (`bus == &kw_dev_spi0 ? 0x01u : 0u`); `KW_DT_SPI_FLASH_CS` = number of rows | entry, `spi_core.c` |
| C2 controller cfg | new binding field type `"flash-cs"` (one byte, bit n = line n), mandatory in every binding with `"bus": "spi"`; and `<DRV>_ANY_FLASH_CS` 0/1 in `kw/dtcfg/<drv>.h`, as `<DRV>_ANY_DMA` | issue, the controller driver |
| C3 table | `devicetree_generated.c`: `const struct kw_spi_flash_cs { const struct kw_device *owner, *bus; uint32_t cs; } kw_spi_flash_cs[KW_DT_SPI_FLASH_CS]` | the door of the owner (section 4) |

All three are constants of the image. The only RAM of the guard is the pass (section 4), whose closed state is every
value but one. A wild write can therefore close a line, never open one by clearing or setting a flag.
Limit, stated once: on this chip code and constants are loaded into RAM. "Constant" means that no code path writes it;
`kw_dma_map()` (M2) keeps bus masters out of it; only an MPU makes it true against a stray CPU write.

Generator refusals (L-build), each with a message in `tests/tools/kwdt_messages.txt`:

| # | Case | Result |
|---|---|---|
| G1 | a row whose `cs` is 8 or more, or not below `num-cs` of a controller that has the property (the generator does not compare the two today) | error |
| G2 | a disabled flash node and an enabled node of another kind on the same line | error: "delete the flash node (`/delete-node/`) if the chip is not fitted" |
| G3 | the driver of an enabled flash node on SPI is a loadable module (`--modules`) | error: only a built-in driver can pass the closed line |
| G4 | any row below a controller whose driver is a loadable module | error (enabled: exists; disabled: new): the issue check is firmware code |
| G5 | a binding with `"bus": "spi"` without exactly one `"flash-cs"` field | error in `binding.py` |
| G6 | a GPIO chip-select property on a controller that has a row | error until a GPIO class exists that can close the pin (section 5) |

`devicetree_report.txt` gets a block "chip selects closed to the bus API" with bus, line, owner or "no driver".

---

## 3. The layers

| Layer | When | Where | Looks at | Against | Refusal |
|---|---|---|---|---|---|
| **B build** | build | generator (G1-G6); `kwcheck.py`; `kwlint.py` over the objects; export table | the tree, the sources, the undefined symbols of every object | rules of section 2 and 4 | the build fails |
| **E entry** | every public call | `spi_core.c`, in the argument check, before the lock | `cfg->cs`, the word of the caller | C1 | `KW_EPERM`, nothing sent |
| **I issue** | every operation of a controller | the controller driver, behind its set-up, before the first register write that asserts a line or starts a command | the chip-select field of the word that goes to the hardware | C2, and the pass | `KW_EGUARD`, trip, nothing sent |

Independent because: other code (class core / each driver), other copy (C1 / C2), other subject (what the caller said /
what the register will hold). I does not know whether E ran: a call that never passed E (the ops table called directly,
a module that follows `dev->api`, a stale or corrupt cached chip select, E removed) is judged the same.

**E, exact.** `spi_is_bad()` and `spi_mem_is_bad()` take `bus` and return a result:
`KW_EINVAL` as today, then `KW_EPERM` if
`KW_GUARD_CHECK(SPI_ENTRY, (kw_dt_spi_flash_cs(bus) >> (cfg->cs & 7u) & 1u) == 0u)` fails. Used by all four entries,
so also by `kw_spi_write_then_read()` and with `KW_SPI_MEM_CHECK`. A `cs` above 7 whose low bits name a closed line is
refused, too: the error is on the closed side. With `KW_DT_SPI_FLASH_CS == 0` the test is not compiled.

**I, exact.** One line in each operation (`xspi_transfer`, `xspi_mem`, `xqspi_mem`; the template
`scripts/kwcli/templates/driver/spi.c.in`), after `<drv>_setup()` and before the first `CSON` / `CMD_GO`:

```c
/* kw/drivers/spi.h, for controller drivers. cs_out: the chip-select number as the hardware will take it, read from
 * the word that the driver writes, not from cfg. KW_OK; KW_EGUARD: the line belongs to a flash and the caller is not
 * its driver inside kw_spi_mem_owner(): a trip (kw/guard.h). The driver then returns it with every line released
 * and calls kw_spi_cfg_forget(). Compiled to KW_OK with any == 0 and in a loadable driver (G4). */
#define KW_SPI_ISSUE(any, dev, flash_cs, cs_out)   /* any: <DRV>_ANY_FLASH_CS */
/* Its cold half, spi_core.c, not exported: KW_OK if the pass of (bus, cs) is open for the calling thread, else
 * kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, cs). */
int kw_spi_pass(const struct kw_device *bus, uint32_t cs);
```

`r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, d->ctrl));` The whole condition sits
in one `KW_GUARD_CHECK(SPI_ISSUE, ...)`. `kw_spi_ctlr_transfer()` moves from the public header into `spi_core.c`.

---

## 4. How the flash driver passes: the door of the owner

```c
/* drivers/spi/spi_owner.h. Not under include/, no export line, declared nowhere else.
 * One memory command on the chip select that the devicetree gives to `owner`, a flash device. The caller holds the bus
 * (kw_spi_lock()). Bus and line are those of the generated row of `owner`, not what the caller has in RAM.
 *   KW_EPERM   owner has no row, or the caller does not hold that bus
 *   KW_EINVAL  as kw_spi_mem()
 *   KW_EGUARD  cfg->cs is not the line of the row: the copy of the driver is corrupt; a trip
 *   else       the result of the controller. Thread or boot. */
int kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
```

Inside, in this order: find the row of `owner` in C3; argument check; `spi_is_mine(row->bus)`;
`KW_GUARD_CHECK(SPI_OWNER, cfg->cs == row->cs)`; open the pass; `spi_mem_run(row->bus, cfg, op)`; close the pass on
every return.

**The pass**: `static uint32_t spi_pass[KW_DT_SPI_FLASH_CS]` in `spi_core.c`, one word per row. Open is exactly
`(uint32_t)(uintptr_t)kw_thread_self() ^ (0x4B570001u ^ row << 8)` (bit 0 set, so never 0, also before the scheduler
starts); anything else is closed. `kw_spi_pass()` compares with the same expression for the thread that is calling, so
the pass of the driver's thread opens nothing for another thread that jumps into the controller meanwhile, and nothing
for another line. It is written under the lock of the bus and lives for one command.

`spi_nor.c` changes one line: `nor_raw()` calls `kw_spi_mem_owner(dev, &nor_data(dev)->spi, &op)`. Probe, resume and
`kw_flash_cmd()` go the same way. A flash command so passes two run-time checks of its own (row and line at the door,
pass at the controller) besides the storage layers L2, policy, L4 of `storage-guards.md`. A corrupt `d->spi.cs` can no
longer send the commands of one chip to another.

**Why an application does not have the same door.** Any function the driver can call, linked code can call: without
an MPU the difference between driver and application is made at build time, and it is made three ways:

1. Modules: no `KW_EXPORT` line, so no key in the export table; a module that names it fails to load (`KW_ENOSYM`).
2. Sources: `kwcheck.py` allows the tokens `kw_spi_mem_owner` and `spi_owner.h` in `drivers/spi/spi_core.c`,
   `drivers/spi/spi_owner.h`, the sources of class-flash bindings with `"on-bus": "spi"`, and `tests/`; in
   `spi_nor.c` it refuses every other `kw_spi_mem*` / `kw_spi_transfer*` call (replaces the `kw_spi_mem_held` entry of
   `ISSUE`); in `drivers/spi/*.c` it requires `KW_SPI_ISSUE` in every function named in a `struct kw_spi_ops`, before
   its first register write other than those of the set-up; `KW_API(..., struct kw_spi_ops)` only in `spi_core.c`.
3. Objects: `kwlint.py` already reads the symbols of every object of an image (`--objects --nm`). New finding: an
   undefined reference to `kw_spi_mem_owner` or `kw_spi_pass` from an object that is not one of those sources. This
   sees application sources of the image, and a prototype that somebody wrote by hand.

What is left is section 7.

---

## 5. Cases the tree can hold

| Case | Rule |
|---|---|
| Two nodes on one line, both enabled | build error (exists) |
| Disabled flash node, alone on its line | the line is closed and has no owner: nobody can talk to that chip in this image |
| Disabled flash node and another enabled device on the line | G2. `/delete-node/` says "not fitted" |
| Enabled flash node, chip not fitted or probe failed | the line stays closed: the set does not depend on the state of a device |
| Flash node, driver loadable | G3. Today that is allowed without partitions: see open point 1 |
| Flash chip without any node (`spinor_cb.c` with callbacks of the application that call `kw_spi_*`) | not closed: nothing tells the build that a flash is there. A board that wants the line closed describes the chip; then the callbacks get `KW_EPERM` and the device (`kw_flash_*`) is the way. `kw/spinor.h` says so |
| A compatible without a class-flash binding | not closed, for the same reason |
| Two names in `/aliases` for one controller | one `struct kw_device`: C1 compares its address; nothing to do |
| Two controller nodes over one register block | build error (exists: "register ranges overlap") |
| A second controller whose pads reach the same chip (pin multiplexing) | the build cannot see it. The board puts a disabled flash node on that line of the second controller: closed, no owner. Named in `doc/devicetree.md` |
| GPIO chip selects (none today) | `cfg->cs` stays the index, so E and I hold unchanged as long as the driver asserts the pin inside its operation, behind `KW_SPI_ISSUE`. New door: the GPIO API on that pin. A GPIO class must take the pins named by an SPI controller out of its own API by the same build-time mask. Until then G6 |
| A future asynchronous or queued call, a chip-select-hold flag, a shell command, a device file | each new entry calls the same argument check (E) before it queues anything; I runs when the operation starts. A queued job cannot carry the pass: the flash driver stays synchronous |
| DMA (`spi_dma.c`) | not an entry: it runs inside an operation that passed I and cannot assert a line by itself |

---

## 6. Result codes, trip, latch

- **E**: `KW_EPERM`. No register is touched, the lock is not taken, no trip, no latch: a mistake of a caller, like a
  closed area. Order of results: `KW_EINVAL`, then this `KW_EPERM`, then `KW_ENODEV` / `KW_EISR`, and in the `_held`
  calls then the `KW_EPERM` of "does not hold the bus". Host builds count it in `kw_guard_seen[KW_GUARD_SPI_ENTRY]`.
- **I** and the line check of the door: `KW_EGUARD` through
  `kw_guard_trip(KW_GUARD_SITE_SPI_CS /* 11 */, bus, cs)`. As every trip it is recorded, counted, and with
  `KW_CFG_STORAGE_GUARD_LATCH` all storage writes and erases are refused until reset; reads go on. No chip select was
  asserted; the controller forgets its configuration.
- New names in `kw/guard.h`: site `KW_GUARD_SITE_SPI_CS 11u`; layers `KW_GUARD_SPI_ENTRY`, `KW_GUARD_SPI_ISSUE`,
  `KW_GUARD_SPI_OWNER` (36 layers today, 39 then; the mask has 64 bits). `cmake/kw_image.cmake` adds component `guard` also when an
  image has class `spi` and `KW_DT_SPI_FLASH_CS > 0`.
- No new result code; `KW_EPERM` and `KW_EGUARD` are in `KW_EXPORT_CODES` already, so no export key changes.

---

## 7. What software cannot stop

Without an MPU, code that is linked into the firmware or loaded as a module can:

- write the registers of the controller itself (chip select, data, command);
- write the pass word, or the cached word of a controller, with the right value on purpose;
- program a DMA channel whose device side is a controller register (`kw_dma_start()` checks the memory side only;
  an MPU would not stop this either, a bus master is not behind it);
- change the pad multiplexing or drive the pad as a GPIO where the chip can;
- overwrite code or constants in the code RAM.

The guard stops every call of the API, by mistake or on purpose, and every corruption of one word. It does not stop a
program that sets out to defeat it. The device layer stays: `kw,protect-at-start` and the protection bits of the chip
(L5) refuse a write that reaches the chip by any road.

---

## 8. Cost

| Image | Code | Constants | RAM | Cycles per transfer of another SPI device |
|---|---|---|---|---|
| no flash node on any SPI bus | 0 | 1 byte `flash_cs` per controller (so that its cfg does not change shape) | 0 | 0 |
| one flash, one controller kind | entry about 30 to 45 [P: +14 per pair of entries]; door 100 [P]; pass check 56 [P]; controller +32 per operation [P]: about 250 to 300 with `xspi` | 12 per row | 4 per row | E at most 12, I at most 12 [P]: at most 24 of 535 (`kw_spi_transfer_held` 4 B, `doc/generated/paths.md`): 4.5 % |
| the same image, a bus without a flash | | | | the same instructions run (branch-free); 12 if no instance of its controller kind has a flash |

The flash path pays the door and the pass check: about 70 cycles a command on one core [E], against 32 or more clocks
on the wire. No new jump through a pointer, lock or state read on any path, so the exact counters of `emu.paths` stay;
its cycle rows and the budgets are regenerated. `doc/SIZES.md` replaces [P] and [E] after the implementation.

---

## 9. Tests

Host, simulated bus. The judge is in the controller models: `spi_model_close(bus, cs)` makes every assertion of that
line a `kw_sim_violation()` unless the test has announced a driver call. Oracle for every refusal: no register write
that asserts a line, lock not held afterwards, `kw_sim_violations == 0`. Matrix: `xspi` (both operations), `xqspi`,
and the two test kinds `spiplain` (memory command as a transfer) and `spimemonly`.

| # | Test | Passes today / fails when this is removed |
|---|---|---|
| T1 | each of `kw_spi_transfer`, `_transfer_held`, `kw_spi_mem`, `_mem_held`, `kw_spi_write_then_read`, and `KW_SPI_MEM_CHECK`, on a closed line: `KW_EPERM`, `seen[SPI_ENTRY]` rises, no trip | mutant `SPI_ENTRY`: the result becomes `KW_EGUARD` with a trip; still no violation |
| T2 | the operations of the controller called through `dev->api` with a closed line, with and without the lock: `KW_EGUARD`, site 11, latched | mutant `SPI_ISSUE`: `KW_OK` and a violation |
| T3 | the cached chip-select field of a controller is overwritten with a closed line, then a transfer of another device: `KW_EGUARD`, nothing on the flash line | mutant `SPI_ISSUE` |
| T4 | `d->spi.cs` of the flash driver is overwritten (the other flash, a free line): every `kw_flash_*` call is `KW_EGUARD`, nothing on either line | mutant `SPI_OWNER`: the command leaves on the wrong line |
| T5 | door with a device that has no row; door without the bus: `KW_EPERM` | source mutants that take out each of the two checks (`guard_mutants.py --source`, list extended to `spi_core.c`) |
| T6 | the pass is closed after every return of the door (success, injected controller error, `KW_EINVAL`): a `dev->api` call right behind it is `KW_EGUARD` | source mutant: the closing line removed |
| T7 | thread A stalls inside a flash data phase (model hook); thread B calls the controller with the flash line: `KW_EGUARD` | source mutant: the pass without the thread |
| T8 | pair mutant `SPI_ENTRY` + `SPI_ISSUE`: a public call reaches the chip, `kw_sim_violations > 0` | proves that the judge sees |
| T9 | all flash suites run with the guard on, two chips on one bus included; transfers of a plain device on line 1 beside a flash on line 0 are byte-exact | the door, and "closed" not spreading to other lines |
| T10 | generator: G1 to G6 each refuse their tree; a property test builds random trees and compares C1, C2, C3 and the report from the JSON | each refusal removed: its case builds; a copy left out: the comparison fails |
| T11 | `test_kwcheck.py`: planted sources (a driver without `KW_SPI_ISSUE`, `spi_nor.c` with `kw_spi_mem_held`, the door named in an application); `test_kwlint.py`: a planted object with the undefined symbol | each rule removed: its plant passes |
| T12 | `test_build_exports.py` / `test_build_modules.py`: neither name is exported with `EXPORTS ALL`; a module that imports the door gets `KW_ENOSYM` | an export line added |
| T13 | `test_zero_cost.py`: an image without a flash node has none of `kw_spi_mem_owner`, `kw_spi_pass`, `kw_spi_flash_cs`, `spi_pass`, and the text of `spi_core` and the controller equals the recorded size | the compile switches |
| T14 | QEMU Cortex-M3, once: T1, T2 and one `kw_flash_read()` | 32-bit arithmetic of mask and pass |

Existing tests that talk to a flash line over the bus move to a free line with a plain model slave, or ask the flash
class (`kw_flash_info()` for the ID): `test_flash_kernel.c` (lines 172-207), `test_flash_two.c` (436-448),
`tests/target/drv/app.c` (125-135), `tests/target/classes/user.c`. The taps that rename `kw_spi_mem_held`
(`test_flash_guard.c`, `test_nor_ranges_sweep.c`, `tests/target/qemu/ranges_nor.c`) rename the door instead.

---

## 10. What changes where (for the implementer; one package)

`scripts/kwdt/model.py`, `emit.py`, `binding.py` (rows, C1-C3, G1-G6, report, JSON); `dts/bindings/spi/*.json` and the
two test bindings (`flash-cs` field); `include/kw/drivers/spi.h` (`KW_SPI_ISSUE`, comments; `kw_spi_ctlr_transfer`
leaves); `drivers/spi/spi_core.c`, new `spi_owner.h`, `xspi.c`, `xqspi.c`; `drivers/flash/spi_nor.c` (`nor_raw`);
`include/kw/guard.h` (site, layers, the sentence "Not guarded is the bus below the driver"); `cmake/kw_image.cmake`;
`scripts/kwcheck.py`, `kwlint.py`, the driver template; `tests/tools/guard_mutants.py`; documents: `doc/spi-flash.md`
(the paragraph on the unguarded road), `doc/storage.md`, `doc/drivers.md`, `doc/devicetree.md`, `kw/spinor.h`.

---

## 11. Open

1. **Loadable flash driver on SPI.** G3 refuses what the tree allows today (a flash node without partitions served by
   a module). Keeping it would need an exported door, which every module could then import. Owner to confirm the
   refusal.
2. **A disabled flash node closes its line.** Chosen because no caller has a reason to send raw commands to a flash
   chip. The other reading ("disabled = free line") is one line in the generator.
3. **A trip at I latches all storage writes**, also when an application called the controller directly on purpose.
   Consistent with `storage-guards.md` 2.3; it lets such an application make storage read-only until reset.
4. **`KW_EPERM` at E** shares its number with "does not hold the bus" in the `_held` calls. A code of its own would
   change `KW_EXPORT_CODES` and so every export key of the driver groups.
5. **Cost.** 24 cycles a transfer for other devices. Running I only when the configuration is new saves about 10 for a
   device that repeats its configuration, and gives up T3 (a stale or corrupt cached chip select).
6. **eMMC has an equivalent hole, narrower** [V]: `kw_mmc_request()` is an inline of the public header
   `kw/drivers/mmc.h` ("for the eMMC subsystem only"), and `kw_mmc_host_lock()` is public and exported. Built-in code
   can send CMD24/25/38 with any address past L2, the write policy and L4 of `subsys/emmc`; the host drivers check
   block counts and descriptors, not addresses. Modules have no exported call that sends a command, but can follow
   `dev->api`. Not designed here.
7. **DMA as a register writer**: `kw_dma_start()` does not bound the device-side address. A list of the register
   blocks of the nodes that name a channel would close it; belongs to `dma-ownership.md`.
8. **GPIO class and pin multiplexing**, when they come: the claim rule of section 5 is a requirement on their design.
9. An MPU region that makes the code RAM read-only after start would turn "constant" in section 2 into a hardware fact.
