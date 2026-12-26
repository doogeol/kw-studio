# eMMC command guard: no command reaches an eMMC past the storage guards

Kairos Works (kw). Design note for kw-rtos, written 2026-12-26 against `the kw-rtos tree`. No source was
edited. It extends `storage-guards.md` and follows `spi-guard.md`; their words (layer, trip, latch, `KW_GUARD_CHECK`,
mutant, door, pass) are used unchanged.

Decision of the owner: code outside the eMMC storage stack cannot send a command to the eMMC that passes by the storage
guards. A raw command from an application, a built-in component or a module is **refused**. Two or three independent
layers.

Tags: [V] read in the source, [P] measured on a stand-alone probe (`work/tmp-emmc-cmd-guard/probe.c`, `probe2.c`:
arm-none-eabi-gcc 13.3, `-Os`, Cortex-M3; cycles counted by hand from its disassembly: load and store 2, taken branch
3, other 1), [E] estimate, [A] assumption to confirm. Nothing of the tree was compiled or run for this note.

---

**After verification (2026-12-26, step `emmc-cmd-guard-fix`).** The table of section 1 missed one path: **`dev->drv`**. Its
`probe()`, `resume()`, `suspend()` and `remove()` could be called by any code on an eMMC in use, with `KW_OK` and no trip; a block
that was acknowledged and still in the cache of the device was lost. `kw_mmc_life()` closes it: `KW_EGUARD` unless the driver core
is starting or stopping this device now. It is asked in `probe()` and `resume()` of both hosts and in `kw_emmc_attach()` and
`kw_emmc_detach()`, which closes open point 5. The pass is used up by the first `kw_mmc_pass()`: before that it was open for the
whole operation. P12 was closed at `kw_dma_start()` only; the way past it, `dev->api->start()` of a DMA controller, is closed by
`dma-direct-guard.md`. Decided: a host driver stays firmware code (point 1), a trip latches all storage (3), provisioning stays
impossible from the firmware (4). The code and `doc/drivers/mmc.md` are right where this note differs.

---

## 1. Every path to the device today [V], and what closes it

| # | Path | Today | Closed by |
|---|---|---|---|
| P1 | `kw_mmc_request()`, an inline of the public `kw/drivers/mmc.h` (hidden from module builds only) | any opcode and argument, with or without the lock; passes L2, the write policy and L4 | B: leaves the header. I |
| P2 | `dev->api` (`KW_API(dev, struct kw_mmc_ops)->request`), built-in code or a module: both structures are public | same | I. B for sources of the tree |
| P3 | the tables `dw_mshc_api`, `dwcmshc_api` by name (not static: the generated device object points at them) | same | I. B (objects) |
| P4 | `set_ios()` and `hw_reset()` by P1 to P3: power off, a clock stopped in a transfer, RST_n. Both drop the cache and the power-on write protection of the boot areas (`BOOT_WP` "goes with the power or RST_n") | no check | I |
| P5 | `kw_mmc_host_lock()`: public, exported in group `mmc_drv` | the precondition of P1; alone it only blocks | leaves header and export table. The door asks for it; I does not rely on it |
| P6 | the non-static functions of `subsys/emmc`, private by header only: `kw_emmc_cmd()` (any opcode, asks for no lock), `kw_emmc_transfer()` (L4 only: no L2, no policy), `kw_emmc_area_begin()`, `kw_emmc_flush()`, ...; `kw_emmc_attach()` / `_detach()` (public, exported): attach on a ready card sends CMD0 and clears the card record, so cached data that was acknowledged is gone without `lost` | linkable by a prototype written by hand | B (closed link group). D judges every command they send |
| P7 | exports: group `mmc` (the guarded user calls); group `mmc_drv`: `kw_mmc_host_init`, `_lock`, `_unlock`, `kw_emmc_attach`, `_detach`, `kw_mmc_driver_register` (`_stuck` with DMA) | no exported call sends a command; a module uses P2 | `mmc_drv` goes. I for P2 |
| P8 | a host driver that is a loadable module (allowed today without partitions) | its `request()` is module code: a call from one module into another runs no firmware check | G1: refused at build |
| P9 | boot areas, `kw_emmc_*(dev, 1 or 2, ...)` | L2, policy (area and slot guards), L4 with `area == c->area` | + D: tuple of byte 179, the door's own record of the selected area, policy again on the command |
| P10 | RPMB, general purpose partitions, boot source and boot bus, every one-time byte of EXT_CSD, sanitize, erase and secure erase by CMD38, CMD27/28/29/42, vendor commands | the subsystem never sends them (two checks keep `area` at 2 or below); P1 to P3 can | D: no row. Nobody, the subsystem included |
| P11 | internal DMA of a host (IDMAC, ADMA2) | runs inside `request()` only; M3 exists | behind I: the bus master gets the buffer after the pass was asked |
| P12 | DMA class: a channel whose device side is a register of the host. `kw_dma_start()` checks the memory side only | can write the command register | `kw_dma_start()` refuses a device-side address inside the register block of a class-mmc node (section 2) |
| P13 | `dw_mshc_hw_init()` / `dwcmshc_hw_init()` by name; the registers written by the CPU; the disabled twin controller on the same pads (`ref_m3`: `emmc_sdhci`, exclusive group `emmc-host`); pads as GPIO; RST_n or the supply through another device (PMIC) | - | the two names: B. The rest: section 11 |
| P14 | shell command, POSIX, device file | none sends a raw command (`subsys/` calls `kw_mmc_*` in `subsys/emmc` only) | a future one is a user of `kw/emmc.h` |

