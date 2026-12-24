# kw-rom and kw-bl1 in the layout of kw-rtos (Zephyr style)

Design, 2026-12-24. Order of the owner (14:15): the ROM code and the BL1 get the same structure as kw-rtos. This note
replaces, in STRUCTURE only, R1 and R18 of `kw-rom.md`, B1 of `kw-bl1.md` and the sections 2, 3.2, 3.3, 5.1, 5.3 of both.
Every decision about behaviour, the boot contract, every test case, the size gate of 8 KiB and bit-for-bit reproduction stand.
Marks: [M] measured with a throw-away sketch of both projects in this layout (generator, class headers, drivers with tables,
compiled with the projects' flags, run through today's emulator tests); [A] assumption that the implementer checks first.

Sections 1 to 7 hold for both projects. Section 8 is kw-rom, 9 is kw-bl1, 10 the order of work, 11 the open points.
Each project is written by one person who sees this note and the own project only. "Same structure, not same files": every
file named here exists once per project, written or copied by hand; no build step reads another project.

## 0 Result

1. Top level of both projects: `arch/ boards/ cmake/ doc/ drivers/ dts/ include/ lib/ scripts/ soc/ subsys/ tests/` (kw-rom also
   `release/`). `src/ chips/ tools/ docs/` are gone. A directory with no content does not exist.
2. A chip is `soc/<soc>/` (`soc.cmake`, `soc.dtsi`, optional `kw_soc.h`, `kw_soc_asm.inc`, sources); a board is `boards/<board>/`
   (`board.cmake`, optional `board.dts`, `kw_board.h`, sources). **A board names its SoC**; a build is chosen by `KW_BOARD` alone.
3. Hardware facts are devicetree text. `scripts/kwdtgen.py` (one file, at most 450 lines, standard library) turns it into
   `devicetree_facts.h` (plain `#define` lines for C, assembly and linker script), `devicetree_generated.h/.c` (configuration
   and device objects) and `devicetree_generated.cmake` (source list). No macro machinery; no code compares a name.
4. A driver is one source per IP under `drivers/<class>/` with `const struct kw_<class>_ops <driver>_api`. A device is
   `const struct kw_device { api, cfg }` (8 B). A call is one jump: `dev->api->op(dev, ...)`. Polling only, no allocation, no
   registration, no init list: the boot flow calls what it needs, in the order of today.
5. A device that a board does not enable has no object and its driver is not compiled (5). Cost [M]: +236 B (ROM) and
   +248 B (BL1) on Cortex-M0, board `ref_m0`. Proof that behaviour is unchanged: 6.

## 1 Layout and names

### 1.1 Directories

Top level: 0.1; every file: 8.1; `<class>_core.c` exists only where a class has common code (`mmc`).

### 1.2 SoC names (ids of the contract unchanged)

| Today kw-rom | Today kw-bl1 | New `soc/` | Base | Id, note |
|---|---|---|---|---|
| `kwc1` | `kwc1` | `kwref_arm` | - | 0x4B01; Cortex-M0, 2 cores, DW MSHC; the reference chip, as in kw-rtos |
| `kwc1_r1` | `kwc1_r1` | `kwref_arm_r1` | `kwref_arm` | revision with one erratum (ROM mask 2) |
| `kwc1s` | `kwc1s` | `kwref_arm_s` | `kwref_arm` | 0x4B02; less RAM, DWC_mshc at another address (ROM mask 3; ROM: 1 core) |
| `kwc1h` | - | `kwref_arm_h` | `kwref_arm` | test 0x4B71: the other host IP at the same address |
| `kwc1t` | - | `kwref_arm_t` | `kwref_arm` | test 0x4B72: 12 MHz, clock gates, hooks |
| - | `test_m0v` | `kwref_arm_v` | `kwref_arm` | test 0x4B70: VTOR and a PLL target |
| `kwc3` | `test_m3` | `kwref_arm_m3` | ROM -, BL1 `kwref_arm` | test: Cortex-M3 |
| `kwc4`, `kwc7` | `test_m4`, `test_m7` | `kwref_arm_m4`, `kwref_arm_m7` | ROM `kwref_arm_m3`, BL1 `kwref_arm` | test: Cortex-M4, M7 |
| `kwcv` | `test_rv32` | `kwref_rv32` | ROM -, BL1 `kwref_arm` | RISC-V draft, never assembled |

Every directory keeps the base it has today. Board names follow kw-rtos (8.2). Every (chip, board) pair that a preset builds
today becomes a board directory; a pair that only a test builds is made by the third argument of `kw_chain()` (1.3), never from
the command line. Contract 9.2 calls the chips 0x4B01 "kwc1" and 0x4B02 "kwc1s"; `doc/devicetree.md` says once that these are
`kwref_arm` and `kwref_arm_s`. Only the ids are contract, the names are not.

### 1.3 Prefixes, variables, presets

- No file of a project names another project's folder (`scripts/check_alone.py` refuses it, in comments too): the words "as in
  kw-rtos" of this note never go into a source.
- C: `kw_` for device, class, driver-facing and library functions (`kw_mmc_read`, `kw_spi_xfer`, `kw_crc32`, `kw_delay_ms`);
  `<driver>_` for a driver's statics and its `<driver>_api`; `soc_` and `board_` for hooks; `rom_` / `bl1_` stay for the boot
  flow (`rom_main`, `rom_boot_pair`, `rom_jump`, `rom_fault`). The medium layer becomes `medium_open / _read / _close / _mark`
  (was `dev_*`; "dev" now means a device object), `dev_medium` becomes `medium_now`. A driver's functions are `static` and
  called `<driver>_<member of the table>` (`dw_mshc_set_clock`, `xspi_xfer`, `spi_nor_init`, `clkc_init`): the emulator tests find
  them by these names in the ELF file. Headers of the project are included in angle brackets, except a driver's private header.
- Facts: `KW_DT_*` (generated, never written by hand). Software options (kw-bl1 only): `KW_CFG_*`, defaults in
  `include/kw/kw_config.h` behind `#ifndef`, set per board by `KW_BOARD_CONFIG` in `board.cmake` (list of `NAME=VALUE`). The level
  nearest to the chosen board wins; `kw_chain()` merges the levels, so that the compiler gets one `-D` per name (two are an error).
- CMake: `KW_BOARD` (cache, required for a target build), `KW_BOARD_BASE`, `KW_SOC` (in `board.cmake`), `KW_SOC_BASE`,
  `KW_ARCH`, `KW_CPU` (in `soc.cmake`: the two things the toolchain file must know before anything is compiled),
  `KW_SOC_SOURCES`, `KW_BOARD_SOURCES`, `KW_BOARD_CONFIG`, `KW_SIZE_BUDGET` (was `KW_ROM_SIZE_BUDGET` / `KW_BL1_SIZE_BUDGET`,
  default 8192), `KW_DT_*` (set by `devicetree_generated.cmake`). Gone: `KW_CHIP`, `KW_CHIP_BASE`, `KW_EMMC_HOST`, `KW_SPI`,
  `KW_UART`, `KW_CHIP_SOURCES`. `KW_BL1_PACK_ARGS` stays. An unknown `KW_*` variable set by a `soc.cmake` or `board.cmake`
  stops the configuration.
- Two functions, because one configuration makes several trees (host tests; the base a derivative is compared with):
  `kw_chain(<out> <board> [<soc>])` in `cmake/kw_chain.cmake` needs no compiler and sets `<out>_SOC`, `_ARCH`, `_CPU`,
  `_INCLUDES` (order of 4, without `gen`), `_SOURCES` (SoC, then board, base first), `_CONFIG`, `_FILES` (each `soc.cmake` and
  `board.cmake` read); `<soc>` replaces the SoC of the board. `kw_dts(<out> <gen-dir> [OVERLAYS f...] [BINDINGS d...])` in
  `cmake/kw_dts.cmake` takes them, runs preprocessor and generator (3) and sets `<out>_DT_<X>` for each `KW_DT_<X>` of
  `devicetree_generated.cmake`.
- Presets: `host`, then one per board, named as the board, each with its `-make` twin (Unix Makefiles), as in kw-rtos.
  Output names and places do not change (`build/<preset>/rom.elf`, `rom.bin`, `bl1.elf`, `bl1.bin`, `bl1.img`).
- The toolchain file includes `cmake/kw_chain.cmake`, follows `boards/<KW_BOARD>/board.cmake` (and bases) to `KW_SOC`, then
  `soc.cmake` (and bases) to `KW_ARCH`, `KW_CPU`; it lists `KW_BOARD` in `CMAKE_TRY_COMPILE_PLATFORM_VARIABLES`.

### 1.4 Hooks: what stays a hook, what becomes a driver

