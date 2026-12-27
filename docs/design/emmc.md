# kw-rtos design, wave 2: MMC host class, DW MSHC and DWC_mshc (SDHCI) host drivers, eMMC subsystem (area `emmc`)

Firmware only (`SEPARATION.md`): kw-rom and kw-bl1 have their own eMMC code; nothing here is built for, shared with or
tested against them. Sources: `FRAME.md`, `briefs/foundation.md` (F), `briefs/emmc.md` (B; "B 2.2" = its section),
`bus-class.md` (BC). Tags: [V] verified in the research notes, [A] assumed, [E] estimate of this document (no eMMC code
has been compiled by its author; `size.json` replaces every [E] number), [M] measured by the adversarial check on a
literal transcription of sections 3 and 4 before this revision (gcc 13.3 `-Os`, the real kernel headers; the changes of
this revision are added as [E]). Sizes "x / y" = Cortex-M0 / Cortex-M3, bytes.
Everything that rests on an [A] or UNKNOWN fact is confined to a function or property named in section 10.

Order of the owner of 2026-12-24, 11:20 and 11:24 (thin-layers): a driver call is one jump through the table that hangs on the device; the common open, close,
read, write and ioctl of devices are gone, and with them the device file of the eMMC. `thin-layers.md` wins over this document; its section 12 is carried in here and
every changed place is marked "(thin-layers)"; "(13:25)" marks the decisions of `decisions/shared.md` 21, entry 13:25; "(INT-n)" marks the corrections of the
integration review of 2026-12-24, which win over older text; "(OP-n)" those for start, update and operation.

## 1. Decisions

**D1. Three layers, Linux-shaped.** (a) class `mmc` (`drivers/mmc/mmc_core.c`, `kw/drivers/mmc.h`): the contract between
protocol and controller: `struct kw_mmc_req`, `struct kw_mmc_ios`, `struct kw_mmc_ops`, the class part `struct kw_mmc_host`
that every host driver embeds; (b) one host driver per IP (`dw_mshc.c`, `dwcmshc.c`), selected by the devicetree, group
`emmc-host`; (c) the eMMC subsystem (`subsys/emmc/`, `kw/emmc.h`): protocol (thin-layers: no storage table, no file face). Reason: the owner
asked for hosts and stack apart and for Linux's driver shape; the two IPs share nothing but the contract.
Rejected: protocol inside each driver (twice the code, two things to verify); a generic SD/MMC stack (SD is excluded).
Cost: one indirect call per command; class core about 150 / 140 [E].

**D2. The host operation is ONE synchronous call: `request(dev, req)` with command and optional data phase in one
32-byte structure; the block size is always 512.** Mandatory operations: `request`, `set_ios`, `card_busy`; optional:
`hw_reset`. Reason: prototyped shape (B 4), no queue, no callback, no state between calls; 512 is the only block length
of the command set in use (CMD8, 17, 18, 24, 25), so PIO moves whole 32-bit words and no tail code exists. Rejected:
asynchronous request + completion (Linux; needs a queue and a callback, + about 300 B); separate cmd / read / write
operations (more slots, and the firmware has no image that drops a path); a `blksz` member (only CMD21 tuning would use
it, D9). Cost: three mandatory slots; the `classes.json` line is printed in section 2.

**D3. The eMMC core owns the lock, the protocol and every wait for the device; a host never sends a command of its own
and never sleeps on the device.** The core sends CMD23 before CMD18 / 25 (pre-defined count: exact end, reliable write)
and CMD12 only in recovery. No auto-stop (DW) and no Auto CMD12 / 23 (SDHCI). Busy (R1b, end of a write) is ALWAYS polled
by the core through `card_busy()` with a limit from EXT_CSD. Reason: DW never tracks busy and cannot signal its end
before IP 2.70a [V B 2.4]. The SDHCI controller does track busy, in two places, and both are bounded by its hardware data
time-out (2^27 TMCLK: 2.7 s at 50 MHz, 2.1 s at 63 MHz), which a flush, a long erase or a slow multi-block write exceeds
[V B 2.5.8]: (1) after an R1b command: avoided by issuing these commands with response type "48 bits" (no busy check, D12,
section 10 item 6); (2) at the end of a write, where transfer complete comes only after the busy phase: there the driver
switches the Data Timeout Error status and signal enables off for write requests (4.12, section 10 item 17), so the request
ends at transfer complete or at the software limit, and the core's poll then returns at once. One algorithm in the core
for both hosts is verified once. Linux does the same when the limit exceeds `max_busy_timeout`. Rejected: host-side busy
wait for R1b (two algorithms, a false Data Timeout Error on SDHCI); Auto CMD23 (ambiguous in v3 mode [V B 2.3 seq. 6]).
Cost: one extra `card_busy()` call per write; on SDHCI a write whose data never starts is ended by the software limit.

**D4. Completion: interrupt-driven, data by PIO inside the interrupt handler; the same handler is the polling routine.**
A request starts the command and calls `kw_drv_wait(&host->wait, dev, <driver>_isr, timeout)`: the thread blocks when it
can, and with the device's interrupt line off (probe, resume, remove) the foundation calls the handler, on the caller's stack, once
per microsecond. So "polled operation" is not a variant: it costs 0 B and is exercised by every probe. The handler
moves at most one block (128 words) per entry on both hosts with `kw_reg_read_rep32()` / `kw_reg_write_rep32()`, which
take byte pointers: a buffer at an odd address (littlefs) needs no bounce buffer and cannot fault on a Cortex-M0.
Reason: no core is held for the length of a transfer; PIO exists on both IPs and has no alignment or cache rule.
Rejected: (a) a polling loop in the thread as the default: occupies a core for up to seconds of busy and data time;
(b) a firmware build option "polling only": the handler would still be needed as the service routine, nothing is saved;
(c) data moved by a work item: one more context and a queue for no gain. Cost: driver rules 5 to 7 (+38 / +42 B, 4 B RAM);
handler stack 128 to 168 B [M] of the 184 B of one priority level (all device lines together share it; a line of another level needs a larger handler stack: DT 4.2, INT-04) (DW / SDHCI, one core / two cores with the software lock; the margin
of 16 B is a gate of 6.7); worst handler run = one block of 128 words, about 13 us at 100 MHz [E], whatever `fifo-depth`
is: a DW FIFO of 4,096 words is emptied in 32 runs, because Data Transfer Over stays pending until the last word has
moved (4.11). With a slow handler the controller stops the card clock (DW: FIFO full) or holds the block
(SDHCI): no data is lost [V B 2.2 seq. 6; contradiction B 6.1 item 5, section 10 item 4].

**D5. Internal DMA is an option, off by default: `KW_CFG_MMC_DMA` = IDMAC (DW, 32-bit descriptors, chained, 8 x 4 KiB)
and ADMA2-32 (SDHCI, 4 lines x 127 blocks).** Used per request only when (1) the option is on, (2) the node has
`kw,internal-dma;`, (3) the IP agrees (DW: `HCON[27] == 0`; SDHCI: capabilities bit 19), and (4) `kw_dma_map()` accepts
the buffer (aligned to `KW_DMA_ALIGN`); otherwise the request silently uses PIO. Reason: presence on the chip is UNKNOWN,
littlefs passes odd addresses, and on a Cortex-M7 with the data cache the buffers need 32-byte alignment; PIO must exist
anyway. Rejected: SDMA (address register moves between v3 and v4 mode, boundary interrupts); a bounce buffer for DMA
(512 B+ of RAM to make a slow path fast); an external DMA controller on DW (a synthesis option nobody could confirm:
change request CR-2). Cost when on: + 410 / 364 (DW), + 232 / 244 (SDHCI) [M], RAM 128 / 32 B aligned to the cache line; 0 when off.

**D6. Highest mode: HS SDR 52 MHz at the board's `bus-width` (1, 4 or 8); no DDR52, no HS200 / HS400.** Selection after
EXT_CSD: timing HS when the node has `cap-mmc-highspeed` and DEVICE_TYPE bit 0 or 1 is set, clock = min(`max-frequency`,
52 MHz with bit 1, 26 MHz with only bit 0); else legacy at min(`max-frequency`, 26 MHz, or 20 MHz when CSD TRAN_SPEED is
not 0x32). Width: CMD6, host width, CMD13, then EXT_CSD is read again on the new width and compared (BUS_WIDTH cannot be
read back [V]). Reason: HS needs one CMD6 and no tuning, works at any VCCQ and gives 52 MB/s at 8 bit, far above what PIO
at 100 MHz moves. Rejected: DDR52 (+ about 250 B per host [E], DW needs `UHS_REG` and a doubled `cclk_in`, CMD16 rules);
HS200: needs 1.8 V signalling, CMD21 tuning on both hosts (about 600 to 900 B per host [E]), SoC delay-line or PHY
control that is UNKNOWN, re-tuning timers, and on DW a read threshold with a FIFO of at least one block: cannot be
written without inventing hardware. Power class: all in-use modes run at the default class when the EXT_CSD power class
bytes are 0; a part with a non-zero class for the chosen mode gets `POWER_CLASS` [187] written before the width
switch (one more CMD6, 40 B [E], always compiled).

**D7. Time limits are software limits; hardware time-outs are set to their maximum or switched off.** DW
`TMOUT = 0xFFFFFFFF`, SDHCI Timeout Control = 0x0E and no Data Timeout Error for writes (D3). Limits (constants of
`kw_emmc_priv.h`, not options): response = hardware (64 clocks) plus 10 ms of software guard; CMD1: no answer at all for
50 ms = no device, not ready after 1,000 ms = error; read `1,000 + 100 x blocks` ms; write request `3,000 + 600 x blocks`
ms (data and, on SDHCI, the busy phase), then busy `2,000 + 500 x blocks` ms (cap 60,000); CMD6 `max(10 x [248], 500)` ms,
partition switch `max(10 x [199], 500)` ms, both 2,600 ms before EXT_CSD was read; flush 30,000 ms; trim / discard
`300 x max([232], 1) x 2` ms per piece. How they are measured (4.2): by the kernel's tick, so a limit L ends between L and
L + 4 ticks whatever `KW_CFG_TICK_HZ` is. Counting sleeps is wrong: a sleep of the driver layer lasts up to two ticks
longer than asked, which doubles every limit at 1 kHz and multiplies it by 20 at 100 Hz [M]. No TAAC / NSAC
arithmetic. Reason: B 2.5.8: the DW maximum at 52 MHz (0.32 s) is below the formal read limit, the SDHCI maximum depends
on an unknown TMCLK. Consequence stated in section 10 item 5: on DW at 52 MHz a device that needs more than 0.32 s to
start read data gets `DRTO`, which the core answers with its normal retry.

**D8. Errors: no new result code.** A host returns `KW_OK`, `KW_ETIMEOUT` (no response, or the software limit),
`KW_EIO` (CRC, end bit, index, response error, FIFO, controller) and puts the detail into `req->err` (`KW_MMC_ERR_*`).
The core maps device status bits: write protect -> `KW_EPERM`, out of range / misalign -> `KW_EINVAL`, others -> `KW_EIO`;
no device at probe -> `KW_ENODEV`. Recovery ladder per I/O call (4.6, 4.7): host clean-up (FIFO or line reset) ->
CMD13 -> CMD12 if the device is in data / rcv -> busy wait -> retry the whole chunk (`KW_CFG_EMMC_RETRIES`, default 2) ->
re-initialisation from CMD0 without data transfers (optional RST_n first) -> one more try -> the card is marked failed
(`KW_EIO` until the next resume or `kw_emmc_restart()`). The switch to a boot area has the same ladder in small (one
re-initialisation, one repeat), and attach repeats its whole sequence from CMD0 `KW_CFG_EMMC_RETRIES` times unless the
answer is "no device" or "not supported": one CRC error must fail neither an update nor a probe. A device that dies in
service gives `KW_EIO` / `KW_ETIMEOUT`, never `KW_ENODEV` (that code means: host not ready, or quiesced). The device errors
of a failed data command are read from its R1 (3.1 `resp`), so an address error is `KW_EINVAL` at once, without the ladder.
Rejected: per-command retries (a failed CMD23 + CMD25 pair must be repeated as a pair).

**D9. EXT_CSD is read into a 512-byte buffer on the stack of ONE non-inlined function, only in probe and resume;
re-initialisation in the error path transfers no data.** The function extracts 22 bytes of state. Reason: 512 B of static
RAM per device for something needed twice per power cycle is not justified; and the error path runs on top of the file
system's call stack (840 to 1,600 B), where another 560 B could overflow exactly when things already go wrong.
Re-initialisation replays the remembered decisions (clock `c->hz`, timing, width, power class, cache) with CMD6 + CMD13;
`c->hz` is written by attach only. The first retried transfer proves the width. Cost [M, rounded up for this revision]:
probe and resume need 900 B of stack above `kw_dev_init(1)` / `kw_pm_resume()`; an I/O call 430 B above its caller, and
640 B when it ends in a re-initialisation (section 7). Nothing of this area runs before the scheduler: the bindings are
not `early`, and the 512-byte handler stack that boot code runs on could hold neither.

**D10. Partition access (user, boot 1, boot 2) is selected per call and restored before the lock is released.**
Invariant I-AREA: whenever the device lock is free, `PARTITION_CONFIG[2:0]` is 0. A call on a boot area costs two CMD6:
select with the set-bits access mode (argument `0x01B30n00`), restore with clear-bits (`0x02B30700`). Bits 6:3 of the
byte (boot source, acknowledge: non-volatile) never appear in a command of this firmware, and a write-byte CMD6 to
index 179 does not exist in it; by I-AREA the access bits are 0 at entry, so set-bits selects exactly area n. If a switch
fails, the card is re-initialised (CMD0 clears the bits) and the select is repeated once. RPMB is refused. Reason: BC
R-EM-1 ("never left selected across a hand-over"); an unexpected reset then finds the user area selected whatever the next
stage assumes; and the updater, which changes the area for every block it writes, must not rewrite the boot source
thousands of times (whether a device updates the byte atomically under a power cut is UNKNOWN, section 10 item 12).
Rejected: write-byte with `(saved & 0xF8) | area` (rewrites the non-volatile bits); lazy switching (smaller traffic, but
the state leaks across a watchdog reset and across threads).

**D11. Cache, erase, reliable write, sleep, power-off notification: present, each behind its own option, all off** (reliable write is on
in an image with the updater: OP-19).
Default behaviour: the volatile cache is off after CMD0, so "busy ended + clean CMD13" means stored and `sync` has nothing
to do; the storage `erase` returns `KW_OK` and does nothing (BC 3.8 allows it; littlefs does not need erased blocks);
suspend stops the clock and resume re-initialises from CMD0. Options: `KW_CFG_EMMC_CACHE` (cache on at init, `sync` =
flush), `KW_CFG_EMMC_ERASE` (trim or discard of sector ranges, never group erase; sets ERASE_GROUP_DEF like Linux),
`KW_CFG_EMMC_RELIABLE` (CMD23 bit 31: each sector old or new after a power cut [V B 6.1 item 8]; `kw_emmc_write_reliable()`; and `kw_emmc_write()` sends every write of ONE block
as a reliable write where the device has EN_REL_WR, which is how the update code and littlefs reach it through `kw_part_write()`; INT-08),
`KW_CFG_EMMC_SLEEP` (CMD7 deselect + CMD5 on suspend), `KW_CFG_EMMC_POWER_OFF_NOTIFY` ([34] = 1 at init, 2 on
suspend / quiesce, sent as the LAST command: any later command sets the byte back to 1 [V]). With the cache on, a
re-initialisation (CMD0) drops what the device had not stored: the core keeps a "dirty" mark, tries a flush before every
CMD0 and, when that fails, lets the next `sync`, quiesce or suspend return `KW_EIO` once (4.8). Costs in section 5.

**D12. Unverified controller behaviour is isolated in named functions and devicetree properties.** SDHCI: divider
programming (`dwcmshc_clock_on()`, flags `kw,clock-pll-enable`, `kw,clock-via-provider`), bus power byte
(`kw,power-control`), vendor area (`dwcmshc_vendor_base()`, `dwcmshc_vendor_init()`, `dwcmshc_hw_reset()`, property
`kw,vendor-base`, flags `kw,card-is-emmc`, `kw,force-card-detect`), command word (`dwcmshc_cmd_word()`). DW: FIFO depth
is a REQUIRED property (the register is trustworthy only before anybody wrote it [V]), FIFO window from VERID or
`data-addr`, IDMAC presence from the board, one place that sets `start_cmd` (`dw_issue()`), the FIFO word width checked
at probe (`HCON[9:7]`). A derived chip changes properties, not code; what would need code is named in 3.6 and section 10.

**D13. Void (thin-layers).** It described the device file and its window. The area and the block are arguments of the `kw_emmc_*()` calls; the option `KW_CFG_MMC_FILE` is gone. What the ioctls did: `kw_emmc_get_info()`,
`kw_emmc_erase()`, and two new functions, `kw_emmc_get_ext_csd()` and `kw_emmc_get_status()` (3.2), each in a section of its own, 0 B in an image that neither calls nor exports it. Writes into a read-only partition are refused by `kw_part_write()`;
the whole-device call `kw_emmc_write()` was never guarded.

