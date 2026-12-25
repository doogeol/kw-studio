# kw-bl1: the second boot stage (BL1)

Final design of the project `kw-bl1/`, one of three separate projects (`kw-rom`, `kw-bl1`, `kw-rtos`) that share nothing: no source,
header, driver, build file, script, test, model or tool. Only the written boot contract (`docs/boot-contract.md` of the repository,
version 1.0, "contract" below) connects them. Everything named here lives inside `kw-bl1/`; the folder builds and passes its tests when
it is copied alone into an empty directory. This document is complete in itself.

BL1 is loaded by the ROM into the end of code RAM, runs there, loads the firmware and jumps to it. It is the buffer stage: it can be
replaced in the field (two copies), so it carries what a ROM must not: clock set-up, work-arounds for ROM bugs, the bookkeeping of
firmware trials (the only writes), later additions. It checks integrity (CRC-32) and offers a hook for a signature check; the result
is never to be called secure boot. Tags: [V] verified in the research notes, [S] measured for this design (`arm-none-eabi-gcc` 13.3.1,
`-Os`; the sketch in `design/tmp-boot-w2/bl1/` is the code of section 4 and compiles with the project's warning
flags), [A] assumed, PLACEHOLDER = stand-in for an unknown hardware fact.

Revision 2, after two adversarial checks. What changed against the first form: a failed trial mark can no longer block the confirmed
image (B5), every eMMC error is retried and the start never waits for DAT0 (B6), a BL1 that can start nothing returns to the ROM
instead of looping (B9, B11), the watchdog seconds of the request reach a firmware trial (B12), a block of a later contract is left
alone and `medium` names the firmware's medium (B13), identity uses the chip id of the information block and knows board id 0 (B17),
hooks cannot be dropped silently (3.2), derivation works for chip sources too (5.3), state words lie 16 bytes apart (contract 2.5).
The experiments of the checks were repeated with the code printed here (`tmp-boot-w2/rev/hostb/`).

**Repaired after the chain test (2026-12-24 14:12); the files of the project are right, the code printed below is older:** 4.5: when the identification breaks off, `emmc_init()` sends CMD0 before it gives up. 4.2, B13: a BL1 for which the ROM names no storage medium searches every storage medium of the build, `board_medium()` first.

**Structure:** decision B1 and sections 2, 3.2, 3.3, 5.1, 5.3 are superseded by `boot-structure.md` (the order of 2026-12-24, 14:15: same Zephyr-like structure as kw-rtos). Behaviour is unchanged.

## 1 Decisions

Each entry: choice; reason; rejected; cost.

**B1. Own small C project with its own drivers.** C11, one assembly file per architecture, CMake (Ninja or Unix Makefiles), Python
standard library. Chip = `chips/<chip>/chip.h` (+ `chip.cmake`, `fixups.c`), board = `boards/<board>/board.h`. Reason: the owner's order;
and BL1 exists to behave differently from the ROM where the ROM is wrong, so it must not depend on it. Rejected: calling ROM functions,
using kw-rtos drivers without kernel, a devicetree generator. Cost: about 1.6 KB of driver code of its own [S].

**B2. Place.** The image (code, constants and initialised data, which need no copy because the image already is in RAM) occupies the
loader area, the last `KW_CHIP_LOADER_SIZE` (16 KiB) of code RAM; `.bss` and stack use the loader data area, the last 4 KiB of data RAM
(contract 6). BL1 writes nothing else except the code RAM below itself, where the firmware goes. Rejected: running from data RAM
(whether it is executable is unknown), moving itself out of the way.

**B3. Firmware trial by records in storage** (contract 2.5, 4.1): an unconfirmed image whose trial word is set is started at most N times
(N = `KW_BL1_TRIALS`, default 1); BL1 sets the next tried word and reads it back BEFORE it loads the image. Reason: works without RAM
that survives a reset and without a watchdog; whatever happens after the mark, the start is counted. Rejected: the RAM request also for
firmware (a second mechanism, lost on a power cut), a counter in a CRC-protected block (cannot be changed on NOR without an erase).
Cost: 130 B of logic + the write paths [S]; one word (NOR) or one block (eMMC) written per trial start, nothing on a normal start.

**B4. The only writes are tried words.** BL1 never erases, never writes a header, a payload or a confirm word. eMMC: one block, by
reliable write when the device accepts CMD23 with bit 31 (old or new after a power cut [V]), else CMD24. NOR: 4 bytes into an erased
word. Reason: the smallest possible write surface in a stage that runs on every start.

**B5. Selection as contract 4.1,** on trial (T) before confirmed (C) before unconfirmed (U), higher version first, slot 3 on a tie; next
candidate when loading fails; class U is the last resort, so a device fresh from the factory and a device with a decayed record
start. A mark that cannot be written turns T into U, and after a failed eMMC write the device is started again from reset: a refused
block can leave it in the receive state, where the area switch for the other slot is illegal. Experiment of the check with the first
form: every written block refused, slot 3 confirmed, slot 4 on trial: 200 rounds, nothing started. With the code of 4.5 the
confirmed slot starts in the same round, on both hosts, for a protected area, a negative CRC status and a write that stays busy [S].

**B6. Storage is started from reset again** (controller reset, CMD0 or NOR wake and reset), whatever the ROM left. Reason: no dependence
on a ROM's leftovers (partition access, clock, FIFO). One recovery for every error of a read, area switch and identification
included: again from the controller reset, once per block and once per opening (experiment of the check: one unanswered CMD6 made
the first form start the older confirmed firmware; now the newer one starts at every position [S]). The start never waits for DAT0:
a device that was cut off inside a block releases it only when it gets clocks and CMD0. Cost: a few milliseconds of CMD1.

**B7. Clock.** `chip_clock_init()` sets the PLL and returns the CPU clock in Hz (0 = left alone); BL1 writes it into the information
block with flag 5. Bounds and delays are derived from `KW_CHIP_CLOCK_HZ`, the highest clock BL1 runs with, and two cycle counts
(4.11); if the PLL does not lock they err on the slow side. PLACEHOLDER until the clock controller is known.

**B8. Work-arounds by ROM version.** A table {first ROM version, last, function}; `chip_fixups(rom)` calls the entries whose range holds
the version from the information block (8 B per entry). ROM versions are counted across all chips (contract 9.2), so a range names
the same masks on every chip an image lists. Reason: one BL1 serves chips with different ROMs.

**B9. BL1's own two copies and its own trial are the ROM's and the firmware's business, with one exception.** The ROM chooses the copy
(request); the firmware confirms it; BL1 learns its slot from the information block and passes it on. But a BL1 that is on trial
(`bl1_how` = 2) and has gone through its sources once without starting anything asks for a system reset: the request is consumed, so
the ROM starts the confirmed BL1 (contract 4.1). Reason: the most likely failure of a new BL1 is that it cannot reach or accept the
firmware; in the first form it then looped for ever and served the watchdog in its block loop (experiment of both checks: 1,000
rounds, no reset). It never relies on a watchdog for this.

**B10. Signature: hook.** `bl1_sig_check(h, payload, sig)` gets the header as it was checked. A chip or board that names the hook builds
the call; flag 4 of the information block is set for an image that carries a signature block the hook accepted, never for an image
without one. `KW_BL1_SIG_REQUIRED` without a hook is a build error. BL1 can gain a verifier later; without an anchor in OTP and a
locked debug port it proves nothing, so the wording stays "integrity".

**B11. Recovery.** Own stream optional (`KW_BL1_STREAM`, default 0): the stream of contract 3.3 on BL1's own UART code, used when the ROM
passed the recovery flag on (for 10 rounds) or nothing can be started; on for a chip whose ROM lacks or breaks it, and in the
"recovery BL1" that is sent through the ROM's stream to bring in a firmware with `min_bl1` >= 1 (the ROM refuses such a firmware). A BL1 without
stream that started nothing in `KW_BL1_ROUNDS` (3) rounds writes the request "recovery" and asks for a system reset, so that the
stream of the ROM is reached (contract 4.1). Reason: in the first form a healthy BL1 without firmware looped for ever and the ROM's
stream was out of reach, because the ROM offers it only when it can start nothing, and BL1 always starts. Cost of B9, B11, B12, B13
and B17 together: 132 B in the main flow [S].

**B12. Watchdog.** A running one is served from every loop that can wait (delay, poll loops, block loop, CRC). For a firmware it starts
on trial BL1 arms the watchdog with the seconds of the request (contract 5.3; the ROM leaves them in RAM for this), or with
`KW_BL1_TRIAL_WDT_S` when the request names none (default 0 = none). Flag 2 = a watchdog runs at the jump, whoever started it.
PLACEHOLDER hooks.

**B13. Information block.** Accepted only with r0, r1, version and CRC right. A block of another version (a ROM of a later contract) is
not BL1's to change: BL1 then works on a private stand-in, the block stays byte for byte, and the firmware sees what the ROM wrote.
With r0, r1 or the CRC wrong BL1 builds a new block (ROM version 0 = unknown, `cores` 1: nobody vouches for parked cores), so it also
runs from a debugger. It changes only its fields (contract 5.2, marked B: flags, medium, fw_slot, fw_how, reject of slots 3 and 4,
clk_hz) and renews the CRC. `medium` becomes the medium BL1 loaded the firmware from, so a BL1 that came by stream still tells the
firmware where its slots are.

**B14. Vector base.** At entry BL1 installs its own table of 16 entries (relay word or VTOR); before the jump it puts the ROM's back
(relay word 0, or the VTOR value found at entry), as contract 7 demands. It enables no interrupt.

**B15. One data line, single blocks, also here.** Reason: 85 KB of firmware over one line at 20 MHz take 35 ms; 4 or 8 lines would
add CMD6 bus width and pin facts for no visible gain. Open for a later BL1.

**B16. Own packing script** `tools/bl1img.py` for BL1 images only; it re-implements the contract's header and checks in Python and is
tested against the contract's byte vectors.

**B17. Identity.** The chip id of the identity check is the one the ROM wrote into the information block (the id of the build when no
ROM ran): one BL1 image may list several chips, if their memory maps are the same. The board id is `board_id()`, by default the
constant `KW_BOARD_ID`; 0 = built for every board of the chip: then every board passes, as contract 2.3 says.

## 2 Files

```
kw-bl1/
  README.md                what BL1 is, the rule of separation, build and test, state
  CMakeLists.txt           the whole build: bl1.elf, bl1.bin, bl1.img (packed), map, listing, checks, tests
  CMakePresets.json        presets host, m0-dw, m0-sdhci, m3-dw, m4-sdhci, m7-dw, rv32 (not built here)
  cmake/arm-none-eabi.cmake, cmake/riscv.cmake, cmake/chain.cmake    toolchain files; chip / board chain
  docs/GUIDE.md            walk through the sources; porting; adding a work-around; release and field update
  src/bl1.h                contract numbers (own copy), structures, register access, hook defaults, internal API
  src/layout.h             KW_BL1_BASE from the numbers of chip.h; no C code (the linker script includes it)
  src/bl1_main.c           information block, fix-ups, clock, media loop, fault
  src/bl1_image.c          header checks, class and order, trial mark, load, start
  src/bl1_dev.c            slot -> place on each medium; the state-word write
  src/bl1_lib.c            CRC-32, delay, memcpy / memset for the compiler
  src/emmc_card.c          eMMC commands, read and one-block write
  src/emmc_host.h, emmc_dw.c, emmc_dw.h, emmc_sdhci.c, emmc_sdhci.h   the two Synopsys hosts, polling
  src/nor.c                SPI NOR: read, program of state words
  src/stream.c             optional recovery stream
  src/ph_spi.c, ph_uart.c  PLACEHOLDER SPI controller and UART
  src/arm/start.S, bl1.ld  Cortex-M entry code and linker script (preprocessed with chip.h)
  src/riscv/start.S, bl1.ld  RV32 (drafts, never assembled: 4.1)
  chips/kwc1/chip.h, chip.cmake, hooks.h, fixups.c, clock.c   PLACEHOLDER reference chip
  chips/kwc1s/...          PLACEHOLDER derived chip: less RAM, DWC_mshc at another address
  chips/kwc1_r1/...        PLACEHOLDER silicon revision with one erratum flag
  boards/kwb1/board.h      PLACEHOLDER reference board
  boards/kwb1n/board.h     PLACEHOLDER derived board: NOR only, two trial starts
  tools/bl1img.py          packs, lists and checks BL1 images
  tools/imgargs.in         the arguments of "pack" as macro names; preprocessed with chip.h and board.h (3.3)
  tools/check_size.py, budget.txt, check_insn.py, check_names.py, check_alone.py   as described in 6.3, 6.4
  tests/host/              test_image.c, test_trial.c, test_powercut.c, test_emmc.c, test_nor.c, test_info.c, test_return.c,
                           test_stream.c; bus.c,
                           model_emmc.c, model_dw.c, model_sdhci.c, model_nor.c, model_uart.c, model_wdt.c, mkimg.c, vectors.h
  tests/m0sim/             this project's own Cortex-M0 instruction simulator (Python)
  tests/sim/               runs bl1.elf: test_start.py, devices.py, stub.py (writes an information block; not a boot loader)
  tests/tools/             test_bl1img.py: the packing script against the contract's vectors
```