| Today | New | Kind |
|---|---|---|
| `chip_early_init`, `chip_reset_reason`, `chip_stream_allowed` | `soc_early_init`, `soc_reset_reason`, `soc_stream_allowed` | SoC hook |
| `chip_emmc_clock_on`, `chip_emmc_glue` | `soc_emmc_clock_on`, `soc_emmc_glue` | SoC hook, called by the host driver: SoC glue, not IP |
| `chip_wdt_kick`, `chip_wdt_arm` | `kw_wdt_feed()`, `kw_wdt_arm(s)` | **driver**, class `watchdog` |
| `chip_clock_init` (kw-bl1) | `kw_clock_init()` | **driver**, class `clock` (`drivers/clock/clkc.c`) |
| `chip_reset` | `kw_arch_reset()` | arch (`<kw/arch.h>`), today's text of each project (kw-bl1: with its `dsb`): Cortex-M writes AIRCR; RISC-V calls `soc_reset()`, which `kw_soc.h` must name (`#error` otherwise) |
| `chip_fixups` (kw-bl1) | `soc_fixups` | SoC hook: a table by ROM version is SoC knowledge, not an IP |
| `rom_floor`, `rom_sig_check`, `bl1_floor`, `bl1_sig_check` | unchanged | SoC or board hook |
| `board_media` / `board_medium`, `board_id` | same names; defaults `KW_DT_BOOT_MEDIA`, `KW_DT_BOOT_MEDIA & 0xFF`, `KW_DT_BOARD_ID` | board hook only for a strap |
| `board_strap_recovery`, `board_fail_signal` | unchanged | board hook |
| `chip_core_id_asm`, `chip_ram_guard_asm` (`start.inc`) | `soc_core_id_asm`, `soc_ram_guard_asm` (`kw_soc_asm.inc`) | SoC assembly macros |

Watchdog and clock controller are IP blocks whose existence is a fact of the tree (kw-rtos has both as classes); reset is an
instruction sequence of the architecture. A hook works as today: `kw_soc.h` / `kw_board.h` declares the function and names it
by a macro of the hook's name (`#define soc_early_init() kwref_arm_t_early_init()`); `rom.h` / `bl1.h` gives every hook that is
not named its default behind `#ifndef`. These headers and `kw_soc_asm.inc` are included in angle brackets only; a derivative
includes its base as `<kwref_arm/kw_soc.h>` (the include path holds `soc/` and `boards/`), so no `../` is left. Every SoC
without a base has a `kw_soc.h` and (kw-rom only: kw-bl1 has no assembly macros) a `kw_soc_asm.inc`, every board without a base
a `kw_board.h`; the headers have the include guards `KW_SOC_<DIRECTORY>_H` and `KW_BOARD_<DIRECTORY>_H`. Registers that only a
hook uses are nodes of class `none` (3.3): `sys` of `kwref_arm_t` and of `kwref_rv32` (reset request), `strap` of `ref_m0_t`.
The trace macro of the fix-up table becomes `KWREF_ARM_FIX_TRACE`.

Headers. `kw/reg.h`: `rd32` ... `wr8`, `ram_ptr` (with `KW_HOST_TEST`: the calls of the harness), `KW_POLLS_PER_MS`,
`KW_LOOPS_PER_MS`, `TMO`. `kw/boot_share.h`: numbers, codes and structures of the contract. `kw/rom.h` / `kw/bl1.h` includes
`<devicetree_generated.h>`, `<kw_soc.h>`, `<kw_board.h>`, `<kw/reg.h>`, `<kw/boot_share.h>`, `<kw/arch.h>`,
`<kw/drivers/watchdog.h>` (BL1 also `kw_config.h`, `layout.h`, `clock.h`), gives the hooks their defaults and declares
library, boot flow, medium layer and stream. Every C file includes it first, then the class headers it uses. With
`KW_HOST_TEST`, `kw/arch.h` makes `kw_arch_reset()` the call `host_reset()`.

## 2 Device object and classes

```c
/* include/kw/device.h */
struct kw_device {                      /* const; 8 B */
    const void *api;                    /* const struct kw_<class>_ops * of the driver that serves the device */
    const void *cfg;                    /* const struct <driver>_cfg *, written by the generator; never NULL */
};
#define KW_API(dev, type) ((const type *)(dev)->api)
#define KW_INLINE static inline __attribute__((always_inline))
extern const struct kw_device kw_dev_absent;    /* declared, never defined (3.3, 5) */
```

Rules. (1) No `data` pointer: a driver that needs state keeps it in statics of its file (`.bss`); the generator therefore
refuses two enabled devices of one driver (E11). (2) A driver's table is `const struct kw_<class>_ops <driver>_api` with
external linkage; the generator declares it and writes `const struct kw_device kw_dev_<label> = { &<driver>_api, &<label>_cfg };`.
(3) A driver function starts with `const struct <driver>_cfg *c = dev->cfg;` and reaches registers as `rd32(c->base + OFF)`;
static helpers take `c` or the base, not the address as a constant. (4) No function of a driver is called by name from outside
its file. (5) Device objects and tables are `const`: in the ROM they are ROM, in BL1 part of the image (`.rodata`). (6) Nothing is
initialised before `main`: `rom_main` / `bl1_main` and the medium layer call `init` where today they call `host_init`,
`spi_init`, `uart_init`.

```c
/* include/kw/drivers/mmc.h   (kw-bl1 has the three additions marked B) */
enum { KW_MMC_CMD0_INIT, KW_MMC_CMD0, KW_MMC_CMD1, KW_MMC_CMD2, KW_MMC_CMD3, KW_MMC_CMD6, KW_MMC_CMD7, KW_MMC_CMD13,
       KW_MMC_CMD17, /* B: KW_MMC_CMD23, KW_MMC_CMD24, KW_MMC_CMD25, */ KW_MMC_NCMD };
struct kw_mmc_ops {
    int (*init)(const struct kw_device *dev);                           /* was host_init(): never waits for DAT0 */
    int (*set_clock)(const struct kw_device *dev, uint32_t div);        /* was host_clock(): the IP's own encoding */
    int (*cmd)(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp);   /* was host_cmd() */
    int (*read512)(const struct kw_device *dev, uint8_t *dst);          /* was host_read512() */
 /* B: int (*write512)(const struct kw_device *dev, const uint8_t *src);   was host_write512() */
    uint32_t word[KW_MMC_NCMD];         /* the host's own command word of each command: [KW_MMC_CMD17] = HC_CMD17, ... */
};
/* KW_INLINE, one jump each: kw_mmc_host_init(dev), kw_mmc_host_clock(dev, div), kw_mmc_host_read512(dev, dst), and */
KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{ const struct kw_mmc_ops *o = KW_API(dev, struct kw_mmc_ops); return o->cmd(dev, o->word[i], arg, resp); }
/* the eMMC device on a host: drivers/mmc/mmc_core.c (was emmc_card.c), the only user of the four calls above */
int  kw_mmc_init(const struct kw_device *dev);                                          /* was emmc_init() */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *dst);    /* was emmc_read() */
void kw_mmc_done(const struct kw_device *dev);                                          /* was emmc_done() */
/* B: int kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, const uint8_t *src); */

/* include/kw/drivers/spi.h */
struct kw_spi_ops {
    void     (*init)(const struct kw_device *dev);                      /* was spi_init() */
    void     (*cs)(const struct kw_device *dev, uint32_t on);           /* was spi_cs() */
    uint32_t (*xfer)(const struct kw_device *dev, uint32_t tx);         /* was spi_xfer() */
};
KW_INLINE uint32_t kw_spi_xfer(const struct kw_device *dev, uint32_t tx) { return KW_API(dev, struct kw_spi_ops)->xfer(dev, tx); }
/* kw_spi_init(dev), kw_spi_cs(dev, on): likewise */

/* include/kw/drivers/flash.h */
struct kw_flash_ops {
    int (*init)(const struct kw_device *dev);                                               /* was nor_init() */
    int (*read)(const struct kw_device *dev, uint32_t off, uint8_t *dst, uint32_t len);     /* was nor_read(); the
                                                    return type of today in each project (kw-bl1: void) */
 /* B: int (*program)(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len);   was nor_program() */
};                                      /* spi.h of kw-rom also has KW_SPI_TIMEOUT (was SPI_TIMEOUT) */
/* kw_flash_init(dev), kw_flash_read(dev, off, dst, len): KW_INLINE, likewise */

/* include/kw/drivers/serial.h */
struct kw_uart_ops {
    void (*init)(const struct kw_device *dev);                          /* was uart_init() */
    void (*putc)(const struct kw_device *dev, uint32_t c);              /* was uart_putc() */
    int  (*getc)(const struct kw_device *dev, uint32_t ms);             /* was uart_getc() */
    void (*flush)(const struct kw_device *dev);                         /* was uart_flush(); kw-rom only */
};
/* kw_uart_init(dev), kw_uart_putc(dev, c), kw_uart_getc(dev, ms), kw_uart_flush(dev): KW_INLINE, one line each, as above */

/* include/kw/drivers/watchdog.h: consumers name no device (as for clock.h), because every wait loop calls it. These two
 * headers include <devicetree_generated.h> for KW_DT_HAS_* and KW_DEV_*; all class headers include <kw/device.h> */
struct kw_wdt_ops {
    void (*feed)(const struct kw_device *dev);                          /* was chip_wdt_kick() */
    int  (*arm)(const struct kw_device *dev, uint32_t s);               /* was chip_wdt_arm(): 1 = a watchdog runs */
};
#if KW_DT_HAS_WATCHDOG
KW_INLINE void kw_wdt_feed(void) { KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->feed(KW_DEV_WATCHDOG); }
KW_INLINE int  kw_wdt_arm(uint32_t s) { return KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->arm(KW_DEV_WATCHDOG, s); }
#else
KW_INLINE void kw_wdt_feed(void) { }
KW_INLINE int  kw_wdt_arm(uint32_t s) { (void)s; return 0; }
#endif

/* include/kw/drivers/clock.h   (kw-bl1 only) */
struct kw_clock_ops { uint32_t (*init)(const struct kw_device *dev); };     /* was chip_clock_init(): Hz, 0 = unchanged */
#if KW_DT_HAS_CLOCK
KW_INLINE uint32_t kw_clock_init(void) { return KW_API(KW_DEV_CLOCK, struct kw_clock_ops)->init(KW_DEV_CLOCK); }
#else
KW_INLINE uint32_t kw_clock_init(void) { return 0u; }
#endif
```