**D14. littlefs on eMMC uses a 512-byte cache (`KW_CFG_FS_CACHE=512`), not a bouncing adapter** (answer to BC R-EM-1).
The partition layer reports unit 512, `erase_units` 0 for class `mmc` (BC 4.8; thin-layers), so `kw_blockdev_from_partition(p, pb, 0)` gives
`read_size = prog_size = 512`, `block_size` 4,096. Reason: a bounce adapter would turn every 64-byte program into a
read-modify-write of a sector, which destroys earlier committed data of that sector at a power cut and multiplies wear
and commands by 8. Cost: `kw_fs_t` 404 -> 1,300 B and each open file 168 -> 616 B [V B 3], for every file system of the
image; rejected alternative: a per-mount cache size (the fs area's change, not needed for correctness).

**D15. The card is initialised inside the host's `probe` and `resume`; the device is READY only with a usable card.**
No response at all to CMD1 for 50 ms (the supply may ramp for 35 ms [V]) -> `KW_ENODEV` ("not fitted", not counted as a
failure by `kw_dev_init()`). Only this: a controller that does not finish a command, a CRC error, or a device that answers
but is not ready within 1 s is a failure (`KW_ETIMEOUT` / `KW_EIO`) and is seen. Rejected: lazy initialisation at
first use (the first reader pays seconds and needs the stack of D9).

**D16. One C card model behind both controller models; the controller models know no eMMC semantics.** Interface in
section 6.1 (command -> response kind, block out, block in -> CRC status, DAT0 level, time). The same objects run under
`scripts/kwemu` (F 12). Rejected: a card model per controller; a Python twin (two models to keep equal).

**D17. The devicetree pulls the subsystem in; `KW_CFG_EMMC` (default 0) is the board's consent.** The `classes.json`
line of class `mmc` lists `mmc_core.c` AND the three sources of `subsys/emmc/` (section 2; thin-layers: `kw_emmc_file.c` is gone): every image whose devicetree
has an enabled `mmc` device compiles the protocol, no image without one does, no image lists a component, and a derived
board that adds or removes the eMMC touches no shared file. Such a devicetree needs `KW_CFG_EMMC=1` (`#error` in
`mmc_core.c`, where the devicetree is visible). Reason: a host driver calls `kw_emmc_attach()`, so the driver cannot link
without the subsystem; as a component it would be compiled only where an image lists it (`kw_component()`, read in the
implemented build core), and every sample and test image of a board with an eMMC would fail to link until edited. The
option stays because no additional feature is on by default: a board with an eMMC sets `KW_CFG_EMMC=1` in
`KW_BOARD_CONFIG` and thereby accepts the cost. Rejected: a component `emmc` (above); the protocol below `drivers/mmc/`
(the owner asked for hosts and stack apart).

## 2. Files

Paths relative to `kw-rtos/`. Nothing is moved or deleted: no MMC code exists.

| File | Content |
|---|---|
| `include/kw/drivers/mmc.h` | class `mmc`: constants, `kw_mmc_req`, `kw_mmc_ios`, `kw_mmc_ops`, `kw_mmc_host`, `kw_emmc_card`, one-jump calls of the subsystem, what a host driver calls (thin-layers: no file operations, no token) |
| `include/kw/emmc.h` | consumer API of the subsystem: `kw_emmc_*`, `struct kw_emmc_info` |
| `drivers/mmc/mmc_core.c` | `kw_mmc_driver_register()`, `kw_mmc_host_init()`, `kw_mmc_host_lock/unlock()`, the `#error` of D17, export lines of the group `mmc_drv` (3.7; thin-layers) |
| `drivers/mmc/dw_mshc.h`, `dw_mshc_regs.h`, `dw_mshc.c` | DW MSHC driver: data structure and `dw_mshc_hw_init()`; register offsets and bits; the driver |
| `drivers/mmc/dwcmshc.h`, `dwcmshc_regs.h`, `dwcmshc.c` | DWC_mshc (SDHCI) driver, same split |
| `subsys/emmc/CMakeLists.txt` | a comment only: the three sources below are compiled through the `classes.json` line of class `mmc` (D17), not as a component |
| `subsys/emmc/kw_emmc_priv.h` | internal: command numbers, EXT_CSD indexes, status bits, limits, prototypes shared by the three sources |
| `subsys/emmc/kw_emmc.c` | attach (identification, mode selection), detach, quiesce, command helper, switch, busy wait, area select, read / write chunks, recovery, re-initialisation |
| `subsys/emmc/kw_emmc_storage.c` | `kw_emmc_read/write/sync/get_info`, `kw_emmc_get_ext_csd`, `kw_emmc_get_status` (thin-layers); export lines of the group `mmc` |
| `subsys/emmc/kw_emmc_erase.c` | `kw_emmc_erase()` (trim / discard); the whole body inside `#if KW_CFG_EMMC_ERASE` |
| `dts/bindings/mmc/dw_mshc.json`, `dts/bindings/mmc/dwcmshc.json` | bindings (3.6) |
| `boards/ref_m3/emmc_partitions.dtsi` | card partitions of the reference board, included below the host node by `ref_m3` and by its derivative `ref_m3_s` (3.6) |
| `tests/models/emmc_card_model.h`, `.c` | the device model (6.1) |
| `tests/models/dw_mshc_model.h`, `.c` | DW MSHC register model (6.2) |
| `tests/models/dwcmshc_model.h`, `.c` | SDHCI / DWC_mshc register model (6.3) |
| `tests/models/test_emmc_card_model.c` + `tests/models/CMakeLists.txt` hunk | self test of the card model against the vectors of 6.1 (area `model_emmc`) |
| `tests/drivers/mmc/CMakeLists.txt` | areas `drv_mmc_fake`, `drv_mmc_dw`, `drv_mmc_sdhci`, `drv_mmc_sweep_dw`, `drv_mmc_sweep_sdhci`; written once by E0 with every area inside `if(EXISTS <the area's fixture>)`, so that no later package edits it (section 9) |
| `tests/drivers/mmc/dw.overlay.dts`, `sdhci.overlay.dts` | host + card + partitions on `boards/sim/board.dts` |
| `tests/drivers/mmc/derived/*.overlay.dts` | the derivative overlays of 6.6 |
| `tests/drivers/mmc/mmc_fixture.h`, `.c` | fills the card, helpers shared by all suites; knows no controller |
| `tests/drivers/mmc/dw_fixture.c`, `sdhci_fixture.c`, `fake_fixture.c` | one per host: maps its register model from `KW_DT_*` and links the card (the same three functions of `mmc_fixture.h`) |
| `tests/drivers/mmc/fake_mmc.c`, `bindings/mmc/fake_mmc.json` (the generator accepts a binding only in the directory of its class), `fake.overlay.dts` | a third host with no registers: `kw_mmc_ops` straight on the card model (area `drv_mmc_fake`; lets the core be built before the real hosts and proves the "third controller" row of 3.6) |
| `tests/drivers/mmc/test_dw_mshc.c`, `test_dwcmshc.c` | register-level cases of each host |
| `tests/drivers/mmc/test_emmc_core.c`, `test_emmc_errors.c`, `test_emmc_pm.c`, `test_emmc_fs.c` | host-independent cases, compiled into both areas |
| `tests/drivers/mmc/test_mmc_sweep.c` | fault and interrupt-position sweeps on the kernel stand-in |
| `tests/emu/emmc_smoke/main.c`, `CMakeLists.txt`, `tests/emu/test_emmc.py` | Cortex-M0 machine code against the C models under `kwemu` (6.7; needs CR-6) |
| `samples/emmc_fs/main.c`, `CMakeLists.txt` | firmware sample: mount littlefs on partition `fs`, used for the size rows of section 7 |
| `doc/drivers/mmc.md` | user guide: nodes, options, limits, what was not verified |

Shared files, hunks only (integrator): `dts/bindings/classes.json`, the line

```json
"mmc": {"id": 8, "mandatory-ops": 3, "sources": ["mmc/mmc_core.c", "../subsys/emmc/kw_emmc.c", "../subsys/emmc/kw_emmc_storage.c",
                                                 "../subsys/emmc/kw_emmc_erase.c"]},
```

(names are relative to `drivers/`. Read in the implemented tools, not run: `_check_files()` of `scripts/kwdt/binding.py`
only asks that the joined path is a file, and `kw_image.cmake` compiles `${KW_ROOT}/drivers/<name>`);
`include/kw/kw_config.h` (banner `/* ==== emmc ==== */`); `soc/kwref_arm/soc.dtsi` and `soc/kwref_arm_s/soc.dtsi` (the
host nodes exist there, on interrupt lines 5 and 6; the hunk adds `clock-names = "core"` to the SDHCI node);
`boards/ref_*/board.dts` (card, partitions, alias); `boards/*/board.cmake` (`KW_CFG_EMMC=1`, and `KW_CFG_FS_CACHE=512`
where a file system sits on the eMMC); `tests/models/CMakeLists.txt` (area `model_emmc`); `tests/check-inventory.tsv`
(new checks). No `CMakeLists.txt` of an image changes.

## 3. Interfaces

The declarations are the text of the headers. Both headers include `<stdint.h>`, `<stddef.h>`, `kw/kw_err.h`,
`kw/device.h`, `kw/drv_os.h`; `kw/emmc.h` also `kw/drivers/mmc.h` and `kw/drivers/storage.h`. Checked while writing
(`tmp-emmc-w2/hdr.py`): the texts of 3.1 and 3.2, cut out of this document, compile alone with the project's warnings for
Cortex-M0, M3 and M7 in four option sets, with the structure sizes stated; the command words of 4.11 / 4.12, the Transfer
Mode values, FIFOTH and the CMD6 arguments were recomputed and equal the tables of B 2.1, 2.2 and 2.5.3 (SDHCI differs
only where D3 says so). Nothing else has been compiled by the author; the adversarial check compiled and ran a literal
transcription of sections 3 and 4, and its findings are worked into this revision. "Thread" = thread context of a caller
that may block (`kw_drv_can_block()` is 1), no spinlock held. Nothing of this area runs in a handler, with interrupts
masked or before the scheduler: `kw_mmc_host_lock()` refuses such a caller with `KW_EISR` before any command is sent. In
probe and resume the device's interrupt line is off: waits then poll and the handler runs on the caller's stack.

### 3.1 Class `mmc`: `include/kw/drivers/mmc.h`

```c
#define KW_MMC_BLOCK 512u               /* bytes per block of every data phase */

/* kw_mmc_req.flags, bits 4:0: the response. Values as in Linux. */
#define KW_MMC_RSP_PRESENT 0x01u        /* a response is expected */
#define KW_MMC_RSP_136     0x02u        /* 136 bits (R2) */
#define KW_MMC_RSP_CRC     0x04u        /* check its CRC7 */
#define KW_MMC_RSP_BUSY    0x08u        /* the device may hold DAT0 low afterwards. A host does NOT wait
                                         * for the end of busy: the caller polls card_busy() */
#define KW_MMC_RSP_OPCODE  0x10u        /* check the command index in the response */
#define KW_MMC_RSP_NONE    0u
#define KW_MMC_RSP_R1      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_CRC | KW_MMC_RSP_OPCODE)
#define KW_MMC_RSP_R1B     (KW_MMC_RSP_R1 | KW_MMC_RSP_BUSY)
#define KW_MMC_RSP_R2      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_136 | KW_MMC_RSP_CRC)
#define KW_MMC_RSP_R3      KW_MMC_RSP_PRESENT
/* kw_mmc_req.flags, bits 7:5. */
#define KW_MMC_DATA_READ   0x20u        /* data phase device -> host, req->blocks blocks into req->buf */
#define KW_MMC_DATA_WRITE  0x40u        /* data phase host -> device, req->blocks blocks from req->buf */
#define KW_MMC_F_INIT      0x80u        /* send 80 clocks before the command (first CMD0 after power-on) */

/* kw_mmc_req.err: what went wrong, set by the host together with a result other than KW_OK. */
#define KW_MMC_ERR_RSP_TIMEOUT  0x01u   /* no response within 64 clocks */
#define KW_MMC_ERR_RSP_CRC      0x02u   /* response CRC */
#define KW_MMC_ERR_RSP_BAD      0x04u   /* response end bit, index mismatch, malformed */
#define KW_MMC_ERR_DATA_TIMEOUT 0x08u   /* data did not start or stalled (hardware time-out) */
#define KW_MMC_ERR_DATA_CRC     0x10u   /* read data CRC; write: negative or missing CRC status */
#define KW_MMC_ERR_DATA_END     0x20u   /* start bit or end bit of a data block */
#define KW_MMC_ERR_FIFO         0x40u   /* FIFO overrun / underrun, DMA bus or descriptor error */
#define KW_MMC_ERR_HOST         0x80u   /* the controller did not take or finish the command in the
                                         * software limit (start bit stuck, inhibit stuck, no interrupt) */

/* One command with its optional data phase. The caller fills arg, buf, blocks, timeout_ms, opcode
 * and flags; the host fills resp and err. Storage of the caller; not kept after the call. */
struct kw_mmc_req {                     /* 32 bytes (pointers of 4 bytes) */
    uint32_t arg;                       /* command argument */
    uint32_t resp[4];                   /* 48-bit response: resp[0] = its 32 payload bits (device status,
                                         * OCR). 136-bit response: resp[3] = bits 127:96 ... resp[0] = bits
                                         * 31:0 of the CID / CSD register, bit numbers as in JEDEC; bits 7:0
                                         * (CRC7, end bit) are undefined. Valid after KW_OK. After any other
                                         * result resp[0] is 0, or the 48-bit response if one arrived intact
                                         * before the data phase failed (the device's reason is in it) */
    void    *buf;                       /* blocks x 512 bytes at ANY alignment; not modified by a write.
                                         * Ignored without a data flag */
    uint16_t blocks;                    /* 1 .. host->max_blocks with a data flag */
    uint16_t timeout_ms;                /* software limit of the data phase, 1 .. 65535 ms; without data
                                         * phase unused (the host allows 10 ms for the response) */
    uint8_t  opcode;                    /* command index 0 .. 63 */
    uint8_t  flags;                     /* KW_MMC_RSP_* | KW_MMC_DATA_* | KW_MMC_F_INIT */
    uint8_t  err;                       /* KW_MMC_ERR_*; 0 after KW_OK */
    uint8_t  reserved;                  /* 0 */
};

#define KW_MMC_TIMING_LEGACY 0u         /* up to 26 MHz, backward-compatible timing */
#define KW_MMC_TIMING_HS     1u         /* high speed SDR, up to 52 MHz */
#define KW_MMC_POWER_OFF     0u         /* bus power off (a host without power control stops the clock) */
#define KW_MMC_POWER_ON      1u

/* Bus conditions. */
struct kw_mmc_ios {                     /* 8 bytes */
    uint32_t clock_hz;                  /* the card clock must not exceed this; 0 = clock stopped */
    uint8_t  bus_width;                 /* 1, 4 or 8 data lines */
    uint8_t  timing;                    /* KW_MMC_TIMING_* */
    uint8_t  power;                     /* KW_MMC_POWER_* */
    uint8_t  reserved;                  /* 0 */
};

/* Table of a host controller driver. The eMMC core calls every operation with the host lock held, so
 * a host needs no lock for its own state except the spinlock it shares with its handler. */
struct kw_mmc_ops {
    /* Mandatory. */
    /* Send one command, move its data, return when the response (and the data phase) ended. Does not
     * wait for busy, sends no other command (no stop, no CMD23) and does not retry. After any result
     * but KW_OK the controller is idle again and clean (FIFO / lines reset, causes cleared); the
     * DEVICE may still be in a data state: the caller recovers it. A command with opcode 12 or 13 is
     * issued even while the previous data transfer has not ended.
     * KW_OK; KW_ETIMEOUT: no response (err RSP_TIMEOUT), the data phase timed out (DATA_TIMEOUT) or
     * the software limit passed (HOST); KW_EIO: any other KW_MMC_ERR_*; KW_EINVAL: blocks 0 or above
     * host->max_blocks with a data flag, both data flags. Never KW_EISR: the lock has already refused a
     * caller that may not block. Thread; with the interrupt line off (probe, resume) it polls. */
    int (*request)(const struct kw_device *dev, struct kw_mmc_req *req);
    /* Apply the bus conditions; returns when the clock is stable. Stores the card clock really set in
     * host->actual_hz (highest rate not above clock_hz; 0 when stopped). Must not be called while a
     * transfer runs. While the device is busy only the first call of an identification is allowed
     * (400 kHz, 1 line, legacy timing; CMD0 follows): a device stuck in its programming state cannot
     * be reached otherwise. KW_OK; KW_EINVAL: width the board does not wire, clock below the lowest
     * rate; KW_ETIMEOUT: the controller did not take the clock change. Thread. */
    int (*set_ios)(const struct kw_device *dev, const struct kw_mmc_ios *ios);
    /* Level of DAT0 now: 1 = low (the device is busy), 0 = high. Never blocks. Thread. */
    int (*card_busy)(const struct kw_device *dev);
    /* Optional: NULL when the controller has no reset output. */
    /* Pulse RST_n: low for at least 1 us, high, then at least 200 us; the clock keeps its state. The
     * device obeys only if its EXT_CSD[162] is 1. KW_OK; KW_ENOTSUP: this instance lacks the pin
     * control. Thread. */
    int (*hw_reset)(const struct kw_device *dev);
};

/* What the core knows about the device behind a host. Private to the eMMC subsystem. */
struct kw_emmc_card {                   /* 44 bytes */
    uint32_t cid[4];                    /* CID as kw_mmc_req.resp; bits 7:0 of cid[0] stored as 0 */
    uint32_t sec_count;                 /* blocks of the user area */
    uint32_t boot_blocks;               /* blocks of EACH boot area: 256 x BOOT_SIZE_MULT; 0 = none */
    uint32_t hz;                        /* card clock for data transfer; written by attach only */
    uint16_t cmd6_ms;                   /* limit of a CMD6 busy: max(10 x [248], 500) */
    uint16_t part_ms;                   /* limit of a partition switch: max(10 x [199], 500) */
    uint8_t  state;                     /* KW_EMMC_ST_* */
    uint8_t  flags;                     /* KW_EMMC_F_* */
    uint8_t  part_cfg;                  /* PARTITION_CONFIG [179] bits 7:3 as read: compared, never written */
    uint8_t  rev;                       /* EXT_CSD_REV [192] */
    uint8_t  width;                     /* 1, 4, 8: in force */
    uint8_t  timing;                    /* KW_MMC_TIMING_*: in force */
    uint8_t  power_class;               /* value written to [187], 0 = default class */
    uint8_t  fails;                     /* re-initialisations that failed in a row */
    uint8_t  trim_mult;                 /* TRIM_MULT [232] */
    uint8_t  device_type;               /* DEVICE_TYPE [196] */
    uint8_t  sleep_exp;                 /* SLEEP_NOTIFICATION_TIME [216]: 10 us x 2^n (rev >= 7) */
    uint8_t  lost;                      /* cache option: a CMD0 dropped acknowledged data; reported once */
};
#define KW_EMMC_ST_NONE     0u          /* not attached (never probed, suspended, removed) */
#define KW_EMMC_ST_READY    1u          /* in transfer state, modes set, user area selected */
#define KW_EMMC_ST_STALE    2u          /* must be re-initialised before the next command */
#define KW_EMMC_ST_QUIET    3u          /* kw_emmc_quiesce() ran: refused until kw_emmc_restart() */
#define KW_EMMC_ST_FAILED   4u          /* re-initialisation failed twice: KW_EIO until resume */
#define KW_EMMC_F_SECTOR    0x01u       /* addresses are sector numbers (OCR bit 30), else byte addresses */
#define KW_EMMC_F_CACHE     0x02u       /* the volatile cache is on */
#define KW_EMMC_F_TRIM      0x04u       /* SEC_FEATURE_SUPPORT bit 4 */
#define KW_EMMC_F_DISCARD   0x08u       /* EXT_CSD_REV >= 6 */
#define KW_EMMC_F_RST_N     0x10u       /* RST_n_FUNCTION [162] == 1 */
#define KW_EMMC_F_NOTIFY    0x20u       /* POWER_OFF_NOTIFICATION [34] was set to 1 */
#define KW_EMMC_F_REL_WR    0x40u       /* WR_REL_PARAM bit 2 (EN_REL_WR) */
#define KW_EMMC_F_DIRTY     0x80u       /* cache option: written since the last flush */

#define KW_MMC_CAP_4BIT     0x01u       /* controller capabilities, set by the driver */
#define KW_MMC_CAP_8BIT     0x02u
#define KW_MMC_CAP_HS       0x04u       /* high-speed timing allowed (cap-mmc-highspeed) */
#define KW_MMC_CAP_HW_RESET 0x08u       /* hw_reset works on this board (cap-mmc-hw-reset) */
#define KW_MMC_CAP_DMA      0x10u       /* internal DMA is in use for aligned buffers */

/* Class part of a host: the FIRST member of every host driver's data (dev->data points at it). */
struct kw_mmc_host {
    kw_drv_mutex_t lock;                /* the device lock: every command sequence runs under it */
    kw_drv_spin_t  irq_lock;            /* driver rules 5 and 7: handler against thread */
    struct kw_drv_wait wait;            /* completion of the running request */
    uint32_t f_max;                     /* highest card clock for this board: max-frequency */
    uint32_t actual_hz;                 /* card clock in force, 0 = stopped; written by set_ios */
    uint16_t max_blocks;                /* most blocks per request, 1 .. 65535; written by the driver */
    uint8_t  caps;                      /* KW_MMC_CAP_* */
    uint8_t  reserved;
    struct kw_emmc_card card;
};

#ifndef KW_MODULE_BUILD
/* Operations through the table of the device: one jump, called by the subsystem only, never exported
 * (thin-layers); same results and contexts. */
static inline __attribute__((always_inline)) int kw_mmc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    return KW_API(dev, struct kw_mmc_ops)->request(dev, req);
}
static inline __attribute__((always_inline)) int kw_mmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    return KW_API(dev, struct kw_mmc_ops)->set_ios(dev, ios);
}
static inline __attribute__((always_inline)) int kw_mmc_card_busy(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_mmc_ops)->card_busy(dev);
}
/* KW_ENOTSUP when the driver has no reset operation. */
static inline __attribute__((always_inline)) int kw_mmc_hw_reset(const struct kw_device *dev)
{
    const struct kw_mmc_ops *ops = KW_API(dev, struct kw_mmc_ops);
    return ops->hw_reset != NULL ? ops->hw_reset(dev) : KW_ENOTSUP;
}
#endif

/* ---- What a host driver calls ---- */
/* Prepare the class part: lock, spinlock, card state "none". Once, first thing in probe. Thread. */
void kw_mmc_host_init(const struct kw_device *dev);
/* Take / release the device lock. Lock: KW_OK, or KW_EISR (not taken): the caller may not block
 * (kw_drv_can_block() is 0: a handler, interrupts masked, before the scheduler). Thread. */
__attribute__((warn_unused_result)) int kw_mmc_host_lock(const struct kw_device *dev);
void kw_mmc_host_unlock(const struct kw_device *dev);
/* Identify and set up the device behind a host whose controller is initialised (end of probe and of
 * resume). Takes the lock itself. After an error it repeats the sequence from CMD0, up to
 * KW_CFG_EMMC_RETRIES times. Needs 900 bytes of stack. KW_OK: the card is ready; KW_ENODEV: no device
 * answers (the driver returns it from probe: "not fitted"); KW_ENOTSUP: SPEC_VERS < 4, a 4K-native
 * device, or no capacity stated; KW_EIO / KW_ETIMEOUT: a device answers but cannot be set up, or the
 * controller does not finish a command; KW_EINVAL: the host refuses the clock or the width; KW_EISR:
 * the caller may not block. Thread. */
int kw_emmc_attach(const struct kw_device *dev);
/* Give the device up before the controller stops (suspend, remove). The caller HOLDS the lock.
 * park != 0 (suspend): flush the cache, send the power-off notification and the sleep command as
 * the options say; KW_OK, or the error of the flush: then the card stays usable and the driver
 * refuses the suspend. park == 0 (remove): never fails. Afterwards the card state is "none". Thread. */
int kw_emmc_detach(const struct kw_device *dev, int park);

#if KW_CFG_DRIVER_MODULES
/* What a loadable host driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_mmc_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

`kw_mmc_host_lock()` is `if (!kw_drv_can_block()) return KW_EISR; return kw_drv_mutex_lock(&h->lock);`.

### 3.2 Consumer API: `include/kw/emmc.h`

`dev` is always the HOST device (`&kw_dev_<label>`, `KW_DT_ALIAS_MMC0`, `KW_DT_PART_<X>_DEVICE`; for a module `kw_dev_find("mmc0")`; INT-12). Built-in code normally
goes through `kw_part_*()` (BC 3.10), whose branch for class `mmc` calls the functions below directly (BC 4.8; thin-layers).

```c
#define KW_EMMC_AREA_USER  0u           /* = kw_partition.hw_part */
#define KW_EMMC_AREA_BOOT1 1u
#define KW_EMMC_AREA_BOOT2 2u

/* Common results of all calls below: KW_EINVAL: area above 2, a boot area the device lacks,
 * [block, block + count) outside the area, NULL buffer, or the device refuses the address; KW_ENODEV:
 * the host device is not ready, or the card was quiesced; KW_EISR: the caller may not block (nothing
 * was sent); KW_EIO / KW_ETIMEOUT: the device or the bus failed after all retries and one
 * re-initialisation (the card is then "stale" or "failed"), also when the device has died: never
 * KW_ENODEV for that; KW_EPERM: the device reports write protection. count 0 returns KW_OK after the
 * checks. All: thread; never a handler, never before the scheduler runs. Stack: 430 bytes, 640 when
 * the call ends in a re-initialisation. A call may take seconds (busy times) and sleeps in between.
 * Calls of several threads are serialised. */

/* Read count blocks of 512 bytes, starting at block of the area, into buf (any alignment). */
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count);
/* Write count blocks. Returns when the device has finished programming and reports no error: with
 * the cache off (default) the data is then on the medium. An interrupted write (power cut) may leave
 * the addressed blocks undefined. With KW_CFG_EMMC_RELIABLE a write of ONE block is sent as a reliable
 * write where the device has EN_REL_WR, whoever calls (kw_part_write() included), and as a plain write
 * where it has not (INT-08). */
int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count);
#if KW_CFG_EMMC_RELIABLE
/* As kw_emmc_write(), with the reliable-write request: after a power cut every block holds either
 * its old or its new content, and the cache is bypassed. KW_ENOTSUP: the device lacks EN_REL_WR.
 * For writes of several blocks, and for a caller that must know: a single block written with
 * kw_emmc_write() is reliable already where the device can. */
int kw_emmc_write_reliable(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf,
                           uint32_t count);
#endif
/* Everything written is on the medium: flushes the cache when KW_CFG_EMMC_CACHE turned it on and
 * something was written since the last flush (limit 30 s), else nothing to do. KW_OK; with the cache
 * option also the error of the flush, and KW_EIO once when a re-initialisation of the device has
 * dropped data that an earlier kw_emmc_write() had acknowledged. */
int kw_emmc_sync(const struct kw_device *dev);
#if KW_CFG_EMMC_ERASE
#define KW_EMMC_ERASE_TRIM    1u        /* the range then reads as ERASED_MEM_CONT (0x00 or 0xFF) */
#define KW_EMMC_ERASE_DISCARD 3u        /* the range may read old data or erased data */
/* Tell the device that the blocks hold no data. KW_ENOTSUP: the device lacks the mode; KW_EINVAL also
 * for a mode other than the two above. */
int kw_emmc_erase(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t mode);
#endif

struct kw_emmc_info {                   /* 32 bytes, no padding */
    uint32_t cid[4];                    /* CID register, cid[3] = bits 127:96; cid[0] bits 7:0 = 0 */
    uint32_t sec_count;                 /* blocks of the user area */
    uint32_t boot_blocks;               /* blocks of each boot area, 0 = none */
    uint32_t clock_hz;                  /* card clock in force */
    uint8_t  ext_csd_rev;               /* EXT_CSD_REV: 5 = 4.41, 6 = 4.5, 7 = 5.0, 8 = 5.1 */
    uint8_t  bus_width;                 /* 1, 4, 8 */
    uint8_t  timing;                    /* KW_MMC_TIMING_* */
    uint8_t  flags;                     /* KW_EMMC_F_* */
};
/* Copy the facts of the attached card. KW_OK; KW_ENODEV. Thread. */
int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info);
/* (thin-layers) Read EXT_CSD with CMD8 into buf: 512 bytes, byte n = index n. Entry of 4.1 (host lock, emmc_enter()).
 * KW_OK; the common results. Thread. */
int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf);
/* (thin-layers) Device status of a CMD13 under the host lock. KW_OK; the common results. Thread. */
int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status);

/* Before a requested reset or power-off: flush the cache, send the power-off notification (option)
 * as the last command, leave the device idle in transfer state with the user area selected, and
 * refuse every later call with KW_ENODEV. The controller keeps running. KW_OK; KW_ENODEV: the host is
 * not ready (nothing to do); KW_EISR; the error of the flush (the card is quiet nevertheless). A card
 * that is "stale" or "failed" is not parked (no command is sent): KW_OK, or with the cache option
 * KW_EIO when acknowledged data may be lost. Thread. */
int kw_emmc_quiesce(const struct kw_device *dev);
/* Undo kw_emmc_quiesce(), or force a re-initialisation from CMD0 (also of a "failed" card). KW_OK;
 * KW_ENODEV: the host is not ready or no card was ever attached; KW_EISR; KW_EIO / KW_ETIMEOUT: the
 * device did not come back. Thread. */
int kw_emmc_restart(const struct kw_device *dev);

/* What kw_part_*() (kw/storage.h) make of a partition on this device (thin-layers: no table): unit 512, area =
 * KW_EMMC_AREA_*, erase_units 0, flags 0. read / write = the calls above, without anything added; erase returns KW_OK and does nothing; sync = kw_emmc_sync(); geometry:
 * count = sec_count or boot_blocks, KW_EINVAL for an area the device lacks, KW_ENODEV for a host that is not ready. */