`tests/m0sim/` starts as a copy made once, by hand, of the simulator in the repository and belongs to kw-bl1 from then on.

## 3 Interfaces

### 3.1 `src/bl1.h` (complete)

```c
#ifndef BL1_H
#define BL1_H
#include <stddef.h>
#include <stdint.h>
#include <chip.h>                       /* numbers of the chip; the include path decides which one (5.3) */
#include <board.h>
#include <hooks.h>                      /* hook functions of the chip, C only (3.2) */
#include "layout.h"                     /* KW_BL1_BASE */

/* Boot contract 1.0: this project's own copy of the numbers. */
#define KW_IMG_MAGIC     0x474D494Bu
#define KW_IMG_TYPE_BL1  1u
#define KW_IMG_TYPE_FW   2u
#define KW_SLOT_BL1      0x10000u
#define KW_SLOT_FW       0x70000u
#define KW_K_CONFIRM     0x4B4F4B4Fu
#define KW_K_TRIAL       0x4C495254u
#define KW_K_TRIED       0x44495254u
#define KW_JUMP_MAGIC    0x4342574Bu
#define KW_REQ_MAGIC     0x3151524Bu
#define KW_REQ_RECOVERY  0x10u
#define KW_REQ_FW_BITS   0xFFFF0000u    /* owned by the firmware: no loader changes them (contract 5.3) */
#define KW_REQ_ROUNDS    10u            /* rounds on the stream alone after a recovery request (contract 5.3) */
#define KW_INFO_F_RECOVERY 0x02u
#define KW_INFO_F_WDT    0x04u
#define KW_INFO_F_FW_SIG 0x10u
#define KW_INFO_F_CLK    0x20u
enum { KW_RJ_NONE, KW_RJ_BOOTED, KW_RJ_USABLE, KW_RJ_READ_HDR = 0x10, KW_RJ_MAGIC, KW_RJ_HDR_VERSION, KW_RJ_HDR_CRC,
       KW_RJ_TYPE, KW_RJ_FLAGS, KW_RJ_CPU, KW_RJ_IDENT, KW_RJ_RANGE, KW_RJ_MIN_ROM, KW_RJ_MIN_BL1, KW_RJ_ROLLBACK,
       KW_RJ_READ_PAYLOAD = 0x20, KW_RJ_PAYLOAD_CRC, KW_RJ_SIGNATURE };
enum { KW_MEDIUM_EMMC_BOOT = 1, KW_MEDIUM_EMMC_USER, KW_MEDIUM_NOR, KW_MEDIUM_STREAM };

struct kw_img_id { uint16_t chip, board; };
struct kw_img_hdr {
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t payload_size, load_addr, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp, payload_crc;
    struct kw_img_id ids[8];
    uint32_t reserved[11];
    uint32_t hdr_crc;
};
_Static_assert(sizeof(struct kw_img_hdr) == 128 && offsetof(struct kw_img_hdr, hdr_crc) == 124, "image header");

struct kw_share {
    volatile uint32_t vectors;
    uint32_t version, rom;
    uint8_t  medium, reset, cores, flags;
    uint8_t  bl1_slot, bl1_how, fw_slot, fw_how;
    uint8_t  reject[4];
    uint32_t bl1_version, clk_hz, crc;
    uint32_t req_magic, req_cmd, req_check;
};
_Static_assert(sizeof(struct kw_share) == 48 && offsetof(struct kw_share, crc) == 32, "share block");

#ifdef KW_HOST_TEST                     /* tests/host/bus.c: registers go to the models, RAM to host arrays */
uint32_t host_rd(uint32_t addr, uint32_t size);
void     host_wr(uint32_t addr, uint32_t size, uint32_t val);
void    *host_ram(uint32_t addr);
void     host_fail_signal(void);        /* counts the rounds of bl1_main(); leaves it by longjmp at the test's limit */
void     host_reset(void) __attribute__((noreturn));    /* records the reset request, leaves by longjmp */
#define rd32(a)    host_rd((a), 4)
#define rd16(a)    host_rd((a), 2)
#define rd8(a)     host_rd((a), 1)
#define wr32(a, v) host_wr((a), 4, (v))
#define wr16(a, v) host_wr((a), 2, (v))
#define wr8(a, v)  host_wr((a), 1, (v))
#define ram_ptr(a) host_ram(a)
#undef  board_fail_signal
#define board_fail_signal() host_fail_signal()
#undef  chip_reset
#define chip_reset()        host_reset()
#else
#define rd32(a)    (*(volatile uint32_t *)(a))
#define rd16(a)    (*(volatile uint16_t *)(a))
#define rd8(a)     (*(volatile uint8_t *)(a))
#define wr32(a, v) ((void)(*(volatile uint32_t *)(a) = (v)))
#define wr16(a, v) ((void)(*(volatile uint16_t *)(a) = (uint16_t)(v)))
#define wr8(a, v)  ((void)(*(volatile uint8_t *)(a) = (uint8_t)(v)))
#define ram_ptr(a) ((void *)(a))
#endif
#define SHARE bl1_share

/* Bounds are counted polls: one millisecond = the polls the fastest poll loop can make at the highest clock
 * BL1 runs with, so a bound never ends before its nominal time (4.11). */
#define KW_POLLS_PER_MS ((KW_CHIP_CLOCK_HZ / 1000u + KW_CHIP_POLL_CYCLES - 1u) / KW_CHIP_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_CHIP_CLOCK_HZ / 1000u + KW_CHIP_LOOP_CYCLES - 1u) / KW_CHIP_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)

/* Hooks of chip and board (3.2). hooks.h or board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults. A hook that is not named here does not exist. */
#ifndef chip_fixups
#define chip_fixups(rom)       ((void)(rom))
#endif
#ifndef chip_clock_init
#define chip_clock_init()      0u
#endif
#ifndef chip_wdt_kick
#define chip_wdt_kick()        ((void)0)
#endif
#ifndef chip_wdt_arm
#define chip_wdt_arm(s)        ((void)(s), 0)
#endif
#ifndef chip_emmc_clock_on
#define chip_emmc_clock_on()   ((void)0)
#endif
#ifndef chip_emmc_glue
#define chip_emmc_glue()       ((void)0)
#endif
#ifndef chip_reset
#ifdef __riscv
#error "a RISC-V chip names its reset request: chip_reset() in hooks.h"
#endif
#define chip_reset()           wr32(0xE000ED0Cu, 0x05FA0004u)  /* Cortex-M: AIRCR = VECTKEY | SYSRESETREQ */
#endif
#ifndef board_id
#define board_id()             KW_BOARD_ID
#endif
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
#ifdef bl1_floor
#define KW_BL1_HAS_FLOOR 1
#else
#define KW_BL1_HAS_FLOOR 0
#endif
#ifdef bl1_sig_check
#define KW_BL1_HAS_SIG 1
#else
#define KW_BL1_HAS_SIG 0
#define bl1_sig_check(h, payload, sig) 0
#endif
#if KW_BL1_SIG_REQUIRED && !KW_BL1_HAS_SIG
#error "KW_BL1_SIG_REQUIRED needs a bl1_sig_check() named in hooks.h or board.h"
#endif

/* Everything below runs on the core that the ROM started, in Thread mode with interrupts masked, on BL1's
 * own stack. Results: 0 = done, -1 = failed, unless stated. */

uint32_t bl1_crc32(const void *p, uint32_t len);    /* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; serves the watchdog every 4 KiB */
void bl1_delay_ms(uint32_t ms);                     /* at least ms milliseconds at the clock BL1 has set; serves the watchdog once per ms */
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* bl1_lib.c; the compiler may call it too */
#endif
/* Examines nslots (1 or 2) slots from slot0 for a firmware image, gives each its class (contract 4.1, with
 * the trial and tried words), records the start of a trial, loads and starts the first image that passes.
 * Writes the reject codes of slots 3 and 4. Returns only when nothing was started: the last reject code. */
uint32_t bl1_boot_pair(uint32_t slot0, uint32_t nslots);
/* Leaves BL1: vector base back to the ROM, barriers, MSP = word 0 and pc = word 1 of the table at `table`,
 * r0 = shared block, r1 = 0x4342574B. */
void bl1_jump(uint32_t table) __attribute__((noreturn));
/* From the entry code: share = r0 and magic = r1 as the ROM passed them. */
void bl1_main(uint32_t share, uint32_t magic) __attribute__((noreturn));
/* Every exception inside BL1, and every planned return to the ROM: failure signal, reset request. */
void bl1_fault(void) __attribute__((noreturn));
extern struct kw_share *bl1_share;      /* the shared block, or a private stand-in when the block is of a later contract */
extern uint32_t bl1_rom;                /* version of the ROM that started this BL1 (information block), 0 = unknown */
extern uint32_t bl1_chip;               /* chip id this image runs on: from the information block, else of the build */
extern uint32_t bl1_wdt;                /* watchdog seconds for a trial start: request, else KW_BL1_TRIAL_WDT_S; 0 = none */
extern uint8_t bl1_blk[512];            /* the one block buffer: a header block, then a state block */

/* Medium layer (bl1_dev.c). */
extern uint8_t dev_medium;              /* the medium opened last (KW_MEDIUM_*) */
int  dev_open(uint32_t medium);         /* KW_MEDIUM_*: start it from reset, whatever the ROM left; -1 absent or not built in */
int  dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);  /* n blocks from block blk of slot 3 / 4 (0 = stream) */
/* Stores the changed state block held in bl1_blk: eMMC writes the whole block 1 of the slot, NOR programs
 * the 4 bytes at offset off of it (bits only clear). The caller reads back. */
int  dev_mark(uint32_t slot, uint32_t off);
void dev_close(void);                   /* before the jump: eMMC CMD0; stream: sends 'K' */

/* eMMC device (emmc_card.c). area = 0 user area, 1 or 2 boot area; selected when it changes (CMD6 + CMD13). */
int  emmc_init(void);                   /* host reset, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock */
int  emmc_read(uint32_t area, uint32_t lba, uint8_t *dst);          /* one block; after any error once more from a new emmc_init() */
/* One block: CMD23 (reliable) + CMD25, or CMD24; then CMD13. Never repeated; after an error the device is
 * started again from reset, because a refused block can leave it in the receive state. */
int  emmc_write(uint32_t area, uint32_t lba, const uint8_t *src);
void emmc_done(void);                   /* CMD0 */

/* eMMC host (emmc_dw.c or emmc_sdhci.c). cmd = an HC_CMD* word of that host's header. */
int  host_init(void);                   /* never waits for DAT0 */
int  host_clock(uint32_t div);
int  host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp);
int  host_read512(uint8_t *dst);        /* data phase of HC_CMD17 */
int  host_write512(const uint8_t *src); /* data phase of HC_CMD24 / HC_CMD25, waits for the end of programming */

/* SPI NOR (nor.c) on the SPI controller of this chip (PLACEHOLDER IP, ph_spi.c). */
int  nor_init(void);                    /* 0xAB, 0x66, 0x99, then up to 500 ms for "not busy" */
void nor_read(uint32_t off, uint8_t *dst, uint32_t len);
int  nor_program(uint32_t off, const uint8_t *src, uint32_t len);   /* 0x06, 0x02 inside one 256-byte page, waits up to 20 ms */
void spi_init(void);
void spi_cs(uint32_t on);
uint32_t spi_xfer(uint32_t tx);

/* Own recovery stream (stream.c, only with KW_BL1_STREAM) on the UART (PLACEHOLDER IP, ph_uart.c). */
void uart_init(void);
void uart_putc(uint32_t c);
int  uart_getc(uint32_t ms);            /* 0..255, or -1 after at least ms milliseconds; serves the watchdog */
void stream_open(void);                 /* UART on */
int  stream_read(uint32_t blk, uint8_t *dst);   /* block blk, asked for with '?' */
#endif
```