An operation that a project does not use is not in its copy of the table (no NULL slots). How it reads in the code:

```c
/* subsys/boot/rom_medium.c */      if (KW_DT_BOOT_EMMC && m == KW_DT_BOOT_EMMC)
                                        return kw_mmc_init(KW_DEV_BOOT_MMC) && kw_mmc_init(KW_DEV_BOOT_MMC);
                                    if (KW_DT_BOOT_NOR && m == KW_MEDIUM_NOR)
                                        return kw_flash_init(KW_DEV_BOOT_FLASH);
/* drivers/flash/spi_nor.c */       const struct spi_nor_cfg *c = dev->cfg;     kw_spi_cs(c->bus, 1);  kw_spi_xfer(c->bus, 0x03);
/* drivers/mmc/mmc_core.c */        const struct kw_mmc_cfg *c = dev->cfg;      kw_mmc_host_clock(dev, c->div_id);
                                    kw_mmc_host_cmd(dev, KW_MMC_CMD17, lba, 0);
```

The command words stay where they are today, as `HC_CMD*` macros in the private header of each host (`drivers/mmc/dw_mshc.h`,
`dwcmshc.h`); the driver's table is filled from them and the core names a command by its index. So the two host drivers keep
their code. The check of the storage commands (kw-rom: `scripts/check_insn.py`; kw-bl1: `scripts/check_names.py`, rule "storage")
stays in this form: (a) the `HC_CMD*` words of both headers hold only commands of contract 3.1 (unchanged); (b) every `.word`
entry is `[KW_MMC_CMDn] = HC_CMDn` with the same n; (c) the second argument of every `kw_mmc_host_cmd(` is a `KW_MMC_CMD\w+` name,
in kw-bl1 also the variable `cmd` of `kw_mmc_write()`, to which only such names are assigned; (d) `op()` and the first
`kw_spi_xfer()` after `kw_spi_cs(<bus>, 1)` have the bus as first and a plain allowed opcode as second argument; (e) kw-bl1:
`KW_MMC_CMD23`, `24`, `25` occur in `mmc_core.c`, `mmc.h` and the two `.word` tables only. (c) to (e) search all of `drivers/`,
`subsys/`, `lib/`. `emmc_host.h` (the pick of one header) is gone.

## 3 Devicetree

### 3.1 Source text: a subset of the notation of kw-rtos

The build runs the C preprocessor first (`${CMAKE_C_COMPILER} -E -x assembler-with-cpp -undef -nostdinc`, include path: the
SoC chain, `soc/`, the board chain, `boards/`, `dts/common/`; in the host build the compiler of the host: the result is the
same [M]) over a wrapper `<gen>/tree.pp.in`: `#include <board.dts>` plus one `#include` per overlay, so `#include`, `#define`,
`#if` and comments are the preprocessor's business. The generator reads the result with its line markers (errors name the
source file and line) and accepts:

- `/dts-v1/;` anywhere (ignored); `/ { ... };` any number of times (merged); a node `[label:] name[@unit] { ... };`;
  `&label { ... };` at top level (extends the node; later text wins, property by property).
- A property: `name;` (true) | `name = <c c ...>;` | `name = "text";` | `name = &label;`. A cell `c` is a number (decimal,
  0x hex), `&label`, or an expression in parentheses of numbers with `+ - * / << >> | & ~` (what `KB(64)` expands to).
- `/delete-node/ &label;` at top level, `/delete-node/ name;` and `/delete-property/ name;` inside a node.
- `status = "okay" | "disabled"`; no `status` = okay. SoC files declare every device `disabled`; a board enables it. A node of class
  `none` has no `status`. The boards of a project share the labels `emmc0`, `spi0`, `nor0`, `uart0`: every SoC uses them.
- Accepted and ignored, so that the files read like those of kw-rtos: `model`, `device_type`, `ranges`, `#address-cells`,
  `#size-cells`. `reg` is `<base size>` under `soc`, `<n>` for a `cpu` and for a device on a bus (the binding says which).
- Not accepted (E01): `&{/path}`, `/include/`, `/bits/`, `/memreserve/`, byte strings, string lists, labels on properties,
  `interrupts`, `clocks`. A parent that gets children later has a label (`soc: soc { ... }`, `cpus: cpus { ... }`).

### 3.2 Facts of the root, of `cpus` and of `chosen`

| Property (where) | Written as | Projects |
|---|---|---|
| `kw,chip-id` (root) | `KW_DT_CHIP_ID` | both |
| `kw,rom-version` (root) | `KW_DT_ROM_VERSION` | ROM |
| `kw,cpu-accept` (root) | `KW_DT_CPU_ACCEPT` | both |
| `kw,board-id` (root, board file) | `KW_DT_BOARD_ID` | both (ROM: 0) |
| `kw,rom`, `kw,code-ram`, `kw,data-ram` = `&node` (chosen) | `KW_DT_ROM_BASE/_SIZE` (ROM), `KW_DT_CODE_RAM_BASE/_SIZE`, `KW_DT_DATA_RAM_BASE/_SIZE` | both |
| `kw,loader-ram-size` (chosen) | `KW_DT_LOADER_RAM_SIZE` | BL1 |
| number of `cpu@n` nodes | `KW_DT_NUM_CPUS` | ROM (a BL1 runs on one core and knows no other: its trees have `cpu0` only) |
| `kw,vector-relay` (cpus; set by `armv6-m.dtsi`) | `KW_DT_VECTOR_RELAY` 0/1 | both |
| `kw,reset-hz` (ROM) / `kw,clock-hz` (BL1), `kw,poll-cycles`, `kw,loop-cycles` (cpus) | `KW_DT_RESET_HZ` / `KW_DT_CLOCK_HZ`, `KW_DT_POLL_CYCLES`, `KW_DT_LOOP_CYCLES` | both |
| `kw,coreid-reg` (cpus; optional: placeholder of `kw_soc_asm.inc`, a RISC-V hart has `mhartid`) | `KW_DT_COREID_REG` | ROM |
| `kw,cpu-kind` (cpus) | `KW_DT_CPU_KIND` | BL1 |
| `kw,boot-media = <m ...>` (chosen; media of the contract in order: 1 eMMC boot areas, 2 eMMC user area, 3 SPI NOR) | `KW_DT_BOOT_MEDIA` (first in bits 7:0), `KW_DT_BOOT_EMMC` 0/1/2, `KW_DT_BOOT_NOR` 0/1 | both |
| `kw,boot-mmc`, `kw,boot-flash`, `kw,recovery-uart`, `kw,watchdog`, `kw,clock` = `&node` (chosen) | `KW_DEV_BOOT_MMC`, `KW_DEV_BOOT_FLASH`, `KW_DEV_RECOVERY_UART`, `KW_DEV_WATCHDOG`, `KW_DEV_CLOCK`; `KW_DT_BOOT_STREAM`, `KW_DT_HAS_WATCHDOG`, `KW_DT_HAS_CLOCK` 0/1 | `kw,clock`: BL1 |
| every labelled node below `soc` whose `compatible` a binding knows, enabled or not | `KW_DT_<LABEL>_<MEMBER>` for each number of its cfg (`KW_DT_EMMC0_BASE`, `_FIFO`, `_DIV_ID`, ...; class `none`: `_BASE`); a missing property of a disabled node gives no line. For SoC and board hooks, the tests and step S2; never used under `arch/`, `drivers/`, `lib/`, `subsys/`, `include/` | both |
| every driver in the build | `KW_DT_HAS_<DRIVER>` 1 and its `defines` (3.3) | both |