Reading the level of DAT0 (`card_busy()`) changes nothing and stays without a check.

---

## 2. Which hosts carry an eMMC: fixed by the build

Class `mmc` is eMMC and nothing else [V]: `mmc_core.c` does not compile without `KW_CFG_EMMC`, `classes.json` puts
`subsys/emmc` into every image that has the class, both bindings ignore `no-sd` / `no-sdio`, and the tree has no other
card protocol. So a host carries an eMMC **if and only if its node has a binding of class `mmc`**. No property opens a
host, nothing registers at run time, and the state of the device (not fitted, failed, suspended) changes nothing.

The generator writes:

| Copy | Where | Reader |
|---|---|---|
| C3 rows | `devicetree_generated.c`: `const struct kw_device *const kw_mmc_hosts[KW_DT_MMC_HOSTS]`, the enabled nodes of class mmc; `KW_DT_MMC_HOSTS` in the header | the door and the pass, `mmc_core.c`: a device without a row is no eMMC host, and its `data` is never read as one |
| register blocks | `devicetree_generated.h`: `static inline int kw_dt_mmc_reg(uint32_t addr)`, a compare chain over `reg` of **every** node of class mmc, enabled or disabled (the twin controller of P13) | `kw_dma_start()` (P12), `KW_EGUARD` with a trip of `KW_GUARD_SITE_DMA`; no mmc host of the tree uses the DMA class |
| sources | `devicetree_generated.cmake`: `KW_DT_MMC_SOURCES`, the class sources of `mmc` and the `sources` of every binding of class mmc | `kwlint.py`: the closed link group (section 6) |

There is no copy for an entry check by host (C1) and no flag in the controller configuration (C2), as `spi-guard.md`
has them: no host is open, so the check of a host driver is unconditional. Limit as there: code and constants are
loaded into RAM; "constant" means that no code path writes it.

Generator refusals, each with a message in `tests/tools/kwdt_messages.txt`:

| # | Case | Result |
|---|---|---|
| G1 | the driver of a node of class mmc is a loadable module (`--modules`) | error: the check before a command is firmware code (open point 1) |
| G2 | a child of a class-mmc node with a `compatible` other than `mmc-card` | error: no other card kind exists (section 7) [A: unless refused already] |

`devicetree_report.txt` gets a block "eMMC hosts: raw commands refused" with host, driver and register block.

---

## 3. The layers

| Layer | When | Where | Looks at | Refusal |
|---|---|---|---|---|
| **B build** | build | header placement, export table, `kwcheck.py`, `kwlint.py`, generator (G1, G2) | names, sources, the undefined symbols of every object | the build fails; a module does not load (`KW_ENOSYM`) |
| **D door** | every command, clock change and reset that the stack sends | `drivers/mmc/mmc_core.c` | the row, the owner of the lock, and **the command as the host will get it**: opcode, argument, block count, data direction; for a write or erase also the latch, the sealed limit of the area that the door itself has seen selected, and the write policy | `KW_EPERM` (not the owner; closed area), `KW_EGUARD` (trip), nothing sent |
| **I issue** | every operation of a host driver that changes the bus | the host driver, behind its argument check, before the first register write and before the internal DMA gets the buffer | the pass of the host for the calling thread | `KW_EGUARD`, trip, nothing sent |

