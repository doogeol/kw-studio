# Boot, firmware side (kw-rtos)

Final design of what the firmware `kw-rtos` does about booting: its start from the information block, its packing script, the update
API with shell commands, start and confirmation of a trial, optional anti-rollback. ROM code and BL1 are separate projects (`kw-rom`,
`kw-bl1`) that share nothing with kw-rtos; the only link is the written boot contract (`docs/boot-contract.md`, version 1.0, "contract"
below). Nothing here includes, builds, copies or runs a file of those projects, and kw-rtos builds no boot loader. Storage is reached
only through the partition interface of the bus area (`kw_part_*`); the one exception is the question whether a NOR slot is
write-protected (`kw_flash_protection()`, 4.2). Places marked "(thin-layers)" follow `thin-layers.md` (order of the owner of 2026-12-24,
11:20: direct calls, exports as lines beside the functions); nothing here ever used a device file or an ioctl; "(INT-n)" marks the corrections of the integration review of 2026-12-24. Tags: [A] assumed, [E] size estimate (nothing of this document
was compiled by its author), [C] decided by the contract, [S: check] compiled or run by the second check on a sketch of the first form.

Revision 2, after two adversarial checks. What changed: the place of `kw_boot_init()` and one rule for core counts (F2), the clock
hand-over (F18), the result of a trial that hangs (F8), nothing is destroyed before the header of the new image was checked (F5),
the checks of the updater follow the contract line by line with the identity the ROM reports (F10), both BL1 copies are kept new
enough for both firmware copies (F15), the only confirmed image of a pair cannot be destroyed (F16), the medium of an update comes
from the partitions (F4), watchdog seconds reach both paths and are range-checked (F6), state words lie 16 bytes apart (contract 2.5).

Amended 2026-12-24, 15:40, after the review of start, update, build and operation together; places marked (OP-nn). What changed:
`kw_boot_cores()` is bounded by the cores of the build (F2); the updater is off by default and has no automatic confirmation (F7, 5);
the compiler checks the slot places (F4); a finished update starts nothing by itself and a trial names its slot (F6); the wish to go
down is stated once, at the begin (F9); until the confirmation nothing of kw-rtos touches the watchdog of a trial (F13); a protected
NOR slot is refused before anything is sent (4.2, 8); an image is for the boards of one chip (F10). Package W1 is implemented
(`include/kw/boot.h`, `subsys/boot/kw_boot.c`, `tests/subsys/boot`, `tests/target/kernel`): 3.2 and 4.1 show it with the changes it
still gets; section 9 lists them.

Amended 2026-12-26, decision of the owner: `kw_update_finish()` writes the trial word before the header, as contract 4.2 orders, so an
installed firmware is tried at the next reset behind a BL1 (F5, F6, 3.3, 4.2, 4.5). This reverses the sentence on F6 above.

## 1 Decisions

**F1. Component `boot` in `subsys/boot/`** with three parts: `kw_boot.c` (information block and request; the component is switched by
`KW_CFG_BOOT`), `kw_update.c` (`KW_CFG_UPDATE`), `kw_update_shell.c` (`KW_CFG_UPDATE_SHELL`). Rejected: update logic inside the shell or
the file system (must work without both). Cost: 2. (OP-03) The reset code and `kw_arch_start_secondaries()` call the first part, so every
firmware image lists the components `boot` and `crc`, as `smp_demo` and the images of `tests/target/` do; `kw_add_objects()` stops with
`set <s>: component arch with KW_CFG_BOOT=1 needs the components boot and crc` when a set lists `arch` without them, instead of an undefined
reference at the link. `KW_CFG_BOOT=0` is for a chip without a ROM of the contract: every core waits in `kw_arch_park` of this image, and
`kw/boot.h` offers empty inline forms (3.2), so other areas call it without `#if`.

**F2. `include/kw/boot_share.h` keeps the layout of arch-locks 3.6 byte for byte** (relay word 0, `info` 4..35, `req` 36..47, gates from
48). Changes, all inside the two arrays the boot area was asked to fill, plus two points for tests:

1. `uint32_t info[8]` becomes `struct kw_boot_info info` (32 bytes, contract 5.2); its first word is the version that never moves.
2. `uint32_t req[3]` becomes `struct kw_boot_req req` (contract 5.3). Code takes `&KW_BOOT_SHARE->info` and `&KW_BOOT_SHARE->req`.
3. `KW_BOOT_SHARE_VERSION` 1 is the contract's information `version`; it now also covers contract sections 6 and 7.
4. New constants for the fields. No size, offset or gate constant changes; the reserve stays 48 + 12 x (`KW_DT_NUM_CPUS` - 1).
5. One rule for cores, in place of what both documents said before. The reset code of core 0 calls `kw_boot_init()` after `.bss` is
   cleared and before `kw_soc_early_init()`. `kw_arch_start_secondaries()` stays where arch-locks has it (in `main()`, after
   `kw_kernel_init()`) and releases the cores 1 .. `kw_boot_cores()` - 1, no other. `kw_boot_cores()` = min(`cores` of the block,
   `KW_CFG_NUM_CORES`) with a valid block (OP-01): a ROM that knows fewer cores is safe, and an image built for 2 cores of a chip with 4
   leaves cores 2 and 3 parked, because it has neither a stack nor a kernel row for them. Without a valid block it is 1: no gate is known
   then (contract 5.2). `KW_BOOT_NUM_CPUS` (cores of the devicetree) means gates + 1 and is used for two things only: the reserve of the
   block, and the test that a valid block does not name MORE cores than there are gates, which is fatal (`kw_fatal_hook(6, NULL)`): those
   cores poll RAM that this image uses for something else.
6. Rule for the linker script: the last 4,096 bytes of data RAM (loader data area) are overwritten at every start; data meant to
   survive a warm reset must lie elsewhere.