```

### 3.3 DW MSHC driver: `drivers/mmc/dw_mshc.h`, `dw_mshc_regs.h`

```c
#include "kw/drivers/mmc.h"
#include "kw/dma_map.h"
#define DW_MSHC_DESCS 8u                /* IDMAC descriptors: 8 x 4096 bytes = 64 blocks per request */

struct dw_mshc_data {
    struct kw_mmc_host host;            /* first: the class part */
    struct kw_mmc_req *req;             /* running request, NULL = idle. Shared with the handler */
    uint8_t *buf;                       /* PIO cursor into req->buf */
    uint32_t words;                     /* 32-bit words still to move by PIO */
    uint16_t fifo_depth;                /* words: cfg->fifo_depth */
    uint16_t data_off;                  /* FIFO window: 0x100 or 0x200 */
    uint8_t  phase;                     /* DW_PH_IDLE 0, DW_PH_CMD 1, DW_PH_DATA 2, DW_PH_DONE 3 */
    uint8_t  dma;                       /* 1: the running data phase uses the IDMAC */
    uint8_t  div;                       /* CLKDIV in force */
    uint8_t  state;                     /* bit 0: clocks on; bit 1: descriptor table mapped */
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;                   /* kw_dma_map() of req->buf */
    uint32_t desc_bus;                  /* kw_dma_map() of desc, kept from probe to remove */
    KW_DMA_BUF(desc, DW_MSHC_DESCS * 16u);
#endif
};
/* Bring the controller up (probe, resume, recovery): clocks, resets, FIFO, time-out, interrupt
 * mask, card clock off. Touches hardware only; may run again at any time while no request runs.
 * KW_OK; KW_ENODEV: VERID reads 0x00000000 or 0xFFFFFFFF (no IP answers; the upper half is NOT
 * tested: one vendor's value is 0x5432270A [V]); KW_ENOTSUP: the FIFO is not 32 bits wide
 * (HCON[9:7] != 1); KW_ETIMEOUT: a reset bit did not clear;
 * KW_EINVAL: the rate of clock "ciu" is 0. The clocks are switched on by probe / resume. Thread. */
int dw_mshc_hw_init(const struct kw_device *dev);
```

`dw_mshc_regs.h` (every value [V B 2.2]; `DW_` + the names of the table there). This block, the one of 3.4 and the
generated flag lines of 3.6 are printed with several definitions per line to save space: in the files every `#define`
stands on a line of its own.

```c
#define DW_CTRL 0x00u    #define DW_PWREN 0x04u   #define DW_CLKDIV 0x08u  #define DW_CLKSRC 0x0Cu
#define DW_CLKENA 0x10u  #define DW_TMOUT 0x14u   #define DW_CTYPE 0x18u   #define DW_BLKSIZ 0x1Cu
#define DW_BYTCNT 0x20u  #define DW_INTMASK 0x24u #define DW_CMDARG 0x28u  #define DW_CMD 0x2Cu
#define DW_RESP(n) (0x30u + 4u * (n))             #define DW_MINTSTS 0x40u #define DW_RINTSTS 0x44u
#define DW_STATUS 0x48u  #define DW_FIFOTH 0x4Cu  #define DW_VERID 0x6Cu   #define DW_HCON 0x70u
#define DW_RST_N 0x78u   #define DW_BMOD 0x80u    #define DW_PLDMND 0x84u  #define DW_DBADDR 0x88u
#define DW_IDSTS 0x8Cu   #define DW_IDINTEN 0x90u
#define DW_CTRL_RESET KW_BIT(0)   #define DW_CTRL_FIFO_RESET KW_BIT(1)  #define DW_CTRL_DMA_RESET KW_BIT(2)
#define DW_CTRL_INT_EN KW_BIT(4)  #define DW_CTRL_IDMAC KW_BIT(25)
#define DW_CMD_START KW_BIT(31)   #define DW_CMD_HOLD KW_BIT(29)        #define DW_CMD_UPD_CLK KW_BIT(21)
#define DW_CMD_INIT KW_BIT(15)    #define DW_CMD_STOP_ABORT KW_BIT(14)  #define DW_CMD_WAIT_PRV KW_BIT(13)
#define DW_CMD_WRITE KW_BIT(10)   #define DW_CMD_DATA KW_BIT(9)         #define DW_CMD_CRC KW_BIT(8)
#define DW_CMD_LONG KW_BIT(7)     #define DW_CMD_RESP KW_BIT(6)
#define DW_INT_RE KW_BIT(1)    #define DW_INT_CD KW_BIT(2)    #define DW_INT_DTO KW_BIT(3)   #define DW_INT_TXDR KW_BIT(4)
#define DW_INT_RXDR KW_BIT(5)  #define DW_INT_RCRC KW_BIT(6)  #define DW_INT_DCRC KW_BIT(7)  #define DW_INT_RTO KW_BIT(8)
#define DW_INT_DRTO KW_BIT(9)  #define DW_INT_HTO KW_BIT(10)  #define DW_INT_FRUN KW_BIT(11) #define DW_INT_HLE KW_BIT(12)
#define DW_INT_SBE KW_BIT(13)  #define DW_INT_EBE KW_BIT(15)
#define DW_INT_CMD_ERR  0x00001142u     /* RE | RCRC | RTO | HLE */
#define DW_INT_DATA_ERR 0x0000AA80u     /* DCRC | DRTO | FRUN | SBE | EBE */
#define DW_INT_PIO      0x0000BFFEu     /* INTMASK while PIO words are outstanding: everything but ACD */
#define DW_INT_DMA      0x0000BFCEu     /* without RXDR, TXDR: command phase, IDMAC, after the last word */
#define DW_STATUS_BUSY KW_BIT(9)        #define DW_STATUS_FSM_BUSY KW_BIT(10)
#define DW_STATUS_FIFO_COUNT KW_MASK(29, 17)
#define DW_CLOCK_CMD 0x80202000u        /* start | update_clock_registers_only | wait_prvdata (bit 13 is
                                         * left out while data_busy = 1: a stuck device, 4.11) */
#define DW_VERID_240A 0x240Au           /* from here: FIFO window at 0x200 */
#define DW_HCON_ADDR64 KW_BIT(27)       #define DW_HCON_DATA_WIDTH KW_MASK(9, 7)        /* 1 = 32 bits */
#define DW_BMOD_SWR KW_BIT(0)  #define DW_BMOD_FB KW_BIT(1)  #define DW_BMOD_DE KW_BIT(7)
#define DW_IDSTS_ALL 0x337u    #define DW_IDSTS_FBE KW_BIT(2) #define DW_IDSTS_DU KW_BIT(4) #define DW_IDSTS_CES KW_BIT(5)
#define DW_DES0_OWN KW_BIT(31) #define DW_DES0_CH KW_BIT(4)   #define DW_DES0_FS KW_BIT(3)  #define DW_DES0_LD KW_BIT(2)
#define DW_DES0_DIC KW_BIT(1)
```

### 3.4 DWC_mshc driver: `drivers/mmc/dwcmshc.h`, `dwcmshc_regs.h`

```c
#include "kw/drivers/mmc.h"
#include "kw/dma_map.h"
#define DWCMSHC_ADMA_LINES 4u           /* 4 x 127 blocks = 508 blocks per request */

struct dwcmshc_data {
    struct kw_mmc_host host;            /* first: the class part */
    struct kw_mmc_req *req;             /* running request, NULL = idle. Shared with the handler */
    uint8_t *buf;                       /* PIO cursor */
    uint32_t base_hz;                   /* base clock of the divider: rate of clock "core" */
    uint16_t blocks;                    /* blocks still to move by PIO */
    uint16_t vendor;                    /* offset of the vendor area, 0 = none found */
    uint8_t  phase;                     /* SDH_PH_IDLE 0, SDH_PH_CMD 1, SDH_PH_DATA 2, SDH_PH_DONE 3 */
    uint8_t  dma;                       /* 1: the running data phase uses ADMA2 */
    uint8_t  state;                     /* bit 0: clocks on; bit 1: descriptor table mapped */
    uint8_t  reserved;
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;
    uint32_t tbl_bus;                   /* kw_dma_map() of adma, kept from probe to remove */
    KW_DMA_BUF(adma, DWCMSHC_ADMA_LINES * 8u);
#endif
};
/* Bring the controller up: clock, reset-all, capabilities, vendor area, bus power, status enables,
 * card clock off. Re-runnable. KW_OK; KW_ENODEV: the version register reads 0x0000 or 0xFFFF;
 * KW_ETIMEOUT: reset-all did not clear; KW_EINVAL: clock "core" has rate 0. The clocks are switched on
 * by probe / resume. Thread. */
int dwcmshc_hw_init(const struct kw_device *dev);
```

`dwcmshc_regs.h` (natural widths [V B 2.3]; 8 / 16 / 32-bit accessors of `kw/reg.h`):

```c
#define SDH_ADMA_BLKCNT32 0x00u /* 32 */ #define SDH_BLKSZ 0x04u /* 16 */    #define SDH_BLKCNT 0x06u /* 16 */
#define SDH_ARG 0x08u /* 32 */           #define SDH_XFER_CMD 0x0Cu /* 32: mode | command << 16 */
#define SDH_RESP(n) (0x10u + 4u * (n))   #define SDH_BUF 0x20u /* 32 */      #define SDH_PSTATE 0x24u /* 32 */
#define SDH_HC1 0x28u /* 8 */            #define SDH_PWR 0x29u /* 8 */       #define SDH_CLK 0x2Cu /* 16 */
#define SDH_TOUT 0x2Eu /* 8 */           #define SDH_SWRST 0x2Fu /* 8 */     #define SDH_NIS 0x30u /* 16 */
#define SDH_EIS 0x32u /* 16 */           #define SDH_NIE 0x34u /* 16 */      #define SDH_EIE 0x36u /* 16 */
#define SDH_NSIG 0x38u /* 16 */          #define SDH_ESIG 0x3Au /* 16 */     #define SDH_HC2 0x3Eu /* 16 */
#define SDH_CAPS 0x40u /* 32 */          #define SDH_ADMA_ADDR 0x58u /* 32 */
#define SDH_VENDOR_PTR 0xE8u /* 16 */    #define SDH_VERSION 0xFEu /* 16 */
#define SDH_PS_INHIBIT_CMD KW_BIT(0)  #define SDH_PS_INHIBIT_DAT KW_BIT(1)  #define SDH_PS_DAT0 KW_BIT(20)
#define SDH_HC1_4BIT 0x02u  #define SDH_HC1_HS 0x04u  #define SDH_HC1_ADMA2 0x10u  #define SDH_HC1_8BIT 0x20u
#define SDH_HC1_CD_TEST 0xC0u           /* card-detect test level + select [A] */
#define SDH_CLK_INT_EN 0x0001u  #define SDH_CLK_STABLE 0x0002u  #define SDH_CLK_SD_EN 0x0004u  #define SDH_CLK_PLL_EN 0x0008u
#define SDH_RST_ALL 0x01u   #define SDH_RST_CMD 0x02u   #define SDH_RST_DAT 0x04u
#define SDH_NIS_CMD 0x0001u #define SDH_NIS_XFER 0x0002u #define SDH_NIS_WR_READY 0x0010u
#define SDH_NIS_RD_READY 0x0020u        #define SDH_NIS_ERR 0x8000u
#define SDH_NIE_PIO 0x0033u             /* status and signal enables, PIO */
#define SDH_NIE_DMA 0x0003u             /* ... ADMA2 */
#define SDH_EIE_ALL 0x027Fu             /* error status and signal enables: bits 6:0 and 9 (ADMA) */
#define SDH_EIE_WRITE 0x026Fu           /* the same without Data Timeout Error (bit 4): write requests, D3 */
#define SDH_EIS_CMD_GROUP 0x000Fu       #define SDH_EIS_DAT_GROUP 0x0070u   #define SDH_EIS_ADMA 0x0200u
#define SDH_TM_DMA 0x0001u  #define SDH_TM_BCE 0x0002u  #define SDH_TM_READ 0x0010u  #define SDH_TM_MULTI 0x0020u
#define SDH_CAP_8BIT KW_BIT(18)  #define SDH_CAP_ADMA2 KW_BIT(19)
#define SDH_V_MSHC_CTRL 0x08u /* 8 */   #define SDH_V_EMMC_CTRL 0x2Cu /* 16 */
#define SDH_V_EMMC_CARD_IS_EMMC 0x0001u #define SDH_V_EMMC_RST_N 0x0004u    #define SDH_V_EMMC_RST_N_OE 0x0008u
```

### 3.5 Driver objects (the same lines in both drivers; thin-layers)

```c
const struct kw_mmc_ops dw_mshc_api = {         /* external name: the generated device object points to it */
    .request = dw_mshc_request, .set_ios = dw_mshc_set_ios, .card_busy = dw_mshc_card_busy,
    .hw_reset = dw_mshc_hw_reset,
};
const struct kw_driver kw_drv_dw_mshc = {
    .isr = dw_mshc_isr, .probe = dw_mshc_probe, .remove = dw_mshc_remove,
    .suspend = dw_mshc_suspend, .resume = dw_mshc_resume, .api = &dw_mshc_api,
};
```

`dwcmshc_api` and `kw_drv_dwcmshc` likewise.

### 3.6 Devicetree

`dts/bindings/mmc/dw_mshc.json`:

```json
{
  "compatible": "snps,dw-mshc",
  "driver": "dw_mshc",
  "class": "mmc",
  "exclusive": "emmc-host",
  "bus": "mmc",
  "sources": ["mmc/dw_mshc.c"],
  "header": "mmc/dw_mshc.h",
  "data": "struct dw_mshc_data",
  "isr": true,
  "partition-unit": 512,
  "fields": [
    {"name": "res",        "type": "res", "clock": "biu"},
    {"name": "clk_ciu",    "type": "clk", "clock": "ciu"},
    {"name": "max_hz",     "type": "u32", "prop": "max-frequency", "default": 26000000, "min": 400000, "max": 52000000},
    {"name": "fifo_depth", "type": "u16", "prop": "fifo-depth", "min": 4, "max": 4096},
    {"name": "data_addr",  "type": "u16", "prop": "data-addr", "default": 0, "enum": [0, 256, 512], "hex": true},
    {"name": "bus_width",  "type": "u8",  "prop": "bus-width", "default": 1, "enum": [1, 4, 8]},
    {"name": "flags",      "type": "flags", "width": "u8",
     "bits": [["cap-mmc-highspeed", "HS"], ["cap-mmc-hw-reset", "HW_RESET"], ["kw,internal-dma", "INTERNAL_DMA"]]}
  ],
  "ignore": ["non-removable", "no-sd", "no-sdio", "dmas", "dma-names"],
  "doc": "Synopsys DesignWare Mobile Storage Host (legacy register map). fifo-depth (words) is required."
}
```

`dts/bindings/mmc/dwcmshc.json`:

```json
{
  "compatible": "snps,dwcmshc-sdhci",
  "driver": "dwcmshc",
  "class": "mmc",
  "exclusive": "emmc-host",
  "bus": "mmc",
  "sources": ["mmc/dwcmshc.c"],
  "header": "mmc/dwcmshc.h",
  "data": "struct dwcmshc_data",
  "isr": true,
  "partition-unit": 512,
  "fields": [
    {"name": "res",         "type": "res", "clock": "bus", "optional": true},
    {"name": "clk_core",    "type": "clk", "clock": "core"},
    {"name": "max_hz",      "type": "u32", "prop": "max-frequency", "default": 26000000, "min": 400000, "max": 52000000},
    {"name": "vendor_base", "type": "u16", "prop": "kw,vendor-base", "default": 0, "max": 4092, "hex": true},
    {"name": "bus_width",   "type": "u8",  "prop": "bus-width", "default": 1, "enum": [1, 4, 8]},
    {"name": "power_ctl",   "type": "u8",  "prop": "kw,power-control", "default": 15, "hex": true},
    {"name": "flags",       "type": "flags", "width": "u8",
     "bits": [["cap-mmc-highspeed", "HS"], ["cap-mmc-hw-reset", "HW_RESET"], ["kw,internal-dma", "INTERNAL_DMA"],
              ["kw,card-is-emmc", "CARD_IS_EMMC"], ["kw,force-card-detect", "FORCE_CD"],
              ["kw,clock-pll-enable", "PLL_EN"], ["kw,clock-via-provider", "CLK_PROVIDER"]]}
  ],
  "ignore": ["non-removable", "no-sd", "no-sdio"],
  "doc": "Synopsys DWC_mshc, SDHCI register map, eMMC only. The kw, properties state what the SoC integration does (section 10)."
}
```

Generated `kw/dtcfg/dw_mshc.h` / `dwcmshc.h` (F 9; members wide to narrow):

```c
#define DW_MSHC_F_HS 0x01u   #define DW_MSHC_F_HW_RESET 0x02u   #define DW_MSHC_F_INTERNAL_DMA 0x04u
struct dw_mshc_cfg {                    /* 32 bytes [M] */
    struct kw_res res;                  /* reg 0; clocks "biu" */
    struct kw_clk_ref clk_ciu;          /* clocks "ciu": cclk_in */
    uint32_t max_hz;                    /* max-frequency, default 26000000, 400000..52000000 */
    uint16_t fifo_depth;                /* fifo-depth (words), required, 4..4096 */
    uint16_t data_addr;                 /* data-addr, default 0 = by VERID: 0, 0x100, 0x200 */
    uint8_t  bus_width;                 /* bus-width, default 1: 1, 4, 8 */
    uint8_t  flags;                     /* DW_MSHC_F_* */
};
#define DWCMSHC_F_HS 0x01u            #define DWCMSHC_F_HW_RESET 0x02u  #define DWCMSHC_F_INTERNAL_DMA 0x04u
#define DWCMSHC_F_CARD_IS_EMMC 0x08u  #define DWCMSHC_F_FORCE_CD 0x10u  #define DWCMSHC_F_PLL_EN 0x20u
#define DWCMSHC_F_CLK_PROVIDER 0x40u
struct dwcmshc_cfg {                    /* 32 bytes [M] */
    struct kw_res res;                  /* reg 0; clocks "bus" (may be absent) */
    struct kw_clk_ref clk_core;         /* clocks "core", required: base clock of the divider */
    uint32_t max_hz;                    /* max-frequency */
    uint16_t vendor_base;               /* kw,vendor-base, default 0 = read the pointer at 0xE8 */
    uint8_t  bus_width;                 /* bus-width */
    uint8_t  power_ctl;                 /* kw,power-control, default 0x0F: byte for Power Control (0x29) */
    uint8_t  flags;                     /* DWCMSHC_F_* */
};
```

Example (placeholder numbers, `soc/kwref_arm/soc.dtsi` and a board):

```dts
/* soc.dtsi (as in the working copy; the SDHCI node gains clock-names) */
	emmc_dw: mmc@40005000 {
		compatible = "snps,dw-mshc";
		reg = <0x40005000 0x1000>;
		interrupts = <5 2>;             /* the priority of every device line: DT 4.2, handler stack (INT-04) */
		clocks = <&clkc KWREF_CLK_MMC_BIU>, <&clkc KWREF_CLK_MMC_CIU>;
		clock-names = "biu", "ciu";
		fifo-depth = <128>;
		#address-cells = <1>;           /* for card@0: the generator refuses a child with reg without them */
		#size-cells = <0>;
		status = "disabled";
	};
	emmc_sdhci: mmc@40006000 {
		compatible = "snps,dwcmshc-sdhci";
		reg = <0x40006000 0x1000>;
		interrupts = <6 2>;
		clocks = <&clkc KWREF_CLK_MMC_CIU>;
		clock-names = "core";
		#address-cells = <1>;
		#size-cells = <0>;
		status = "disabled";
	};
/* board.dts */
/ { aliases { mmc0 = &emmc_dw; }; };         /* one name on every board: a module finds the host with kw_dev_find("mmc0") (INT-12) */
&emmc_dw {
	status = "okay";
	bus-width = <8>;
	max-frequency = <52000000>;
	cap-mmc-highspeed;
	non-removable;
	card@0 {
		compatible = "mmc-card";
		reg = <0>;
#include "emmc_partitions.dtsi"         /* one file for the board and its derivatives, see the table below */
	};
};
/* emmc_partitions.dtsi: storage layout 1 of the boot contract (its section 3): slots 1 to 4 in the boot areas */
		partitions {                    /* user area; reg in bytes, multiples of 512 */
			compatible = "fixed-partitions";
			#address-cells = <2>;       /* two cells: a partition may lie above 4 GiB */
			#size-cells = <2>;
			partition@100000 { label = "fs"; kw,index = <8>; reg = <0x0 0x00100000 0x0 0x04000000>; };
		};
		partitions-boot1 {              /* boot area 1 */
			compatible = "fixed-partitions";
			#address-cells = <1>;
			#size-cells = <1>;
			partition@0     { label = "bl1-a"; kw,index = <1>; reg = <0x00000000 0x00010000>; };
			partition@10000 { label = "fw-a";  kw,index = <3>; reg = <0x00010000 0x00070000>; };
		};
		partitions-boot2 {              /* boot area 2 */
			compatible = "fixed-partitions";
			#address-cells = <1>;
			#size-cells = <1>;
			partition@0     { label = "bl1-b"; kw,index = <2>; reg = <0x00000000 0x00010000>; };
			partition@10000 { label = "fw-b";  kw,index = <4>; reg = <0x00010000 0x00070000>; };
		};
```

Addresses, lines and clocks are placeholders of the reference SoC; the four slot places are NOT: they are the boot
contract's (medium code 1: BL1 copies of 0x10000 bytes at byte 0, firmware slots of 0x70000 bytes at 0x10000), and the
updater refuses any other place. They need boot areas of 512 KiB (BOOT_SIZE_MULT >= 4); on a smaller part `kw_part_*()`
answers `KW_EINVAL` at run time. Two address cells generate today (`start` in units of 512 bytes; the review generated a
partition at 8 GiB). [A, not run in this form]: `#include` inside a node is textual in the implemented generator.

**Derived chips, revisions and boards (FRAME 8a).** No shared file changes, with ONE kind of exception that the table
names: behaviour of a controller that this driver does not know yet.

| What differs | Where it is written |
|---|---|
| the other Synopsys host | the derived board disables one node and enables the other. Two labels, two nodes in `soc.dtsi`: the bindings differ in their required clocks, so "the same label with the other `compatible`" is NOT offered (it generated a node without any clock and no message [M]). The generator compiles the other driver; core and consumers are unchanged. Card and partitions are children of the host node: both boards `#include` one `emmc_partitions.dtsi` below their host, so that a change of the layout reaches both (the existing `ref_m3_s/board.dts` repeats the table: it is changed to the include) |
| host at another address, interrupt, clock | node deleted and written again under its label |
| no eMMC at all | node disabled: class, both drivers and the subsystem leave the image (D17), whatever `KW_CFG_EMMC` says |
| an eMMC that the base does not have | node enabled and `KW_CFG_EMMC=1` in the derivative's options; no image file changes (D17) |
| DW: other FIFO depth, older IP (window 0x100), odd window | `fifo-depth`, automatic by the low 16 bits of VERID, `data-addr` |
| narrower wiring, slower board, no high speed | `bus-width`, `max-frequency`, no `cap-mmc-highspeed` |
| RST_n wired / not wired | `cap-mmc-hw-reset` |
| IDMAC / ADMA2 present | `kw,internal-dma` + `KW_CFG_MMC_DMA=1` in the board's options |
| DWC: other vendor base, no reset bits, card-detect pin not tied, PLL enable step, divider in the clock controller, other power code, base clock that is no output of the clock controller | `kw,vendor-base`, no `cap-mmc-hw-reset`, `kw,force-card-detect`, `kw,clock-pll-enable`, `kw,clock-via-provider`, `kw,power-control`, a `fixed-clock` node as clock `core` |
| a silicon revision with a controller erratum; a DW host whose FIFO is not 32 bits wide, whose CLKDIV has another encoding, or which needs a drive / sample phase setting (section 10 items 18 to 20) | NOT without shared files: a flag `snps,erratum-<name>` or a property is appended to `bits` / `fields` of the one binding and tested in the one driver (`cfg->flags`); the derivative's own files then only set it. None is known today and none is invented here; the driver refuses what it can detect (`KW_ENOTSUP` for the FIFO width) |
| another part (capacity, revision, byte addressed with or without SEC_COUNT, no HS52, no boot areas, other power class) | nothing: read from the device |
| other partition layout | the board's own `emmc_partitions.dtsi`; `kw,index` keeps the meaning |
| a third controller IP | own binding (in a directory `bindings/mmc/`; `class` `mmc`, group `emmc-host`) and driver through `KW_EXTRA_ROOTS`; it embeds `struct kw_mmc_host` and calls `kw_emmc_attach()` |