`KW_DT_BOOT_EMMC`, `_NOR`, `_STREAM` replace `KW_ROM_EMMC` / `KW_BL1_EMMC`, `_NOR`, `_STREAM` with the same values. The cpu
node's `compatible` must be `"arm,<KW_CPU>"`, or `"riscv"` when `KW_CPU` begins with `rv` (E16): the build states the CPU once
for the compiler and the tree once for the reader, and the generator makes them agree.

### 3.3 Bindings and output

`dts/bindings/classes.json`: per class `{"ops": "struct kw_mmc_ops", "header": "kw/drivers/mmc.h", "sources": [...], "cfg":
[fields common to every driver of the class]}`. `dts/bindings/<class>/<driver>.json`: `{"compatible", "driver", "class",
"source", "cfg": [{"name", "type": "u8|u16|u32|dev", "prop" | "reg": 0 | "parent": true, "default", "min", "max", "enum"}],
"defines": ["kw,erratum-..." | {"prop", "default"}]}`. `source` and `sources` are paths from the project folder. `cfg` entries
become members of `struct <driver>_cfg` in this order (class members first, as `struct kw_<class>_cfg`); `defines` become
`#define KW_DT_<DRIVER>_<PROP>` (property name without `kw,`, upper case, `-` as `_`; boolean 0/1), written for every driver
in the build: they are for errata and for numbers that a static assertion needs, and cost 0 bytes where 0, as `if
(KW_CHIP_ERRATUM_...)` does today. A class `none` binding has no driver: its node gives `KW_DT_<LABEL>_BASE` only.

| Compatible | Driver, class | cfg | defines |
|---|---|---|---|
| (class `mmc`) | | `kw,div-id` -> `div_id` u8, `kw,div-xfer` -> `div_xfer` u8, `kw,power-ms` -> `power_ms` u8 (default 1) | |
| `snps,dw-mshc` | `dw_mshc`, mmc | `reg` -> `base` u32, `kw,fifo-offset` -> `fifo` u16 (0x100 or 0x200) | `kw,erratum-reset-twice` (ROM) |
| `snps,dwcmshc-sdhci` | `dwcmshc`, mmc | `reg` -> `base`, `kw,power-byte` -> `pwr` u8 | `kw,erratum-reset-twice` (ROM: the driver has the branch today) |
| `kw,placeholder-spi` | `xspi`, spi | `reg` -> `base` | |
| `jedec,spi-nor` | `spi_nor`, flash | parent -> `bus` (device of class spi); `reg = <0>` | |
| `kw,placeholder-uart` | `xuart`, serial | `reg` -> `base`, `kw,divider` -> `div` u16 | |
| `kw,placeholder-clkc` (BL1) | `clkc`, clock | `reg` -> `base` | `kw,pll-hz`, `kw,erratum-pll-slow-lock` |
| `kw,placeholder-sys` (registers that only a hook uses) | none | | |

Files written into `<build>/gen/` (each only when its text changed; first line `/* generated by scripts/kwdtgen.py from
boards/<board>/board.dts: do not edit */`; no date, no absolute path; nodes in source order, defines in the order of 3.2):
`devicetree_facts.h` (numbers without suffix or cast; `0x%08X`: `reg` values, `_BASE`, `_SIZE`, `CHIP_ID`, `CPU_ACCEPT`,
`BOARD_ID`, `CPU_KIND`, `COREID_REG`, `BOOT_MEDIA`; everything else decimal, here and in the cfg objects; order: 3.2 without
its last two rows, then per node in source order its cfg members, then per driver in link order `HAS_<DRIVER>` and its
defines), `devicetree_generated.h` (include guard; includes `<devicetree_facts.h>` and `<kw/device.h>`; cfg structures;
`extern const struct kw_device kw_dev_<label>;`; the role macros; a role without device is `#define KW_DEV_<ROLE>
(&kw_dev_absent)`, so code behind a constant-false `KW_DT_*` test still compiles and a use that survives is a link error),
`devicetree_generated.c` (includes the class headers; `extern const struct kw_<class>_ops <driver>_api;` the cfg objects,
static; the device objects), `devicetree_generated.cmake` (`KW_DT_DRIVER_SOURCES`, `KW_DT_CLASS_SOURCES`, `KW_DT_INPUTS` =
every file the preprocessor read, and the facts CMake needs: `KW_DT_ROM_SIZE`, `KW_DT_BOOT_STREAM`, `KW_DT_VECTOR_RELAY`,
`KW_DT_NUM_CPUS`, those the project has). The complete example is in 8.3.

Start code and linker script get their numbers by `#include <devicetree_facts.h>`: the script template is preprocessed as
today, `kw_soc_asm.inc` uses `KW_DT_COREID_REG`. `kw_dts.cmake` runs preprocessor and generator at configure time (the source
list depends on the result), writes the two command lines to `<gen>/commands.txt` (for the manifest of a frozen ROM) and puts
`KW_DT_INPUTS`, the bindings, the generator and every `soc.cmake` / `board.cmake` of the chain into `CMAKE_CONFIGURE_DEPENDS`:
touching any of them configures again; a generator error stops the configuration with the tool's line last.

### 3.4 Errors (`file:line: error: Enn: text`, exit code 1; each has one negative test)

| | |
|---|---|
| E01 | syntax: unexpected token, unterminated node or string, a construct outside the subset |
| E02 | `&label` that no node has |
| E03 | a label on two nodes |
| E04 | a cell is no integer, or does not fit in 32 bits |
| E05 | an enabled node whose `compatible` no binding knows (and a node under `soc` without `compatible`) |
| E06 | a property that neither the binding nor 3.1 / 3.2 knows (also on a disabled node whose `compatible` a binding knows; so with E08) |
| E07 | a property the binding or 3.2 requires is missing, or an enabled device has no label |
| E08 | a property of the wrong kind, or outside `min` / `max` / `enum` |
| E09 | a chosen memory reference is missing or names a node without `reg` |
| E10 | a chosen role names a disabled node or a node of another class |
| E11 | two enabled devices of one driver (class `none` has no driver) |
| E12 | an enabled device that no role and no enabled child uses (not class `none`) |
| E13 | an enabled device on a disabled bus |
| E14 | `kw,boot-media` names a medium twice, both eMMC layouts, a number outside 1..3, a medium whose role is empty, or lacks the medium of a role that is set |
| E15 | a memory region is empty or not a multiple of 4, two regions overlap, or (BL1) the loader size exceeds code RAM |
| E16 | no cpu, cpu numbers not 0..n-1, cpus of different `compatible`, or `compatible` differs from `--cpu` |
| E17 | `/delete-node/` or `/delete-property/` of something that does not exist |
| E18 | a binding file is wrong: unknown key or type, two bindings for one `compatible`, a class not in `classes.json`, or two facts of one name |

Call: `python3 scripts/kwdtgen.py --root DIR --in FILE.pp -b dts/bindings [-b DIR] --cpu KW_CPU --out GEN_DIR`. A directory of
`-b` after the first may lack `classes.json`. About 420 lines (the sketch, without E18 and with short texts: 287 [M]).
Standard library only; no iteration over a set.

## 4 Derivation

As in kw-rtos: `board.cmake` has `set(KW_BOARD_BASE <board>)` and `set(KW_SOC <soc>)`, `soc.cmake` has `set(KW_SOC_BASE
<soc>)`. One base, at most three levels; a cycle or an unknown name stops the configuration. A derivative states its
differences only and gets every file it lacks from its base. Include order, for the tree and for the compiler: `<build>/gen`,
`soc/<derived>`, `soc/<base>`, ..., `soc/`, `boards/<derived>`, `boards/<base>`, ..., `boards/`, `arch/<arch>/include`,
`include/`, `dts/common/` (tree only). A board file says `#include <soc.dtsi>` and gets the file of its own SoC, so a derived
board that only sets another `KW_SOC` needs no `board.dts`. If a level has a `soc.dtsi`, `kw_soc.h`, `kw_soc_asm.inc`,
`board.dts` or `kw_board.h` and a base, the file includes that of the base named in `soc.cmake` / `board.cmake` as
`<base/file>` and no other (`check_names.py`: a file that forgot it, or names another base, would lose the facts in between).
Sources of every level are compiled, base first; `--gc-sections` drops a function whose hook was re-pointed. The examples of
today in the new form (kw-rom numbers; kw-bl1: 9):

