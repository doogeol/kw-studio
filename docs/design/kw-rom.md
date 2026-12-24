# kw-rom: the ROM code (BL0)

Final design of the project `kw-rom/`, one of three separate projects (`kw-rom`, `kw-bl1`, `kw-rtos`) that share nothing: no source,
header, driver, build file, script, test, model or tool. Only the written boot contract (`docs/boot-contract.md` of the repository,
version 1.0, "contract" below) connects them. Everything named here lives inside `kw-rom/`; the folder builds and passes its tests
when it is copied alone into an empty directory.

The ROM is 16 KB, runs first after reset and can never be changed after tape-out. It reads a BL1 or, without one, the firmware from eMMC or
SPI NOR into RAM, checks it (CRC-32: integrity only, never to be called secure boot) and jumps. Tags: [V] verified in the research notes,
[S] measured for this design (`arm-none-eabi-gcc` 13.3.1, `-Os`; the sketch in `design/tmp-boot-w2/rom/` is the code of
section 4 and compiles with the project's warning flags), [A] assumed, PLACEHOLDER = stand-in for an unknown hardware fact.

Revision 2, after two adversarial checks. What changed against the first form: selection in two passes over both pairs (R3), the
request keeps its watchdog seconds (R4), every eMMC error is retried and the start never waits for DAT0 (R7, R20), the stream is
asked for block by block (R11), a watchdog that runs from reset is served everywhere (R12), the signature hook gets the checked
header (R14), bounds are derived from the reset clock (R8, 4.12). The experiments of the checks were repeated with the code printed
here (`tmp-boot-w2/rev/`): host models of both checks and the Cortex-M0 instruction simulator.

**Repaired after the chain test (2026-12-24 14:12); the files of the project are right, the code printed below is older:** 4.5: when the identification breaks off, `emmc_init()` sends CMD0 before it gives up, so that the device is idle at the jump also when the image comes from another medium (contract 3.1, 7).

**Structure:** decisions R1 and R18 and sections 2, 3.2, 3.3, 5.1, 5.3 are superseded by `boot-structure.md` (the order of 2026-12-24, 14:15: same Zephyr-like structure as kw-rtos). Behaviour is unchanged.

## 1 Decisions

Each entry: choice; reason; rejected; cost.

**R1. Plain C project.** C11, one assembly file per architecture, CMake (Ninja or Unix Makefiles), Python standard library for tools. A chip
is `chips/<chip>/chip.h` (+ `chip.cmake`, optional `hooks.c`), a board is `boards/<board>/board.h`. Reason: the ROM knows about forty
numbers; a reader must grasp it in an hour and rebuild it in ten years. Rejected: a devicetree generator; driver tables or a device
model (function pointers keep dead code in the link). Cost: none.

**R2. The ROM never writes to storage.** It contains no write, program or erase command of any medium (checked, 6.3). Reason: a ROM bug
in a write path destroys data for ever, and write code for two eMMC hosts and NOR costs about 400 B [S]. Rejected: marking "tried" in ROM
(MCUboot, ESP style). Cost: a trial of an image that the ROM loads needs the request in RAM (R4).

**R3. Selection = contract 4.1.** Inside a pair: requested (T) before confirmed (C) before unconfirmed (U), higher version first, copy
A on a tie; the next candidate is tried when loading fails. Across the two pairs of a medium two passes: the requested and confirmed
images of the BL1 pair and of the firmware pair first, then, as last resort, every usable image. The ROM reads one state word per
slot (confirm). Reason: "highest valid version" alone starts an intact but broken new BL1 for ever; a strict "confirmed only" gate
never starts a device fresh from the factory and dies with one decayed record; class U inside the BL1 pair before the firmware pair
was looked at (the first form of this design) let the first BL1 installed in the field hide a confirmed firmware for ever once its
trial had failed (experiment of the check: BL1 with how 3 at every later start; with two passes the firmware is back at the next
reset and after a power cycle [S]). Rejected: those three. Cost: one more block read per slot and pass; 40 B + 44 B for the second
pass [S].

**R4. Trial through a one-shot request in RAM (contract 5.3).** Read at reset; bits 7:0 (slot, recovery) are cleared before any medium
is touched, so a hang of the tried image leads back to the confirmed one at the next reset, whatever causes it. The watchdog seconds
(bits 15:8) stay in RAM: the ROM uses them when it starts the trial itself, a BL1 when it starts a firmware on trial; alone they
start nothing. Reason: the only trial mechanism that needs no write by the ROM. Rejected: a counter in a reset-surviving register (no
such register is known), a storage flag set by the old firmware only (the ROM would start a broken image again and again), clearing
the seconds in ROM (a firmware on trial behind a BL1 would then have no watchdog, and a ROM cannot be corrected). Cost: 68 B; needs
RAM that survives a warm reset (question 1); the carrier is behind `request_take()` and can be replaced per chip.

**R5. BL1 first, firmware directly otherwise.** A firmware whose header says `min_bl1` != 0 is never started directly. Reason: BL1 is the
buffer for ROM bugs; a board without BL1 still boots. Rejected: a "skip BL1" strap (bypasses the fixes), firmware first.

**R6. Media.** eMMC with the slots in the two boot areas (medium 1) by default; eMMC user area (medium 2) as a build option; SPI NOR (medium
3); the board fixes which exist and their order, a strap hook may change the order. Reason for the boot areas: they keep earlier data
intact on a power cut, are never cached and stay clear of the product's file system and partition table [V]; the price is CMD6 + CMD13 in
ROM (144 B [S]). Rejected: eMMC boot operation mode (never proven on DW MSHC, sequence unknown on DWC_mshc, needs provisioning, cannot
choose between two copies without leaving and re-entering the mode [V]); following BOOT_PARTITION_ENABLE (one more thing to provision).

**R7. Own minimal eMMC path.** CMD0, 1, 2, 3, 7, 6, 13, 17 only; one data line; single blocks; PIO; no CSD, no EXT_CSD; one host driver per
ROM (the chip names it); FIFOTH of DW MSHC is not written, so a later stage can still read the FIFO depth from its reset value [V]. One
recovery for every error, whichever command it hits (identification, area switch, read): again from the controller reset, once per
block and once per opening of the medium (experiment of the check: one garbled response at each of the 27 commands of a start; the
newest BL1 starts in all 27 cases [S]; in the first form 13 of them started an older one). The start never waits for DAT0 (R20). The
supply ramp of the device is waited for (chip constant) and a silent device is asked again 50 times before it counts as absent.
Rejected: multi-block reads (stop handling, more states), DMA, 4 or 8 lines (CMD6 bus width, pins; speed is BL1's job). Cost: 906 B
(DW) / 866 B (DWC_mshc) [S]; slow: 256 KB over one line at 400 kHz would take 5 s, so the transfer clock is raised to what the reset
clock gives (chip constant, at most 20 MHz).

**R8. Reset clock only.** No PLL, no clock switch; `chip_early_init()` may open clock gates and set pins. Time-outs are poll counts and
delay loops derived from the reset clock and two cycle counts of the chip (4.12); they are lower bounds, every wait is bounded.
Measured on the machine code: every bound lasts 1.00 to 2.56 times its nominal time, the delay 1.003 times [S]. Reason: every ROM
precedent in the notes; a PLL bug would be fatal. Rejected: SysTick as time base (optional on Cortex-M0, needs the clock value all the
same); two free constants per chip that nothing checks (the first sketch had them, and its waits were up to 44 % too short).

**R9. Vectors.** On a CPU without VTOR the ROM table has all 48 entries and forwards through the relay word (contract 5.5): 24 B of code +
192 B of table [S]. On a CPU with VTOR the table has 16 entries and the image writes VTOR. The relay word is written 0 at reset on
every CPU (contract 5). Option `KW_CHIP_VECTOR_REMAP` (the SoC shows RAM at 0) is a chip hook, untested. The ROM itself takes no
interrupt; any exception inside it asks for a reset.

**R10. Secondary cores wait in the ROM** (contract 5.4), registers only, 68 B [S]. How a core learns its number is unknown: one assembly
macro of the chip (`start.inc`), PLACEHOLDER. Rejected: letting every core run into the image (races on `.data`, and BL1 would have to
park them).

**R11. Recovery = the image file over the UART as one more medium** (contract 3.3): 104 B + the UART driver [S]. The ROM asks for every
block of 512 bytes with `?`, so it needs neither a receive FIFO nor a flow control line, at any clock. Used when a strap or the
request asks, and when nothing can be started; a request holds the media off for 10 rounds only, a strap as long as it is set. The
received image runs from RAM; writing it to storage is that image's business. `chip_stream_allowed()` lets an OTP bit remove it.
Rejected: XMODEM-CRC (280 B, more states); a programmer protocol; an unframed stream (the first form: while the header CRC ran the
ROM did not look at the UART for 5 byte times, so a receive FIFO below 5 bytes lost data every time, experiment of the check);
pauses of the sender (they depend on a FIFO and a clock nobody knows yet); no recovery.

**R12. Watchdog.** Never started on a normal start. Armed through the chip hook only for a requested trial whose request names seconds.
Flag 2 of the information block means "a watchdog runs at the jump, whoever started it": `chip_wdt_arm()` reports it, also for one
that runs from reset. Such a watchdog is served from every loop that can wait: once per millisecond of delay and of UART waiting, in
the poll loops of the eMMC hosts, per block, every 4 KiB of a CRC. Longest time without service: 13 ms at 8 MHz [S]; supported
period: 50 ms or more. IP unknown: hooks, PLACEHOLDER.

**R13. Failure.** Reject code per slot in the information block (a debugger and the next stage read it); `board_fail_signal()`; exception
in ROM = reset request; nothing startable = stream, then all media again, for ever. Rejected: text messages (700 B of strings), halting.

**R14. Signature: call site only.** `rom_sig_check(h, payload, sig)` gets the header as it was checked: each candidate keeps its 128
header bytes (264 B of stack for the two), every later use of a header field reads that copy, and a scheme can cover header bytes
0..123 (contract 2.4) without a second read of the medium, which the stream could not do. A chip that names the hook builds the call;
the default accepts. Budgeted, not built: SHA-256 hash lock 936 B, P-256 2,960 B more [V]; both need an anchor the ROM cannot have
without OTP facts, and a P-256 check takes about 2 s at 48 MHz on a Cortex-M0 [V], so about 12 s per image at the 8 MHz reset clock:
time, not room, is the limit (question 10). Never call the result secure boot.

**R15. No ROM services.** BL1 and firmware never call into the ROM; they get a version number only. Reason: BL1 exists to replace ROM
behaviour, and calling ROM drivers would be code sharing under another name. Cost: about 1 KB of RAM code in BL1.

**R16. Small things.** CRC-32 with a 16-entry table (120 B, 25 cycles/byte [S]) instead of bitwise (44 B, 90 cycles/byte): 0.8 s instead of
2.9 s for 256 KB at 8 MHz [V]. One static 512-byte buffer; no `.data`; no division; no 64-bit arithmetic. Registers and RAM only
through `rd32 / wr32 / ram_ptr` of `rom.h`: the same sources run in the host tests, with any compiler of a build machine (6.1).

**R17. Bit-for-bit reproduction** (4.14): fixed tools, flags and link order; no date or path in the binary; `tools/freeze.py` builds
twice, compares, and stores binary, map, listing and a manifest with hashes under `release/`.

**R18. Derivation.** A derived chip, a silicon revision and a derived board are headers that include their base and change what
differs; code never compares a name (5.3).

**R19. RISC-V.** `src/riscv/start.S` and `rom.ld` follow the same contract. They are drafts: no RISC-V assembler exists on this machine,
so they were never assembled or run, and no RISC-V ROM may be frozen before they were (work package R6).

**R20. Never wait for DAT0 before the first command.** After a watchdog, software or pin reset of the SoC alone the clock enable of the
controller is 0 [V]. A device that was programming a block, or sending one, then keeps DAT0 low until it gets clock edges, and CMD0
is legal in every state [V]. `host_init()` therefore loads the clock registers with update-clock commands that are taken at once
(0x80200000, as the vendor driver does after a reset [V]), the ramp is waited for, and CMD0 goes out without the "wait for previous
data" bit. Reason: the first form tested "busy" before it started the clock. On the model of the check it then sent no command at
all after a warm reset during a write, in 20 rounds, and one garbled CMD17 response ended a healthy cold start for ever. With the
code of 4.6 all those cases start [S]. This is the path the design itself uses to return from a hung trial.

## 2 Files

```
kw-rom/
  README.md                what the ROM is, the rule of separation, build and test in five commands, state
  CMakeLists.txt           the whole build: rom.elf, rom.bin, map, listing, checks, host tests, simulator tests
  CMakePresets.json        presets host, m0-dw, m0-sdhci, m3-dw, m4-sdhci, m7-dw, derived, rev, rv32 (not built here); each
                           names one chip and one board directory; Ninja, Makefiles variant
  cmake/arm-none-eabi.cmake  toolchain file: tools, -mcpu from the chip, static-library try-compile
  cmake/riscv.cmake        the same for riscv32-unknown-elf (written, not run)
  cmake/chain.cmake        kw_chain(): KW_CHIP / KW_BOARD and their bases -> include path order and source list
  docs/GUIDE.md            one-hour walk through the sources; porting to a real chip; freezing
  docs/contract-notes.md   which contract clause each function implements; the ROM end record
  docs/FROZEN.md           one line per taped-out ROM: chip, ROM version, SHA-256, tools
  src/rom.h                contract numbers (own copy), structures, register access, internal API
  src/rom_main.c           information block, request, media loop, fault, end record
  src/rom_image.c          header checks, class and order, load, start
  src/rom_dev.c            slot -> place on each medium
  src/rom_lib.c            CRC-32, delay, memcpy/memset for the compiler
  src/emmc_card.c          eMMC commands
  src/emmc_host.h          picks emmc_dw.h or emmc_sdhci.h (command words of the host)
  src/emmc_dw.c, emmc_dw.h         Synopsys DW MSHC
  src/emmc_sdhci.c, emmc_sdhci.h   Synopsys DWC_mshc
  src/nor.c                SPI NOR, read only
  src/stream.c             recovery stream
  src/ph_spi.c, ph_uart.c  PLACEHOLDER SPI controller and UART (invented registers)
  src/arm/start.S, rom.ld  Cortex-M start code and linker script (the script is preprocessed with chip.h)
  src/riscv/start.S, rom.ld  RV32 (not compiled here)
  chips/kwc1/chip.h, chip.cmake, hooks.h, start.inc   PLACEHOLDER reference chip (Cortex-M0, 2 cores, DW MSHC): m0-dw
  chips/kwc1h/chip.h, chip.cmake                PLACEHOLDER test chip: kwc1 with DWC_mshc, 2 cores: m0-sdhci
  chips/kwc1s/chip.h, chip.cmake                PLACEHOLDER derived chip: less RAM, 1 core, DWC_mshc at another address: derived
  chips/kwc1_r1/chip.h, chip.cmake              PLACEHOLDER silicon revision of kwc1 with one erratum flag: rev
  chips/kwc3/chip.h, chip.cmake, hooks.h, start.inc   PLACEHOLDER Cortex-M3 chip (VTOR, DW MSHC): m3-dw
  chips/kwc4/..., chips/kwc7/...                PLACEHOLDER test chips derived from kwc3: Cortex-M4 with DWC_mshc (m4-sdhci),
                                                Cortex-M7 with DW MSHC (m7-dw)
  boards/kwb1/board.h      PLACEHOLDER reference board: eMMC boot areas, then NOR, stream
  boards/kwb1n/board.h     PLACEHOLDER derived board: NOR only
  tools/                   romfix.py (size check, CRC of the end record), check_size.py + budget.txt (7.2), check_insn.py,
                           check_names.py, check_alone.py, freeze.py, send_image.py (host side of the stream): 3.3
  tests/host/              C tests on the build machine: test_image.c, test_select.c, test_emmc.c, test_nor.c, test_stream.c, test_wdt.c,
                           test_vectors.c;
                           bus.c, model_emmc.c, model_dw.c, model_sdhci.c, model_nor.c, model_uart.c, model_wdt.c, mkimg.c, vectors.h
  tests/m0sim/             this project's own Cortex-M0 instruction simulator (Python package, about 2,500 lines)
  tests/sim/               tests that run rom.elf: test_boot.py, test_cores.py, test_relay.py, test_stream.py, test_time.py, devices.py, mkimg.py
  release/<chip>-v<n>/     frozen ROMs: rom.bin, rom.elf, rom.map, rom.lst, MANIFEST.txt
```

`tests/m0sim/` starts as a copy made once, by hand, of the simulator that exists in the repository; from then on it belongs to
kw-rom. No build step reads another project.

## 3 Interfaces

### 3.1 `src/rom.h` (complete)

```c
#ifndef ROM_H
#define ROM_H
#include <stddef.h>
#include <stdint.h>
#include <chip.h>                       /* numbers of the chip; the include path decides which one (5.3) */
#include <board.h>
#include <hooks.h>                      /* hook functions of the chip, C only (3.2) */

/* Boot contract 1.0: this project's own copy of the numbers. */
#define KW_IMG_MAGIC     0x474D494Bu
#define KW_IMG_TYPE_BL1  1u
#define KW_IMG_TYPE_FW   2u
#define KW_SLOT_BL1      0x10000u
#define KW_SLOT_FW       0x70000u
#define KW_K_CONFIRM     0x4B4F4B4Fu
#define KW_REQ_MAGIC     0x3151524Bu
#define KW_REQ_RECOVERY  0x10u
#define KW_REQ_ROUNDS    10u            /* rounds on the stream alone after a recovery request (contract 5.3) */
#define KW_INFO_F_REQ    0x01u
#define KW_INFO_F_RECOVERY 0x02u
#define KW_INFO_F_WDT    0x04u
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
void     host_fail_signal(void);        /* counts the rounds of rom_main(); leaves it by longjmp at the test's limit */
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
#define SHARE ((struct kw_share *)ram_ptr(KW_CHIP_DATA_BASE))

/* Bounds are counted polls. One millisecond = the polls the fastest poll loop can make at the reset clock,
 * so a bound never ends before its nominal time; the delay loop is counted with its slowest turn (4.12). */
#define KW_POLLS_PER_MS ((KW_CHIP_RESET_HZ / 1000u + KW_CHIP_POLL_CYCLES - 1u) / KW_CHIP_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_CHIP_RESET_HZ / 1000u + KW_CHIP_LOOP_CYCLES - 1u) / KW_CHIP_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)

/* Hooks of chip and board (3.2). hooks.h or board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults. */
#ifndef chip_early_init
#define chip_early_init()      ((void)0)
#endif
#ifndef chip_reset_reason
#define chip_reset_reason()    0u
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
#ifndef chip_stream_allowed
#define chip_stream_allowed()  1
#endif
#ifndef chip_reset
#ifdef __riscv
#error "a RISC-V chip names its reset request: chip_reset() in hooks.h"
#endif
#define chip_reset()           wr32(0xE000ED0Cu, 0x05FA0004u)  /* Cortex-M: AIRCR = VECTKEY | SYSRESETREQ */
#endif
#ifndef board_strap_recovery
#define board_strap_recovery() 0
#endif
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
#ifdef rom_floor
#define KW_ROM_HAS_FLOOR 1
#else
#define KW_ROM_HAS_FLOOR 0
#endif
#ifdef rom_sig_check
#define KW_ROM_HAS_SIG 1
#else
#define KW_ROM_HAS_SIG 0
#define rom_sig_check(h, payload, sig) 0
#endif

/* Everything below runs on core 0 only, in Thread mode with interrupts masked, on the ROM's own stack.
 * No image may call it: the ROM offers no services. Results: 0 = done, -1 = failed, unless stated. */

/* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; len may be 0. Serves the watchdog every 4 KiB. */
uint32_t rom_crc32(const void *p, uint32_t len);
/* Waits at least ms milliseconds at the reset clock and at most twice as long (KW_CHIP_LOOP_CYCLES);
 * serves the watchdog once per millisecond. */
void rom_delay_ms(uint32_t ms);
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* rom_lib.c; the compiler may call it too */
#endif
/* Examines nslots (1 or 2) slots from slot0 for an image of `type` (KW_IMG_TYPE_*; 0 = either, stream only),
 * orders them as contract 4.1 says (`want` = slot named by the request, 0 = none), loads and starts the
 * first of rank >= minrank that passes (2 = requested and confirmed images only, 1 = all). Writes the reject
 * codes of slots 1..4 into the information block. Returns only when nothing was started: the reject code of
 * the candidate handled last. */
uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank);
/* Leaves the ROM for ever: barriers, MSP = word 0 and pc = word 1 of the table at `table`, r0 = shared
 * block, r1 = 0x4342574B. Host tests: the harness records the jump and leaves by longjmp. */
void rom_jump(uint32_t table) __attribute__((noreturn));
void rom_main(void) __attribute__((noreturn));      /* called by the reset code on core 0, bss cleared */
void rom_fault(void) __attribute__((noreturn));     /* every exception inside the ROM: signal, reset request */
extern uint32_t rom_req;                /* bits 15:0 of the request of this start (contract 5.3), 0 = none */
extern uint8_t rom_blk[512];            /* the one block buffer: a header block, then a state block */

/* Medium layer (rom_dev.c). */
int  dev_open(uint32_t medium);         /* KW_MEDIUM_*: start it from reset; -1 absent, dead or not built in */
/* Reads n blocks of 512 bytes from block blk of a slot (1..4; 0 = the stream) to dst (word aligned).
 * blk counts from the first block of the slot. The stream reads forward only. */
int  dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
void dev_close(void);                   /* before the jump: eMMC CMD0; stream: sends 'K' */

/* eMMC device (emmc_card.c) on the host of this chip. */
int  emmc_init(void);                   /* host reset, supply ramp, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock */
/* One block of area 0 (user area), 1 or 2 (boot area): selects the area when it changes (CMD6 + CMD13), then
 * CMD17. After any error once more from a new emmc_init(). */
int  emmc_read(uint32_t area, uint32_t lba, uint8_t *dst);
void emmc_done(void);                   /* CMD0: device idle, user area selected */

/* eMMC host (emmc_dw.c or emmc_sdhci.c, the chip names one). cmd = an HC_CMD* word of that host's header. */
int  host_init(void);                   /* controller reset, power, one data line, identification clock; never waits for DAT0 */
int  host_clock(uint32_t div);          /* card clock divider in the IP's own encoding (chip constant) */
int  host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp);      /* waits for answer and end of busy; resp may be 0 */
int  host_read512(uint8_t *dst);        /* data phase of the HC_CMD17 just sent; dst word aligned */

/* SPI NOR (nor.c) on the SPI controller of this chip (PLACEHOLDER IP, ph_spi.c). */
int  nor_init(void);                    /* 0xAB, 0x66, 0x99, then up to 500 ms for "not busy" */
void nor_read(uint32_t off, uint8_t *dst, uint32_t len);        /* 0x03; off + len <= 16 MiB; cannot fail */
void spi_init(void);                    /* mode 0, 8 bits, a clock the reset clock allows */
void spi_cs(uint32_t on);               /* 1 = chip selected */
uint32_t spi_xfer(uint32_t tx);         /* one byte out, one byte in; bounded wait */

/* Recovery stream (stream.c) on the UART of this chip (PLACEHOLDER IP, ph_uart.c). */
void uart_init(void);                   /* line format of the chip table; empties the receiver */
void uart_putc(uint32_t c);             /* bounded wait; the byte is dropped if the UART never gets ready */
int  uart_getc(uint32_t ms);            /* 0..255, or -1 after at least ms milliseconds; serves the watchdog */
void stream_open(void);                 /* UART on */
int  stream_read(uint32_t blk, uint8_t *dst);   /* block blk of the stream, asked for with '?'; blocks before it are received and dropped */
#endif
```

`rom.h` holds what is common, the default of every hook included. A chip or board replaces a default by naming its own function
(3.2); a build can therefore never contain a hook that is silently not called.

### 3.2 Chip and board

`chips/<chip>/chip.h` holds numbers only, without suffix, so that assembly and the linker script can include it. A hook that a chip
implements is declared in `chips/<chip>/hooks.h` (C only), named there by a macro of the hook's name
(`#define chip_wdt_kick() kwc1_wdt_kick()`) and defined in `hooks.c`; `rom.h` gives every hook that is not named its default. A
derived chip includes the `hooks.h` of its base and re-points only the hooks it changes; the `hooks.c` of every level of the chain is
compiled and `--gc-sections` drops what is no longer named. A board does the same in `board.h`. Sources include these headers as
`<chip.h>`, `<board.h>`, `<hooks.h>`, never in quotes (5.3).

```c
void     chip_early_init(void);     /* first C call on core 0: clock gates and pins of the ROM's own devices. The
                                       reset clock stays. Default: empty */
uint32_t chip_reset_reason(void);   /* code of contract 5.2. Default: 0 = unknown */
void     chip_wdt_kick(void);       /* serves a running watchdog; called from every loop that can wait longer
                                       than 10 ms. Default: empty */
int      chip_wdt_arm(uint32_t s);  /* s = 1..255: starts the watchdog with about s seconds if the chip has one;
                                       s = 0: starts nothing. Returns 1 if a watchdog runs after the call, also one
                                       that runs from reset: flag 2 of the information block. Default: 0 */
void     chip_reset(void);          /* asks for a system reset. Default on Cortex-M: AIRCR = 0x05FA0004; a RISC-V
                                       chip must name its own (build error otherwise) */
void     chip_emmc_clock_on(void);  /* clock and block reset of the eMMC host. DW MSHC: also the drive-clock phase,
                                       which must not be zero with use_hold_reg = 1 [V] */
void     chip_emmc_glue(void);      /* DWC_mshc: vendor area (card type, pads) and card detect: where the SoC does
                                       not tie that input, Host Control 1 (0x28) = 0xC0 forces "card present"; else
                                       the controller keeps bus power and card clock off [A]. PLACEHOLDER, empty */
int      chip_stream_allowed(void); /* 0 = recovery removed for ever (OTP). Default: 1 */
uint32_t rom_floor(uint32_t type);  /* anti-rollback floor of the image type (contract 4.6); naming it builds the check */
int      rom_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
                                    /* 0 = accept. h = the header as it was checked (a scheme covers its bytes
                                       0..123); sizes are h->payload_size and h->sig_size; sig_size 0 = no block,
                                       the hook decides. Naming it builds the call and flags 3 / 4 */
/* chips/<chip>/start.inc, assembly macros of the start code.
 * chip_core_id_asm reg, tmp: number of the running core in \reg (0 = the core that boots), \tmp is scratch, no
 *   stack. PLACEHOLDER on the reference chips: one read of an invented register.
 * chip_ram_guard_asm: empty unless RAM must be written before it is read (ECC, parity). Then core 0 writes the
 *   shared block after a power-on and the other cores wait for that. r0 = core number (kept), r1-r3 scratch. */
```

`boards/<board>/board.h`:

```c
#define KW_ROM_EMMC    1            /* 0 none, 1 slots in the boot areas, 2 slots in the user area */
#define KW_ROM_NOR     1            /* 1 = SPI NOR is built in */
#define KW_ROM_STREAM  1            /* 1 = recovery stream is built in */
uint32_t board_media(void);         /* order of the storage media: first in bits 7:0, next in 15:8, 0 ends.
                                       A constant, or a function that reads a strap. Required */
uint32_t board_id(void);            /* board id for the identity check; 0 = unknown: any board passes. Required */
int      board_strap_recovery(void);/* 1 = a strap asks for the stream instead of storage; read in every round.
                                       Default: 0 */
void     board_fail_signal(void);   /* nothing could be started / exception in ROM: LED, pin. Default: empty */
```

At tape-out exactly one pair (chip, board) is frozen: the "board" of a ROM is what it assumes about every board that will ever carry
the chip. What must differ between boards therefore goes through a strap in `board_media()` / `board_strap_recovery()`.

### 3.3 Build and tools

```
cmake --preset m0-dw                 # configure: KW_CHIP=kwc1 KW_BOARD=kwb1, toolchain arm-none-eabi
cmake --build --preset m0-dw         # rom.elf, rom.bin (exactly KW_CHIP_ROM_SIZE bytes), rom.map, rom.lst + all checks
ctest --preset m0-dw                 # runs rom.elf on tests/m0sim (tests/sim/*.py)
cmake --preset host && cmake --build --preset host && ctest --preset host    # C host tests
cmake -S . -B build/x -G "Unix Makefiles" -DKW_CHIP=kwc1s -DKW_BOARD=kwb1n -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake

python3 tools/romfix.py IN.bin OUT.bin --size 0x4000      # checks the size, writes the CRC into the end record
python3 tools/check_size.py rom.map --limit 16368 --budget tools/budget.txt   # exit 1 over a part budget or the limit
python3 tools/check_insn.py rom.elf --arch v6m|v7m|rv32   # 6.3; needs objdump of the toolchain
python3 tools/check_names.py                              # 5.3
python3 tools/check_alone.py [--build PRESET]             # 6.4
python3 tools/freeze.py make CHIP BOARD | verify release/DIR      # 4.14
python3 tools/send_image.py PORT IMAGE [--baud N]         # sends 512 bytes for each '?', prints K or E + code
```

CMake options: `KW_CHIP`, `KW_BOARD` (directory names), `KW_ROM_SIZE_BUDGET` (default 8192, 7.2); everything else, the CPU and the
eMMC host included, is in the files of the chip and the board, so a preset is one chip directory plus one board directory.
`rom.bin` = `objcopy -O binary --gap-fill 0xFF`: exactly `KW_CHIP_ROM_SIZE` bytes, because the end record closes the ROM.
Flags, fixed in `CMakeLists.txt`: `-std=c11 -Os -ffreestanding -ffunction-sections -fdata-sections -fno-tree-loop-distribute-patterns
-fno-common -g -ffile-prefix-map=<source dir>=. -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes`; link `-nostdlib -Wl,--gc-sections
-Wl,--build-id=none`, objects in the order of the source list, no library (a missing libgcc helper is a link error: no division).

## 4 Algorithms

All code of this section was compiled for Cortex-M0, M3 and M7 with the flags of 3.3 [S]. It ran in the experiments of both checks
(their host models of eMMC, both hosts, NOR and UART) and, as Cortex-M0 machine code, on the instruction simulator: cold start with
two cores, parking, gate protocol, direct path [S]. It is the content of the files, not an outline. Files that are not printed
(`emmc_dw.h`, `emmc_sdhci.h`, `rom_lib.c`, `ph_spi.c`, `ph_uart.c`, `rom.ld`, the tools) are described; they exist in the sketch.

### 4.1 Start code, parking, relay, jump: `src/arm/start.S`

```asm
/* kw-rom, Cortex-M: vectors, reset, parking, relay, jump. ARMv6-M instructions only, used on every Cortex-M. */
#include <chip.h>
    .syntax unified
    .thumb
#include <start.inc>                    /* chip_core_id_asm, chip_ram_guard_asm: macros of the chip (3.2) */

    .section .vectors, "a", %progbits
    .global rom_vectors
rom_vectors:
    .word KW_CHIP_DATA_BASE + KW_CHIP_DATA_SIZE
    .word rom_reset
#if KW_CHIP_VECTOR_RELAY
    .rept 46                            @ 14 system exceptions + all 32 lines of ARMv6-M
    .word rom_relay
    .endr
#else
    .rept 14                            @ the ROM enables no interrupt; an image brings its own table (VTOR)
    .word rom_fault
    .endr
#endif

    .section .text.rom_reset, "ax", %progbits
    .global rom_reset
    .thumb_func
rom_reset:
    cpsid i
#if KW_CHIP_CORES > 1
    chip_core_id_asm r0, r1             @ PLACEHOLDER: how a core reads its number
#else
    movs  r0, #0
#endif
    chip_ram_guard_asm                  @ empty unless RAM must be written before it is read
#if KW_CHIP_CORES > 1
    cmp   r0, #0
    bne   rom_park
#endif
    movs  r0, #0                        @ core 0 only: a core released later must not wipe the word
    ldr   r1, =KW_CHIP_DATA_BASE
    str   r0, [r1, #0]                  @ relay word: the ROM takes exceptions itself (contract 5)
    ldr   r0, =__bss_start
    ldr   r1, =__bss_end
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bl    rom_main
    b     .

#if KW_CHIP_CORES > 1
    .thumb_func
rom_park:                               @ r0 = core (1..); registers only
    cmp   r0, #KW_CHIP_CORES
    bhs   .
    subs  r1, r0, #1
    movs  r2, #12
    muls  r1, r2, r1
    ldr   r2, =KW_CHIP_DATA_BASE + 48
    adds  r1, r1, r2
    ldr   r3, =0x53544F50
1:  ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   1b
    ldr   r3, =0x474F4F4F
    ldr   r4, =0x5345454E
2:  str   r4, [r1, #4]
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb
    ldr   r2, [r1, #8]
    bx    r2
#endif

#if KW_CHIP_VECTOR_RELAY
    .thumb_func
rom_relay:                              @ r0-r3, r12 are stacked: free. LR = EXC_RETURN stays
    ldr   r1, =KW_CHIP_DATA_BASE
    ldr   r1, [r1, #0]
    cmp   r1, #0
    beq   1f
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, [r1, r0]
    bx    r1
1:  bl    rom_fault
#endif

    .global rom_jump
    .thumb_func
rom_jump:                               @ r0 = address of the image's vector table
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_CHIP_DATA_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg
```

- Every core enters `rom_reset`. Only core 0 writes memory. A core that leaves reset later (released by the firmware) goes straight to
  `rom_park` and can only store SEEN into its own gate after it saw STOP there (contract 5.4).
- The core number comes from the macro `chip_core_id_asm` of `chips/<chip>/start.inc` (PLACEHOLDER). `chip_ram_guard_asm` is empty
  unless the chip's RAM must be written before it is read (question 17).
- `rom_park` uses r0-r4, no stack. A core whose number is not below `KW_CHIP_CORES` stays in `bhs .` for ever.
- The relay word is written 0 on every CPU (contract 5), 3 instructions on a chip with VTOR. `rom_relay` adds 8 instructions (about
  16 cycles) to every exception of an image on a CPU without VTOR. Until core 0 has stored the 0 (a few instructions after reset) an
  NMI would jump through an old word: accepted, software cannot close it.
- The stack pointer comes from vector word 0 = end of data RAM. `KW_CHIP_VECTOR_REMAP` (not shown, untested): the SoC shows RAM at 0,
  the ROM table keeps 16 entries.

### 4.2 Main flow: `src/rom_main.c`

```c
#include "rom.h"

uint32_t rom_req;                       /* bits 15:0 of the request of this start */

static uint32_t request_take(void)
{
    struct kw_share *s = SHARE;
    uint32_t cmd = 0;

    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd)
        cmd = s->req_cmd;
    else
        s->req_magic = 0;
    s->req_cmd = cmd & ~0xFFu;          /* bits 7:0 act once: gone before anything can hang. The seconds stay */
    s->req_check = ~(cmd & ~0xFFu);     /* for a BL1, bits 31:16 for the firmware (contract 5.3) */
    return cmd & 0xFFFFu;
}

static void scan(uint32_t medium)
{
    uint32_t t = (rom_req >> 2) & 3u, k;

    if (dev_open(medium))
        return;
    SHARE->medium = (uint8_t)medium;
    for (k = 2; k; k--) {               /* requested and confirmed images of both pairs, then the unconfirmed ones */
        rom_boot_pair(KW_IMG_TYPE_BL1, 1, 2, rom_req & 3u, k);
        rom_boot_pair(KW_IMG_TYPE_FW, 3, 2, t ? t + 2u : 0u, k);
    }
    dev_close();
}

void rom_main(void)
{
    struct kw_share *s = SHARE;
    uint32_t *w = &s->version, i, rec, m, strm;

    chip_early_init();
    for (i = 0; i < 8; i++)
        w[i] = 0;
    s->version = 1;
    s->rom = (uint32_t)KW_CHIP_ID << 16 | KW_ROM_VERSION;
    s->reset = (uint8_t)chip_reset_reason();
    s->cores = KW_CHIP_CORES;
    s->clk_hz = KW_CHIP_RESET_HZ;
    rom_req = request_take();
    if (rom_req & 0xFFu)
        s->flags = KW_INFO_F_REQ;
    strm = KW_ROM_STREAM && chip_stream_allowed();
    rec = (rom_req & KW_REQ_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (!strm && (rec || board_strap_recovery())) {
        s->flags |= KW_INFO_F_RECOVERY;             /* this ROM has no stream: a later stage serves it */
        rec = 0;
    }
    for (;;) {
        if (!strm || !(rec || board_strap_recovery()))
            for (m = board_media(); m; m >>= 8)
                scan(m & 0xFFu);
        if (strm && !dev_open(KW_MEDIUM_STREAM)) {
            s->medium = KW_MEDIUM_STREAM;
            m = rom_boot_pair(0, 0, 1, 0, 1);       /* returns only when the stream was refused */
            uart_putc('E');
            uart_putc(m);
        }
        board_fail_signal();                        /* nothing to start: show it, then try everything again */
        if (rec)
            rec--;                                  /* a request holds the media off for some rounds, a strap while it is set */
    }
}

/* Any exception while the relay word is 0 (or on a CPU with VTOR while the ROM's table is active). */
void rom_fault(void)
{
    board_fail_signal();
    chip_reset();
    for (;;)
        ;
}

#ifndef KW_HOST_TEST                    /* the section belongs to the ROM's linker script, not to a host object format */
/* Last 16 bytes of the ROM (contract note in docs/GUIDE.md); tools/romfix.py fills in the CRC. */
const uint32_t rom_end[4] __attribute__((section(".romend"), used)) = {
    0x4D4F524Bu, (uint32_t)KW_CHIP_ID << 16 | KW_ROM_VERSION, KW_CHIP_ROM_SIZE, 0
};
#endif
```

Order of a start: information block cleared and filled; request taken (bits 7:0 leave RAM before the first medium access, the
seconds stay for a BL1); then for ever: the media of the board in order, the stream, the failure signal. Per medium two passes
(contract 4.1): `k` = 2 takes the requested and confirmed images of the BL1 pair and of the firmware pair, `k` = 1 every usable one.

- Recovery: a request holds the media off for `KW_REQ_ROUNDS` = 10 rounds (each waits at least 2 s on the stream), a strap as long as
  it reads 1. A ROM whose stream is not built, or was removed by `chip_stream_allowed()`, sets flag 1 and uses the media.
- Flag 0 is set when bits 7:0 of the request held something; seconds alone are no request.
- `rom_fault()` asks for the reset through `chip_reset()` on both architectures.
- On a build machine `rom_end` is not built (its section name belongs to the ROM's linker script; a Mach-O compiler rejects it) and
  the harness ends `rom_main()` through `board_fail_signal()` (4.15 no. 8).
- A round with every medium absent lasts about 3 s at 8 MHz: twice 36 ms and 50 silent CMD1 tries for the eMMC, 0.5 s for the NOR,
  2 s on the stream (4.12).

### 4.3 Image: `src/rom_image.c`

```c
#include "rom.h"

uint8_t rom_blk[512] __attribute__((aligned(4)));

struct cand {
    struct kw_img_hdr h;                /* the header as it was checked: no field is read from the medium twice */
    uint8_t conf, rank;                 /* rank: 0 unusable, 1 unconfirmed, 2 confirmed, 3 requested */
};

#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

static void set_rej(uint32_t slot, uint32_t code)
{
    if (slot - 1u < 4u)
        SHARE->reject[slot - 1u] = (uint8_t)code;
}

static uint32_t hdr_check(const struct kw_img_hdr *h, uint32_t type)
{
    uint32_t i, max, total;

    if (h->magic != KW_IMG_MAGIC)
        return KW_RJ_MAGIC;
    if (h->hdr_version != 1)
        return KW_RJ_HDR_VERSION;
    if (rom_crc32(h, 124) != h->hdr_crc)
        return KW_RJ_HDR_CRC;
    if ((type && h->type != type) || h->type - 1u > 1u)
        return KW_RJ_TYPE;
    if (h->flags_req)
        return KW_RJ_FLAGS;
    if (h->cpu > 31 || !((KW_CHIP_CPU_ACCEPT >> h->cpu) & 1u))
        return KW_RJ_CPU;
    for (i = 0; ; i++) {
        if (i >= h->n_ids || i >= 8)
            return KW_RJ_IDENT;
        if (h->ids[i].chip == KW_CHIP_ID &&
            (!h->ids[i].board || !board_id() || h->ids[i].board == board_id()))
            break;
    }
    max = (h->type == KW_IMG_TYPE_BL1 ? KW_SLOT_BL1 : KW_SLOT_FW) - 4096u;
    if (h->payload_size - 8u > max - 8u || h->sig_size > 4096u)
        return KW_RJ_RANGE;
    total = RND(h->payload_size) + RND(h->sig_size);
    if (total > max || (h->load_addr & 3u) || h->load_addr - KW_CHIP_CODE_BASE > KW_CHIP_CODE_SIZE ||
        total > KW_CHIP_CODE_BASE + KW_CHIP_CODE_SIZE - h->load_addr ||
        (h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    if (h->min_rom > KW_ROM_VERSION)
        return KW_RJ_MIN_ROM;
    if (h->type == KW_IMG_TYPE_FW && h->min_bl1)
        return KW_RJ_MIN_BL1;
#if KW_ROM_HAS_FLOOR
    if (h->rollback < rom_floor(h->type))
        return KW_RJ_ROLLBACK;
#endif
    return 0;
}

static uint32_t examine(uint32_t type, uint32_t slot, uint32_t want, struct cand *c)
{
    uint32_t r;

    c->rank = 0;
    if (dev_read(slot, 0, 1, rom_blk))
        return KW_RJ_READ_HDR;
    memcpy(&c->h, rom_blk, sizeof(c->h));
    r = hdr_check(&c->h, type);
    if (r)
        return r;
    if (dev_read(slot, 1, 1, rom_blk))
        return KW_RJ_READ_HDR;
    c->conf = *(const uint32_t *)(const void *)rom_blk == (c->h.hdr_crc ^ KW_K_CONFIRM);
    c->rank = (uint8_t)(slot && slot == want ? 3 : c->conf ? 2 : 1);
    return KW_RJ_USABLE;
}

static uint32_t load(uint32_t slot, const struct cand *c)
{
    const struct kw_img_hdr *h = &c->h;
    uint8_t *p = ram_ptr(h->load_addr);

    if (dev_read(slot, 8, (RND(h->payload_size) + RND(h->sig_size)) >> 9, p))
        return KW_RJ_READ_PAYLOAD;
    if (rom_crc32(p, h->payload_size) != h->payload_crc)
        return KW_RJ_PAYLOAD_CRC;
    if (rom_sig_check(h, p, p + RND(h->payload_size)))  /* the checked header, the payload, the signature block in RAM */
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
    if (c->h.type == KW_IMG_TYPE_BL1) {
        s->bl1_slot = (uint8_t)slot;
        s->bl1_how = (uint8_t)how;
        s->bl1_version = c->h.version;
    } else {
        s->fw_slot = (uint8_t)slot;
        s->fw_how = (uint8_t)how;
    }
    if (chip_wdt_arm(how == 2u ? rom_req >> 8 : 0u))    /* starts one for a trial with seconds; 1 = a watchdog runs */
        s->flags |= KW_INFO_F_WDT;
    if (KW_ROM_HAS_SIG && c->h.sig_size)                /* a real hook accepted a signature block */
        s->flags |= (uint8_t)(c->h.type == KW_IMG_TYPE_BL1 ? 0x08 : 0x10);
    s->crc = rom_crc32(&s->version, 28);
    rom_jump(c->h.entry);
}

uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank)
{
    struct cand c[2];
    uint32_t i, k, r = 0, first = 0;

    c[0].h.version = 0;
    c[1].h.version = 0;
    c[1].rank = 0;
    for (i = 0; i < nslots; i++) {
        r = examine(type, slot0 + i, want, &c[i]);
        set_rej(slot0 + i, r);
    }
    if (c[1].rank > c[0].rank || (c[1].rank == c[0].rank && c[1].h.version > c[0].h.version))
        first = 1;
    for (k = 0; k < 2; k++) {
        i = first ^ k;
        if (c[i].rank < minrank)
            continue;
        r = load(slot0 + i, &c[i]);
        if (!r)
            start(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
    }
    return r;
}
```

- `hdr_check()` is contract 2.3 line by line, in that order. All fields sit at their natural alignment: no unaligned access on
  ARMv6-M. `payload_size - 8u > max - 8u` tests both ends without a wrap; `total` is formed only after both sizes are known to be
  small. `entry` is a multiple of 4 on every CPU (contract 2.2).
- `examine()` copies the 128 header bytes into the candidate and checks the copy. From then on every field (sizes, addresses, CRCs,
  entry) comes from that copy and the signature hook gets the same copy: no field is read from a medium twice, and the stream, which
  only reads forward, is served like storage.
- `rank` 3 / 2 / 1 = class T / C / U of contract 4.1; with equal rank and version copy A (index 0) is first. `minrank` 2 = pass 1,
  1 = pass 2 and the stream. Pass 2 examines again, so it also retries a confirmed image whose load failed in pass 1.
- `load()` reads whole blocks straight to `load_addr` (no bounce buffer), then the CRC over `payload_size` bytes in RAM.
- `start()` is the only way out; `how` follows contract 4.1. Flag 2 is the answer of `chip_wdt_arm()`, which starts a watchdog only for
  a trial with seconds. Flags 3 / 4 are set only for an image that carries a signature block which a real hook accepted.
- Stack: deepest path `rom_main` -> `scan` -> `rom_boot_pair` -> `load` -> `dev_read` -> `emmc_read` -> `emmc_init` -> `host_cmd`;
  476 B in the simulated cold start from the boot areas [S], of which 264 B are the two candidates. Test S7 keeps it below 1 KiB of
  the 4 KiB loader data area.

### 4.4 Medium layer: `src/rom_dev.c`

```c
#include "rom.h"

static uint8_t medium;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */

int dev_open(uint32_t m)
{
    medium = (uint8_t)m;
    if (KW_ROM_EMMC && m == KW_ROM_EMMC)
        return emmc_init() && emmc_init();          /* identification gets a second try as well (R7) */
    if (KW_ROM_NOR && m == KW_MEDIUM_NOR)
        return nor_init();
    if (KW_ROM_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    for (; n; n--, blk++, dst += 512) {
        chip_wdt_kick();
        if (KW_ROM_EMMC == KW_MEDIUM_EMMC_BOOT && medium == KW_MEDIUM_EMMC_BOOT) {
            if (emmc_read(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + blk, dst))
                return -1;
        } else if (KW_ROM_EMMC == KW_MEDIUM_EMMC_USER && medium == KW_MEDIUM_EMMC_USER) {
            if (emmc_read(0, 2048u + slot_blk[slot] + blk, dst))
                return -1;
        } else if (KW_ROM_NOR && medium == KW_MEDIUM_NOR) {
            nor_read((slot_blk[slot] + blk) << 9, dst, 512);
        } else if (!KW_ROM_STREAM || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

void dev_close(void)
{
    if (KW_ROM_EMMC && medium == KW_ROM_EMMC)
        emmc_done();                    /* CMD0: device idle, user area selected */
    else if (KW_ROM_STREAM && medium == KW_MEDIUM_STREAM)
        uart_putc('K');
}
```

The conditions on `KW_ROM_*` are constants: what the board leaves out disappears and `--gc-sections` drops the driver. Slot places
are contract section 3. `dev_open()` gives the identification of the eMMC a second try from the controller reset.

### 4.5 eMMC device: `src/emmc_card.c`

| Step | Command | Argument | Answer | Bound |
|---|---|---|---|---|
| 1 | host reset, clock <= 400 kHz without a look at DAT0, then `KW_CHIP_EMMC_POWER_MS` (supply ramp; >= 74 clocks) | | | 100 ms per poll loop |
| 2 | CMD0 with the 80 initial clocks, sent at once | 0 | none | |
| 3 | CMD1, repeated every 1 ms; no answer in the first 50 tries: CMD0 again | 0x40FF8080 | R3: bit 31 = ready, bit 30 = sector addressing | 1,000 tries |
| 4 | CMD2 | 0 | R2 (not read) | 1 s |
| 5 | CMD3 | RCA 1 << 16 | R1 | 1 s |
| 6 | CMD7 | RCA << 16 | R1 | 1 s + busy 3 s |
| 7 | card clock to `KW_CHIP_EMMC_DIV_XFER` (<= 20 MHz, legacy timing) | | | |
| area | CMD6 0x02B30700; then CMD6 0x01B30100 / 0x01B30200 | | R1b, then CMD13: (R1 & 0x1F80) = 0x0900 | busy 3 s |
| read | CMD17 | block number, or x 512 when byte addressed | R1 + 512 bytes | 1 s without data |
| any error | steps 1 to 7 again, then area and read once more | | | once per block; once per `dev_open()` |
| end | CMD0 | 0 | | |

```c
#include "rom.h"
#include "emmc_host.h"

static uint8_t sector, area_now;

int emmc_init(void)
{
    uint32_t r, n;

    area_now = 0;
    if (host_init())
        return -1;
    rom_delay_ms(KW_CHIP_EMMC_POWER_MS);                /* supply ramp of the device; >= 74 clocks at 400 kHz */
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
        rom_delay_ms(1);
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
        if (!(KW_ROM_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area)) &&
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
```

- Supply: the device may be silent while its supply rises (up to 35 ms at 3.3 V [V]). The ROM waits `KW_CHIP_EMMC_POWER_MS` after it
  switched the supply on and, beyond that, repeats CMD0 for the first 50 unanswered CMD1. Experiment of the check: supply ready after
  1.5 to 30 ms started an old image from the second medium in the first form; now the eMMC image starts for 0 to 160 ms [S].
- One retry covers every command: a failed area switch, a failed CMD17 or failed data all lead to `emmc_init()` and one more try;
  `area_now` is 0 after it, so the area is selected again. The partition access left behind at the end does not matter: `emmc_done()`
  sends CMD0, which resets it to the user area [V].
- With layout 2 `emmc_area()` is not built: `KW_ROM_EMMC` is a constant (saves 144 B [S]).
- A device that needs longer than 1 s for CMD1 (the first power-up after partitioning can take 10 s on a real part [V]) is expected
  to be found in a later round of the main loop [A: each round starts with a controller reset and CMD0; that the device goes on
  with its internal initialisation over that is not stated in the notes. 6.5].

### 4.6 Host DW MSHC: `src/emmc_dw.h`, `src/emmc_dw.c`

Register offsets are the enum of the file [V]. Bits: CTRL 2:0 = controller, FIFO, DMA reset; CMD 5:0 index, 6 response, 7 long, 8 check
CRC, 9 data, 10 write, 13 wait for previous data, 15 send initialisation, 21 update clock only, 29 use hold register, 31 start;
RINTSTS 1 RE, 2 command done, 3 DTO, 6 RCRC, 7 DCRC, 8 RTO, 9 DRTO, 11 FRUN, 12 HLE, 13 SBE, 15 EBE; STATUS 9 data busy, 29:17 FIFO
count in words. Data FIFO at 0x200, 0x100 before version 2.40a: chip constant `KW_CHIP_EMMC_FIFO`.

`emmc_dw.h`, command words = index + 0x40 answer + 0x80 long + 0x100 CRC + 0x200 data + 0x2000 wait for the previous data:
`HC_CMD0_INIT` 0x8000, `HC_CMD0` 0, `HC_CMD1` 0x2041, `HC_CMD2` 0x21C2, `HC_CMD3` 0x2143, `HC_CMD6` 0x2146, `HC_CMD7` 0x2147,
`HC_CMD13` 0x214D, `HC_CMD17` 0x2351. CMD0 carries no wait bit: it is sent at once [V: bit 13 = 0].

```c
/* kw-rom: Synopsys DW MSHC (legacy IP), polling, 1 bit, single blocks. */
#include "rom.h"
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
```

- A clock change needs three "update clock" commands (0x80200000: taken at once, as the vendor driver sends them after a reset
  [V]); they never raise "command done", so only `start` is polled.
- `host_clock()` never waits for "not busy" (R20). Busy is waited for only after a command that got its answer (R1b: the IP does not
  report the end of busy, so every command without data ends with a poll of STATUS bit 9). CMD7 therefore has ended its busy time
  before the transfer clock is set.
- The FIFO is emptied by its fill count, not by the watermark interrupt bits: FIFOTH stays at its reset value. If the FIFO fills
  up the controller stops the card clock; nothing is lost [V].
- HTO (bit 10) is not an error here: the loop drains continuously. `use_hold_reg` is set on every command (<= 52 MHz) [V]; it needs a
  drive-clock phase that is not zero, which `chip_emmc_clock_on()` sets where the SoC has such a setting [V].
- Every poll loop serves the watchdog (`chip_wdt_kick()`, empty by default).

### 4.7 Host DWC_mshc (SDHCI registers): `src/emmc_sdhci.h`, `src/emmc_sdhci.c`

Register offsets are the enum of the file [V]. Bits: 0x0C = transfer mode (bit 4 read) + command << 16 (1:0 answer type, 3 CRC
check, 4 index check, 5 data, 13:8 index); present state 0 / 1 inhibit CMD / DAT; clock 0 internal enable, 1 stable, 2 card clock,
15:8 and 7:6 divider; software reset 0 all, 1 CMD line, 2 DAT line; interrupt status 0 command complete, 1 transfer complete, 5
buffer read ready, 15 error (error bits in 31:16).

`emmc_sdhci.h`, `HC(idx, fl, mode)` = ((idx << 8 | fl) << 16) | mode: `HC_CMD0_INIT` = `HC_CMD0` = HC(0, 0, 0), `HC_CMD1` HC(1, 0x02, 0),
`HC_CMD2` HC(2, 0x09, 0), `HC_CMD3` HC(3, 0x1A, 0), `HC_CMD6` HC(6, 0x1B, 0), `HC_CMD7` HC(7, 0x1A, 0), `HC_CMD13` HC(13, 0x1A, 0),
`HC_CMD17` HC(17, 0x3A, 0x10).

```c
/* kw-rom: Synopsys DWC_mshc (SDHCI register set), polling, 1 bit, single blocks. */
#include "rom.h"
#define B KW_CHIP_EMMC_BASE
enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, POWER = 0x29, CLOCK = 0x2C,
       TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
#define INT_CMD   0x0001u
#define INT_XFER  0x0002u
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
```

- Nothing latches in 0x30 until 0x34 is written, also for polling [V]. A failed command resets the CMD and DAT lines, as the vendor
  drivers do [V].
- The vendor area (card type bit, pads) differs between SoCs, its reset values are unknown: `chip_emmc_glue()`, PLACEHOLDER. Power
  byte `KW_CHIP_EMMC_PWR` (0x0F = 3.3 V on) and the divider encoding are chip constants because SoCs deviate [V].
- Card detect matters for a soldered eMMC too: while the input says "no card" the controller clears bus power and card clock. An SoC
  that does not tie the input forces it in `chip_emmc_glue()` (Host Control 1, 0x28 = 0xC0) [A]; without that no command ever leaves
  (experiment of the check on its model). Question 18.
- This driver never looked at DAT0 before its first command: the cases of R20 start on the model of the check [S: check].
- PIO on this IP is used by two public drivers only [V]: the first thing to verify on the chip.

### 4.8 SPI NOR: `src/nor.c`

```c
/* kw-rom: SPI NOR, read only: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read with 3 address bytes. */
#include "rom.h"

static void op(uint32_t code)
{
    spi_cs(1);
    spi_xfer(code);
    spi_cs(0);
}

int nor_init(void)
{
    uint32_t n, st;

    spi_init();
    op(0xAB);                                           /* out of deep power-down, should a firmware have left it there */
    rom_delay_ms(1);
    op(0x66);
    op(0x99);
    for (n = 500; n; n--) {                             /* an erase cut by the reset may still run */
        rom_delay_ms(1);
        spi_cs(1);
        spi_xfer(0x05);
        st = spi_xfer(0xFF);
        spi_cs(0);
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no chip (0xFF) or busy for ever */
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
```

The SPI controller is unknown. `src/ph_spi.c` implements `spi_init`, `spi_cs`, `spi_xfer` on three invented registers (control,
data, status); `src/ph_uart.c` implements `uart_init`, `uart_putc`, `uart_getc` on four (76 B and 116 B [S]). They are replaced when
the IPs are known; nothing else changes. An absent chip answers 0xFF: `nor_init()` gives up after 500 ms. 0xAB wakes a part that a
firmware left in deep power-down, where it ignores every other command; 1 ms later it accepts the reset pair [A: common opcodes; the
data sheet of the chosen part decides. Question 19]. QPI, 4-byte and continuous-read mode are the duty of board and firmware
(contract 3.2).

### 4.9 Recovery stream: `src/stream.c`

```c
/* kw-rom: recovery. The image file arrives over the UART in blocks of 512 bytes, each asked for with '?',
 * and is read like a medium. */
#include "rom.h"

static uint32_t pos;                    /* next block of the stream */

void stream_open(void)
{
    uart_init();
    pos = 0;
}

int stream_read(uint32_t blk, uint8_t *dst)
{
    uint32_t i;
    int c;

    if (blk < pos)
        return -1;
    for (;; pos++) {                    /* blocks before blk are received and overwritten */
        uart_putc('?');                 /* ready for the next 512 bytes: the sender waits for this (contract 3.3) */
        for (i = 0; i < 512; i++) {
            c = uart_getc(i ? 1000 : 2000);
            if (c < 0)
                return -1;
            dst[i] = (uint8_t)c;
        }
        if (pos == blk) {
            pos++;
            return 0;
        }
    }
}
```

The stream is a medium with one slot (number 0): `rom_boot_pair(0, 0, 1, 0, 1)` reads block 0 (header, any type), block 1 (state,
ignored), then block 8 onwards; blocks 2..7 of the file are received into the destination and overwritten. Every block is asked for
with `?`, and the sender sends nothing unasked (contract 3.3). What the ROM does between two blocks therefore costs no data: the
header CRC alone takes 3,474 cycles, 5 byte times at 115200 baud and 8 MHz [S: check], and a slower clock or a UART without FIFO
changes nothing. Inside a block the ROM polls again within 300 cycles of a byte, against 694 cycles per byte [S: check]. A firmware
with `min_bl1` != 0 is refused here too. Answer `K` from `dev_close()`, or `E` + code from the main loop. Checked on the host model:
an image of 16 blocks is asked for with 16 `?` and answered with `K` [S].

### 4.10 CRC and delay: `src/rom_lib.c`

`rom_crc32()`: start 0xFFFFFFFF; per byte `c ^= byte; c = tab[c & 15] ^ (c >> 4);` twice; result `~c`; `tab[i]` = the CRC-32 table
entry of `i << 4` (0x00000000, 0x1DB71064, 0x3B6E20C8, ... 0xBDBDF21C; 16 words). Every 4 KiB it calls `chip_wdt_kick()`.
`rom_delay_ms()`: per millisecond one `chip_wdt_kick()` and `KW_LOOPS_PER_MS` empty loop turns on a volatile counter (14 cycles per
turn on Cortex-M0 [S]). `memcpy` (byte loop, 18 B) copies the header; `memset` is added only if a build needs it;
`-fno-tree-loop-distribute-patterns` keeps the compiler from turning such a loop into a call of itself. With `KW_HOST_TEST` the
build machine's own `memcpy` is used.

### 4.11 Linker script and memory

`src/arm/rom.ld`, preprocessed with `chip.h`: `ROM` = `KW_CHIP_ROM_BASE`, `KW_CHIP_ROM_SIZE`; `RAM` = the loader data area, the last
4,096 bytes of data RAM. `.vectors` first, then text and read-only data; `.romend` at ROM size - 16; `.bss` at the start of the loader
data area (524 B); the stack from the end of data RAM down. `ASSERT(SIZEOF(.data) == 0)`. RAM the ROM writes: shared block bytes 0..47,
the loader data area, and code RAM inside the window of an image being loaded. Never: gates, the rest of data RAM.

End record (`rom_end`, contract-neutral, for mask verification and production test): last 16 bytes = 0x4D4F524B, chip id << 16 | ROM
version, ROM size, CRC-32 of all bytes before the CRC word. The unused bytes between code and end record are 0xFF
(`objcopy --gap-fill 0xFF`); `tools/romfix.py` checks that the file has the ROM size and writes the CRC.

### 4.12 Bounds of every wait

Every bound is a number of polls: `TMO(ms)` = ms x `KW_POLLS_PER_MS`, and `KW_POLLS_PER_MS` = reset clock in kHz /
`KW_CHIP_POLL_CYCLES`, rounded up. `KW_CHIP_POLL_CYCLES` is the fewest CPU cycles one turn of any poll loop of this ROM takes on the
chip, so no bound ends before its nominal time at the reset clock, and a slower clock or bus only lengthens it. `rom_delay_ms()` runs
`KW_LOOPS_PER_MS` = reset clock in kHz / `KW_CHIP_LOOP_CYCLES` turns per millisecond. The two cycle counts belong to the chip (CPU,
wait states); test S9 measures every wait of this list on the machine code and fails when one is shorter than its nominal time or
the delay longer than twice. Cortex-M0 without wait states [S]: 9 and 14; the bounds then last 1.00 x (busy, SPI byte, UART
transmit) to 2.56 x (command inhibit of DWC_mshc) their nominal time, `rom_delay_ms(10)` 10.03 ms.

Controller reset, clock update, command acceptance 100 ms; command done 1 s; busy 3 s; no data 1 s; supply ramp
`KW_CHIP_EMMC_POWER_MS`; CMD1 1,000 tries, the first 50 may stay unanswered; NOR busy 500 ms; SPI byte 10 ms; stream 2 s for the
first byte of a block, 1 s for each other. After a bound: one retry after a full re-initialisation (eMMC), then reject 0x10 or 0x20
and the next candidate, medium or round.

Watchdog service (`chip_wdt_kick()`): once per millisecond in `rom_delay_ms()` and `uart_getc()`, in every turn of a poll loop of the
eMMC hosts, per block in `dev_read()`, every 4 KiB in `rom_crc32()`. The longest stretch without it is the CRC of 4 KiB, 13 ms at
8 MHz [S]; the waits of SPI byte and UART transmit are bounded by 10 ms. A watchdog that runs from reset is supported from a period
of 50 ms (question 8); test S10 runs every scenario with a model watchdog of that period.

### 4.13 RISC-V start: `src/riscv/start.S` (DRAFT, never assembled)

```asm
/* kw-rom, RV32, machine mode. DRAFT: written without an assembler; compile, run and review before use. */
#include <chip.h>
#include <start.inc>
rom_reset:  csrw  mie, zero
            la    t0, rom_trap
            csrw  mtvec, t0                 # direct mode (bits 1:0 = 0); rom_trap is aligned for every BASE rule
            chip_core_id_asm a0, t0         # a0 = number of this hart, 0 = boot hart (mhartid need not be contiguous)
            chip_ram_guard_asm
            bnez  a0, rom_park
            li    t0, KW_CHIP_DATA_BASE
            sw    zero, 0(t0)               # relay word: the ROM takes traps itself (contract 5)
            li    sp, KW_CHIP_DATA_BASE + KW_CHIP_DATA_SIZE
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          call  rom_main
rom_park:   li    t0, KW_CHIP_CORES
3:          bgeu  a0, t0, 3b
            addi  t1, a0, -1
            li    t0, 12
            mul   t1, t1, t0
            li    t0, KW_CHIP_DATA_BASE + 48
            add   t1, t1, t0
            li    t2, 0x53544F50
4:          lw    t0, 0(t1)
            bne   t0, t2, 4b
            li    t2, 0x474F4F4F
            li    t3, 0x5345454E
5:          sw    t3, 4(t1)
            lw    t0, 0(t1)
            bne   t0, t2, 5b
            fence rw, rw
            fence.i                         # this hart must see the code another hart loaded
            lw    t0, 8(t1)
            jr    t0                        # a0 = hart number
rom_jump:   mv    t0, a0                    # a0 = entry
            fence rw, rw
            fence.i
            li    a0, KW_CHIP_DATA_BASE
            li    a1, 0x4342574B
            jr    t0
            .balign 256                     # mtvec keeps MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes [V]
            .option push
            .option norvc                   # every entry 4 bytes
rom_trap:   .rept 32                        # entry 0 serves direct mode, all of them a core that is always vectored
            j     rom_fault                 # rom_fault() resets through the chip's chip_reset(), PLACEHOLDER
            .endr
            .option pop
```

Against the first form: the trap entry is aligned and is a table (an unaligned address would have set reserved mode bits, and a core
that is always vectored would have jumped past a single instruction); hart 0 writes the relay word as contract 5 demands;
`rom_fault()` no longer writes an Arm register (`chip_reset()` is a hook that a RISC-V chip must name); the entry of an image is a
multiple of 4 on every CPU (contract 2.2), so `hdr_check()` is right as printed and an RV32 image aligns its first instruction.
Where a chip fixes `mtvec` to the ROM, `KW_CHIP_VECTOR_RELAY` makes `rom_trap` jump through the relay word when it is not 0. Smrnmi /
Smdbltrp CSRs and a core without Zifencei are chip options, unknown today. None of this was assembled: the file is a draft until a
RISC-V toolchain and a core model exist (R19).

### 4.14 Reproducing a frozen ROM bit for bit

1. What decides the bytes: the sources named in `MANIFEST.txt`, the flags of 3.3, the object order, compiler and binutils. Today:
   `arm-none-eabi-gcc (Arm GNU Toolchain 13.3.Rel1 (Build arm-13.24)) 13.3.1 20240614`, binutils 2.42.0.20240614. CMake (3.21 or
   later), Ninja or make and Python do not reach the bytes: no generated source, no archive, no glob.
2. Kept out: `__DATE__`, `__TIME__`, `__FILE__` (checked by `check_names.py`), absolute paths (`-ffile-prefix-map`), build id, LTO,
   libraries, link order by directory listing, locale (`LC_ALL=C`).
3. `tools/freeze.py make CHIP BOARD`: refuses uncommitted changes; builds twice in two new directories of different path length;
   compares `rom.bin` and the sections of `rom.elf`; writes `release/<chip>-v<ROM version>/` with `rom.bin`, `rom.elf`, `rom.map`,
   `rom.lst` and `MANIFEST.txt`: SHA-256 of `rom.bin` and of every input file, first `--version` line and SHA-256 of `cc1`, `as`, `ld`,
   `objcopy`, name and SHA-256 of the toolchain archive (`--toolchain-archive FILE`), the command lines with the source directory
   written as `.`, the commit id. Appends one line to `docs/FROZEN.md`.
4. `tools/freeze.py verify release/DIR` builds again and compares the SHA-256; on a mismatch it lists the manifest entries that
   differ. The toolchain archive and a machine image that runs it are stored with the mask data.

### 4.15 Invariants

1. Interrupts stay masked from the first instruction to the jump; the ROM enables none.
2. Every wait for hardware is bounded (4.12); the main loop itself never ends.
3. Bits 7:0 of the request are cleared in RAM before the first access to a medium.
4. No header field is used before the header CRC matched; no payload byte is executed before the payload CRC matched in RAM.
5. RAM written: 4.11, nothing else. A secondary core writes one word: `ack` of its gate.
6. No write, program or erase command leaves the ROM (6.3 checks the constants).
7. At the jump: contract section 7; `emmc_done()` has sent CMD0; the UART and SPI controllers are left enabled and idle.
8. On a build machine (`KW_HOST_TEST`) the same sources run: registers and RAM go to the models; `rom_jump()` and `chip_reset()` are
   functions of the harness that record the event and leave by `longjmp`; `board_fail_signal()` counts the rounds of `rom_main()`
   and leaves when the test's limit is reached; `rom_end` is not built; `memcpy` is the machine's own. Nothing else differs.

### 4.16 What the ROM deliberately does not do

No PLL or clock switch; no write to storage; no file system, no partition table; no CSD or EXT_CSD; no fast bus mode, no bus width
change, no DMA, no interrupt; no boot operation mode of eMMC; no hardware reset pin; no write protection; no decompression or
relocation; no signature check (call site only) and no claim of secure boot; no anti-rollback storage; no text output; no services
for later stages; no decision by chip or board name.

## 5 Configuration

**5.1 `chip.h` (numbers without suffix).** `KW_CHIP_ID`, `KW_ROM_VERSION` (one register across all chips, contract 9.2: kwc1 = 1,
kwc1_r1 = 2, kwc1s = 3; `docs/FROZEN.md` is the register), `KW_CHIP_CPU_ACCEPT` (bit n = CPU kind n), `KW_CHIP_ROM_BASE / _SIZE`,
`KW_CHIP_CODE_BASE / _SIZE`, `KW_CHIP_DATA_BASE / _SIZE`, `KW_CHIP_CORES`, `KW_CHIP_VECTOR_RELAY` (1 = no VTOR), `KW_CHIP_RESET_HZ`,
`KW_CHIP_POLL_CYCLES`, `KW_CHIP_LOOP_CYCLES` (4.12), `KW_CHIP_COREID_ADDR` (used by the placeholder `start.inc` only),
`KW_CHIP_EMMC_BASE`, `_FIFO`, `_DIV_ID`, `_DIV_XFER`, `_PWR`, `_POWER_MS` (from "supply on" to the first command: 36 = ramp of 35 ms
[V] + 1; 1 where the supply is up before the SoC leaves reset), `KW_CHIP_SPI_BASE`, `KW_CHIP_UART_BASE`, `_UART_DIV`,
`KW_CHIP_ERRATUM_<NAME>` (0 or 1). `chip.cmake`: `KW_CPU` (`cortex-m0` ...), `KW_ARCH` (`arm`, `riscv`), `KW_EMMC_HOST` (`dw`,
`sdhci`), `KW_CHIP_BASE` (name or empty). On the reference chips every address, the clock numbers and the core-number register are
PLACEHOLDERS; memory map as contract 9.3. Test chips (`kwc1h`, `kwc3`, `kwc4`, `kwc7`) have ids from 0x4B70..0x4B7F.

**5.2 Options.**

| Option | Default | Cost on Cortex-M0 [S] |
|---|---|---|
| `KW_ROM_EMMC` 0 / 1 / 2 | 1 | 976: card 398 + host 508 (DW), or 394 + 472 (DWC_mshc), + 70 in the medium layer; layout 2 saves the area switch (144) |
| `KW_ROM_NOR` | 1 | 332: 176 + SPI controller (placeholder 76) + 80 in the medium layer |
| `KW_ROM_STREAM` | 1 | 316: 104 + UART (placeholder 116) + 96 in main flow and medium layer |
| `KW_CHIP_VECTOR_RELAY` | 1 on ARMv6-M | 152: 192 + 24 instead of 64 |
| `KW_CHIP_CORES` > 1 | 2 | 68 |
| anti-rollback floor (a chip names `rom_floor`) | off | about 12 + the hook [A] |
| signature hook (a chip names `rom_sig_check`) | off | the verifier; hash lock 936, P-256 2,960 more [V] |
| `KW_ROM_SIZE_BUDGET` | 8192 | build fails above it |

**5.3 Derived chips, revisions, boards.** A derivative is a directory with a `chip.h` (or `board.h`, `hooks.h`) that includes its base
by a relative path inside `chips/` and redefines only what differs, plus a `chip.cmake` naming the base. `cmake/chain.cmake` puts the
derivative's directory before the base's on the include path, so `<chip.h>` is the derivative's for every source, and a file the
derivative lacks (`start.inc`, `hooks.h`) comes from the base; the `hooks.c` of every level is compiled. Two rules make this safe:

- Sources include `<chip.h>`, `<board.h>`, `<hooks.h>` in angle brackets only. A quoted include in a file of the base would find the
  base's header first and drop the derivative's differences without any diagnostic. `tools/check_names.py` refuses the quoted form.
- Every `chip.h`, `board.h` and `hooks.h` has an include guard of its own name; with one shared guard name the base's content would be
  skipped.

One base, at most three levels; cycles and unknown names stop the configuration. The preset `rev` checks that the revision's ROM
differs from the base's in the erratum code and in the version word of the end record.

```c
/* chips/kwc1s/chip.h: PLACEHOLDER derived chip */        /* chips/kwc1_r1/chip.h: PLACEHOLDER revision */
#ifndef KW_CHIP_KWC1S_H                                    #ifndef KW_CHIP_KWC1_R1_H
#define KW_CHIP_KWC1S_H                                    #define KW_CHIP_KWC1_R1_H
#include "../kwc1/chip.h"                                  #include "../kwc1/chip.h"
#undef  KW_CHIP_ID                                         #undef  KW_ROM_VERSION
#define KW_CHIP_ID        0x4B02                           #define KW_ROM_VERSION 2
#undef  KW_ROM_VERSION                                     #undef  KW_CHIP_ERRATUM_EMMC_RESET_TWICE
#define KW_ROM_VERSION    3     /* one register */         #define KW_CHIP_ERRATUM_EMMC_RESET_TWICE 1
#undef  KW_CHIP_CODE_SIZE                                  #endif
#define KW_CHIP_CODE_SIZE 0x00018000
#undef  KW_CHIP_DATA_SIZE                                  /* boards/kwb1n/board.h: PLACEHOLDER derived board */
#define KW_CHIP_DATA_SIZE 0x0000C000                       #ifndef KW_BOARD_KWB1N_H
#undef  KW_CHIP_CORES                                      #define KW_BOARD_KWB1N_H
#define KW_CHIP_CORES     1                                #include "../kwb1/board.h"
#undef  KW_CHIP_EMMC_BASE                                  #undef  KW_ROM_EMMC
#define KW_CHIP_EMMC_BASE 0x40018000   /* moved, and       #define KW_ROM_EMMC 0
   chip.cmake: KW_EMMC_HOST sdhci (IP replaced) */         #undef  board_media
#endif                                                     #define board_media() 3u
                                                           #endif
```

The test chips of the presets are derivatives of the same kind: `kwc1h` = kwc1 with `KW_EMMC_HOST sdhci`; `kwc4` and `kwc7` = kwc3
with another `KW_CPU`, CPU mask and host. No option of the build selects a CPU or a host apart from the chip.

An erratum is a named flag that the base defines as 0 and code tests as `if (KW_CHIP_ERRATUM_EMMC_RESET_TWICE) W(CTRL, 7);` (0 bytes
where it is 0). In a ROM errata are always fixed at build time: a revision has its own mask and its own ROM version. No source under
`src/` contains a chip or board name or compares an identity outside the identity check of `hdr_check()`: `tools/check_names.py`.
Adding a derivative touches its own directory and one preset.

## 6 Test plan

**6.1 Host tests** (`tests/host`, build machine's compiler, `-DKW_HOST_TEST`, the unchanged `src/*.c`; what the switch changes is listed
in 4.15 no. 8). `bus.c` routes `rd*/wr*` to the models and `ram_ptr` to arrays for code and data RAM that start filled with 0xA5. The
sources compile with Apple clang (arm64, Mach-O) and with gcc: the build machine of this design is a Mac, where the section attribute
of `rom_end` was an error in the first form.

| Model | Behaviour | Knobs |
|---|---|---|
| `model_emmc.c` device | states idle, ready, ident, stby, tran, data, prg; CMD0, 1, 2, 3, 6, 7, 13, 17; three areas; access bits volatile, cleared by CMD0; SWITCH_ERROR for a missing area; illegal command recorded for CMD13; DAT0 is released only while the card clock runs | absent; silent for n ms after power-on (supply ramp); CMD1 ready after n polls; byte or sector addressing; busy or sending when the controller is reset; a garbled response at command number n; CRC error or silence at block k; busy for ever; **any write or erase command fails the test** |
| `model_dw.c`, `model_sdhci.c` hosts | the register bits the drivers use with their side effects (self-clearing resets, `start` bit, clock-update commands, clock off after a controller reset, W1C status, FIFO count; SDHCI: nothing latches without status enable, inhibit bits, buffer-ready per block, card detect) | HLE once; response timeout; card detect not tied; a write to a locked register or a FIFO read when empty fails the test |
| `model_nor.c` + SPI | 0x03, 0x05, 0x66 / 0x99, 0xAB; busy for n status reads; 4-byte mode until reset; deep power-down until 0xAB | absent (0xFF); **program or erase opcode fails the test**; images after a power cut as fixtures: torn header, half-erased head (first 1,500 bytes), torn state word |
| `model_uart.c` | sender that gives 512 bytes for each `?`; receive FIFO of one byte; byte time of the line format | gaps, silence, early end, file shorter than the header says |
| `model_wdt.c` | watchdog with a period; fires (test failure) when not served in time | runs from reset / armed by the hook / absent |

| Test | Cases | Expected |
|---|---|---|
| T1 vectors | E1..E9, R1..R4 of the contract byte for byte; scenarios of I1..I3 | printed verdicts; information blocks equal to I1..I3 where the ROM writes them; requests after the ROM as printed |
| T2 selection | per pair: slot state {0xFF, 0x00, torn header, bad payload, unconfirmed, confirmed, stale confirm} squared x request {none, A, B, other} x version {<, =, >}: 1,176 cases with the other pair empty. Both pairs: BL1 pair {empty, confirmed, unconfirmed, requested} x firmware pair {confirmed, confirmed with `min_bl1` 1, unconfirmed, empty} x request. The story "first BL1 in the field": shipped without BL1, BL1 installed and requested, it hangs, three more starts, power cycle | the slot a reference function written from contract 4.1 (two passes) names; reject codes; in the story the firmware starts at every start after the trial |
| T3 limits | each term of contract 2.3 at its edge: size 7 / 8 / max / max + 1, total, load unaligned, window end +- 512, load 0xFFFFFE00 (wrap), entry at size - 8 / - 4, entry + 2, sig 4096 / 4097, n_ids 0 / 8 / 9, cpu 31 / 32, flags_req, min_rom, min_bl1, hdr_version 0 / 2 | the code of that term |
| T4 paths | BL1 good; no BL1; both BL1 payloads bad; firmware with min_bl1; nothing (stream delivers E1, E2; gap of 1.1 s); recovery request with a silent UART | BL1; firmware direct; firmware direct; 0x1A; how 4 and `K`; `E` + code; storage again after 10 rounds |
| T5 request | magic or check wrong; bits 7:0; seconds alone; firmware bits; recovery | ignored, magic cleared; bits 7:0 cleared in RAM before the first model access; flag 0 clear, nothing armed; bits 31:8 kept; stream only. `chip_wdt_arm` gets the seconds only for an unconfirmed requested slot; flag 2 follows its answer |
| T6 eMMC | both hosts x addressing x layout 1 / 2; CMD1 ready after 0, 999, 1001 polls; supply ready after 1, 10, 35, 60 ms with an older image in the second medium; device busy or sending at a warm reset; one garbled response at EVERY command position of a start; error at block k once / twice; switch error once / repeated; absent | right block numbers; found now / next round; the eMMC image starts; starts in the first round; the same image starts at every position; one re-initialisation / reject 0x20; one re-initialisation / reject 0x10; next medium after at most 0.3 s; last command CMD0 |
| T7 NOR | busy 0, 499, 501 ms; absent; 4-byte mode; deep power-down | started / next medium; mode cleared; woken |
| T8 order | `board_media()` variants, strap set and released | models are touched in that order; storage again when the strap is released |
| T9 RAM | after every scenario | only shared block bytes 0..47, loader data area and the loaded window differ from 0xA5; gates untouched |
| T10 watchdog | a watchdog of 50 ms from reset in every scenario of T4, T6, T7; none; armed by a trial | never fires inside the ROM; flag 2 set, clear, set |
| T11 hook | a test hook that recomputes the header CRC from `h` and reads the signature block, on storage and on the stream | accepts the good image on both, refuses after one changed byte; flags 3 / 4 only for an image with a block |

Already run with the code of section 4 on the models of the checks [S]: T2 single pair (1,176 cases, 0 differ) and the story; T6
warm reset, ramp and garbled responses; T4 recovery rounds and the stream; the kick gaps of T10 with nominal delays.

**6.2 Machine code** (`tests/sim`: the built `rom.elf` of `m0-dw` and `m0-sdhci` on `tests/m0sim`, Python models in `devices.py`):
S1 cold start, two cores: core 1 parks, core 0 loads a BL1 from boot area 1 and jumps; r0, r1, MSP, pc, PRIMASK, relay word and the
48 bytes of the shared block as expected. S2 a test image runs the gate protocol: core 1 arrives with r0 = 1; a third core stays in
the ROM. S3 relay: SVC and a pended line reach the image's handlers; with the word at 0 the ROM asks for a reset. S4 warm reset with
a request in RAM: the named slot starts once, the confirmed slot after the next reset; the same for a first BL1 on a device that
runs on the direct path. S5 three fall-backs. S6 an image through the UART model with real byte timing and a receive FIFO of one
byte. S7 stack depth in the loader data area. S8 instruction count for 60 KB. S9 every wait of 4.12 lasts at least its nominal time,
`rom_delay_ms()` at most twice. S10 a model watchdog of 50 ms never fires in S1, S4, S5, S6. The simulator has no barriers and no
bus timing. S1, S2, S7 and S9 were run with this code [S].

**6.3 Build checks** (targets of every preset; a failure fails the build): size per part and total; `check_insn.py`: on v6-M every
32-bit instruction is BL, MSR, MRS, DSB, DMB or ISB (the assembler accepts `msr basepri` for a Cortex-M0 silently [V]); no SVC, BKPT, UDF,
WFI, CPSIE; no `__aeabi_*` symbol; `.data` empty; no command word of CMD23, 24, 25, 35, 36, 38 among the `HC_CMD*` definitions and no
NOR opcode 0x02, 0x06, 0x20, 0x52, 0xD8 as argument of `op()` or as first byte after `spi_cs(1)` in `nor.c` (the check reads those
places, not every number of the sources); `check_names.py` (chip and board names, quoted includes of chip and board headers,
`__DATE__` and the like); warnings are errors. Presets `m0-dw`, `m0-sdhci`, `m3-dw`, `m4-sdhci`, `m7-dw`, `derived` (kwc1s with kwb1n)
and `rev` (kwc1_r1) all build and run their tests; `rv32` reports "not built" where no compiler exists.

**6.4 The folder alone** (`tools/check_alone.py`, a ctest with the label `alone`): (a) no file names a path outside the folder (`../`
beyond the root, absolute paths, the other projects' folder names outside prose); (b) the folder, copied without `.git` and build
directories into a new temporary directory, configures, builds and passes `host` and `m0-dw` there with `ctest -LE alone -j 2`: the
copy does not start the copy test again, and never more than two processes run.

**6.5 Not verifiable without hardware:** both host controllers on silicon (PIO on DWC_mshc, FIFO offset, clock update, card detect,
drive-clock phase), device timing and supply ramp, the reset clock and the cycle counts and so every bound in real time, RAM kept
over a warm reset and readable before it is written, that a reset reaches every core and DMA master, core number and release,
barriers, remap, all RISC-V code, the real UART and SPI controllers, straps, watchdog, the reset request. Assumptions about parts
[A]: CMD0 at 400 kHz recovers an eMMC left in HS200 / HS400; a device still in its first power-up is found in a later round; 0xAB
and 0x66 / 0x99 on the chosen NOR.

## 7 Sizes

**7.1 Measured** [S]: complete ROM of section 4 with placeholder SPI and UART, 2 cores, relay, eMMC + NOR + stream:
**3,216 B** (DW MSHC) / **3,176 B** (DWC_mshc) on Cortex-M0; 2,848 B on Cortex-M3 and M7 with VTOR (16-entry table); `.bss` 524 B, no
`.data`; stack 476 B in the simulated cold start.

**7.2 Budget** (`tools/budget.txt`, Cortex-M0; the build fails over a line or the sum):

| Part | Measured | Budget |
|---|---|---|
| vector table (48 entries) | 192 | 192 |
| reset, parking, relay, jump | 160 | 256 |
| main flow, request, information block, fault, end record | 348 | 512 |
| image: checks, order, load, start | 736 | 1,024 |
| CRC-32, delay, memcpy | 172 | 256 |
| medium layer | 226 | 320 |
| eMMC device | 398 (DW) / 394 | 640 |
| eMMC host (one) | 508 / 472 | 896 |
| SPI NOR | 176 | 256 |
| SPI controller | 76 (placeholder) | 512 |
| UART | 116 (placeholder) | 512 |
| stream | 104 | 192 |
| chip and board hooks: clock gates, pins, core number, reset reason, watchdog, strap, failure signal | 0 (placeholders) | 1,024 |
| **sum** | **3,212** + 4 of padding = 3,216 | **6,592** |

Gate `KW_ROM_SIZE_BUDGET` = 8,192 (half of the ROM); hard limit 16,368 (16 KiB less the end record). Free after the budget: 9,776 B,
enough for a hash lock (936) and a P-256 check (2,960) should the owner want them in ROM; their price is time (R14). RISC-V: not
measured, estimate 15 % above Cortex-M3.

## 8 Requires

- The contract 1.0; after tape-out it cannot change for this ROM.
- Tools: `arm-none-eabi-gcc` 13.3.1, CMake 3.21 or later, Ninja or make, Python 3.8 or later. The build installs nothing.
- From other projects: nothing. The chain test (`chain-test/`) takes `rom.bin` as a file; its stories are contract section 11.
- Once, by hand: the Cortex-M0 simulator is copied into `tests/m0sim/` and owned here from then on.
- From hardware: the answers of section 10.

## 9 Work packages

| WP | Content, files | After | Done when |
|---|---|---|---|
| R1 | skeleton: `CMakeLists.txt`, presets, toolchain files, `chain.cmake`, `rom.h`, `start.S`, `rom.ld`, placeholder chip (`chip.h`, `hooks.h`, `start.inc`) and board, `romfix.py`, `check_size.py`, `check_insn.py` | - | `m0-dw` builds a `rom.bin` of 16,384 bytes that parks and loops; checks run |
| R2 | `rom_main.c`, `rom_image.c`, `rom_lib.c`, `rom_dev.c`; host harness `bus.c`, `mkimg.c`, `vectors.h`; T1-T5, T8, T9 on a RAM-backed medium | R1 | tests pass; budget lines hold |
| R3 | `emmc_card.c`, both hosts, `model_emmc.c`, `model_dw.c`, `model_sdhci.c`, `model_wdt.c`; T6, T10 | R1 | T6 and T10 pass on both hosts |
| R4 | `nor.c`, `stream.c`, `ph_spi.c`, `ph_uart.c`, `model_nor.c`, `model_uart.c`, `send_image.py`; T7, stream cases | R1 | tests pass |
| R5 | `tests/m0sim` copy, `tests/sim` S1-S10 | R2-R4 | S1-S10 pass for `m0-dw` and `m0-sdhci` |
| R6 | derived chip, revision, derived board, `kwc3` and the test chips `kwc1h`, `kwc4`, `kwc7`, `check_names.py`; the RISC-V drafts, kept marked as never assembled until a toolchain and a core model exist | R1 | all Arm presets build; derived tests pass; the revision differs from its base |
| R7 | `freeze.py`, `check_alone.py`, `README.md`, `docs/` | R2 | two builds are identical; the folder passes alone |

R2, R3, R4, R6 and R7 run in parallel after R1.

## 10 Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Does the start of data RAM keep its content over a warm reset (request)? | yes; otherwise another carrier in `request_take()`, or no trial of images the ROM loads |
| 2 | Boot media, their order, and for eMMC boot areas or user area | eMMC boot areas, then SPI NOR; order by `board_media()` |
| 3 | Which Synopsys host on the first chip | DW MSHC; DWC_mshc on the derived placeholder |
| 4 | Recovery stream in ROM, line format, may an OTP bit remove it; one `?` per block of 512 bytes | on, 115200 8N1, yes; as written |
| 5 | How a core reads its number; are the other cores released with core 0 | one register read (placeholder); both ways work |
| 6 | Reset clock and tolerance (bounds, UART divider, card clock); CPU cycles of a poll and of a delay loop turn on the real core and bus | 8 MHz placeholder; 9 and 14 cycles; bounds are minimum times |
| 7 | VTOR or remap on the smallest CPU | relay |
| 8 | Watchdog IP; does it run from reset, and with which shortest period | hooks empty; from 50 ms it is served |
| 9 | Reset reason register; is SYSRESETREQ wired | reason 0 = unknown; yes |
| 10 | Signature in ROM (hash lock or P-256 with a key hash in OTP). A P-256 check takes about 12 s per image at the 8 MHz reset clock (2 s at 48 MHz [V]) | hook only |
| 11 | Frozen slot sizes: BL1 64 KiB, firmware 448 KiB, offsets of contract 3 | as written |
| 12 | Loader area 16 KiB at the end of code RAM, loader data 4 KiB at the end of data RAM | as written |
| 13 | SPI controller and UART IPs | placeholders |
| 14 | Budget gate 8 KiB and the 16-byte end record | as written |
| 15 | Is the supply of the eMMC switched by the ROM, or up before the SoC leaves reset; its ramp time | switched by the ROM: 36 ms wait at every start |
| 16 | Does every reset (watchdog, software request, pin) reach ALL cores and the DMA masters | yes. If not, a core could run old code while the ROM loads over it: the chip then needs a reset that does |
| 17 | May data RAM be read before it was written (no ECC or parity fault) | yes; else `chip_ram_guard_asm` |
| 18 | DWC_mshc: is card detect tied for the soldered eMMC. DW MSHC: drive-clock phase used with `use_hold_reg` | forced in `chip_emmc_glue()`; set in `chip_emmc_clock_on()` |
| 19 | The NOR part: deep power-down, QPI, 4 KiB erase, ECC units of 16 bytes | 0xAB is sent; the firmware never leaves QPI or 4-byte mode; 4 KiB erase and one program per 16 bytes are enough |
| 20 | Rounds a recovery request holds the media off | 10 (at least 20 s) |