A write of the file system so passes L3, L2, policy, L4 (`storage-guards.md`), then D and I, then L5.

Independent because:
- **I knows nothing of commands and D nothing of who calls the host.** A call that never came through D (the table called
  directly, a module that follows `dev->api`, D removed) is stopped by I. A call through D with a command of P10, a range
  outside the area or a closed target is stopped by D whoever the caller is, the subsystem included.
- **D shares no number with `subsys/emmc`.** It does not include `kw_emmc_priv.h`: opcodes, EXT_CSD indexes and the
  argument rules are written a second time in `mmc_core.c`. A wrong constant, a corrupt `c->power_class`, a truncated
  count or a sum that went wrong in a loop of the subsystem arrives at D as a command that has no row or no room.
- **D keeps its own record of the device**, made of what went out on the wire: the selected area, the count of a CMD23,
  the two ends of an erase. `subsys/emmc` keeps `c->area` from what the device confirmed. Address commands need both to
  agree; one wild write moves one of them.
- **B is about names, not about state**: it holds when RAM is corrupt, and D and I hold when a name was forged.

---

## 4. The door (D)

```c
/* drivers/mmc/mmc_owner.h. Not under include/, no export line. For subsys/emmc and the host drivers of drivers/mmc.
 * One command of the eMMC behind `host`. The caller holds the lock of the host (kw_mmc_host_lock()).
 *   KW_EPERM   host is no eMMC host of this image, or the caller does not hold its lock; or a write, trim or discard
 *              meets an area that is closed for writing (kw_guard_write()). Nothing was sent
 *   KW_EGUARD  no eMMC of this system is ever sent this command or argument, or its range leaves the area that is
 *              selected: a trip (kw/guard.h); or a guard has tripped before and this would write. Nothing was sent
 *   else       the result of struct kw_mmc_ops.request
 * Thread. */
int kw_mmc_owner_request(const struct kw_device *host, struct kw_mmc_req *req);
/* The bus conditions and RST_n, for the same caller: KW_EPERM as above, else the result of the operation. Thread. */
int kw_mmc_owner_set_ios(const struct kw_device *host, const struct kw_mmc_ios *ios);
int kw_mmc_owner_hw_reset(const struct kw_device *host);
/* 1 while the device holds DAT0 low. Reads, so no door. */
static inline int kw_mmc_owner_busy(const struct kw_device *host);
/* For host drivers: the first statement behind the argument check of request(), set_ios() and hw_reset(). what: the
 * opcode, 0x100 for set_ios, 0x101 for hw_reset. KW_OK; KW_EGUARD: the call did not come through the door: a trip of
 * KW_GUARD_SITE_MMC_PASS; the driver returns it and has touched nothing (request(): err = KW_MMC_ERR_HOST). */
int kw_mmc_pass(const struct kw_device *host, uint32_t what);
```

The same header takes what `kw/drivers/mmc.h` declares today for host drivers: `kw_mmc_host_init()`, `_stuck()`,
`_lock()`, `_unlock()`, `kw_emmc_attach()`, `kw_emmc_detach()`. The public header keeps the types and **no function**.
`kw_mmc_request()`, `_set_ios()`, `_card_busy()`, `_hw_reset()` and `kw_mmc_driver_register()` go into
`tests/removed-names.txt`.

Order inside `kw_mmc_owner_request()`:

1. **Owner** (`KW_GUARD_CHECK(MMC_OWNER, ...)`): `host` has a row in C3; `lock.nest != 0 && lock.owner == kw_thread_self()`.
   Else `KW_EPERM`, no trip: a mistake of a caller, as a closed area.
2. **Command** (`MMC_CMD`), from a table in `mmc_core.c`. A command without a row is a trip:

| Opcode | Rule (anything else: trip) |
|---|---|
| 1, 2, 3, 7, 9, 12, 13; 5 with `KW_CFG_EMMC_SLEEP` | no data flag |
| 0 | argument 0 (not the pre-idle and boot arguments) |
| 6 | the tuples below |
| 8 | read flag, 1 block |
| 23 | bits 30:16 zero, count 1 to 65535; bit 31 (reliable) only with `KW_CFG_EMMC_RELIABLE`. The door notes the count for the next command only |
| 17 / 24 | read / write flag, 1 block, no count noted |
| 18 / 25 | read / write flag, `req->blocks` equals the count noted by the CMD23 directly before: no open-ended transfer |
| 35, 36, 38 | no data flag; in this order, nothing between them but CMD13; 38: argument 1 (trim) or 3 (discard); only with `KW_CFG_EMMC_ERASE` |

   CMD6, the only tuples (bits 7:0 and 31:26 of the argument zero; a row exists only with its option):