### 3.2 Chip and board hooks

`bl1.h` declares no hook function and defines every default behind `#ifndef`. A chip that implements a hook declares its function in
`chips/<chip>/hooks.h` (C only), names it there by a macro of the hook's name and defines it in a source of the chip; a board does the
same in `board.h`. A hook that is not named does not exist in the build, and a named one cannot be dropped silently: the first form
printed unconditional empty macros after the include of `chip.h`, with which the work-around table, clock set-up, watchdog service
and signature check would never have been called. Sources include `<chip.h>`, `<board.h>`, `<hooks.h>`, never in quotes (5.3).

```c
/* chips/<chip>/hooks.h names what the chip implements, e.g. #define chip_clock_init() kwc1_clock_init() */
void     chip_fixups(uint32_t rom); /* first call of bl1_main: every work-around whose ROM-version range holds
                                       rom (0 = unknown ROM: entries with first == 0 only). Default: none */
uint32_t chip_clock_init(void);     /* PLL and dividers; returns the CPU clock in Hz, 0 = unchanged. Bounded
                                       wait for lock; on failure the reset clock stays and 0 is returned */
void     chip_wdt_kick(void);       /* serves a running watchdog; called from every loop that can wait */
int      chip_wdt_arm(uint32_t s);  /* s = 1..255: starts the watchdog with about s seconds if the chip has one;
                                       s = 0: starts nothing. Returns 1 if a watchdog runs after the call (flag 2) */
void     chip_reset(void);          /* asks for a system reset. Default on Cortex-M: AIRCR = 0x05FA0004; a RISC-V
                                       chip must name its own (build error otherwise) */
void     chip_emmc_clock_on(void);  /* clock and block reset of the eMMC host; DW MSHC: the drive-clock phase */
void     chip_emmc_glue(void);      /* DWC_mshc: vendor area and card detect (0x28 = 0xC0 where the SoC does not
                                       tie the input) [A]; PLACEHOLDER, empty */
uint32_t bl1_floor(void);           /* anti-rollback floor for firmware images; naming it builds the check */
int      bl1_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
                                    /* 0 = accept; h = the header as it was checked; sizes h->payload_size and
                                       h->sig_size. Naming it builds the call */
/* boards/<board>/board.h */
#define KW_BL1_VERSION      1       /* = the version field of this BL1's image header */
#define KW_BOARD_ID         0x0001  /* board id for the identity check of firmware images; 0 = every board */
uint32_t board_id(void);            /* default: KW_BOARD_ID; a board with a strap may name a function */
uint32_t board_medium(void);        /* storage medium when the information block names none (1, 2 or 3). Required */
void     board_fail_signal(void);   /* nothing could be started / exception: LED, pin. Default: empty */
```

### 3.3 Build, tools, packing

```
cmake --preset m0-dw && cmake --build --preset m0-dw    # bl1.elf, bl1.bin, bl1.img, map, listing + all checks
ctest --preset m0-dw                                    # bl1.elf on tests/m0sim
cmake --preset host && cmake --build --preset host && ctest --preset host
cmake -S . -B build/x -G "Unix Makefiles" -DKW_CHIP=kwc1s -DKW_BOARD=kwb1n -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake

python3 tools/bl1img.py pack bl1.elf -o bl1.img [@ARGFILE] --version N --cpu 0x01 --id CHIP:BOARD [--id C:B ...]
        --code-ram BASE:SIZE --loader-size N [--data-ram BASE:SIZE] [--min-rom N] [--rollback N] [--stamp N]
        [--state new|confirmed] [--sig FILE]
python3 tools/bl1img.py info bl1.img                    # every header field, CRCs recomputed, state words decoded
python3 tools/bl1img.py verify bl1.img --chip ID [--board ID] [--rom N]   # the ROM's checks of contract 2.3; prints the code
python3 tools/check_size.py bl1.map --limit 16384 --budget tools/budget.txt
python3 tools/check_insn.py bl1.elf --arch v6m|v7m|rv32
python3 tools/check_names.py ; python3 tools/check_alone.py [--build PRESET]
```

`pack` takes an ELF file (or `--raw bl1.bin --load ADDR`): payload = the loadable segments that have file content (`p_filesz` > 0),
from the lowest address to the highest end `p_paddr + p_filesz`, gaps filled with 0. Segments without file content (`.bss`, the
stack in data RAM) are no part of the image; counting them made the first form refuse every ELF file. `load_addr` = lowest address;
`entry` = value of the symbol `bl1_vectors` (Cortex-M) or `bl1_reset` (RISC-V). It refuses: a machine type that does not fit `--cpu`;
a payload outside [code RAM end - loader size, code RAM end) or above 61,440 bytes; `load_addr` + RND(payload) + RND(signature)
beyond the end of code RAM (what the ROM checks, contract 0x18); an entry that is not a multiple of 4, or (Cortex-M) whose word 1 has
bit 0 clear or points outside the payload, or whose word 0 lies outside `--data-ram`; a `hdr_crc` that makes a state value 0 or
0xFFFFFFFF (then it increments `stamp` and says so). Output: the image file of contract 2.1 (header block, state block of 0xFF or
with the confirm word, 0xFF up to 0x1000, payload padded to 512, signature block). The same file goes into slot 1 and slot 2.

The numbers of an image come from the headers of chip and board, never from a second list: CMake runs the compiler's preprocessor
(`-E -P`, include path of the chain) over `tools/imgargs.in`, which holds the arguments as macro names (`--version KW_BL1_VERSION
--cpu KW_CHIP_CPU_KIND --id KW_CHIP_ID:KW_BOARD_ID --code-ram KW_CHIP_CODE_BASE:KW_CHIP_CODE_SIZE --loader-size KW_CHIP_LOADER_SIZE
--data-ram KW_CHIP_DATA_BASE:KW_CHIP_DATA_SIZE`), and passes the result as `@ARGFILE`. `KW_BL1_BASE` is defined once, in
`src/layout.h`, for `bl1.h` and the linker script.

Flags, fixed in `CMakeLists.txt`: `-std=c11 -Os -ffreestanding -ffunction-sections -fdata-sections -fno-tree-loop-distribute-patterns
-fno-common -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes`, `-nostdlib -Wl,--gc-sections`, no library.

## 4 Algorithms

The code below is the content of the files. It was compiled for Cortex-M0 and M3 with the flags of 3.3 [S] and ran on the host
models of the second check (eMMC with both hosts, NOR, power cuts): selection against a reference in 864 cases for 1, 2 and 4 trial
starts, power cut at every point of the mark, failed marks, lost commands, the information block cases [S]. It has not run as
machine code yet (6.2). Files that are not printed (`emmc_dw.h`, `emmc_sdhci.h`, `bl1_lib.c`, `stream.c`, `ph_spi.c`, `ph_uart.c`,
`layout.h`, `bl1.ld`) are described and exist in the sketch.

### 4.1 Entry and jump: `src/arm/start.S`

```asm
/* kw-bl1, Cortex-M: vector table, entry, jump. ARMv6-M instructions only, used on every Cortex-M. */
#include <chip.h>
    .syntax unified
    .thumb

    .section .vectors, "a", %progbits
    .global bl1_vectors
bl1_vectors:
    .word __stack_top
    .word bl1_reset
    .rept 14                            @ BL1 enables no interrupt: only NMI and faults can arrive
    .word bl1_fault
    .endr

    .section .text.bl1_reset, "ax", %progbits
    .global bl1_reset
    .thumb_func
bl1_reset:                              @ from the ROM: r0 = shared block, r1 = magic, MSP = word 0, interrupts masked
    cpsid i
    ldr   r2, =bl1_vectors
#if KW_CHIP_VECTOR_RELAY
    ldr   r3, =KW_CHIP_DATA_BASE
    str   r2, [r3, #0]                  @ relay word: exceptions come to this table
#else
    ldr   r3, =0xE000ED08
    ldr   r4, [r3, #0]                  @ VTOR of the ROM, put back before the jump
    str   r2, [r3, #0]
#endif
    ldr   r2, =__bss_start
    ldr   r3, =__bss_end
    movs  r5, #0
1:  cmp   r2, r3
    bhs   2f
    stmia r2!, {r5}
    b     1b
2:
#if !KW_CHIP_VECTOR_RELAY
    ldr   r2, =bl1_rom_vtor
    str   r4, [r2, #0]
#endif
    bl    bl1_main
    b     .

    .global bl1_jump
    .thumb_func
bl1_jump:                               @ r0 = address of the firmware's vector table
#if KW_CHIP_VECTOR_RELAY
    movs  r2, #0
    ldr   r3, =KW_CHIP_DATA_BASE
    str   r2, [r3, #0]                  @ exceptions go to the ROM again until the firmware takes them
#else
    ldr   r2, =bl1_rom_vtor
    ldr   r2, [r2, #0]
    ldr   r3, =0xE000ED08
    str   r2, [r3, #0]
#endif
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_CHIP_DATA_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg
#if !KW_CHIP_VECTOR_RELAY
    .bss
    .global bl1_rom_vtor
bl1_rom_vtor: .word 0
#endif
```

The ROM has set MSP from word 0 (end of data RAM) and passes r0 = shared block, r1 = 0x4342574B. Only NMI and faults can reach
`bl1_vectors`; on a CPU without VTOR the ROM's relay indexes it with the exception number, which stays below 16 because no interrupt
is ever enabled. `bl1_jump` gives the vector base back to the ROM before the firmware runs (contract 7).

`src/riscv/start.S` (DRAFT: written without an assembler, never run; to be compiled and reviewed before use):