### 3.7 Export lines (thin-layers: they replace `mmc.exp`, `mmc_drv.exp`)

```c
/* subsys/emmc/kw_emmc_storage.c, each line behind its function */
KW_EXPORT_HEADER(mmc, "kw/emmc.h");
KW_EXPORT(mmc, kw_emmc_read);           /* and kw_emmc_write, kw_emmc_sync, kw_emmc_get_info, kw_emmc_get_ext_csd, kw_emmc_get_status */
/* drivers/mmc/mmc_core.c and subsys/emmc/kw_emmc.c */
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(mmc_drv, "kw/drivers/mmc.h");
KW_EXPORT_ATTR(mmc_drv, kw_mmc_driver_register, kw_mmc_driver_register, "uses=kw_driver,kw_mmc_ops,kw_mmc_host");
KW_EXPORT(mmc_drv, kw_mmc_host_init);   /* and kw_mmc_host_lock, kw_mmc_host_unlock, kw_emmc_attach, kw_emmc_detach */
#endif
```

`mmc_core.c` also holds the assertion of BC 3.1 that `struct kw_mmc_ops` fits `kw_api_none[]` (INT-13).

`struct kw_mmc_host` (with `kw_emmc_card` and the size of `kw_mutex_t`) and the table are only in the key of the registration: a module
that USES the eMMC keeps loading when they change. The optional functions `kw_emmc_erase` and
`kw_emmc_write_reliable` have their line in the same group `mmc`, inside the `#if` of their option (13:25: `KW_EXPORT(mmc, kw_emmc_erase);` in `kw_emmc_erase.c`,
`KW_EXPORT(mmc, kw_emmc_write_reliable);` behind its function). `kw_emmc_quiesce` / `_restart` are not exported:
quiescing is the firmware's own business. The two in-tree hosts are built in (a storage host loaded from the
storage it serves cannot start); a host module needs `"data-words"` in its binding (F 9).

### 3.8 Tools and file formats

No new tool and no new file format. Byte layouts on the wire are JEDEC's (B 2.1, 2.5); the simulated card image is plain
RAM of the test (6.1). `kwdtgen.py`, `kwsize.py`, `kwlint.py`, `kwtest.py` are used as they are.

## 4. Algorithms

Notation: `h = dev->data` (`struct kw_mmc_host *`), `c = &h->card`, RCA is the constant 1 (`EMMC_RCA_ARG 0x00010000`).
`emmc_cmd(dev, opcode, arg, flags, &resp0)` fills a `struct kw_mmc_req` on the stack without data phase, calls
`kw_mmc_request()` and copies `resp[0]`. All functions of 4.2 to 4.9 run with the host lock held.

### 4.1 Entry of every consumer call (shape of BC 4.1)

```c
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count)
{
    if (buf == NULL || area > KW_EMMC_AREA_BOOT2) return KW_EINVAL;     /* 1. arguments */
    if (!kw_dev_is_ready(dev)) return KW_ENODEV;                        /* 2. before the lock (zeroed mutex) */
    r = kw_mmc_host_lock(dev);            if (r != KW_OK) return r;     /* 3. KW_EISR is returned */
    r = emmc_enter(dev, area, block, count);                            /* 4. state again, card, range */
    if (r == KW_OK && count != 0u) r = emmc_rw(dev, area, block, buf, count, EMMC_OP_READ);
    kw_mmc_host_unlock(dev);
    return r;
}
static int emmc_enter(dev, area, block, count)
{
    if (!kw_dev_is_ready(dev)) return KW_ENODEV;
    switch (c->state) {
    case KW_EMMC_ST_READY:  break;
    case KW_EMMC_ST_STALE:  r = emmc_reinit(dev); if (r != KW_OK) return r; break;
    case KW_EMMC_ST_FAILED: return KW_EIO;
    default:                return KW_ENODEV;                           /* none, quiet */
    }
    limit = area == 0u ? c->sec_count : c->boot_blocks;
    return (block > limit || count > limit - block) ? KW_EINVAL : KW_OK;   /* limit 0: a missing boot area */
}
```

Invariants. I-LOCK: a command reaches the host only with the lock held, so requests never overlap and the host's
transfer state needs no lock but the handler's spinlock. I-AREA: with the lock free and the state READY, `PARTITION_CONFIG[2:0] == 0`; in
the states STALE and FAILED the next command the device gets is CMD0, which clears the bits.
I-TRAN: with the lock free and state READY the device is in transfer state, not busy, with the modes recorded in `c`.
I-STOP: the driver core sets `KW_DEV_STOPPING` before `suspend` / `remove`, which take the lock: a running call finishes
on live hardware, later ones fail in step 2 or 4. `kw_emmc_attach()` runs while the state is `KW_DEV_STARTING`, so no
consumer can enter.

### 4.2 Small helpers

```c
emmc_status(dev, &st)        = emmc_cmd(dev, 13, EMMC_RCA_ARG, KW_MMC_RSP_R1, &st)
emmc_status_err(st):           if (st & 0x04000000) return KW_EPERM;            /* bit 26 write protect */
                               if (st & 0xC0000000) return KW_EINVAL;           /* 31 out of range, 30 misalign */
                               return (st & 0xFDF90080) ? KW_EIO : KW_OK;       /* all error bits but 15, 13 [A mask] */
emmc_check(dev):               r = emmc_status(dev, &st);  if (r) return r;
                               r = emmc_status_err(st);    if (r) return r;
                               return ((st >> 9) & 15u) == 4u && (st & 0x100u) ? KW_OK : KW_EIO;   /* tran + ready */
emmc_over(t0, t, limit_ms):    /* D7: has the limit passed? t0 = kw_tick_get() at the start, t = microseconds of delays */
    return kw_drv_can_block() ? (uint32_t)(kw_tick_get() - t0) > limit_ms * (uint32_t)KW_CFG_TICK_HZ / 1000u + 1u
                              : t >= limit_ms * 1000u;
emmc_wait_busy(dev, limit_ms): t0 = kw_tick_get();  t = 0;
    while (kw_mmc_card_busy(dev)) {
        if (emmc_over(t0, t, limit_ms)) return KW_ETIMEOUT;
        if (t < 2000u) { kw_drv_udelay(100u); t += 100u; }                      /* short busy: do not give up the CPU */
        else           { kw_drv_sleep(1000u); t += 1000u; }                     /* long busy: sleep; the tick measures */
    }
    return KW_OK;
```

In a thread the kernel's tick decides: a limit L ends not before L and not after L + 4 ticks (rounding at both ends and
the last sleep), at any `KW_CFG_TICK_HZ`. Counting the sleeps instead gave 1,998 ms for a limit of 1,000 ms at 1 kHz and
19,960 ms at 100 Hz [M]. The counted branch serves a raw caller of the helpers that cannot block (none in this area,
3.1); there the time waited is at least `t`. `limit_ms <= 60,000` and `KW_CFG_TICK_HZ <= 10,000` (static assertion in
`kw_emmc_priv.h`) keep both products in 32 bits; the tick difference is taken in 32 bits.
No `KW_MS()` with a run-time value and no 64-bit division anywhere in this area (B 6.5).

### 4.3 Switch (CMD6)

```c
emmc_sw(dev, arg, limit_ms):                                    /* one CMD6 and its busy phase */
    r = emmc_cmd(dev, 6, arg, KW_MMC_RSP_R1B, NULL);            if (r) return r;
    return emmc_wait_busy(dev, limit_ms);                       /* no CMD13 while busy [V B 2.5.3] */
emmc_switch_start(dev, index, value, limit_ms) = emmc_sw(dev, 0x03000000u | (index << 16) | (value << 8), limit_ms)   /* write byte */
emmc_switch(dev, index, value, limit_ms):
    r = emmc_switch_start(dev, index, value, limit_ms);         if (r) return r;
    return emmc_check(dev);                                     /* SWITCH_ERROR is bit 7 of the mask: KW_EIO */
emmc_area_set(dev, area):      r = emmc_sw(dev, 0x01B30000u | (area << 8), c->part_ms);     /* set bits of [179] (D10) */
                               return r ? r : emmc_check(dev);
emmc_area_clear(dev):          r = emmc_sw(dev, 0x02B30700u, c->part_ms);                   /* clear bits 2:0 of [179] */
                               return r ? r : emmc_check(dev);
```

Written with the write-byte mode: only 185 HS_TIMING, 183 BUS_WIDTH, 187 POWER_CLASS, and with their options 33
CACHE_CTRL, 32 FLUSH_CACHE, 34 POWER_OFF_NOTIFICATION, 175 ERASE_GROUP_DEF: all volatile. 179 PARTITION_CONFIG is reached
only through the two bit-mode functions, which name bits 2:0. There is no generic "write EXT_CSD byte" call:
the one-time-programmable bytes (B 2.5.2) cannot be reached.

### 4.4 Identification (shared by attach and re-initialisation; no data phase)

```c
struct emmc_id { uint32_t legacy_hz; uint32_t csd_blocks; };    /* out of CMD9; on the caller's stack, never in c */
emmc_identify(dev, id):
    if (h->actual_hz != 0u)                                     /* a re-initialisation or a repeat: the device may still */
        (void)emmc_wait_busy(dev, c->cmd6_ms ? max(c->cmd6_ms, c->part_ms) : 2600u);   /* be busy from a failed CMD6 */
    if (h->caps & KW_MMC_CAP_HW_RESET) (void)kw_mmc_hw_reset(dev);      /* obeyed only if [162] == 1; ends a stuck busy */
    ios = { .clock_hz = 400000, .bus_width = 1, .timing = KW_MMC_TIMING_LEGACY, .power = KW_MMC_POWER_ON };
    r = kw_mmc_set_ios(dev, &ios);                              if (r) return r;       /* the one call that may find busy */
    kw_drv_sleep(1000);                                         /* >= 1 ms, >= 74 clocks (185 us at 400 kHz) */
    r = emmc_cmd(dev, 0, 0, KW_MMC_RSP_NONE | KW_MMC_F_INIT, NULL);     if (r) return r;
    kw_drv_udelay(100);                                         /* >= 8 clocks */
    t0 = kw_tick_get();
    for (t = 0, seen = 0; ; t += 10000u) {                      /* CMD1, same argument, until bit 31 */
        q = { .opcode = 1, .arg = 0x40FF8080, .flags = KW_MMC_RSP_R3 };  r = kw_mmc_request(dev, &q);
        if (r == KW_OK) { seen = 1;  if (q.resp[0] & 0x80000000u) break; }
        else if (seen || q.err != KW_MMC_ERR_RSP_TIMEOUT) return r;     /* CRC, controller fault, a device that fell silent */
        if (emmc_over(t0, t, seen ? 1000u : 50u))               /* ready within 1 s [V]; supply ramp <= 35 ms [V] */
            return seen ? KW_ETIMEOUT : KW_ENODEV;              /* KW_ENODEV only here: never any response */
        kw_drv_sleep(10000);
    }
    sector = (q.resp[0] & 0x40000000u) ? KW_EMMC_F_SECTOR : 0;  /* address unit from the OCR, never from the size */
    CMD2  arg 0            R2:  cid[0] &= 0xFFFFFF00u (undefined bits, 3.1).  Attach: c->cid[] = cid[], c->flags = sector.
          Re-initialisation (state STALE): cid[] or sector differ from c = KW_EIO (another device answered)
    CMD3  arg EMMC_RCA_ARG R1
    CMD9  arg EMMC_RCA_ARG R2 -> csd[]:  if (((csd[3] >> 26) & 15u) < 4u) return KW_ENOTSUP;    /* SPEC_VERS [125:122] */
          id->legacy_hz  = (csd[3] & 0xFFu) == 0x32u ? 26000000 : 20000000;                     /* TRAN_SPEED [103:96] */
          bl = (csd[2] >> 16) & 15u;                                                            /* READ_BL_LEN [83:80] */
          id->csd_blocks = bl < 9u ? 0u : ((((csd[2] & 0x3FFu) << 2) | (csd[1] >> 30)) + 1u)    /* C_SIZE [73:62] + 1 */
                                          << (((csd[1] >> 15) & 7u) + bl - 7u);                 /* C_SIZE_MULT [49:47] + 2 - 9 */
    ios.clock_hz = min(h->f_max, id->legacy_hz);  r = kw_mmc_set_ios(dev, &ios);       if (r) return r;
    CMD7  arg EMMC_RCA_ARG R1
    return emmc_check(dev);                                     /* state tran */
```

A pre-idle CMD0 (0xF0F0F0F0), boot mode and CMD16 are never used. What an earlier stage left (any width, timing,
selected area, a streaming boot mode) is ended by the controller reset of `hw_init` and CMD0; only a device left in
HS200 / HS400 at 1.8 V would rely on the untested assumption of B 2.5.1 (section 10 item 9).

Busy at entry (a re-initialisation, or a repeat of attach; at the first attach the card clock is off). After a failed
CMD6 the device may hold DAT0 low for up to its switch time: the wait lets it finish, so the clock of a healthy device is
never changed while it is busy. A device stuck in its programming state does not finish: RST_n ends that where the board
has the pin and [162] is 1; otherwise the clock is changed and CMD0 is sent while DAT0 is low. This is the one exception
of 3.1 `set_ios`; the DW driver then issues its clock command without `wait_prvdata` (4.11), and the card model allows
exactly this sequence and nothing else (6.1).

### 4.5 EXT_CSD and mode selection (attach only)

```c
__attribute__((noinline))
static int emmc_ext_csd(const struct kw_device *dev, const struct emmc_id *id, int verify)   /* the only 512-byte frame */
{
    uint8_t e[512];
    struct kw_mmc_req q = { .opcode = 8, .flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ, .buf = e, .blocks = 1, .timeout_ms = 1000 };
    r = kw_mmc_request(dev, &q);          if (r) return r;
    r = emmc_status_err(q.resp[0]);       if (r) return r;
    sec = e[212] | e[213] << 8 | e[214] << 16 | (uint32_t)e[215] << 24;
    if (sec == 0u && !(c->flags & KW_EMMC_F_SECTOR)) sec = id->csd_blocks;     /* byte addressed, <= 2 GiB: size from the CSD [V] */
    if (verify)                           /* second read, on the new width: BUS_WIDTH cannot be read back */
        return (e[192] == c->rev && e[196] == c->device_type && sec == c->sec_count &&
                (e[179] & 0xF8u) == c->part_cfg) ? KW_OK : KW_EIO;
    if (sec == 0u || e[61] == 1u) return KW_ENOTSUP;           /* no capacity stated; 4K-native device */
    c->rev = e[192];  c->device_type = e[196];  c->sec_count = sec;  c->part_cfg = e[179] & 0xF8u;
    c->boot_blocks = c->rev >= 3u ? e[226] * 256u : 0u;         /* 128 KiB units */
    c->cmd6_ms = max(c->rev >= 6u ? e[248] * 10u : 0u, 500u);   c->part_ms = max(e[199] * 10u, 500u);
    c->trim_mult = e[232];  c->sleep_exp = min(e[216], 23u);
    c->flags |= (e[231] & 0x10u ? KW_EMMC_F_TRIM : 0) | (c->rev >= 6u ? KW_EMMC_F_DISCARD : 0)
              | (e[162] == 1u ? KW_EMMC_F_RST_N : 0) | (e[166] & 4u ? KW_EMMC_F_REL_WR : 0);
    hs = (h->caps & KW_MMC_CAP_HS) && (c->device_type & 3u);
    c->timing = hs ? KW_MMC_TIMING_HS : KW_MMC_TIMING_LEGACY;
    c->hz = min(h->f_max, hs ? ((c->device_type & 2u) ? 52000000 : 26000000) : id->legacy_hz);   /* the ONLY write of c->hz */
    c->width = widest of {8, 4, 1} that h->caps allows;        /* the driver set the caps from bus-width */
    row = c->hz > 26000000 ? 0u : 1u;     sh = c->width == 8 ? 4u : 0u;     /* [202] / [200]: 52 MHz at 3.6 V / 1.95 V, */
    c->power_class = c->width == 1 ? 0u                                     /* [203] / [201]: 26 MHz; VCCQ unknown [A]: */
                   : max((e[202 + row] >> sh) & 15u, (e[200 + row] >> sh) & 15u);   /* the nibble of EACH row, then the larger */
    return KW_OK;
}
emmc_select_modes(dev):                    /* attach, and replayed by re-initialisation: reads c, writes nothing of it */
    ios = { h->actual_hz, 1, LEGACY, ON };                      /* what emmc_identify() left */
    if (c->timing == KW_MMC_TIMING_HS) {
        r = emmc_switch_start(dev, 185, 1, c->cmd6_ms);         if (r) return r;
        ios.timing = KW_MMC_TIMING_HS;  ios.clock_hz = c->hz;   r = kw_mmc_set_ios(dev, &ios);  if (r) return r;
        r = emmc_check(dev);                                    if (r) return r;       /* CMD13 at the new timing */
    } else { ios.clock_hz = c->hz; r = kw_mmc_set_ios(dev, &ios); if (r) return r; }
    if (c->power_class) { r = emmc_switch(dev, 187, c->power_class, c->cmd6_ms);  if (r) return r; }
    if (c->width > 1) {
        r = emmc_switch_start(dev, 183, c->width == 8 ? 2 : 1, c->cmd6_ms);     if (r) return r;
        ios.bus_width = c->width;  r = kw_mmc_set_ios(dev, &ios);               if (r) return r;
        r = emmc_check(dev);                                    if (r) return r;
    }
    return emmc_features(dev);             /* options: [175] = 1 (ERASE), [34] = 1 (NOTIFY, rev >= 6), [33] = 1 (CACHE) */
kw_emmc_attach(dev):
    r = kw_mmc_host_lock(dev);             if (r) return r;     /* KW_EISR */
    for (try = 0; ; try++) {
        struct emmc_id id;
        memset(c, 0);  r = emmc_identify(dev, &id);
        if (r == KW_OK) r = emmc_ext_csd(dev, &id, 0);
        if (r == KW_OK) r = emmc_select_modes(dev);
        if (r == KW_OK && c->width > 1) r = emmc_ext_csd(dev, &id, 1);
        if (r == KW_OK || r == KW_ENODEV || r == KW_ENOTSUP || r == KW_EINVAL || try >= KW_CFG_EMMC_RETRIES) break;
    }                                      /* a repeat starts at CMD0: one CRC error must not fail a probe (D8) */
    c->state = r == KW_OK ? KW_EMMC_ST_READY : KW_EMMC_ST_NONE;
    if (r != KW_OK) { ios = { 0, 1, LEGACY, KW_MMC_POWER_OFF }; (void)kw_mmc_set_ios(dev, &ios); }
    unlock;  return r;
```

`c->hz` is the clock of the data mode and never the legacy clock: `emmc_identify()` hands the legacy rate and the CSD
capacity to attach in `struct emmc_id`; a re-initialisation has its own, unused one (8 B of stack) and programs the
remembered `c->hz`. So the card clock after any re-initialisation equals the one after probe and is never above
`max-frequency` (the previous revision programmed the legacy rate there [M]: 25 MHz instead of 50, and 25 MHz on a board
limited to 12 MHz). No fall-back to a narrower width: a width
that the devicetree states and that fails the comparison is a board fault and must be seen (`KW_EIO`, device FAILED).
Attach costs at most `KW_CFG_EMMC_RETRIES + 1` times its sequence; "no device" (50 ms) is never repeated.
`emmc_features()` with the cache: only when `rev >= 6` and CACHE_SIZE [252:249] != 0 (its "has cache" bit is computed in
`emmc_ext_csd()` into `KW_EMMC_F_CACHE`, which then means "to be switched on" until the switch succeeded).

### 4.6 Read and write

```c
emmc_rw(dev, area, block, buf, count, op):
    if (area) { r = emmc_area(dev, area);  if (r) return r; }           /* nothing was transferred */
    while (count != 0u && r == KW_OK) {
        n = min(count, h->max_blocks);
        r = emmc_chunk(dev, area, block, buf, n, op);
        block += n;  buf += n * 512u;  count -= n;
    }
    if (area) {                                                         /* I-AREA */
        r2 = c->state == KW_EMMC_ST_READY ? emmc_area_clear(dev) : KW_EIO;
        if (r2) { c->state = KW_EMMC_ST_STALE;  r2 = emmc_reinit(dev); }        /* CMD0 clears the bits */
        if (r == KW_OK) r = r2;                                         /* the transfer itself was good */
    }
    return r;
emmc_area(dev, area):                                   /* select a boot area; one repeat after a re-initialisation */
    for (i = 0; ; i++) {
        r = emmc_area_set(dev, area);                   if (r == KW_OK) return KW_OK;
        c->state = KW_EMMC_ST_STALE;                    /* the selected area is unknown: CMD0 restores I-AREA */
        if (emmc_reinit(dev) != KW_OK || i != 0) return r;
    }

emmc_xfer(dev, block, buf, n, op):                      /* one attempt of one chunk */
    rel  = op == EMMC_OP_WRITE_REL;
    addr = (c->flags & KW_EMMC_F_SECTOR) ? block : block * 512u;        /* byte addressed parts are <= 2 GiB */
    if (n > 1u || rel) { r = emmc_cmd(dev, 23, n | (rel ? 0x80000000u : 0u), KW_MMC_RSP_R1, &st);
                         if (r) return r;  r = emmc_status_err(st);  if (r) return r; }
    q = { .arg = addr, .buf = buf, .blocks = n,                         /* directly after CMD23: nothing between */
          .opcode = op == EMMC_OP_READ ? (n > 1u ? 18 : 17) : ((n > 1u || rel) ? 25 : 24),
          .flags  = KW_MMC_RSP_R1 | (op == EMMC_OP_READ ? KW_MMC_DATA_READ : KW_MMC_DATA_WRITE),
          .timeout_ms = op == EMMC_OP_READ ? min(1000 + 100 * n, 65535) : min(3000 + 600 * n, 65535) };
    if (op == EMMC_OP_WRITE) c->flags |= cache_on ? KW_EMMC_F_DIRTY : 0;        /* cache option, KW_EMMC_F_CACHE in force */
    r  = kw_mmc_request(dev, &q);
    r2 = emmc_status_err(q.resp[0]);       /* this R1, or 0 (3.1). An address error comes in it, and then NO data follows: */
    if (r2 == KW_EINVAL || r2 == KW_EPERM) /* the host can only report a data time-out, which must not start the ladder */
        return emmc_recover(dev) == KW_OK ? r2 : KW_EIO;
    if (r) return r;                       if (r2) return r2;
    if (op != EMMC_OP_READ) { r = emmc_wait_busy(dev, min(2000 + 500 * n, 60000));  if (r) return r; }
    return emmc_check(dev);                /* errors of the programming appear only here [V B 2.5.5] */
emmc_chunk(dev, area, block, buf, n, op):
    for (try = 0, renewed = 0; ; try++) {
        r = emmc_xfer(dev, block, buf, n, op);
        if (r == KW_OK || r == KW_EINVAL || r == KW_EPERM) return r;    /* a retry cannot help */
        if (emmc_recover(dev) == KW_OK && try < KW_CFG_EMMC_RETRIES) continue;
        if (renewed) { c->state = KW_EMMC_ST_STALE; return r; }
        if (emmc_reinit(dev) != KW_OK) return r;                        /* state STALE or FAILED */
        if (area && emmc_area(dev, area) != KW_OK) return r;            /* READY with I-AREA, or STALE / FAILED */
        renewed = 1;  try = KW_CFG_EMMC_RETRIES - 1;                    /* exactly one more attempt */
    }
```