```dts
/* soc/kwref_arm_r1/soc.dtsi: silicon revision */
#include <kwref_arm/soc.dtsi>
/ { kw,rom-version = <2>; };
&emmc0 { kw,erratum-reset-twice; };
/* soc/kwref_arm_h/soc.dtsi: another host IP at the same address */
#include <kwref_arm/soc.dtsi>
/ { kw,chip-id = <0x4B71>; kw,rom-version = <0x7F71>; };
&emmc0 { compatible = "snps,dwcmshc-sdhci"; /delete-property/ kw,fifo-offset; kw,power-byte = <0x0F>; };
/* soc/kwref_arm_s/soc.dtsi: derived chip */
#include <kwref_arm/soc.dtsi>
/ { kw,chip-id = <0x4B02>; kw,rom-version = <3>; };
&code_ram { reg = <0x10000000 0x18000>; };
&data_ram { reg = <0x20000000 0xC000>; };
/delete-node/ &cpu1;
/delete-node/ &emmc0;                   /* moved: a node is named after its address, so it is written again */
&soc { emmc0: mmc@40018000 { compatible = "snps,dwcmshc-sdhci"; reg = <0x40018000 0x1000>; kw,power-byte = <0x0F>;
                             kw,div-id = <10>; kw,div-xfer = <0>; kw,power-ms = <36>; status = "disabled"; }; };
/* boards/ref_m0_n/board.dts: derived board, NOR only */
#include <ref_m0/board.dts>
&emmc0 { status = "disabled"; };
/ { chosen { kw,boot-media = <3>; /delete-property/ kw,boot-mmc; }; };
# boards/ref_m0_n/board.cmake:   set(KW_BOARD_BASE ref_m0)  set(KW_SOC kwref_arm)          (KW_SOC is inherited when absent)
# boards/ref_m0_r2/board.cmake:  set(KW_BOARD_BASE ref_m0)  set(KW_SOC kwref_arm_r1)       (no board.dts)
# soc/kwref_arm_m4/soc.cmake:    set(KW_SOC_BASE kwref_arm_m3)  set(KW_CPU cortex-m4)
```

An erratum is a boolean property on the node of the IP, listed under `defines` of the binding; the driver tests
`if (KW_DT_DW_MSHC_ERRATUM_RESET_TWICE)`. It is fixed at build time, as the ROM demands: a revision has its own mask. No file
under `arch/ drivers/ lib/ subsys/ include/` and no build file contains a SoC or board name, no such file uses the fact of a
device node (`KW_DT_<LABEL>_<MEMBER>` with a label from below `soc` of any tree and a cfg member of any binding, `_BASE` for class
`none`; not `KW_DT_CLKC_PLL_HZ`, which is a define of the driver), and none compares an identity outside the identity check of
`hdr_check()`: `scripts/check_names.py`. Its include rule holds for the new names (`devicetree_*.h`, `kw_soc.h`, `kw_soc_asm.inc`,
`kw_board.h` in angle brackets).

## 5 Cost [M]

Sketch against the binaries of today, same compiler and flags; bytes of the image:

| | ROM today | new | | BL1 today | new | |
|---|---|---|---|---|---|---|
| `ref_m0` (Cortex-M0, DW MSHC, NOR; ROM: stream) | 3,344 | 3,580 | +236 | 3,336 | 3,584 | +248 |
| `ref_m0_h` / BL1 `ref_m0_s` (DWC_mshc) | 3,316 | 3,608 | +292 | 3,260 | 3,572 | +312 |
| `ref_m0_n` (no eMMC) | 2,288 | 2,476 | +188 | 2,028 | 2,208 | +180 |
| ROM `ref_m0_s` / BL1 `ref_m0_rec` (stream) | 3,240 | 3,532 | +292 | 3,632 | 3,940 | +308 |
| BL1 `ref_m0_v` (VTOR, PLL) | | | | 3,212 | 3,472 | +260 |
| `ref_m3` | 2,968 | 3,354 | +386 | 3,152 | 3,520 | +368 |
| `ref_m4f` | 3,012 | 3,370 | +358 | 3,152 | 3,500 | +348 |
| `ref_m7f` | 2,980 | 3,354 | +374 | 3,152 | 3,520 | +368 |
| with a watchdog driver (emulator test) | 3,488 | 3,830 | +342 | | | |

Of `ref_m0`: devices 32 (BL1 24), cfg objects 28 (20), tables 88 (92); the rest is code of the calls. RAM: `.bss` +0 to 8 B;
stack of the ROM 504 of 1,024 B (484). Acceptance limit on every preset: +400 B; above it the implementer stops and reports.
Time: no loss (CRC and copy of one byte: from eMMC 25.2 clocks, today 25.1; from NOR 73.3, today 76.3), and every bound of
`test_time` / `test_waits` still lasts at least its nominal time with today's `kw,poll-cycles` and `kw,loop-cycles`. If the
final code makes a wait too short, the number in `soc.dtsi` is corrected, never the test.

A device a board does not have leaves the image: no object, no cfg, no driver source in the build (nor `subsys/stream/stream.c`
without `KW_DT_BOOT_STREAM`: it names the UART, and a host linker does not forgive that), the branches of flow and medium
layer are constant false, and its role is `&kw_dev_absent`, which does not link: a planted call ends in "undefined reference to
`kw_dev_absent'" [M]. A ROM without eMMC holds no `mmc` symbol; one with eMMC alone no NOR, SPI, UART or stream symbol [M].

`budget.txt` keeps its lines with the new paths, except (ROM) `spi-nor 320`, (BL1) `main 448`, `medium 448`, `nor 448`, whose code
grows over or up to the line of today [M: 276; 396, 370, 382]; the library line names its three files; new lines `devicetree 128
gen/devicetree_generated.c`, BL1 `clock 256 drivers/clock/clkc.c`; the hooks line becomes `soc/*/*.c boards/*/*.c`. A watchdog
driver needs a line of its own when the first real one is written.

## 6 Tests and the proof that behaviour did not change

- **Move** (content unchanged apart from paths and names): every host C test, every emulator test, the simulator and its
  self-test, the script tests (table in 8.1).
- **Change**: tests that name a chip, a board, a preset, a hook, a fact, a function, `tools/` or `src/`; the cases of
  `check_names` and `check_insn` (rules of 2 and 4); derivative tests (the comparison of the binaries stays; kw-bl1 compares
  the two `clkc.o` with an overlay that enables `clkc`). kw-bl1 cases about `KW_SPI`, `KW_UART`, `KW_EMMC_HOST` keep their
  meaning in the new form: another or an unknown `compatible` (E05); "a chip with a controller of its own" adds a driver, a
  binding, a SoC and a board to the copy; `KW_BL1_EMMC` out of range is E14.
- **Host tests** keep building the real trees, derivatives included. What `tests/host/env/` and `opt/` do by `#include_next`
  stays, as layers in `tests/harness/env/` in front of `<build>/gen`: `kw_soc.h`, `kw_board.h` (hooks, media, id, strap;
  kw-bl1: fix-up trace), `kw/drivers/watchdog.h` (`#define kw_wdt_feed()` and `kw_wdt_arm(s)` to the harness after the real
  header. It must be a macro at the call: kw-bl1 passes `__func__`, by which its clock charges the time of `kw_delay_ms` and
  `kw_crc32`); kw-bl1 also `devicetree_facts.h` (code RAM base, board id, `BOOT_EMMC`, `_NOR`, `_STREAM` as variables),
  `kw/kw_config.h` (options as variables) and `kw/drivers/clock.h` (`#define kw_clock_init() (t_opt.pll ? kw_clock_init() :
  0u)`) [M: compiles and links with and without `T_SHIPPED`]. Facts that only take another number are overlays in
  `tests/harness/dts/`: kw-rom `user.overlay` (media 2, 3), `lean.overlay` (eMMC only), `large_ram.overlay` (code RAM
  0x100000); kw-bl1 `all.overlay` (UART and clock controller on, 48 MHz, cycle counts 54 and 84). The model of the eMMC host
  follows `KW_DT_HAS_DW_MSHC`. The tests of a driver call the class functions.
- **Emulator tests** call a driver's function by its symbol (1.3) with the address of `kw_dev_<label>` as first argument;
  tests that know function names (`host_init` in the derivative test, `uart_getc` and `_clock_init` in kw-bl1) get the new
  ones. In the numbers file and `config.in` a fact that a tree may lack stands behind `#ifdef`, value 0 otherwise, and so do
  the defaults of `board_media()` / `board_medium()`. The watchdog of `tests/emu/wdt/` is a real driver with binding and
  overlay: it proves the class.
- **Derivatives.** Base of a chip: the same board with the base of its SoC (`kw_chain()` with three arguments). Base of a board: the
  base of the nearest level that has a `board.dts`, with the SoC of this build; without such a base the case does not exist.
- **New**: `tests/tools/test_kwdtgen.py`: golden output of the reference board, one negative case per error E01 to E18, equal
  output with `PYTHONHASHSEED` 0 and 1, an absent device (`ref_m0_n`: no mmc object, no `drivers/mmc/` source).
  `tests/devicetree/test_derived.py` (in the host build, all trees in one process): derived chip, revision, derived board,
  other host IP: the facts differ from the base in exactly the listed lines (`facts/<board>.h` = golden facts of every board).
  `scripts/check_tree.py` (run by `tests/tools/test_tree.py`): only the top-level directories of 0.1; every source under
  `drivers/` is named by a binding or by `classes.json`, and the reverse; every class has its header; every SoC has
  `soc.cmake` and `soc.dtsi`, every board `board.cmake`; no `chip.h`, `board.h`, `hooks.h`.