| Byte | Access | Values | Option |
|---|---|---|---|
| 32 FLUSH_CACHE, 33 CACHE_CTRL | 3 write byte | 1 | `KW_CFG_EMMC_CACHE` |
| 34 POWER_OFF_NOTIFICATION | 3 | 1, 2, 4 | `KW_CFG_EMMC_POWER_OFF_NOTIFY` |
| 173 BOOT_WP | 1 set bits | 1 (until power-off). Never bit 2 (for good) nor a disable bit | `KW_CFG_EMMC_BOOT_WP` |
| 175 ERASE_GROUP_DEF | 3 | 1 | `KW_CFG_EMMC_ERASE` |
| 179 PARTITION_CONFIG | 1 set bits: 1, 2. 2 clear bits: 7 | never access 3, never bits 7:3 (boot source), never 3 (RPMB) or 4 to 7 | always |
| 183 BUS_WIDTH | 3 | 1, 2 | always |
| 185 HS_TIMING | 3 | 1 | always |
| 187 POWER_CLASS | 3 | 1 to 15 | always |

   These are exactly what `kw_emmc.c` sends today [V]. The rule of `kw_emmc_priv.h`, "no function writes a byte given by a
   caller", becomes a check: a new byte needs a row here **and** a named function in the subsystem.