`emmc_area()`: when the switch TO the area fails, the selected area is unknown: the state becomes STALE and the card is
re-initialised at once (CMD0 clears the access bits and restores I-AREA); then the switch is tried once more, so one
transient error on the CMD6 or on its CMD13 does not fail the call. The firmware slots of storage layout 1 lie in the boot
areas and the updater switches for every block: without the repeat 381 of 2,430 boot-area calls failed in a campaign of
single faults, against 0 of 3,570 in the user area [M]. When the switch BACK fails the transfer itself was good: the
result is that of the re-initialisation. A card that a chunk left STALE gets no CMD6: it is re-initialised at once.
An address or protection error of the device is not retried: it is read from the R1 of the data command, because the
device then sends or takes no data and the host can only report a time-out (after 0.32 s on DW at 52 MHz, at the software
limit on SDHCI). `emmc_enter()` has checked the range before, so this path means that device and EXT_CSD disagree.
With `KW_CFG_EMMC_RELIABLE` `kw_emmc_write()` chooses the operation itself, under the host lock and after `emmc_enter()` (INT-08): `op = (count == 1u && (c->flags & KW_EMMC_F_REL_WR)) ?
EMMC_OP_WRITE_REL : EMMC_OP_WRITE` (CMD23 with bit 31 + CMD25 instead of CMD24); without the option `op` is the constant `EMMC_OP_WRITE`. So the partition layer calls `kw_emmc_write()` and
knows nothing of it, and no caller has to try twice. A request moves at most `h->max_blocks`
A retried write repeats the whole chunk: blocks of the failed attempt are undefined until then ([V]; a reliable write
leaves each one old or new). Worst case of one call: `(RETRIES + 2)` attempts and one re-initialisation per chunk.

### 4.7 Recovery and re-initialisation

```c
emmc_recover(dev):                         /* the host already cleaned the controller (3.1 request) */
    for (i = 0; i < 3; i++) {
        if (emmc_status(dev, &st) != KW_OK) continue;                   /* latched errors are read and dropped */
        s = (st >> 9) & 15u;
        if (s == 5u || s == 6u) (void)emmc_cmd(dev, 12, 0, KW_MMC_RSP_R1B, NULL);  /* data / rcv: stop. Illegal in tran */
        if (emmc_wait_busy(dev, 60000) != KW_OK) return KW_ETIMEOUT;    /* stuck in prg: only a reset helps */
        if (emmc_status(dev, &st) == KW_OK && ((st >> 9) & 15u) == 4u && (st & 0x100u)) return KW_OK;
    }
    return KW_EIO;
emmc_reinit(dev):                          /* from CMD0, no data transfer, no 512-byte buffer */
    struct emmc_id id;                     /* filled and not used: c->hz and c->sec_count stay */
    if (c->fails >= 2u) { c->state = KW_EMMC_ST_FAILED; return KW_EIO; }
    emmc_save_cache(dev);                  /* cache option: flush before CMD0, or remember the loss (4.8) */
    c->state = KW_EMMC_ST_STALE;
    r = emmc_identify(dev, &id);           /* compares CID and address unit; writes no member of c */
    if (r == KW_OK) r = emmc_select_modes(dev);                         /* replays clock, timing, class, width, features */
    if (r == KW_ENODEV) r = KW_EIO;        /* the device WAS there: "not fitted" is no answer for a consumer (D8) */
    if (r == KW_OK) { c->state = KW_EMMC_ST_READY; c->fails = 0; }
    else if (++c->fails >= 2u) c->state = KW_EMMC_ST_FAILED;
    return r;
```

In this path `emmc_identify()` compares the CID (without the undefined bits 7:0) and the address unit instead of storing
them (a difference = `KW_EIO`: the cached geometry would be wrong), and it waits for the end of a busy phase before it
touches the clock (4.4). All volatile settings are replayed because CMD0 dropped them [V B 6.4]; `c->hz` is the value of
attach, so `h->actual_hz` after a re-initialisation equals the value before it. A FAILED card answers
`KW_EIO` until `resume` or `kw_emmc_restart()`; the host device itself stays READY.

### 4.8 Sync, detach, quiesce, restart, suspend, resume

```c
/* The first three exist with KW_CFG_EMMC_CACHE; without it they are "return KW_OK" / nothing, 0 B. */
emmc_flush(dev):  if (c->lost) { c->lost = 0;  return KW_EIO; }         /* a CMD0 dropped acknowledged data: said once */
                  if (!(c->flags & KW_EMMC_F_DIRTY)) return KW_OK;      /* nothing written since the last flush */
                  r = emmc_switch(dev, 32, 1, 30000);   if (r == KW_OK) c->flags &= ~KW_EMMC_F_DIRTY;   return r;
emmc_save_cache(dev):                                                   /* before the CMD0 of every re-initialisation */
                  if ((c->flags & KW_EMMC_F_DIRTY) && emmc_switch(dev, 32, 1, 30000) != KW_OK) c->lost = 1;
                  c->flags &= ~KW_EMMC_F_DIRTY;                         /* flushed, or lost and remembered */
emmc_unsaved(c):  r = (c->lost || (c->flags & KW_EMMC_F_DIRTY)) ? KW_EIO : KW_OK;       /* a card that is not READY */
                  c->lost = 0;  c->flags &= ~KW_EMMC_F_DIRTY;  return r;
kw_emmc_sync:     entry as 4.1 (area 0, count 0; a STALE card is re-initialised there);  r = emmc_flush(dev)
emmc_park(dev, sleep):   /* READY only; sleep = KW_CFG_EMMC_SLEEP and suspend */
                  r = emmc_flush(dev);                                  if (r) return r;
                  if (c->flags & KW_EMMC_F_NOTIFY) {                    /* option. emmc_switch_start(): NO CMD13 afterwards, */
                      v = sleep && c->rev >= 7 ? 4 : 2;                 /* because any command sets [34] back to 1 [V] */
                      r = emmc_switch_start(dev, 34, v, v == 4 ? min((1u << c->sleep_exp) / 100u + 1u, 60000u)  /* 10 us x 2^[216] */
                                                              : max(c->cmd6_ms, 1000));
                      if (r != KW_OK) return KW_OK;                     /* refused or still busy: send nothing more */
                  }
                  if (sleep) {
                      (void)emmc_cmd(dev, 7, 0, KW_MMC_RSP_NONE, NULL);                 /* deselect -> stby */
                      (void)emmc_cmd(dev, 5, EMMC_RCA_ARG | 0x8000u, KW_MMC_RSP_R1B, NULL);
                      (void)emmc_wait_busy(dev, 1000); }                                /* S_A_TIMEOUT <= 0.84 s [V] */
                  return KW_OK;
kw_emmc_detach(dev, park):  r = !park ? KW_OK : c->state == KW_EMMC_ST_READY ? emmc_park(dev, 1) : emmc_unsaved(c);
                  if (r == KW_OK || !park) c->state = KW_EMMC_ST_NONE;   return r;
kw_emmc_quiesce:  if (!kw_dev_is_ready(dev)) return KW_ENODEV;          /* before the lock: a host never probed has a zeroed mutex */
                  r = lock;                                             if (r) return r;
                  r = c->state == KW_EMMC_ST_READY ? emmc_park(dev, 0) : emmc_unsaved(c);
                  if (c->state != KW_EMMC_ST_NONE) c->state = KW_EMMC_ST_QUIET;   unlock;  return r;
kw_emmc_restart:  if (!kw_dev_is_ready(dev)) return KW_ENODEV;
                  r = lock;                                             if (r) return r;
                  if (c->state == KW_EMMC_ST_NONE) r = KW_ENODEV;
                  else { c->fails = 0; c->state = KW_EMMC_ST_STALE; r = emmc_reinit(dev); }   unlock;  return r;
```

Cache (option). A plain write sets `KW_EMMC_F_DIRTY`, a successful flush clears it, and `sync` sends no command when
nothing is dirty. CMD0 empties the volatile cache [V]: a re-initialisation therefore tries a flush first (it fails at
once on a silent device and may take the flush limit on a busy one) and otherwise sets `c->lost`, which makes the next
`sync`, quiesce or suspend return `KW_EIO` exactly once. So "KW_OK from `kw_emmc_sync()`" means that everything
acknowledged since the previous `KW_OK` is stored; the previous revision returned `KW_OK` after such a loss [M].
Notification (option). The value is written as the LAST command of a quiesce; before a sleep, value 4 is followed only by
CMD7 (deselect) and CMD5, the sleep sequence of the standard: that this pair does not cancel the notification is [A]
(section 10 item 13). A limit that passes is not an error of the caller, but then nothing more is sent to the busy device.

Host drivers (`x` = `dw_mshc` / `dwcmshc`; `x_stop()` = interrupts of the IP masked and causes cleared under
`h->irq_lock`, card clock off):

```c
x_probe(dev):   kw_mmc_host_init(dev);  h->f_max = cfg->max_hz;  h->max_blocks = 256;
                h->caps = (width >= 4 ? KW_MMC_CAP_4BIT : 0) | (width == 8 ? KW_MMC_CAP_8BIT : 0) | flag bits HS, HW_RESET;
                return x_start(dev);
x_resume(dev):  return x_start(dev);
x_start(dev):   r = x_clocks_on(dev);                           if (r) return r;
                r = x_hw_init(dev);                             /* KW_ENODEV: no IP answers */
                if (r == KW_OK) r = x_dma_setup(dev);           /* option: maps the table ONCE (state bit 1), sets CAP_DMA,
                                                                 * selects the DMA mode again after the reset of hw_init */
                if (r == KW_OK) r = kw_emmc_attach(dev);        /* KW_ENODEV: no device */
                if (r != KW_OK) { x_stop(dev); x_dma_teardown(dev); x_clocks_off(dev); }       /* rule 4 */
                return r;
x_suspend(dev): r = kw_mmc_host_lock(dev);                      if (r) return r;
                r = kw_emmc_detach(dev, 1);
                if (r == KW_OK) { x_stop(dev); x_clocks_off(dev); }
                kw_mmc_host_unlock(dev);  return r;             /* an error refuses the suspend; the card stays READY */
x_remove(dev):  if (kw_mmc_host_lock(dev) == KW_OK) { (void)kw_emmc_detach(dev, 0); x_stop(dev); x_dma_teardown(dev);
                x_clocks_off(dev); kw_mmc_host_unlock(dev); }   /* also correct after a failed resume (state NONE) */
```

Balance on every path: `x_clocks_on()` / `x_clocks_off()` are guarded by bit 0 and `x_dma_setup()` / `x_dma_teardown()`
by bit 1 of `d->state`. So a resume does not map the descriptor table a second time (the previous revision did [M]: two
live mappings, a violation of `kw/dma_map.h`), a failed resume followed by `remove` neither unmaps it twice nor disables
a clock twice, and a suspend keeps the mapping: the table lies in the driver data and the hardware is stopped.

### 4.9 What the firmware leaves for kw-rom / kw-bl1 and what it may find

Before a REQUESTED reset the reset path calls `kw_storage_sync_all()` (BC 3.10; INT-01), which quiesces every eMMC with `kw_emmc_quiesce()`: cache flushed, power-off
notification sent if in use, device idle in transfer state, user area selected, no command running. After an UNEXPECTED
reset (watchdog, fault) the device is in whatever state the cut found it: the user area is selected unless the reset hit
the few commands of one boot-area call (I-AREA), a write in flight may be undefined, and the bus may be 8-bit HS; a next
stage that starts with CMD0 at 400 kHz (the JEDEC start) recovers all of it, because every setting this firmware makes is
volatile (types P and C of B 2.5.2). No CMD6 of this firmware names a non-volatile bit: byte 179, the only
one with such bits that it touches, is changed with set-bits / clear-bits on its volatile bits 2:0 (D10); what a device
does inside for that is not known (section 10 item 12). With the notification option [34] is 2 after a quiesce, because
nothing is sent after it. What the firmware may find: anything;
it assumes nothing and starts with a controller reset and CMD0 (4.4).

### 4.10 EXT_CSD and status (thin-layers: they replace the file face; `kw_emmc_file.c` is gone)

`kw_emmc_get_ext_csd(dev, buf)`: entry of 4.1 with area 0, block 0, count 0, then the CMD8 routine of attach straight into `buf` (any alignment). `kw_emmc_get_status(dev, status)`: the same entry, then `emmc_status()` of 4.2.

### 4.11 DW MSHC (`dw_mshc.c`); `b = cfg->res.base`, `d = dev->data`

```c
dw_mshc_hw_init(dev):                              /* merged order of B 2.2 sequence 1 */
    v = rd32(b + DW_VERID);                        if (v == 0u || v == 0xFFFFFFFFu) return KW_ENODEV;      /* no IP answers.
                                                    * The upper half is NOT tested: one vendor's part reads 0x5432270A [V] */
    if (KW_FIELD_GET(DW_HCON_DATA_WIDTH, rd32(b + DW_HCON)) != 1u) return KW_ENOTSUP;      /* PIO moves 32-bit words */
    d->data_off = cfg->data_addr ? cfg->data_addr : ((v & 0xFFFFu) < DW_VERID_240A ? 0x100 : 0x200);
    d->fifo_depth = cfg->fifo_depth;               if (kw_clk_get_rate(&cfg->clk_ciu) == 0) return KW_EINVAL;
    wr32(b + DW_PWREN, 1);  kw_drv_sleep(1000);    /* power output pin; the ramp time is the board's [A] */
    wr32(b + DW_CTRL, 7);                          /* controller + FIFO + DMA reset; needs a running cclk_in */
    if (dw_poll(b + DW_CTRL, 7, 0) != KW_OK) return KW_ETIMEOUT;           /* dw_poll: 10 x kw_reg_poll32(.., 1000) */
    wr32(b + DW_RINTSTS, 0xFFFFFFFF);  wr32(b + DW_INTMASK, 0);            /* two separate writes */
    wr32(b + DW_TMOUT, 0xFFFFFFFF);
    half = d->fifo_depth / 2u;                     /* TX_WMark = depth/2, RX_WMark = depth/2 - 1 */
    wr32(b + DW_FIFOTH, ((half % 8u == 0u ? 2u : 0u) << 28) | ((half - 1u) << 16) | half);
    wr32(b + DW_CLKENA, 0);  wr32(b + DW_CLKSRC, 0);  r = dw_clock_cmd(dev);  if (r) return r;
    d->div = 0;  h->actual_hz = 0;                 /* card clock off; a clock command after every controller reset */
    wr32(b + DW_CTYPE, 0);  wr32(b + DW_RST_N, 1); /* RST_n released */
    wr32(b + DW_CTRL, DW_CTRL_INT_EN);             /* bits 25 and 5 are 0: PIO. INTMASK stays 0 while idle */
    return KW_OK;
dw_issue(dev, cw):                                 /* the ONLY place that sets start_cmd; RINTSTS.HLE is clear at entry */
    for (i = 0; i < 3; i++) {
        wr32(b + DW_CMD, cw);  r = dw_poll(b + DW_CMD, DW_CMD_START, 0);
        if (rd32(b + DW_RINTSTS) & DW_INT_HLE) { wr32(b + DW_RINTSTS, DW_INT_HLE);  continue; }   /* dropped: again [V] */
        if (r == KW_OK) return KW_OK;              /* taken. No HLE and still set: stuck, try again */
    }
    return KW_ETIMEOUT;
dw_clock_cmd(dev):                                 /* B 2.2 sequence 2: no Command Done ever comes */
    wr32(b + DW_RINTSTS, DW_INT_HLE);
    return dw_issue(dev, (rd32(b + DW_STATUS) & DW_STATUS_BUSY) ? DW_CLOCK_CMD & ~DW_CMD_WAIT_PRV : DW_CLOCK_CMD);
                                                   /* Step 1 of the sequence, "wait for data_busy = 0", is the core's
                                                    * (I-TRAN, 4.4). Busy here = identification of a stuck device:
                                                    * then without wait_prvdata, as after a reset [A, item 21] */
dw_mshc_set_ios(dev, ios):
    if (ios->bus_width > cfg->bus_width) return KW_EINVAL;
    if (ios->power == KW_MMC_POWER_OFF || ios->clock_hz == 0) {
        wr32(b + DW_CLKENA, 0);  h->actual_hz = 0;  return dw_clock_cmd(dev);   /* no rail control in the IP [A] */
    }
    in  = kw_clk_get_rate(&cfg->clk_ciu);
    div = ios->clock_hz >= in ? 0 : (in + 2 * ios->clock_hz - 1) / (2 * ios->clock_hz);    /* ceil: never too fast */
    if (div > 255) return KW_EINVAL;
    if (h->actual_hz == 0 || div != d->div) {
        wr32(b + DW_CLKENA, 0);                     r = dw_clock_cmd(dev);  if (r) return r;
        wr32(b + DW_CLKDIV, div);  wr32(b + DW_CLKSRC, 0);  r = dw_clock_cmd(dev);  if (r) return r;
        wr32(b + DW_CLKENA, 1);                     r = dw_clock_cmd(dev);  if (r) return r;    /* bit 16 (low power) never:
                                                       the device needs the clock to end its busy [V] */
        d->div = div;  h->actual_hz = div ? in / (2 * div) : in;
    }
    wr32(b + DW_CTYPE, ios->bus_width == 8 ? 0x10000 : ios->bus_width == 4 ? 1 : 0);
    return KW_OK;                                  /* timing: nothing; use_hold_reg = 1 on every command (<= 52 MHz SDR; item 20) */
dw_mshc_request(dev, req):
    data = req->flags & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE);
    if (data == both || (data && (req->blocks == 0 || req->blocks > h->max_blocks))) return KW_EINVAL;
    cw = DW_CMD_START | DW_CMD_HOLD | req->opcode
       | (req->flags & KW_MMC_RSP_PRESENT ? DW_CMD_RESP : 0) | (req->flags & KW_MMC_RSP_136 ? DW_CMD_LONG : 0)
       | (req->flags & KW_MMC_RSP_CRC ? DW_CMD_CRC : 0)
       | (data ? DW_CMD_DATA : 0) | (data == KW_MMC_DATA_WRITE ? DW_CMD_WRITE : 0)
       | (req->opcode == 12 ? DW_CMD_STOP_ABORT : req->opcode == 13 ? 0 : DW_CMD_WAIT_PRV)
       | (req->flags & KW_MMC_F_INIT ? DW_CMD_INIT : 0);      /* gives exactly the values of the table in B 2.1 */
    key = kw_drv_spin_lock(&h->irq_lock);
    req->err = 0;  req->resp[0] = 0;  d->req = req;  d->buf = req->buf;  d->words = data ? req->blocks * 128u : 0;
    d->phase = DW_PH_CMD;  d->dma = data ? dw_dma_start(dev, req) : 0;     /* 0 without the option; 1: d->words = 0 */
    wr32(b + DW_RINTSTS, 0xFFFFFFFF);                                      /* INTMASK is 0 since the last request */
    if (data) { wr32(b + DW_BLKSIZ, 512);  wr32(b + DW_BYTCNT, req->blocks * 512u); }
    kw_drv_spin_unlock(&h->irq_lock, key);
    kw_drv_wait_prepare(&h->wait, dev);
    wr32(b + DW_CMDARG, req->arg);
    r = dw_issue(dev, cw);                         /* the thread owns HLE until the command is taken */
    if (r == KW_OK) {
        wr32(b + DW_INTMASK, DW_INT_DMA);          /* from now the handler works; RXDR / TXDR join with the data phase.
                                                    * No lock: with INTMASK 0 the handler reads 0 and touches nothing */
        r = kw_drv_wait(&h->wait, dev, dw_mshc_isr, 10000u + (data ? req->timeout_ms * 1000u : 0u));
    }
    key = kw_drv_spin_lock(&h->irq_lock);          /* rule 7: stop and clear under the handler's lock */
    wr32(b + DW_INTMASK, 0);  wr32(b + DW_RINTSTS, 0xFFFFFFFF);
    if (r != KW_OK) req->err |= KW_MMC_ERR_HOST;
    d->req = NULL;  d->phase = DW_PH_IDLE;
    kw_drv_spin_unlock(&h->irq_lock, key);
    if (req->err) dw_cleanup(dev);                 /* first stop the controller and its DMA ... */
    dw_dma_end(dev, req);                          /* ... then unmap (kw/dma_map.h); 0 B without the option */
    return req->err == 0 ? KW_OK
         : (req->err & (KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_DATA_TIMEOUT | KW_MMC_ERR_HOST)) ? KW_ETIMEOUT : KW_EIO;
dw_cleanup(dev):                                   /* thread, no spinlock: the handler is harmless (mask 0, req NULL) */
    wr32(b + DW_CTRL, DW_CTRL_INT_EN | DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET);
    if (dw_poll(b + DW_CTRL, 6, 0) != KW_OK || (rd32(b + DW_STATUS) & DW_STATUS_FSM_BUSY)) {
        wr32(b + DW_CTRL, 7);  (void)dw_poll(b + DW_CTRL, 7, 0);          /* full reset as Linux after a data error */
        wr32(b + DW_CTRL, DW_CTRL_INT_EN);  (void)dw_clock_cmd(dev);      /* CLKDIV / CLKENA keep their values */
    }
    wr32(b + DW_RINTSTS, 0xFFFFFFFF);              /* the DEVICE is recovered by the core: CMD13, CMD12 (4.7) */
dw_mshc_isr(dev):                                  /* interrupt handler AND polling routine of kw_drv_wait() */
    key = kw_drv_spin_lock(&h->irq_lock);
    st = rd32(b + DW_MINTSTS);  req = d->req;
    if (st == 0 || req == NULL) { if (st) wr32(b + DW_RINTSTS, st);  unlock;  return st != 0; }
    wr32(b + DW_RINTSTS, st & ~(DW_INT_RXDR | DW_INT_TXDR | DW_INT_DTO)); /* events: exactly what was read; the three
                                                                            * others are acknowledged after their service */
    if (st & DW_INT_CMD_ERR)                       /* whenever seen: nothing says they come in the same read as Command Done */
        req->err |= (st & DW_INT_RTO ? KW_MMC_ERR_RSP_TIMEOUT : 0) | (st & DW_INT_RCRC ? KW_MMC_ERR_RSP_CRC : 0)
                  | (st & DW_INT_RE ? KW_MMC_ERR_RSP_BAD : 0) | (st & DW_INT_HLE ? KW_MMC_ERR_HOST : 0);
    if ((st & DW_INT_CD) && d->phase == DW_PH_CMD && req->err == 0u) {
        req->resp[0] = rd32(b + DW_RESP(0));                               /* R2: RESP3 = bits 127:96, unshifted */
        if (req->flags & KW_MMC_RSP_136) for (i = 1; i < 4; i++) req->resp[i] = rd32(b + DW_RESP(i));
        d->phase = (d->words != 0u || d->dma) ? DW_PH_DATA : DW_PH_DONE;
        if (d->words != 0u) wr32(b + DW_INTMASK, DW_INT_PIO);              /* RXDR / TXDR only while PIO words are left */
    }
    n = 0;
    if (st & DW_INT_DATA_ERR) {
        req->err |= (st & DW_INT_DCRC ? KW_MMC_ERR_DATA_CRC : 0) | (st & DW_INT_DRTO ? KW_MMC_ERR_DATA_TIMEOUT : 0)
                  | (st & (DW_INT_SBE | DW_INT_EBE) ? KW_MMC_ERR_DATA_END : 0) | (st & DW_INT_FRUN ? KW_MMC_ERR_FIFO : 0);
    } else if (d->phase == DW_PH_DATA) {
        if (!d->dma && d->words != 0u) {           /* whatever the cause: RXDR, TXDR, DTO, HTO, the run of Command Done */
            n = KW_FIELD_GET(DW_STATUS_FIFO_COUNT, rd32(b + DW_STATUS));
            n = min(min((req->flags & KW_MMC_DATA_READ) ? n : d->fifo_depth - n, d->words), 128u);  /* one block per run (D4) */
            if (req->flags & KW_MMC_DATA_READ) kw_reg_read_rep32(b + d->data_off, d->buf, n);
            else                               kw_reg_write_rep32(b + d->data_off, d->buf, n);
            d->buf += 4u * n;  d->words -= n;
            if (d->words == 0u) wr32(b + DW_INTMASK, DW_INT_DMA);          /* a TXDR that follows the FIFO level would storm
                                                                            * while the device is busy (item 22) */
        }
        if (st & DW_INT_DTO) {                     /* left pending in RINTSTS until the tail is drained */
            if (d->words != 0u && (n == 0u || !(req->flags & KW_MMC_DATA_READ))) req->err |= KW_MMC_ERR_FIFO;
            if (d->words == 0u || req->err) d->phase = DW_PH_DONE;
        }
    }
    wr32(b + DW_RINTSTS, st & (DW_INT_RXDR | DW_INT_TXDR));               /* level causes: read only while enabled, so
                                                                            * never acknowledged without their service */
    if (d->dma) { ids = rd32(b + DW_IDSTS);  wr32(b + DW_IDSTS, ids);
                  if (ids & (DW_IDSTS_FBE | DW_IDSTS_DU | DW_IDSTS_CES)) req->err |= KW_MMC_ERR_FIFO; }
    if (req->err) d->phase = DW_PH_DONE;           /* never wait for DTO after an error (B 6.2) */
    if (d->phase == DW_PH_DONE) { wr32(b + DW_INTMASK, 0);  kw_drv_wake(&h->wait); }
    kw_drv_spin_unlock(&h->irq_lock, key);  return 1;
dw_mshc_card_busy(dev):  return (rd32(b + DW_STATUS) & DW_STATUS_BUSY) != 0;
dw_mshc_hw_reset(dev):   if (!(cfg->flags & DW_MSHC_F_HW_RESET)) return KW_ENOTSUP;
                         wr32(b + DW_RST_N, 0);  kw_drv_udelay(10);  wr32(b + DW_RST_N, 1);  kw_drv_udelay(1000);  return KW_OK;
```