- **Proof.** (1) `tests/check-inventory.tsv` lists every case name of today; afterwards each exists or is in
  `tests/check-inventory.renames`; nothing is removed. (2) Step S2 of 10: binaries byte-identical. (3) Step S3: for every
  emulator story the bus hash is equal: SHA-256 over (read or write, address, size, value) of every access outside ROM and RAM
  in order, WITHOUT the reads of status registers: how often a loop reads them and what it sees (the fill count of the FIFO)
  depends on the speed of the code. Status registers, named by each model: DW MSHC 0x00, 0x2C, 0x44, 0x48; DWC_mshc 0x24,
  0x2C, 0x2F, 0x30; SPI 0x08; UART 0x04; clock controller 0x04. [M: equal in all 17 starts of kw-rom on each eMMC host and in
  77 of 78 starts of kw-bl1 (`ref_m0_n`, `ref_m0_rec`).] The other one is stopped by a limit of cycles, not by a jump or
  reset: such a start gets no hash; the file names it as "cut by the clock". Recorded from the binaries of today in
  `tests/emu/bus_golden.txt`. (4) The chain test (it belongs to none of the projects) passes with the new `rom.bin`,
  `bl1.img`.

## 7 Reproducibility and independence

Flags as today. Link order fixed in `CMakeLists.txt`: start code, `subsys/`, `lib/`, `KW_DT_CLASS_SOURCES`,
`KW_DT_DRIVER_SOURCES` (class order of `classes.json`, then node order), SoC and board sources base first,
`devicetree_generated.c`. Generated files carry no date and no absolute path. `-ffile-prefix-map` as today (project and build
directory). kw-rom, `scripts/freeze.py`: `make BOARD` (was `CHIP BOARD`; the SoC follows from the board) builds twice in two
directories, compares, and stores the four generated files under `release/<soc>-v<n>/gen/`; the register `doc/FROZEN.md` names
the SoC in its column "Chip". The devicetree is read when the build is configured, so the compiler's dependency list does not
show it: the inputs of the manifest are that list plus `KW_DT_INPUTS`, every file of `dts/bindings/`, `kwdtgen.py`, every
`soc.cmake` and `board.cmake` of the chain and everything under `cmake/` (now with a subdirectory); the commands are those of
the build log plus `gen/commands.txt`. The warning about PLACEHOLDER looks at the first five lines of every input under `arch/
boards/ drivers/ soc/`: the head comment of each file with invented numbers, `soc.dtsi` and `board.dts` included, says
PLACEHOLDER there. `verify` configures again and first compares the four texts (a changed generator or Python shows here),
then builds and compares `rom.bin`. `scripts/check_alone.py` keeps its rules (no path out of the folder, no name of another
project, a fresh copy builds and tests `host` and `ref_m0`).

## 8 Files

### 8.1 Old -> new (every file; "=" same name; a row without old file is new)

| kw-rom | kw-bl1 | New |
|---|---|---|
| `.gitignore`, `README.md`, `CMakeLists.txt`, `CMakePresets.json` | same | same place, rewritten for the layout |
| `cmake/arm-none-eabi.cmake`, `riscv.cmake`; `chain.cmake` | same | `cmake/toolchain/` =; `cmake/kw_chain.cmake` |
| | | `cmake/kw_dts.cmake`, `scripts/kwdtgen.py`, `scripts/check_tree.py` |
| `docs/GUIDE.md`, `contract-notes.md`, `FROZEN.md` | `docs/GUIDE.md`, `boot-contract.md` | `doc/` =; new `doc/devicetree.md`, `doc/drivers.md` |
| `src/rom.h` | `src/bl1.h`, `src/layout.h` | `include/kw/rom.h` / `bl1.h`, `boot_share.h`, `reg.h`; BL1: `layout.h`, `kw_config.h` |
| | | `include/kw/device.h`, `include/kw/drivers/mmc.h`, `spi.h`, `flash.h`, `serial.h`, `watchdog.h`; BL1: `clock.h` |
| `src/rom_main.c`, `rom_image.c`, `rom_dev.c` | `src/bl1_main.c`, `bl1_image.c`, `bl1_dev.c` | `subsys/boot/` =, but `rom_medium.c` / `bl1_medium.c` |
| `src/stream.c` | same | `subsys/stream/stream.c` |
| `src/rom_lib.c` | `src/bl1_lib.c` | `lib/utils/kw_crc.c`, `lib/utils/kw_delay.c`, `lib/libc/string.c` |
| `src/emmc_card.c`; `emmc_dw.c/.h`; `emmc_sdhci.c/.h` | same | `drivers/mmc/mmc_core.c`; `dw_mshc.c/.h`; `dwcmshc.c/.h` |
| `src/emmc_host.h` | same | removed |
| `src/nor.c`, `ph_spi.c`, `ph_uart.c` | same | `drivers/flash/spi_nor.c`, `drivers/spi/xspi.c`, `drivers/serial/xuart.c` |
| `src/arm/start.S`, `rom.ld`; `src/riscv/` same | `start.S`, `bl1.ld` | `arch/arm/kw_arm_start.S`, `rom.ld.in` / `bl1.ld.in`; `arch/riscv/kw_rv_start.S`, =`.in`; new `arch/<arch>/include/kw/arch.h` |
| `chips/<c>/chip.h`, `chip.cmake` (9 chips) | same (8 chips) | `soc/<s>/soc.dtsi`, `soc.cmake` (names: 1.2) |
| `chips/<c>/hooks.h` (kwc1, kwc1t, kwc3, kwcv), `start.inc` (kwc1, kwc3, kwcv) | `hooks.h` (kwc1, test_rv32) | `soc/<s>/kw_soc.h`; ROM `kw_soc_asm.inc` |
| `chips/kwc1t/hooks.c`, `sim.py` | `chips/kwc1/fixups.c`; `clock.c` | `soc/kwref_arm_t/soc.c`, `sim.py`; `soc/kwref_arm/fixups.c`; `drivers/clock/clkc.c` |
| `boards/kwb1/board.h` | same | `boards/ref_m0/board.dts`, `board.cmake`, `kw_board.h` |
| `boards/kwb1n/board.h`; `kwb1t/board.h`, `hooks.c`, `sim.py` | `kwb1n`, `kwb1r`, `test_user`: `board.h`, `board.cmake` | `boards/ref_m0_n/`; ROM `ref_m0_t/` (+ `kw_board.h`, `board.c`, `sim.py`); BL1 `ref_m0_n/`, `ref_m0_rec/`, `ref_m0_user/`: `board.dts`, `board.cmake` |
| | | `boards/<b>/board.cmake` for the other pairs (8.2) |
| | | `dts/bindings/classes.json`, `mmc/dw_mshc.json`, `mmc/dwcmshc.json`, `spi/xspi.json`, `flash/spi_nor.json`, `serial/xuart.json`; `none/sys.json`; BL1 `clock/clkc.json`; `dts/common/armv6-m.dtsi`, `armv7-m.dtsi`, `riscv.dtsi` |
| `tools/*` (8 scripts, `budget.txt`) | `tools/*` (5 scripts, `budget.txt`, `imgargs.in`) | `scripts/` = ; the comments of `chip.h` / `board.h` that explain a number move to `soc.dtsi`, `board.dts`, `doc/devicetree.md` |
| `tests/m0sim/*.py`, `README.md`; `selftest.S`, `selftest.py` | `tests/m0sim/*.py`; `test_m0sim.py` | `scripts/kwemu/` =; `tests/emu/kwemu_selftest.S`, `tests/emu/test_kwemu.py` |
| `tests/host/CMakeLists.txt`; `bus.c`, `harness.h`, `main.c`, `mkimg.c/.h`, `reference.c/.h`, `tests.h`, `vectors.h` | `CMakeLists.txt`; `bus.c`, `host.h`, `main.c`, `mkimg.c`, `vectors.h` | `tests/CMakeLists.txt`; `tests/harness/` = |
| `tests/host/model_*.c` | same | `tests/models/` = |
| `tests/host/test_emmc.c`, `test_nor.c`, `test_wdt.c` | `test_emmc.c`, `test_nor.c` | `tests/drivers/` = |
| `tests/host/test_flow.c`, `test_hook.c`, `test_image.c`, `test_select.c`, `test_stream.c`, `test_vectors.c` | `test_image.c`, `test_info.c`, `test_powercut.c`, `test_return.c`, `test_stream.c`, `test_trial.c` | `tests/subsys/` = |
| `tests/host/env/chip.h`, `board.h`, `hooks.h` | `tests/host/opt/` same + `options.h` | `tests/harness/env/` (6): `kw_soc.h`, `kw_board.h`, `kw/drivers/watchdog.h`; BL1 also `devicetree_facts.h`, `kw/kw_config.h`, `kw/drivers/clock.h`, `options.h`; `tests/harness/dts/*.overlay` (6) |
| `tests/sim/*` (top level) | same | `tests/emu/` =, `CMakeLists.txt` included (BL1 `config.in`: the `KW_DT_*`, `KW_CFG_*` names) |
| `tests/sim/guard/start.inc`; `wdt/hooks.c`, `hooks.h` | | `tests/emu/guard/kw_soc_asm.inc`; `tests/emu/wdt/test_wdt.c`, `wdt.overlay`, `bindings/watchdog/test_wdt.json` |
| `tests/tools/*` | same | = |
| | | `tests/tools/test_kwdtgen.py`, `tests/tools/dt/` (cases, golden), `tests/tools/test_tree.py`, `tests/devicetree/CMakeLists.txt`, `test_derived.py`, `facts/<board>.h`, `tests/emu/bus_golden.txt`, `tests/check-inventory.tsv`, `.renames` |
| `release/<chip>-v<n>/` (none exists yet) | | `release/<soc>-v<n>/` with `gen/` |