```asm
/* kw-bl1, RV32, machine mode: entry, jump, trap table. From the ROM: a0 = shared block, a1 = magic, mie = 0, sp undefined. */
#include <chip.h>
            .section .text.bl1_reset, "ax"
            .balign 4                       # contract 2.2: the entry is a multiple of 4
            .global bl1_reset
bl1_reset:  la    sp, __stack_top
            csrr  s0, mtvec                 # the trap vector of the ROM
            la    t0, bl1_trap
            csrw  mtvec, t0                 # traps inside BL1 end in bl1_fault
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          la    t0, bl1_rom_mtvec
            sw    s0, 0(t0)
            call  bl1_main                  # a0, a1 still as the ROM passed them
            .global bl1_jump
bl1_jump:   la    t0, bl1_rom_mtvec         # a0 = entry of the firmware
            lw    t0, 0(t0)
            csrw  mtvec, t0                 # the vector base is the ROM's again (contract 7)
            mv    t1, a0
            fence rw, rw
            fence.i
            li    a0, KW_CHIP_DATA_BASE
            li    a1, 0x4342574B
            jr    t1
            .balign 256                     # mtvec: MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes [V]
            .option push
            .option norvc
bl1_trap:   .rept 32                        # entry 0 for direct mode, all of them for a core that is always vectored
            j     bl1_fault
            .endr
            .option pop
            .bss
bl1_rom_mtvec: .word 0
```

On RISC-V the image's `entry` is `bl1_reset`, and `bl1_fault()` resets through the chip's `chip_reset()` (no Arm register). A chip
whose `mtvec` is fixed to the ROM writes the relay word instead, as the Cortex-M0 code does.

### 4.2 Main flow: `src/bl1_main.c`

```c
#include "bl1.h"

struct kw_share *bl1_share;
uint32_t bl1_rom, bl1_chip, bl1_wdt;
static struct kw_share foreign;         /* stands in for a block of a later contract, which BL1 must not change */

void bl1_main(uint32_t share, uint32_t magic)
{
    struct kw_share *s = ram_ptr(KW_CHIP_DATA_BASE);
    uint32_t *w = &s->version, i, hz, m, rec, n = KW_BL1_ROUNDS;

    if (share == KW_CHIP_DATA_BASE && magic == KW_JUMP_MAGIC && s->version != 1) {
        s = &foreign;                   /* a ROM of a later contract ran: its block stays as it is (contract 8) */
    } else if (share != KW_CHIP_DATA_BASE || magic != KW_JUMP_MAGIC || s->crc != bl1_crc32(w, 28)) {
        for (i = 0; i < 8; i++)         /* no ROM of this contract ran (debugger, test): say what is known */
            w[i] = 0;
        s->version = 1;
        s->cores = 1;                   /* nobody vouches for parked cores */
    }
    bl1_share = s;
    bl1_rom = s->rom & 0xFFFFu;
    bl1_chip = s->rom >> 16 ? s->rom >> 16 : KW_CHIP_ID;
    chip_fixups(bl1_rom);               /* work-arounds, chosen by the ROM version */
    hz = chip_clock_init();             /* PLL: the new CPU clock in Hz, 0 = unchanged */
    if (hz) {
        s->clk_hz = hz;
        s->flags |= KW_INFO_F_CLK;
    }
    bl1_wdt = KW_BL1_TRIAL_WDT_S;
    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd) {
        if (s->req_cmd & 0xFF00u)
            bl1_wdt = (s->req_cmd >> 8) & 0xFFu;    /* the seconds the updater asked for (contract 5.3) */
        s->req_cmd &= ~0xFF00u;                     /* they act in this start only */
        s->req_check = ~s->req_cmd;
    }
    m = s->medium;
    if (m - 1u > 2u)
        m = board_medium();             /* BL1 came by stream, or the block is new */
    rec = KW_BL1_STREAM && (s->flags & KW_INFO_F_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (rec)
        s->flags &= (uint8_t)~KW_INFO_F_RECOVERY;   /* served here; a BL1 without stream passes the flag on */
    for (;;) {
        if (!rec && !dev_open(m)) {
            bl1_boot_pair(3, 2);
            dev_close();
        }
        if (KW_BL1_STREAM && !dev_open(KW_MEDIUM_STREAM)) {
            i = bl1_boot_pair(0, 1);
            uart_putc('E');
            uart_putc(i);
        }
        if (s->bl1_how == 2u)           /* on trial and nothing to start: back to the confirmed BL1 (contract 4.3) */
            bl1_fault();
        if (rec) {
            rec--;
        } else if (!KW_BL1_STREAM && !--n) {        /* nothing to start, no stream here: the ROM's recovery (contract 4.1) */
            s->req_cmd = (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd ? s->req_cmd & KW_REQ_FW_BITS : 0u) |
                         KW_REQ_RECOVERY;       /* R4, or R5 over the bits of the firmware (contract 5.3) */
            s->req_magic = KW_REQ_MAGIC;
            s->req_check = ~s->req_cmd;
            bl1_fault();
        }
        board_fail_signal();
    }
}

void bl1_fault(void)
{
    board_fail_signal();
    chip_reset();
    for (;;)
        ;
}
```