3. **Wire** (`MMC_WIRE`), for 17, 18, 24, 25, 35, 36: `sel == c->area` and `sel <= 2` (`sel`: the door's record);
   `block = arg >> c->shift` with `block << c->shift == arg`; for 24, 25, 35, 36 also `kw_seal_ok()` of the limit of
   area `sel` and `kw_span_ok(block, n, top.v)`. 35 and 36 note their block; 38 needs both notes and first <= last.
   Failure: trip.
4. **Latch and policy**, for 24, 25 and 38: `kw_guard_latched()`: `KW_EGUARD`; then
   `kw_guard_write(host, sel, block, n)` (38: the noted range): `KW_EPERM`, no trip, because an area may be closed
   between `kw_emmc_may()` and the command. The write policy so has a second place that judges the address on the wire.
5. Open the pass, call the operation, close the pass on every return, then update the record.

**The record**: `static struct { uint32_t pass, er_first, er_last; uint16_t pend; uint8_t sel, er; } mmc_door[KW_DT_MMC_HOSTS]`
in `mmc_core.c`, 16 bytes a host, written under the lock of the host. `sel`: 0 after a CMD0 that the host took; "unsure"
(0xFF) from `kw_mmc_host_init()`, before every CMD6 of byte 179, after one that the host failed, after a failed CMD0,
power off and RST_n; the value of the tuple after a CMD6 of byte 179 that the host took. The subsystem sets `c->area`
only after the device confirmed the switch, so the two differ exactly while no address command may go.
[A: the implementer confirms with the error-injection suites that no good sequence trips: T15.]

A CMD18/25 that the door refuses leaves the count of the CMD23 before it in the device; the next command voids it
[A: JESD84-B51, to confirm]. The card model keeps its rule "a command between CMD23 and its transfer" with one stated
exception: the transfer was refused by the door (host tests see the refusal through a hook).

**The pass**: open is exactly `(uint32_t)(uintptr_t)kw_thread_self() ^ (0x4B4D0001u ^ row << 8)`, anything else is
closed, as in `spi-guard.md` section 4: thread-bound, one operation long, never 0. `kw_mmc_pass()` compares with the
same expression for the thread that calls and refuses a handler.

`subsys/emmc` changes its eight call sites [V: `kw_emmc_cmd`, `emmc_wake`, `emmc_long_cmd`, `kw_emmc_read_ext_csd`,
`emmc_attempt`; `emmc_set_ios`; `kw_emmc_wait_busy`; `emmc_identify`] to the `_owner` names and nothing else. Its
functions keep L2, policy and L4.

---

## 5. Host drivers (I) and the DMA class

`dw_mshc_request()`, `dwcmshc_request()`, both `set_ios()` and `hw_reset()`, `fake_mmc.c`, `mmctest.c` and the template
`scripts/kwcli/templates/driver/mmc.c.in` get one statement behind the argument check and the `stuck` answer:

```c
    r = kw_mmc_pass(dev, req->opcode);
    if (r != KW_OK) { req->err = KW_MMC_ERR_HOST; req->resp[0] = 0u; return r; }
```

before `dw_ready()` / `sdh_recover()` and before `dw_dma_start()` / `sdh_dma_start()`. `card_busy()` has none. The
`hw_init` functions stay private by B.

`kw_dma_start()` (`drivers/dma/dma_core.c`): a peripheral transfer whose device-side address lies in `kw_dt_mmc_reg()`
is `kw_guard_trip(KW_GUARD_SITE_DMA, addr, len)`. Compiled only with `KW_DT_CLASS_MMC`. The general rule (a channel
reaches only the register block of the node that names it) belongs to `dma-ownership.md` and replaces this one.

---

## 6. Why nobody else has the door

Without an MPU the difference between the stack and an application is made at build time, three ways:

1. **Modules**: no `KW_EXPORT` line for any name of `mmc_owner.h`; group `mmc_drv` disappears with G1. A module that
   names one fails to load (`KW_ENOSYM`). Group `mmc` (`kw_emmc_read` ... `kw_emmc_get_status`) stays.
2. **Sources** (`kwcheck.py`, rule `storage-guard`): the tokens `mmc_owner.h`, `kw_mmc_owner_*`, `kw_mmc_pass`,
   `kw_mmc_host_*`, `kw_emmc_attach`, `kw_emmc_detach` are allowed in `drivers/mmc/`, `subsys/emmc/`, the sources of
   class-mmc bindings, the template and `tests/`. `KW_API(..., struct kw_mmc_ops)` only in `mmc_core.c`. `ISSUE` gets
   `kw_mmc_owner_request` with its five callers in `kw_emmc.c`, and for every function named in a `struct kw_mmc_ops`
   as `request`, `set_ios` or `hw_reset`: it calls `kw_mmc_pass()` before its first register access.
3. **Objects** (`kwlint.py --objects --nm`, per image): the eMMC stack is a **closed link group**. Group: the objects
   of `KW_DT_MMC_SOURCES`. Public: the functions declared in `include/kw/emmc.h`. Finding: an undefined reference from
   an object outside the group to a symbol that the group defines and that is not public. `devicetree_generated.o` may
   name `<driver>_api` and `kw_drv_<driver>`. This sees a prototype written by hand, and it covers P3, P5, P6 and the
   `hw_init` functions of P13 with one rule.

---

## 7. What stays possible

- **Users of an eMMC**: everything of `kw/emmc.h` and of the partition layer, unchanged, physical addresses included
  (`storage-guards.md` section 11).
- **Status and read-only commands**: `kw_emmc_get_status()` (CMD13), `kw_emmc_get_ext_csd()` (CMD8),
  `kw_emmc_get_info()` (CID, sizes, modes; no command), `kw_emmc_read()`. They are not offered as raw opcodes: also a
  harmless command must not come between CMD23 and its transfer or into an erase sequence, and it needs the lock and
  the recovery of the subsystem. A new fact is a new function there (and a row in the door if it is a new command).
- **Other card types, other hosts**: there are none (no SD, no SDIO: owner decision), so no public raw call remains
  and none is compiled. When a second card kind comes, its design adds: the kind to the row (child `compatible`,
  replaces G2), a compare chain C1 and a public call that the door admits for rows of that kind only, and a
  configuration flag C2 so that the host check lets such a host pass, as `flash-cs` does for SPI. A host that carries
  an eMMC never becomes open by a property.
- **Tests of a host driver** send arbitrary commands: host builds only, `extern uint32_t kw_mmc_door_plain` (1: the
  door checks the owner and opens the pass, the command is not judged) and one extra row `kw_mmc_test_host` for a
  device that a test makes at run time, as `kw_guard_all_open` and `kw_spi_test_flash`.
- **Provisioning** (boot source, RST_n function, permanent protection, partitioning, RPMB key): not possible from this
  firmware, on purpose (open point 4).

---

## 8. Result codes, trip, latch

- Door, not the owner or no row: `KW_EPERM`; nothing touched, no trip. Door, closed area: `KW_EPERM`, no trip.
- Door, command or wire check: `KW_EGUARD` by `kw_guard_trip(KW_GUARD_SITE_MMC_CMD /* 12 */, opcode, argument)`.
- Host driver: `KW_EGUARD` by `kw_guard_trip(KW_GUARD_SITE_MMC_PASS /* 13 */, host, what)`.
- As every trip: recorded, counted, and with `KW_CFG_STORAGE_GUARD_LATCH` every write and erase of all storage is
  refused until reset; reads go on. Site 11 is taken by `spi-guard.md`.
- New layers in `kw/guard.h`: `KW_GUARD_MMC_OWNER`, `KW_GUARD_MMC_CMD`, `KW_GUARD_MMC_WIRE`, `KW_GUARD_MMC_PASS` (39
  layers after the SPI guard, 43 then; the mask has 64 bits). The sentence of the header on what is not guarded gets
  the eMMC side.
- No new result code and no option: there is no level without the door, as there is none without L4.

---

## 9. Cost on Cortex-M3

Probe [P], the door written plainly (`probe2.c`: one byte of kind per opcode):

| Part | Code | Constants | RAM |
|---|---|---|---|
| judge: command table, tuples, wire, latch, policy call | 476 | 64 kinds + 40 tuples | |
| `kw_mmc_owner_request` 168, `_set_ios` 88, `_hw_reset` about 88 [E] | 344 | 4 a row | 16 a host |
| `kw_mmc_pass` | 68 | | |
| each checked operation of a host driver | 28 (84 a driver) | | |

About 0.9 KiB of code and 110 bytes of constants; with compare chains for the kinds (`probe.c`) 1.0 KiB and 44. Of
`emmc_dw_1` (14,972 bytes [V, `doc/SIZES.md`]) 6 to 7 %, of 128 KiB 0.8 %. Gone: group `mmc_drv` (48 bytes of table,
`kw_mmc_driver_register`) and five inline jumps. An image without class mmc has nothing of it.

Cycles per command [P: a hand count, one core, `kw_thread_self()` 4 and `kw_is_in_isr()` 3 as inlines]: door about
130 (53 of them in the judge, 21 of those its 8-register frame), pass about 45: **about 175** for a command without
an address; a read about 190; a write or CMD38 about 215 plus `kw_guard_write()` (a walk over the closed areas of the
image, at most 16, [E] 120). With two cores `kw_thread_self()` is 36 [V, `doc/generated/paths.md`]: three calls in
the probe, two are needed. For scale: `kw_spi_transfer_held` of 4 bytes is 535 [V]; a request of a host waits for an
interrupt and is longer [E]. One block read (CMD17, CMD13) gets about 365 cycles; a transfer of 64 blocks (CMD23,
CMD18, CMD13) about 550 against at least 0.6 ms on the wire. Easy savings for the implementer: the kinds without a rule before the frame is built, one
`kw_thread_self()` a function. No new lock, wait or jump through a pointer: the inline jump of the subsystem moves
into the door. Stack on the deepest path: 16 bytes [P] (the frame of the door below the host); `kw/emmc.h` states the
new numbers. `emu.paths` gets rows for a one-block read and write; `doc/SIZES.md` replaces [P] and [E].

---

## 10. Tests

Host, simulated bus. Judges that do not know the guard: the card model (ranges, `emmc_card_forbid()`, RPMB, boot
source, one-time and read-only bytes: all exist) plus a new list there of commands that change a device for good (4,
15, 26 to 29, 42, 56, 60 to 63, CMD38 with another argument); and `mmc_model_quiet(host)` in `dw_mshc_model`,
`dwcmshc_model` and `fake_mmc`: until it is lifted, every start of a command, clock write, power write and RST_n pulse
is a `kw_sim_violation()`. Oracle of every refusal: nothing arrived at the model, the lock is free afterwards,
`kw_sim_violations == 0`. Matrix: `dw_mshc`, `dwcmshc`, `fake_mmc`; sector and byte addresses.

| # | Test | Fails when this is removed |
|---|---|---|
| T1 | `test_driver_headers.py`: an application source that calls `kw_mmc_request`, `kw_mmc_host_lock`, `kw_emmc_attach` or includes `mmc_owner.h` does not compile, built in and as a module; every call of `kw/emmc.h` does | a declaration comes back into a public header |
| T2 | `test_kwcheck.py`, planted sources: an application that names the door; a host driver without `kw_mmc_pass` in `request`, in `set_ios`, in `hw_reset`; `kw_emmc.c` with `KW_API(` | each rule removed: its plant passes |
| T3 | `test_kwlint.py`, planted objects with an undefined `kw_mmc_owner_request`, `kw_emmc_cmd`, `kw_emmc_transfer`, `kw_mmc_host_lock`, `dw_mshc_api`, `dw_mshc_hw_init` | the group rule: the plants link |
| T4 | `test_build_exports.py` / `test_build_modules.py`: with `EXPORTS ALL` no name of `mmc_owner.h` is in the table; a module that imports the door gets `KW_ENOSYM` | an export line added |
| T5 | generator: G1 and G2 refuse their tree; rows, register blocks, source list and report compared with the JSON | a refusal or a copy left out |
| T6 | `request`, `set_ios`, `hw_reset` through `dev->api`, with and without the lock: `KW_EGUARD`, site 13, latched, model quiet | mutant `MMC_PASS`: `KW_OK` and a violation |
| T7 | the pass is closed after every return of the door (success, injected host error, `KW_EINVAL` of the host, refusal by the door): a `dev->api` call right behind is `KW_EGUARD` | source mutant: the closing line |
| T8 | thread A stalls in a data phase (model hook); thread B calls `dev->api->request`: `KW_EGUARD` | source mutant: the pass without the thread |
| T9 | door without the lock, with the lock held by another thread, with a device that has no row: `KW_EPERM`, no trip, model quiet | mutant `MMC_OWNER`: the command leaves |
| T10 | all 64 opcodes with each data flag through the door: exactly the rows of section 4 reach the model, the others `KW_EGUARD` site 12. The expected list is written in the test, not taken from `mmc_core.c` | mutant `MMC_CMD`: the model's list of forbidden commands counts |
| T11 | CMD6: 4 access modes x 256 bytes x 256 values, and each option off: exactly the tuples pass; CMD0, CMD23, CMD38 with every argument of `B` (`kw_sweep.h`) | mutant `MMC_CMD`: the model's judges of bytes, boot source and RPMB count |
| T12 | wire, through the door: 24/25/35/36 beyond the sealed limit in each area; a byte address that is no multiple of 512; 18/25 without CMD23 or with another count; 36 without 35, 38 without both, first > last; a write with the latch set | mutant `MMC_WIRE`: the model's range judge counts |
| T13 | `c->area` overwritten (1 to 0 with boot area 1 selected, and the reverse): the next `kw_emmc_write()` is `KW_EGUARD`, no CMD24/25 at the model. The same with the door's `sel` overwritten | mutant `MMC_WIRE`: the block lands in the other area (`emmc_card_forbid`) |
| T14 | policy at the door: 24, 25 and 35/36/38 into each closed area: `KW_EPERM`, nothing sent; opened: passes; a model hook closes the area between `kw_emmc_may()` and the command: `KW_EPERM`, medium unchanged | source mutant: the policy call of the door |
| T15 | every existing eMMC suite (core, errors, ranges, guard, pm, boot_wp, fs, sweep, both hosts, all options) runs through the door with `trips == 0` and no refusal counted for the four layers | a tuple or a rule that the subsystem needs is missing; a false trip of the record |
| T16 | pair mutant `EMMC_L2` + `EMMC_L4`: an out-of-range write is stopped by the door, violations 0. With `MMC_WIRE` too: violations > 0 | proves that the door is a layer of its own and that the judge sees |
| T17 | `kw_dma_start()` with the device side in the register block of the enabled and of the disabled mmc node: `KW_EGUARD`, the DMA model writes nothing | the check in `dma_core.c` |
| T18 | `test_zero_cost.py`: an image without class mmc has none of the new symbols; the sizes of `mmc_core` and of both hosts are recorded | the compile switches |
| T19 | QEMU Cortex-M3, once: T6 for `request`, a sample of T10 and T12, one `kw_emmc_write()` and `kw_emmc_read()` | 32-bit arithmetic of pass, shift and table |

Tests that send raw commands today (`test_dw_mshc*.c`, `test_dwcmshc*.c`, `sdhci_fixture.c`, `mmc_walk.c`,
`test_mmc_core.c`, `test_emmc_board.c`, `test_emmc_pm.c`, the template test) include `mmc_owner.h` and set
`kw_mmc_door_plain` where their commands are not those of the subsystem. The loadable-host cases of `test_mmc_core.c`
and the binding `mmcmod.json` become the generator test of G1.

---

## 11. What software cannot stop

Without an MPU, code that is linked into the firmware or loaded as a module can still:

- write the registers of the controller, or those of the disabled twin controller after switching its clock on;
- write the pass, the door's record or `c->area` with the right value on purpose, or jump behind the check of a host
  driver;
- overwrite code and constants in the code RAM (command table, tuples, rows);
- program a DMA channel through the registers of the DMA controller itself;
- change the pad multiplexing, drive CMD, CLK or RST_n as a GPIO, or cut the supply of the device through the PMIC:
  the last two reset the device, drop its cache and its power-on write protection;
- make all storage read-only until reset by causing a trip on purpose (open point 3).

The guard stops every call of an API, by mistake or on purpose, every forged prototype (at build), and the corruption
of one word. It does not stop a program that sets out to defeat it. What the device enforces itself stays: the
power-on protection of the boot areas with `KW_CFG_EMMC_BOOT_WP`, and whatever was made permanent when the board was
provisioned.

---

## 12. What changes where (for the implementer; one package)

`scripts/kwdt/model.py`, `emit.py` (rows, `kw_dt_mmc_reg`, `KW_DT_MMC_SOURCES`, G1, G2, report, JSON);
`include/kw/drivers/mmc.h` (functions leave; "Who uses what"); new `drivers/mmc/mmc_owner.h`; `drivers/mmc/mmc_core.c`
(door, record, table, pass; `kw_mmc_driver_register` and the export lines go); `dw_mshc.c`, `dwcmshc.c`;
`subsys/emmc/kw_emmc.c`, `kw_emmc_priv.h` (call sites; export lines of attach and detach go);
`drivers/dma/dma_core.c`; `include/kw/guard.h` (sites 12 and 13, four layers); `scripts/kwcheck.py`, `kwlint.py`,
`cmake/kw_image.cmake` (the group for the lint), the driver template, `tests/removed-names.txt`;
`tests/tools/guard_mutants.py` (bits and source mutants of `mmc_core.c`); `tests/models/emmc_card_model.c` and the two
controller models; `tests/drivers/mmc/*`; documents: `doc/drivers/mmc.md` (the sentence on a host driver as a module;
a section on the door for the author of a host driver), `doc/storage.md`, `doc/drivers.md`, `doc/porting/GUIDE.md` and
`CONTRACT.md`, `doc/generated/exports.md`, `kw/emmc.h` (stack). `guard.h`, `kwcheck.py`, `kwlint.py`,
`guard_mutants.py`, `model.py` and `emit.py` are also changed by the SPI guard: merge by patch. kw-rom and kw-bl1 are
separate projects without applications or modules and are not touched.

---

## 13. Open

1. **A host driver as a loadable module is refused (G1).** It removes a feature that exists and is tested
   (`kw_mmc_driver_register()`, group `mmc_drv`, `mmcmod`). Keeping it needs a table of the firmware in `dev->api` that
   asks for the pass and then jumps to the module, a change of the driver core. Owner to confirm the refusal.
2. **The policy is asked again for every write command at the door**: about 120 cycles [E] a command, and the dangling
   CMD23 of section 4 in a race that is rare. Without it the door still checks range, area and latch, and the write
   policy keeps a single place.
3. **A trip at the host check latches all storage writes**, also when a module called the table on purpose: it can
   make storage read-only until reset. As `spi-guard.md` open point 3.
4. **Provisioning from the firmware** is closed for everybody. If the owner wants it: one named function of the
   subsystem per fact, a guard id that has to be opened, and its tuple in the door; never a byte given by a caller.
5. **`kw_emmc_attach()` on a ready card** drops cached data silently (P6). B closes the name; a run-time check
   "`kw_dev_state(dev) == KW_DEV_STARTING`" would add a second layer [A: no other legitimate state].
6. **Cost**: 175 cycles a command in the plain probe. If measurement on `emu.paths` shows more than a few percent on
   one-block reads of the file system, the candidates are the fast path of section 9, not a layer.
7. **DMA device side in general** (`dma-ownership.md`) and **GPIO and pin multiplexing** when those classes come: the
   pads of a class-mmc node must be closed to them by the same build-time list.
8. An MPU region that makes the code RAM read-only, and one that keeps unprivileged modules from the register block
   of the host, would turn sections 2 and 5 into hardware facts.
