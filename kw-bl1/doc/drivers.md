# Devices and drivers

How BL1 reaches the hardware: what a device object is, what each class of drivers can do, how to write a driver, and what
checks it. `doc/devicetree.md` is the reference for the devicetree and the bindings, chapter 2 of `doc/GUIDE.md` the way to a new
chip. All commands are given from the project folder.

## A device object

`scripts/kwdtgen.py` writes one constant object for every device that a board enables:

```c
struct kw_device {
    const void *api;        /* the functions of the driver that serves the device: const struct kw_<class>_ops */
    const void *cfg;        /* the numbers of its devicetree node: const struct <driver>_cfg */
};
```

For the eMMC host of the reference board `<build>/gen/devicetree_generated.c` holds this:

```c
static const struct dw_mshc_cfg emmc0_cfg = { { 10, 0, 1 }, 0x40010000, 512 };
const struct kw_device kw_dev_emmc0 = { &dw_mshc_api, &emmc0_cfg };
```

and `devicetree_generated.h` gives it the name of its role: `#define KW_DEV_BOOT_MMC (&kw_dev_emmc0)`. The boot flow uses roles,
never a label. A read of one block goes this way:

```
subsys/storage/bl1_medium.c kw_mmc_read(KW_HANDLE(BOOT_MMC), area, first, block, buffer)
subsys/emmc/mmc_core.c      kw_mmc_host_cmd(dev, KW_MMC_CMD17, ...), kw_mmc_host_read512(dev, ...)      the eMMC device
include/kw/drivers/mmc.h    ((const struct kw_mmc_ops *)dev->api)->read512(dev, ...)                    one jump
drivers/mmc/dw_mshc.c       dw_mshc_read512(dev, ...): const struct dw_mshc_cfg *c = dev->cfg; ...      the controller
```

There is no registration, no list of drivers and nothing that runs before `bl1_main()`. The flow calls `init` where it needs the
device: `medium_open()` for storage and stream, `bl1_main()` for the clock.

## Checked handles

The driver environment is `<kw/driver.h>`. Hardware controllers include their own class header.
The eMMC protocol in `subsys/emmc/` owns card selection, command order and recovery.
`subsys/storage/` maps firmware slots to blocks. `subsys/stream/` handles the UART block requests and replies.
Boot policy calls these services through `<kw/storage.h>` and `<kw/stream.h>`. All four layers run by polling.

Use `<kw/typed.h>` for a class-specific handle in storage or recovery code. This example reads the first
512-byte block of firmware slot 3 on a board with boot NOR. The caller has already opened that medium.

```c
#include <kw/typed.h>

int read_slot3(uint8_t dst[512])
{
    return kw_flash_read(KW_HANDLE(BOOT_FLASH), 256u, 0u, dst);
}

int read_slot3_from(const struct kw_device *candidate, uint8_t dst[512])
{
    kw_flash_t flash = kw_flash_bind(KW_HANDLE(BOOT_FLASH), candidate);
    return kw_flash_read(flash, 256u, 0u, dst);
}
```

Boot policy uses `medium_read(3, 0, 1, dst)` to keep that physical layout in one place.
A UART handle passed to `kw_flash_read` fails C11 compilation. A raw pointer is compared with the enabled
objects of the requested class before the API or configuration is read. Use `kw_flash_bind` to require the
specific role even if two drivers offer the same class. A missing role or a mismatched pointer yields a zero
handle. A refused flash read returns -1 without bus traffic. A failed transfer can leave a partial block,
so discard the entire buffer on error.

On a 32-bit target each object still takes eight bytes in read-only storage. A typed handle takes one byte.
The generator emits constants for the checks. No class table or registration runs at reset. A handle is local
to this build and must never be persisted or passed to another boot stage. A raw role macro for an absent
device names the undefined symbol `kw_dev_absent`. Gate raw references with the relevant board fact.

## The classes

| Class | Header `include/kw/drivers/` | A driver provides | Who calls it | Drivers here |
|---|---|---|---|---|
| `mmc` | `mmc.h` | `init`, `set_clock`, `cmd`, `read512`, `write512`, the command words `word[]` | `mmc_core.c`, which offers `kw_mmc_init()`, `_read()`, `_write()`, `_known()`, `_done()` | `dw_mshc`, `dwcmshc` |
| `spi` | `spi.h` | `init`, `cs`, `xfer` | the flash driver on the bus | `xspi` (PLACEHOLDER) |
| `flash` | `flash.h` | `init`, `read`, `program` | medium layer | `spi_nor` |
| `serial` | `serial.h` | `init`, `putc`, `flush`, `getc` | recovery stream | `xuart` (PLACEHOLDER) |
| `watchdog` | `watchdog.h` | `feed`, `arm` | every loop that waits: `kw_wdt_feed()`; the start of a firmware: `kw_wdt_arm()` | none yet |
| `clock` | `clock.h` | `init` | `bl1_main()`: `kw_clock_init()` | `clkc` (PLACEHOLDER) |