### 8.2 Boards and presets

| kw-rom preset (pair today) | kw-bl1 preset (pair today) | Board = preset | `board.cmake` |
|---|---|---|---|
| `m0-dw` (kwc1, kwb1) | `m0-dw` (kwc1, kwb1) | `ref_m0` | `KW_SOC kwref_arm`; has `board.dts` |
| `m0-sdhci` (kwc1h, kwb1) | - | `ref_m0_h` | base `ref_m0`, SoC `kwref_arm_h` |
| `rev` (kwc1_r1, kwb1) | `m0-r1` (kwc1_r1, kwb1) | `ref_m0_r2` | base `ref_m0`, SoC `kwref_arm_r1` |
| `derived-emmc` (kwc1s, kwb1) | `m0-sdhci` (kwc1s, kwb1) | `ref_m0_s` | base `ref_m0`, SoC `kwref_arm_s` |
| tests only (kwc1, kwb1n) | tests only (kwc1, kwb1n) | `ref_m0_n` | base `ref_m0`; `board.dts`; BL1: id 0x0002, `KW_CFG_BL1_TRIALS=2` |
| `derived` (kwc1s, kwb1n) | `m0-derived` (kwc1s, kwb1n) | `ref_m0_s_n` | base `ref_m0_n`, SoC `kwref_arm_s` |
| `hooks` (kwc1t, kwb1t) | - | `ref_m0_t` | base `ref_m0`, SoC `kwref_arm_t`; `board.dts` (node `strap`), `kw_board.h`, `board.c`, `sim.py` |
| - | `m0-recovery` (kwc1, kwb1r) | `ref_m0_rec` | base `ref_m0`; `board.dts` |
| - | chain test only (kwc1s, kwb1r) | `ref_m0_s_rec` | base `ref_m0_rec`, SoC `kwref_arm_s` |
| - | (kwc1, test_user) | `ref_m0_user` | base `ref_m0`; `board.dts`; `KW_CFG_BL1_EMMC_RELIABLE=0` |
| - | `m0-vtor` (test_m0v, test_user) | `ref_m0_v` | base `ref_m0_user`, SoC `kwref_arm_v` |
| `m3-dw`, `m4-sdhci`, `m7-dw`, `rv32` (kwc3, 4, 7, kwcv; kwb1) | same (test_m3, _m4, _m7, _rv32; kwb1) | `ref_m3`, `ref_m4f`, `ref_m7f`, `ref_rv32` | base `ref_m0`, SoC `kwref_arm_m3`, `_m4`, `_m7`, `kwref_rv32` |

The pairs are those of today's `CMakePresets.json` [checked]. A row without `board.dts` is a directory with `board.cmake`
alone. Host tests: kw-rom `dw`, `dw_user`, `plain`, `lean`, `hooks` = `ref_m0` (+ overlay), `sdhci`, `sdhci_user` =
`ref_m0_h`, `derived` = `ref_m0_s_n`, `rev` = `ref_m0_r2`, `clock` = `kw_chain(... ref_m0 kwref_arm_t)`; kw-bl1 `host_dw` =
`ref_m0`, `host_sdhci` = `ref_m0_s` (both + `all.overlay`), `host_kwb1` = `ref_m0`, `host_kwb1n` = `ref_m0_s_n` (both as
shipped; new names `host_ref_m0`, `host_ref_m0_s_n`).

### 8.3 kw-rom: the reference chip, input and output complete

```dts
/* soc/kwref_arm/soc.dtsi: PLACEHOLDER reference chip, every number is invented */
#include <armv6-m.dtsi>                 /* is: / { cpus { kw,vector-relay; }; }; */
/ {
    kw,chip-id = <0x4B01>; kw,rom-version = <1>; kw,cpu-accept = <0x00000002>;
    chosen { kw,rom = &rom; kw,code-ram = &code_ram; kw,data-ram = &data_ram; };
    rom: rom@0 { reg = <0x00000000 0x4000>; };
    code_ram: memory@10000000 { reg = <0x10000000 0x20000>; };
    data_ram: memory@20000000 { reg = <0x20000000 0x10000>; };
    cpus: cpus {
        kw,reset-hz = <8000000>; kw,poll-cycles = <9>; kw,loop-cycles = <14>; kw,coreid-reg = <0x40000000>;
        cpu0: cpu@0 { compatible = "arm,cortex-m0"; reg = <0>; };
        cpu1: cpu@1 { compatible = "arm,cortex-m0"; reg = <1>; };
    };
    soc: soc {
        emmc0: mmc@40010000 { compatible = "snps,dw-mshc"; reg = <0x40010000 0x1000>; kw,fifo-offset = <0x200>;
                              kw,div-id = <10>; kw,div-xfer = <0>; kw,power-ms = <36>; status = "disabled"; };
        spi0: spi@40020000 { compatible = "kw,placeholder-spi"; reg = <0x40020000 0x1000>; status = "disabled"; };
        uart0: serial@40030000 { compatible = "kw,placeholder-uart"; reg = <0x40030000 0x1000>; kw,divider = <69>;
                                 status = "disabled"; };
    };
};
/* boards/ref_m0/board.dts: PLACEHOLDER reference board */
/dts-v1/;
#include <soc.dtsi>
/ { kw,board-id = <0>;
    chosen { kw,boot-media = <1 3>; kw,boot-mmc = &emmc0; kw,boot-flash = &nor0; kw,recovery-uart = &uart0; }; };
&emmc0 { status = "okay"; };
&spi0  { status = "okay"; nor0: flash@0 { compatible = "jedec,spi-nor"; reg = <0>; }; };
&uart0 { status = "okay"; };
```

```c
/* devicetree_facts.h: one "#define KW_DT_<name> <value>" per line, here without the "#define KW_DT_" and joined */
CHIP_ID 0x00004B01   ROM_VERSION 1   CPU_ACCEPT 0x00000002   BOARD_ID 0x00000000   ROM_BASE 0x00000000
ROM_SIZE 0x00004000   CODE_RAM_BASE 0x10000000   CODE_RAM_SIZE 0x00020000   DATA_RAM_BASE 0x20000000
DATA_RAM_SIZE 0x00010000   NUM_CPUS 2   VECTOR_RELAY 1   RESET_HZ 8000000   POLL_CYCLES 9   LOOP_CYCLES 14
COREID_REG 0x40000000   BOOT_MEDIA 0x00000301   BOOT_EMMC 1   BOOT_NOR 1   BOOT_STREAM 1   HAS_WATCHDOG 0
EMMC0_DIV_ID 10   EMMC0_DIV_XFER 0   EMMC0_POWER_MS 36   EMMC0_BASE 0x40010000   EMMC0_FIFO 512   SPI0_BASE 0x40020000
UART0_BASE 0x40030000   UART0_DIV 69   HAS_DW_MSHC 1   DW_MSHC_ERRATUM_RESET_TWICE 0   HAS_XSPI 1   HAS_SPI_NOR 1
HAS_XUART 1
/* devicetree_generated.h, complete after its first line */
#ifndef DEVICETREE_GENERATED_H
#define DEVICETREE_GENERATED_H
#include <devicetree_facts.h>
#include <kw/device.h>
struct kw_mmc_cfg { uint8_t div_id; uint8_t div_xfer; uint8_t power_ms; };
struct dw_mshc_cfg { struct kw_mmc_cfg mmc; uint32_t base; uint16_t fifo; };
struct xspi_cfg { uint32_t base; };
struct spi_nor_cfg { const struct kw_device *bus; };
struct xuart_cfg { uint32_t base; uint16_t div; };
extern const struct kw_device kw_dev_emmc0;
extern const struct kw_device kw_dev_spi0;
extern const struct kw_device kw_dev_nor0;
extern const struct kw_device kw_dev_uart0;
#define KW_DEV_BOOT_MMC (&kw_dev_emmc0)
#define KW_DEV_BOOT_FLASH (&kw_dev_nor0)
#define KW_DEV_RECOVERY_UART (&kw_dev_uart0)
#define KW_DEV_WATCHDOG (&kw_dev_absent)
#endif
/* devicetree_generated.c, complete after its first line */
#include <devicetree_generated.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/serial.h>
extern const struct kw_mmc_ops dw_mshc_api;
extern const struct kw_spi_ops xspi_api;
extern const struct kw_flash_ops spi_nor_api;
extern const struct kw_uart_ops xuart_api;
static const struct dw_mshc_cfg emmc0_cfg = { { 10, 0, 36 }, 0x40010000, 512 };
const struct kw_device kw_dev_emmc0 = { &dw_mshc_api, &emmc0_cfg };
static const struct xspi_cfg spi0_cfg = { 0x40020000 };
const struct kw_device kw_dev_spi0 = { &xspi_api, &spi0_cfg };
static const struct spi_nor_cfg nor0_cfg = { &kw_dev_spi0 };
const struct kw_device kw_dev_nor0 = { &spi_nor_api, &nor0_cfg };
static const struct xuart_cfg uart0_cfg = { 0x40030000, 69 };
const struct kw_device kw_dev_uart0 = { &xuart_api, &uart0_cfg };
# devicetree_generated.cmake, complete after its first line (a comment with #)
set(KW_DT_CLASS_SOURCES drivers/mmc/mmc_core.c)
set(KW_DT_DRIVER_SOURCES drivers/mmc/dw_mshc.c drivers/spi/xspi.c drivers/flash/spi_nor.c drivers/serial/xuart.c)
set(KW_DT_INPUTS boards/ref_m0/board.dts soc/kwref_arm/soc.dtsi dts/common/armv6-m.dtsi)
set(KW_DT_ROM_SIZE 0x00004000)
set(KW_DT_BOOT_STREAM 1)
set(KW_DT_VECTOR_RELAY 1)
set(KW_DT_NUM_CPUS 2)
```