Order: information block checked (kept, replaced by a private stand-in, or built anew: B13); work-arounds for this ROM; clock; the
watchdog seconds taken from the request and cleared there; then rounds: the medium the ROM used (or the board's), the optional
stream. After a round that started nothing:

- a BL1 on trial (`bl1_how` = 2) asks for a system reset at once (B9);
- a BL1 with its own stream that serves a passed-on recovery flag stays on the stream alone for `KW_REQ_ROUNDS` = 10 rounds, then
  tries storage again in every round;
- a BL1 without stream writes the request "recovery" after `KW_BL1_ROUNDS` = 3 rounds and asks for a system reset (B11); the ROM then
  offers its stream for 10 rounds and comes back to storage, so the device alternates between both until one of them delivers.

`bl1_fault()` is also the planned way back to the ROM; it resets through `chip_reset()`. Checked on the host model [S]: a BL1 on trial
built for another board than both firmware images resets after one round and leaves the request alone; a confirmed BL1 with nothing
to start resets after three rounds with the recovery request: R4, or R5 when the firmware's bits were set.

### 4.3 Image, trial, start: `src/bl1_image.c`

```c
#include "bl1.h"

uint8_t bl1_blk[512] __attribute__((aligned(4)));

struct cand {
    struct kw_img_hdr h;                /* the header as it was checked: no field is read from the medium twice */
    uint8_t conf, rank, mark;           /* rank: 0 unusable, 1 unconfirmed, 2 confirmed, 3 on trial; mark: next tried word */
};

#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

static void set_rej(uint32_t slot, uint32_t code)
{
    if (slot - 3u < 2u)
        SHARE->reject[slot - 1u] = (uint8_t)code;
}

static uint32_t hdr_check(const struct kw_img_hdr *h)
{
    uint32_t i, max = KW_SLOT_FW - 4096u, total;

    if (h->magic != KW_IMG_MAGIC)
        return KW_RJ_MAGIC;
    if (h->hdr_version != 1)
        return KW_RJ_HDR_VERSION;
    if (bl1_crc32(h, 124) != h->hdr_crc)
        return KW_RJ_HDR_CRC;
    if (h->type != KW_IMG_TYPE_FW)
        return KW_RJ_TYPE;
    if (h->flags_req)
        return KW_RJ_FLAGS;
    if (h->cpu > 31 || !((KW_CHIP_CPU_ACCEPT >> h->cpu) & 1u))
        return KW_RJ_CPU;
    for (i = 0; ; i++) {
        if (i >= h->n_ids || i >= 8)
            return KW_RJ_IDENT;
        if (h->ids[i].chip == bl1_chip &&
            (!h->ids[i].board || !board_id() || h->ids[i].board == board_id()))
            break;
    }
    if (h->payload_size - 8u > max - 8u || h->sig_size > 4096u)
        return KW_RJ_RANGE;
    total = RND(h->payload_size) + RND(h->sig_size);
    if (total > max || (h->load_addr & 3u) || h->load_addr - KW_CHIP_CODE_BASE > KW_BL1_BASE - KW_CHIP_CODE_BASE ||
        total > KW_BL1_BASE - h->load_addr ||
        (h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    if (bl1_rom && h->min_rom > bl1_rom)
        return KW_RJ_MIN_ROM;
    if (h->min_bl1 > KW_BL1_VERSION)
        return KW_RJ_MIN_BL1;
#if KW_BL1_HAS_FLOOR
    if (h->rollback < bl1_floor())
        return KW_RJ_ROLLBACK;
#endif
    return 0;
}

static uint32_t examine(uint32_t slot, struct cand *c)
{
    const uint32_t *w = (const void *)bl1_blk;
    uint32_t r, n, hcrc;

    c->rank = 0;
    if (dev_read(slot, 0, 1, bl1_blk))
        return KW_RJ_READ_HDR;
    memcpy(&c->h, bl1_blk, sizeof(c->h));
    r = hdr_check(&c->h);
    if (r)
        return r;
    hcrc = c->h.hdr_crc;
    if (dev_read(slot, 1, 1, bl1_blk))
        return KW_RJ_READ_HDR;
    c->conf = w[0] == (hcrc ^ KW_K_CONFIRM);
    c->rank = (uint8_t)(c->conf ? 2 : 1);
    if (slot && !c->conf && w[4] == (hcrc ^ KW_K_TRIAL)) {         /* the state words lie 16 bytes apart (contract 2.5) */
        for (n = 0; n < 4 && w[8 + 4 * n] == (hcrc ^ KW_K_TRIED); n++)
            ;
        if (n < KW_BL1_TRIALS) {
            c->rank = 3;
            c->mark = (uint8_t)n;
        }
    }
    return KW_RJ_USABLE;
}

/* Records the start of a trial BEFORE the image is loaded: whatever happens next, this start is counted. */
static int mark(uint32_t slot, const struct cand *c)
{
    uint32_t *w = (void *)bl1_blk, v = c->h.hdr_crc ^ KW_K_TRIED, off = 32u + 16u * c->mark;

    if (dev_read(slot, 1, 1, bl1_blk))
        return -1;
    w[off / 4] = v;
    if (dev_mark(slot, off) || dev_read(slot, 1, 1, bl1_blk) || w[off / 4] != v)
        return -1;
    return 0;
}

static uint32_t load(uint32_t slot, const struct cand *c)
{
    const struct kw_img_hdr *h = &c->h;
    uint8_t *p = ram_ptr(h->load_addr);

    if (dev_read(slot, 8, (RND(h->payload_size) + RND(h->sig_size)) >> 9, p))
        return KW_RJ_READ_PAYLOAD;
    if (bl1_crc32(p, h->payload_size) != h->payload_crc)
        return KW_RJ_PAYLOAD_CRC;
    if (KW_BL1_SIG_REQUIRED && !h->sig_size)
        return KW_RJ_SIGNATURE;
    if (bl1_sig_check(h, p, p + RND(h->payload_size)))  /* the checked header, the payload, the signature block in RAM */
        return KW_RJ_SIGNATURE;
    return 0;
}

static void start(uint32_t slot, const struct cand *c) __attribute__((noreturn));
static void start(uint32_t slot, const struct cand *c)
{
    struct kw_share *s = SHARE;
    uint32_t how = !slot ? 4u : c->conf ? 1u : c->rank == 3 ? 2u : 3u;

    set_rej(slot, KW_RJ_BOOTED);
    dev_close();
    if (slot)
        s->medium = dev_medium;         /* the medium of the firmware slot, wherever BL1 itself came from (contract 5.2) */
    s->fw_slot = (uint8_t)slot;
    s->fw_how = (uint8_t)how;
    if (chip_wdt_arm(how == 2u ? bl1_wdt : 0u))         /* starts one for a trial with seconds; 1 = a watchdog runs */
        s->flags |= KW_INFO_F_WDT;
    if (KW_BL1_HAS_SIG && c->h.sig_size)                /* a real hook accepted a signature block */
        s->flags |= KW_INFO_F_FW_SIG;
    s->crc = bl1_crc32(&s->version, 28);
    bl1_jump(c->h.entry);
}

uint32_t bl1_boot_pair(uint32_t slot0, uint32_t nslots)
{
    struct cand c[2];
    uint32_t i, k, r = 0, first;

    c[0].h.version = 0;
    c[1].h.version = 0;
    c[1].rank = 0;
    for (i = 0; i < nslots; i++) {
        r = examine(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
    }
again:
    first = c[1].rank > c[0].rank || (c[1].rank == c[0].rank && c[1].h.version > c[0].h.version);
    for (k = 0; k < 2; k++) {
        i = first ^ k;
        if (!c[i].rank)
            continue;
        if (c[i].rank == 3 && mark(slot0 + i, &c[i])) {
            c[i].rank = 1;              /* the start cannot be recorded: no trial, the slot counts as unconfirmed */
            goto again;
        }
        r = load(slot0 + i, &c[i]);
        if (!r)
            start(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
        c[i].rank = 0;
    }
    return r;
}
```

- `hdr_check()` is contract 2.3 in order, with BL1's terms: type firmware only; identity with the chip id of the information block
  and the board id of `board_id()`, where 0 on either side accepts every board; window = code RAM below `KW_BL1_BASE`, written so
  that it also compiles for a code RAM at address 0; `min_rom` against the ROM version of the information block (skipped when
  unknown); `min_bl1` against `KW_BL1_VERSION`. `entry` is a multiple of 4 on every CPU.
- `examine()` copies the 128 header bytes into the candidate and checks the copy; every later use and the signature hook read that
  copy.
- Class: confirm word -> rank 2. Else trial word set and fewer than `KW_BL1_TRIALS` tried words set (counted from tried[0], they are
  set in order) -> rank 3 and `mark` = index of the next one. Else rank 1. The words lie 16 bytes apart: confirm at 0, trial at 16,
  tried[n] at 32 + 16 n of the state block (contract 2.5, example E9). The stream (slot 0) has no trial.
- `mark()` runs when a rank-3 slot is about to be loaded: read block 1 again, set tried[mark], store it (`dev_mark`), read back,
  compare. Only then `load()`. If it fails the slot becomes rank 1 and the order is formed again (`goto again`: at most twice, a
  slot that failed to load has rank 0); a failed eMMC write has by then started the device again (4.5).
- `start()`: `how` = 1 confirmed, 2 trial, 3 last resort, 4 stream; `medium` = the medium the firmware was loaded from; the watchdog
  is armed only for a trial with seconds and flag 2 is the answer of the hook; flag 4 only for an image with a signature block that
  a real hook accepted. Reject codes of slots 3 and 4 go into the information block.

### 4.4 Medium layer: `src/bl1_dev.c`

```c
#include "bl1.h"

uint8_t dev_medium;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */

int dev_open(uint32_t m)
{
    dev_medium = (uint8_t)m;
    if (KW_BL1_EMMC && m == KW_BL1_EMMC)
        return emmc_init() && emmc_init();          /* identification gets a second try as well */
    if (KW_BL1_NOR && m == KW_MEDIUM_NOR)
        return nor_init();
    if (KW_BL1_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    for (; n; n--, blk++, dst += 512) {
        chip_wdt_kick();
        if (KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && dev_medium == KW_MEDIUM_EMMC_BOOT) {
            if (emmc_read(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + blk, dst))
                return -1;
        } else if (KW_BL1_EMMC == KW_MEDIUM_EMMC_USER && dev_medium == KW_MEDIUM_EMMC_USER) {
            if (emmc_read(0, 2048u + slot_blk[slot] + blk, dst))
                return -1;
        } else if (KW_BL1_NOR && dev_medium == KW_MEDIUM_NOR) {
            nor_read((slot_blk[slot] + blk) << 9, dst, 512);
        } else if (!KW_BL1_STREAM || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

/* Sets one word of the state record of a slot: bl1_blk holds the changed block 1, off is the word's offset. */
int dev_mark(uint32_t slot, uint32_t off)
{
    if (KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && dev_medium == KW_MEDIUM_EMMC_BOOT)
        return emmc_write(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + 1u, bl1_blk);
    if (KW_BL1_EMMC == KW_MEDIUM_EMMC_USER && dev_medium == KW_MEDIUM_EMMC_USER)
        return emmc_write(0, 2048u + slot_blk[slot] + 1u, bl1_blk);
    if (KW_BL1_NOR && dev_medium == KW_MEDIUM_NOR)
        return nor_program(((uint32_t)slot_blk[slot] << 9) + 512u + off, bl1_blk + off, 4);
    return -1;
}

void dev_close(void)
{
    if (KW_BL1_EMMC && dev_medium == KW_BL1_EMMC)
        emmc_done();                    /* CMD0: device idle, user area selected */
    else if (KW_BL1_STREAM && dev_medium == KW_MEDIUM_STREAM)
        uart_putc('K');
}
```

Places are contract section 3 (boot areas: slot 3 in area 1, slot 4 in area 2, both at block 128); the state record is block 1 of
a slot. On NOR `dev_mark` programs only the four bytes of the word. `dev_medium` is what `start()` writes into the information
block. `dev_open()` gives the identification of the eMMC a second try.

### 4.5 eMMC device: `src/emmc_card.c`

Bring-up: host reset without a look at DAT0, card clock <= 400 kHz, `KW_CHIP_EMMC_POWER_MS`; CMD0 with the initial clocks; CMD1
0x40FF8080 every 1 ms until bit 31 (at most 1,000 tries; the first 50 may stay unanswered, CMD0 is then sent again; bit 30 = sector
addressing); CMD2; CMD3 with RCA 1; CMD7; transfer clock. Boot area n: CMD6 0x02B30700, CMD6 0x01B30n00, each checked with CMD13:
(R1 & 0x1F80) = 0x0900. Read: area, then CMD17; after any error once more from the bring-up. Write of one block: area, then CMD23
0x80000001 (reliable write, count 1) and CMD25, or CMD24 when CMD23 is refused; after the data and the busy time CMD13 must show
state tran and no error bit (mask 0xFDF81E00 = 0x0800). A write is never repeated. "Refused" is an answer with an error bit, or no
answer and ILLEGAL_COMMAND in the CMD13 that follows; a CMD23 whose answer is lost or damaged ends the write (no trial in this
start), because a plain write to a device that takes reliable ones could be torn. End: CMD0, sent once more if the host fails.
(Decided after the listing below was printed; `drivers/mmc/mmc_core.c` is right.)

```c
#include "bl1.h"
#include "emmc_host.h"

static uint8_t sector, area_now;

int emmc_init(void)
{
    uint32_t r, n;

    area_now = 0;
    if (host_init())
        return -1;
    bl1_delay_ms(KW_CHIP_EMMC_POWER_MS);                /* >= 74 clocks at 400 kHz; the supply, if BL1 is the first to use it */
    host_cmd(HC_CMD0_INIT, 0, 0);                       /* whatever DAT0 shows: legal in every state */
    for (n = 0; ; n++) {
        if (n == 1000)
            return -1;                                  /* not ready after about 1 s */
        if (!host_cmd(HC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return -1;                              /* silent: no device */
            host_cmd(HC_CMD0_INIT, 0, 0);               /* it may have missed CMD0 while its supply was rising */
        }
        bl1_delay_ms(1);
    }
    sector = (uint8_t)((r >> 30) & 1u);
    if (host_cmd(HC_CMD2, 0, 0) || host_cmd(HC_CMD3, 1u << 16, &r) || host_cmd(HC_CMD7, 1u << 16, &r))
        return -1;
    return host_clock(KW_CHIP_EMMC_DIV_XFER);
}

static int sw(uint32_t arg)
{
    uint32_t r;

    if (host_cmd(HC_CMD6, arg, &r) || host_cmd(HC_CMD13, 1u << 16, &r))
        return -1;
    return (r & 0x1F80u) == 0x0900u ? 0 : -1;           /* tran, READY_FOR_DATA, no SWITCH_ERROR */
}

static int emmc_area(uint32_t area)
{
    if (area == area_now)
        return 0;
    area_now = 0xFF;
    if (sw(0x02B30700u) || (area && sw(0x01B30000u | area << 8)))
        return -1;
    area_now = (uint8_t)area;
    return 0;
}

int emmc_read(uint32_t area, uint32_t lba, uint8_t *dst)
{
    uint32_t r, t;

    for (t = 0; t < 2; t++) {
        if (!(KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area)) &&
            !host_cmd(HC_CMD17, sector ? lba : lba << 9, &r) && !host_read512(dst))
            return 0;
        if (emmc_init())                                /* the one recovery, for every error: again from the controller reset */
            break;
    }
    return -1;
}

void emmc_done(void)
{
    host_cmd(HC_CMD0, 0, 0);
}

int emmc_write(uint32_t area, uint32_t lba, const uint8_t *src)
{
    uint32_t r, cmd = HC_CMD24;

    if (!(KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area))) {
        if (KW_BL1_EMMC_RELIABLE && !host_cmd(HC_CMD23, 0x80000001u, &r))
            cmd = HC_CMD25;                             /* reliable write of one sector: old or new after a power cut */
        if (!host_cmd(cmd, sector ? lba : lba << 9, &r) && !host_write512(src) &&
            !host_cmd(HC_CMD13, 1u << 16, &r) && (r & 0xFDF81E00u) == 0x0800u)
            return 0;                                   /* no error bit, state tran */
    }
    emmc_init();                                        /* a refused block can leave the device in the receive state: */
    return -1;                                          /* start it again; the write is not repeated (no trial then) */
}
```

After a failed write `emmc_write()` runs the bring-up again, whatever the cause. A device that refused the block (write protection,
negative CRC status) may stay in the receive state; there CMD6 is illegal, so the next access to the other boot area would fail and
with it the confirmed slot [V: the standard asks for CMD12 after a negative CRC status; CMD0 and a new identification end every
state and are in BL1 anyway]. With layout 2 `emmc_area()` is not built (saves 180 B [S]).

### 4.6 Host DW MSHC: `src/emmc_dw.h`, `src/emmc_dw.c`

`emmc_dw.h`, command words = index + 0x40 answer + 0x80 long + 0x100 CRC + 0x200 data + 0x400 write + 0x2000 wait for the previous
data: `HC_CMD0_INIT` 0x8000, `HC_CMD0` 0, `HC_CMD1` 0x2041, `HC_CMD2` 0x21C2, `HC_CMD3` 0x2143, `HC_CMD6` 0x2146, `HC_CMD7` 0x2147,
`HC_CMD13` 0x214D, `HC_CMD17` 0x2351, `HC_CMD23` 0x2157, `HC_CMD24` 0x2758, `HC_CMD25` 0x2759. CMD0 carries no wait bit: it is sent
at once. Bits [V]: CTRL 2:0 resets; CMD 13 wait for previous data, 15 send initialisation, 21 update clock only, 29 use hold
register, 31 start; RINTSTS 1 RE, 2 command done, 3 DTO, 6 RCRC, 7 DCRC, 8 RTO, 9 DRTO, 11 FRUN, 12 HLE, 13 SBE, 15 EBE; STATUS 3
FIFO full, 9 data busy, 29:17 FIFO count. FIFO at 0x200 (0x100 before 2.40a: `KW_CHIP_EMMC_FIFO`).

```c
/* kw-bl1: Synopsys DW MSHC (legacy IP), polling, 1 bit, single blocks. */
#include "bl1.h"
#define R(off)    rd32(KW_CHIP_EMMC_BASE + (off))
#define W(off, v) wr32(KW_CHIP_EMMC_BASE + (off), (v))
enum { CTRL = 0x00, PWREN = 0x04, CLKDIV = 0x08, CLKSRC = 0x0C, CLKENA = 0x10, TMOUT = 0x14, CTYPE = 0x18, BLKSIZ = 0x1C,
       BYTCNT = 0x20, INTMASK = 0x24, CMDARG = 0x28, CMD = 0x2C, RESP0 = 0x30, RINTSTS = 0x44, STATUS = 0x48 };
#define CMD_START   0x80000000u
#define CMD_HOLD    0x20000000u
#define CMD_UPD_CLK 0x00200000u
#define CMD_DATA    0x00000200u
#define INT_CD      0x0004u
#define INT_DTO     0x0008u
#define INT_CERR    0x1142u             /* HLE, RTO, RCRC, RE */
#define INT_DERR    0xAA80u             /* EBE, SBE, FRUN, DRTO, DCRC */
#define ST_BUSY     0x0200u

static int wait_clear(uint32_t off, uint32_t mask, uint32_t n)
{
    while (R(off) & mask) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    return 0;
}

static int wait_int(uint32_t mask, uint32_t err)
{
    uint32_t n = TMO(1000), st;

    while (!((st = R(RINTSTS)) & mask)) {
        chip_wdt_kick();
        if ((st & err) || !--n)
            return -1;
    }
    return (st & err) ? -1 : 0;
}

static int upd_clk(void)
{
    W(CMD, CMD_START | CMD_UPD_CLK);                    /* at once: it must be taken while a device holds DAT0 low */
    return wait_clear(CMD, CMD_START, TMO(100));
}

int host_clock(uint32_t div)
{
    W(CLKENA, 0);                                       /* never a wait for "not busy" here: a device that was cut */
    if (upd_clk())                                      /* off inside a block lets DAT0 go only when clocks come */
        return -1;
    W(CLKDIV, div);
    W(CLKSRC, 0);
    if (upd_clk())
        return -1;
    W(CLKENA, 1);
    return upd_clk();
}

int host_init(void)
{
    chip_emmc_clock_on();
    W(PWREN, 1);
    W(CTRL, 7);                        /* controller, FIFO and DMA reset */
    if (wait_clear(CTRL, 7, TMO(100)))
        return -1;
    W(RINTSTS, 0xFFFFFFFFu);
    W(INTMASK, 0);
    W(TMOUT, 0xFFFFFFFFu);
    W(CTYPE, 0);
    W(BLKSIZ, 512);
    W(BYTCNT, 512);
    return host_clock(KW_CHIP_EMMC_DIV_ID);
}

int host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp)
{
    W(RINTSTS, 0xFFFFFFFFu);
    W(CMDARG, arg);
    W(CMD, cmd | CMD_START | CMD_HOLD);
    if (wait_clear(CMD, CMD_START, TMO(100)) || wait_int(INT_CD, 0x1000u) || (R(RINTSTS) & INT_CERR))
        return -1;
    if (resp)
        *resp = R(RESP0);
    if (cmd & CMD_DATA)
        return 0;
    return wait_clear(STATUS, ST_BUSY, TMO(3000));      /* R1b: the IP does not signal the end of busy */
}

int host_read512(uint8_t *dst)
{
    uint32_t *p = (uint32_t *)(void *)dst, left = 128, n = TMO(1000), c;

    while (left) {
        if (R(RINTSTS) & INT_DERR)
            return -1;
        c = (R(STATUS) >> 17) & 0x1FFFu;
        if (!c) {
            chip_wdt_kick();
            if (!--n)
                return -1;
            continue;
        }
        for (; c && left; c--, left--)
            *p++ = R(KW_CHIP_EMMC_FIFO);
    }
    return wait_int(INT_DTO, INT_DERR);
}

int host_write512(const uint8_t *src)
{
    const uint32_t *p = (const uint32_t *)(const void *)src;
    uint32_t left = 128, n = TMO(1000);

    while (left) {
        if (R(RINTSTS) & INT_DERR)
            return -1;
        if (R(STATUS) & 8u) {           /* FIFO full */
            chip_wdt_kick();
            if (!--n)
                return -1;
            continue;
        }
        W(KW_CHIP_EMMC_FIFO, *p++);
        left--;
    }
    if (wait_int(INT_DTO, INT_DERR))
        return -1;
    return wait_clear(STATUS, ST_BUSY, TMO(3000));
}
```

The clock change needs three "update clock" commands (0x80200000: taken at once [V]) that never raise "command done".
`host_clock()` never waits for "not busy": after a reset of the SoC alone the card clock stands, and a device that was cut off while
it programmed or sent a block holds DAT0 until it gets clocks and CMD0; a busy test at this place blocks every later start (found by
the check in the ROM's twin of this code). Busy is waited for after a command that got its answer. The FIFO is served by its fill
count; FIFOTH is not written. Write: DTO comes before the device has finished programming [V], so the busy poll follows. After
CMD23, CMD25 with `BYTCNT` = 512 needs no stop command. Every poll loop serves the watchdog.

### 4.7 Host DWC_mshc (SDHCI registers): `src/emmc_sdhci.h`, `src/emmc_sdhci.c`

`emmc_sdhci.h`, `HC(idx, fl, mode)` = ((idx << 8 | fl) << 16) | mode with fl = answer type (2 = 48 bits, 3 = with busy, 1 = 136) + 0x08
CRC check + 0x10 index check + 0x20 data, mode bit 4 = read, 0x22 = block count + multi-block: `HC_CMD0_INIT` = `HC_CMD0` HC(0, 0, 0),
`HC_CMD1` HC(1, 0x02, 0), `HC_CMD2` HC(2, 0x09, 0), `HC_CMD3`, `HC_CMD7`, `HC_CMD13`, `HC_CMD23` HC(n, 0x1A, 0), `HC_CMD6` HC(6, 0x1B, 0),
`HC_CMD17` HC(17, 0x3A, 0x10), `HC_CMD24` HC(24, 0x3A, 0), `HC_CMD25` HC(25, 0x3A, 0x22).

```c
/* kw-bl1: Synopsys DWC_mshc (SDHCI register set), polling, 1 bit, single blocks. */
#include "bl1.h"
#define B KW_CHIP_EMMC_BASE
enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, POWER = 0x29, CLOCK = 0x2C,
       TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
#define INT_CMD   0x0001u
#define INT_XFER  0x0002u
#define INT_WRDY  0x0010u
#define INT_RRDY  0x0020u
#define INT_ERR   0x8000u

static int wait_int(uint32_t mask, uint32_t ms)
{
    uint32_t n = TMO(ms), st;

    while (!((st = rd32(B + INT_STS)) & (mask | INT_ERR))) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    wr32(B + INT_STS, mask);                          /* W1C: only the bit waited for */
    return (st & INT_ERR) ? -1 : 0;
}

static int reset(uint32_t bits)
{
    uint32_t n = TMO(100);

    wr8(B + SWRST, (uint8_t)bits);
    while (rd8(B + SWRST) & bits) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    return 0;
}

int host_clock(uint32_t div)
{
    uint32_t n = TMO(100);

    wr16(B + CLOCK, 0);
    wr16(B + CLOCK, (uint16_t)((div & 0xFFu) << 8 | (div >> 8) << 6 | 1u));
    while (!(rd16(B + CLOCK) & 2u)) {                  /* internal clock stable */
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    wr16(B + CLOCK, rd16(B + CLOCK) | 4u);              /* card clock on */
    return 0;
}

int host_init(void)
{
    chip_emmc_clock_on();
    if (reset(1))                                       /* all */
        return -1;
    chip_emmc_glue();                                   /* vendor area, card detect: PLACEHOLDER hook */
    wr8(B + TIMEOUT, 0x0E);
    wr8(B + POWER, KW_CHIP_EMMC_PWR);
    wr32(B + INT_STS_EN, 0x007F0033u);                /* nothing latches without it, also when polling */
    wr32(B + INT_SIG_EN, 0);
    return host_clock(KW_CHIP_EMMC_DIV_ID);
}

int host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp)
{
    uint32_t n = TMO(1000), busy = ((cmd >> 16) & 3u) == 3u;

    while (rd32(B + PRESENT) & ((cmd & 0x00200000u) || busy ? 3u : 1u)) {  /* inhibit CMD (and DAT) */
        chip_wdt_kick();
        if (!--n)
            goto fail;
    }
    wr32(B + INT_STS, 0xFFFFFFFFu);
    wr32(B + BLK, 0x00010200u);                       /* 512 bytes, one block */
    wr32(B + ARG, arg);
    wr32(B + XFER_CMD, cmd);                          /* the write of the command byte launches */
    if (wait_int(INT_CMD, 1000))
        goto fail;
    if (resp)
        *resp = rd32(B + RESP);
    if (busy && wait_int(INT_XFER, 3000))               /* transfer complete = end of busy */
        goto fail;
    return 0;
fail:
    reset(6);                                           /* CMD and DAT lines */
    return -1;
}

int host_read512(uint8_t *dst)
{
    uint32_t *p = (uint32_t *)(void *)dst, i;

    if (wait_int(INT_RRDY, 1000))
        goto fail;
    for (i = 0; i < 128; i++)
        *p++ = rd32(B + BUF);
    if (!wait_int(INT_XFER, 1000))
        return 0;
fail:
    reset(6);
    return -1;
}

int host_write512(const uint8_t *src)
{
    const uint32_t *p = (const uint32_t *)(const void *)src;
    uint32_t i;

    if (wait_int(INT_WRDY, 1000))
        goto fail;
    for (i = 0; i < 128; i++)
        wr32(B + BUF, *p++);
    if (!wait_int(INT_XFER, 3000))                      /* after the busy time of the device */
        return 0;
fail:
    reset(6);
    return -1;
}
```

Nothing latches in the status register until the status enables are written; a failed command resets the CMD and DAT lines. On a
write "transfer complete" comes after the busy time of the device [V]. Vendor area, power byte and divider encoding are chip facts
(`chip_emmc_glue()`, `KW_CHIP_EMMC_PWR`, `KW_CHIP_EMMC_DIV_*`), PLACEHOLDERS. Card detect: while the input says "no card" the
controller keeps bus power and card clock off; an SoC that does not tie it for the soldered eMMC forces it in `chip_emmc_glue()`
(0x28 = 0xC0) [A]. PIO on this IP is the first thing to verify on silicon.

### 4.8 SPI NOR: `src/nor.c`

```c
/* kw-bl1: SPI NOR: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read, 0x06 + 0x02 program (state words only). */
#include "bl1.h"

static void op(uint32_t code)
{
    spi_cs(1);
    spi_xfer(code);
    spi_cs(0);
}

static int nor_wait(uint32_t ms)
{
    uint32_t st;

    for (; ms; ms--) {
        bl1_delay_ms(1);
        spi_cs(1);
        spi_xfer(0x05);
        st = spi_xfer(0xFF);
        spi_cs(0);
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no chip (0xFF) or busy for ever */
}

int nor_init(void)
{
    spi_init();
    op(0xAB);                                           /* out of deep power-down, should a firmware have left it there */
    bl1_delay_ms(1);
    op(0x66);
    op(0x99);
    return nor_wait(500);                               /* an erase cut by the reset may still run */
}

void nor_read(uint32_t off, uint8_t *dst, uint32_t len)
{
    spi_cs(1);
    spi_xfer(0x03);
    spi_xfer(off >> 16);
    spi_xfer(off >> 8);
    spi_xfer(off);
    while (len--)
        *dst++ = (uint8_t)spi_xfer(0xFF);
    spi_cs(0);
}

int nor_program(uint32_t off, const uint8_t *src, uint32_t len)     /* inside one 256-byte page */
{
    op(0x06);
    spi_cs(1);
    spi_xfer(0x02);
    spi_xfer(off >> 16);
    spi_xfer(off >> 8);
    spi_xfer(off);
    while (len--)
        spi_xfer(*src++);
    spi_cs(0);
    return nor_wait(20);
}
```

`ph_spi.c` implements `spi_init`, `spi_cs`, `spi_xfer` and `ph_uart.c` `uart_init`, `uart_putc`, `uart_getc` on invented registers
(PLACEHOLDER). 0xAB wakes a part that the firmware left in deep power-down [A: data sheet of the chosen part]. A state word is
programmed once from the erased state, and no other word shares its 16-byte unit (contract 2.5); program and status poll are bounded
by 20 ms.

### 4.9 Library and stream

`bl1_crc32()`: start 0xFFFFFFFF; per byte `c ^= byte; c = tab[c & 15] ^ (c >> 4);` twice; result `~c`; `tab` = the 16 CRC-32 values of
`i << 4` for the reflected polynomial 0xEDB88320 (0, 0x1DB71064, 0x3B6E20C8, ... 0xBDBDF21C); every 4 KiB one `chip_wdt_kick()`.
`bl1_delay_ms()`: per millisecond one `chip_wdt_kick()` and `KW_LOOPS_PER_MS` turns of an empty loop. `memcpy` (byte loop) copies
the header; with `KW_HOST_TEST` the build machine's own is used.

`src/stream.c` (only with `KW_BL1_STREAM`): `stream_open()` = `uart_init()`, position 0. `stream_read(blk, dst)`: fails if `blk` is
behind the position; otherwise, block by block, sends `?` and receives 512 bytes into `dst` (2 s for the first byte of a block, 1 s
for every other, -1 on silence) until the block `blk` has been received; earlier blocks are overwritten by later ones. The sender
sends only when asked (contract 3.3), so no byte is lost while BL1 computes. Slot 0, one candidate, type firmware; answer `K` in
`dev_close()` or `E` + reject code from the main loop.

### 4.10 Linker script and memory: `src/arm/bl1.ld`

Preprocessed with `chip.h` and `src/layout.h`. `LOAD` (rwx) = `KW_BL1_BASE`, `KW_CHIP_LOADER_SIZE`: `.vectors` first (so `load_addr` =
`entry`), text, constants, `.data` in place, `__bl1_end`. `DATA` = the last 4,096 bytes of data RAM: `.bss` (580 B) at its start,
`__stack_top` at its end. `ASSERT(__bl1_end - __bl1_start <= 61440)`. `bl1.bin` = the `LOAD` region up to `__bl1_end`. RAM BL1 writes:
its own image (`.data`), the loader data area, bytes 0..35 of a shared block of this contract, the request (the seconds are cleared;
"recovery" is written when nothing can be started), code RAM below `KW_BL1_BASE` inside the window of the image being loaded.
Never: the gates, the rest of data RAM, a shared block of a later contract.

### 4.11 Bounds

`TMO(ms)` = ms x `KW_POLLS_PER_MS`; `KW_POLLS_PER_MS` = `KW_CHIP_CLOCK_HZ` in kHz / `KW_CHIP_POLL_CYCLES`, rounded up, where
`KW_CHIP_CLOCK_HZ` is the highest clock BL1 runs with and `KW_CHIP_POLL_CYCLES` the fewest CPU cycles of one turn of a poll loop. So
no bound ends before its nominal time; on the reset clock (PLL not locked) all of them only get longer. The delay loop uses
`KW_CHIP_LOOP_CYCLES`. Cortex-M0 without wait states [S]: 9 and 14 cycles; the bounds last 1.00 to 2.00 times their nominal time on
DW MSHC, the delay 1.003 times (instruction simulator; test S6).

Controller reset, clock update, command acceptance 100 ms; command done 1 s; busy and programming 3 s; no data 1 s; CMD1 1,000
tries, the first 50 may stay unanswered; NOR reset 500 ms, NOR program 20 ms; SPI byte 10 ms; PLL lock: bound inside
`chip_clock_init()`. After a bound: one retry of a read after a full re-initialisation, then the reject code; a failed write = no
trial (B5). `chip_wdt_kick()` is called once per millisecond of delay, in every turn of a poll loop of the eMMC hosts, per block and
every 4 KiB of a CRC.

### 4.12 Invariants

1. Interrupts stay masked; BL1 enables none. Every wait is bounded; the main loop never ends.
2. No header field is used before the header CRC matched; no firmware byte runs before its payload CRC matched in RAM (and the hook
   accepted).
3. A trial start is recorded in storage and read back before the image is loaded.
4. Storage writes: tried words of slot 3 or 4, nothing else, and only for class T.
5. The information block keeps the ROM's fields; its CRC is renewed just before the jump. A block of a later contract is not
   written at all.
6. At the jump: contract 7. Vector base = the ROM's, storage idle (CMD0 sent), clock as reported in `clk_hz`.
7. BL1 never reads or writes a gate. Of the request it clears the watchdog seconds at its start and writes "recovery" when it
   can start nothing, and keeps bits 31:16; it never sets a "try" bit.
8. A fruitless start ends in a reset request: at once for a BL1 on trial, after `KW_BL1_ROUNDS` rounds for a BL1 without stream.
9. On a build machine (`KW_HOST_TEST`) the same sources run; `bl1_jump()` and `chip_reset()` are functions of the harness,
   `board_fail_signal()` counts rounds and ends the run, `memcpy` is the machine's own.

## 5 Configuration

**5.1 `chip.h` (numbers without suffix, usable from assembly and the linker script).** `KW_CHIP_ID`, `KW_CHIP_CPU_ACCEPT` (bit n = CPU
kind n), `KW_CHIP_CPU_KIND` (the kind this BL1 is compiled for: `cpu` of its own header), `KW_CHIP_CODE_BASE / _SIZE`,
`KW_CHIP_DATA_BASE / _SIZE`, `KW_CHIP_LOADER_SIZE` (16384), `KW_CHIP_VECTOR_RELAY` (1 = no VTOR), `KW_CHIP_CLOCK_HZ` (the highest CPU
clock BL1 runs with), `KW_CHIP_POLL_CYCLES`, `KW_CHIP_LOOP_CYCLES` (4.11), `KW_CHIP_EMMC_BASE`, `_FIFO`, `_DIV_ID`, `_DIV_XFER`, `_PWR`,
`_POWER_MS` (1: the ROM has waited for the supply; the CMD1 loop covers a supply that BL1 is the first to switch on),
`KW_CHIP_SPI_BASE`, `KW_CHIP_UART_BASE`, `_UART_DIV`, `KW_CHIP_ERRATUM_<NAME>`. `chip.cmake`: `KW_CPU`, `KW_ARCH`, `KW_EMMC_HOST`
(`dw`, `sdhci`), `KW_CHIP_BASE`. On the reference chips all addresses and clock numbers are PLACEHOLDERS; memory map as contract 9.3.
The same numbers exist in the other two projects; a mismatch shows in the identity and window checks and in the chain test.

```c
/* chips/kwc1/fixups.c: PLACEHOLDER entries; no real ROM bug is known yet */
#include <bl1.h>                        /* never "chip.h": 5.3 */
static const struct { uint16_t first, last; void (*fn)(void); } fixes[] = {
    { 1, 1, fix_rom1_emmc_gate },       /* ROM mask 1 only; masks are counted across all chips (contract 9.2) */
    { 0, 0, fix_no_rom },               /* BL1 started without a ROM of the contract (debugger) */
};
void kwc1_fixups(uint32_t rom)
{
    for (uint32_t i = 0; i < sizeof(fixes) / sizeof(fixes[0]); i++)
        if (rom >= fixes[i].first && rom <= fixes[i].last)
            fixes[i].fn();
}
/* chips/kwc1/hooks.h */
void kwc1_fixups(uint32_t rom);
#define chip_fixups(rom) kwc1_fixups(rom)
```

**5.2 Options (`board.h`).**

| Option | Default | Cost on Cortex-M0 [S] |
|---|---|---|
| `KW_BL1_EMMC` 0 / 1 / 2 | 1 (boot areas) | 1,280: device 558 + host 620 (DW), or 562 + 540 (DWC_mshc), + 102 in the medium layer; of which writing 160 + 112 / 68; layout 2 saves the area switch (180) |
| `KW_BL1_NOR` | 1 | 428: 260 (programming 84) + SPI controller (placeholder 76) + 92 in the medium layer |
| `KW_BL1_STREAM` | 0 | 296: 104 + UART (placeholder 116) + 76 |
| `KW_BL1_TRIALS` 1..4 | 1 | 4 for a value above 1 |
| `KW_BL1_TRIAL_WDT_S` | 0 = none | watchdog seconds of a firmware trial when the request names none; the hook |
| `KW_BL1_ROUNDS` | 3 | fruitless rounds before a BL1 without stream asks the ROM for recovery |
| `KW_BL1_EMMC_RELIABLE` | 1 | 24 |
| signature hook (named in `hooks.h` or `board.h`), `KW_BL1_SIG_REQUIRED` | off | the verifier: SHA-256 856, P-256 2,960 more [V] |
| anti-rollback floor (`bl1_floor` named) | off | about 12 + the hook [A] |
| `KW_BL1_SIZE_BUDGET` (CMake) | 8192 | build fails above it |

**5.3 Derived chips, revisions, boards.** A derivative is a directory whose `chip.h` / `board.h` / `hooks.h` includes its base by a
relative path inside `chips/` / `boards/` and redefines only what differs; `chip.cmake` names the base; `cmake/chain.cmake` puts the
derivative before the base on the include path and compiles the chip sources of every level (`--gc-sections` drops a function whose
hook was re-pointed). Two rules make the chain safe:

- Every source, the chip's own included, reaches the headers as `<chip.h>`, `<board.h>`, `<hooks.h>` or through `<bl1.h>`. A quoted
  `#include "chip.h"` in `chips/kwc1/clock.c` finds the base's header first, because a quoted include starts in the folder of the
  including file: built for a revision, the erratum flag would then silently be 0 (experiment of the check: the base's
  `pll_wait` was called instead of the revision's). `tools/check_names.py` refuses the quoted form under `src/`, `chips/` and `boards/`.
- Every `chip.h`, `board.h` and `hooks.h` has an include guard of its own name.

One base, at most three levels; cycles and unknown names stop the configuration. `chips/kwc1s` (PLACEHOLDER): `KW_CHIP_ID` 0x4B02,
code RAM 0x18000, data RAM 0xC000, eMMC host at another address and `KW_EMMC_HOST sdhci`; its ROM is mask 3 (contract 9.2), so the
entry for mask 1 of the inherited fix-up table does not run on it. `chips/kwc1_r1` (PLACEHOLDER revision):
`KW_CHIP_ERRATUM_PLL_SLOW_LOCK 1`, which the base defines as 0 and `clock.c` tests with `if (KW_CHIP_ERRATUM_PLL_SLOW_LOCK)` (0 bytes
where 0); a test builds base and revision and fails if the two `clock.o` are equal. `boards/kwb1n` (PLACEHOLDER): `KW_BOARD_ID`
0x0002, `KW_BL1_EMMC` 0, `KW_BL1_TRIALS` 2, `board_medium()` 3.

An erratum is either such a build-time flag, or, when one BL1 image must serve several ROM masks, an entry of the fix-up table chosen
at run time by the ROM version: 8 B per entry plus the function. One image can list several chip ids in its header only if those
chips share the memory map (the image is linked for one loader area); the chip id used in the identity check of firmware images then
comes from the information block (B17), and a board id of 0 makes the image valid for every board. No source under `src/` contains
a chip or board name or compares an identity outside the identity check of `hdr_check()` (`tools/check_names.py`).

## 6 Test plan

**6.1 Host tests** (`tests/host`, build machine's compiler, `-DKW_HOST_TEST`, the unchanged `src/*.c`; `bus.c` routes `rd*/wr*` to the
models and `ram_ptr` to arrays filled with 0xA5).

| Model | Behaviour | Knobs |
|---|---|---|
| `model_emmc.c` device | states and commands 0, 1, 2, 3, 6, 7, 13, 17, 23, 24, 25; three areas; access bits cleared by CMD0; write protection gives WP_VIOLATION; **after a refused block (protection, negative CRC status) the device stays in the receive state until CMD12 or CMD0**; DAT0 is released only while the card clock runs | absent; CMD1 after n polls; addressing; CMD23 refused; a command without answer at position n; error at block k; busy for ever; busy when the controller is reset; **power cut at the n-th write**: reliable write leaves the old or the new sector (both tested), a plain write leaves garbage in that sector; dead until powered again; erase commands fail the test |
| `model_dw.c`, `model_sdhci.c` hosts | the register bits the drivers use with side effects, read and write data paths, busy, clock off after a controller reset | HLE once; response timeout; locked-register write or FIFO misuse fails the test |
| `model_nor.c` + SPI | 0x03, 0x05, 0x66 / 0x99, 0xAB, 0x06, 0x02 (AND of old and new, needs write enable, page wrap; one program per 16-byte unit, a second one fails the test) | **power cut during a program: the first k of the bits to clear are cleared** (k = 0..32); busy time; absent; write protection; an erase opcode or a program outside a state record fails the test |
| `model_uart.c` | sender that gives 512 bytes for each `?` | gaps, silence |

| Test | Cases | Expected |
|---|---|---|
| T1 vectors | contract E1, E3..E9 in slots 3 / 4; scenarios of I1, I3; R1, R4 | printed verdicts; blocks byte for byte |
| T2 selection | slot state {0xFF, 0x00, torn header, bad payload, new, trial set, trial + 1..4 tried, confirmed, stale words} squared x version {<, =, >} x `KW_BL1_TRIALS` {1, 2, 4}: 864 cases each | the slot a reference function written from contract 4.1 names; one tried word written if and only if a class-T slot was loaded |
| T3 order | trial start | the tried word is stored and read back before the first payload block is read |
| T4 power cut | cut before, during and after the mark, on NOR (every k) and eMMC (plain, reliable); then a new start | contract 4.4: NOR torn word = trial again; eMMC garbage = class U, other slot; no byte changed outside the word (NOR) or the state block (eMMC) |
| T5 mark fails | write error, read-back mismatch, protected area with the device ending in tran and staying in rcv, every block refused, write busy for ever, NOR protected; both hosts, both layouts | slot becomes class U; the confirmed slot starts in the same round |
| T6 limits | window end at `KW_BL1_BASE` +- 512, code RAM at address 0, board id of the image and of the build {0, equal, other}, chip id from the information block, `min_bl1` = version and + 1, `min_rom` with ROM 0 / 1 / 2, signature required, hook with and without block | the code of that term; flag 4 only with an accepted block |
| T7 information block | valid; r0, r1 or CRC wrong; version 2 with a right CRC; BL1 came by stream (medium 4); clock; recovery flag; watchdog | ROM fields kept, own fields set, CRC right; new block with ROM 0 and one core; block untouched, firmware started; medium = the storage medium; flag 5 and `clk_hz`; served or passed on; flag 2 |
| T8 fix-ups | ROM version 0, 1, 2, 3 | only the entries whose range holds it run |
| T9 eMMC | both hosts x addressing x layout; CMD23 accepted / refused; one unanswered command at every position of a start; device busy at a warm reset | CMD25 / CMD24; writes only to block 1 of slot 3 or 4; CMD6 only on the access bits; the same image starts at every position; last command CMD0 |
| T10 NOR | whole run | opcodes 0xAB, 0x66, 0x99, 0x05, 0x03, 0x06, 0x02 only; 4 bytes per program, one program per 16-byte unit |
| T11 RAM | after every scenario | only BL1's areas (4.10) and the loaded window changed; gates untouched; request changed only as 4.12 no. 7 says |
| T12 stream | `KW_BL1_STREAM` 1: nothing on storage, image by stream; passed-on recovery flag with a silent sender; wrong type | `how` 4 and `K`; storage again after 10 rounds; `E` 0x14 |
| T13 return | BL1 on trial with nothing to start (wrong board, no medium, `min_bl1`); confirmed BL1 with nothing to start | reset request after one round, request untouched; after `KW_BL1_ROUNDS` rounds with the request R4, or R5 over a valid request |
| T14 watchdog | request with seconds and a class T slot; seconds and a confirmed start; no seconds and `KW_BL1_TRIAL_WDT_S`; a model watchdog of 50 ms in every scenario | armed with the seconds, flag 2, seconds cleared; not armed, seconds cleared; armed with the constant; never fires inside BL1 |

Already run with the code of section 4 on the models of the check [S]: T2 (864 cases x 3, both hosts, 0 mismatches), T4, T5, the
lost-command part of T9, the block cases of T7, T13, the first two rows of T14, board id 0 and the chip id of T6.

**6.2 Machine code** (`tests/sim`: the built `bl1.elf` on `tests/m0sim`). `stub.py` puts `bl1.bin` at its load address, writes an
information block as contract 5.2 says and a 20-byte relay at address 0, sets r0, r1, MSP and starts at word 1; it is no boot loader. S1 start to a test firmware: r0, r1, MSP, pc, PRIMASK, relay word 0, block updated. S2 trial: the tried word is in the
model's storage before the jump; the next start takes the other slot. S3 a bus fault injected by a device model ends in a reset
request. S4 stack depth. S5 the same on `m0-sdhci`. S6 every wait of 4.11 lasts at least its nominal time, the delay at most twice (run with this code [S]).
S7 a BL1 on trial without firmware ends in a reset request.

**6.3 Tools** (`tests/tools/test_bl1img.py`): `pack` of the payload of contract example E2 gives E2 byte for byte; `verify` returns
the contract's codes for defects like E3..E8; a forbidden `hdr_crc` moves `stamp`; every refusal of 3.3 has a case; an ELF file with a segment without file content in data RAM
(`.bss`, as the linked `bl1.elf` has) is packed and that segment is left out; a signed image whose padded total passes the end of
code RAM is refused; the arguments expanded from `tools/imgargs.in` equal the header fields.

**6.4 Build checks** (targets of every preset): size against `tools/budget.txt`, the gate and the loader area; `check_insn.py` (on
v6-M every 32-bit instruction is BL, MSR, MRS, DSB, DMB or ISB; no SVC, BKPT, WFI, CPSIE; no `__aeabi_*` symbol); write commands
(`HC_CMD23`, `24`, `25`; NOR 0x06, 0x02) only in `emmc_card.c` and `nor.c`; no erase command: no `HC_CMD` definition for CMD35, 36,
38 and no NOR opcode 0x20, 0x52, 0xD8, 0xC7 as argument of `op()` or as first byte after `spi_cs(1)` (the check reads these places,
not every number: 0x20 is also a register offset); `check_names.py` (names, quoted includes); all presets, the derived chip with
the derived board and the revision build and pass; `rv32` reports "not built" where no compiler exists. `tools/check_alone.py` (a
ctest with the label `alone`): no path leaves the folder; the folder, copied without `.git` and build directories into a new
temporary directory, configures, builds and passes `host` and `m0-dw` there with `ctest -LE alone -j 2`, so the copy does not copy
itself again and at most two processes run.

**6.5 Not verifiable without hardware:** both hosts on silicon (PIO, write path, busy), reliable write and its refusal on real
devices, programming a partly programmed NOR word, PLL and clock numbers, every bound in real time, the watchdog, barriers, RISC-V
code, the real SPI controller and UART.

## 7 Sizes

Measured [S], complete BL1 of section 4 (eMMC + NOR, writes, no stream, placeholder clock and SPI): **3,304 B** (DW MSHC) / **3,228 B**
(DWC_mshc) on Cortex-M0; 3,124 B on Cortex-M3 with VTOR (`KW_CHIP_VECTOR_RELAY` 0); `.bss` 580 B (584 with VTOR).

| Part | Measured | Budget (`tools/budget.txt`) |
|---|---|---|
| vectors, entry, jump | 140 | 192 |
| main flow, information block, request | 316 | 384 |
| image: checks, classes, mark, load, start | 884 | 1,152 |
| CRC-32, delay, memcpy | 172 | 256 |
| medium layer with state write | 274 | 384 |
| eMMC device | 558 (DW) / 562 | 768 |
| eMMC host (one) | 620 / 540 | 1,024 |
| SPI NOR | 260 | 384 |
| SPI controller, UART | 76 (placeholder), 0 | 512 + 512 |
| stream (off) | 0 | 192 |
| clock / PLL, fix-ups, watchdog, failure signal | 0 (placeholders) | 1,536 |
| **sum** | **3,300** + 4 of padding = 3,304 | **7,296** |

Gate `KW_BL1_SIZE_BUDGET` 8,192; the loader area holds 16,384: a SHA-256 + P-256 verifier (about 3,800 [V]) fits beside the budget.
Stack: two candidates of 132 B and the call chain, below 600 B [A] of the 4 KiB loader data area; test S4 measures it.

## 8 Requires

- The contract 1.0 and a ROM that keeps it; for tests the stub of 6.2.
- Tools: `arm-none-eabi-gcc` 13.3.1, CMake 3.21 or later, Ninja or make, Python 3.8 or later. The build installs nothing.
- From other projects: nothing. The chain test takes `bl1.img` as a file; its stories are contract section 11.
- Once, by hand: the Cortex-M0 simulator copied into `tests/m0sim/`.
- From hardware: section 10.

## 9 Work packages

| WP | Content, files | After | Done when |
|---|---|---|---|
| L1 | skeleton: CMake files, `bl1.h`, `start.S`, `bl1.ld`, placeholder chip and board, `check_*.py` | - | `m0-dw` builds a `bl1.bin` that loops; checks run |
| L2 | `tools/bl1img.py`, `tests/tools` | - | 6.3 passes |
| L3 | `bl1_main.c`, `bl1_image.c`, `bl1_lib.c`, `bl1_dev.c`; host harness; T1-T3, T5-T8, T11, T13, T14 on a RAM-backed medium | L1 | tests pass, budget holds |
| L4 | `emmc_card.c`, both hosts, their models with writes and power cuts; T9, T4 (eMMC) | L1 | passes on both hosts |
| L5 | `nor.c`, `stream.c`, placeholders, `model_nor.c`, `model_uart.c`; T10, T12, T4 (NOR) | L1 | tests pass |
| L6 | `tests/m0sim` copy, `tests/sim` S1-S7 | L3-L5 | pass |
| L7 | derived chip, revision, derived board, `check_names.py`, `check_alone.py`, `README.md`, `docs/`; the RISC-V drafts, marked as never assembled | L1 | all Arm presets build; revision and base differ; the folder passes alone |

L2 to L5 and L7 run in parallel after L1.

## 10 Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Trial starts of a firmware before it is given up | 1 (`KW_BL1_TRIALS`) |
| 2 | Loader area at the end of code RAM (BL1's upper size limit) | 16 KiB |
| 3 | Clock after BL1: PLL target, controller IP | placeholder; reset clock stays |
| 4 | Watchdog during a firmware trial | the seconds of the request (contract 5.3); none without them, until the IP is known |
| 5 | Own recovery stream in BL1 | off: a BL1 that can start nothing asks the ROM for its stream after 3 rounds |
| 6 | Reliable write for the state block | on, falls back to a plain write |
| 7 | Signature scheme and where its anchor lives | hook only |
| 8 | One data line and single blocks also in BL1 | yes |
| 9 | Is BL1 built per board (board id check) or for every board of a chip | per board; a build with id 0 accepts every board |
| 10 | Firmware slots where the ROM expects them (contract 3) or elsewhere on the BL1 path | as the ROM; elsewhere needs a medium code of its own (contract 5.2) |
| 11 | Rounds before a BL1 without firmware returns to the ROM's recovery | 3 |
| 12 | Is the eMMC supply up when BL1 runs although the ROM booted from another medium | the CMD1 loop waits up to 50 tries; else `KW_CHIP_EMMC_POWER_MS` |