The headers say what each function has to do and return. A read of the eMMC or of a flash gets the first block of the slot and the
block inside it, and the driver checks both before it adds them. A write of the eMMC gets the block and the offset of one word; the
rest of the block comes from the device. Watchdog and clock are called without a device: it is the one that the board
names as `kw,watchdog` or `kw,clock`, and without one the calls are empty.

What is **not** a driver: glue between an IP and its chip (clock gate and reset of the eMMC host, vendor registers) is a hook of the
chip in `kw_soc.h`, which the driver calls; the reset request belongs to the architecture, `arch/<arch>/include/kw/arch.h`.

## Writing a driver

A complete example: the SPI controller of a chip `spichip`; its registers are invented. The five files below are all it takes. No file
that exists changes, and no other file of the project needs to know the driver. `tests/tools/test_variants.py` builds this example as it
stands here.

`drivers/spi/myspi.c`

```c
/* Driver "myspi", class spi: control at 0x00 (bit 0 on, bit 4 chip select), data at 0x10, status at 0x14 (bit 7 busy). */
#include <kw/driver.h>
#include <kw/drivers/spi.h>

enum { CONTROL = 0x00, DATA = 0x10, STATUS = 0x14 };

static void myspi_init(const struct kw_device *dev)
{
    const struct myspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, 1);
}

static void myspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct myspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, on ? 0x11u : 0x01u);
}

static uint32_t myspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct myspi_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    if (KW_DT_MYSPI_ERRATUM_FIRST_BYTE)
        (void)rd32(c->base + DATA);     /* empties the register that the broken revision leaves full */
    wr32(c->base + DATA, tx & 0xFFu);
    while (rd32(c->base + STATUS) & 0x80u) {
        kw_wdt_feed();
        if (!--n)
            return KW_SPI_TIMEOUT;      /* never a byte that nobody sent: 0 would be "flash ready" */
    }
    return rd32(c->base + DATA) & 0xFFu;
}

const struct kw_spi_ops myspi_api = {
    .init = myspi_init,
    .cs = myspi_cs,
    .xfer = myspi_xfer,
};
```

`dts/bindings/spi/myspi.json`

```json
{
  "compatible": "vendor,myspi",
  "driver": "myspi",
  "class": "spi",
  "source": "drivers/spi/myspi.c",
  "cfg": [
    {"name": "base", "type": "u32", "reg": 0}
  ],
  "defines": ["kw,erratum-first-byte"]
}
```

`soc/spichip/soc.cmake`

```cmake
set(KW_SOC_BASE kwref_arm)
```

`soc/spichip/soc.dtsi`

```dts
/* PLACEHOLDER chip "spichip": kwref_arm with another SPI controller. */
#include <kwref_arm/soc.dtsi>

/ { kw,chip-id = <0x4B7C>; };
&spi0 { compatible = "vendor,myspi"; /delete-property/ kw,divider; };
```

`boards/spiboard/board.cmake`

```cmake
set(KW_BOARD_BASE ref_m0)
set(KW_SOC spichip)
```

Build it:

```
cmake -S . -B build/spiboard -G "Unix Makefiles" -DKW_BOARD=spiboard -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/spiboard
```

The build checks these rules.