Every number is the one of today's `chip.h` / `board.h`; device region sizes are not used. This output is what the sketch
generator writes for this input [M]. The test SoC `kwref_arm_t` adds a node `sys: syscon@40060000 { compatible =
"kw,placeholder-sys"; reg = <0x40060000 0x1000>; }` below `soc` (`KW_DT_SYS_BASE` for its `soc.c`); `ref_m0_t` adds `strap:
strap@40070000` in the same way (`KW_DT_STRAP_BASE` for the strap functions in `board.c`) and keeps `kw,boot-media`; its
`board_media()` reads the strap. `kwref_rv32`: `sys` at 0x40000000, `soc_reset()` writes `KW_DT_SYS_BASE + 0x10`; its trees
have neither `kw,vector-relay` nor `kw,coreid-reg`.

## 9 kw-bl1: what differs from 8.3

`soc/kwref_arm/soc.dtsi` has no `rom` node, no `cpu1` and no `kw,rom-version`, `kw,reset-hz`, `kw,coreid-reg`; it has `cpus {
kw,cpu-kind = <0x01>; kw,clock-hz = <8000000>; }` with BL1's own cycle counts (9 and 14), `chosen { kw,loader-ram-size =
<0x4000>; }`, `kw,power-ms = <1>` on `emmc0`, and `clkc: clock-controller@40000000 { compatible = "kw,placeholder-clkc"; reg =
<0x40000000 0x1000>; kw,pll-hz = <0>; status = "disabled"; }`. `kwref_arm_v` enables `clkc` with `kw,pll-hz = <8000000>`, sets
`chosen { kw,clock = &clkc; }` (the base must not: a role names enabled devices only, E10) and deletes `kw,vector-relay`;
`kwref_arm_m3`, `_m4`, `_m7` and `kwref_rv32` change the `compatible` of `cpu0`, `kw,cpu-kind`, the cycle counts and delete
`kw,vector-relay`; `kwref_rv32` adds `sys` at 0x40050000, which `soc_reset()` writes after its `fence`; `kwref_arm_r1` sets
`kw,erratum-pll-slow-lock`. `clkc.c` returns `KW_DT_CLKC_PLL_HZ` and keeps its static assertion against `KW_DT_CLOCK_HZ`.
`include/kw/layout.h`: `KW_BL1_BASE = KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE - KW_DT_LOADER_RAM_SIZE`. Board `ref_m0`:
`kw,board-id = <0x0001>`, `kw,boot-media = <1 3>`, no `kw,recovery-uart` (`uart0` stays disabled, so no UART driver is built);
`ref_m0_rec` enables `uart0` and names it; `ref_m0_n`: `<3>`; `ref_m0_user`: `<2 3>` and `KW_CFG_BL1_EMMC_RELIABLE=0` in its
`board.cmake`. The software options of `board.h` become `KW_CFG_BL1_VERSION`, `_TRIALS`, `_TRIAL_WDT_S`, `_ROUNDS`,
`_EMMC_RELIABLE`, `_SIG_REQUIRED` with today's defaults and static assertions; `boards/ref_m0/board.cmake` sets
`KW_CFG_BL1_VERSION=1`, because the version belongs to a product and is what its owner changes. The toolchain file states
`KW_ARCH` and `KW_CPU`, the flags stay those of `kw_compile_flags()` (`-mfloat-abi=soft`; RISC-V too), and a missing compiler
is still reported as "not built". `scripts/imgargs.in` (with its `#error` lines about `KW_DT_CPU_KIND`) and
`tests/emu/config.in` are preprocessed with the same include path and `-D` list as the sources and use the new names.

## 10 Order of work (one implementer per project; the same five steps)

| Step | Work | Accepted when |
|---|---|---|
| S0 baseline | build every preset and run every test of today; keep the binaries, the bytes per part, the list of case names (`check-inventory.tsv`); add the bus hash to the emulator tests and record `bus_golden.txt` | all green; files stored |
| S1 trees | `kwdtgen.py`, bindings, every `soc.dtsi`, `board.dts`, `soc.cmake`, `board.cmake`, `kw_dts.cmake`; generator tests | for every board, every number of the old `chip.h` / `board.h` equals its fact (a script preprocesses the old headers and compares; the result becomes `facts/<board>.h`; the only numbers without a fact: the power byte where the host is DW MSHC, the FIFO offset where it is DWC_mshc, the PLL target and errata of a driver that is not in the build); 18 negative cases; at most 450 lines |
| S2 move | new layout, `kw_chain.cmake`, presets, names (`KW_DT_*`, `KW_CFG_*`, `soc_*`, `medium_*`), tests and scripts at their places; drivers still called directly with `KW_DT_EMMC0_BASE`, `KW_DT_UART0_DIV` ... in place of the old macros (that rule of `check_names` starts with S3), watchdog and clock still hooks under the names `soc_wdt_*`, `soc_clock_init` (the latter named and `clkc.c` compiled where `KW_DT_HAS_CLOCK`), `emmc_host.h` still there and choosing by `KW_DT_HAS_DW_MSHC`, link order of today (`clkc.c` after `fixups.c`), the library file not yet split, no `devicetree_generated.c` in the link | `rom.bin` / `bl1.bin` and `bl1.img` of every board byte-identical to S0; every case passes; inventory complete; `check_tree` green |
| S3 devices | `device.h`, class headers, generated objects; one class per round: serial, spi, flash, mmc, then watchdog and (BL1) clock; last the split of the library | after each round all tests and all bus hashes; at the end no name with external linkage under `drivers/` except `<driver>_api` and `kw_mmc_*`; size at most S0 + 400 B on every preset; gate 8192 and part budgets hold; `test_time` holds |
| S4 release | `check_alone` in a fresh copy, `check_names`, `check_insn` rules of 2 and 4; kw-rom: `freeze.py make` twice and `verify` | all green; two frozen builds equal bit for bit |
| S5 documents | `README.md`, `doc/GUIDE.md` (porting = one `soc.dtsi`, one `board.dts`, the hooks), `doc/devicetree.md`, `doc/drivers.md` | report: bytes per part before and after, cycles of the fastest poll loop, the list of renames |

## 11 Open points

1. The placeholder facts of "the same chip" differ between kw-rtos and the boot projects (four cpu nodes there, two cores
   here; other device addresses). Not touched: behaviour must not change. Aligning them is a decision of its own.
2. Compared with kw-rtos of today: compatibles, driver file names, `ref_*` and `kwref_*` names are equal. Differences that stay: a
   derivation there may have four names, here three; the binding format there is richer (`fields`, `res`, interrupts), here `cfg`.
   The prefix `kw_uart_` could not be compared: the class headers of kw-rtos are not written yet.
3. A block operation in the SPI class would save a call per byte; the measured NOR read is not slower than today, so it is not
   part of this work.
4. `kw-rom.md` and `kw-bl1.md` need one line each that R1, R18, B1 and their sections 2, 3.2, 3.3, 5.1, 5.3 are superseded
   in structure by this note. The chain test and a comparison of the three directory skeletons belong to no project; the
   README of the chain test names presets, chips and boards of today and needs the names of 8.2.
5. The contract's clause 9.2 names its placeholder chips and boards "kwc1", "kwc1s", "kwb1", "kwb1n". The ids are what counts;
   whether the names there are changed too is a decision of the contract's owner. kw-bl1 keeps its copy of the contract
   unchanged.
6. RISC-V: neither the trees' `compatible = "riscv"` rule nor the moved start code was compiled (no compiler here).