7. For host tests: `KW_BOOT_SHARE_BASE` and `KW_BOOT_NUM_CPUS` may be defined by a test (an array of the stub; a core count) and
   default to the devicetree's values; the gate's `entry` is `uint32_t`, so a gate has the contract's 12 bytes on a 64-bit build
   machine too (with a pointer the header's own size assertion failed there [S: check]).

**F3. No valid block = "no loader".** `kw_boot_info()` returns NULL, the update API answers `KW_ENODEV`, only core 0 runs on a port that
releases cores through the ROM's gates, and the firmware still runs (debugger, simulation, a board without ROM contract).
`KW_CFG_BOOT_REQUIRE_INFO` = 1 turns it into `kw_fatal_hook(6, NULL)`. Rejected: guessing a slot. The firmware copies the block to
private RAM at start: later code never depends on the shared bytes.

**F4. Slots are partitions with `kw,index` 1..4** (1, 2 BL1 copies, 3, 4 firmware copies), found with `kw_part_find()`; the index is
unique on a board, so a devicetree describes the slots of ONE medium, and updates work on that medium only. (OP-11) Both sides of the
comparison with the contract's table are constants of the image, so the COMPILER makes it: the generator writes the place of each slot
as facts (`KW_DT_SLOT<n>_START`, `_COUNT`, `_HWPART`, `KW_DT_SLOT_UNIT`), the medium is the constant `KW_UPDATE_MEDIUM` (boot areas of an
eMMC = 1, its user area = 2, a flash device = 3), and one `_Static_assert` per slot stops the build with `slot <n> is not where boot
contract 3 puts it`: the firmware's devicetree and the ROM's frozen numbers are separate copies, this is where an error shows, on the
developer's desk and not on the device. `medium` of the information block only decides whether this start came from that medium: if so,
`fw_slot` and `bl1_slot` are running slots and protected; if not (stream, the board's other medium), no slot of the update medium runs
and the rule of contract 4.2 for such a system applies. On the reference board the described medium is the eMMC boot areas: a firmware
that the ROM started from the NOR can repair the eMMC, not the NOR. No partition index of an image ever crosses to another project;
slot numbers do [C]. Rejected: the table in the image with a comparison at start (336 against 84 B on Cortex-M0 [S: sketch]).

**F5. One streaming writer** takes the image file as the packing tool wrote it, holds back the header (128 bytes of RAM; the other 384
bytes of its block are ignored by contract 2.1) and checks it BEFORE it changes anything on the medium; then it writes in the order of
contract 4.2 (destroy header, erase, payload, read back and compare the CRC, state record with the trial word (F6), header last) and never touches the slot the system runs from. A wrong
file (other board, old version, an upload shifted by one byte) therefore leaves the fall-back copy as it was; in the first form
`kw_update_begin()` destroyed it before a byte of the new image had been seen. Rejected: header first with a "valid" flag; image in a
file, then copied.

**F6. Installing writes the trial word; one trial call for both paths.** (OP-14, reversed by the owner on 2026-12-26) `kw_update_finish()`
writes the trial word before the header, in the order of contract 4.2, and leaves the slot PENDING. So no power cut leaves a complete new
header that nothing calls a trial; until that day the slot was NEW and `kw_update_trial()` set the word later.
`kw_update_trial(slot, wdt_s)` writes the request (slot, watchdog seconds 0..255) and resets; it sets the trial word only in a slot
that is NEW, one that a tool filled. On the direct path the ROM consumes the request and arms the watchdog. On the BL1 path BL1 acts on
the trial word in storage and arms the watchdog with the seconds, which the ROM leaves in the request for it [C 5.3]. BL1 images are
always tried through the request.
The price, accepted with the decision [C 4.4, row "(4) header"]: on the BL1 path any reset between the installation and
`kw_update_trial()` starts the new firmware on trial with the default seconds of the BL1 build only, and one that hangs then stands
until something resets the chip. So an application calls `kw_update_trial()` right behind `kw_update_finish()`, or `kw_update_revoke()`. A
PENDING slot also keeps an update of the other pair waiting (`KW_EBUSY`) from the installation to the end of the trial, also while a BL1
has marked it TRIED and it runs: a slot that waits beside it would be marked as the trial that came back. Only an image that nothing can try
stays NEW: one that the ROM loads on a chip with `KW_CFG_BOOT_NO_RETAINED_RAM`, installed without the CONFIRMED flag.
More than 255 seconds is `KW_EINVAL` (unchecked, 300 s would have become 44 s and set a
firmware-owned bit [S: check]). Rejected: two calls the application must choose between.

**F7. Confirmation is explicit.** `kw_update_confirm()` is called by the application after its own checks; it sets the confirm word of
the BL1 slot first, when BL1 ran on trial or as last resort, then that of the running firmware slot [C 4.3]. It may be repeated.
Rejected: confirming at start (an image that starts but cannot do its job would lock itself in), also as an option: an application that
wants it calls `kw_update_confirm()` behind `kw_update_init()` (OP-05).

**F8. The result of a trial is known after the restart** without a storage write by the image on trial: the request carries the
firmware-owned bit `KW_BOOT_REQ_TRIAL_SENT` (bit 17), which the loaders pass through [C]. The image that runs ON trial leaves the bit
where it is and clears it only when it confirms; every other start reads and clears it. So the old image finds it set whenever the
trial came back: refused by a loader, hung, faulted, or reset without a confirmation. (In the first form the new image cleared the
bit at its own start, so the usual failure left no trace: R reported NONE and the slot stayed PENDING [S: check].) The old image
then sets tried[0] of that slot [C 4.3]: the state is TRIED on both paths and `kw_update_trial()` refuses the slot (`KW_EPERM`).

**F9. Versions go up.** The updater refuses an image whose `version` is not above the running one of its pair (`KW_EVERSION`), because
the loaders prefer the higher confirmed version [C]. `KW_UPDATE_F_DOWNGRADE` of `kw_update_begin()` allows it, for a firmware and for a
BL1. The wish is stated there and nowhere else (OP-13): the call that would have to repeat it is made by the NEW image, which does not
know it, and two confirmed slots then undid the downgrade at the next reset without a message. So the confirmation itself tidies up:
in a start of a stage that was not confirmed before (`how` 2 or 3), a CONFIRMED partner of the running slot with a version that is not
lower and with another header (`hdr_crc`) loses its header. Both conditions matter: a start of a confirmed image destroys nothing (its
higher partner may have been passed over for one read error), and the copy that `kw_update_mirror_bl1()` made is the same image and
stays. Rejected: a "preferred slot" record (one more thing every ROM would have to read for ever).

**F10. The updater checks what a loader would refuse, before it destroys anything:** all checks of contract 2.3 from 0x11 to 0x1B in
their order, bounds before sums: magic, header version, header CRC, type, `flags_req`, CPU kind, identity, range (sizes against the
slot; load window of the path the image will take: below the loader area when a BL1 will load it, all of code RAM on the direct
path, inside the loader area for a BL1 image), `min_rom` against the ROM version of the information block, `min_bl1`, anti-rollback
level. Identity is that of the device, not of the build: chip id from the information block, board id from `kw_board_boot_id()`
(default: the build's constant `KW_BOOT_BOARD_ID`; 0 = unknown: every board passes), CPU kinds from the mask `KW_BOOT_CPU_ACCEPT` (section
5). A wrong image never becomes "usable" on the medium. (An image shared by two boards, running on the second, refused updates for its
own board in the first form [S: check].) (OP-12) An image may list further BOARDS of its chip, not further chips: it is linked for the
memory map, the core count and the crash area of one chip, and nothing compares those of another one. `kw_boot_image()` refuses such an
entry; a chip with another id gets its own image, a silicon revision shares the id.

**F11. Anti-rollback is an option** (`KW_CFG_BOOT_ROLLBACK`, default 0), with one floor per image type [C 4.6]. The floors live behind
two SoC hooks that take the type (OTP or a monotonic counter; unknown, PLACEHOLDER with a model). The updater refuses an image below
the floor of its type; the confirmation raises the floor of each type whose running image it confirmed, never before [C]. Loaders
enforce it only if they were built with a floor.

**F12. `scripts/kwimg.py` packs firmware images only** (BL1 images are packed by kw-bl1's own tool). It re-implements header, CRC and
checks from the contract and is tested against the contract's byte vectors.

**F13. A loader's watchdog is the application's business.** Flag 2 of the information block says one runs at the jump, whoever started
it [C]; the application serves or stops it through the watchdog class. **Until the confirmation nothing of kw-rtos feeds, stops or
reprograms a watchdog that flag 2 reports in a trial start** (OP-10): it is the deadline of the trial, and an image that hangs outside
its supervised threads would otherwise run unconfirmed for ever. `kw_boot_trial_pending()` tells the code that has to know: the
watchdog drivers leave the hardware alone in `probe` and refuse to suspend (`kw_wdt_trial_hold()`, bus-class D27), and
`kw_sup_start(wdt, ...)` and `kw_wdt_service_start()` answer `KW_EPERM`. In every other start `main()` calls one of the two between
`kw_dev_init(0)`, which probes every watchdog, and `kw_kernel_start()`, because `kw_dev_init(1)` can last longer than the time-out
(bus-class 4.13; INT-03). In a trial start the seconds of `kw_update_trial()` must cover the whole way to the confirmation, and the
application repeats the call behind it: self-test, `kw_update_confirm()`, then supervision. An application that ignores the `KW_EPERM` is reset once after its confirmation and then starts as a confirmed image. A call of `kw_wdt_feed()`
by the application itself is its own decision and works (a chip whose watchdog runs from reset with a time-out shorter than the
self-test needs it).

**F14. Tests use a stub** that writes an information block (and, on the simulator, parks cores) as the contract says. It is not a boot
loader and is not called BL0 or BL1. There are three forms, each where it is needed (OP-02): `tests/subsys/boot/boot_stub.c` for host tests;
`tests/target/kernel/stub.S`, a program at address 0 of the simulated chip with relay and gates, behind which the kernel and start tests of
`tests/emu/kernel/` run (implemented); and `scripts/kwemu/bootstub.py` for everything that starts an image without a ROM program: `kw run`,
`tests/emu/paths`, the systems tests, `tests/emu/boot`. Without it such a run finds no block and is a one-core run without a word.
`prepare(machine, cores, reason, chip_id=0x4B7F, rom_version=1)` writes relay word 0; the information block with version 1, `rom` = chip id
and ROM version, medium 4, `reset` = reason (1 first start, 4 after a reset that the firmware asked for, 3 after the emulated watchdog),
the emulated cores, no BL1, `fw_slot` 0, `fw_how` 4, `clk_hz` 0 and the CRC; the request as the ROM leaves it (contract 5.3: valid: bits 7:0
cleared and `check` renewed, flag 0 of the block set if one of them was set; else magic cleared; at power-on zero); r0 and r1 of core 0 as
contract 7 says. Every core starts at the reset vector of the image and parks itself in its `kw_arch_park`. `kwrun.py` takes its
`write_info()` from there, so the block is composed in one place.

**F15. Both BL1 copies serve both firmware copies** [C 4.2]. A firmware with `min_bl1` = v is accepted only if no usable BL1 slot holds
a version below v; a BL1 image is refused if its version is below the `min_bl1` of a usable firmware slot (`KW_EVERSION`).
`kw_update_mirror_bl1()` copies the confirmed running BL1 into the other BL1 slot, confirm word included, which is the step between
"new BL1 confirmed" and "firmware that needs it". Reason: with BL1 v3 beside v2 and two firmware copies that need 3, one decayed
BL1 slot left a device whose ROM started v2, which refused both firmware copies, for ever [S: check].

**F16. The last confirmed image of a pair is never destroyed.** `kw_update_begin()` (also with `KW_UPDATE_F_FORCE`) and
`kw_update_revoke()` refuse a target that is confirmed while its partner is not (`KW_EPERM`) [C 4.2].

**F17. Confirm in advance, where a trial is impossible.** With the chip fact `KW_CFG_BOOT_NO_RETAINED_RAM` (the request does not survive
a reset) an image the ROM loads can only be installed with its confirm word written by the updater: `KW_UPDATE_F_CONFIRMED`, refused
otherwise. There is no automatic return then [C 4.3]. Together with `KW_UPDATE_F_DOWNGRADE` it is refused as well (`KW_EPERM`): the lower
image would never start beside the higher confirmed one, so nobody could tidy up (F9).

**F18. Clock.** (`decisions/shared.md` 21, 10:50 A.3 and 10:55 point 2; INT-10; OP-18.) A board with a clock hook (`KW_CFG_BOARD_CLOCK_INIT=1`)
runs `kw_board_clock_init()` at EVERY start, whatever the information block says (as implemented the reset code calls it, directly behind
`kw_soc_early_init()`): a loader that set the same CPU rate may have set
other peripheral clocks, and wrong baud rates would come without a message. The hook begins by selecting a safe source, so it works
from the reset state and from any tree a BL1 left. A board without the hook runs with the clock it gets; a rate that is stated and
wrong (`clk_hz` other than `KW_CFG_CPU_HZ`, or 0 with flag 5) is fatal there (`kw_fatal_hook(6, NULL)`). `clk_hz` = 0 without flag 5 means
"reset clock, not stated" and is accepted. `kw_boot_clock_ready()` = flag 5 set and `clk_hz` equal to `KW_CFG_CPU_HZ` is information for the
application; the start code does not ask it.

## 2 Files

```
include/kw/boot_share.h        the firmware's own view of contract 5: layout (arch-locks), structs and constants (this design)
include/kw/boot.h              kw_boot_init(), kw_boot_info(), cores, clock, request, trial, reset
include/kw/update.h            update API
subsys/boot/CMakeLists.txt     component boot: ENABLE KW_CFG_BOOT; SOURCES_IF KW_CFG_UPDATE kw_update.c, KW_CFG_UPDATE_SHELL kw_update_shell.c
subsys/boot/kw_boot.c          validation and private copy of the information block; request
subsys/boot/kw_update.c        slot states, writer, trial, confirmation, revocation, BL1 mirror, static check of the slot places
subsys/boot/kw_update_shell.c  commands boot and update
                               exports for modules are lines beside the functions, group boot (3.5; thin-layers)
subsys/boot/boot.gates         four deny lines (3.5)
scripts/kwemu/bootstub.py      the block for an image that kwemu starts without a ROM program (F14)
scripts/kwimg.py               pack / info / verify / medium / send
cmake (existing helper file)   function kw_boot_image(): firmware.img after the link, from the options of section 5
tests/subsys/boot/             test_boot.c, test_update.c, test_update_cut.c, test_update_shell.c; boot_stub.c, boot_stub.h;
                               img.c (builds images inside tests); vectors.h (byte vectors of the contract, typed in once)
tests/tools/test_kwimg.py      the packing script against the contract's vectors
tests/emu/boot/                firmware start on kw-rtos's own Cortex-M0 simulator with bootstub.py; the start through a ROM program (relay,
                               gates, warm reset) is in tests/emu/kernel/ behind tests/target/kernel/stub.S
doc/boot.md                    user's guide: start, update, trial, confirmation, BL1 mirror, commands; what to provision in a
                               factory (slots, confirm words, eMMC: 512-byte emulation, boot area size, WR_REL_SET for layout 2)
```

## 3 Interfaces

### 3.1 `include/kw/boot_share.h` (the part of this design; relay word as arch-locks 3.6)

```c
#define KW_BOOT_SHARE_VERSION   1
#ifndef KW_BOOT_SHARE_BASE              /* a host test points it at an array of its stub (F2) */
#define KW_BOOT_SHARE_BASE      KW_DT_DATA_RAM_BASE
#endif
#ifndef KW_BOOT_NUM_CPUS                /* gates of the block + 1: the cores of the chip, not of the build (F2) */
#define KW_BOOT_NUM_CPUS        KW_DT_NUM_CPUS
#endif
struct kw_boot_info {                   /* 32 bytes at KW_BOOT_SHARE_BASE + 4; contract 5.2 */
    uint32_t version;                   /* KW_BOOT_SHARE_VERSION */
    uint32_t rom;                       /* chip id << 16 | ROM version */
    uint8_t  medium;                    /* KW_BOOT_MEDIUM_*: medium of bl1_slot and fw_slot */
    uint8_t  reset;                     /* KW_BOOT_RESET_* */
    uint8_t  cores;                     /* cores the ROM parks + 1 */
    uint8_t  flags;                     /* KW_BOOT_F_* */
    uint8_t  bl1_slot, bl1_how;         /* 1, 2 or 0; KW_BOOT_HOW_* */
    uint8_t  fw_slot, fw_how;           /* 3, 4 or 0 (stream) */
    uint8_t  reject[4];                 /* reject code of slot 1..4 (contract 2.3) */
    uint32_t bl1_version;               /* 0 = no BL1 ran */
    uint32_t clk_hz;                    /* CPU clock at the jump, 0 = unknown */
    uint32_t crc;                       /* CRC-32 of the 28 bytes before */
};
struct kw_boot_req { uint32_t magic, cmd, check; };     /* 12 bytes at + 36; check = ~cmd */
struct kw_boot_gate { uint32_t cmd, ack, entry; };      /* 12 bytes each from + 48; entry: bit 0 set on Cortex-M */
#define KW_BOOT_REQ_MAGIC       0x3151524B
#define KW_BOOT_REQ_TRY_BL1(s)  (s)                     /* s = 1, 2 */
#define KW_BOOT_REQ_TRY_FW(s)   (((s) - 2) << 2)        /* s = 3, 4 */
#define KW_BOOT_REQ_RECOVERY    0x00000010
#define KW_BOOT_REQ_WDT(sec)    (((sec) & 0xFF) << 8)   /* 0..255; kw_update_trial() refuses more */
#define KW_BOOT_REQ_LOADER_BITS 0x0000FFFF
#define KW_BOOT_REQ_NO_MODULES  0x00010000              /* firmware-owned: start without modules (modules area) */
#define KW_BOOT_REQ_TRIAL_SENT  0x00020000              /* firmware-owned: a trial was asked for and has not ended well yet (F8) */
enum { KW_BOOT_MEDIUM_EMMC_BOOT = 1, KW_BOOT_MEDIUM_EMMC_USER, KW_BOOT_MEDIUM_NOR, KW_BOOT_MEDIUM_STREAM };
enum { KW_BOOT_HOW_NONE, KW_BOOT_HOW_CONFIRMED, KW_BOOT_HOW_TRIAL, KW_BOOT_HOW_LAST_RESORT, KW_BOOT_HOW_STREAM };
enum { KW_BOOT_RESET_UNKNOWN, KW_BOOT_RESET_POWER, KW_BOOT_RESET_PIN, KW_BOOT_RESET_WATCHDOG, KW_BOOT_RESET_SOFTWARE,
       KW_BOOT_RESET_LOCKUP, KW_BOOT_RESET_BROWNOUT };
#define KW_BOOT_F_REQ 0x01      /* a request was consumed */
#define KW_BOOT_F_RECOVERY 0x02 /* recovery asked for and not served */
#define KW_BOOT_F_WDT 0x04      /* a watchdog runs at the jump, whoever started it: serve or stop it */
#define KW_BOOT_F_BL1_SIG 0x08
#define KW_BOOT_F_FW_SIG 0x10
#define KW_BOOT_F_CLK 0x20      /* clock tree differs from reset; clk_hz is valid */
_Static_assert(sizeof(struct kw_boot_info) == 32 && sizeof(struct kw_boot_req) == 12 &&
               sizeof(struct kw_boot_gate) == 12, "boot contract 5");
```

### 3.2 `include/kw/boot.h`

```c
#if KW_CFG_BOOT
/* Reads the shared block once: checks version and CRC, copies the information block to private RAM, takes
 * the firmware-owned request bits and clears the request word; only KW_BOOT_REQ_TRIAL_SENT stays while this
 * start is itself the trial (F8). Called by the reset code of core 0 after .bss is cleared and before
 * kw_soc_early_init(); calls nothing that needs the kernel.
 * KW_OK; KW_ENOENT no valid block ("no loader"). Ends in kw_fatal_hook(6, NULL) when a valid block names more
 * cores than KW_BOOT_NUM_CPUS or, on a board without a clock hook, states a wrong CPU clock (F18). */
int kw_boot_init(void);
/* The private copy, or NULL when kw_boot_init() found no valid block. Any context. */
const struct kw_boot_info *kw_boot_info(void);
/* Cores that kw_arch_start_secondaries() may release, core 0 included: min(cores of the block,
 * KW_CFG_NUM_CORES); 1 without a valid block. Any context. */
uint32_t kw_boot_cores(void);
/* 1 = an earlier stage set the clock tree and the CPU clock is KW_CFG_CPU_HZ (flag 5 and clk_hz); else 0.
 * Information only: a board with a clock hook runs it at every start all the same (F18). Any context. */
int kw_boot_clock_ready(void);
/* Bits 31:16 of the request found at this start (KW_BOOT_REQ_NO_MODULES ...). Any context. */
uint32_t kw_boot_request_bits(void);
/* 1 in a start whose fw_how or bl1_how is KW_BOOT_HOW_TRIAL, from kw_boot_init() until kw_update_confirm() has
 * set the confirm word of every stage that ran on trial; else 0. With flag KW_BOOT_F_WDT of the block the
 * watchdog belongs to the trial meanwhile (F13). Any context. */
int kw_boot_trial_pending(void);
/* Ends that state. kw_update_confirm() calls it, nobody else. */
void kw_boot_trial_end(void);
/* Writes the request for the next start: cmd = (current valid cmd & ~clear) | set; magic and check renewed;
 * with a data cache the block is cleaned to RAM. Thread or boot context, one caller at a time. KW_OK. */
int kw_boot_request(uint32_t set, uint32_t clear);
/* Syncs every storage device and quiesces an eMMC (one call of the storage component), then asks the
 * architecture for a system reset. Without KW_CFG_STORAGE: the reset alone. Thread context. */
void kw_boot_reset(void) __attribute__((noreturn));
#else   /* a chip without a ROM of the contract: every core waits in kw_arch_park of this image (F1). kw_boot_trial_end(),
         * kw_boot_request() and kw_boot_reset() are not declared: a caller has decided to have the block */
static inline int kw_boot_init(void) { return KW_ENOENT; }
static inline const struct kw_boot_info *kw_boot_info(void) { return NULL; }
static inline uint32_t kw_boot_cores(void) { return KW_CFG_NUM_CORES; }
static inline int kw_boot_clock_ready(void) { return 0; }
static inline uint32_t kw_boot_request_bits(void) { return 0u; }
static inline int kw_boot_trial_pending(void) { return 0; }
#endif
```

### 3.3 `include/kw/update.h`

```c
enum kw_update_state {
    KW_UPD_EMPTY,       /* header block all 0x00 or all 0xFF */
    KW_UPD_INVALID,     /* header refused: see reject */
    KW_UPD_NEW,         /* usable, no state word set: placed by a tool, or nothing can try it (F6) */
    KW_UPD_PENDING,     /* usable, trial word set, not tried yet: what kw_update_finish() leaves */
    KW_UPD_TRIED,       /* usable, trial set and at least one tried word, not confirmed: a trial did not end well */
    KW_UPD_CONFIRMED
};
struct kw_update_slot {                 /* 24 bytes */
    uint8_t  slot, type, state, reject; /* reject: code of contract 2.3 for KW_UPD_INVALID, else 0 */
    uint8_t  running, tried, pad[2];    /* running: this start came from the slot; tried: tried words set */
    uint32_t version, payload_size, hdr_crc, rollback;
};
enum kw_update_result { KW_UPD_R_NONE, KW_UPD_R_TRIAL, KW_UPD_R_LAST_RESORT, KW_UPD_R_RETURNED };
/* flags of kw_update_begin(), and of nothing else: */
#define KW_UPDATE_F_DOWNGRADE 0x01      /* accept a version not above the running one (F9) */
#define KW_UPDATE_F_FORCE     0x02      /* write although the running slot is not confirmed; never into the last
                                           confirmed slot of a pair (F16) */
#define KW_UPDATE_F_CONFIRMED 0x04      /* finish writes the confirm word; only with KW_CFG_BOOT_NO_RETAINED_RAM,
                                           for an image the ROM loads, and not with DOWNGRADE (F17) */
struct kw_update {                      /* 664 bytes [compiled, M0 and M3]; the caller provides it, e.g. static */
    const struct kw_partition *part;
    uint32_t pos, total, crc, flags;    /* pos: bytes of the image file taken so far */
    uint8_t  slot, type, unit512, open;
    uint8_t  head[128];                 /* header, held back until kw_update_finish(); bytes 128..511 of its block are
                                         * dropped and written as 0xFF, as contract 2.1 says */
    uint8_t  buf[512];                  /* collects one block of payload */
};

/* All functions: thread context, may block for the time the storage needs (erasing a NOR slot takes seconds);
 * one caller at a time (internal mutex, KW_EBUSY for a second writer). Calls that read or change a state
 * record use one static block buffer of 512 bytes inside kw_update.c. A slot whose partition is missing
 * (board without BL1 update) answers KW_ENODEV everywhere. */

/* Finds the slot partitions, reads the version of the running image, marks a trial that came back (F8). The places
 * were checked by the compiler (F4). KW_OK; KW_ENODEV no valid information block, or the storage device is not ready;
 * KW_EIO. Called after the storage devices are ready; it may be called again until it has returned KW_OK. */
int kw_update_init(void);
/* State of slot 1..4, read from the medium now. KW_OK; KW_EINVAL; KW_EIO; KW_ENODEV. */
int kw_update_slot(uint32_t slot, struct kw_update_slot *out);
/* What this start was (F8). After kw_update_init(). */
enum kw_update_result kw_update_result(void);
/* Prepares writing an image of `type` (1 BL1, 2 firmware) into the slot of that pair the system does not run
 * from. Nothing on the medium changes yet. KW_OK; KW_EPERM the running slot is not confirmed (without FORCE),
 * the target is the last confirmed slot of its pair, the partition is read-only, or CONFIRMED is not
 * allowed; KW_EPROT a byte of the target slot is write-protected in the flash chip (4.2); KW_EINVAL the erase
 * block of a NOR does not divide 4096; KW_EBUSY the other pair has a trial pending or running, or a writer is open; KW_ENODEV. */
int kw_update_begin(struct kw_update *u, uint32_t type, uint32_t flags);
/* Takes the next len bytes of the image file, any chunk size. When the first 512 bytes are there the header
 * is checked; an error up to here leaves the slot as it was. Then the old header is destroyed and, on NOR,
 * the slot is erased as far as the image reaches (this call blocks for that), and every later error ends
 * the update with a slot without header. KW_ENOEXEC bad header (2.3) or wrong type; KW_EVERSION version,
 * anti-rollback level or the rule of F15; KW_ENOSPC larger than the slot; KW_EINVAL more bytes than the
 * header announced; KW_EIO. */
int kw_update_write(struct kw_update *u, const void *data, uint32_t len);
/* Ends the file: reads the payload back and compares the CRC, writes the state record with the trial word (F17: with the
 * confirm word), then the header block; reads both back. Afterwards the slot is KW_UPD_PENDING (or CONFIRMED); behind a
 * BL1 the next reset tries it, else kw_update_trial() (F6). KW_OK; KW_EINVAL file too short; KW_EIO (slot without header). */
int kw_update_finish(struct kw_update *u);
/* Gives up an open update; if the header was already destroyed the slot stays without header. */
void kw_update_abort(struct kw_update *u);
/* Asks the loaders to start `slot` once (watchdog wdt_s seconds, 0 = none) and resets: sets the trial word if it is not
 * set and reads it back, writes the request, calls kw_boot_reset(). Returns only on error: KW_EINVAL wdt_s above 255 or
 * slot outside 1..4; KW_ENOENT the slot is EMPTY or INVALID; KW_EPERM it runs, or is CONFIRMED or TRIED (install the
 * image again); KW_EBUSY another slot is KW_UPD_PENDING or runs on trial; KW_EPROT its head is write-protected; KW_EIO; KW_ENODEV. */
int kw_update_trial(uint32_t slot, uint32_t wdt_s);
/* Accepts what runs: sets the confirm word of the running BL1 slot, then of the running firmware slot, where
 * they are not set; clears KW_BOOT_REQ_TRIAL_SENT; ends the trial (F13); with KW_CFG_BOOT_ROLLBACK raises the floors;
 * destroys the header of a partner that would win over the image just accepted (F9). May be repeated. KW_OK; KW_EPERM
 * BL1 partition read-only (the firmware slot is confirmed all the same); KW_EPROT the head of a running slot that needs
 * its word is write-protected (nothing was changed); KW_EIO; KW_ENODEV. */
int kw_update_confirm(void);
/* Destroys the header of a slot. KW_OK; KW_EPERM the system runs from it, or it is the last confirmed slot of
 * its pair; KW_EPROT write-protected; KW_EIO. */
int kw_update_revoke(uint32_t slot);
/* Copies the running BL1, which must be confirmed, into the other BL1 slot with its confirm word (F15).
 * KW_OK (also when that slot already holds the same image); KW_EPERM no confirmed BL1 slot of this medium
 * runs, or the partition is read-only; KW_EPROT; KW_EIO. */
int kw_update_mirror_bl1(void);
/* Weak board hook: the board id of the board the image runs on (F10, section 5). Default: KW_BOOT_BOARD_ID. Any
 * context; systems.md prints it in $KS,boot. */
uint32_t kw_board_boot_id(void);
```

### 3.4 Shell commands (`KW_CFG_UPDATE_SHELL`) and the packing script

```
boot                      path (direct / BL1 version), medium, reset reason, ROM, clock, flags, slots with how and reject names
update status             one line per slot: <slot> bl1|fw <state> v<version> <payload size> [running]; tools read it (systems 4.6)
update put bl1|fw <size> [down] [force]   receives <size> bytes of an image file on the console in two steps (4.6) into the free slot;
                          down = KW_UPDATE_F_DOWNGRADE, force = KW_UPDATE_F_FORCE
update file bl1|fw <path> [down] [force]  the same from a file of the file system (only with the file system)
update trial <slot> [seconds]   kw_update_trial(); seconds 0..255, default 0
update confirm            kw_update_confirm()
update mirror             kw_update_mirror_bl1()
update revoke <slot>      kw_update_revoke()

python3 scripts/kwimg.py pack firmware.elf -o firmware.img --version N --cpu KIND --id CHIP:BOARD [--id C:B ...]
        --code-ram BASE:SIZE --loader-size N [--data-ram BASE:SIZE] [--min-bl1 N] [--min-rom N] [--rollback N]
        [--stamp N] [--state new|trial|confirmed] [--sig FILE] [--direct]
python3 scripts/kwimg.py pack --raw payload.bin --load ADDR [--entry ADDR] -o firmware.img ...     # a payload without ELF
python3 scripts/kwimg.py info firmware.img
python3 scripts/kwimg.py verify firmware.img --chip ID [--board ID] [--bl1 VERSION | --rom VERSION]
python3 scripts/kwimg.py medium --layout 1|2|3 -o OUT --slot 3=FILE|4=FILE ...   # firmware slots only; a whole medium: release/kwrelease.py
python3 scripts/kwimg.py send PORT firmware.img bl1|fw [--downgrade] [--force] [--baud N]   # host side of "update put" (4.6)
```

### 3.5 Export lines (thin-layers), group `boot`

```c
/* subsys/boot/kw_boot.c */
KW_EXPORT_HEADER(boot, "kw/boot.h");
KW_EXPORT(boot, kw_boot_info);
/* subsys/boot/kw_update.c, compiled only with KW_CFG_UPDATE */
KW_EXPORT_HEADER(boot, "kw/update.h");
KW_EXPORT(boot, kw_update_result);
KW_EXPORT(boot, kw_update_slot);
KW_EXPORT(boot, kw_update_confirm);
```

Each line stands behind its function. These four are the whole group (OP-17): what a module application needs to see how it was started
and to confirm. The writer (`begin`, `write`, `finish`, `abort`, `trial`, `revoke`, `mirror_bl1`) is not exported: the unload protocol has no purge
for it, so a module that is ended between two calls would leave the update open for ever. An image without `KW_CFG_UPDATE` does not
compile the second file and has only the first name; no file is edited for it. With `KW_CFG_USERSPACE=1` the four names stand as `deny`
lines in `subsys/boot/boot.gates` (13:25; a line for a name that an image lacks is skipped): an isolated program neither reads the boot
information nor confirms an update.

## 4 Algorithms

### 4.1 Start

```c
static struct kw_boot_info info;                    /* private copy, 32 bytes; version 0: there was no valid block */
static uint32_t request_bits;
static volatile uint8_t trial;                      /* this start is a trial that nobody has confirmed yet (F13) */

static int wrong_clock(void)                        /* a rate that is stated and wrong (F18) */
{
    return info.clk_hz != KW_CFG_CPU_HZ && (info.clk_hz != 0 || (info.flags & KW_BOOT_F_CLK));
}

int kw_boot_init(void)                              /* kw_boot.c */
{
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t keep = 0;

    info = KW_BOOT_SHARE->info;
    if (info.version != KW_BOOT_SHARE_VERSION || info.crc != kw_crc32(0, &info, offsetof(struct kw_boot_info, crc))) {
        info.version = 0;
    } else {
        if (info.cores > KW_BOOT_NUM_CPUS || (!KW_CFG_BOARD_CLOCK_INIT && wrong_clock()))
            kw_fatal_hook(6, NULL);                 /* cores whose gates this image does not reserve, or a wrong clock */
        trial = info.fw_how == KW_BOOT_HOW_TRIAL || info.bl1_how == KW_BOOT_HOW_TRIAL;
        if (trial)
            keep = KW_BOOT_REQ_TRIAL_SENT;          /* stays until kw_update_confirm(): F8 */
    }
    request_bits = 0;
    if (rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd) {
        request_bits = rq->cmd & ~(uint32_t)KW_BOOT_REQ_LOADER_BITS;
        rq->cmd &= keep;                            /* every bit has acted: the loaders' rest goes too (contract 5.3) */
        rq->check = ~rq->cmd;
    }
    return info.version ? KW_OK : KW_ENOENT;
}

uint32_t kw_boot_cores(void)
{
    if (!info.version)
        return 1;
    return info.cores < KW_CFG_NUM_CORES ? info.cores : KW_CFG_NUM_CORES;       /* never a core the build has no stack for (OP-01) */
}

int kw_boot_trial_pending(void) { return trial; }
void kw_boot_trial_end(void) { trial = 0; }
```

`kw_crc32(crc, data, len)` is the running CRC of the modules area (`kw/crc.h`); no second CRC function exists in kw-rtos.

Caller: the reset code of core 0 (`kw_reset` of the architecture area), after `.bss` is cleared and before `kw_soc_early_init()`, inside
`#if KW_CFG_BOOT`; with `KW_CFG_BOOT_REQUIRE_INFO` a result other than `KW_OK` goes to `kw_fatal_hook(6, NULL)`. The reset code has already
written the relay word (or VTOR) and masked interrupts, as arch-locks 3.9 does; it ignores r0 and r1 of the jump. Nothing else changes in
the start order of arch-locks: `main()` calls `kw_arch_start_secondaries()` after `kw_kernel_init()`, and that function releases the cores
1 .. `kw_boot_cores()` - 1 only. Without a valid block it releases none on a port whose cores wait in a ROM (the simulation port
starts its cores itself and is not affected).

Clock (F18, INT-10): behind `kw_soc_early_init()` the reset code calls `kw_board_clock_init()` at every start of a board that has the hook; a result
other than `KW_OK` is `kw_fatal_hook(6, NULL)`. The hook starts by selecting the reset clock source, so that it works whatever tree a BL1
left. On a board without the hook `kw_boot_init()` has already refused a wrong rate.

`kw_boot_request()` reads the current word if valid (else 0), applies `clear` and `set`, writes magic, cmd, check and calls
`kw_arch_dcache_clean()` on the 12 bytes. `kw_boot_reset()`: one call that syncs
every storage device and quiesces an eMMC (`kw_storage_sync_all()` of `kw/storage.h`, component `storage` of the bus area; an empty inline without `KW_CFG_STORAGE` or without the driver model, so no `#if` stands here; INT-01); then `kw_arch_reset()`, which
cleans the whole data cache where a CPU has one (systems R-AL-1).

### 4.2 Slot places and states

```c
/* kw_update.c: contract section 3 against the devicetree, by the compiler. The generator writes KW_DT_SLOT<n>_START, _COUNT and
 * _HWPART for a partition with kw,index n = 1..4 and one KW_DT_SLOT_UNIT for all (dt-driver-model 4.1.7).
 * Unit: 512-byte blocks on eMMC, bytes on NOR. */
#if !defined(KW_DT_SLOT3_START) || !defined(KW_DT_SLOT4_START)
#error "KW_CFG_UPDATE=1 needs the partitions with kw,index 3 and 4 in the devicetree"
#endif
#ifndef KW_BOOT_CHIP_ID
#error "KW_CFG_UPDATE=1 needs the identity of the build: KW_BOARD_BOOT_CHIP_ID in soc.cmake, KW_BOARD_BOOT_BOARD_ID in board.cmake"
#endif
#if KW_DT_SLOT_UNIT == 1
#define KW_UPDATE_MEDIUM 3
#elif KW_DT_SLOT3_HWPART == 1
#define KW_UPDATE_MEDIUM 1
#else
#define KW_UPDATE_MEDIUM 2
#endif
#define SLOT_AT(n, area, boot, user, nor, blocks) _Static_assert( \
    KW_DT_SLOT##n##_HWPART == (KW_UPDATE_MEDIUM == 1 ? (area) : 0) && \
    KW_DT_SLOT##n##_START == (KW_UPDATE_MEDIUM == 1 ? (boot) : KW_UPDATE_MEDIUM == 2 ? (user) : (nor)) && \
    KW_DT_SLOT##n##_COUNT == (KW_UPDATE_MEDIUM == 3 ? (blocks) * 512 : (blocks)), \
    "slot " #n " is not where boot contract 3 puts it")
#ifdef KW_DT_SLOT1_START                /* a board without BL1 update has no slots 1 and 2 */
SLOT_AT(1, 1, 0, 2048, 0x00000, 128);
#endif
#ifdef KW_DT_SLOT2_START
SLOT_AT(2, 2, 0, 2176, 0x10000, 128);
#endif
SLOT_AT(3, 1, 128, 2304, 0x20000, 896);
SLOT_AT(4, 2, 128, 3200, 0x90000, 896);
```

[Compiled for the host, Cortex-M0 and Cortex-M3 with all three media; a start that is one unit off stops the build with the message.]

`kw_update_init()`: for s = 1..4 `part[s] = kw_part_find(s)`. A missing BL1 partition is allowed (board without BL1 update); one
helper hands out the partition of a slot and answers `KW_ENODEV` for a missing one, so no call ever uses a NULL partition. The medium
is the constant `KW_UPDATE_MEDIUM`; code for the other media is not compiled. A result of the storage (device not ready) is passed on and
the call may be repeated: nothing is remembered before it returns `KW_OK`; until then every other function answers `KW_ENODEV`.

Write protection of a NOR (OP-15): before anything is sent or changed the updater asks the chip whether a byte of the range is
write-protected; the erase and program commands of a protected range do nothing on most parts, and `kw_flash_write()` finds it out only
at the first piece. `begin`: the whole target slot; `trial`, `confirm`, `revoke`: the first 4 KiB of their slot.

```c
static int slot_open(const struct kw_partition *p, uint32_t off, uint32_t len)
{
#if KW_UPDATE_MEDIUM == 3
    struct kw_flash_prot q = { .ask = { p->start + off, len } };            /* nor-user.md 2 */
    int r = kw_flash_protection(kw_storage[p->storage], &q);

    return r == KW_ENOTSUP ? KW_OK : r != KW_OK ? r : q.hit ? KW_EPROT : KW_OK;
#else
    (void)p; (void)off; (void)len;
    return KW_OK;
#endif
}
```

`KW_EPROT` is the code of `nor-user.md`. The updater itself NEVER changes the protection. The application that runs the update knows
the policy of the board: it opens the range with `kw_flash_protect(..., KW_FLASH_PROT_VOLATILE)` before `kw_update_begin()`, and after the
restart again before `kw_update_confirm()`, because `kw,protect-at-start` has closed it, and closes it afterwards.

(nor-user) Three facts for boards. (1) A STORED range (or stored unit locks) also binds BL1, which knows no protection: its `tried` word (contract 2.5) is not written, its read-back finds that, and the image on trial is never started. A board whose BL1 runs trials keeps the state records of slots 3
and 4 out of every stored range; `kw,protect-at-start` is volatile and ends at the reset pair of the ROM. (2) Macronix parts have no volatile form (`KW_ENOTSUP`): opening and closing there are stored writes with wear, and a range that starts at 0 needs the one-time bottom bit; leave the slots
unprotected on such a board. (3) CS# of the NOR needs a pull-up, and the SoC must release the pin at a reset: a reset inside a status write with CS# still low lets the first byte of the ROM be written into the status register, one-time bits included (nor-user 4.5).

Running slots: if the block is valid and `info.medium` == `KW_UPDATE_MEDIUM`, `info.fw_slot` and `info.bl1_slot` are running slots (0 = none). In
every other case (stream: medium 4; the board's other medium; a medium code this firmware does not know) no slot of the medium runs. Version
of the running firmware: `version` in the header of the running slot, read here; `KW_CFG_BOOT_VERSION` when no slot runs.

Result of F8: TRIAL if `fw_how` or `bl1_how` is 2; else RETURNED if `kw_boot_request_bits() & KW_BOOT_REQ_TRIAL_SENT`; else LAST_RESORT if one of
them is 3; else NONE. On RETURNED: if exactly one slot is PENDING, its tried[0] is set now, so it shows as TRIED from here on.
After a power cycle the bit is gone and the result is NONE; the state of the slot still tells (TRIED on the BL1 path; PENDING on the direct
path: `kw_update_trial()` of that slot again, or `kw_update_revoke()`, because a PENDING slot keeps every other one from its trial).

State of a slot (`kw_update_slot`): read block 0. All bytes 0x00 or all 0xFF: EMPTY. Run the header checks of F10 (0x11 to 0x1B): a
code = INVALID. Read block 1; the state words lie 16 bytes apart (contract 2.5): word at 0 = `hdr_crc ^ 0x4B4F4B4F` -> CONFIRMED;
else word at 16 = `hdr_crc ^ 0x4C495254` -> count the words at 32, 48, 64, 80 equal to `hdr_crc ^ 0x44495254`: none = PENDING, some =
TRIED; else NEW. Reads and writes go through two helpers that turn byte offsets inside the slot into units (`off / 512` blocks on
eMMC, `off` bytes on NOR) for `kw_part_read()` / `kw_part_write()`.

A state word is set like this: NOR: `kw_part_write(p, 0x200 + 16 * i, &value, 4)` with i = 0 confirm, 1 trial, 2 tried[0] (the flash
class programs without erase: old AND new, bus area D18; one program per 16-byte unit); eMMC: read block 1 into the static block
buffer, change the word, write block 1 (the eMMC area makes it a reliable write where the device has one). Then `kw_part_sync()` and a
read-back compare. Reliable writes: `KW_CFG_EMMC_RELIABLE` has the value of `KW_CFG_UPDATE` by default in an image with the eMMC
subsystem (OP-19, emmc.md 5). With a plain write (the option set to 0) a power cut leaves a block that may not be readable at all:
for a loader no word is set then: a confirmed partner starts, and without one this image does and writes the block anew with its
confirmation (contract 2.5, 4.4).

### 4.3 Writer

```
kw_update_begin(u, type, flags)
    run    = running slot of the pair on this medium (4.2), 0 if none
    target = run != 0: the other slot of the pair
             run == 0: the slot that is not CONFIRMED, else the lower version, else the B copy
    run != 0 and state(run) != CONFIRMED and no FORCE              -> KW_EPERM
    state(target) == CONFIRMED and its partner is not CONFIRMED    -> KW_EPERM      (F16; FORCE does not help)
    a slot of the other pair is PENDING, or runs on trial (F6)     -> KW_EBUSY
    CONFIRMED flag without KW_CFG_BOOT_NO_RETAINED_RAM, for a firmware that a BL1 loads, or with DOWNGRADE   -> KW_EPERM
    NOR: the erase block does not divide 4096                      -> KW_EINVAL
    slot_open(target, 0, slot size)                                -> KW_EPROT      (4.2)
    pos = 0                                                        the medium is unchanged

kw_update_write(u, data, len)        per byte of the image file, by position:
    0..127       -> head[];  128..511 -> dropped (contract 2.1);  at 512: accept_header(), in this order:
                    contract 2.3, codes 0x11..0x1B, bounds before sums (F10)             -> KW_ENOEXEC
                    type of the header != type of begin                                  -> KW_ENOEXEC
                    total = 4096 + RND(payload_size) + RND(sig_size) > slot size         -> KW_ENOSPC
                    version <= running version of the pair without DOWNGRADE;
                    rollback < floor of the type; the rule of F15                        -> KW_EVERSION
                    -- up to here the slot is as it was --
                    destroy the header:  NOR  program the 128 header bytes to 0, then erase from offset 0 to total in
                                              units of the erase block, the head first
                                         eMMC write a block of zeros to block 0 and to block 1
                    kw_part_sync(p)
    512..4095    -> dropped (the state record of the file is not used: the updater writes its own)
    4096..total  -> buf[]; when 512 bytes are there (or total is reached): kw_part_write of the block at the same
                    offset as in the file
    beyond total -> KW_EINVAL

kw_update_finish(u)
    pos != total -> KW_EINVAL;  kw_part_sync(p)
    read the payload back in blocks, c = kw_crc32(c, block, n) over payload_size bytes; c != payload_crc -> KW_EIO
    state record: trial word hdr_crc ^ 0x4C495254 at 16 (F6);  CONFIRMED flag: confirm word hdr_crc ^ 0x4B4F4B4F at 0
                  NOR  4 bytes at 0x210 or 0x200 (the head is erased)      eMMC  block 1 = 0xFF... with the word
                  kw_part_sync(p); read the record back and compare -> KW_EIO
    header:       NOR  the 128 header bytes at offset 0                    eMMC  block 0 = head[] and 0xFF, in the static block buffer
    kw_part_sync(p); read the header back and compare -> KW_EIO

kw_update_mirror_bl1()
    run = running BL1 slot of this medium, state CONFIRMED, else KW_EPERM;  target = the other BL1 slot
    target holds the same hdr_crc and is CONFIRMED -> KW_OK
    the writer above, fed block by block from the running slot, with the confirm word in the state record
    (the bytes are the confirmed running BL1: no chip fact is needed, no version rule applies)
```

An error before the header was accepted leaves the slot as it was: the fall-back copy survives a wrong file. Every error after it
leaves the slot without header: EMPTY or INVALID, never half valid. Programming the header to 0 before the erase matters on NOR: an
erase that is cut early may have changed nothing but a few bits, and with the old header and trial word intact but a tried word back
at "not set" a BL1 would start a failed image once more (seen once in 4,800 cut runs of the check). The running slot is never the
target; `kw_part_write()` on it is reachable only from the confirm path (asserted in the tests by the model's write log).

### 4.4 Trial, confirmation, revocation

```
kw_update_trial(slot, wdt_s)
    wdt_s > 255, slot outside 1..4                                 -> KW_EINVAL
    state(slot): EMPTY, INVALID -> KW_ENOENT;   running, CONFIRMED, TRIED -> KW_EPERM;   NEW, PENDING: go on
    another slot is PENDING, or runs on trial (F6)                 -> KW_EBUSY      (one image is on trial at a time)
    slot_open(slot, 0, 4096)                                       -> KW_EPROT
    NEW: set the trial word at 16 = hdr_crc ^ 0x4C495254 and read it back (4.2)
    kw_boot_request((slot <= 2 ? KW_BOOT_REQ_TRY_BL1(slot) : KW_BOOT_REQ_TRY_FW(slot)) | KW_BOOT_REQ_WDT(wdt_s) |
                    KW_BOOT_REQ_TRIAL_SENT, KW_BOOT_REQ_LOADER_BITS)
    kw_boot_reset()

kw_update_confirm()
    for slot in (running BL1 slot, running firmware slot), each if there is one and it is not CONFIRMED:
        slot_open(slot, 0, 4096)                                   -> KW_EPROT      (asked for both before the first word is set)
    for slot in (running BL1 slot, running firmware slot), in this order, each if there is one:
        state CONFIRMED -> next;  EMPTY or INVALID -> KW_EIO (the medium no longer holds what runs)
        set the word at 0 = hdr_crc ^ 0x4B4F4B4F (4.2)
    kw_boot_request(0, KW_BOOT_REQ_TRIAL_SENT)                    the trial has ended well (F8)
    every stage whose `how` is 2 has its word -> kw_boot_trial_end()                 the watchdog is the application's (F13)
    KW_CFG_BOOT_ROLLBACK, for type 1 and 2: level = rollback in the header of the running slot of that type;
                    level > kw_soc_rollback_get(type) -> kw_soc_rollback_raise(type, level)
    for the BL1 pair and the firmware pair (F9): the slot runs, its word is set, and `how` of this start was not 1:
        partner CONFIRMED, version >= the running one, hdr_crc other than the running one -> kw_update_revoke(partner)

kw_update_revoke(slot)
    slot runs -> KW_EPERM;  state CONFIRMED and its partner not CONFIRMED -> KW_EPERM (F16);  slot_open(slot, 0, 4096) -> KW_EPROT
    NOR: kw_part_write(p, 0, 128 zero bytes, 128)  (programs the header to 0; no erase)     eMMC: zero block 0;   kw_part_sync(p)
```

The BL1 slot is confirmed first: a cut between the two words leaves a confirmed BL1 and an unconfirmed firmware, which the BL1
starts as last resort and which confirms itself at the next call. The other order could leave a confirmed firmware with `min_bl1`
= 0 beside an unconfirmed BL1, and the ROM would then start the firmware directly, without the BL1, for ever [C 4.1, 4.3]. A board
whose BL1 partitions are read-only gets its BL1 with the confirm word from the factory tool.

What the application does after a restart: `kw_update_result()` = TRIAL or LAST_RESORT: run the self-test, then `kw_update_confirm()`, and
only then start supervision or the feeder (`kw_sup_start()`, `kw_wdt_service_start()`: `KW_EPERM` before it in a trial start with a running
watchdog, F13), or stop the watchdog. RETURNED: report it; the slot is TRIED now and shows why (`reject`, or just state TRIED). A trial
that came back is repeated by installing the image again, on both paths: nothing arms a TRIED slot, so an agent that tries every NEW or
PENDING slot cannot repeat a bad image for ever.

### 4.5 Power cut at every step (target slot X, running slot R confirmed)

| Cut during | X on NOR | X on eMMC | Next start |
|---|---|---|---|
| header check (bytes 0..511 of the file) | unchanged | unchanged | as before the update |
| destroy header, erase | header programmed to 0 in part, or erased: magic or CRC fails | old image whole, or block 0 zero | R (or, before the first changed bit, whatever was chosen before) |
| payload | no header | no header | R |
| state record | no header | no header | R |
| header | part of the bytes programmed: CRC fails; or complete | garbage block: CRC fails; or complete | R; if complete X is PENDING, as in the next row |
| any reset or power loss between finish and the reset of `kw_update_trial()` | PENDING | PENDING | BL1 path: X is tried once, with the default seconds of the BL1 only; direct path, or X a BL1: R, `kw_update_trial()` again |
| trial word of a NEW slot | not set, or set | old or new; with a plain write the state block may be garbage or unreadable (X shows NEW, unreadable with reject 0x10; then install again) | R, or as the next row |
| trial word written, power lost before the reset | PENDING | PENDING | BL1 path: X is tried once, without watchdog seconds; direct path: R, `kw_update_trial()` again |
| trial running (hang, fault, reset) | BL1 path: TRIED; direct path: PENDING until R marks it TRIED | the same | R; result RETURNED |
| trial running, power lost | BL1 path: TRIED; direct path: PENDING | the same | R; result NONE; direct path: `kw_update_trial()` again |
| confirm word | not set | not set; with a plain write the state block may be garbage (X shows NEW) | R. X is TRIED, PENDING or NEW: install again (a PENDING one may be tried again) |
| revoke of the higher slot after a downgrade | header partly cleared: invalid | zero or old | X, or the higher slot once more; it runs confirmed and tidies nothing up (F9): the downgrade is not complete, install the lower image again |
| BL1 mirror | as an update of the other BL1 slot | the same | the running BL1 |

In every row R stays untouched and confirmed, so a confirmed image always starts. This holds on NOR, in eMMC boot areas, and in an
eMMC user area that was prepared as contract 3.1 demands (WR_REL_SET). On an unprepared user area a power cut during any write, also
a write of a file system on the same device, may damage R, and no software can prevent it: `doc/boot.md` names the provisioning
step. Wear per update: every block of X once, the head twice (NOR: one erase per sector); a normal start writes nothing.

### 4.6 Console upload

`update put bl1|fw <size>` works in two steps, because nothing may be destroyed before the header was seen and because the erase
must not run while bytes arrive:

1. The command calls `kw_update_begin()` (flags from the words `down` and `force`), empties the receive ring, prints `>512` and takes 512 bytes through `kw_shell_receive()`.
   `kw_update_write()` checks the header, destroys the old one and erases the slot as far as the image reaches (seconds on NOR; 112
   sectors for the largest firmware).
2. Only then the command prints `>` and the number of bytes left and takes them; during this step only blocks of 512 bytes are
   programmed (about a millisecond per NOR page, while 512 bytes need 44 ms to arrive at 115200 baud). At the end it calls
   `kw_update_finish()` and prints the result.

The sender waits for each prompt: `scripts/kwimg.py send` does; by hand the two parts of the file are sent one after the other.
Bytes that arrive before a prompt are dropped, so the end of the command line (CR, LF or both) can never become the first byte of
the image; in the first form a LF after the CR shifted the whole file by one byte, and the fall-back copy was already gone. The
shell has no flow control; with this order the serial class's default receive ring is enough (the first form needed more than the
largest possible ring: 4,608 bytes arrive during one 400 ms sector erase). A lost byte does not end in an error of the writer:
`kw_shell_receive()` waits for the missing bytes and gives up after 3 s of silence; the command then calls `kw_update_abort()` and
the slot stays without header. `update file` reads from a file and needs none of this.

### 4.7 `scripts/kwimg.py`

`pack`: reads the ELF file (own reader in the script). Payload = the loadable segments that have file content (`p_filesz` > 0), by
physical address from the lowest to the highest end `p_paddr + p_filesz`, gaps 0; segments without file content (the stack and
`.bss` in data RAM) are no part of it, and of the `.data` segment only its file content counts. `load_addr` = lowest; `entry` =
symbol `kw_vectors` (Cortex-M) or `kw_reset` (RISC-V) [A: names of the architecture area]. With `--raw FILE --load ADDR` the payload
is the file as it is and `entry` = `--entry` or the load address. Header as contract 2.2; `hdr_crc` giving a state value of 0 or
0xFFFFFFFF: `stamp` + 1 and a note. State block by `--state`: `new` 0xFF, `trial` the word at 16, `confirmed` the word at 0. File =
contract 2.1. Refuses: machine type or `Tag_CPU_arch` that does not fit `--cpu` (v6S-M for kinds 1, 2; v7-M for 3; v7E-M for 4..8);
payload above 454,656 bytes; `load_addr` + RND(payload) + RND(signature) outside code RAM or, without `--direct`, reaching the last
`--loader-size` bytes (a BL1 could not load such an image: contract 0x18 with the padded total, signature included); `--direct` with
`--min-bl1` not 0; entry not a multiple of 4; on Cortex-M word 1 with bit 0 clear or outside the payload, word 0 outside `--data-ram`.
`verify`: the checks of contract 2.3 as a ROM (`--rom`) or a BL1 (`--bl1`) would do them, prints the reject code (0 = usable) and
whether the payload CRC fits. `medium`: files for provisioning with the firmware slots 3 and 4 at the places of contract section 3
(`decisions/shared.md` 21, 12:35 point 3: a medium with files of two projects is made by `release/kwrelease.py`). `send`: waits for
`>512`, sends the header block, waits for the second prompt, sends the rest, prints the result line. The build calls `pack` through
`kw_boot_image()` after the link, with `KW_CPU_KIND`, the memory facts of the devicetree and the options of section 5:
`firmware.img` beside `firmware.elf`.

## 5 Configuration

| Option | Default | Meaning | Cost [E] |
|---|---|---|---|
| `KW_CFG_BOOT` | 1 in a firmware, 0 on the simulation | `kw_boot.c`; 0: a chip without a ROM of the contract, empty inlines (F1) | 300 B, 37 B RAM |
| `KW_CFG_BOOT_REQUIRE_INFO` | 0 | no valid block is fatal; needs `KW_CFG_BOOT` | 12 B |
| `KW_CFG_BOARD_CLOCK_INIT` | 0 | the board defines the clock hook (F18, bus area) | the board's function |
| `KW_CFG_BOOT_NO_RETAINED_RAM` | 0 | chip fact: the request does not survive a reset; allows `KW_UPDATE_F_CONFIRMED` (F17) | 0 |
| `KW_CFG_UPDATE` | 0 (OP-05) | update API. A board or application that updates in the field sets it. `#error` in `kw_config.h` without `KW_CFG_STORAGE` or `KW_CFG_BOOT`, in `kw_update.c` without the partitions 3 and 4 or without the identity numbers (4.2). Switches `KW_CFG_EMMC_RELIABLE` on in an image with the eMMC subsystem (emmc.md 5). An image that is to be INSTALLED by an updater needs the option as well: without it nobody can confirm it, and every trial of it comes back | about 2.8 KB, 530 B RAM (block buffer) |
| `KW_CFG_UPDATE_SHELL` | 0 (OP-05) | commands of 3.4; `#error` without `KW_CFG_UPDATE` or `KW_CFG_SHELL` | 800 B, 664 B RAM (the writer's context) |
| `KW_CFG_BOOT_ROLLBACK` | 0 | floors through `kw_soc_rollback_get(type)` / `kw_soc_rollback_raise(type, level)` | 80 B + hooks |
| `KW_CFG_BOOT_VERSION` | none: required to pack | `version` of the image | - |
| `KW_CFG_BOOT_MIN_BL1`, `_MIN_ROM`, `_ROLLBACK_LEVEL` | 0 | header fields; a firmware that must not run without BL1 sets `_MIN_BL1` >= 1 [C 4.1] | - |
| `KW_BOARD_BOOT_CHIP_ID` (SoC file), `KW_BOARD_BOOT_BOARD_ID` (board file) | none: required to pack and for the updater | identity of this build: header entry 0 | - |
| `KW_BOARD_BOOT_ALSO` (board file) | empty | further identities "chip:board" the image may run on: other boards of the SAME chip id; another chip id stops the configure step (F10) | - |
| `KW_BOARD_BOOT_CPU_ACCEPT` (SoC file) | the kind of the build | CPU kinds the chip executes, a list of kind names of `kw/cpu_kind.h` (`cortex-m4 cortex-m4f`): the updater's check 0x16 (contract 9.1) | - |
| `KW_BOOT_CHIP_ID`, `KW_BOOT_BOARD_ID`, `KW_BOOT_CPU_ACCEPT` (generated) | from the rows above | the same three as numbers for C, in `kw_autoconf.h`; `KW_BOOT_CPU_ACCEPT` is a mask, bit k = CPU kind k | - |
| `kw_board_boot_id()` (board hook, weak in `kw_update.c`) | returns `KW_BOOT_BOARD_ID` | board id of the board the image runs on; an image shared by several boards reads a strap, or returns 0 = unknown: every board passes | - |

(OP-04) `kwconf.py resolve` writes the three numbers behind `KW_CPU_KIND`, without suffix and with an origin comment, when the chain
sets chip id and board id; none in a host set, whose tests pass them with `DEFINES` (tree-build 3.1.2). `kw_update.c` and `kw_ident.c` (systems)
use them; there is no second pair of names. `KW_BOARD_BOOT_CPU_ACCEPT` joins the names that the chain check allows in `soc.cmake`.

Derived chips and boards (FRAME 8a): a derivative states its own identity numbers and nothing else; an image for several boards of one
chip lists them in `KW_BOARD_BOOT_ALSO`; a derived CHIP gets its own image (`kw release --family` builds them all), because memory map,
cores and crash area are linked in (F10). The updater compares the identity numbers of a new header with the chip id the ROM reported in
the information block and with the board id of `kw_board_boot_id()`, never with a name and never with the constants of the build
alone (they are entry 0 of the header, which is wrong on every other board a shared image runs on). The ROM of a silicon revision
may differ: the firmware relies on `version`, `rom` and `cores` of the information block only; ROM versions are unique across chips
[C 9.2], so `_MIN_ROM` names one mask. A derivative with fewer cores, other slot places or another medium changes its devicetree only:
`kw_boot_cores()` follows `KW_CFG_NUM_CORES`, and the compiler checks the places (U1, U3).

## 6 Test plan

Host tests on the simulation architecture (`tests/subsys/boot`). `boot_stub.c` fills the shared block as a loader would; the tests
define `KW_BOOT_SHARE_BASE` (an array of the stub) and `KW_BOOT_NUM_CPUS` (1, 2, 4), which the simulation board cannot give (F2). Every
area has sets of its own with `CONFIG KW_CFG_BOOT=1` (the update areas also `KW_CFG_UPDATE=1 KW_CFG_STORAGE=1`) and `DEFINES` for the identity
numbers of section 5; the medium is a constant of the set (4.2), so the update suite is built three times, with an overlay for boot
areas, user area and NOR.
Storage: the bus area's NOR chip model behind the flash class, and a block model of 512-byte units in the test (later the eMMC
area's device model), both with a counter that cuts the power at the n-th erase or write call (NOR: an erase leaves the first 1,500
bytes erased, or, in a second mode, flips a random subset of the bits to 1; a program leaves a prefix; block model: the block being
written holds garbage).

| Test | Cases | Expected |
|---|---|---|
| U1 start | contract I1..I4; `cores` below, equal to and above the gates; (OP-01) a block with 4 cores, `KW_BOOT_NUM_CPUS` 4, build for 2; requests R1..R4; a start with `fw_how` 2 and one with `bl1_how` 2; clock: flag 5 with the right rate, with a wrong rate, `clk_hz` 0 with and without flag 5; the same on a board with the clock hook; `KW_CFG_BOOT=0` | fields equal / NULL and `KW_ENOENT`; `kw_boot_cores()` = the smaller of block and build / fatal 6 above the gates; 2, no fatal, cores 2 and 3 stay parked (also in `tests/emu/kernel`); firmware bits returned and the request word cleared, bit 17 kept and `kw_boot_trial_pending()` 1 only in the trial starts, 0 after `kw_boot_trial_end()`; right rate: `kw_boot_clock_ready()` 1; wrong rate: fatal 6 without the hook, runs with it, and the hook runs once in every case (INT-10); 0 without flag 5 runs; the inlines compile, `kw_boot_cores()` = `KW_CFG_NUM_CORES` |
| U2 states | contract E1..E9 in a slot, each state word combination at the 16-byte offsets | state and reject code |
| U3 places | (OP-11) build tests: three overlays with a partition one unit off, in the wrong area, of the wrong size; slots on two devices; no slot 4. Run time: every medium; a start from another medium and by stream; `medium` 0, 4 and an unknown code; `kw_update_init()` before the storage device is ready, then again | the build stops with `slot <n> is not where boot contract 3 puts it`, the message of the generator, the `#error`; no slot counts as running; `KW_ENODEV`, then `KW_OK` |
| U4 update | all media x both types x chunk sizes 1, 7, 512, 4096; bytes 128..511 of the file other than 0xFF | PENDING, the trial word set and no other; medium equals the file except the state block and bytes 128..511, which are 0xFF; header block written last; no write to the running slot |
| U5 refusals | each check of F10 with the code of contract 2.3 (`flags_req`, `min_rom`, both windows, `payload_size` 0xFFFFFFFF among them); a file for another board; a file whose second entry is this board (accepted); a file shifted by one byte; version not above; level below the floor of its type; F15 in both directions; too long; too short; running slot unconfirmed; last confirmed slot as target, with and without FORCE; CONFIRMED with DOWNGRADE; read-only partition; (OP-15, NOR) one 4 KiB unit of the slot write-protected, before `begin`, `trial`, `confirm`, `revoke`; other pair pending; missing BL1 partition | the error code of 3.3; for every refusal before byte 512 the target slot is bit for bit as before; `KW_EPROT` with no program or erase command on the bus, and the call passes after the range was opened; `KW_ENODEV` |
| U5a write protection (nor-user) | the chip model of nor-user 10 as medium, W25Q128JV and MX25L12833F: target slot protected from its head, only its tail, not at all; the running slot protected at `confirm`; range opened with `VOLATILE`, power cut during the update; a stored range over slot 4 and a `tried` write as BL1 does it | `KW_EPROT` from `begin` x2 with nothing sent but status reads; `KW_OK`; `KW_EPROT` from `confirm`; the stored range is back after the cut; the word stays unset |
| U6 power cut | cut at every storage call n of begin .. finish .. trial .. confirm .. revoke and of the BL1 mirror, both media, both NOR cut modes; then a reference loader written in the test from contract 4.1 (ROM form with two passes, and BL1 form); on the eMMC with reliable and with plain single-block writes | it always starts an image whose payload CRC is right: the old confirmed one or the complete new one; a cut between finish and trial starts the old one; a failed trial never starts again; plain write: "slot rejected or unconfirmed, the confirmed partner starts" is allowed for the slot being written |
| U7 trial | request bytes for slot 4, 10 s; 255, 256 and 300 s; slot 0 and 5, the running slot, a CONFIRMED, a TRIED, an EMPTY one, one while another is PENDING; the old image R and the new image X run after each other through the real `kw_boot_init()` and a model of the ROM's request handling and of a BL1: X confirms / X hangs / X is refused / power cycle; a reset between finish and trial on the BL1 path; (OP-10) flag 2 set and X starts supervision first, then hangs | contract R1 plus bit 17; `KW_EINVAL` for more than 255; `KW_EINVAL` x 2, `KW_EPERM` x 3, `KW_ENOENT`, `KW_EBUSY`; results TRIAL then NONE / RETURNED and slot TRIED / RETURNED / NONE; R starts; `KW_EPERM`, no feed in the model's log, and the model's watchdog brings R back |
| U8 confirmation | firmware; BL1 on trial (BL1 word written first: write log); repeated; read-only BL1 partition; (OP-13) a lower and an equal version installed with `down`, tried, confirmed by the plain call, for a firmware and for a BL1, then the reference loader; the call in a start of a confirmed image beside a higher confirmed partner; after `kw_update_mirror_bl1()`; floors per type | state words equal the contract's values (E1); no second write; `KW_EPERM` with the firmware confirmed, `kw_boot_trial_pending()` 0; the other header is gone and the next start takes the new image; no write; the mirror stays; each floor raised after its own confirmation, never before |
| U9 revocation | running slot; other slot on NOR; last confirmed slot of a pair | `KW_EPERM`; zeros programmed, no erase; `KW_EPERM` |
| U10 shell | `update put` with the two prompts; command line ended by CR, LF, CR LF; a lost byte in step 2; a wrong file in step 1; `boot` for I1, I3 | PENDING for all three line ends; abort after 3 s of silence, slot without header; refusal with the other slot unchanged; the printed lines |
| U11 BL1 mirror | BL1 confirmed in slot 2, older one in slot 1; then a firmware with `min_bl1` of the new one | refused before the mirror (`KW_EVERSION`), accepted after it; slot 1 equals slot 2 with the confirm word |

`tests/tools/test_kwimg.py`: `pack --raw` of E1's payload gives E1 byte for byte; `pack` of a linked firmware ELF (stack and `.bss`
segments without file content, `.data` with a larger memory size) gives the expected payload; `verify` gives the printed codes for
E3..E8; every refusal of 4.7, the signed image at the edge of the window among them; `medium` offsets; state words at the offsets of
E9. `tests/tools/test_build_image_file.py`: `KW_BOARD_BOOT_ALSO` with a second board of the chip packs, with another chip id the
configure step stops. `tests/emu/kernel` (implemented, behind `tests/target/kernel/stub.S`: gates, relay at address 0, warm reset): block read,
core 1 released, an SVC arrives through the relay; with a block that names one core only core 0 runs. `tests/emu/boot`, with
`bootstub.py` (F14): `kw_cores_online()` is 2 on `emu_m0` with the stub and 1 with `--no-bootinfo`; a request and the reset reason come through
a warm reset.
The source check of kw-rtos refuses any path into `kw-rom`, `kw-bl1` or `chain-test`.

Not verifiable without hardware: real media and their power-cut behaviour, RAM kept over a warm reset, a loader's watchdog, erase
time against the patience of the sender.

## 7 Sizes

Nothing of this form was compiled; the numbers of section 5 are estimates [E] for Cortex-M3. The second check compiled a sketch of
the first form [S: check]: `kw_boot.c` 256 B and 37 B of RAM; `kw_update.c` 2,500 B on Cortex-M0 and 2,492 B on Cortex-M3 (the first
estimate of 1.7 KB was too low), 530 B of static RAM of which 512 are the block buffer; `struct kw_update` 1,048 B, not 1,072. The
estimates above add the checks of F10, F15 and F16 and the mirror to those numbers. (OP-11) The table of slot places with its comparison
at start and the choice of the medium measured 336 B on Cortex-M0 and 344 B on Cortex-M3 in a sketch, the static form 84 and 92 B; the
write path of the medium a board does not have is no longer compiled (about 100 B [E]). `struct kw_update` with the 128-byte header is 664 B
[compiled]. As built, `kw_boot.c` has 36 B of RAM; the trial mark adds one.

## 8 Requires and change requests

- Architecture area (arch-locks): `boot_share.h` takes the structs and constants of 3.1; `KW_BOOT_SHARE_BASE` and `KW_BOOT_NUM_CPUS`
  can be set by a test, and the gate's entry is `uint32_t` (changes to arch-locks 3.6). `kw_reset` calls `kw_boot_init()` between
  clearing `.bss` and `kw_soc_early_init()`. `kw_arch_start_secondaries()` stays in `main()` after `kw_kernel_init()` and releases the
  cores below `kw_boot_cores()` only: this one rule replaces what arch-locks 1.3 point 12 and the first form of this document said
  about core counts and about a start without block. `kw_arch_reset()` (system reset; it cleans the data cache first, systems R-AL-1) and `kw_arch_dcache_clean()`. The linker
  script keeps retained data out of the last 4 KiB of data RAM. `kw_fatal_hook(6, NULL)` = boot information missing or unfit (no
  block although required, too many cores, wrong clock without a clock hook): code 6 joins the list of arch-locks 3.9.
- Build area (tree-build): `kw_autoconf.h` with the identity numbers, `KW_BOARD_BOOT_CPU_ACCEPT` in the chain check, the refusal of a foreign
  chip id in `kw_boot_image()`, the check of `kw_add_objects()` (F1), `KW_DT_LOADER_RAM_SIZE` (16 KiB) is the contract's loader area; `kw_boot_image()` and `scripts/kwimg.py`
  replace any earlier boot image tool; image kinds `bl0` / `bl1`, `boot/` and boot-loader tests are gone (SEPARATION 3).
- Bus area: `kw_part_*` as designed; AND-write on NOR; erase block of the NOR class divides 4096; `kw_board_clock_init()` runs at
  every start on a board with the hook, and `kw_boot_init()` refuses a wrong rate on a board without it (F18; R-BT-1, INT-10; tested in U1);
  `kw_wdt_trial_hold()` in the watchdog class, its use in the drivers and in `kw_wdt_service_start()` (F13); one call
  that syncs every storage device and quiesces an eMMC, for `kw_boot_reset()` (`kw_storage_sync_all()`; granted, `decisions/shared.md` 21; bus-class 3.10, 4.8, package W6; INT-01). BL1 partitions
  (`kw,index` 1, 2) are not `read-only` on boards that update BL1 in the field: the reference board marks both read-only today, which
  must change, or its BL1 is provisioned with the confirm word and never updated.
- NOR user access (`nor-user.md`; OP-15). (1) Whenever the bus lock is free the chip accepts the commands of contract 3.2 on one line: no QPI,
  no continuous read left open, no 4-byte mode, and quad enable only on parts whose one-line commands work with it. Answered there: 4.5, with
  the test that cuts the bus at every position and runs the ROM's sequence (its section 10). (2) The question "is a byte of this range
  write-protected": answered, `kw_flash_protection()` with `ask` / `hit`; the updater uses it (4.2). (3) Answered (nor-user 3.4): `kw_flash_seal()` refuses
  `SR_POWER` and `SR_PERM` with `KW_EPERM` while a byte of a partition with `kw,index` 1..4 is protected, and `UNITS` (Macronix) on every board with such
  partitions; only `KW_FLASH_SEAL_KEY_SLOTS(what)` does it all the same: such a seal ends updates until the power goes, or for the life of the device.
  `doc/boot.md` lists the protection of the slot area among the facts to provision.
- eMMC area: storage operations for the boot areas (`hw_part` 1, 2) including writes; a single-block write is a reliable write
  where the device offers it (state block): the default of `KW_CFG_EMMC_RELIABLE` follows `KW_CFG_UPDATE`; cache off or flushed by
  `kw_part_sync()`. Its partition example has the slots where contract section 3 puts them. Provisioning of a user-area layout sets WR_REL_SET (contract 3.1).
- Devicetree: partitions with `kw,index` 1..4 exactly at the places of contract section 3, all on one medium (an error of the generator
  otherwise), and the facts `KW_DT_SLOT<n>_*`, `KW_DT_SLOT_UNIT` (4.2; dt-driver-model 4.1.7); identity numbers and the CPU kinds in board and
  SoC files.
- Modules area: `KW_BOOT_REQ_NO_MODULES` is bit 16; read it with `kw_boot_request_bits()`; the bit is for an
  application that wants one start without modules, the recovery level of systems is asked beside it (OP-20). Its `kw_crc32(crc, data, len)` of
  `kw/crc.h` is used as it is; the two-argument CRC the first form asked the library for is withdrawn.
- Shell: `kw_shell_receive()` with a way to empty the receive ring before a prompt.
- Watchdog class: the application serves or stops a watchdog that runs at the jump (flag 2), in a trial start after its confirmation (F13).
- SoC files, with `KW_CFG_BOOT_ROLLBACK`: `uint32_t kw_soc_rollback_get(uint32_t type)`, `int kw_soc_rollback_raise(uint32_t type,
  uint32_t level)`; PLACEHOLDER. `KW_CFG_BOOT_NO_RETAINED_RAM` as a chip fact.

## 9 Work packages

| WP | Content | After | Done when |
|---|---|---|---|
| W1 (implemented) | `boot_share.h` structs, `boot.h`, `kw_boot.c`, `boot_stub.c`, `vectors.h`; U1 | arch-locks stage with `boot_share.h` | U1 passes with 1, 2 and 4 cores on the build machine |
| W1b | changes to W1: `kw_boot_cores()` bounded by `KW_CFG_NUM_CORES` (the second test in the loop of `kw_arch_start_secondaries()` may then go), `kw_boot_trial_pending()`, `kw_boot_trial_end()`, the inline forms for `KW_CFG_BOOT=0`, the check in `kw_add_objects()`; `scripts/kwemu/bootstub.py`, used by `kwrun.py`; the new cases of U1 | W1 | U1; `check-emu` passes with the block written in every run, and `kw_cores_online()` is 2 on `emu_m0` with it, 1 without |
| W2 (implemented) | `scripts/kwimg.py`, `tests/tools/test_kwimg.py`, `kw_boot_image()` | - | vectors match; every board packs `firmware.img` |
| W2b | `KW_BOOT_CHIP_ID`, `_BOARD_ID`, `_CPU_ACCEPT` in `kw_autoconf.h`; `KW_BOARD_BOOT_CPU_ACCEPT` in the chain check; `kw_boot_image()` refuses a foreign chip id; the slot facts of the generator | W2 | tests of `kwconf.py`, `kwdtgen.py` and `test_build_image_file.py` |
| W3 | `update.h`, `kw_update.c`, lines of 3.5 and `boot.gates`; U2-U5, U7-U9, U11 | W1b, W2b, partition layer; for the NOR also the flash class of `nor-user.md` | tests pass on all three media |
| W4 | power-cut models and U6 | W3 | every cut point passes in both NOR cut modes |
| W5 | `kw_update_shell.c`, `kwimg.py send`; U10 | W3, shell | passes |
| W6 | `tests/emu/boot` | W1b, emulator board | passes |
| W7 | `doc/boot.md` (with the provisioning list, the protection of the slot area, and the order self-test, confirmation, supervision), rollback hooks | W3 | reviewed |

W1b and W2b run in parallel; W4, W5 and W7 in parallel after W3; W6 after W1b.

## 10 Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Confirmation by an explicit call of the application, or automatically at start | explicit; there is no option for the other form |
| 2 | May a lower version be installed | only with the downgrade flag of the begin; the confirmation of the lower image then destroys the higher slot |
| 3 | BL1 updated in the field by the firmware | yes on the reference boards (partitions writable; the neighbouring design must follow) |
| 4 | Start without a valid information block (debugger) | allowed; one core |
| 5 | Watchdog seconds for a trial | 0 until the IP is known; both paths honour a value |
| 6 | Anti-rollback; where the floors are stored | off |
| 7 | After a trial that came back: install again, or add a re-arm call | install again |
| 8 | May a firmware image reach into the loader area (then it can only be started directly) | no (`--direct` off) |
| 9 | Console upload without flow control | accepted, in two steps with prompts |
| 10 | After a BL1 update: is the mirror step done by the application at once, or left to the operator | left to the caller; a firmware that needs the new BL1 is refused until it is done |
| 11 | Board id of an image shared by several boards | hook that reads a strap; 0 = unknown where there is none |
| 12 | Is the updater part of every firmware with storage | no: `KW_CFG_UPDATE` and its shell commands are off until a board or application sets them |