Why it is correct. (a) Data moves in whole words because the byte count is a multiple of 512. One run moves at most 128
words; Data Transfer Over is left pending in RINTSTS until the last word has moved, so a read drains the tail below the
watermark, and a FIFO of any depth, in further runs of the same size. A write is fed from Command Done on (no pre-fill).
(b) A response error ends the request at once although the IP still runs the data phase [V B 6.2]: `dw_cleanup()` resets
the FIFO and the core stops the device. The error bits are taken whenever they are read: with the test "only together
with Command Done" an RTO that was visible 2 us earlier was cleared unseen, and the request returned `KW_OK` with the
response of an older command [M]. (c) After a response time-out no DTO comes [V]: the request ends at the error bit.
(d) A command that the IP drops with HLE is issued again: `dw_issue()` looks at RINTSTS.HLE after start_cmd has cleared
or timed out, for commands and for clock commands, however the IP shows the drop; a lost clock command can therefore not
leave the old rate in force unnoticed (the previous start loop never saw HLE [M]). (e) The data area is never touched
while `CTRL` bit 25 is set (IDMAC). (f) RXDR and TXDR are enabled only while PIO words are outstanding: a level cause is
never acknowledged without service, and a TXDR that follows the FIFO level, which is the literal register text, cannot
fire while the device is busy after the last word (200,042 handler runs instead of 6 in the checker's model [M]).

IDMAC (`KW_CFG_MMC_DMA`). `x_dma_setup()`: only with `DW_MSHC_F_INTERNAL_DMA` and `HCON[27] == 0`; maps `d->desc` once (4.8)
(`KW_DMA_BIDIRECTIONAL`), sets `KW_MMC_CAP_DMA`, `h->max_blocks = 64`. `dw_dma_start()` returns 0 (use PIO) unless
`kw_dma_map(req->buf, bytes, dir, &d->buf_bus) == KW_OK`; else it sets `d->words = 0` (or DTO finds "words left" and every
transfer fails, already the EXT_CSD read of the probe [M]) and writes descriptor i = { DES0, DES1 = min(left, 4096),
DES2 = buf_bus + 4096 i, DES3 = desc_bus + 16 (i + 1) } with DES0 = 0x8000001A first, 0x80000012 middle, 0x80000004
last, 0x8000000C single [V values, B 2.2], `kw_dma_sync_for_device()` on the table, `IDSTS = 0x337`,
`DBADDR = desc_bus`, `BMOD = DE | FB`, `CTRL = INT_EN | IDMAC`. Completion = Command Done without error, then DTO
(`IDINTEN` stays 0: no dependence on the unknown gating of the IDMAC interrupt). `dw_dma_end()`: `CTRL = INT_EN`,
`BMOD = 0`, `kw_dma_unmap()` of the buffer. After an error `dw_cleanup()` has run BEFORE it, with the DMA reset and
`BMOD = SWR`: a buffer is unmapped only when the hardware has stopped. (own: `dma-ownership.md` D7 to D9, which wins here and in
4.12) Stopped is what the controller says that still answers: `dw_cleanup()` and `sdh_recover()` return the result of the reset
and read the version register LAST. Not confirmed with the internal DMA in use: handler masked, clocks off for good, `host.stuck`,
the request returns `KW_ENODEV`; without a gate for the bus clock a read ends in `kw_fatal_hook(7)` and its buffer stays mapped.

### 4.12 DWC_mshc (`dwcmshc.c`); `b`, `d` as above, `rd8 / rd16 / rd32` by the natural width of each register

```c
dwcmshc_hw_init(dev):                              /* B 2.3 sequence 1 */
    v = rd16(b + SDH_VERSION);                     if (v == 0x0000u || v == 0xFFFFu) return KW_ENODEV;
    wr8(b + SDH_SWRST, SDH_RST_ALL);               if (sdh_poll8(b + SDH_SWRST, SDH_RST_ALL, 0) != KW_OK) return KW_ETIMEOUT;
    caps = rd32(b + SDH_CAPS);
    d->base_hz = kw_clk_get_rate(&cfg->clk_core);  if (d->base_hz == 0) return KW_EINVAL;  /* "core" is required (3.6) */
    d->vendor = dwcmshc_vendor_base(dev);          /* cfg->vendor_base, else rd16(b + 0xE8) & 0xFFF; 0 = none. Never 0x500 by default */
    dwcmshc_vendor_init(dev);                      /* CARD_IS_EMMC flag and d->vendor != 0: set bit 0 of vendor + 0x2C */
    if (cfg->flags & DWCMSHC_F_FORCE_CD) wr8(b + SDH_HC1, SDH_HC1_CD_TEST);        /* soldered device, pin not tied [A] */
    wr8(b + SDH_TOUT, 0x0E);
    wr8(b + SDH_PWR, cfg->power_ctl);  kw_drv_sleep(1000);
    wr16(b + SDH_NIE, SDH_NIE_PIO);  wr16(b + SDH_EIE, SDH_EIE_ALL);       /* nothing latches without them [V] */
    wr16(b + SDH_NSIG, 0);  wr16(b + SDH_ESIG, 0);  wr16(b + SDH_NIS, 0x7FFF);  wr16(b + SDH_EIS, 0xFFFF);
    h->actual_hz = 0;  return KW_OK;               /* reset-all left the SD clock off */
dwcmshc_clock_on(dev, hz):                         /* B 2.3 sequence 2; the ONLY place that knows the divider convention */
    wr16(b + SDH_CLK, 0);
    if (cfg->flags & DWCMSHC_F_CLK_PROVIDER) {     /* the SoC divides in its clock controller */
        r = kw_clk_set_rate(&cfg->clk_core, hz);   if (r) return r;
        n = 0;  h->actual_hz = kw_clk_get_rate(&cfg->clk_core);
    } else {
        n = hz >= d->base_hz ? 0 : (d->base_hz + 2 * hz - 1) / (2 * hz);   if (n > 0x3FF) return KW_EINVAL;
        h->actual_hz = n ? d->base_hz / (2 * n) : d->base_hz;
    }
    v = ((n & 0xFFu) << 8) | ((n >> 8) << 6) | SDH_CLK_INT_EN;
    wr16(b + SDH_CLK, v);                          if (sdh_poll16(b + SDH_CLK, SDH_CLK_STABLE, SDH_CLK_STABLE) != KW_OK) return KW_ETIMEOUT;
    if (cfg->flags & DWCMSHC_F_PLL_EN) { v |= SDH_CLK_PLL_EN;  wr16(b + SDH_CLK, v);  poll stable again; }
    wr16(b + SDH_CLK, v | SDH_CLK_SD_EN);  return KW_OK;
dwcmshc_set_ios(dev, ios):
    if (ios->bus_width > cfg->bus_width) return KW_EINVAL;
    wr16(b + SDH_CLK, rd16(b + SDH_CLK) & ~SDH_CLK_SD_EN);  h->actual_hz = 0;      /* clock off around every change */
    if (ios->power == KW_MMC_POWER_OFF) { wr16(b + SDH_CLK, 0);  wr8(b + SDH_PWR, 0);  return KW_OK; }
    if (!(rd8(b + SDH_PWR) & 1u)) { wr8(b + SDH_PWR, cfg->power_ctl);  kw_drv_sleep(1000); }
    wr16(b + SDH_HC2, (rd16(b + SDH_HC2) & ~7u) | (ios->timing == KW_MMC_TIMING_HS ? 1u : 0u));   /* DWC eMMC mode */
    hc = rd8(b + SDH_HC1) & ~(SDH_HC1_4BIT | SDH_HC1_8BIT | SDH_HC1_HS);
    wr8(b + SDH_HC1, hc | (ios->bus_width == 8 ? SDH_HC1_8BIT : ios->bus_width == 4 ? SDH_HC1_4BIT : 0)
                        | (ios->timing == KW_MMC_TIMING_HS ? SDH_HC1_HS : 0));
    return ios->clock_hz == 0 ? KW_OK : dwcmshc_clock_on(dev, ios->clock_hz);
dwcmshc_cmd_word(req):                             /* the ONLY place that encodes the Command register */
    return (req->opcode << 8) | (req->flags & KW_MMC_RSP_136 ? 1 : req->flags & KW_MMC_RSP_PRESENT ? 2 : 0)
         | (req->flags & KW_MMC_RSP_CRC ? 0x08 : 0) | (req->flags & KW_MMC_RSP_OPCODE ? 0x10 : 0)
         | (req->flags & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE) ? 0x20 : 0);
    /* = the table of B 2.1, except that KW_MMC_RSP_BUSY is NOT encoded (D3): CMD6 0x061A, CMD38 0x261A, CMD5 0x051A,
     * CMD12 0x0C1A (normal type: the lines were reset before the core sends it) */
dwcmshc_request(dev, req):
    argument checks as DW;
    m = SDH_PS_INHIBIT_CMD | (req->opcode == 0 || req->opcode == 12 || req->opcode == 13 ? 0 : SDH_PS_INHIBIT_DAT);
    if (sdh_poll32(b + SDH_PSTATE, m, 0) != KW_OK) { req->err = KW_MMC_ERR_HOST;  sdh_recover(dev);  return KW_ETIMEOUT; }
    key = kw_drv_spin_lock(&h->irq_lock);
    req->err = 0;  req->resp[0] = 0;  d->req = req;  d->buf = req->buf;  d->blocks = data ? req->blocks : 0;
    d->phase = SDH_PH_CMD;  d->dma = data ? sdh_dma_start(dev, req) : 0;       /* 1: d->blocks = 0 */
    wr16(b + SDH_NIS, 0x7FFF);  wr16(b + SDH_EIS, 0xFFFF);                 /* clear before each launch */
    if (data) { wr16(b + SDH_BLKSZ, 512);  wr16(b + SDH_BLKCNT, req->blocks); }
    ee = data == KW_MMC_DATA_WRITE ? SDH_EIE_WRITE : SDH_EIE_ALL;          /* a write: no Data Timeout Error, which the
                                                    * controller raises for a programming time above 2^27 TMCLK (D3) */
    wr16(b + SDH_NIE, d->dma ? SDH_NIE_DMA : SDH_NIE_PIO);   wr16(b + SDH_EIE, ee);
    wr16(b + SDH_NSIG, d->dma ? SDH_NIE_DMA : SDH_NIE_PIO);  wr16(b + SDH_ESIG, ee);
    kw_drv_spin_unlock(&h->irq_lock, key);
    kw_drv_wait_prepare(&h->wait, dev);
    mode = !data ? 0 : (data == KW_MMC_DATA_READ ? SDH_TM_READ : 0) | (req->blocks > 1 ? SDH_TM_MULTI : 0)
                       | (d->dma ? SDH_TM_DMA : req->blocks > 1 ? SDH_TM_BCE : 0);  /* ADMA2: the table gives the length;
                                                    * Block Count Enable stays 0 with it, as the DWC register text says */
    wr32(b + SDH_ARG, req->arg);
    wr32(b + SDH_XFER_CMD, mode | ((uint32_t)dwcmshc_cmd_word(req) << 16));        /* ONE 32-bit write launches */
    r = kw_drv_wait(&h->wait, dev, dwcmshc_isr, 10000u + (data ? req->timeout_ms * 1000u : 0u));
    key = kw_drv_spin_lock(&h->irq_lock);
    wr16(b + SDH_NSIG, 0);  wr16(b + SDH_ESIG, 0);  wr16(b + SDH_NIS, 0x7FFF);  wr16(b + SDH_EIS, 0xFFFF);
    if (r != KW_OK) req->err |= KW_MMC_ERR_HOST;
    d->req = NULL;  d->phase = SDH_PH_IDLE;
    kw_drv_spin_unlock(&h->irq_lock, key);
    if (req->err) sdh_recover(dev);                /* first the line resets ... */
    sdh_dma_end(dev, req);                         /* ... then the unmap */
    return as DW;
sdh_recover(dev):                                  /* after ANY failed command, as the vendor drivers do [V B 2.3 seq. 7] */
    wr8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT);  (void)sdh_poll8(b + SDH_SWRST, SDH_RST_CMD | SDH_RST_DAT, 0);
    wr16(b + SDH_NIS, 0x7FFF);  wr16(b + SDH_EIS, 0xFFFF);  kw_drv_udelay(40);
dwcmshc_isr(dev):
    key = kw_drv_spin_lock(&h->irq_lock);
    ns = rd16(b + SDH_NIS);  es = (ns & SDH_NIS_ERR) ? rd16(b + SDH_EIS) : 0;  req = d->req;
    wr16(b + SDH_NIS, ns & 0x7FFF);  if (es) wr16(b + SDH_EIS, es);        /* natural width, plain writes, BEFORE data moves */
    if (ns == 0 || req == NULL) { unlock;  return ns != 0; }
    if ((ns & SDH_NIS_XFER) && (es & 0x0070u) == 0x0010u) es &= ~0x0010u;  /* transfer complete wins over data time-out */
    if ((ns & SDH_NIS_CMD) && d->phase == SDH_PH_CMD && !(es & SDH_EIS_CMD_GROUP)) {   /* command time-out wins over command
                                                    * complete; a DATA error in the same read leaves the response valid */
        p = 0;                                     /* no local array: the handler has 16 B of stack to spare (D4) */
        for (i = 0; i < 4; i++) {
            w = rd32(b + SDH_RESP(i));
            req->resp[i] = (req->flags & KW_MMC_RSP_136) ? (w << 8) | (p >> 24) : w;       /* R2: bits 127:8 in 119:0 */
            p = w;  if (!(req->flags & KW_MMC_RSP_136)) break;
        }
        d->phase = (d->blocks != 0u || d->dma) ? SDH_PH_DATA : SDH_PH_DONE;
    }
    if (es) {
        req->err |= (es & 0x01 ? KW_MMC_ERR_RSP_TIMEOUT : 0) | (es & 0x02 ? KW_MMC_ERR_RSP_CRC : 0)
                  | (es & 0x0C ? KW_MMC_ERR_RSP_BAD : 0) | (es & 0x10 ? KW_MMC_ERR_DATA_TIMEOUT : 0)
                  | (es & 0x20 ? KW_MMC_ERR_DATA_CRC : 0) | (es & 0x40 ? KW_MMC_ERR_DATA_END : 0)
                  | (es & 0x200 ? KW_MMC_ERR_FIFO : 0);
        d->phase = SDH_PH_DONE;
    } else {
        if (d->blocks != 0u && !d->dma) {          /* the ready bit was cleared above: now one whole block */
            if (ns & SDH_NIS_RD_READY) { kw_reg_read_rep32(b + SDH_BUF, d->buf, 128);  d->buf += 512;  d->blocks--; }
            else if (ns & SDH_NIS_WR_READY) { kw_reg_write_rep32(b + SDH_BUF, d->buf, 128);  d->buf += 512;  d->blocks--; }
        }
        if ((ns & SDH_NIS_XFER) && d->phase == SDH_PH_DATA) { if (d->blocks != 0u) req->err |= KW_MMC_ERR_FIFO;
                                                              d->phase = SDH_PH_DONE; }
    }
    if (d->phase == SDH_PH_DONE) { wr16(b + SDH_NSIG, 0);  wr16(b + SDH_ESIG, 0);  kw_drv_wake(&h->wait); }
    kw_drv_spin_unlock(&h->irq_lock, key);  return 1;
dwcmshc_card_busy(dev):  return (rd32(b + SDH_PSTATE) & SDH_PS_DAT0) == 0;
dwcmshc_hw_reset(dev):   if (!(cfg->flags & DWCMSHC_F_HW_RESET) || d->vendor == 0) return KW_ENOTSUP;
    e = b + d->vendor + SDH_V_EMMC_CTRL;           /* B 2.3 sequence 10 */
    wr16(e, rd16(e) | SDH_V_EMMC_RST_N | SDH_V_EMMC_RST_N_OE);  wr16(e, rd16(e) & ~SDH_V_EMMC_RST_N);
    kw_drv_udelay(10);  wr16(e, rd16(e) | SDH_V_EMMC_RST_N);  kw_drv_udelay(1000);  return KW_OK;
```

Why it is correct. (a) No read-modify-write ever touches 0x0C or 0x30 (B 6.3); status is cleared with plain 16-bit
writes of exactly the bits read. (b) Transfer Mode is written with every command (0 without data), so no old mode
survives; CMD12 and CMD13 are launched while Inhibit(DAT) may be 1, where only the command half takes effect, which is
what they need. (c) On a write the controller reports transfer complete only after the device's busy has ended, and it
would raise Data Timeout Error when that takes more than 2^27 TMCLK (2.7 s at 50 MHz): a write of 8 blocks with 3 s of
programming then failed on every attempt and ended in `KW_ETIMEOUT` after 12 s, where the DW host returned `KW_OK` after
3 s [M]. So a write request runs with the Data Timeout Error status and signal enables off (`SDH_EIE_WRITE`); it ends at
transfer complete or at its software limit (`3000 + 600 n` ms), and the core's `card_busy()` poll then returns at once.
That the controller, with the enable off, simply goes on waiting is [A] (section 10 item 17). A read keeps the hardware
time-out. (d) R1b commands carry no
busy check, so the hardware data time-out can never fire for a long flush or trim (D3). (e) `sdh_poll*` = 10 x
`kw_reg_poll*(.., 1000)`, 20 for the clock: every wait is bounded. (f) After reset-all the enables are rewritten because
`hw_init` is the only caller of reset-all.

ADMA2 (`KW_CFG_MMC_DMA`): `x_dma_setup()` only with `DWCMSHC_F_INTERNAL_DMA` and capabilities bit 19: maps `d->adma` once
(4.8), `HC1 |= SDH_HC1_ADMA2` at every start, `h->max_blocks = 256`. `sdh_dma_start()`: `kw_dma_map()` of the buffer or
PIO; on success `d->blocks = 0` (or transfer complete finds "blocks left" [M]); lines of 127 blocks: word 0 =
`(len << 16) | 0x21` (last: `0x23`), word 1 = bus address [V B 2.3 seq. 9]; table synced; `ADMA_ADDR = tbl_bus`; Transfer
Mode with DMA Enable and without Block Count Enable. Completion = transfer complete; error bit 9 = `KW_MMC_ERR_FIFO`.
`sdh_dma_end()` unmaps the buffer after `sdh_recover()` has reset the lines.

### 4.13 Trim and discard (`kw_emmc_erase.c`, option)

Entry as 4.1; `KW_EINVAL` for a mode other than trim and discard; `KW_ENOTSUP` unless the mode's flag
is set (`KW_EMMC_F_TRIM` / `_DISCARD`). The range is cut into pieces of
at most 1,024 blocks (512 KiB): per piece CMD35 (first address), CMD36 (last address,
inclusive), CMD38 (argument = mode, R1b), `emmc_wait_busy(600 x max(trim_mult, 1))`, `emmc_check()`; all three follow each
other under the lock, so nothing can abort the sequence [V]. Area selection and restore as `emmc_rw()`. No retry: an
erase error returns `KW_EIO` after `emmc_recover()`.

## 5. Configuration

Banner `/* ==== emmc ==== */` in `include/kw/kw_config.h`, form of F 2. No option is in a profile or pin. Costs [E], M0 / M3.

```c
/* @kwopt KW_CFG_EMMC bool
 * The eMMC subsystem (subsys/emmc): protocol, kw_emmc_*(). Must be 1 in every image
 * whose devicetree has a device of class mmc; the devicetree compiles the sources. Cost when on: about
 * 3,100 / 2,950 B of code, 0 B of RAM beyond the host's data. No such device: 0 B, whatever the value. */
#ifndef KW_CFG_EMMC
#define KW_CFG_EMMC 0
#endif
```

| Option | Type, default | Effect | Cost on / off |
|---|---|---|---|
| `KW_CFG_EMMC` | bool 0 | above | about 3,100 / 2,950 [M 2,876 / 2,760 + E 220]; 0 |
| `KW_CFG_EMMC_RETRIES` | int 0..7, 2 | repeats of a failed chunk before the re-initialisation, and of a failed attach (D8) | 0 |
| `KW_CFG_MMC_DMA` | bool 0 | IDMAC / ADMA2 for aligned buffers on nodes with `kw,internal-dma` | DW 410 / 364 [M] + 136 B RAM; SDHCI 232 / 244 [M] + 40 B RAM (x cache line on M7); 0 |
| `KW_CFG_EMMC_CACHE` | bool 0 | device cache on at init; `sync` flushes what is dirty (30 s limit); flush on suspend / quiesce and before a re-initialisation; a loss is reported once (4.8) | about 200 / 190 [M 160 / 148 + E 40]; 0 |
| `KW_CFG_EMMC_ERASE` | bool 0 | `kw_emmc_erase()` (trim / discard), ERASE_GROUP_DEF = 1 at init | 260 / 240; 0 |
| `KW_CFG_EMMC_RELIABLE` | bool, the value of `KW_CFG_UPDATE` when `KW_CFG_EMMC` is 1, else 0 (OP-19): the updater rewrites the state block of a slot, and a plain write that is cut leaves a block that cannot be read, so the words of the slot are lost. The block stands behind that of the boot area, which defines `KW_CFG_UPDATE` | `kw_emmc_write_reliable()`; `kw_emmc_write()` of one block is a reliable write where the device has EN_REL_WR (INT-08) | 60 / 56 [E]; 0 |
| `KW_CFG_EMMC_SLEEP` | bool 0 | CMD7 deselect + CMD5 on suspend | 90 / 80; 0 |
| `KW_CFG_EMMC_POWER_OFF_NOTIFY` | bool 0 | [34] = 1 at init; 2 (or 4 before sleep) on suspend / quiesce, as the last command (4.8) | about 170 / 165 [M 150 / 146 + E 20]; 0 |

`#error` rules: at the end of the block: `KW_CFG_EMMC && !KW_CFG_DRIVER_MODEL`; any `KW_CFG_EMMC_*` feature or
`KW_CFG_MMC_DMA` set while `KW_CFG_EMMC` is 0; `(KW_CFG_EMMC_CACHE || KW_CFG_EMMC_POWER_OFF_NOTIFY) && !KW_CFG_STORAGE` ("the reset path flushes the eMMC
through kw_storage_sync_all(): set KW_CFG_STORAGE=1"; the block stands behind that of bus-class, which defines the option; INT-01). In `drivers/mmc/mmc_core.c`: `!KW_CFG_EMMC` ("a devicetree with
an eMMC host needs KW_CFG_EMMC=1"). In `subsys/fs/kw_fs.c` nothing changes: a mount on an eMMC partition with a cache
that is no multiple of 512 is refused at run time (`KW_EINVAL`, BC R-FS-1). The handler needs up to 168 B [M] of the 184 B of one priority
level (D4; INT-04); no option enlarges the handler stack, and the DMA option must not add to the handler's use (gate of 6.7).

## 6. Test plan

Conventions of BC 6.0. Platforms: kernel simulation (`c01 c04`) for everything functional; kernel stand-in for the
sweeps. Every suite ends with `kw_sim_violations == 0 && kw_sim_dma_live() == 0 && emmc_card_violations(card) == 0`.
Models never sleep on host time; busy follows `env->now_us()`.

### 6.1 Device model `emmc_card_model` (shared by all controller models; knows no controller)

```c
enum { EMMC_RSP_NONE, EMMC_RSP_48, EMMC_RSP_136 };
struct emmc_card_cfg   { uint32_t sec_count;            /* user area. Storage is sparse: chunks of 16 blocks from pool, taken
                                                         * at the first write; a block never written reads 0x00 */
                         uint8_t *pool; uint32_t pool_chunks;   /* pool_chunks x 8 KiB; a write beyond it fails the test */
                         uint8_t boot_mult, rev, device_type, byte_addressed, rst_n_function, has_cache, native_4k;
                         uint8_t boot_wp; };            /* bit n: boot area n + 1 is write protected (R1 bit 26) */
struct emmc_card_fault { uint32_t cmd1_busy_polls;      /* 0xFFFFFFFF: for ever */
                         uint32_t busy_us;              /* length of every busy phase (default 300) */
                         uint32_t silent_us;            /* no answer to anything for this long after power-on (supply ramp) */
                         int32_t  rsp_crc_cmd, silent_cmd;      /* n-th command from now: bad CRC / no answer; -1 off */
                         int32_t  rd_crc_block, wr_crc_block, power_cut_block;  /* n-th data block from now; -1 off */
                         int32_t  range_err_cmd;        /* n-th data command answers ADDRESS_OUT_OF_RANGE, no data; -1 off */
                         uint8_t  absent, stuck_prg, switch_error_index, ignore_rst_n, flush_fails;
                         uint8_t  broken_line_mask; };  /* DAT lines stuck: data on a width that uses one is corrupted */
void emmc_card_init(struct emmc_card *c, const struct emmc_card_cfg *cfg);
/* Before the first command a test may patch what the fixture computed: bytes of EXT_CSD (power classes
 * [200..203], [216], [231], [212..215] ...) and the CSD as kw_mmc_req.resp (SPEC_VERS, TRAN_SPEED, C_SIZE). */
uint8_t  *emmc_card_ext_csd(struct emmc_card *c);
uint32_t *emmc_card_csd(struct emmc_card *c);
/* One command. Returns EMMC_RSP_*; resp as kw_mmc_req.resp; *crc_ok = 0: the response has a bad CRC7. */
int  emmc_card_cmd(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4], int *crc_ok, uint64_t now_us);
int  emmc_card_read_block(struct emmc_card *c, uint8_t out[512], uint64_t now_us);     /* 1 ok, 0 no data, -1 bad CRC16 */
int  emmc_card_write_block(struct emmc_card *c, const uint8_t in[512], uint64_t now_us); /* CRC status 2 ok, 5 bad, 0 none */
int  emmc_card_dat0_low(struct emmc_card *c, uint64_t now_us);
void emmc_card_bus(struct emmc_card *c, uint32_t hz, uint8_t width, uint8_t hs);       /* what the controller drives */
void emmc_card_rst_n(struct emmc_card *c, uint64_t now_us);
void emmc_card_power_cycle(struct emmc_card *c, uint64_t now_us);
uint32_t emmc_card_violations(const struct emmc_card *c);
```

State and rules: exactly B 7 "Card state" and "Card rules" (state machine of B 2.1; EXT_CSD with cell types R / P / C /
OTP; CMD0 clears the P bytes, RST_n and power also the C bits; illegal command or bad CRC = no response + latched bit
22 / 23; R1 = latched errors + state before the command + ready bit; CMD23 valid for the next command only; open-ended
read past the end latches bit 31; write-protected area latches bit 26; SWITCH_ERROR for a wrong index or value; `slp`
accepts CMD5 and CMD0 only; cache contents dropped by CMD0 unless flushed; [34] falls back to 1 at ANY command after a
write of 2 or 3, and after a write of 4 at any command but CMD7 (deselect) and CMD5 [A]; a data command with an address
out of range answers R1 with bit 31 and sends or takes NO data; CMD6 access modes 1 (set bits) and 2 (clear bits) work on
the writable bits of a byte; a power cut leaves the block in flight as
0xA5 garbage unless the write was reliable). Violations (counted, never fatal): clock above 400 kHz before CMD3, above
26 / 52 MHz for the timing in [185]; a data block on a width or timing other than [183] / [185] says (the block is then
corrupted: bad CRC); a command other than 12 / 13 while DAT0 is low, except CMD0
right after the clock was set to 400 kHz or less (identification of a stuck device, 4.4); a command between CMD23 and its data command; a
write of a one-time or read-only EXT_CSD byte; ANY write-byte CMD6 (access mode 3) to [179], and any CMD6 that names its
bits 6:3; a clock stopped or changed while busy, except the change to 400 kHz or less that CMD0 follows as the next command.
Fixtures: A = 5.1 part (`rev` 8, DEVICE_TYPE 0x57, `sec_count` 30,535,680, pool of 256 chunks = 2 MiB, `boot_mult` 4 =
1,024 blocks each, so that the slots of the boot contract fit, [248] = [199] = 0x0A, [216] = 0x0A, [231] 0x55, [162] 0);
B = byte-addressed 1 GiB part (`rev` 5, DEVICE_TYPE 0x01, ready OCR 0x80FF8080, no boot areas; its CSD states the same
capacity); C = A with the power classes [202] = 0x10, [200] = 0x03, [203] = 0x21, [201] = 0x12.
Self test `model_emmc`: the transitions of B 2.1 row by row, the R1 latching rules, the
constants of B 2.5.3, both OCR patterns: about 60 checks, no kernel.

### 6.2 `dw_mshc_model` (B 7 "DW model")

`param[]`: VERID (0x5342270A; 0x5342210A for the 0x100 window; 0x5432270A, 0 and 0xFFFFFFFF), HCON data width (1; also
0 and 2), FIFO depth (32; also 16, 1024 and 4096), latencies in ticks (start_cmd 1, command 2, block 2, and 2 between a
response error bit and Command Done: the error is visible FIRST), HLE style (start_cmd reads 0 / stays 1 after a drop),
strict flag, IDMAC present, "no DTO after a data error", literal TXDR (default ON: during a write TXDR is raised whenever
the FIFO count is at or below the TX watermark, also after the last word and while the device is busy; OFF: only while
words are missing). `link[0]` = the card.
Behaviour: shadow CLKDIV / CLKSRC / CLKENA refreshed only by the update-clock command, which raises no Command Done;
writes to L registers while start_cmd = 1 set HLE and are dropped; a fault knob drops the n-th issue of a command or of a
clock command with HLE; an update-clock command with wait_prvdata while data_busy = 1 is never taken (the
model's reading [A]); start_cmd clears after its latency; a command with the
shadow clock off = RTO + violation; RINTSTS W1C, RXDR / TXDR re-raised at once while their level holds; DTO raised with
the tail still in the FIFO; data FSM busy until the FIFO is drained; busy only in STATUS bit 9; a full FIFO stops the
card clock (no loss) and, after TMOUT, raises HTO; FIFO access with CTRL bit 25 set, read of an empty or write of a full
FIFO = FRUN + violation; FIFOTH written during a transfer = violation; controller reset clears the shadows; IDMAC walks
the chain through `env->mem_read / mem_write` in `tick()`, FBE on a refused address, DU on OWN = 0. Line =
`CTRL.int_enable && (RINTSTS & INTMASK)`. `emmc_card_bus()` is called at every shadow update and CTYPE write.

### 6.3 `dwcmshc_model` (B 7 "SDHCI model")

`param[]`: version (5), capabilities, TMCLK (50 MHz; also 63 MHz), vendor base (0x500; also 0x180 without bits 2 / 3 of
EMMC_CTRL, and pointer 0), strict flag, ADMA2 present, clock-stable delay. Byte-addressable registers; a command launches
on the write of byte 0x0F (a 32-bit write to 0x0C applies the mode first); writes of Transfer Mode, Block Size, Block
Count while Inhibit(DAT) = 1 are ignored; status latches only with its Status Enable, clearing an enable clears the
bit; reset-all clears enables, HC1, HC2, clock and (strict) the vendor area; no command completes without bus power, SD
clock and "card inserted" (pin low unless HC1 bits 7:6 are set and `param` says "pin not tied"); after a response error
Inhibit(CMD) stays 1 until the CMD-line reset, a data error holds the DAT line until its reset (strict); buffer ready
bits per block, transfer complete after the last drain (read) or the end of busy (write); a response type with busy
keeps Inhibit(DAT) until busy ends and raises Data Timeout Error after `2^(13+n)` TMCLK; so do the busy phase at the
end of a WRITE and a read whose data does not start (the bit latches only with its Status Enable; with the enable off the
controller goes on waiting [A]); ADMA2 with Block Count Enable = 1 = violation; RMW that would clear status
(a 32-bit write to 0x30 with bits the driver did not read) = violation; line = `(NIS & NSIG & 0x7FFF) || (EIS & ESIG)`;
Force Event sets error bits. HC2 mode field and HC1 width feed `emmc_card_bus()`.

### 6.4 Controller cases (`test_dw_mshc.c` D*, `test_dwcmshc.c` S*; fixture A unless said)

| # | Case | Expected |
|---|---|---|
| D1 / S1 | probe | DW: CTRL reset polled, RINTSTS and INTMASK in separate writes, three clock commands per rate change, first CMD0 = 0xA000A000; SDHCI: reset-all, enables 0x0033 / 0x027F, power byte 0x0F, internal clock before SD clock; device READY, 8-bit HS 52 MHz, 0 violations |
| D2 / S2 | every command word of B 2.1 used by the core | the model's log equals the table (SDHCI with the four D3 deviations: 0x061A, 0x261A, 0x0C1A, 0x051A) |
| D3 / S3 | R2 layout | `kw_emmc_get_info().cid` equals the card's CID, bits 7:0 masked, on both hosts (unshifted / shifted registers) |
| D4 | HLE on the 1st and 2nd issue of a command and of each clock command of a rate change, in both HLE styles, interrupt and polling mode; all three issues dropped; RTO on a silent device 2 ticks before Command Done | reissued, request `KW_OK`, the command reaches the card exactly once, the clock really changed (`emmc_card_bus()` log); three drops: `KW_ETIMEOUT`, `err` HOST, and a probe that fails so is a FAILURE, never "not fitted"; RTO: `KW_ETIMEOUT`, `err` RSP_TIMEOUT, `resp[0]` 0 |
| D5 | start_cmd never clears (model fault) | `KW_ETIMEOUT` after 3 x 10 ms of virtual time, controller reset + clock command seen, lock free |
| D6 | FIFO 16 (smaller than a block), 32, 1024, 4096; read and write 1, 2, 64, 256 blocks at an ODD buffer address; literal TXDR on and off; write of 16 blocks with 50 ms of busy per block on FIFO 1024 | data equal; tail drained with DTO pending; no FRUN; no handler run moves more than 128 words; at most 4 handler runs per 128 words in every case (no storm) |
| D7 | handler delayed by 0..N accesses (`kw_sim_at_access`) during a read and a write | data equal; the model shows clock stops, HTO is cleared and the transfer goes on |
| D8 | older IP: VERID 0x5342210A; `data-addr = <0x100>` on the new one; VERID 0x5432270A; VERID 0 and 0xFFFFFFFF; HCON data width 0 and 2 | FIFO window at 0x100 used, 0 violations; the vendor's value probes and works; `KW_ENODEV`; `KW_ENOTSUP` (counted as a failure) |
| D9 / S9 | each error cause in turn (DW: RE, RCRC, RTO, DCRC, DRTO, SBE, EBE, FRUN; SDHCI: Force Event bits 0..6, 9) on CMD17 | `req->err` and result as 3.1; controller clean afterwards (DW FIFO reset; SDHCI both line resets, Inhibit bits 0); the next request works |
| D10 | "no DTO after a data error" mode + DCRC | request ends at the error bit, never waits for DTO |
| D11 / S11 | no interrupt ever (line masked by the test) with the device READY | `KW_ETIMEOUT` not before the limit, causes cleared under the spinlock, 0 storms |
| D12 / S12 | all of D6 with the lines off (calls from a `resume` hook) | same results through the polling path |
| D13 / S13 | `KW_CFG_MMC_DMA=1`, `kw,internal-dma`: aligned buffer 1..64 blocks; odd buffer; `KW_CFG_DMA_CACHE_LINE=32`; model without IDMAC (HCON[27] = 1) / without ADMA2 | DMA chain values of 4.11 / 4.12 seen for aligned buffers, PIO for odd ones and on the model without DMA; the EXT_CSD read of the probe runs on DMA; FBE / ADMA error -> `KW_EIO`, and the reset is seen BEFORE the unmap; SDHCI: Block Count Enable 0 with ADMA2; suspend + resume, and a failed resume + remove: never two live mappings of the table; `kw_sim_dma_live() == 0` |
| S4 | `core` clock at 50 MHz and at rate 0; a node without `core`; `clock-names = "cores"`; `kw,clock-via-provider`; `kw,clock-pll-enable` | divider from the clock rate; `KW_EINVAL` at probe for rate 0; the generator refuses the node without `core`, and so the misspelt name; provider's `set_rate` called and divider field 0; PLL bit set between the two stable polls |
| S5 | vendor pointer 0x500, 0x180 (no reset bits), 0; `kw,vendor-base` | EMMC_CTRL written at the right offset only with `kw,card-is-emmc`; `hw_reset` = `KW_ENOTSUP` without area or flag; nothing written at 0x500 when the pointer is 0 |
| S6 | "card inserted" pin low without / with `kw,force-card-detect` | probe `KW_ETIMEOUT`, `err` HOST at CMD0 (the controller completes no command: a FAILURE that `kw_dev_init()` counts, never "not fitted") / READY |
| S7 | Inhibit(CMD) stuck | `KW_ETIMEOUT`, HOST, line resets, lock free |
| S8 | write: transfer complete only after 400 ms of busy; write of 8 blocks with 3 s of programming at TMCLK 50 and 63 MHz (above 2^27 TMCLK); a read whose data never starts | request waits (limit 3,600 ms), `card_busy` then 0 at once; `KW_OK` after 3 s without a retry, error enables 0x026F for the write and 0x027F for reads; the read ends with DATA_TIMEOUT from the hardware |
| D14 / S14 | suspend, resume, remove, probe again; suspend during a running transfer of another thread | card clock off and interrupts masked while suspended; the transfer finishes first; re-init on resume; clock enable counts balanced |
| D15 / S15 | `kw_emmc_read()` and `kw_emmc_quiesce()` from a thread with interrupts masked; image with `KW_CFG_DRIVER_MODULES=1` | `KW_EISR`, no command reached the card, state still READY; the image links (thin-layers) |

### 6.5 Core cases (`test_emmc_*.c`; run on `drv_mmc_dw`, `drv_mmc_sdhci` and `drv_mmc_fake`)

| # | Case | Expected |
|---|---|---|
| C1 | attach on fixture A / B | command order of 4.4 / 4.5 exactly (log compare), A: sector addressing, HS 52, B: byte addressing (CMD17 argument = block x 512), HS at 26 MHz |
| C1b | fixture B with SEC_COUNT patched to 0; fixture A with SEC_COUNT 0; SPEC_VERS 3; `native_4k`; a CID that differs only in bits 7:0 at a re-initialisation | capacity = the CSD's (2,097,152 blocks), read and write at its last block; `KW_ENOTSUP` three times (failures, not "not fitted"); re-initialisation `KW_OK` |
| C2 | CMD1 busy for 5 polls / 150 polls / for ever; card absent; card silent for the first 30 ms (`silent_us`); CMD1 never completes in the controller; all at `KW_CFG_TICK_HZ` 1000 and 100 | READY / `KW_ETIMEOUT` after 1 s to 1 s + 4 ticks / same; `KW_ENODEV` after 50 ms to 50 ms + 4 ticks and `kw_dev_init()` counts no failure; READY; `KW_ETIMEOUT` with `err` HOST, counted as a failure |
| C2b | ONE fault (response CRC, silence, read CRC on CMD8) at each command of the attach sequence in turn, in probe and in resume; the same fault on every attempt | READY, the sequence restarted once from CMD0, 0 violations (no clock change while busy after a failed CMD6); `KW_EIO` / `KW_ETIMEOUT` after `KW_CFG_EMMC_RETRIES + 1` sequences, device FAILED |
| C3 | `bus-width` 1, 4, 8; no `cap-mmc-highspeed`; `max-frequency` 52, 20 and 12 MHz; fixture C at width 4 and 8 | modes and clock as D6; no CMD6 for width 1 and legacy; `actual_hz` never above `max-frequency`; fixture C at 52 MHz: CMD6 to [187] with 3 (4 bit) and 1 (8 bit) before the width switch |
| C4 | a data line broken above DAT3 on an 8-bit board (`broken_line_mask` 0x10) | attach `KW_EIO` (second EXT_CSD read fails): no silent fall-back |
| C5 | SWITCH_ERROR on 185 / 183 / 179, on every attempt | attach `KW_EIO` after its repeats; for 179: one re-initialisation, one repeat of the select, then the call returns `KW_EIO`; I-AREA holds |
| C6 | read / write 1, 2, 255, 256, 257, 1000 blocks; first and last block of each area (sparse pool); one past the end; `range_err_cmd` inside the range that EXT_CSD states | data equal; chunks of at most `max_blocks`; CMD23 before every multi-block command and never a CMD12; `KW_EINVAL` without any command past the end; the device's address error: `KW_EINVAL` after ONE attempt, no re-initialisation, state READY |
| C7 | boot area 1 and 2 round trip, then user | exactly CMD6 `0x01B30n00` and `0x02B30700` inside the same call, never access mode 3 on index 179 (the model counts it), bits 6:3 as before; user data untouched |
| C8 | read CRC error on block k of n; negative CRC status on block k; response CRC on CMD18 / CMD25 / CMD23; no response to CMD13 once; one response CRC error on the CMD6 that selects a boot area, on its CMD13, and on the CMD6 back; a campaign of 6,000 calls with one random single fault each | recovery of 4.7 seen (CMD13, CMD12 only in data / rcv, busy wait), chunk repeated, final `KW_OK`, data equal; area select: one re-initialisation, select repeated, `KW_OK`; campaign: 0 failed calls in every area, 0 violations |
| C9 | the same fault on every attempt | `RETRIES + 1` attempts, one re-initialisation (CMD0 ... CMD6 x n, no CMD8), one more attempt, then `KW_EIO`, state STALE; the next call re-initialises again; after two failed re-initialisations FAILED and `KW_EIO` at once; `kw_emmc_restart()` revives it. After EVERY re-initialisation `actual_hz`, width and timing equal the values after probe, for `max-frequency` 52, 20 and 12 MHz. A device that dies: `KW_EIO` / `KW_ETIMEOUT` on every call, never `KW_ENODEV`. Stack high-water of the calling thread: at most 640 B above the call |
| C10 | device stuck in prg; device busy for 400 ms after a failed CMD6; a busy limit of 1,000 ms at `KW_CFG_TICK_HZ` 1000 and 100 | `KW_ETIMEOUT` after the busy limit (60 s to 60 s + 4 ticks of virtual time); re-initialisation: with `cap-mmc-hw-reset` and [162] = 1 RST_n comes before the clock change; without them the clock goes to 400 kHz and CMD0 is sent while DAT0 is low (the allowed exception; on DW the clock command is 0x80200000); after the failed CMD6 the clock is not touched before DAT0 is high; 0 violations in all three; the limit takes 1,000 ms to 1,000 ms + 4 ticks |
| C11 | power cut at block k of a write, then `kw_emmc_restart()` | plain write: block k garbage, blocks < k new; `kw_emmc_write_reliable()`: every block old or new |
| C12 | write-protected boot area (`boot_wp`) | `KW_EPERM`, no retry |
| C13 | two threads on different areas, 4 cores | no command of one inside the sequence of the other (log), I-AREA at every unlock |
| C14 | quiesce, then read; restart; quiesce and restart on a host that was never probed; quiesce of a STALE card; the same through `kw_storage_sync_all()` (INT-01) with NOR, RAM disk and eMMC, with a host that is not ready, with a flush error of the eMMC (cache option), and on an eMMC without partitions | flush / notification as the options say, `KW_ENODEV`, then works; access bits 0 and device in tran at quiesce; with the notification option the LAST command is CMD6 `0x03220200` and the model's [34] is 2 afterwards; `KW_ENODEV` without touching the lock; `KW_OK` and no command; `kw_storage_sync_all()`: one quiesce and `KW_OK`, `KW_OK`, the error of the flush with the block devices synced all the same, one quiesce |
| C15 | options: cache (flush on sync only when dirty, and on suspend; flush fails -> suspend refused, card still READY; a write, then a fault that ends in a re-initialisation: flush seen before CMD0, sync `KW_OK`, data on the medium; the same with `flush_fails`: the next sync returns `KW_EIO` once, then `KW_OK`; quiesce of a STALE card with dirty data: `KW_EIO`), erase (trim, discard, mode the device lacks ([231] patched to 0), unknown mode `KW_EINVAL`, range pieces), sleep (CMD7(0), CMD5, CMD0 wakes), notify (value 4 with the limit from [216], then only CMD7 and CMD5; a limit that passes: no CMD7), reliable (`kw_emmc_write()` called directly, and `kw_part_write()`, of one block = CMD23 with bit 31 + CMD25 on a card with EN_REL_WR, CMD24 on one without; of two blocks: plain; INT-08) | as 4.6 / 4.8 / 4.13 |
| C16 | (thin-layers) `kw_emmc_get_ext_csd()` into an aligned and an odd buffer, `kw_emmc_get_status()`, `kw_emmc_get_info()`; the same on a suspended host and after `kw_emmc_quiesce()`; `kw_emmc_erase()` with block 0xFFFFFFF0 and count 0x20 | the bytes of the card model; status "transfer state, ready"; `KW_ENODEV`; `KW_EINVAL` and no command for the wrapping erase |
| C17 | littlefs on partition `fs` through `kw_blockdev_from_partition()` with `KW_CFG_FS_CACHE=512`; and with 64 | mount, write, remount, read; `KW_EINVAL` for 64 |
| C18 | `kw_part_*()` on user and boot partitions, `kw,index` lookup | BC 6.7 cases pass on the eMMC |

Sweeps (`test_mmc_sweep.c`, stand-in, both real hosts): for one read of 2 blocks, one write of 2 blocks and one attach,
the controller dies (all reads 0) / sticks after register access n, for every n; and the interrupt line is delayed by
0..N accesses: every run returns `KW_OK` or an error, never hangs (bounded virtual time), leaves the lock free and
`d->req == NULL`, and a following `kw_emmc_restart()` on a healthy model succeeds. Negative controls (`EXPECT FAIL`): a
driver build with the status clear moved after the data move (SDHCI) and one without the RXDR re-clear (DW) must fail D6;
one that keeps TXDR enabled after the last word must fail the storm limit of D6; one that tests the DW response errors
only together with Command Done must fail D4; a core that writes `c->hz` in `emmc_identify()` must fail C9.

### 6.6 Derivatives (FRAME 8a), unchanged C files, `tests/drivers/mmc/derived/`

| Overlay | Change | Expected |
|---|---|---|
| `other_host.overlay.dts` | the DW node disabled, the SDHCI node enabled under the same alias `mmc0` (INT-12) | suite 6.5 passes; `mmc/dw_mshc.c` is not in the source list (generator output) |
| `moved.overlay.dts` | host at another address, interrupt and clock numbers | passes; models mapped from `KW_DT_*` |
| `small.overlay.dts` | DW: FIFO 16, VERID 2.10a, 4-bit, 26 MHz, no HS; card fixture B | passes with the modes of C3 |
| `tc.overlay.dts` | SDHCI: vendor base 0x180 without reset bits, `core` clock from a `fixed-clock` node, `kw,force-card-detect` | passes; `hw_reset` `KW_ENOTSUP` |
| `none.overlay.dts` | no enabled eMMC node, with `KW_CFG_EMMC` 0 and 1 | host set and target image link; no source of `drivers/mmc/` or `subsys/emmc/` is in `sources.txt` and no symbol `kw_emmc_*` / `kw_mmc_*` in the map, for both values |
| `added.overlay.dts` | the base has no eMMC; the derivative enables the node and sets `KW_CFG_EMMC=1`; a second run leaves the option 0 | suite 6.5 passes with the unchanged image `CMakeLists.txt`; second run: the `#error` of D17 |

In-tree build proof: `ref_m3` (DW) and its derivative `ref_m3_s` (SDHCI, no DMA) build `samples/emmc_fs` from the same
sources and include the same `emmc_partitions.dtsi`; `samples/smp_demo`, whose `CMakeLists.txt` names no eMMC, builds
and links for both; one board outside the tree brings `fake_mmc` through `KW_EXTRA_ROOTS`. No file outside the derivative
changes.

### 6.7 Machine code, cross-compilation, gates

- `check-emu`: `tests/emu/emmc_smoke` for `emu_m0` (Cortex-M0 code under `kwemu`, C models through `kwsim.py`): attach,
  write 3 blocks from an odd address, read back into an odd address, compare, one injected CRC error; proves the PIO
  loops and the handler on ARMv6-M (no unaligned word access). Gates, not prints: handler stack high-water mark at most
  176 B of the 184 B of one priority level (INT-04), for both hosts, one and two cores, DMA option off and on; stack of the calling thread at most 900 B
  in attach and 640 B in the I/O call with the injected error. Needs CR-6 (two linked models under `kwsim.py`).
- Cross-compilation of both drivers, the core and every option combination of section 5 (all off, each alone, all on)
  for cortex-m0, m3, m4f, m7f; `kwlint.py` and `kwcheck.py sources` clean; RISC-V: written, NOT compiled here.
- Headers compile alone, with and without `KW_MODULE_BUILD`; a module that calls `kw_emmc_read()` loads, and still loads
  after `struct kw_emmc_card` grew by one member (its keys unchanged; `kwmod.py abidiff`); a host driver module is refused (thin-layers).
- An image with `KW_CFG_MODULES=1` (default 0: IP-9) and `KW_CFG_DRIVER_MODULES=0` (INT), and the same with `KW_CFG_DRIVER_MODULES=1`,
  links with each host and with `EXPORTS ALL` (thin-layers).
- Size: `samples/emmc_fs` and a variant without the node; the difference is written into section 7.

### 6.8 What cannot be verified without hardware

Everything electrical and temporal: sampling at 52 MHz, `use_hold_reg`, the real FIFO depth, DW behaviour when the FIFO
stops the clock (B 6.1 item 5), DRTO at 52 MHz, the DWC divider / PLL / power-code conventions of the SoC, the vendor
area, RST_n wiring, card-detect tie-off, IDMAC / ADMA2 presence and their interrupts, a real part's busy times, cache and
power-loss behaviour, CMD0 recovery from HS200, sleep current, handler latency on the target, RISC-V builds; how the DW IP shows a dropped
command and whether TXDR follows the FIFO level; the SDHCI controller with the Data Timeout enables off; TMCLK.

## 7. Size estimates

[M] = measured by the adversarial check on a literal transcription of the previous revision (gcc 13.3 `-Os`, the real
kernel headers, code + rodata); [E] = estimated changes of this revision. The table is replaced by `size.json` of
`samples/emmc_fs`. Cortex-M4 and M7 are taken as M3. kw-rom and kw-bl1 are other projects: nothing here counts against
the 16 KB ROM.

| Part (firmware, `-Os`) | M0 | M3 | RAM |
|---|---|---|---|
| `mmc_core.c` (init, lock with the blocking test) | 150 [E] | 140 [E] | 0 |
| `dw_mshc.c` with its rodata: 1,884 / 1,798 [M]; this revision: `dw_issue()` + 24, handler + 40, clock command word + 12, HCON test + 16, VERID test - 8 | about 1,970 | about 1,880 | 20 + class part |
| `dwcmshc.c` with its rodata: 2,170 / 2,046 [M]; this revision: error enables + 16, handler + 8, no capabilities clock - 20 | about 2,175 | about 2,050 | 20 [M] + class part |
| `kw_emmc.c`, `kw_emmc_storage.c`: 2,876 / 2,760 [M]; this revision: attach repeat + 30, limits by the tick + 40, CMD1 loop + 30, CSD capacity + 40, busy wait before CMD0 + 20, R1 of a failed data command + 20, area repeat + 30, power class + 10 | about 3,100 | about 2,950 | 0 |
| configuration structure per host (in the rodata above) | 32 [M] | 32 [M] | |
| class part `struct kw_mmc_host` | | | 68 + `sizeof(kw_mutex_t)` |
| **firmware with the DW host, all options off** | **about 5,200** | **about 5,000** | about 110 |
| **firmware with the SDHCI host, all options off** | **about 5,400** | **about 5,150** | about 110 |
| each option | section 5 | | |

The previous revision estimated 4,000 / 3,600; the measurement of its text gave 4,811 / 4,577 with the DW host and
5,097 / 4,845 with the SDHCI host [M], and the corrections of this revision add about 400 B. Against the budgets: 4.7 %
of the 114,688 B load budget, 0.2 % of data RAM; the partition layer (604 / 548) and a 512-byte littlefs cache (+ 896 B
per mount, + 448 B per open file) come on top where used.

Stack [M on the transcription; Cortex-M0, one core / two cores with the software lock]:

| Path | DW | SDHCI | Stated in 3.1 / 3.2 |
|---|---|---|---|
| `kw_emmc_attach()` (probe, resume: the handler runs on this stack) | 832 / 856 | 848 / 872 | 900 |
| `kw_emmc_read()` / `kw_emmc_write()` without an error | about 424 | about 424 | 430 |
| the same, ending in a re-initialisation | 584 / 608 | 600 / 624 | 640 |
| interrupt handler, of the 184 B of one priority level (INT-04) | 128 / 152 | 144 / 168 | gate 176 (6.7) |

This revision adds 8 B (`struct emmc_id`) to the re-initialisation and takes the 16-byte array out of the SDHCI
handler; the gates of 6.5 C9 and 6.7 hold the numbers. The first thread, which runs `kw_dev_init(1)`, and the thread that
calls `kw_pm_resume()` need 900 B above these calls on a board with an eMMC. Nothing of this area can run on the
512-byte handler stack that boot code uses, and nothing does (the bindings are not `early`). Module: a program that uses
the eMMC imports at most the functions it calls (4 B per function that calls one; thin-layers: no token).
Polled operation: 0 B extra (D4). HS200 would add about 1,200 to 1,800 B over both hosts plus SoC PHY code (D6).

## 8. Requires from other areas / Change requests to foundation designs

**Change requests (smallest change).**

- **CR-1 (dt-driver-model, bindings).** The binding of `dw_mshc` is the one of 3.6, not the illustration of DT 3.2: no
  `dma` / `dma_req` members (`dmas` is in `ignore`), `fifo-depth` required, `data_addr`, flags `HW_RESET`,
  `INTERNAL_DMA`; the key `boot-safe` is gone with the separation. DT's fixture "the eMMC host needs `dma0`" needs another
  consumer of `dmas`. Until granted: the three `dmas` members stay, unused (8 B of rodata per host).
- **CR-2 (dma area).** No external DMA controller serves the DW host in this version (D5); the dma area need not keep a
  request line for it.
- **CR-3 (generator).** A `clock-names` entry that no field of the node's binding consumes is an error (today it is
  dropped without a message). Why: `clock-names = "cores"`, or the DW names on the SDHCI node, generated a host without
  any clock [M]. Cost: generator only. Until granted: `core` is a required clock of `dwcmshc` (3.6), which catches the
  case that matters; a misspelt optional `bus` stays silent. (The former CR-3, two address cells for partitions, is
  withdrawn: the generator has them.)
- **CR-4 (fs area).** A file system on an eMMC partition needs `KW_CFG_FS_CACHE=512` (D14) and thread stacks for
  littlefs + 640 B (an I/O call that ends in a re-initialisation, section 7; the 160 B of the previous revision were
  wrong); `block_cycles = -1` and block size 4,096 are recommended (wear levelling is the device's job).
- **CR-5 (firmware side of the boot contract, boot area).** (a) The requested-reset path calls `kw_storage_sync_all()` (BC 3.10; INT-01), which calls `kw_emmc_quiesce()` for
  every `mmc` device, before `kw_arch_dcache_clean()` and the reset. (b) The contract text should state that every stage
  starts the eMMC with CMD0 at 400 kHz or below and assumes nothing about width, timing and selected area (4.9). (c) The
  update code keeps to `kw_part_*()`, as its design says. Its wish "a single-block write should use reliable write where
  the device offers it" is met without a new call: with `KW_CFG_EMMC_RELIABLE=1` every single-block `kw_emmc_write()`, that of the partition layer included,
  is a reliable write where the device can (3.2; INT-08). `KW_CFG_UPDATE=1` switches the option on (OP-19); a board that switches it off again relies on
  the CRCs of the contract. (d) `kw_emmc_quiesce()` answers `KW_ENODEV` for a host that is not ready: `kw_storage_sync_all()` ignores that code.
- **CR-6 (emulator, `kwsim.py`).** `KwSim.attach()` gets an argument `link=[<model instance>, ...]` that fills `link[]`
  of the attached model, and accepts a model without a register window; `emmc_card_model` gets the descriptor of such a
  model. Why: `tests/emu/emmc_smoke` runs a controller model that talks to the card model (6.7). Cost: the script and
  about 12 lines in the card model. Until granted: the two controller models are built for `kwemu` with
  `-DEMMC_MODEL_OWN_CARD`, which makes each create its own card (fixture A) instead of reading `link[0]`.

**Requires (already designed; used as declared).**

- Foundation: `kw/reg.h` with 8 / 16 / 32-bit accessors and polls and `kw_reg_read_rep32()` / `_write_rep32()` with BYTE
  pointers (no unaligned access on ARMv6-M: this area relies on it); `kw_drv_wait()` calling the handler when it cannot
  block; `kw_drv_sleep()` (granted R-DT-1); `kw_dma_map()` returning `KW_EINVAL` for unaligned buffers; the simulated bus
  with widths 1, 2, 4, `link[]`, `mem_read / mem_write`; `KW_DT_CLASS_MMC`; the class line of `classes.json` as printed in
  section 2 (it replaces the line that names `mmc_core.c` alone); `kw_drv_can_block()`, `kw_tick_get()` and
  `KW_CFG_TICK_HZ` for the time limits (4.2).
- bus-class: `kw/drivers/storage.h`, the partition layer with its branch for class `mmc` (BC 4.8; thin-layers: no storage table)
  and `kw_blockdev_from_partition()`, `kw_clk_enable / disable / get_rate / set_rate`, export
  lines (3.7). This document answers R-EM-1 (3.2, D10, D14).
- POSIX: nothing (thin-layers: a device cannot be opened by a path).
- Power management: clock providers resume before the host (`providers first`). `kw_pm_resume()` does not call the board clock hook (BC 4.14; INT-10).
- Kernel / modules: a thread aborted inside an eMMC call leaves the host lock taken and the device in mid-sequence
  (the open point of bus-class about mutexes of aborted threads); until that is solved, a program module that uses
  the eMMC must not be killed while it is inside a call. The next `resume` or `kw_emmc_restart()` repairs the device.

## 9. Work packages

All need F3 (generator, `reg.h`, simulated bus) and F5 (driver core). From bus-class: E0 needs W0 (`storage.h`, its
option block), E3 needs W6 (partition layer) for its storage cases, E4 and E5 need W1 (`kw/drivers/clock.h`); export lines
need TL3a, and every package the driver core of thin-layers (TL1). All shared hunks are committed by the single integrator with E0.

| Package | Files | Depends on |
|---|---|---|
| **E0 contract and skeleton** (integrator) | `kw/drivers/mmc.h`, `kw/emmc.h`, `drivers/mmc/mmc_core.c`, the export lines (thin-layers), header test; ALL shared hunks of section 2: option block, the `classes.json` line, `clock-names` of the SDHCI node, `KW_CFG_EMMC=1` (and `KW_CFG_FS_CACHE=512`) in `boards/ref_m3/board.cmake` and `boards/ref_m3_s/board.cmake`, `emmc_partitions.dtsi` with the two `board.dts` hunks, `tests/drivers/mmc/CMakeLists.txt` and the hunk of `tests/models/CMakeLists.txt` in their final form (every area inside `if(EXISTS ...)`), `check-inventory.tsv`; the three files of `subsys/emmc/` as a SKELETON that compiles and links: `kw_emmc_attach()` returns `KW_ENODEV`, `kw_emmc_detach()` `KW_OK`, the consumer calls `KW_ENODEV` | F3, F5, W0 |
| **E1 card model** | `tests/models/emmc_card_model.*`, `test_emmc_card_model.c` | none |
| **E2 fake host** | `tests/drivers/mmc/fake_mmc.c`, its binding and overlay, `mmc_fixture.*`, `fake_fixture.c` | E0, E1 |
| **E3 eMMC core** | the real `subsys/emmc/kw_emmc.c`, `kw_emmc_priv.h`, `kw_emmc_storage.c`; `test_emmc_core.c`, `test_emmc_errors.c`, `test_emmc_pm.c`, `test_emmc_fs.c`, on area `drv_mmc_fake` | E2; W6 |
| **E4 DW MSHC** | `drivers/mmc/dw_mshc*`, `dw_mshc.json`, `dw_mshc_model.*`, `dw_fixture.c`, `dw.overlay.dts`, `test_dw_mshc.c` | E0, E1, W1 |
| **E5 DWC_mshc** | `drivers/mmc/dwcmshc*`, `dwcmshc.json`, `dwcmshc_model.*`, `sdhci_fixture.c`, `sdhci.overlay.dts`, `test_dwcmshc.c` | E0, E1, W1 |
| **E6 options** | `kw_emmc_erase.c` (the real body), `kw_emmc_get_ext_csd()`, `kw_emmc_get_status()` with C16 (thin-layers), option cases C15; DMA paths of E4 / E5 with D13 / S13 | E3; E3, E4, E5 (DMA) |
| **E7 proof** | the cases of 6.4 that need an attached card, the suites of 6.5 on `drv_mmc_dw` and `drv_mmc_sdhci`, `test_mmc_sweep.c`, `derived/*`, `tests/emu/emmc_smoke`, `samples/emmc_fs`, `doc/drivers/mmc.md`, section 7 from `size.json` | E3, E4, E5 |

What makes the tracks independent. (1) The skeleton of E0: from E0 on every image of `ref_m3` and `ref_m3_s` configures,
links and runs, with the eMMC reported as "not fitted"; the `#error` of D17 cannot fire in between, because the board
option arrives in the same commit. (2) While the core is the skeleton, a host is tested BELOW probe: the test enables the
node's clocks, calls `kw_mmc_host_init()` and the driver's `x_hw_init()` (declared in the driver header for this), then
`kw_mmc_set_ios()` and `kw_mmc_request()` on the device, and walks the card model through CMD0 ... CMD7 by hand; the
interrupt line of a device that was not probed is off, so every request polls. These are D2, D4 to D6, D8 to D10, D12 and
S2, S4 to S7, S9, S12. The cases that need a probe with an attached card (D1, D3, D7, D11, D13 to D15 and S1, S3, S8,
S11, S13 to S15) are written in E4 / E5 inside `#if MMC_TEST_ATTACHED` and enter the gate with E7 (D13 / S13 with E6).
(3) One fixture file per host: E2, E4 and E5 share no file, and the CMake files are E0's and need no edit. (4) E3 runs
on the fake host only; the two real hosts meet the core in E7.

Order: E0 and E1 first, in parallel. Then E2 -> E3 on one track and E4, E5 on two others. E6 and E7 last.
Integrator-only files: `include/kw/kw_config.h`, `dts/bindings/classes.json`, `soc/*/soc.dtsi`, `boards/*`,
`tests/check-inventory.*`, `tests/drivers/mmc/CMakeLists.txt`, `tests/models/CMakeLists.txt`. Done = the package's suites
pass on `c01 c04` with 0 violations, the existing suites still pass, the four Arm CPUs compile, `kwdtgen.py lint` and
`kwcheck.py sources` are clean.

## 10. Needs confirmation (hardware owner); the default in use is in brackets

1. Which Synopsys host the chip has, its IP version, base address, interrupt, `cclk_in` / base clock. [placeholders; both drivers built and tested on models; of VERID only the low 16 bits are used, and only 0 / all ones refuse the controller]
2. DW: FIFO depth in words. [required property `fifo-depth`; placeholder 128 in the reference SoC; never read from FIFOTH]
3. IDMAC (32-bit descriptors) or ADMA2 present and usable. [not used: `KW_CFG_MMC_DMA=0`, no `kw,internal-dma`]
4. DW: a full or empty FIFO stops the card clock without data loss at the chip's clock ratio (contradiction B 6.1 item 5). [yes: PIO relies on it; otherwise lower `max-frequency` or use the IDMAC]
5. DW at 52 MHz: the hardware data time-out (0.32 s) is below a part's formal read limit. [accepted: `DRTO` is retried; a slow part needs a lower `max-frequency`]
6. SDHCI encodings: R1b commands issued without the controller's busy check (0x061A ...), CMD12 as a normal command 0x0C1A after the line resets (the standard asks for abort type 0x0CDB), CMD0 as 0x0000. [as stated; all in `dwcmshc_cmd_word()`]
7. DWC integration: rate of the divider's base clock (the required clock `core`; the capabilities field is not used), standard 10-bit divider, or divider in the clock controller, or PLL-enable step; Power Control byte; vendor area base; effect of CARD_IS_EMMC; card-detect pin tied; reset-pin bits. [standard divider; 0x0F; pointer at 0xE8; bit not set; pin tied; no reset pin: each a property of 3.6]
8. Board: data lines wired, highest clock, VCCQ, RST_n wired and EXT_CSD[162] programmed. [`bus-width` 1, 26 MHz, power class = larger of the 3.6 V and 1.95 V rows, no `cap-mmc-hw-reset`]
9. State left by kw-rom / kw-bl1: at most HS SDR at the same voltage; that CMD0 at 400 kHz also recovers a device left in HS200 is untested [A]. [CMD0, plus RST_n when wired]
10. Supply ramp after PWREN / Power Control, and whether the firmware controls a rail at all. [1 ms; rails always on]
11. Device cache. [off: data is durable when busy ends; `KW_CFG_EMMC_CACHE` for speed]
12. Who programs the non-volatile bytes (boot source in PARTITION_CONFIG, BOOT_BUS_CONDITIONS, BOOT_WP, RST_n_FUNCTION); and whether a device updates PARTITION_CONFIG atomically under a power cut when only its access bits change (UNKNOWN in the notes). [a factory tool; no CMD6 of this firmware names a non-volatile bit: the access bits are changed with set-bits / clear-bits (D10). A part that is not atomic there must not hold firmware slots in its boot areas: storage layout 2]
13. Does suspend remove the device's power; is sleep (CMD5) or a power-off notification wanted; do CMD7 (deselect) and CMD5 after SLEEP_NOTIFICATION leave the notification in force [A]. [clock stopped, full re-initialisation on resume; both options off]
14. Error mask 0xFDF90080 and the software limits of D7 are the note author's values [A]. [as stated]
15. An interrupt line for the host exists. [yes: the bindings require `interrupts`; without the line running the same code polls]
16. Alias under which a module finds the host with `kw_dev_find()` (thin-layers: no `/dev` name). [`mmc0` on every reference board (INT-12)]
17. SDHCI: TMCLK; and that with the Data Timeout Error status enable off the controller keeps waiting for the end of a write's busy phase and then reports transfer complete [A]. [yes: `SDH_EIE_WRITE` in `dwcmshc_request()`. If not, the request has to end when all blocks are taken and leave the rest to the core's busy poll: one place]
18. DW: width of a FIFO word (`HCON[9:7]`). [32 bits; anything else is refused at probe with `KW_ENOTSUP`]
19. DW: CLKDIV divides by 2 x n; some integrations use another encoding. [2 x n, in `dw_mshc_set_ios()`; another one needs a property in the shared binding, 3.6]
20. DW: `use_hold_reg` = 1 on every command is right up to 52 MHz only with the default drive / sample phase; whether the SoC has a phase setting outside the IP is UNKNOWN. [1; no phase code]
21. DW: an update-clock command WITHOUT `wait_prvdata` is taken while `data_busy` = 1 (used only to reach a device stuck in its programming state). [yes [A]; otherwise such a device needs RST_n or a power cycle]
22. DW: how a dropped command shows (HLE with `start_cmd` cleared or left set), whether a response error bit can be visible before Command Done, and whether TXDR follows the FIFO level after the last word. [every variant is handled: `dw_issue()`; error bits taken whenever read; RXDR / TXDR enabled only while words are outstanding]
23. Waits for the controller: 10 ms for a DW reset bit and for an SDHCI reset (Linux allows the DW reset up to 500 ms), 20 ms for "internal clock stable". [as stated: `dw_poll()`, `sdh_poll*()`, one constant each]
24. SDHCI ADMA2: Block Count Enable stays 0, as the DWC register text says. [0]
