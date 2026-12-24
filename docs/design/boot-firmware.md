# Boot, firmware side (kw-rtos)

Final design of what the firmware `kw-rtos` does about booting: its start from the information block, its packing script, the update
API with shell commands, start and confirmation of a trial, optional anti-rollback. ROM code and BL1 are separate projects (`kw-rom`,
`kw-bl1`) that share nothing with kw-rtos; the only link is the written boot contract (`docs/boot-contract.md`, version 1.0, "contract"
below). Nothing here includes, builds, copies or runs a file of those projects, and kw-rtos builds no boot loader. Storage is reached
only through the partition interface of the bus area (`kw_part_*`). Places marked "(thin-layers)" follow `thin-layers.md` (order of the owner of 2026-12-24,
11:20: direct calls, exports as lines beside the functions); nothing here ever used a device file or an ioctl; "(INT-n)" marks the corrections of the integration review of 2026-12-24. Tags: [A] assumed, [E] size estimate (nothing of this document
was compiled by its author), [C] decided by the contract, [S: check] compiled or run by the second check on a sketch of the first form.

Revision 2, after two adversarial checks. What changed: the place of `kw_boot_init()` and one rule for core counts (F2), the clock
hand-over (F18), the result of a trial that hangs (F8), nothing is destroyed before the header of the new image was checked (F5),
the checks of the updater follow the contract line by line with the identity the ROM reports (F10), both BL1 copies are kept new
enough for both firmware copies (F15), the only confirmed image of a pair cannot be destroyed (F16), the medium of an update comes
from the partitions (F4), watchdog seconds reach both paths and are range-checked (F6), state words lie 16 bytes apart (contract 2.5).

## 1 Decisions

**F1. Component `boot` in `subsys/boot/`** with three parts: `kw_boot.c` (information block and request, always in a firmware),
`kw_update.c` (`KW_CFG_UPDATE`), `kw_update_shell.c` (`KW_CFG_UPDATE_SHELL`). Rejected: update logic inside the shell or the file system
(must work without both). Cost: 2.

**F2. `include/kw/boot_share.h` keeps the layout of arch-locks 3.6 byte for byte** (relay word 0, `info` 4..35, `req` 36..47, gates from
48). Changes, all inside the two arrays the boot area was asked to fill, plus two points for tests:

1. `uint32_t info[8]` becomes `struct kw_boot_info info` (32 bytes, contract 5.2); its first word is the version that never moves.
2. `uint32_t req[3]` becomes `struct kw_boot_req req` (contract 5.3). Code takes `&KW_BOOT_SHARE->info` and `&KW_BOOT_SHARE->req`.
3. `KW_BOOT_SHARE_VERSION` 1 is the contract's information `version`; it now also covers contract sections 6 and 7.
4. New constants for the fields. No size, offset or gate constant changes; the reserve stays 48 + 12 x (`KW_DT_NUM_CPUS` - 1).
5. One rule for cores, in place of what both documents said before. The reset code of core 0 calls `kw_boot_init()` after `.bss` is
   cleared and before `kw_soc_early_init()`. `kw_arch_start_secondaries()` stays where arch-locks has it (in `main()`, after
   `kw_kernel_init()`) and releases the cores 1 .. `kw_boot_cores()` - 1, no other. `kw_boot_cores()` = min(`cores` of the block,
   `KW_BOOT_NUM_CPUS`) with a valid block: a ROM that knows fewer cores is safe, the surplus cores of the build stay off. Without a
   valid block it is 1: no gate is known then (contract 5.2). A valid block that names MORE cores than the build reserves gates for
   is fatal (`kw_fatal_hook(6, NULL)`): those cores poll RAM that this image uses for something else.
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
unique on a board, so a devicetree describes the slots of ONE medium, and updates work on that medium only. The updater derives the
medium code from the partitions themselves (boot areas of an eMMC = 1, its user area = 2, a flash device with erase = 3), compares
each partition's area, start and size with the contract's table for that medium and refuses to write on a mismatch (`KW_EINVAL`):
the firmware's devicetree and the ROM's frozen numbers are separate copies, this is where an error shows. `medium` of the
information block only decides whether this start came from that medium: if so, `fw_slot` and `bl1_slot` are running slots and
protected; if not (stream, the board's other medium), no slot of the update medium runs and the rule of contract 4.2 for such a
system applies. On the reference board the described medium is the eMMC boot areas: a firmware that the ROM started from the NOR
can repair the eMMC, not the NOR. No partition index of an image ever crosses to another project; slot numbers do [C].

**F5. One streaming writer** takes the image file as the packing tool wrote it, holds back the header block (512 bytes of RAM) and
checks it BEFORE it changes anything on the medium; then it writes in the order of contract 4.2 (destroy header, erase, payload, read
back and compare the CRC, state record with the trial word, header last) and never touches the slot the system runs from. A wrong
file (other board, old version, an upload shifted by one byte) therefore leaves the fall-back copy as it was; in the first form
`kw_update_begin()` destroyed it before a byte of the new image had been seen. Rejected: header first with a "valid" flag; image in a
file, then copied.

**F6. One trial call for both paths.** `kw_update_trial(wdt_s)` writes the request (slot, watchdog seconds 0..255) and resets. On the
direct path the ROM consumes it and arms the watchdog. On the BL1 path BL1 acts on the trial word in storage and arms the watchdog
with the seconds, which the ROM leaves in the request for it [C 5.3]. BL1 images are always tried through the request. More than 255
seconds is `KW_EINVAL` (unchecked, 300 s would have become 44 s and set a firmware-owned bit [S: check]). Rejected: two calls the
application must choose between.

**F7. Confirmation is explicit.** `kw_update_confirm()` is called by the application after its own checks; it sets the confirm word of
the BL1 slot first, when BL1 ran on trial or as last resort, then that of the running firmware slot [C 4.3]. It may be repeated.
Rejected: confirming at start (an image that starts but cannot do its job would lock itself in); `KW_CFG_UPDATE_AUTOCONFIRM` exists,
default 0.

**F8. The result of a trial is known after the restart** without a storage write by the image on trial: the request carries the
firmware-owned bit `KW_BOOT_REQ_TRIAL_SENT` (bit 17), which the loaders pass through [C]. The image that runs ON trial leaves the bit
where it is and clears it only when it confirms; every other start reads and clears it. So the old image finds it set whenever the
trial came back: refused by a loader, hung, faulted, or reset without a confirmation. (In the first form the new image cleared the
bit at its own start, so the usual failure left no trace: R reported NONE and the slot stayed PENDING [S: check].) The old image
then sets tried[0] of that slot [C 4.3]: the state is TRIED on both paths and `kw_update_trial()` does not offer the image again.

**F9. Versions go up.** The updater refuses an image whose `version` is not above the running one of its pair (`KW_EVERSION`), because
the loaders prefer the higher confirmed version [C]. `KW_UPDATE_F_DOWNGRADE` allows it; then the confirmation destroys the header of
the higher slot. Rejected: a "preferred slot" record (one more thing every ROM would have to read for ever).

**F10. The updater checks what a loader would refuse, before it destroys anything:** all checks of contract 2.3 from 0x11 to 0x1B in
their order, bounds before sums: magic, header version, header CRC, type, `flags_req`, CPU kind, identity, range (sizes against the
slot; load window of the path the image will take: below the loader area when a BL1 will load it, all of code RAM on the direct
path, inside the loader area for a BL1 image), `min_rom` against the ROM version of the information block, `min_bl1`, anti-rollback
level. Identity is that of the device, not of the build: chip id from the information block, board id from `kw_board_boot_id()`
(default: the build's constant; 0 = unknown: every board passes), CPU kinds from the mask `KW_BOARD_BOOT_CPU_ACCEPT`. A wrong image
never becomes "usable" on the medium. (An image shared by two chips, running on the second, refused updates for its own chip in the
first form [S: check].)

**F11. Anti-rollback is an option** (`KW_CFG_BOOT_ROLLBACK`, default 0), with one floor per image type [C 4.6]. The floors live behind
two SoC hooks that take the type (OTP or a monotonic counter; unknown, PLACEHOLDER with a model). The updater refuses an image below
the floor of its type; the confirmation raises the floor of each type whose running image it confirmed, never before [C]. Loaders
enforce it only if they were built with a floor.

**F12. `scripts/kwimg.py` packs firmware images only** (BL1 images are packed by kw-bl1's own tool). It re-implements header, CRC and
checks from the contract and is tested against the contract's byte vectors.

**F13. A loader's watchdog is the application's business.** Flag 2 of the information block says one runs at the jump, whoever started
it [C]; the application serves or stops it through the watchdog class: `kw_wdt_service_start()` (or `kw_sup_start()`) in `main()` between `kw_dev_init(0)`, which probes every watchdog, and `kw_kernel_start()`, because
`kw_dev_init(1)` can last longer than the time-out (bus-class 4.13; INT-03).

**F14. Tests use a stub**, `tests/subsys/boot/boot_stub.c`, that writes an information block (and, on the simulator, parks cores) as the
contract says. It is not a boot loader and is not called BL0 or BL1.

**F15. Both BL1 copies serve both firmware copies** [C 4.2]. A firmware with `min_bl1` = v is accepted only if no usable BL1 slot holds
a version below v; a BL1 image is refused if its version is below the `min_bl1` of a usable firmware slot (`KW_EVERSION`).
`kw_update_mirror_bl1()` copies the confirmed running BL1 into the other BL1 slot, confirm word included, which is the step between
"new BL1 confirmed" and "firmware that needs it". Reason: with BL1 v3 beside v2 and two firmware copies that need 3, one decayed
BL1 slot left a device whose ROM started v2, which refused both firmware copies, for ever [S: check].

**F16. The last confirmed image of a pair is never destroyed.** `kw_update_begin()` (also with `KW_UPDATE_F_FORCE`) and
`kw_update_revoke()` refuse a target that is confirmed while its partner is not (`KW_EPERM`) [C 4.2].

**F17. Confirm in advance, where a trial is impossible.** With the chip fact `KW_CFG_BOOT_NO_RETAINED_RAM` (the request does not survive
a reset) an image the ROM loads can only be installed with its confirm word written by the updater: `KW_UPDATE_F_CONFIRMED`, refused
otherwise. There is no automatic return then [C 4.3].

**F18. Clock hand-over.** `kw_boot_clock_ready()` = a valid block has flag 5 and its `clk_hz` equals `KW_CFG_CPU_HZ`: an earlier stage
left exactly the clock this image was built for. It is asked only on a board WITHOUT the clock hook (`shared.md` 21, 10:50 A.3 and 10:55 point 2; INT-10): with the hook `kw_soc_early_init()` calls `kw_board_clock_init()` at every
start, whatever the block says, and that hook works from any state a BL1 may leave. A board without the hook runs with the clock it gets, and a
mismatch is fatal (`kw_fatal_hook(6, NULL)`): wrong ticks and baud rates would otherwise appear without a word.

## 2 Files

```
include/kw/boot_share.h        the firmware's own view of contract 5: layout (arch-locks), structs and constants (this design)
include/kw/boot.h              kw_boot_init(), kw_boot_info(), cores, clock, request, reset
include/kw/update.h            update API
subsys/boot/CMakeLists.txt     component boot: ENABLE KW_CFG_BOOT, KINDS firmware host; kw_update*.c by option
subsys/boot/kw_boot.c          validation and private copy of the information block; request
subsys/boot/kw_update.c        slot states, writer, trial, confirmation, revocation, BL1 mirror, contract table of slot places
subsys/boot/kw_update_shell.c  commands boot and update
                               exports for modules are lines beside the functions, group boot (3.5; thin-layers)
scripts/kwimg.py               pack / info / verify / medium / send
cmake (existing helper file)   function kw_boot_image(): firmware.img after the link, from the options of section 5
tests/subsys/boot/             test_boot.c, test_update.c, test_update_cut.c, test_update_shell.c; boot_stub.c, boot_stub.h;
                               img.c (builds images inside tests); vectors.h (byte vectors of the contract, typed in once)
tests/tools/test_kwimg.py      the packing script against the contract's vectors
tests/emu/boot/                firmware start on kw-rtos's own Cortex-M0 simulator behind the stub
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
#ifndef KW_BOOT_NUM_CPUS                /* cores this image reserves gates for */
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
/* Reads the shared block once: checks version and CRC, copies the information block to private RAM, takes
 * the firmware-owned request bits and clears the request word; only KW_BOOT_REQ_TRIAL_SENT stays while this
 * start is itself the trial (F8). Called by the reset code of core 0 after .bss is cleared and before
 * kw_soc_early_init(); calls nothing that needs the kernel.
 * KW_OK; KW_ENOENT no valid block ("no loader"). A valid block that names more cores than KW_BOOT_NUM_CPUS
 * does not return: kw_fatal_hook(6, NULL). */
int kw_boot_init(void);
/* The private copy, or NULL when kw_boot_init() found no valid block. Any context. */
const struct kw_boot_info *kw_boot_info(void);
/* Cores that exist for kw_arch_start_secondaries(): min(cores of the block, KW_BOOT_NUM_CPUS); 1 without a
 * valid block. Any context. */
uint32_t kw_boot_cores(void);
/* 1 = an earlier stage set the clock tree and the CPU clock is KW_CFG_CPU_HZ (flag 5 and clk_hz). 0 otherwise.
 * Asked by kw_soc_early_init() on a board without a clock hook only (F18, INT-10). Boot context. */
int kw_boot_clock_ready(void);
/* Bits 31:16 of the request found at this start (KW_BOOT_REQ_NO_MODULES ...). Any context. */
uint32_t kw_boot_request_bits(void);
/* Writes the request for the next start: cmd = (current valid cmd & ~clear) | set; magic and check renewed;
 * with a data cache the block is cleaned to RAM. Thread or boot context. KW_OK. */
int kw_boot_request(uint32_t set, uint32_t clear);
/* Syncs every storage device and quiesces an eMMC (one call of the storage component), then asks the
 * architecture for a system reset. Without KW_CFG_STORAGE: the reset alone. Thread context. */
void kw_boot_reset(void) __attribute__((noreturn));
```

### 3.3 `include/kw/update.h`

```c
enum kw_update_state {
    KW_UPD_EMPTY,       /* header block all 0x00 or all 0xFF */
    KW_UPD_INVALID,     /* header refused: see reject */
    KW_UPD_NEW,         /* usable, no state word set */
    KW_UPD_PENDING,     /* usable, trial word set, not tried yet */
    KW_UPD_TRIED,       /* usable, trial set and at least one tried word, not confirmed: a trial did not end well */
    KW_UPD_CONFIRMED
};
struct kw_update_slot {                 /* 24 bytes */
    uint8_t  slot, type, state, reject; /* reject: code of contract 2.3 for KW_UPD_INVALID, else 0 */
    uint8_t  running, tried, pad[2];    /* running: this start came from the slot; tried: tried words set */
    uint32_t version, payload_size, hdr_crc, rollback;
};
enum kw_update_result { KW_UPD_R_NONE, KW_UPD_R_TRIAL, KW_UPD_R_LAST_RESORT, KW_UPD_R_RETURNED };
#define KW_UPDATE_F_DOWNGRADE 0x01      /* accept a version not above the running one */
#define KW_UPDATE_F_FORCE     0x02      /* write although the running slot is not confirmed; never into the last
                                           confirmed slot of a pair (F16) */
#define KW_UPDATE_F_CONFIRMED 0x04      /* finish writes the confirm word instead of the trial word; only with
                                           KW_CFG_BOOT_NO_RETAINED_RAM and for an image the ROM loads (F17) */
struct kw_update {                      /* 1,048 bytes [S: check]; the caller provides it, e.g. static */
    const struct kw_partition *part;
    uint32_t pos, total, crc, flags;    /* pos: bytes of the image file taken so far */
    uint8_t  slot, type, unit512, open;
    uint8_t  head[512];                 /* header block, held back until kw_update_finish() */
    uint8_t  buf[512];                  /* collects one block of payload */
};

/* All functions: thread context, may block for the time the storage needs (erasing a NOR slot takes seconds);
 * one caller at a time (internal mutex, KW_EBUSY for a second writer). Calls that read or change a state
 * record use one static block buffer of 512 bytes inside kw_update.c. A slot whose partition is missing
 * (board without BL1 update) answers KW_ENODEV everywhere. */

/* Finds the slot partitions, derives the medium from them and checks them against the contract's table.
 * Marks a trial that came back (F8). KW_OK; KW_ENODEV no valid information block or no firmware partitions;
 * KW_EINVAL a slot is not where the contract puts it, or the medium is none of the contract's (nothing is
 * written then). Called once, after the storage devices are ready. */
int kw_update_init(void);
/* State of slot 1..4, read from the medium now. KW_OK; KW_EINVAL; KW_EIO; KW_ENODEV. */
int kw_update_slot(uint32_t slot, struct kw_update_slot *out);
/* What this start was (F8). After kw_update_init(). */
enum kw_update_result kw_update_result(void);
/* Prepares writing an image of `type` (1 BL1, 2 firmware) into the slot of that pair the system does not run
 * from. Nothing on the medium changes yet. KW_OK; KW_EPERM the running slot is not confirmed (without FORCE),
 * the target is the last confirmed slot of its pair, the partition is read-only, or CONFIRMED is not
 * allowed; KW_EBUSY the other pair has a trial pending, or a writer is open; KW_ENODEV. */
int kw_update_begin(struct kw_update *u, uint32_t type, uint32_t flags);
/* Takes the next len bytes of the image file, any chunk size. When the first 512 bytes are there the header
 * is checked; an error up to here leaves the slot as it was. Then the old header is destroyed and, on NOR,
 * the slot is erased as far as the image reaches (this call blocks for that), and every later error ends
 * the update with a slot without header. KW_ENOEXEC bad header (2.3) or wrong type; KW_EVERSION version,
 * anti-rollback level or the rule of F15; KW_ENOSPC larger than the slot; KW_EINVAL more bytes than the
 * header announced; KW_EIO. */
int kw_update_write(struct kw_update *u, const void *data, uint32_t len);
/* Ends the file: reads the payload back and compares the CRC, writes the state record with the trial word
 * (or the confirm word, F17), then the header block; reads the header back. Afterwards the slot is
 * KW_UPD_PENDING (or CONFIRMED). KW_OK; KW_EINVAL file too short; KW_EIO (slot without header). */
int kw_update_finish(struct kw_update *u);
/* Gives up an open update; if the header was already destroyed the slot stays without header. */
void kw_update_abort(struct kw_update *u);
/* Asks the loaders to start the pending slot once (watchdog wdt_s seconds, 0 = none) and resets. Returns only
 * on error: KW_EINVAL wdt_s above 255; KW_ENOENT no slot is KW_UPD_PENDING; KW_EBUSY slots of both pairs are. */
int kw_update_trial(uint32_t wdt_s);
/* Accepts what runs: sets the confirm word of the running BL1 slot, then of the running firmware slot, where
 * they are not set; clears KW_BOOT_REQ_TRIAL_SENT; with KW_CFG_BOOT_ROLLBACK raises the floors; with
 * KW_UPDATE_F_DOWNGRADE destroys the header of a higher confirmed version in the other firmware slot. May be
 * repeated. KW_OK; KW_EPERM BL1 partition read-only (the firmware slot is confirmed all the same); KW_EIO;
 * KW_ENODEV. */
int kw_update_confirm(uint32_t flags);
/* Destroys the header of a slot. KW_OK; KW_EPERM the system runs from it, or it is the last confirmed slot of
 * its pair; KW_EIO. */
int kw_update_revoke(uint32_t slot);
/* Copies the running BL1, which must be confirmed, into the other BL1 slot with its confirm word (F15).
 * KW_OK (also when that slot already holds the same image); KW_EPERM no confirmed BL1 slot of this medium
 * runs, or the partition is read-only; KW_EIO. */
int kw_update_mirror_bl1(void);
```

### 3.4 Shell commands (`KW_CFG_UPDATE_SHELL`) and the packing script

```
boot                      path (direct / BL1 version), medium, reset reason, ROM, clock, flags, slots with how and reject names
update status             the four slots: type, state, version, size, running
update put bl1|fw <size>  receives <size> bytes of an image file on the console in two steps (4.6) into the free slot
update file bl1|fw <path> the same from a file of the file system (only with the file system)
update trial [seconds]    kw_update_trial(); seconds 0..255
update confirm [down]     kw_update_confirm(); "down" = KW_UPDATE_F_DOWNGRADE
update mirror             kw_update_mirror_bl1()
update revoke <slot>      kw_update_revoke()

python3 scripts/kwimg.py pack firmware.elf -o firmware.img --version N --cpu KIND --id CHIP:BOARD [--id C:B ...]
        --code-ram BASE:SIZE --loader-size N [--data-ram BASE:SIZE] [--min-bl1 N] [--min-rom N] [--rollback N]
        [--stamp N] [--state new|trial|confirmed] [--sig FILE] [--direct]
python3 scripts/kwimg.py pack --raw payload.bin --load ADDR [--entry ADDR] -o firmware.img ...     # a payload without ELF
python3 scripts/kwimg.py info firmware.img
python3 scripts/kwimg.py verify firmware.img --chip ID [--board ID] [--bl1 VERSION | --rom VERSION]
python3 scripts/kwimg.py medium --layout 1|2|3 -o OUT [--slot N=FILE ...]   # factory file(s): NOR one file; eMMC boot areas two
python3 scripts/kwimg.py send PORT firmware.img bl1|fw [--baud N]           # host side of "update put" (4.6)
```

### 3.5 Export lines (thin-layers), group `boot`

```c
/* subsys/boot/kw_boot.c */
KW_EXPORT_HEADER(boot, "kw/boot.h");
KW_EXPORT(boot, kw_boot_info);
/* subsys/boot/kw_update.c, compiled only with KW_CFG_UPDATE */
KW_EXPORT_HEADER(boot, "kw/update.h");
KW_EXPORT(boot, kw_update_slot);
KW_EXPORT(boot, kw_update_confirm);
```

Each line stands behind its function. An image without `KW_CFG_UPDATE` does not compile the second file and has only the first name; no file is edited for it. With `KW_CFG_USERSPACE=1` the
three names stand as `deny` lines in `subsys/boot/boot.gates` (13:25): an isolated program neither reads the boot information nor confirms an update.

## 4 Algorithms

### 4.1 Start

```c
int kw_boot_init(void)                              /* kw_boot.c */
{
    const struct kw_boot_info *bi = &KW_BOOT_SHARE->info;
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t keep = 0;

    have_info = bi->version == KW_BOOT_SHARE_VERSION && kw_crc32(0, bi, 28) == bi->crc;
    if (have_info) {
        info = *bi;                                 /* private copy: 32 bytes */
        if (info.cores > KW_BOOT_NUM_CPUS)
            kw_fatal_hook(6, NULL);                 /* the ROM parks cores whose gates this image does not reserve */
        if (info.fw_how == KW_BOOT_HOW_TRIAL || info.bl1_how == KW_BOOT_HOW_TRIAL)
            keep = KW_BOOT_REQ_TRIAL_SENT;          /* stays until kw_update_confirm(): F8 */
    }
    req_bits = 0;
    if (rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd) {
        req_bits = rq->cmd & ~KW_BOOT_REQ_LOADER_BITS;
        rq->cmd &= keep;                            /* every bit has acted: the loaders' rest goes too (contract 5.3) */
        rq->check = ~rq->cmd;
    }
    return have_info ? KW_OK : KW_ENOENT;
}

uint32_t kw_boot_cores(void)
{
    return !have_info ? 1 : info.cores < KW_BOOT_NUM_CPUS ? info.cores : KW_BOOT_NUM_CPUS;
}

int kw_boot_clock_ready(void)
{
    return have_info && (info.flags & KW_BOOT_F_CLK) && info.clk_hz == KW_CFG_CPU_HZ;
}
```

`kw_crc32(crc, data, len)` is the running CRC of the modules area (`kw/crc.h`); no second CRC function exists in kw-rtos.

Caller: the reset code of core 0 (`kw_reset` of the architecture area), after `.bss` is cleared and before `kw_soc_early_init()`:
`if (kw_boot_init() == KW_ENOENT && KW_CFG_BOOT_REQUIRE_INFO) kw_fatal_hook(6, NULL);`. The reset code has already written the relay
word (or VTOR) and masked interrupts, as arch-locks 3.9 does; it ignores r0 and r1 of the jump. Nothing else changes in the start
order of arch-locks: `main()` calls `kw_arch_start_secondaries()` after `kw_kernel_init()`, and that function releases the cores
1 .. `kw_boot_cores()` - 1 only. Without a valid block it releases none on a port whose cores wait in a ROM (the simulation port
starts its cores itself and is not affected).

Clock: on a board with the clock hook `kw_soc_early_init()` (bus area, R-BT-1) always calls `kw_board_clock_init()` and does not ask the block (INT-10). The hook
starts by selecting a source that runs in every state, so that it works from the reset state and whatever tree a BL1 left (a BL1 built for another PLL rate is
the case "flag 5 set, `clk_hz` different"). A board without that hook runs with the clock it gets; `kw_soc_early_init()` then asks `kw_boot_clock_ready()`, that is, it
compares the clock at the jump (`clk_hz`; without flag 5 or without a block the reset clock of the SoC file) with `KW_CFG_CPU_HZ`
and calls `kw_fatal_hook(6, NULL)` when they differ.

`kw_boot_request()` reads the current word if valid (else 0), applies `clear` and `set`, writes magic, cmd, check and calls
`kw_arch_dcache_clean()` on the 12 bytes. `kw_boot_reset()`: one call that syncs
every storage device and quiesces an eMMC (`kw_storage_sync_all()` of `kw/storage.h`, component `storage` of the bus area; an empty inline without `KW_CFG_STORAGE` or without the driver model, so no `#if` stands here; INT-01); then `kw_arch_reset()`.

### 4.2 Slot places and states

```c
/* kw_update.c: where slot 1..4 lies on medium 1..3 (contract section 3). Unit: 512-byte blocks on eMMC, bytes on NOR. */
static const struct { uint8_t area; uint32_t start, count; } place[3][4] = {
    { { 1, 0, 128 },      { 2, 0, 128 },            { 1, 128, 896 },          { 2, 128, 896 } },
    { { 0, 2048, 128 },   { 0, 2176, 128 },         { 0, 2304, 896 },         { 0, 3200, 896 } },
    { { 0, 0, 0x10000 },  { 0, 0x10000, 0x10000 },  { 0, 0x20000, 0x70000 },  { 0, 0x90000, 0x70000 } },
};
```

`kw_update_init()`: for s = 1..4 `part[s] = kw_part_find(s)`. A missing BL1 partition is allowed (board without BL1 update); one
helper hands out the partition of a slot and answers `KW_ENODEV` for a missing one, so no call ever uses a NULL partition. A
missing firmware partition is `KW_ENODEV` for the whole API. The medium M of the update is what the partitions are, from
`kw_part_geometry()` of slot 3: unit 512 without erase and `hw_part` 1 -> 1; unit 512 without erase and `hw_part` 0 -> 2; unit 1
with an erase block that divides 4096 -> 3; anything else `KW_EINVAL`. `hw_part`, `start` and `count` of every present slot must equal
`place[M - 1][s - 1]`, else `KW_EINVAL`. The table is indexed with M only, never with a number from the information block.

Running slots: if the block is valid and `info.medium` == M, `info.fw_slot` and `info.bl1_slot` are running slots (0 = none). In
every other case (stream: medium 4; the board's other medium; a medium code this firmware does not know) no slot of M runs. Version
of the running firmware: `version` in the header of the running slot, read here; `KW_CFG_BOOT_VERSION` when no slot runs.

Result of F8: TRIAL if `fw_how` or `bl1_how` is 2; else RETURNED if `req_bits & KW_BOOT_REQ_TRIAL_SENT`; else LAST_RESORT if one of
them is 3; else NONE. On RETURNED: if exactly one slot is PENDING, its tried[0] is set now, so it shows as TRIED from here on.
After a power cycle the bit is gone and the result is NONE; the state of the slot still tells (TRIED on the BL1 path).

State of a slot (`kw_update_slot`): read block 0. All bytes 0x00 or all 0xFF: EMPTY. Run the header checks of F10 (0x11 to 0x1B): a
code = INVALID. Read block 1; the state words lie 16 bytes apart (contract 2.5): word at 0 = `hdr_crc ^ 0x4B4F4B4F` -> CONFIRMED;
else word at 16 = `hdr_crc ^ 0x4C495254` -> count the words at 32, 48, 64, 80 equal to `hdr_crc ^ 0x44495254`: none = PENDING, some =
TRIED; else NEW. Reads and writes go through two helpers that turn byte offsets inside the slot into units (`off / 512` blocks on
eMMC, `off` bytes on NOR) for `kw_part_read()` / `kw_part_write()`.

A state word is set like this: NOR: `kw_part_write(p, 0x200 + 16 * i, &value, 4)` with i = 0 confirm, 1 trial, 2 tried[0] (the flash
class programs without erase: old AND new, bus area D18; one program per 16-byte unit); eMMC: read block 1 into the static block
buffer, change the word, write block 1 (the eMMC area uses a reliable write where the device has one). Then `kw_part_sync()` and a
read-back compare.

### 4.3 Writer

```
kw_update_begin(u, type, flags)
    run    = running slot of the pair on this medium (4.2), 0 if none
    target = run != 0: the other slot of the pair
             run == 0: the slot that is not CONFIRMED, else the lower version, else the B copy
    run != 0 and state(run) != CONFIRMED and no FORCE              -> KW_EPERM
    state(target) == CONFIRMED and its partner is not CONFIRMED    -> KW_EPERM      (F16; FORCE does not help)
    a slot of the other pair is PENDING                            -> KW_EBUSY
    CONFIRMED flag without KW_CFG_BOOT_NO_RETAINED_RAM, or for a firmware that a BL1 loads   -> KW_EPERM
    pos = 0                                                        the medium is unchanged

kw_update_write(u, data, len)        per byte of the image file, by position:
    0..511       -> head[]; at 512: accept_header(), in this order:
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
    state record: trial word hdr_crc ^ 0x4C495254 at 16, or (CONFIRMED flag) confirm word hdr_crc ^ 0x4B4F4B4F at 0
                  NOR  4 bytes at 0x210 or 0x200 (the head is erased)      eMMC  block 1 = 0xFF..., the word set
    header:       NOR  the 128 header bytes at offset 0                    eMMC  block 0 = head[]
    kw_part_sync(p); read the header back and compare -> KW_EIO

kw_update_mirror_bl1()
    run = running BL1 slot of this medium, state CONFIRMED, else KW_EPERM;  target = the other BL1 slot
    target holds the same hdr_crc and is CONFIRMED -> KW_OK
    the writer above, fed block by block from the running slot, with the confirm word written in place of the trial word
    (the bytes are the confirmed running BL1: no chip fact is needed, no version rule applies)
```

An error before the header was accepted leaves the slot as it was: the fall-back copy survives a wrong file. Every error after it
leaves the slot without header: EMPTY or INVALID, never half valid. Programming the header to 0 before the erase matters on NOR: an
erase that is cut early may have changed nothing but a few bits, and with the old header and trial word intact but a tried word back
at "not set" a BL1 would start a failed image once more (seen once in 4,800 cut runs of the check). The running slot is never the
target; `kw_part_write()` on it is reachable only from the confirm path (asserted in the tests by the model's write log).

### 4.4 Trial, confirmation, revocation

```
kw_update_trial(wdt_s)
    wdt_s > 255 -> KW_EINVAL
    s = the one slot in state PENDING (none -> KW_ENOENT, one in each pair -> KW_EBUSY)
    kw_boot_request((s <= 2 ? KW_BOOT_REQ_TRY_BL1(s) : KW_BOOT_REQ_TRY_FW(s)) | KW_BOOT_REQ_WDT(wdt_s) | KW_BOOT_REQ_TRIAL_SENT,
                    KW_BOOT_REQ_LOADER_BITS)
    kw_boot_reset()

kw_update_confirm(flags)
    for slot in (running BL1 slot, running firmware slot), in this order, each if there is one:
        state CONFIRMED -> next;  EMPTY or INVALID -> KW_EIO (the medium no longer holds what runs)
        set the word at 0 = hdr_crc ^ 0x4B4F4B4F (4.2)
    kw_boot_request(0, KW_BOOT_REQ_TRIAL_SENT)                    the trial has ended well (F8)
    KW_CFG_BOOT_ROLLBACK, for type 1 and 2: level = rollback in the header of the running slot of that type;
                    level > kw_soc_rollback_get(type) -> kw_soc_rollback_raise(type, level)
    KW_UPDATE_F_DOWNGRADE: other firmware slot CONFIRMED with version >= running version -> kw_update_revoke(other)

kw_update_revoke(slot)
    slot runs -> KW_EPERM;  state CONFIRMED and its partner not CONFIRMED -> KW_EPERM (F16)
    NOR: kw_part_write(p, 0, 128 zero bytes, 128)  (programs the header to 0; no erase)     eMMC: zero block 0;   kw_part_sync(p)
```

The BL1 slot is confirmed first: a cut between the two words leaves a confirmed BL1 and an unconfirmed firmware, which the BL1
starts as last resort and which confirms itself at the next call. The other order could leave a confirmed firmware with `min_bl1`
= 0 beside an unconfirmed BL1, and the ROM would then start the firmware directly, without the BL1, for ever [C 4.1, 4.3]. A board
whose BL1 partitions are read-only gets its BL1 with the confirm word from the factory tool.

What the application does after a restart: `kw_update_result()` = TRIAL or LAST_RESORT: run the self-test, then `kw_update_confirm(0)`,
and if `kw_boot_info()->flags & KW_BOOT_F_WDT` stop or keep serving the watchdog. RETURNED: report it; the slot is TRIED now and
shows why (`reject`, or just state TRIED). A trial that came back is repeated by installing the image again, on both paths: nothing
arms a TRIED slot, so an agent that tries every PENDING slot cannot repeat a bad image for ever.

### 4.5 Power cut at every step (target slot X, running slot R confirmed)

| Cut during | X on NOR | X on eMMC | Next start |
|---|---|---|---|
| header check (bytes 0..511 of the file) | unchanged | unchanged | as before the update |
| destroy header, erase | header programmed to 0 in part, or erased: magic or CRC fails | old image whole, or block 0 zero | R (or, before the first changed bit, whatever was chosen before) |
| payload | no header | no header | R |
| state record | no header | no header | R |
| header | part of the bytes programmed: CRC fails; or complete | garbage block: CRC fails; or complete | R; if complete X is PENDING: BL1 path tries it at once, direct path waits for the request |
| request written, power lost before the reset | PENDING | PENDING | R; `kw_update_trial()` again |
| trial running (hang, fault, reset) | BL1 path: TRIED; direct path: PENDING until R marks it TRIED | the same | R; result RETURNED |
| trial running, power lost | BL1 path: TRIED; direct path: PENDING | the same | R; result NONE; direct path: `kw_update_trial()` again |
| confirm word | not set | not set; with a plain write the state block may be garbage (X shows NEW) | R. X is TRIED, PENDING or NEW: install again (a PENDING one may be tried again) |
| revoke of the higher slot after a downgrade | header partly cleared: invalid | zero or old | X, or the higher slot once more; in that case the downgrade is not complete: install the lower image again |
| BL1 mirror | as an update of the other BL1 slot | the same | the running BL1 |

In every row R stays untouched and confirmed, so a confirmed image always starts. This holds on NOR, in eMMC boot areas, and in an
eMMC user area that was prepared as contract 3.1 demands (WR_REL_SET). On an unprepared user area a power cut during any write, also
a write of a file system on the same device, may damage R, and no software can prevent it: `doc/boot.md` names the provisioning
step. Wear per update: every block of X once, the head twice (NOR: one erase per sector); a normal start writes nothing.

### 4.6 Console upload

`update put bl1|fw <size>` works in two steps, because nothing may be destroyed before the header was seen and because the erase
must not run while bytes arrive:

1. The command calls `kw_update_begin()`, empties the receive ring, prints `>512` and takes 512 bytes through `kw_shell_receive()`.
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
whether the payload CRC fits. `medium`: files for provisioning with the slots at the places of contract section 3. `send`: waits for
`>512`, sends the header block, waits for the second prompt, sends the rest, prints the result line. The build calls `pack` through
`kw_boot_image()` after the link, with `KW_CPU_KIND`, the memory facts of the devicetree and the options of section 5:
`firmware.img` beside `firmware.elf`.

## 5 Configuration

| Option | Default | Meaning | Cost [E] |
|---|---|---|---|
| `KW_CFG_BOOT` | 1 in a firmware | `kw_boot.c` | 300 B, 40 B RAM |
| `KW_CFG_BOOT_REQUIRE_INFO` | 0 | no valid block is fatal | 12 B |
| `KW_CFG_BOOT_NO_RETAINED_RAM` | 0 | chip fact: the request does not survive a reset; allows `KW_UPDATE_F_CONFIRMED` (F17) | 0 |
| `KW_CFG_UPDATE` | 1 when partitions 3 and 4 exist | update API; needs `KW_CFG_STORAGE` and the CRC component | 3.0 KB, 144 B table, 530 B RAM (block buffer) |
| `KW_CFG_UPDATE_SHELL` | with the shell | commands of 3.4 | 800 B, 1,048 B RAM (the writer's context) |
| `KW_CFG_UPDATE_AUTOCONFIRM` | 0 | confirm at the end of `kw_update_init()` | 16 B |
| `KW_CFG_BOOT_ROLLBACK` | 0 | floors through `kw_soc_rollback_get(type)` / `kw_soc_rollback_raise(type, level)` | 80 B + hooks |
| `KW_CFG_BOOT_VERSION` | none: required to pack | `version` of the image | - |
| `KW_CFG_BOOT_MIN_BL1`, `_MIN_ROM`, `_ROLLBACK_LEVEL` | 0 | header fields; a firmware that must not run without BL1 sets `_MIN_BL1` >= 1 [C 4.1] | - |
| `KW_BOARD_BOOT_CHIP_ID`, `_BOARD_ID` (board / SoC files) | none: required | identity of this build: header entry 0 | - |
| `KW_BOARD_BOOT_ALSO` | empty | further identities "chip:board" the image may run on | - |
| `KW_BOARD_BOOT_CPU_ACCEPT` (SoC file) | bit of the build's own CPU kind | CPU kinds the chip executes, as a bit mask (contract 9.1): the updater's check 0x16 | - |
| `kw_board_boot_id()` (board hook) | `KW_BOARD_BOOT_BOARD_ID` | board id of the board the image runs on; an image shared by several boards reads a strap, or returns 0 = unknown: every board passes | - |

Derived chips and boards (FRAME 8a): a derivative states its own identity numbers and nothing else; an image for several derivatives
lists them in `KW_BOARD_BOOT_ALSO`. The updater compares the identity numbers of a new header with the chip id the ROM reported in
the information block and with the board id of `kw_board_boot_id()`, never with a name and never with the constants of the build
alone (they are entry 0 of the header, which is wrong on every other derivative a shared image runs on). The ROM of a derived chip
may differ: the firmware relies on `version`, `rom` and `cores` of the information block only; ROM versions are unique across chips
[C 9.2], so `_MIN_ROM` means the same for every chip an image lists.

## 6 Test plan

Host tests on the simulation architecture (`tests/subsys/boot`). `boot_stub.c` fills the shared block as a loader would; the tests
define `KW_BOOT_SHARE_BASE` (an array of the stub) and `KW_BOOT_NUM_CPUS` (1, 2, 4), which the simulation board cannot give (F2).
Storage: the bus area's NOR chip model behind the flash class, and a block model of 512-byte units in the test (later the eMMC
area's device model), both with a counter that cuts the power at the n-th erase or write call (NOR: an erase leaves the first 1,500
bytes erased, or, in a second mode, flips a random subset of the bits to 1; a program leaves a prefix; block model: the block being
written holds garbage).

| Test | Cases | Expected |
|---|---|---|
| U1 start | contract I1..I4; `cores` below, equal to and above the build's; requests R1..R4; a start with `fw_how` 2; clock, board without the hook: flag 5 with the right rate, with a wrong rate, without flag 5; board with the hook: the same three, from the reset state and from a foreign tree (INT-10) | fields equal / NULL and `KW_ENOENT`; `kw_boot_cores()` = the smaller number / fatal 6; firmware bits returned and the request word cleared, bit 17 kept only in the trial start; `kw_boot_clock_ready()` 1, 0, 0 and fatal 6 for a wrong rate; the hook runs once in every case |
| U2 states | contract E1..E9 in a slot, each state word combination at the 16-byte offsets | state and reject code |
| U3 places | a partition one block off, wrong area, wrong size; every medium; a start from another medium and by stream; `medium` 0, 4 and an unknown code | `KW_EINVAL`, no write call; no slot counts as running; the table is never indexed out of range |
| U4 update | both media x both types x chunk sizes 1, 7, 512, 4096 | PENDING; medium equals the file except the state block; header block written last; no write to the running slot |
| U5 refusals | each check of F10 with the code of contract 2.3 (`flags_req`, `min_rom`, both windows, `payload_size` 0xFFFFFFFF among them); a file for another board; a file shifted by one byte; version not above; level below the floor of its type; F15 in both directions; too long; too short; running slot unconfirmed; last confirmed slot as target, with and without FORCE; read-only partition; other pair pending; missing BL1 partition | the error code of 3.3; for every refusal before byte 512 the target slot is bit for bit as before; `KW_ENODEV` |
| U6 power cut | cut at every storage call n of begin .. finish .. trial .. confirm .. revoke and of the BL1 mirror, both media, both NOR cut modes; then a reference loader written in the test from contract 4.1 (ROM form with two passes, and BL1 form) | it always starts an image whose payload CRC is right: the old confirmed one or the complete new one; a failed trial never starts again |
| U7 trial | request bytes for slot 4, 10 s; 255, 256 and 300 s; the old image R and the new image X run after each other through the real `kw_boot_init()` and a model of the ROM's request handling: X confirms / X hangs / X is refused / power cycle | contract R1 plus bit 17; `KW_EINVAL` for more than 255; results TRIAL then NONE / RETURNED and slot TRIED / RETURNED / NONE |
| U8 confirmation | firmware; BL1 on trial (BL1 word written first: write log); repeated; read-only BL1 partition; downgrade; floors per type | state words equal the contract's values (E1); no second write; `KW_EPERM` with the firmware confirmed; other header gone; each floor raised after its own confirmation, never before |
| U9 revocation | running slot; other slot on NOR; last confirmed slot of a pair | `KW_EPERM`; zeros programmed, no erase; `KW_EPERM` |
| U10 shell | `update put` with the two prompts; command line ended by CR, LF, CR LF; a lost byte in step 2; a wrong file in step 1; `boot` for I1, I3 | PENDING for all three line ends; abort after 3 s of silence, slot without header; refusal with the other slot unchanged; the printed lines |
| U11 BL1 mirror | BL1 confirmed in slot 2, older one in slot 1; then a firmware with `min_bl1` of the new one | refused before the mirror (`KW_EVERSION`), accepted after it; slot 1 equals slot 2 with the confirm word |

`tests/tools/test_kwimg.py`: `pack --raw` of E1's payload gives E1 byte for byte; `pack` of a linked firmware ELF (stack and `.bss`
segments without file content, `.data` with a larger memory size) gives the expected payload; `verify` gives the printed codes for
E3..E8; every refusal of 4.7, the signed image at the edge of the window among them; `medium` offsets; state words at the offsets of
E9. `tests/emu/boot`: a firmware for the Cortex-M0 emulator board behind a small test stub (parks core 1 by the gate protocol, relay
at address 0): block read, core 1 released, an SVC arrives through the relay; with a block that names one core only core 0 runs.
The source check of kw-rtos refuses any path into `kw-rom`, `kw-bl1` or `chain-test`.

Not verifiable without hardware: real media and their power-cut behaviour, RAM kept over a warm reset, a loader's watchdog, erase
time against the patience of the sender.

## 7 Sizes

Nothing of this form was compiled; the numbers of section 5 are estimates [E] for Cortex-M3. The second check compiled a sketch of
the first form [S: check]: `kw_boot.c` 256 B and 37 B of RAM; `kw_update.c` 2,500 B on Cortex-M0 and 2,492 B on Cortex-M3 (the first
estimate of 1.7 KB was too low), 530 B of static RAM of which 512 are the block buffer; `struct kw_update` 1,048 B, not 1,072. The
estimates above add the checks of F10, F15 and F16 and the mirror to those numbers.

## 8 Requires and change requests

- Architecture area (arch-locks): `boot_share.h` takes the structs and constants of 3.1; `KW_BOOT_SHARE_BASE` and `KW_BOOT_NUM_CPUS`
  can be set by a test, and the gate's entry is `uint32_t` (changes to arch-locks 3.6). `kw_reset` calls `kw_boot_init()` between
  clearing `.bss` and `kw_soc_early_init()`. `kw_arch_start_secondaries()` stays in `main()` after `kw_kernel_init()` and releases the
  cores below `kw_boot_cores()` only: this one rule replaces what arch-locks 1.3 point 12 and the first form of this document said
  about core counts and about a start without block. `kw_arch_reset()` (system reset) and `kw_arch_dcache_clean()`. The linker
  script keeps retained data out of the last 4 KiB of data RAM. `kw_fatal_hook(6, NULL)` = boot information missing or unfit (no
  block although required, too many cores, wrong clock without a clock hook): code 6 joins the list of arch-locks 3.9.
- Build area (tree-build): `KW_DT_BL1_RAM_SIZE` (16 KiB) is the contract's loader area; `kw_boot_image()` and `scripts/kwimg.py`
  replace any earlier boot image tool; image kinds `bl0` / `bl1`, `boot/` and boot-loader tests are gone (SEPARATION 3).
- Bus area: `kw_part_*` as designed; AND-write on NOR; erase block of the NOR class divides 4096; `kw_soc_early_init()` calls
  `kw_board_clock_init()` at every start on a board with the hook and asks `kw_boot_clock_ready()` on a board without it (R-BT-1, INT-10; tested in U1); one call
  that syncs every storage device and quiesces an eMMC, for `kw_boot_reset()` (`kw_storage_sync_all()`; granted, `decisions/shared.md` 21; bus-class 3.10, 4.8, package W6; INT-01). BL1 partitions
  (`kw,index` 1, 2) are not `read-only` on boards that update BL1 in the field: the reference board marks both read-only today, which
  must change, or its BL1 is provisioned with the confirm word and never updated.
- eMMC area: storage operations for the boot areas (`hw_part` 1, 2) including writes; a single-block write uses a reliable write
  where the device offers it (state block); cache off or flushed by `kw_part_sync()`. Its partition example must put the slots where
  contract section 3 puts them: today it shows `fw-a` at offset 0 of boot area 1 with 512 KiB, for which `kw_update_init()` answers
  `KW_EINVAL`. Provisioning of a user-area layout sets WR_REL_SET (contract 3.1).
- Devicetree: partitions with `kw,index` 1..4 exactly at the places of contract section 3, all on one medium; identity numbers and
  the CPU mask in board and SoC files.
- Modules area: `KW_BOOT_REQ_NO_MODULES` is bit 16; read it with `kw_boot_request_bits()`. Its `kw_crc32(crc, data, len)` of
  `kw/crc.h` is used as it is; the two-argument CRC the first form asked the library for is withdrawn.
- Shell: `kw_shell_receive()` with a way to empty the receive ring before a prompt.
- Watchdog class: the application serves or stops a watchdog that runs at the jump (flag 2).
- SoC files, with `KW_CFG_BOOT_ROLLBACK`: `uint32_t kw_soc_rollback_get(uint32_t type)`, `int kw_soc_rollback_raise(uint32_t type,
  uint32_t level)`; PLACEHOLDER. `KW_CFG_BOOT_NO_RETAINED_RAM` as a chip fact.

## 9 Work packages

| WP | Content | After | Done when |
|---|---|---|---|
| W1 | `boot_share.h` structs, `boot.h`, `kw_boot.c`, `boot_stub.c`, `vectors.h`; U1 | arch-locks stage with `boot_share.h` | U1 passes with 1, 2 and 4 cores on the build machine |
| W2 | `scripts/kwimg.py`, `tests/tools/test_kwimg.py`, `kw_boot_image()` | - | vectors match; every board packs `firmware.img` |
| W3 | `update.h`, `kw_update.c`; U2-U5, U7-U9, U11 | W1, partition layer | tests pass on both media |
| W4 | power-cut models and U6 | W3 | every cut point passes in both NOR cut modes |
| W5 | `kw_update_shell.c`, `kwimg.py send`; U10 | W3, shell | passes |
| W6 | `tests/emu/boot` | W1, emulator board | passes |
| W7 | `doc/boot.md` (with the provisioning list), rollback hooks | W3 | reviewed |

W1 and W2 run in parallel; W4 to W7 in parallel after W3.

## 10 Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Confirmation by an explicit call of the application, or automatically at start | explicit |
| 2 | May a lower version be installed | only with the downgrade flag; the higher slot is then destroyed |
| 3 | BL1 updated in the field by the firmware | yes on the reference boards (partitions writable; the neighbouring design must follow) |
| 4 | Start without a valid information block (debugger) | allowed; one core |
| 5 | Watchdog seconds for a trial | 0 until the IP is known; both paths honour a value |
| 6 | Anti-rollback; where the floors are stored | off |
| 7 | After a trial that came back: install again, or add a re-arm call | install again |
| 8 | May a firmware image reach into the loader area (then it can only be started directly) | no (`--direct` off) |
| 9 | Console upload without flow control | accepted, in two steps with prompts |
| 10 | After a BL1 update: is the mirror step done by the application at once, or left to the operator | left to the caller; a firmware that needs the new BL1 is refused until it is done |
| 11 | Board id of an image shared by several boards | hook that reads a strap; 0 = unknown where there is none |