| Rule | Checked by |
|---|---|
| The functions are `static` and called `<driver>_<name in the table>`; the only name others see is the table `<driver>_api`. The emulator tests find the functions by these names | the names in the table: `scripts/check_names.py`, in every build; `static`: `tests/tools/test_build.py` |
| The API declaration matches its binding and a call accepts the right handle class | generated declarations, `tools.handles`, T18 |
| A driver includes the driver environment and leaves storage and image selection to the services | `scripts/check_names.py`, `tools.checks` |
| Closed devices, mismatched slots and areas cannot cause I/O | T15, T17 |
| The table names every function of its class: one that is left out would be a call of address 0 | `scripts/check_names.py`, in every build |
| The numbers of the device come from `dev->cfg`; no `KW_DT_<LABEL>_<MEMBER>` in a driver | `scripts/check_names.py` |
| Each wait has a bound, `TMO(ms)` polls or `kw_delay_ms()`, and calls `kw_wdt_feed()` in its loop | `sim.waits`, once the wait has a line there: the time in every build, the calls in the builds with a watchdog that `tests/tools/test_variants.py` makes. The watchdog of the host tests notices a wait without the call only where a test lets it last 50 ms |
| State lies in `static` variables of the file. So a driver serves one device; the generator refuses a second one (E11) | `scripts/kwdtgen.py` |
| A driver of storage refuses an address behind the last slot, and a write to any place but a state record, before its first access | tests T15, T16; `tools.guard_mutants` |
| No name of a chip or board, no comparison of an id: a driver asks for a number, an erratum or a hook | `scripts/check_names.py` |
| Every source under `drivers/` is named by a binding, and every class has its header | `scripts/check_tree.py`, test `tools.tree` |
| The code fits the budget of its part. `drivers/spi/` and `drivers/serial/` have a line for the whole folder; a driver of another class needs one in `scripts/budget.txt` | `scripts/check_size.py`, in every build |

**Numbers and errata.** A number that differs between chips is an entry of `cfg` in the binding: it becomes a member of the
configuration and costs its bytes in the image. A number the compiler has to see, and the flag of an erratum, are `defines`: they become
`KW_DT_<DRIVER>_<PROPERTY>`, and `if (KW_DT_...)` costs nothing where it is 0. Chapter 2.2 of `doc/GUIDE.md` sets such a flag.

### An eMMC host

The table of a host also holds a command word for each index `KW_MMC_CMD*` of `mmc.h`, in the form of the controller:
`[KW_MMC_CMD17] = HC_CMD17`, with the words as `HC_CMD*` in a private header (`dw_mshc.h`). `mmc_core.c` names a command by its index
only. That way `scripts/check_names.py` can read from the text which commands BL1 is able to send: the writing ones only from
`mmc_core.c`, none that erases or locks, and in each table one word for every index. The configuration of a host begins with
`struct kw_mmc_cfg`, the members of the class (`classes.json`); `mmc_core.c` reads the divider and the wait of the supply through it.

`init` never waits for the data line: a device that was reset in the middle of a block holds it low until it gets clocks. `cmd` waits
for the end of the busy signal where the command has one.

### A watchdog

No watchdog is known yet, so there is no driver; `test_a_chip_with_a_watchdog` in `tests/tools/test_variants.py` holds a small one with
everything around it, runs it on the emulator and checks that every wait serves it. `feed` is called from every loop that waits. `arm(s)` starts it with about `s`
seconds, starts nothing for `s` = 0, and returns 1 if a watchdog runs afterwards, also one that ran before.

## Testing a driver

1. **Emulator.** `tests/emu/devices.py` has a model of each IP; a new IP needs one there and its call in `Start.map_devices()` of
   `tests/emu/stub.py`. An address without a model is a bus fault, there as on the chip. The status registers of a model are listed in its
   `STATUS`: reads of them are left out of the recorded bus accesses.
2. **Waits.** `tests/emu/test_waits.py` has a table for each driver: the function, its arguments with the device first, the nominal time
   and the registers that do not read as 0. A new driver gets its own lines, chosen where the board uses it. For the calls of `kw_wdt_feed()`
   add it to a board of `test_a_chip_with_a_watchdog` in `tests/tools/test_variants.py`.
3. **Host tests.** `tests/models/` plays the devices for the sources on the build machine, with faults and power cuts. `KW_DT_HAS_DW_MSHC` chooses the
   model of the eMMC host.

## What it costs

On a 32-bit target a device object uses 8 bytes. The configuration holds its members and alignment padding.
Each operation uses one 4-byte function pointer. An eMMC host has five functions and twelve command words.
These objects and tables are constants in the `devicetree` and driver parts of `scripts/budget.txt`.

A class handle is one byte. No extra pointer table or writable registration state is needed. Across 14 ARM boards and
six GCC versions the split and the additional checks cost 12 to 88 bytes of code and constants per image.
The device object section, static RAM usage and the size of the packaged `bl1.img` stayed the same in all 84 builds.

With `-Os -fstack-usage` both NOR examples above used 8 bytes of their own stack on Cortex-M0 and 4 on M3, M4
and M7. This excludes the caller's 512-byte buffer and the stack used by functions they call.
